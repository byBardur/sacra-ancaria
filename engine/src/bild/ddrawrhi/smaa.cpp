// SMAA 1x on the NVRHI backend (smaa.h): three full-screen passes with the shaders of shaders/smaa.hlsl and the lookup
// textures of src/bild/ddraw9/smaa (AreaTex.h, SearchTex.h).
#include "ddrawrhi/smaa.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/smaa_shaders.inc"
#include "ddraw9/smaa/AreaTex.h"
#include "ddraw9/smaa/SearchTex.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <mutex>

namespace DDrawRhi::Smaa
{
    namespace
    {
        constexpr int kPresets = 3;

        struct State
        {
            int ready = 0;      // 0 not tried, 1 ready, -1 unavailable
            nvrhi::ShaderHandle edgeVS, blendVS, blendPS;
            nvrhi::ShaderHandle edgePS[kPresets], weightVS[kPresets], weightPS[kPresets];
            nvrhi::BindingLayoutHandle layout;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle linear, point;
            nvrhi::TextureHandle area, search;
            bool lookupsUploaded = false;

            // Per render target size and format.
            uint32_t width = 0, height = 0;
            nvrhi::Format format = nvrhi::Format::UNKNOWN;
            nvrhi::TextureHandle color, edges[2], weights[2];       // this frame's and the last one's
            nvrhi::FramebufferHandle edgesFb[2], weightsFb[2];
            int now = 0;
            nvrhi::GraphicsPipelineHandle edgePipeline[kPresets], weightPipeline[kPresets], blendPipeline;
            nvrhi::BindingSetHandle edgeSet[2], weightSet[2], blendSet[2];
            nvrhi::ITexture* blendTarget = nullptr;
            nvrhi::ITexture* only = nullptr;            // edgeSet's and weightSet's: where edges are looked for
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
            using T = nvrhi::ShaderType;
            g.edgeVS = Rhi::createShader(T::Vertex, "EdgeVS", kSmaaEdgeVSDxil, kSmaaEdgeVSSpirv);
            g.blendVS = Rhi::createShader(T::Vertex, "BlendVS", kSmaaBlendVSDxil, kSmaaBlendVSSpirv);
            g.blendPS = Rhi::createShader(T::Pixel, "BlendPS", kSmaaBlendPSDxil, kSmaaBlendPSSpirv);
            g.edgePS[0] = Rhi::createShader(T::Pixel, "EdgePS", kSmaaEdgePSLowDxil, kSmaaEdgePSLowSpirv);
            g.edgePS[1] = Rhi::createShader(T::Pixel, "EdgePS", kSmaaEdgePSMediumDxil, kSmaaEdgePSMediumSpirv);
            g.edgePS[2] = Rhi::createShader(T::Pixel, "EdgePS", kSmaaEdgePSHighDxil, kSmaaEdgePSHighSpirv);
            g.weightVS[0] = Rhi::createShader(T::Vertex, "WeightVS", kSmaaWeightVSLowDxil, kSmaaWeightVSLowSpirv);
            g.weightVS[1] = Rhi::createShader(T::Vertex, "WeightVS", kSmaaWeightVSMediumDxil, kSmaaWeightVSMediumSpirv);
            g.weightVS[2] = Rhi::createShader(T::Vertex, "WeightVS", kSmaaWeightVSHighDxil, kSmaaWeightVSHighSpirv);
            g.weightPS[0] = Rhi::createShader(T::Pixel, "WeightPS", kSmaaWeightPSLowDxil, kSmaaWeightPSLowSpirv);
            g.weightPS[1] = Rhi::createShader(T::Pixel, "WeightPS", kSmaaWeightPSMediumDxil, kSmaaWeightPSMediumSpirv);
            g.weightPS[2] = Rhi::createShader(T::Pixel, "WeightPS", kSmaaWeightPSHighDxil, kSmaaWeightPSHighSpirv);
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::All;
            layout.bindings = {
                nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
                nvrhi::BindingLayoutItem::Texture_SRV(0),
                nvrhi::BindingLayoutItem::Texture_SRV(1),
                nvrhi::BindingLayoutItem::Texture_SRV(2),
                nvrhi::BindingLayoutItem::Texture_SRV(3),
                nvrhi::BindingLayoutItem::Texture_SRV(4),
                nvrhi::BindingLayoutItem::Sampler(0),
                nvrhi::BindingLayoutItem::Sampler(1),
            };
            g.layout = dev->createBindingLayout(layout);
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(32, "smaa", 64));
            g.linear = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.point = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.area = dev->createTexture(nvrhi::TextureDesc().setWidth(AREATEX_WIDTH).setHeight(AREATEX_HEIGHT)
                .setFormat(nvrhi::Format::RG8_UNORM).setDebugName("smaa area").setInitialState(nvrhi::ResourceStates::ShaderResource)
                .setKeepInitialState(true));
            g.search = dev->createTexture(nvrhi::TextureDesc().setWidth(SEARCHTEX_WIDTH).setHeight(SEARCHTEX_HEIGHT)
                .setFormat(nvrhi::Format::R8_UNORM).setDebugName("smaa search").setInitialState(nvrhi::ResourceStates::ShaderResource)
                .setKeepInitialState(true));
            bool ok = g.edgeVS && g.blendVS && g.blendPS && g.layout && g.constants && g.linear && g.point && g.area && g.search;
            for (int i = 0; i < kPresets; ++i)
            {
                ok = ok && g.edgePS[i] && g.weightVS[i] && g.weightPS[i];
            }
            if (!ok)
            {
                LOG("NVRHI backend: SMAA: creating its shaders or textures failed");
                return false;
            }
            g.ready = 1;
            LOG("NVRHI backend: SMAA ready");
            return true;
        }

