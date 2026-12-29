// GroundMesh's buffers and draws on the NVRHI backend (ground.h).
#include "ddrawrhi/ground.h"
#include "ddrawrhi/bindless.h"
#include "ddrawrhi/bc_encode.h"
#include "ddrawrhi/pixel_ops.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/texture_stream.h"
#include "log.h"
#include "room.h"
#include "rhi/rhi.h"
#include "settings/config/ddraw.h"
#include "settings/config/render.h"

#include <algorithm>
#include <future>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace DDrawRhi::Ground
{
    struct Mesh
    {
        Context::FilledBuffer buffer;
        uint32_t capacity;      // quads
    };

    namespace
    {
        constexpr uint32_t kQuadBytes = 4 * sizeof(DDraw9::Ground::Vertex);
        static_assert(sizeof(DDraw9::Ground::Vertex) == 32);

        // [Render] GroundArrays: one texture array per sheet size and format, a slice per sheet (more arrays of a kind
        // as they fill up). Up to 64M texels an array: 256 sheets of 256x256 or 512x512, 64 of 1024x1024.
        struct SheetArray
        {
            nvrhi::TextureHandle texture;
            nvrhi::TextureHandle shape;     // Ancaria's light: what its sheets show, slice by slice (AncariaPack::reliefOfGround); null: all flat
            uint32_t width = 0, height = 0;
            nvrhi::Format format = nvrhi::Format::UNKNOWN;
            uint32_t mips = 1;
            uint32_t used = 0, capacity = 0;
            uint32_t maxCapacity = 0;   // grown by doubling up to this (made small: most saves use a few dozen sheets)
            std::vector<uint32_t> free; // of the used ones, those given back
            bool room() const { return !free.empty() || used < capacity; }
        };
        constexpr uint32_t kFirstSlices = 32;
        constexpr uint32_t kFirstPictures = 256;    // of Ancaria's sheets (512x512: 358 MB): growing takes a frame longer than it has
        uint32_t g_bc1Sheets = 0, g_bc2Sheets = 0;     // GroundCompression, for the summary

        bool bcSupported()
        {
            static const bool ok = [] {
                const auto need = nvrhi::FormatSupport::Texture | nvrhi::FormatSupport::ShaderSample;
                const bool yes = (Context::device()->queryFormatSupport(nvrhi::Format::BC1_UNORM) & need) == need &&
                    (Context::device()->queryFormatSupport(nvrhi::Format::BC2_UNORM) & need) == need;
                LOG("NVRHI backend: ground: {}", yes ? "sheets block compressed (BC1/BC2)" : "no BC1/BC2 sampling, sheets stay BGRA8");
                return yes;
            }();
            return ok;
        }
        constexpr size_t kMaxArrays = 16;
        constexpr uint64_t kArrayTexels = 64ull << 20;
        std::vector<SheetArray> g_arrays;      // Context lock
        // The next array of Ancaria's sheets, made in the background: so much memory takes some cards tens of milliseconds. The second one is
        // begun with the first, while the place still loads: nearly every place fills it within a second or two of play, and there 358 MB asked
        // for at once came just as the card had begun to draw the world.
        std::future<nvrhi::TextureHandle> g_spare;

        nvrhi::TextureDesc arrayDesc(uint32_t w, uint32_t h, uint32_t slices, nvrhi::Format format, uint32_t mips)
        {
            return nvrhi::TextureDesc().setDimension(nvrhi::TextureDimension::Texture2DArray).setWidth(w).setHeight(h).setArraySize(slices)
                .setFormat(format).setMipLevels(mips).setDebugName("ground sheets").setInitialState(nvrhi::ResourceStates::ShaderResource)
                .setKeepInitialState(true);
        }

        // The shape of the ground's sheets: the game's pixels (256 a side), 64 KB a sheet.
        constexpr uint32_t kShapeSide = 256, kShapePitch = kShapeSide / 4 * 16, kShapeBytes = kShapePitch * kShapeSide / 4;

        nvrhi::TextureHandle shapeArray(uint32_t slices)
        {
            return Context::device()->createTexture(arrayDesc(kShapeSide, kShapeSide, slices, nvrhi::Format::BC5_UNORM, 1).setDebugName("ground shapes"));
        }

        const uint8_t* flatShape()
        {
            static const std::vector<uint8_t> flat = [] {
                std::vector<uint8_t> f(kShapeBytes, uint8_t(0));
                for (size_t i = 0; i < f.size(); i += 8)
                {
                    f[i] = f[i + 1] = 128;      // both ends of a block the middle: 0 (ff.hlsl's shapeOf)
                }
                return f;
            }();
            return flat.data();
        }

        // A place just loaded asks for two hundred sheets in one frame: 300 MB of pixels recorded, and as much again on their way to the card,
        // in a process that has two gigabytes of addresses. Past this much the card takes what is recorded before there is more.
        constexpr uint64_t kWrittenAtOnce = 48ull << 20;
        uint64_t g_written = 0, g_writtenSerial = 0;    // since that submission began; Context lock

        void aboutToWrite(uint64_t bytes)
        {
            if (g_writtenSerial != Context::recordingSerial())
            {
                g_written = 0;
            }
            if (g_written && g_written + bytes > static_cast<uint64_t>(Room::share(8 << 20, kWrittenAtOnce, 8)))
            {
                Context::flush(true);
                g_written = 0;
            }
            g_writtenSerial = Context::recordingSerial();
            g_written += bytes;
        }

        // With a card that has given up once: it is done with everything that reads the arrays before one of them is written.
        void carefully()
        {
            if (Config::ddraw.careful && g_writtenSerial != Context::recordingSerial())
            {
                Context::flush(true);
                g_written = 0;
                g_writtenSerial = Context::recordingSerial();
            }
        }

        // Ancaria's sheets have twice the game's size: up to 716 MB. With them the game takes 2.4 to 2.6 GB of the card at 2560x1440; where
        // Windows has less than that for it they come at the game's size.
        uint32_t firstLevel()
        {
            static const uint32_t level = [] {
                const uint64_t memory = Rhi::videoMemory();
                const uint32_t n = !Rhi::unifiedMemory() && memory && memory < (2600ull << 20) ? 1u : 0u;
                LOG("NVRHI backend: ground: Ancaria's sheets at {}", n ? "the game's size (little video memory)" : "their full size");
                return n;
            }();
            return level;
        }

        uint32_t mipCount(uint32_t w, uint32_t h)
        {
            uint32_t n = 1;
            while ((w | h) > 1)
            {
                w = std::max(1u, w >> 1);
                h = std::max(1u, h >> 1);
                ++n;
            }
            return n;
        }
    }

    PlaceResult placeInArray(IDirect3DDevice7* device, IDirectDrawSurface7* surface, int& group, uint32_t& slice)
    try
    {
        Surface* s = Surface::from(surface);
        if (!Device::from(device) || !s || s->kind() != Surface::Kind::Texture)
        {
            return PlaceResult::Unsupported;
        }
        s->finishLoading();
        // GroundMips: the levels are made here from the pixels (BGRA8 arrays with mip chains); a texture whose pixels
        // can't be read goes into an array without.
        // One of Ancaria's pictures keeps its own size, twice the game's sheet, and the levels it brings; whatever the setting says: without
        // them the light read wrong tiles, black ones and ones from elsewhere (26/12/2026).
        thread_local std::vector<uint8_t> pixels, next, shape;
        const AncariaPack::Picture* picture = nullptr;
        shape.clear();
        const bool mips = (Config::render.groundMips || AncariaPack::present()) && (s->takePicture(pixels, picture, shape) || s->readBgra8(pixels));
        std::scoped_lock lock(Context::lock());
        // With mips the sheet's own GPU texture isn't needed (nor made, for a streamed one): its loaded pixels go.
        nvrhi::ITexture* texture = mips ? nullptr : s->texture();
        if (!mips && (!texture || texture == Context::clearTexture()))
        {
            return PlaceResult::Unsupported;
        }
        const uint32_t skipped = picture && picture->levels > firstLevel() ? firstLevel() : 0;
        nvrhi::TextureDesc d = texture ? texture->getDesc() : nvrhi::TextureDesc().setWidth(picture ? picture->width >> skipped : s->width())
            .setHeight(picture ? picture->height >> skipped : s->height()).setFormat(nvrhi::Format::BGRA8_UNORM);
        // GroundCompression: BC1 without graded alpha, else BC2 (sizes a multiple of 4, and the device samples them). With the light for weak cards in any
        // case: where the card shares the computer's memory the ground takes half the time, and in a world drawn smaller nobody sees it.
        nvrhi::Format arrayFormat = nvrhi::Format::BGRA8_UNORM;
        bool binary = false;
        if (mips && (Config::render.groundCompression || Luce::lighter()) && d.width % 4 == 0 && d.height % 4 == 0 && bcSupported())
        {
            const Bc::Alpha alpha = Bc::classify(pixels.data(), d.width * d.height);
            arrayFormat = alpha == Bc::Alpha::Graded ? nvrhi::Format::BC2_UNORM : nvrhi::Format::BC1_UNORM;
            binary = alpha == Bc::Alpha::Binary;
            ++(alpha == Bc::Alpha::Graded ? g_bc2Sheets : g_bc1Sheets);
        }
        if (mips)
        {
            s->releaseStreamPixels();
        }
        if (d.dimension != nvrhi::TextureDimension::Texture2D || d.width == 0 || d.height == 0)
        {
            return PlaceResult::Unsupported;
        }
        carefully();
        size_t at = g_arrays.size();
        for (size_t i = 0; i < g_arrays.size(); ++i)
        {
            SheetArray& a = g_arrays[i];
            if (a.width == d.width && a.height == d.height && (mips ? a.mips > 1 && a.format == arrayFormat : a.mips == 1 && a.format == d.format) &&
                !a.room() && a.capacity < a.maxCapacity)
            {
                // Full but may grow: twice the slices, the ones there are copied over.
                const uint32_t grown = std::min(a.capacity * 2, a.maxCapacity);
                nvrhi::TextureHandle bigger = Context::device()->createTexture(arrayDesc(a.width, a.height, grown, a.format, a.mips));
                if (bigger)
                {
                    for (uint32_t slice = 0; slice < a.used; ++slice)
                    {
                        for (uint32_t level = 0; level < a.mips; ++level)
                        {
                            nvrhi::TextureSlice t;
                            t.arraySlice = slice;
                            t.mipLevel = level;
                            Context::commands()->copyTexture(bigger, t, a.texture, t);
                        }
                    }
                    Context::forget(a.texture);
                    a.texture = std::move(bigger);
                    if (nvrhi::TextureHandle shapes = a.shape ? shapeArray(grown) : nullptr)
                    {
                        for (uint32_t slice = 0; slice < a.used; ++slice)
                        {
                            nvrhi::TextureSlice t;
                            t.arraySlice = slice;
                            Context::commands()->copyTexture(shapes, t, a.shape, t);
                        }
                        Context::forget(a.shape);
                        a.shape = std::move(shapes);
                    }
                    else if (a.shape)
                    {
                        Context::forget(a.shape);
                        a.shape = nullptr;
                    }
                    a.capacity = grown;
                    LOG("NVRHI backend: ground: sheet array {} grown to {} slices", i + 1, grown);
                }
            }
            if (a.width == d.width && a.height == d.height && (mips ? a.mips > 1 && a.format == arrayFormat : a.mips == 1 && a.format == d.format) &&
                a.room())
            {
                at = i;
                break;
            }
        }
        if (at == g_arrays.size())
        {
            if (g_arrays.size() >= kMaxArrays)
            {
                return PlaceResult::Full;
            }
            SheetArray a;
            a.width = d.width;
            a.height = d.height;
            a.format = mips ? arrayFormat : d.format;
            a.mips = mips ? mipCount(d.width, d.height) : 1;
            if (arrayFormat != nvrhi::Format::BGRA8_UNORM)
            {
                // Block compressed: levels down to 4x4 only (copies of smaller ones aren't whole blocks).
                a.mips = std::max(1u, mipCount(d.width / 4, d.height / 4));
            }
            a.maxCapacity = static_cast<uint32_t>(std::clamp<uint64_t>(kArrayTexels / (uint64_t(d.width) * d.height), 4, 256));
            a.capacity = std::min(a.maxCapacity, picture ? kFirstPictures : kFirstSlices);
            if (g_spare.valid())
            {
                a.texture = g_spare.get();
                if (a.texture)
                {
                    const nvrhi::TextureDesc& made = a.texture->getDesc();
                    if (made.width != d.width || made.height != d.height || made.format != a.format || made.mipLevels != a.mips || made.arraySize != a.capacity)
                    {
                        a.texture = nullptr;
                    }
                }
            }
            // As much at once isn't always to be had: then half as much, down to a few sheets, each array as large as it is made.
            while (!a.texture)
            {
                a.texture = Context::device()->createTexture(arrayDesc(d.width, d.height, a.capacity, a.format, a.mips));
                if (a.texture || a.capacity <= 8)
                {
                    break;
                }
                a.capacity /= 2;
                a.maxCapacity = a.capacity;
            }
            if (!a.texture)
            {
                LOG("NVRHI backend: ground: a {}x{} array of {} sheets could not be created", d.width, d.height, a.capacity);
                return PlaceResult::Unsupported;
            }
            LOG("NVRHI backend: ground: sheet array {} ({}x{}, {} slices, format {}, {} mip levels); video memory: {}", g_arrays.size() + 1,
                d.width, d.height, a.capacity, static_cast<int>(a.format), a.mips, Rhi::memoryNow());
            g_arrays.push_back(std::move(a));
        }
        SheetArray& a = g_arrays[at];
        group = static_cast<int>(at);
        if (a.free.empty())
        {
            slice = a.used++;
        }
        else
        {
            slice = a.free.back();
            a.free.pop_back();
        }
        if (picture && !g_spare.valid() && a.capacity == a.maxCapacity && a.free.empty() && a.used == (g_arrays.size() == 1 ? 1 : a.capacity * 3 / 4) &&
            std::none_of(g_arrays.begin(), g_arrays.end(), [&](const SheetArray& o) {
                return &o != &a && o.width == a.width && o.height == a.height && o.format == a.format && o.mips == a.mips && o.room(); }))
        {
            g_spare = std::async(std::launch::async, [desc = arrayDesc(a.width, a.height, a.capacity, a.format, a.mips).setWaitsForMemory(true)] {
                nvrhi::TextureHandle texture = Context::device()->createTexture(desc);
                LOG("NVRHI backend: ground: the next sheet array is {}; video memory: {}", texture ? "ready" : "not to be had", Rhi::memoryNow());
                return texture; });
        }
        if (shape.size() == kShapeBytes && !a.shape && Config::render.luce)
        {
            a.shape = shapeArray(a.capacity);
            for (uint32_t other = 0; a.shape && other < a.used; ++other)
            {
                Context::commands()->writeTexture(a.shape, other, 0, flatShape(), kShapePitch);
            }
        }
        if (a.shape)
        {
            Context::commands()->writeTexture(a.shape, slice, 0, shape.size() == kShapeBytes ? shape.data() : flatShape(), kShapePitch);
        }
        if (a.mips > 1)
        {
            uint32_t w = d.width, h = d.height;
            aboutToWrite(uint64_t(w) * h * 4 * 4 / 3);
            thread_local std::vector<uint8_t> blocks;
            const auto write = [&](uint32_t level, const uint8_t* from) {
                if (a.format == nvrhi::Format::BGRA8_UNORM)
                {
                    Context::commands()->writeTexture(a.texture, slice, level, from, size_t(w) * 4);
                    return;
                }
                const bool bc2 = a.format == nvrhi::Format::BC2_UNORM;
                const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, bytes = bc2 ? 16 : 8;
                blocks.resize(size_t(bw) * bh * bytes);
                if (bc2)
                {
                    Bc::encodeBc2(from, w, h, blocks.data());
                }
                else
                {
                    Bc::encodeBc1(from, w, h, blocks.data(), binary);
                }
                Context::commands()->writeTexture(a.texture, slice, level, blocks.data(), size_t(bw) * bytes);
            };
            const uint32_t given = picture ? picture->levels - skipped : 1;
            const uint8_t* from = pixels.data();
            for (uint32_t level = 0; level < skipped; ++level)
            {
                from += size_t(picture->width >> level) * (picture->height >> level) * 4;
            }
            write(0, from);
            for (uint32_t level = 1; level < a.mips; ++level)
            {
                const uint32_t nw = std::max(1u, w >> 1), nh = std::max(1u, h >> 1);
                if (level < given)
                {
                    from += size_t(w) * h * 4;
                }
                else
                {
                    next.resize(size_t(nw) * nh * 4);
                    Pixels::halve(from, w, h, next.data());     // [Render] GroundMips
                    pixels.swap(next);
                    from = pixels.data();
                }
                w = nw;
                h = nh;
                write(level, from);
            }
            return PlaceResult::Ok;
        }
        nvrhi::TextureSlice to;
        to.arraySlice = slice;
        to.width = d.width;
        to.height = d.height;
        nvrhi::TextureSlice from;
        from.width = d.width;
        from.height = d.height;
        Context::commands()->copyTexture(a.texture, to, texture, from);
        return PlaceResult::Ok;
    }
    catch (const std::bad_alloc&)
    {
        TextureStream::noRoom();
        return PlaceResult::Unsupported;
    }

    void freeInArray(int group, uint32_t slice)
    {
        std::scoped_lock lock(Context::lock());
        if (group >= 0 && static_cast<size_t>(group) < g_arrays.size() && slice < g_arrays[static_cast<size_t>(group)].used)
        {
            g_arrays[static_cast<size_t>(group)].free.push_back(slice);
        }
    }

    bool loading(IDirect3DDevice7* device, IDirectDrawSurface7* surface)
    {
        const Surface* s = Surface::from(surface);
        return Device::from(device) && s && s->pending();
    }

    void resetArrays()
    {
        std::scoped_lock lock(Context::lock());
        for (SheetArray& a : g_arrays)
        {
            a.used = 0;     // the arrays stay, emptied
            a.free.clear();
        }
    }

    bool arrayMips(int group)
    {
        return group >= 0 && static_cast<size_t>(group) < g_arrays.size() && g_arrays[static_cast<size_t>(group)].mips > 1;
    }

    nvrhi::ITexture* arrayTexture(int group)
    {
        return group >= 0 && static_cast<size_t>(group) < g_arrays.size() ? g_arrays[static_cast<size_t>(group)].texture.Get() : nullptr;
    }

    nvrhi::ITexture* arrayShape(int group)
    {
        return group >= 0 && static_cast<size_t>(group) < g_arrays.size() ? g_arrays[static_cast<size_t>(group)].shape.Get() : nullptr;
    }

    std::string arraysSummary()
    {
        std::scoped_lock lock(Context::lock());
        uint32_t sheets = 0;
        for (const SheetArray& a : g_arrays)
        {
            sheets += a.used - static_cast<uint32_t>(a.free.size());
        }
        return g_bc1Sheets + g_bc2Sheets ? Fmt::format("{} arrays / {} sheets ({} BC1, {} BC2)", g_arrays.size(), sheets, g_bc1Sheets, g_bc2Sheets)
            : Fmt::format("{} arrays / {} sheets", g_arrays.size(), sheets);
    }

    bool available(IDirect3DDevice7* device)
    {
        return Device::from(device) != nullptr;
    }

    bool bindless(IDirect3DDevice7* device)
    {
        const Device* dev = Device::from(device);
        return Config::render.groundBindless && dev && dev->bindlessTextures();
    }

    bool textureSlot(IDirect3DDevice7* device, IDirectDrawSurface7* surface, uint32_t& slot)
    {
        Surface* s = Surface::from(surface);
        if (!bindless(device) || !s || s->kind() != Surface::Kind::Texture)
        {
            return false;
        }
        s->finishLoading();     // the ground doesn't wait for a streamed texture on the screen
        std::scoped_lock lock(Context::lock());
        nvrhi::ITexture* texture = s->texture();
        if (!texture || texture == Context::clearTexture())
        {
            return false;
        }
        slot = Bindless::texture(texture);
        return slot != 0;       // 0 is the white texture: the table is full
    }

    Mesh* createMesh(IDirect3DDevice7* device, uint32_t capacity)
    {
        if (!Device::from(device) || !capacity)
        {
            return nullptr;
        }
        std::scoped_lock lock(Context::lock());
        // Appended to, never over quads a draw in flight reads (GroundMesh makes a new mesh when it outgrows one), so
        // on unified memory the quads are written straight into the buffer.
        Context::FilledBuffer buffer = Context::createFilledBuffer(nvrhi::BufferDesc().setByteSize(uint64_t(capacity) * kQuadBytes)
            .setIsVertexBuffer(true).setDebugName("ground quads").setInitialState(nvrhi::ResourceStates::VertexBuffer)
            .setKeepInitialState(true));     // only written ranges are drawn
        if (!buffer.buffer)
        {
            LOG("NVRHI backend: ground: a buffer for {} quads could not be created", capacity);
            return nullptr;
        }
        return new Mesh{buffer, capacity};
    }

    void releaseMesh(Mesh* mesh)
    {
        if (mesh)
        {
            std::scoped_lock lock(Context::lock());
            delete mesh;        // NVRHI keeps the buffer until the GPU is done with it
        }
    }

    bool write(IDirect3DDevice7* device, Mesh* mesh, uint32_t first, const DDraw9::Ground::Vertex* vertices, uint32_t count)
    {
        if (!Device::from(device) || !mesh || first + count > mesh->capacity)
        {
            return false;
        }
        if (!count)
        {
            return true;
        }
        std::scoped_lock lock(Context::lock());
        Context::fill(mesh->buffer, vertices, size_t(count) * kQuadBytes, uint64_t(first) * kQuadBytes);
        return true;
    }

    bool draw(IDirect3DDevice7* device, Mesh* mesh, const DDraw9::Ground::Draw& d)
    {
        Device* dev = Device::from(device);
        nvrhi::ITexture* arrays[2] = {arrayTexture(d.arrays[0]), arrayTexture(d.arrays[1])};
        nvrhi::ITexture* shapes[2] = {arrayShape(d.arrays[0]), arrayShape(d.arrays[1])};
        if (d.arrays[0] >= 0 && !arrays[0])
        {
            return false;
        }
        return dev && mesh && dev->drawGround(mesh->buffer.buffer, d.firstQuad, d.quads, d.scale, d.offsetX, d.offsetY, d.z,
            d.onePass, arrays, arrayMips(d.arrays[0]) || arrayMips(d.arrays[1]) ? std::max(1, Config::render.groundAnisotropy) : 0, shapes);
    }
}
