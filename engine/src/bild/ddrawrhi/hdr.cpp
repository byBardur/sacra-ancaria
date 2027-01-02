#include "ddrawrhi/hdr.h"

#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "settings/config/display.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace DDrawRhi::Hdr
{
    namespace
    {
        // hdr.hlsl's constants; the first ones are blit.hlsl's.
        struct Constants
        {
            float dst[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
            float src[4] = {0.0f, 0.0f, 1.0f, 1.0f};
            float texels[2] = {1.0f, 1.0f};
            float white = 0.0f, peak = 0.0f;
            float depth = 0.0f, lit = 0.0f;
            float pop = 0.0f, pad = 0.0f;
        };
        static_assert(sizeof(Constants) % 16 == 0);

        // Context lock.
        nvrhi::TextureHandle g_world;
        Light g_next;

        // The render thread's.
        struct Painter
        {
            int ready = 0;      // 0 not tried, 1 ready, -1 not to be had
            nvrhi::ShaderHandle vs, ps;
            nvrhi::BindingLayoutHandle layout;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle smooth, nearest;
            nvrhi::GraphicsPipelineHandle pipeline;
            nvrhi::Format format = nvrhi::Format::UNKNOWN;
            struct Set
            {
                nvrhi::ITexture* source;
                nvrhi::ITexture* beyond;
                nvrhi::ITexture* world;
                nvrhi::BindingSetHandle set;
            };
            std::vector<Set> sets;
        };
        Painter g_painter;
        PaintedFn g_painted = nullptr;

        bool init(nvrhi::IFramebuffer* to)
        {
            Painter& p = g_painter;
            nvrhi::IDevice* dev = Rhi::device();
            if (!p.ready)
            {
                p.ready = -1;
                p.vs = Rhi::createShader(nvrhi::ShaderType::Vertex, "vsMain", kHdrVSDxil, kHdrVSSpirv);
                p.ps = Rhi::createShader(nvrhi::ShaderType::Pixel, "psHdr", kHdrPSDxil, kHdrPSSpirv);
                nvrhi::BindingLayoutDesc layout;
                layout.visibility = nvrhi::ShaderType::All;
                layout.bindings = {
                    nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
                    nvrhi::BindingLayoutItem::Texture_SRV(0),
                    nvrhi::BindingLayoutItem::Texture_SRV(1),
                    nvrhi::BindingLayoutItem::Texture_SRV(2),
                    nvrhi::BindingLayoutItem::Sampler(0),
                    nvrhi::BindingLayoutItem::Sampler(1),
                };
                p.layout = dev->createBindingLayout(layout);
                p.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Constants), "DDrawRhi HDR", 16));
                p.smooth = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
                p.nearest = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
                if (!p.vs || !p.ps || !p.layout || !p.constants || !p.smooth || !p.nearest)
                {
                    LOG("HDR: its shaders could not be created");
                    return false;
                }
                p.ready = 1;
            }
            if (p.ready < 0)
            {
                return false;
            }
            const nvrhi::FramebufferInfoEx& info = to->getFramebufferInfo();
            if (!p.pipeline || p.format != info.colorFormats[0])
            {
                nvrhi::GraphicsPipelineDesc desc;
                desc.VS = p.vs;
                desc.PS = p.ps;
                desc.primType = nvrhi::PrimitiveType::TriangleList;
                desc.bindingLayouts = {p.layout};
                desc.renderState.rasterState.setCullNone();
                desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
                p.pipeline = Pipelines::get(desc, info);
                p.format = info.colorFormats[0];
            }
            return p.pipeline != nullptr;
        }
    }

    float most()
    {
        const Rhi::Hdr monitor = Rhi::hdr();
        return monitor.on ? std::max(monitor.peak / monitor.white, 1.0f) : 0.0f;
    }

    void world(IDirect3DDevice7* device)
    {
        Device* d = Device::from(device);
        if (!d)
        {
            return;
        }
        std::scoped_lock lock(Context::lock());
        nvrhi::ITexture* beyond = Luce::beyond();
        nvrhi::ITexture* frame = d->renderTarget();
        if (!beyond || !frame)
        {
            return;
        }
        const nvrhi::TextureDesc& t = frame->getDesc();
        if (!g_world || g_world->getDesc().width != t.width || g_world->getDesc().height != t.height || g_world->getDesc().format != t.format)
        {
            g_world = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(t.width).setHeight(t.height).setFormat(t.format)
                .setDebugName("the world without the interface").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            if (!g_world)
            {
                return;
            }
        }
        Context::commands()->copyTexture(g_world, nvrhi::TextureSlice(), frame, nvrhi::TextureSlice());
        g_next = {beyond, g_world};
    }

    Light take()
    {
        return std::exchange(g_next, {});
    }

    void paint(nvrhi::ICommandList* cmd, nvrhi::IFramebuffer* to, const nvrhi::Viewport& place, nvrhi::ITexture* source, const float uv[4],
        const float texels[2], const Light& light, const Rhi::Hdr& monitor)
    {
        if (!init(to))
        {
            return;
        }
        Painter& p = g_painter;
        nvrhi::ITexture* beyond = light.beyond && light.world ? light.beyond.Get() : Context::clearTexture();
        nvrhi::ITexture* world = light.beyond && light.world ? light.world.Get() : Context::clearTexture();
        const auto same = [&](const Painter::Set& s) { return s.source == source && s.beyond == beyond && s.world == world; };
        auto set = std::find_if(p.sets.begin(), p.sets.end(), same);
        if (set == p.sets.end())
        {
            // They hold on to their textures: those of another resolution go with the first of the new one.
            const auto other = [&](const Painter::Set& s) { return s.source->getDesc().width != source->getDesc().width || s.source->getDesc().height != source->getDesc().height; };
            if (p.sets.size() >= 12 || std::any_of(p.sets.begin(), p.sets.end(), other))
            {
                p.sets.clear();
            }
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, p.constants),
                nvrhi::BindingSetItem::Texture_SRV(0, source),
                nvrhi::BindingSetItem::Texture_SRV(1, beyond),
                nvrhi::BindingSetItem::Texture_SRV(2, world),
                nvrhi::BindingSetItem::Sampler(0, p.smooth),
                nvrhi::BindingSetItem::Sampler(1, p.nearest),
            };
            p.sets.push_back({source, beyond, world, Rhi::device()->createBindingSet(desc, p.layout)});
            set = p.sets.end() - 1;
        }
        Constants c;
        std::copy(uv, uv + 4, c.src);
        std::copy(texels, texels + 2, c.texels);
        c.white = monitor.white;
        c.peak = monitor.peak;
        c.pop = std::clamp(Config::display.hdrPop, 0, 100) / 100.0f;
        c.lit = light.beyond && light.world ? 1.0f : 0.0f;
        cmd->writeBuffer(p.constants, &c, sizeof(c));
        nvrhi::GraphicsState state;
        state.pipeline = p.pipeline;
        state.framebuffer = to;
        state.bindings = {set->set};
        state.viewport.addViewportAndScissorRect(place);
        cmd->setGraphicsState(state);
        cmd->draw(nvrhi::DrawArguments().setVertexCount(6));
    }

    void onPainted(PaintedFn fn)
    {
        g_painted = fn;
    }

    void painted(nvrhi::ICommandList* cmd, nvrhi::ITexture* back)
    {
        if (g_painted)
        {
            g_painted(cmd, back);
        }
    }
}
