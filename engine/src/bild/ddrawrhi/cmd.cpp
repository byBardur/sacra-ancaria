// DDrawRhi's command-list calls, recorded for the render thread (command_stream.h) or made directly.
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "ddrawrhi/command_stream.h"
#include "ddrawrhi/context.h"
#include "rhi/rhi.h"

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace DDrawRhi::Context
{
    namespace
    {
        enum class Op : uint8_t
        {
            WriteBuffer,
            WriteTexture,
            CopyTexture,
            CopyToStaging,
            ClearColor,
            ClearDepth,
            SetState,
            Draw,
            DrawIndexed,
            DrawIndexedIndirect,
            PushConstants,
            BeginTimer,
            EndTimer,
            Sample,
            Dispatch,
            Together,
            Mark,
        };

        template <class T>
        void put(Bytes& out, const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            std::memcpy(out.grab(sizeof(T)), &value, sizeof(T));
        }

        void putBytes(Bytes& out, const void* data, size_t bytes)
        {
            std::memcpy(out.grab(bytes), data, bytes);
        }

        // Data of a write: up to this inline, larger data in an allocation of its own (putBlob). One stream of a loading
        // frame writes hundreds of MB of textures; in one piece that needs a block of address space the game's 2 GB
        // rarely has.
        constexpr size_t kInlineData = 64 * 1024;

        // Returns 1 + the index in Stream::blobs.
        uint32_t putBlob(Stream& stream, const void* data, size_t bytes)
        {
            std::unique_ptr<uint8_t[]> blob(new uint8_t[bytes]);
            std::memcpy(blob.get(), data, bytes);
            stream.blobs.push_back(std::move(blob));
            return static_cast<uint32_t>(stream.blobs.size());
        }

        struct Reader
        {
            const uint8_t* p;

            template <class T>
            T get()
            {
                T value;
                std::memcpy(&value, p, sizeof(T));
                p += sizeof(T);
                return value;
            }

            const uint8_t* take(size_t bytes)
            {
                const uint8_t* at = p;
                p += bytes;
                return at;
            }
        };

        struct WriteBufferArgs
        {
            nvrhi::IBuffer* buffer;
            uint64_t offset;
            uint64_t bytes;
            uint32_t blob;      // 0: the data follows inline
        };

        struct WriteTextureArgs
        {
            nvrhi::ITexture* texture;
            uint32_t arraySlice, mipLevel;
            uint64_t rowPitch, bytes;
            uint32_t blob;      // 0: the data follows inline
        };

        struct CopyArgs
        {
            void* dest;
            void* src;
            nvrhi::TextureSlice destSlice, srcSlice;
        };

        struct ClearColorArgs
        {
            nvrhi::ITexture* texture;
            nvrhi::TextureSubresourceSet subresources;
            nvrhi::Color color;
        };

        struct ClearDepthArgs
        {
            nvrhi::ITexture* texture;
            nvrhi::TextureSubresourceSet subresources;
            float depth;
            uint8_t clearDepth, clearStencil, stencil;
        };

        struct StateHead
        {
            nvrhi::IGraphicsPipeline* pipeline;
            nvrhi::IFramebuffer* framebuffer;
            nvrhi::Color blendColor;
            uint8_t stencilRef;
            uint8_t bindings, vertexBuffers, viewports, scissors;
            nvrhi::IBuffer* indexBuffer;
            nvrhi::Format indexFormat;
            uint32_t indexOffset;
            nvrhi::IBuffer* indirect;
        };

        struct DispatchArgs
        {
            nvrhi::IComputePipeline* pipeline;
            nvrhi::IBindingSet* set;
            nvrhi::ITexture* after;
            uint32_t x, y, z, pushBytes;    // the push constants follow
        };

        void dispatchNow(nvrhi::ICommandList* list, const DispatchArgs& a, const void* push)
        {
            if (a.after)
            {
                // NVRHI places none between two dispatches of the same binding set.
                list->setTextureState(a.after, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
                list->commitBarriers();
            }
            nvrhi::ComputeState state;
            state.pipeline = a.pipeline;
            state.bindings = {a.set};
            list->setComputeState(state);
            if (a.pushBytes)
            {
                list->setPushConstants(push, a.pushBytes);
            }
            list->dispatch(a.x, a.y, a.z);
        }

        // NVRHI waits for the writes of the pass before at each one; not where it is told that it need not.
        void togetherNow(nvrhi::ICommandList* list, nvrhi::IBindingSet* const* sets, uint32_t count)
        {
            for (uint32_t i = 0; i < count; i++)
            {
                list->setResourceStatesForBindingSet(sets[i]);
            }
            if (count)
            {
                list->commitBarriers();
            }
            list->setEnableAutomaticBarriers(count == 0);
        }

        struct VertexBinding
        {
            nvrhi::IBuffer* buffer;
            uint32_t slot;
            uint64_t offset;
        };
    }

    void Stream::clear()
    {
        bytes.clear();
        bytes.trim(16u << 20);
        blobs.clear();
        holds.clear();
        std::fill(std::begin(recent), std::end(recent), nullptr);
        recentNext = 0;
    }

    void Cmd::hold(nvrhi::IResource* resource)
    {
        if (!resource)
        {
            return;
        }
        Stream& s = *m_stream;
        for (const nvrhi::IResource* r : s.recent)
        {
            if (r == resource)
            {
                return;     // held already (the ring, the defaults, a pipeline used by the draws before)
            }
        }
        s.recent[s.recentNext++ & 7] = resource;
        s.holds.emplace_back(resource);
    }

    namespace
    {
        bool g_trackMoved = false;
    }

    bool trackMovedTextures(bool on)
    {
        return std::exchange(g_trackMoved, on);
    }

    void Cmd::moved(nvrhi::ITexture* texture)
    {
        // Render targets are always asked for again (sample), whatever wrote them.
        if (g_trackMoved && !texture->getDesc().isRenderTarget)
        {
            m_moved.insert(texture);
        }
    }

    void Cmd::sample(nvrhi::ITexture* texture)
    {
        if (!texture->getDesc().isRenderTarget && (m_moved.empty() || !m_moved.erase(texture)))
        {
            return;
        }
        if (m_direct)
        {
            m_direct->setTextureState(texture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            return;
        }
        hold(texture);
        put(m_stream->bytes, Op::Sample);
        put(m_stream->bytes, texture);
    }

    void Cmd::sampleMoved()
    {
        while (!m_moved.empty())
        {
            sample(const_cast<nvrhi::ITexture*>(*m_moved.begin()));     // takes it out of the set
        }
    }

    void Cmd::writeBuffer(nvrhi::IBuffer* buffer, const void* data, size_t bytes, uint64_t offset)
    {
        if (m_direct)
        {
            m_direct->writeBuffer(buffer, data, bytes, offset);
            return;
        }
        hold(buffer);
        put(m_stream->bytes, Op::WriteBuffer);
        if (bytes <= kInlineData)
        {
            put(m_stream->bytes, WriteBufferArgs{buffer, offset, bytes, 0});
            putBytes(m_stream->bytes, data, bytes);
        }
        else
        {
            put(m_stream->bytes, WriteBufferArgs{buffer, offset, bytes, putBlob(*m_stream, data, bytes)});
        }
    }

    void Cmd::writeTexture(nvrhi::ITexture* texture, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch)
    {
        moved(texture);
        if (m_direct)
        {
            m_direct->writeTexture(texture, arraySlice, mipLevel, data, rowPitch);
            return;
        }
        // What the call reads: whole block rows, the last one without the pitch's padding.
        const nvrhi::TextureDesc& d = texture->getDesc();
        const nvrhi::FormatInfo& info = nvrhi::getFormatInfo(d.format);
        const uint32_t w = std::max(1u, d.width >> mipLevel), h = std::max(1u, d.height >> mipLevel);
        const uint32_t block = std::max<uint32_t>(1, info.blockSize);
        const size_t rows = (h + block - 1) / block;
        const size_t rowBytes = size_t((w + block - 1) / block) * info.bytesPerBlock;
        const size_t bytes = (rows - 1) * rowPitch + std::min(rowBytes, rowPitch);
        hold(texture);
        put(m_stream->bytes, Op::WriteTexture);
        if (bytes <= kInlineData)
        {
            put(m_stream->bytes, WriteTextureArgs{texture, arraySlice, mipLevel, rowPitch, bytes, 0});
            putBytes(m_stream->bytes, data, bytes);
        }
        else
        {
            put(m_stream->bytes, WriteTextureArgs{texture, arraySlice, mipLevel, rowPitch, bytes, putBlob(*m_stream, data, bytes)});
        }
    }

    void Cmd::copyTexture(nvrhi::ITexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src, const nvrhi::TextureSlice& srcSlice)
    {
        moved(dest);
        moved(src);
        if (m_direct)
        {
            m_direct->copyTexture(dest, destSlice, src, srcSlice);
            return;
        }
        hold(dest);
        hold(src);
        put(m_stream->bytes, Op::CopyTexture);
        put(m_stream->bytes, CopyArgs{dest, src, destSlice, srcSlice});
    }

    void Cmd::copyTexture(nvrhi::IStagingTexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src, const nvrhi::TextureSlice& srcSlice)
    {
        moved(src);
        if (m_direct)
        {
            m_direct->copyTexture(dest, destSlice, src, srcSlice);
            return;
        }
        hold(dest);
        hold(src);
        put(m_stream->bytes, Op::CopyToStaging);
        put(m_stream->bytes, CopyArgs{dest, src, destSlice, srcSlice});
    }

    void Cmd::clearTextureFloat(nvrhi::ITexture* texture, nvrhi::TextureSubresourceSet subresources, const nvrhi::Color& color)
    {
        if (Config::ddraw.careful && paint(*this, texture, color))
        {
            return;
        }
        moved(texture);
        if (m_direct)
        {
            m_direct->clearTextureFloat(texture, subresources, color);
            return;
        }
        hold(texture);
        put(m_stream->bytes, Op::ClearColor);
        put(m_stream->bytes, ClearColorArgs{texture, subresources, color});
    }

    void Cmd::clearDepthStencilTexture(nvrhi::ITexture* texture, nvrhi::TextureSubresourceSet subresources, bool clearDepth,
        float depth, bool clearStencil, uint8_t stencil)
    {
        if (Config::ddraw.careful && paint(*this, texture, clearDepth, depth, clearStencil, stencil))
        {
            return;
        }
        if (m_direct)
        {
            m_direct->clearDepthStencilTexture(texture, subresources, clearDepth, depth, clearStencil, stencil);
            return;
        }
        hold(texture);
        put(m_stream->bytes, Op::ClearDepth);
        put(m_stream->bytes, ClearDepthArgs{texture, subresources, depth, clearDepth, clearStencil, stencil});
    }

    void Cmd::setGraphicsState(const nvrhi::GraphicsState& state)
    {
        m_blind = !state.pipeline || std::ranges::any_of(state.bindings, [](const nvrhi::IBindingSet* set) { return !set; });
        if (m_blind)
        {
            return;
        }
        if (m_direct)
        {
            m_direct->setGraphicsState(state);
            return;
        }
        Bytes& out = m_stream->bytes;
        hold(state.pipeline);
        hold(state.framebuffer);
        hold(state.indexBuffer.buffer);
        StateHead head = {};
        head.pipeline = state.pipeline;
        head.framebuffer = state.framebuffer;
        head.blendColor = state.blendConstantColor;
        head.stencilRef = state.dynamicStencilRefValue;
        head.bindings = static_cast<uint8_t>(state.bindings.size());
        head.vertexBuffers = static_cast<uint8_t>(state.vertexBuffers.size());
        head.viewports = static_cast<uint8_t>(state.viewport.viewports.size());
        head.scissors = static_cast<uint8_t>(state.viewport.scissorRects.size());
        head.indexBuffer = state.indexBuffer.buffer;
        head.indexFormat = state.indexBuffer.format;
        head.indexOffset = state.indexBuffer.offset;
        head.indirect = state.indirectParams;
        hold(state.indirectParams);
        put(out, Op::SetState);
        put(out, head);
        for (nvrhi::IBindingSet* set : state.bindings)
        {
            hold(set);
            put(out, set);
        }
        for (const nvrhi::VertexBufferBinding& vb : state.vertexBuffers)
        {
            hold(vb.buffer);
            put(out, VertexBinding{vb.buffer, vb.slot, vb.offset});
        }
        for (const nvrhi::Viewport& v : state.viewport.viewports)
        {
            put(out, v);
        }
        for (const nvrhi::Rect& r : state.viewport.scissorRects)
        {
            put(out, r);
        }
    }

    void Cmd::draw(const nvrhi::DrawArguments& args)
    {
        if (m_blind)
        {
            return;
        }
        if (m_direct)
        {
            m_direct->draw(args);
            return;
        }
        put(m_stream->bytes, Op::Draw);
        put(m_stream->bytes, args);
    }

    void Cmd::drawIndexed(const nvrhi::DrawArguments& args)
    {
        if (m_blind)
        {
            return;
        }
        if (m_direct)
        {
            m_direct->drawIndexed(args);
            return;
        }
        put(m_stream->bytes, Op::DrawIndexed);
        put(m_stream->bytes, args);
    }

    void Cmd::drawIndexedIndirect(uint32_t offsetBytes, uint32_t drawCount)
    {
        if (m_blind)
        {
            return;
        }
        if (m_direct)
        {
            m_direct->drawIndexedIndirect(offsetBytes, drawCount);
            return;
        }
        put(m_stream->bytes, Op::DrawIndexedIndirect);
        put(m_stream->bytes, offsetBytes);
        put(m_stream->bytes, drawCount);
    }

    void Cmd::drawIndexedMany(const nvrhi::DrawIndexedIndirectArguments* args, uint32_t offsetBytes, uint32_t drawCount)
    {
        if (!Context::oneByOne())
        {
            drawIndexedIndirect(offsetBytes, drawCount);
            return;
        }
        for (uint32_t i = 0; i < drawCount; ++i)
        {
            nvrhi::DrawArguments one;
            one.vertexCount = args[i].indexCount;
            one.instanceCount = args[i].instanceCount;
            one.startIndexLocation = args[i].startIndexLocation;
            one.startVertexLocation = static_cast<uint32_t>(args[i].baseVertexLocation);
            one.startInstanceLocation = args[i].startInstanceLocation;
            drawIndexed(one);
        }
    }

    void Cmd::setPushConstants(const void* data, size_t bytes)
    {
        if (m_blind)
        {
            return;
        }
        if (m_direct)
        {
            m_direct->setPushConstants(data, bytes);
            return;
        }
        put(m_stream->bytes, Op::PushConstants);
        put(m_stream->bytes, static_cast<uint64_t>(bytes));
        putBytes(m_stream->bytes, data, bytes);
    }

    void Cmd::dispatch(nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, const void* push, size_t pushBytes,
        uint32_t x, uint32_t y, uint32_t z, nvrhi::ITexture* after)
    {
        if (!pipeline || !set)
        {
            return;
        }
        const DispatchArgs a = {pipeline, set, after, x, y, z, static_cast<uint32_t>(pushBytes)};
        if (m_direct)
        {
            dispatchNow(m_direct, a, push);
            return;
        }
        hold(pipeline);
        hold(set);
        if (after)
        {
            hold(after);
        }
        put(m_stream->bytes, Op::Dispatch);
        put(m_stream->bytes, a);
        putBytes(m_stream->bytes, push, pushBytes);
    }

    void Cmd::together(nvrhi::IBindingSet* const* sets, uint32_t count)
    {
        if (m_direct)
        {
            togetherNow(m_direct, sets, count);
            return;
        }
        put(m_stream->bytes, Op::Together);
        put(m_stream->bytes, count);
        for (uint32_t i = 0; i < count; i++)
        {
            hold(sets[i]);
            put(m_stream->bytes, sets[i]);
        }
    }

    void Cmd::beginTimerQuery(nvrhi::ITimerQuery* query)
    {
        if (m_direct)
        {
            m_direct->beginTimerQuery(query);
            return;
        }
        hold(query);
        put(m_stream->bytes, Op::BeginTimer);
        put(m_stream->bytes, query);
    }

    void Cmd::endTimerQuery(nvrhi::ITimerQuery* query)
    {
        if (m_direct)
        {
            m_direct->endTimerQuery(query);
            return;
        }
        hold(query);
        put(m_stream->bytes, Op::EndTimer);
        put(m_stream->bytes, query);
    }

    void Cmd::mark(const char* name)
    {
        if (!Config::debug.rhiDred)
        {
            return;
        }
        if (m_direct)
        {
            name ? m_direct->beginMarker(name) : m_direct->endMarker();
            return;
        }
        put(m_stream->bytes, Op::Mark);
        put(m_stream->bytes, name);
    }

    void replay(const Stream& stream, nvrhi::ICommandList* list, nvrhi::ICommandList* (*split)(nvrhi::ICommandList*))
    {
        Reader in = {stream.bytes.data()};
        const uint8_t* end = in.p + stream.bytes.size();
        nvrhi::GraphicsState state;
        uint32_t draws = 0;
        // Splitting: what the list holds so far, and what a new list must be given again before the next draw.
        const uint64_t kSplitBytes = uint64_t(Config::debug.splitKb) << 10;
        const uint32_t kSplitCopies = static_cast<uint32_t>(Config::debug.splitCopies);     // AMD takes 1 MB command memory pieces for copies into render targets
        uint64_t listBytes = 0;
        uint32_t listCopies = 0;
        bool haveState = false, stateLost = false;
        const uint8_t* push = nullptr;
        size_t pushBytes = 0;
        // A volatile constant buffer lives in the list that wrote it: the next one is given it again, or the draw that reads it takes the
        // device down (SMAA writes its constants, then copies the picture: that copy may begin a new list).
        struct Constants
        {
            nvrhi::IBuffer* buffer;
            const uint8_t* data;
            size_t bytes;
        };
        std::vector<Constants> constants;
        const auto upload = [&](uint64_t bytes, uint32_t copies) {
            if (split && (listBytes >= kSplitBytes || listCopies >= kSplitCopies))
            {
                list = split(list);
                ++counters().splits;
                listBytes = 0;
                listCopies = 0;
                stateLost = haveState;
                for (const Constants& c : constants)
                {
                    list->writeBuffer(c.buffer, c.data, c.bytes);
                }
            }
            listBytes += bytes;
            listCopies += copies;
        };
        // With DRED every copy says what it writes: the record of a lost card then names the one it was at.
        const auto named = [&](const char* what, nvrhi::ITexture* t, uint32_t slice, uint32_t level) {
            if (Config::debug.rhiDred)
            {
                const nvrhi::TextureDesc& d = t->getDesc();
                char name[90];
                std::snprintf(name, sizeof(name), "%s %ux%u, slice %u of %u, level %u of %u, format %d", what, d.width, d.height, slice, d.arraySize,
                    level, d.mipLevels, static_cast<int>(d.format));
                list->beginMarker(name);
            }
        };
        const auto done = [&] {
            if (Config::debug.rhiDred)
            {
                list->endMarker();
            }
        };
        // With DRED the card also notes what of the list's first things it has begun and what it has ended.
        constexpr uint32_t kNoted = 48;
        uint32_t noted = 0;
        bool noting = false;
        const auto begins = [&](const char* what, nvrhi::ITexture* t, uint32_t a, uint32_t b) {
            noting = Config::debug.rhiDred && noted < kNoted;
            if (noting)
            {
                char text[92];
                if (t)
                {
                    const nvrhi::TextureDesc& d = t->getDesc();
                    std::snprintf(text, sizeof(text), "%s %s %ux%u, format %d, %u.%u", what, d.debugName.substr(0, 28).c_str(), d.width, d.height, static_cast<int>(d.format), a, b);
                }
                else
                {
                    const nvrhi::FramebufferInfoEx none, &fb = state.framebuffer ? state.framebuffer->getFramebufferInfo() : none;
                    std::snprintf(text, sizeof(text), "%s %u from %u, into %ux%u, %zu targets, depth %d", what, a, b, fb.width, fb.height, fb.colorFormats.size(), static_cast<int>(fb.depthFormat));
                }
                ++noted;
                Rhi::note(list, text);
            }
        };
        const auto ends = [&] {
            if (noting)
            {
                Rhi::note(list, nullptr);
            }
        };
        const auto drawing = [&] {
            if (stateLost)
            {
                stateLost = false;
                list->setGraphicsState(state);
                if (push)
                {
                    list->setPushConstants(push, pushBytes);
                }
            }
        };
        while (in.p < end)
        {
            switch (in.get<Op>())
            {
            case Op::WriteBuffer:
            {
                const auto a = in.get<WriteBufferArgs>();
                upload(a.bytes, 0);
                const uint8_t* data = a.blob ? stream.blobs[a.blob - 1].get() : in.take(static_cast<size_t>(a.bytes));
                list->writeBuffer(a.buffer, data, static_cast<size_t>(a.bytes), a.offset);
                if (split && a.buffer->getDesc().isVolatile)
                {
                    std::erase_if(constants, [&](const Constants& c) { return c.buffer == a.buffer; });
                    constants.push_back({a.buffer, data, static_cast<size_t>(a.bytes)});
                }
                break;
            }
            case Op::WriteTexture:
            {
                const auto a = in.get<WriteTextureArgs>();
                upload(a.bytes, 0);
                const uint8_t* data = a.blob ? stream.blobs[a.blob - 1].get() : in.take(static_cast<size_t>(a.bytes));
                named("write", a.texture, a.arraySlice, a.mipLevel);
                begins("write", a.texture, a.arraySlice, a.mipLevel);
                list->writeTexture(a.texture, a.arraySlice, a.mipLevel, data, static_cast<size_t>(a.rowPitch));
                ends();
                done();
                break;
            }
            case Op::CopyTexture:
            {
                const auto a = in.get<CopyArgs>();
                upload(0, 1);
                named("copy to", static_cast<nvrhi::ITexture*>(a.dest), a.destSlice.arraySlice, a.destSlice.mipLevel);
                begins("copy to", static_cast<nvrhi::ITexture*>(a.dest), a.destSlice.arraySlice, a.destSlice.mipLevel);
                list->copyTexture(static_cast<nvrhi::ITexture*>(a.dest), a.destSlice, static_cast<nvrhi::ITexture*>(a.src), a.srcSlice);
                ends();
                done();
                break;
            }
            case Op::CopyToStaging:
            {
                const auto a = in.get<CopyArgs>();
                list->copyTexture(static_cast<nvrhi::IStagingTexture*>(a.dest), a.destSlice, static_cast<nvrhi::ITexture*>(a.src), a.srcSlice);
                break;
            }
            case Op::ClearColor:
            {
                const auto a = in.get<ClearColorArgs>();
                begins("clear", a.texture, 0, 0);
                list->clearTextureFloat(a.texture, a.subresources, a.color);
                ends();
                break;
            }
            case Op::ClearDepth:
            {
                const auto a = in.get<ClearDepthArgs>();
                begins("clear", a.texture, a.clearDepth, a.clearStencil);
                list->clearDepthStencilTexture(a.texture, a.subresources, a.clearDepth != 0, a.depth, a.clearStencil != 0, a.stencil);
                ends();
                break;
            }
            case Op::SetState:
            {
                const auto head = in.get<StateHead>();
                state.pipeline = head.pipeline;
                state.framebuffer = head.framebuffer;
                state.blendConstantColor = head.blendColor;
                state.dynamicStencilRefValue = head.stencilRef;
                state.indexBuffer.buffer = head.indexBuffer;
                state.indexBuffer.format = head.indexFormat;
                state.indexBuffer.offset = head.indexOffset;
                state.indirectParams = head.indirect;
                state.bindings.resize(0);
                for (uint8_t i = 0; i < head.bindings; ++i)
                {
                    state.bindings.push_back(in.get<nvrhi::IBindingSet*>());
                }
                state.vertexBuffers.resize(0);
                for (uint8_t i = 0; i < head.vertexBuffers; ++i)
                {
                    const auto vb = in.get<VertexBinding>();
                    state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(vb.buffer).setSlot(vb.slot).setOffset(vb.offset));
                }
                state.viewport.viewports.resize(0);
                for (uint8_t i = 0; i < head.viewports; ++i)
                {
                    state.viewport.viewports.push_back(in.get<nvrhi::Viewport>());
                }
                state.viewport.scissorRects.resize(0);
                for (uint8_t i = 0; i < head.scissors; ++i)
                {
                    state.viewport.scissorRects.push_back(in.get<nvrhi::Rect>());
                }
                list->setGraphicsState(state);
                haveState = true;
                stateLost = false;
                push = nullptr;
                break;
            }
            case Op::Draw:
            {
                const auto args = in.get<nvrhi::DrawArguments>();
                ++draws;
                drawing();
                begins("draw", nullptr, args.vertexCount, args.startVertexLocation);
                list->draw(args);
                ends();
                break;
            }
            case Op::DrawIndexed:
            {
                const auto args = in.get<nvrhi::DrawArguments>();
                ++draws;
                drawing();
                begins("draw indexed", nullptr, args.vertexCount, args.startIndexLocation);
                list->drawIndexed(args);
                ends();
                break;
            }
            case Op::DrawIndexedIndirect:
            {
                const auto offset = in.get<uint32_t>();
                const auto count = in.get<uint32_t>();
                draws += count;
                drawing();
                begins("draw indirect", nullptr, count, offset);
                list->drawIndexedIndirect(offset, count);
                ends();
                break;
            }
            case Op::PushConstants:
            {
                const auto bytes = static_cast<size_t>(in.get<uint64_t>());
                drawing();
                push = in.take(bytes);
                pushBytes = bytes;
                list->setPushConstants(push, bytes);
                break;
            }
            case Op::Dispatch:
            {
                const auto a = in.get<DispatchArgs>();
                begins("dispatch", nullptr, a.x, a.y);
                dispatchNow(list, a, in.take(a.pushBytes));
                ends();
                stateLost = haveState;      // a compute state replaces the graphics state
                break;
            }
            case Op::Together:
            {
                std::vector<nvrhi::IBindingSet*> sets(in.get<uint32_t>());
                for (nvrhi::IBindingSet*& set : sets)
                {
                    set = in.get<nvrhi::IBindingSet*>();
                }
                togetherNow(list, sets.data(), static_cast<uint32_t>(sets.size()));
                break;
            }
            case Op::Sample:
                list->setTextureState(in.get<nvrhi::ITexture*>(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                break;
            case Op::BeginTimer:
                list->beginTimerQuery(in.get<nvrhi::ITimerQuery*>());
                break;
            case Op::EndTimer:
                list->endTimerQuery(in.get<nvrhi::ITimerQuery*>());
                break;
            case Op::Mark:
            {
                const auto* name = in.get<const char*>();
                name ? list->beginMarker(name) : list->endMarker();
                break;
            }
            }
        }
        counters().draws += draws;
    }
}
