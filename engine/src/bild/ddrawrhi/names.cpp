#include "ddrawrhi/names.h"

#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/pipelines.h"
#include "ddrawrhi/surface.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/names_shaders.inc"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <mutex>

namespace DDrawRhi::Names
{
    namespace
    {
        // names.hlsl's.
        struct Constants
        {
            float scale[2], texel[2];
            float unit;
        };
        enum Kind : uint32_t { Band, Edge, Letter, Whole };
        struct Instance
        {
            float place[4];
            uint16_t cell[4];
            uint32_t color;
            uint32_t kind;
        };
        static_assert(sizeof(Instance) == 32);

        // Those one after the other that need the same page.
        struct Run
        {
            nvrhi::ITexture* page;
            uint32_t first, count;
        };

        // Context lock.
        struct State
        {
            int ready = 0;              // 0 not tried, 1 ready, -1 not to be had
            nvrhi::ShaderHandle vs, ps;
            nvrhi::InputLayoutHandle inputs;
            nvrhi::BindingLayoutHandle layout;
            nvrhi::SamplerHandle sampler;
            nvrhi::GraphicsPipelineHandle pipeline;
            nvrhi::Format format = nvrhi::Format::UNKNOWN;
            std::vector<std::pair<nvrhi::ITexture*, nvrhi::BindingSetHandle>> sets;     // they hold on to their pages

            const std::vector<Quad>* quads = nullptr;       // draw's
            Look look = {};
            std::vector<Instance> all;
            std::vector<Run> runs;
            std::vector<std::pair<IDirectDrawSurface7*, nvrhi::ITexture*>> pages, own;      // of this frame; of one name
        };
        State g;

        nvrhi::ITexture* textureOf(IDirectDrawSurface7* page)
        {
            const auto known = std::find_if(g.pages.begin(), g.pages.end(), [&](const auto& p) { return p.first == page; });
            if (known != g.pages.end())
            {
                return known->second;
            }
            Surface* surface = Surface::from(page);
            nvrhi::ITexture* texture = surface ? surface->texture() : nullptr;
            g.pages.emplace_back(page, texture ? texture : Context::clearTexture());
            return g.pages.back().second;
        }

        nvrhi::IBindingSet* setOf(nvrhi::ITexture* page)
        {
            const auto known = std::find_if(g.sets.begin(), g.sets.end(), [&](const auto& s) { return s.first == page; });
            if (known != g.sets.end())
            {
                return known->second;
            }
            if (g.sets.size() >= 24)        // the pages of another size or language
            {
                g.sets.clear();
            }
            nvrhi::BindingSetDesc desc;
            desc.bindings = {nvrhi::BindingSetItem::PushConstants(0, sizeof(Constants)), nvrhi::BindingSetItem::Texture_SRV(0, page),
                nvrhi::BindingSetItem::Sampler(0, g.sampler)};
            g.sets.emplace_back(page, Context::device()->createBindingSet(desc, g.layout));
            return g.sets.back().second;
        }

