// The player's look for the world (filtri.h): a copy of the frame and one full-screen pass.
#include "ddrawrhi/filtri.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace DDrawRhi::Filtri
{
    namespace
    {
        // filtri.hlsl's.
        struct Constants
        {
            float metrics[4];
            float gamma[3], colour;
            float black[3], curve;
            float white[3], pivot;
            float corners, glow, dots, tube;
            float share, begins[2], pad;
        };
        static_assert(sizeof(Constants) == 96);

        struct State
        {
            int ready = 0;      // 0 not tried, 1 ready, -1 not to be had
            nvrhi::ShaderHandle vs, ps;
            nvrhi::BindingLayoutHandle layout;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle soft;
            nvrhi::TextureHandle before;        // the frame as it was, of its size and format
            nvrhi::BindingSetHandle set;
            nvrhi::GraphicsPipelineHandle pipeline;
            nvrhi::Format format = nvrhi::Format::UNKNOWN;
        };
        State g;

        bool init()
        {
            if (g.ready)
            {
                return g.ready > 0;
            }
            g.ready = -1;
            nvrhi::IDevice* dev = Context::device();
            g.vs = Rhi::createShader(nvrhi::ShaderType::Vertex, "FilterVS", kFilterVSDxil, kFilterVSSpirv);
            g.ps = Rhi::createShader(nvrhi::ShaderType::Pixel, "FilterPS", kFilterPSDxil, kFilterPSSpirv);
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::All;
            layout.bindings = {
                nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
                nvrhi::BindingLayoutItem::Texture_SRV(0),
                nvrhi::BindingLayoutItem::Sampler(0),
            };
            g.layout = dev->createBindingLayout(layout);
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Constants), "filter", 16));
            g.soft = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            if (!g.vs || !g.ps || !g.layout || !g.constants || !g.soft)
            {
                LOG("Filter: its shaders could not be created");
                return false;
            }
            g.ready = 1;
            return true;
        }

        nvrhi::GraphicsPipelineDesc description()
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = g.vs;
            desc.PS = g.ps;
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.bindingLayouts = {g.layout};
            desc.renderState.rasterState.setCullNone();
            desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
            return desc;
        }

        // The copy's texture for a frame like `t`.
        bool prepare(const nvrhi::TextureDesc& t)
        {
            if (g.before && g.before->getDesc().width == t.width && g.before->getDesc().height == t.height && g.before->getDesc().format == t.format)
            {
                return g.set != nullptr;
            }
            nvrhi::IDevice* dev = Context::device();
            g.set = nullptr;
            g.before = dev->createTexture(nvrhi::TextureDesc().setWidth(t.width).setHeight(t.height).setFormat(t.format).setDebugName("the frame before its filter")
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            if (!g.before)
            {
                if (static uint32_t s_told = 0; s_told != (t.width << 16 | t.height))       // tried again at every frame
                {
                    s_told = t.width << 16 | t.height;
                    LOG("Filter: its {}x{} texture could not be created", t.width, t.height);
                }
                return false;
            }
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, g.constants),
                nvrhi::BindingSetItem::Texture_SRV(0, g.before),
                nvrhi::BindingSetItem::Sampler(0, g.soft),
            };
            g.set = dev->createBindingSet(desc, g.layout);
            return g.set != nullptr;
        }
    }

    void expect(nvrhi::Format target)
    {
        if (init())
        {
            Pipelines::expect(description(), nvrhi::FramebufferInfo().addColorFormat(target));
        }
    }

    bool apply(IDirect3DDevice7* device, const Look& look)
    {
        Device* d = Device::from(device);
        if (!d)
        {
            return false;
        }
        std::scoped_lock lock(Context::lock());
        nvrhi::ITexture* target = d->renderTarget();
        if (!target || !init() || !prepare(target->getDesc()))
        {
            return false;
        }
        nvrhi::IFramebuffer* to = Context::framebuffer(target, nullptr);
        const nvrhi::TextureDesc& t = target->getDesc();
        if (to && (!g.pipeline || g.format != t.format))
        {
            g.pipeline = Pipelines::get(description(), to->getFramebufferInfo());
            g.format = t.format;
        }
        if (!to || !g.pipeline)
        {
            return false;
        }
        const float wide = static_cast<float>(t.width), high = static_cast<float>(t.height);
        Constants c = {{1.0f / wide, 1.0f / high, wide, high}};
        std::copy_n(look.gamma, 3, c.gamma);
        std::copy_n(look.black, 3, c.black);
        std::copy_n(look.white, 3, c.white);
        c.colour = look.colour;
        c.curve = look.curve;
        c.pivot = look.pivot;
        c.corners = look.corners;
        c.glow = look.glow;
        c.dots = look.dots ? std::max(std::floor(high / 720.0f + 0.25f), 1.0f) : 0.0f;
        c.tube = look.tube;
        c.share = look.share;
        // From one repetition of the pattern of their colours (kPattern) to the next.
        const double every = 4.0 * std::max(c.dots, 1.0f);
        c.begins[0] = static_cast<float>(every * std::floor(look.atX / every) - look.atX);
        c.begins[1] = static_cast<float>(every * std::floor(look.atY / every) - look.atY);
        Context::Cmd* cmd = Context::commands();
        cmd->copyTexture(g.before, nvrhi::TextureSlice(), target, nvrhi::TextureSlice());
        cmd->writeBuffer(g.constants, &c, sizeof(c));
        nvrhi::GraphicsState state;
        state.pipeline = g.pipeline;
        state.framebuffer = to;
        state.bindings = {g.set};
        state.viewport.addViewportAndScissorRect(nvrhi::Viewport(wide, high));
        cmd->setGraphicsState(state);
        cmd->draw(nvrhi::DrawArguments().setVertexCount(3));
        return true;
    }
}