        constexpr nvrhi::Format kEdges = nvrhi::Format::RG8_UNORM, kWeights = nvrhi::Format::RGBA8_UNORM;

        nvrhi::GraphicsPipelineDesc description(nvrhi::IShader* vs, nvrhi::IShader* ps)
        {
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = vs;
            desc.PS = ps;
            desc.primType = nvrhi::PrimitiveType::TriangleList;
            desc.bindingLayouts = {g.layout};
            desc.renderState.rasterState.setCullNone();
            desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
            return desc;
        }

        nvrhi::BindingSetHandle bindings(nvrhi::ITexture* t0, nvrhi::ITexture* t1, nvrhi::ITexture* t2 = Context::whiteTexture(),
            nvrhi::ITexture* t3 = Context::whiteTexture(), nvrhi::ITexture* t4 = Context::whiteTexture())
        {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, g.constants),
                nvrhi::BindingSetItem::Texture_SRV(0, t0),
                nvrhi::BindingSetItem::Texture_SRV(1, t1),
                nvrhi::BindingSetItem::Texture_SRV(2, t2),
                nvrhi::BindingSetItem::Texture_SRV(3, t3),
                nvrhi::BindingSetItem::Texture_SRV(4, t4),
                nvrhi::BindingSetItem::Sampler(0, g.linear),
                nvrhi::BindingSetItem::Sampler(1, g.point),
            };
            return Context::device()->createBindingSet(desc, g.layout);
        }

        void look(nvrhi::ITexture* only)
        {
            for (int i = 0; i < 2; ++i)
            {
                g.edgeSet[i] = bindings(g.color, only, g.edges[1 - i]);
                g.weightSet[i] = bindings(g.edges[i], g.area, g.search, g.weights[1 - i], only);
            }
            g.only = only;
        }

        // The per-size textures, pipelines and bindings for `target`.
        bool prepare(nvrhi::ITexture* target, nvrhi::ITexture* only)
        {
            const nvrhi::TextureDesc& t = target->getDesc();
            if (g.width == t.width && g.height == t.height && g.format == t.format && g.blendTarget == target && g.only != only)
            {
                look(only);
            }
            if (g.width == t.width && g.height == t.height && g.format == t.format && g.blendTarget == target)
            {
                return true;
            }
            nvrhi::IDevice* dev = Context::device();
            auto rt = [&](nvrhi::Format format, const char* name, bool renderTarget) {
                return dev->createTexture(nvrhi::TextureDesc().setWidth(t.width).setHeight(t.height).setFormat(format)
                    .setIsRenderTarget(renderTarget).setDebugName(name)
                    .setInitialState(renderTarget ? nvrhi::ResourceStates::RenderTarget : nvrhi::ResourceStates::ShaderResource)
                    .setKeepInitialState(true));
            };
            for (nvrhi::ITexture* old : {g.color.Get(), g.edges[0].Get(), g.edges[1].Get(), g.weights[0].Get(), g.weights[1].Get()})
            {
                if (old)
                {
                    Context::forget(old);
                }
            }
            g.color = rt(t.format, "smaa color", false);
            for (int i = 0; i < 2; ++i)
            {
                g.edges[i] = rt(kEdges, "smaa edges", true);
                g.weights[i] = rt(kWeights, "smaa weights", true);
            }
            if (!g.color || !g.edges[0] || !g.edges[1] || !g.weights[0] || !g.weights[1])
            {
                if (static uint32_t s_told = 0; s_told != (t.width << 16 | t.height))      // tried again at every frame
                {
                    s_told = t.width << 16 | t.height;
                    LOG("NVRHI backend: SMAA: its {}x{} textures could not be created", t.width, t.height);
                }
                g.width = g.height = 0;
                return false;
            }
            Context::Cmd* cmd = Context::commands();
            for (int i = 0; i < 2; ++i)
            {
                g.edgesFb[i] = dev->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(g.edges[i]));
                g.weightsFb[i] = dev->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(g.weights[i]));
                cmd->clearTextureFloat(g.edges[i], nvrhi::AllSubresources, nvrhi::Color(0.0f));
                cmd->clearTextureFloat(g.weights[i], nvrhi::AllSubresources, nvrhi::Color(0.0f));
                g.blendSet[i] = bindings(g.color, g.weights[i]);
            }
            for (int i = 0; i < kPresets; ++i)
            {
                g.edgePipeline[i] = Pipelines::get(description(g.edgeVS, g.edgePS[i]), g.edgesFb[0]->getFramebufferInfo());
                g.weightPipeline[i] = Pipelines::get(description(g.weightVS[i], g.weightPS[i]), g.weightsFb[0]->getFramebufferInfo());
            }
            g.blendPipeline = Pipelines::get(description(g.blendVS, g.blendPS), Context::framebuffer(target, nullptr)->getFramebufferInfo());
            look(only);
            g.width = t.width;
            g.height = t.height;
            g.format = t.format;
            g.blendTarget = target;
            return true;
        }

        void pass(Context::Cmd* cmd, nvrhi::IGraphicsPipeline* pso, nvrhi::IFramebuffer* fb, nvrhi::IBindingSet* set)
        {
            nvrhi::GraphicsState state;
            state.pipeline = pso;
            state.framebuffer = fb;
            state.bindings = {set};
            state.viewport.addViewportAndScissorRect(nvrhi::Viewport(static_cast<float>(g.width), static_cast<float>(g.height)));
            cmd->setGraphicsState(state);
            cmd->draw(nvrhi::DrawArguments().setVertexCount(3));
        }
    }

    void expect(nvrhi::Format target)
    {
        if (!init())
        {
            return;
        }
        for (int i = 0; i < kPresets; ++i)
        {
            Pipelines::expect(description(g.edgeVS, g.edgePS[i]), nvrhi::FramebufferInfo().addColorFormat(kEdges));
            Pipelines::expect(description(g.weightVS[i], g.weightPS[i]), nvrhi::FramebufferInfo().addColorFormat(kWeights));
        }
        Pipelines::expect(description(g.blendVS, g.blendPS), nvrhi::FramebufferInfo().addColorFormat(target));
    }

    bool apply(IDirect3DDevice7* device, int preset)
    {
        Device* d = Device::from(device);
        if (!d)
        {
            return false;
        }
        std::scoped_lock lock(Context::lock());
        nvrhi::ITexture* target = d->renderTarget();
        if (!target || !init())
        {
            return false;
        }
        nvrhi::ITexture* moving = Luce::moving();
        const bool fits = moving && moving->getDesc().width == target->getDesc().width && moving->getDesc().height == target->getDesc().height;
        if (!prepare(target, fits ? moving : Context::whiteTexture()))
        {
            return false;
        }
        preset = std::clamp(preset, 0, kPresets - 1);
        Context::Cmd* cmd = Context::commands();
        if (!g.lookupsUploaded)
        {
            cmd->writeTexture(g.area, 0, 0, areaTexBytes, AREATEX_PITCH);
            cmd->writeTexture(g.search, 0, 0, searchTexBytes, SEARCHTEX_PITCH);
            g.lookupsUploaded = true;
        }
        const float constants[8] = {1.0f / g.width, 1.0f / g.height, static_cast<float>(g.width), static_cast<float>(g.height), fits ? 1.0f : 0.0f};
        cmd->writeBuffer(g.constants, constants, sizeof(constants));
        cmd->copyTexture(g.color, nvrhi::TextureSlice(), target, nvrhi::TextureSlice());
        const int i = g.now = 1 - g.now;
        cmd->clearTextureFloat(g.edges[i], nvrhi::AllSubresources, nvrhi::Color(0.0f));
        cmd->clearTextureFloat(g.weights[i], nvrhi::AllSubresources, nvrhi::Color(0.0f));
        pass(cmd, g.edgePipeline[preset], g.edgesFb[i], g.edgeSet[i]);
        pass(cmd, g.weightPipeline[preset], g.weightsFb[i], g.weightSet[i]);
        pass(cmd, g.blendPipeline, Context::framebuffer(target, nullptr), g.blendSet[i]);
        return true;
    }
}