        // `page` null: whatever comes with the others.
        void add(const Quad& q, Kind kind, uint32_t color, nvrhi::ITexture* page)
        {
            if (g.runs.empty() || (page && g.runs.back().page && g.runs.back().page != page))
            {
                g.runs.push_back({page, static_cast<uint32_t>(g.all.size()), 0});
            }
            Run& run = g.runs.back();
            run.page = run.page ? run.page : page;
            ++run.count;
            const auto part = [](float x) { return static_cast<uint16_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 65535.0f)); };
            g.all.push_back({{q.x0, q.y0, q.x1, q.y1}, {part(page ? q.u0 : 0.0f), part(page ? q.v0 : 0.0f), part(page ? q.u1 : 1.0f), part(page ? q.v1 : 1.0f)}, color, kind});
        }

        uint32_t fainter(uint32_t color, float by)
        {
            return (color & 0xFFFFFF) | static_cast<uint32_t>(std::lround(static_cast<float>(color >> 24) * std::clamp(by, 0.0f, 1.0f))) << 24;
        }

        // In the game's order, name by name: its band, the edges of its letters, and only then the letters, or one's edge lay on the next.
        void arrange(const std::vector<Quad>& quads)
        {
            g.all.clear();
            g.runs.clear();
            g.pages.clear();
            for (size_t from = 0, to; from < quads.size(); from = to)
            {
                size_t letters = from;
                if (const Quad& q = quads[from]; q.whole)
                {
                    to = from + 1;
                    if (nvrhi::ITexture* const picture = q.page ? textureOf(q.page) : q.sheet)
                    {
                        add(q, Whole, q.color, picture);
                    }
                    continue;
                }
                if (!quads[from].page)
                {
                    ++letters;
                    if (const uint32_t color = fainter(quads[from].color, g.look.band); color >> 24)
                    {
                        add(quads[from], Band, color, nullptr);
                    }
                }
                g.own.clear();
                for (to = letters; to < quads.size() && quads[to].page && !quads[to].whole; ++to)
                {
                    if (std::none_of(g.own.begin(), g.own.end(), [&](const auto& p) { return p.first == quads[to].page; }))
                    {
                        g.own.emplace_back(quads[to].page, textureOf(quads[to].page));
                    }
                }
                const auto each = [&](const auto& page, Kind kind) {
                    for (size_t i = letters; i < to; ++i)
                    {
                        if (const uint32_t color = kind == Letter ? quads[i].color : fainter(quads[i].color & 0xFF000000, g.look.edge); quads[i].page == page.first && color >> 24)
                        {
                            add(quads[i], kind, color, page.second);
                        }
                    }
                };
                for (auto page = g.own.begin(); page != g.own.end(); ++page)
                {
                    each(*page, Edge);
                }
                for (auto page = g.own.rbegin(); page != g.own.rend(); ++page)      // the page at hand first
                {
                    each(*page, Letter);
                }
            }
        }

        void paint(nvrhi::ITexture* target)
        {
            arrange(*g.quads);
            Context::Upload data;
            if (g.all.empty() || !Context::upload(static_cast<uint32_t>(g.all.size() * sizeof(Instance)), data))
            {
                return;
            }
            std::memcpy(data.data, g.all.data(), g.all.size() * sizeof(Instance));
            nvrhi::IFramebuffer* frame = Context::framebuffer(target, nullptr);
            const nvrhi::FramebufferInfoEx& info = frame->getFramebufferInfo();
            if (!g.pipeline || g.format != info.colorFormats[0])
            {
                nvrhi::GraphicsPipelineDesc desc;
                desc.VS = g.vs;
                desc.PS = g.ps;
                desc.inputLayout = g.inputs;
                desc.primType = nvrhi::PrimitiveType::TriangleList;
                desc.bindingLayouts = {g.layout};
                desc.renderState.rasterState.setCullNone();
                desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
                desc.renderState.blendState.targets[0].setBlendEnable(true).setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                    .setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
                g.pipeline = Pipelines::get(desc, info);
                g.format = info.colorFormats[0];
            }
            if (!g.pipeline)
            {
                return;
            }
            const float width = static_cast<float>(target->getDesc().width), height = static_cast<float>(target->getDesc().height);
            Context::Cmd* cmd = Context::commands();
            cmd->mark("the names over the world");
            for (const Run& run : g.runs)
            {
                nvrhi::ITexture* page = run.page ? run.page : Context::clearTexture();
                nvrhi::GraphicsState state;
                state.pipeline = g.pipeline;
                state.framebuffer = frame;
                state.bindings = {setOf(page)};
                state.vertexBuffers = {nvrhi::VertexBufferBinding().setBuffer(data.buffer).setSlot(0).setOffset(data.offset)};
                state.viewport.addViewportAndScissorRect(nvrhi::Viewport(width, height));
                cmd->setGraphicsState(state);
                const Constants constants = {{2.0f / width, 2.0f / height}, {1.0f / static_cast<float>(page->getDesc().width), 1.0f / static_cast<float>(page->getDesc().height)},
                    g.look.unit};
                cmd->setPushConstants(&constants, sizeof(constants));
                cmd->draw(nvrhi::DrawArguments().setVertexCount(6).setInstanceCount(run.count).setStartInstanceLocation(run.first));
            }
            cmd->mark(nullptr);
        }
    }

    bool ready()
    {
        if (g.ready)
        {
            return g.ready > 0;
        }
        std::scoped_lock lock(Context::lock());
        g.ready = -1;
        nvrhi::IDevice* dev = Context::device();
        if (!dev || dev->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
        {
            return false;
        }
        using F = nvrhi::Format;
        const auto input = [](const char* name, F format, uint32_t offset) {
            return nvrhi::VertexAttributeDesc().setName(name).setFormat(format).setOffset(offset).setElementStride(sizeof(Instance)).setIsInstanced(true);
        };
        const nvrhi::VertexAttributeDesc inputs[] = {input("PLACE", F::RGBA32_FLOAT, offsetof(Instance, place)), input("CELL", F::RGBA16_UNORM, offsetof(Instance, cell)),
            input("DIFFUSE", F::R32_UINT, offsetof(Instance, color)), input("KIND", F::R32_UINT, offsetof(Instance, kind))};
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::All;
        layout.bindings = {nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Constants)), nvrhi::BindingLayoutItem::Texture_SRV(0), nvrhi::BindingLayoutItem::Sampler(0)};
        g.vs = Rhi::createShader(nvrhi::ShaderType::Vertex, "vsMain", kNamesVSDxil, kNamesVSSpirv);
        g.ps = Rhi::createShader(nvrhi::ShaderType::Pixel, "psMain", kNamesPSDxil, kNamesPSSpirv);
        g.inputs = dev->createInputLayout(inputs, static_cast<uint32_t>(std::size(inputs)));
        g.layout = dev->createBindingLayout(layout);
        g.sampler = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
        if (!g.vs || !g.ps || !g.inputs || !g.layout || !g.sampler)
        {
            LOG("Names over the world: their shaders could not be created; the game draws them");
            return false;
        }
        g.ready = 1;
        return true;
    }

    void draw(IDirect3DDevice7* device, const std::vector<Quad>& quads, const Look& look)
    {
        std::scoped_lock lock(Context::lock());
        g.quads = &quads;
        g.look = look;
        over(device, &paint);
        g.quads = nullptr;
    }
}
