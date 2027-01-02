#include "ddrawrhi/device.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/apertura.h"
#include "ddrawrhi/bindless.h"
#include "ddrawrhi/hdr.h"
#include "ddrawrhi/moves.h"
#include "ddrawrhi/pagine.h"
#include "ddrawrhi/pipelines.h"
#include "ddrawrhi/filtri.h"
#include "ddrawrhi/smaa.h"
#include "ddrawrhi/titolo.h"
#include "ddrawrhi/texture_binding.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "settings/config/ui.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/directdraw.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/vertex_buffer.h"
#include "ddrawrhi/world.h"
#include "diag/d3d_stats.h"
#include "ddraw9/format.h"
#include "ddraw9/skin.h"
#include "rhi/rhi.h"
#include "render/fvf.h"
#include "log.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <bit>
#include <climits>
#include <tuple>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace DDrawRhi
{
    namespace Format = DDraw9::Format;

    namespace
    {
        const void* g_deviceVtable = nullptr;

        // ff.hlsl's constant blocks, 16-byte elements (it reads them by index).
        struct LightConstants
        {
            float diffuse[4];
            float specular[4];
            float ambient[4];
            float position[4];
            float direction[4];
            float attenuation[4];
            float spot[4];
        };

        struct VertexConstants
        {
            float worldView[16];
            float projection[16];
            float normalMatrix[16];
            float texTransform[2][16];
            float target[4];
            float materialDiffuse[4];
            float materialAmbient[4];
            float materialSpecular[4];
            float materialEmissive[4];
            float ambient[4];
            float power;
            uint32_t flags;
            uint32_t materialSources;
            uint32_t lightCount;
            uint32_t texCoords[4];
            float groundTransform[4];
            float skinColor[4];
            float depthMap[4];              // kFlagDepthBand: clip z = z * x + y * w
            LightConstants lights[8];       // last: only the first lightCount are written
        };
        static_assert(sizeof(VertexConstants) == 1392);
        static_assert(sizeof(VertexConstants) == sizeof(uint32_t) * 348);   // Device::m_lastVs

        // A draw's push constants: ff.hlsl's DrawConstants.
        struct DrawConstants
        {
            uint32_t vsBase, boneBase;
            uint32_t textureFactor, alpha;
            uint32_t stage0, stage1, alphaArgs, textureSlots, samplerSlots;
        };
        static_assert(sizeof(DrawConstants) == 36);

        enum : uint32_t
        {
            kFlagRhw = 0x001,
            kFlagLighting = 0x002,
            kFlagNormal = 0x004,
            kFlagDiffuse = 0x008,
            kFlagSpecular = 0x010,
            kFlagNormalize = 0x020,
            kFlagLocalViewer = 0x040,
            kFlagSpecularOn = 0x080,
            kFlagColorVertex = 0x100,
            kFlagGround = 0x200,
            kFlagSkin = 0x400,
            kFlagSkinNormalize = 0x800,
            kFlagSkinColor = 0x1000,
            kFlagDepthBand = 0x2000,
        };

        // Not a Direct3D 7 vertex format: the input layout and constants of the ground mode (ground.h).
        constexpr DWORD kGroundFvf = 0x7FFF0000;
        constexpr UINT kGroundStride = 32;
        // ... and of [Render] GroundOnePass's tiles (DDraw9::Ground::OnePassVertex).
        constexpr DWORD kGroundOneFvf = 0x7FFB0000;
        constexpr UINT kGroundOneStride = 64;
        // ... and both with [Render] GroundArrays' sheet arrays bound (the same vertices, other pixel shaders).
        constexpr DWORD kGroundArrFvf = 0x7FFA0000;
        constexpr DWORD kGroundOneArrFvf = 0x7FF90000;
        bool groundKey(DWORD fvf)
        {
            return fvf == kGroundFvf || fvf == kGroundOneFvf || fvf == kGroundArrFvf || fvf == kGroundOneArrFvf;
        }
        bool groundOneKey(DWORD fvf) { return fvf == kGroundOneFvf || fvf == kGroundOneArrFvf; }
        bool groundArrKey(DWORD fvf) { return fvf == kGroundArrFvf || fvf == kGroundOneArrFvf; }
        constexpr uint32_t kQuadsPerDraw = 16384;     // 16-bit indices
        // ... and of the skinning mode (skin.h), without and with a per-vertex diffuse stream (in slot 2).
        constexpr DWORD kSkinFvf = 0x7FFE0000;
        constexpr DWORD kSkinDiffuseFvf = 0x7FFD0000;
        // ... and its batches (drawSkinned): the pieces' DrawConstants from an instance stream in slot 3.
        constexpr DWORD kSkinStreamFvf = 0x7FFC0000;
        constexpr UINT kSkinStride = 52;
        constexpr uint32_t kPoseHead = 5;       // 16-byte elements before a palette (ff.hlsl's `went`)
        constexpr uint32_t kSkinBatchMax = 4096;
        bool skinKey(DWORD fvf) { return fvf == kSkinFvf || fvf == kSkinDiffuseFvf || fvf == kSkinStreamFvf; }

        // Shared by all devices: the shaders, the binding layout, input layouts by vertex format, pipelines by state.
        struct Shared
        {
            std::unique_ptr<TextureBinding> binding;    // the shaders and bindings that reach the textures
            nvrhi::BufferHandle quadIndices;    // 0 1 2 2 1 3 for every 4 vertices (the ground's quads)
            bool quadIndicesWritten = false;
            std::unordered_map<DWORD, nvrhi::InputLayoutHandle> inputLayouts;

            struct PipelineKey
            {
                DWORD fvf;
                uint32_t prim;
                uint32_t blend;         // enable | src << 1 | dst << 6
                uint32_t depth;         // enable | write << 1 | func << 2
                uint32_t raster;        // cull | fill << 2 | sprite array << 3
                uint32_t stencil[3];    // enable | func << 1 | fail << 5 | zfail << 9 | pass << 13; ref; mask | writeMask << 16 (low bytes)
                nvrhi::Format color;
                nvrhi::Format depthFormat;
                bool operator==(const PipelineKey&) const = default;
            };
            struct PipelineKeyHash
            {
                size_t operator()(const PipelineKey& k) const
                {
                    size_t h = k.fvf;
                    for (uint32_t v : {k.prim, k.blend, k.depth, k.raster, k.stencil[0], k.stencil[1], k.stencil[2],
                             static_cast<uint32_t>(k.color), static_cast<uint32_t>(k.depthFormat)})
                    {
                        h = h * 0x9E3779B1u ^ v;
                    }
                    return h;
                }
            };
            std::unordered_map<PipelineKey, nvrhi::GraphicsPipelineHandle, PipelineKeyHash> pipelines;

            // The pipeline asked for last (draw after draw mostly the same): compared before the map is asked.
            PipelineKey lastPipelineKey = {};
            nvrhi::IGraphicsPipeline* lastPipeline = nullptr;
        };

        Shared* g_shared = nullptr;

        // Vertex and index data is drawn from buffers bound at their start: draws differ in base vertex and start index,
        // not in bindings. Slot 0, the vertices; slot 1, the values for missing elements.
        void bindBuffers(nvrhi::GraphicsState& state, nvrhi::IBuffer* vertices, nvrhi::IBuffer* indices, uint64_t vertexOffset = 0)
        {
            state.vertexBuffers = {
                nvrhi::VertexBufferBinding().setBuffer(vertices).setSlot(0).setOffset(vertexOffset),
                nvrhi::VertexBufferBinding().setBuffer(Context::vertexDefaults()).setSlot(1).setOffset(0),
            };
            state.indexBuffer = nvrhi::IndexBufferBinding();
            if (indices)
            {
                state.indexBuffer.setBuffer(indices).setFormat(nvrhi::Format::R16_UINT).setOffset(0);
            }
        }

        // Context::forget: binding sets that hold a texture going away.
        void forgetTexture(nvrhi::ITexture* texture)
        {
            if (!g_shared)
            {
                return;
            }
            g_shared->binding->forget(texture);
        }

        void flushPendingDevice();

        bool initShared()
        {
            if (g_shared)
            {
                return true;
            }
            auto shared = std::make_unique<Shared>();
            shared->binding = makeBindlessBinding(sizeof(DrawConstants));
            if (!shared->binding)
            {
                shared->binding = makePerDrawBinding(sizeof(DrawConstants), &flushPendingDevice);
            }
            if (!shared->binding)
            {
                LOG("NVRHI backend: the fixed-function shaders could not be created");
                return false;
            }
            LOG("NVRHI backend: textures {}", shared->binding->bindless() ? "in one bindless table" : "bound per draw");
            Context::trackMovedTextures(shared->binding->bindless());
            g_shared = shared.release();
            Context::onForget(&forgetTexture);
            return true;
        }

        nvrhi::IInputLayout* inputLayout(DWORD fvf)
        {
            if (groundArrKey(fvf))
            {
                return inputLayout(fvf == kGroundArrFvf ? kGroundFvf : kGroundOneFvf);
            }
            auto it = g_shared->inputLayouts.find(fvf);
            if (it != g_shared->inputLayouts.end())
            {
                return it->second;
            }
            const UINT stride = fvf == kGroundFvf ? kGroundStride : fvf == kGroundOneFvf ? kGroundOneStride : skinKey(fvf) ? kSkinStride
                : Fvf::stride(fvf);
            UINT offset = 0;
            std::vector<nvrhi::VertexAttributeDesc> attrs;
            auto own = [&](const char* name, nvrhi::Format format, UINT at) {
                attrs.push_back(nvrhi::VertexAttributeDesc().setName(name).setFormat(format).setBufferIndex(0)
                    .setOffset(at).setElementStride(stride));
            };
            auto fallback = [&](const char* name, nvrhi::Format format, UINT at) {
                attrs.push_back(nvrhi::VertexAttributeDesc().setName(name).setFormat(format).setBufferIndex(1)
                    .setOffset(at).setElementStride(0));
            };
            auto finish = [&] {
                nvrhi::InputLayoutHandle layout = Context::device()->createInputLayout(attrs.data(), static_cast<uint32_t>(attrs.size()));
                g_shared->inputLayouts.emplace(fvf, layout);
                return layout;
            };
            if (skinKey(fvf))
            {
                own("POSITION", nvrhi::Format::RGB32_FLOAT, 0);
                own("NORMAL", nvrhi::Format::RGB32_FLOAT, 12);
                if (fvf == kSkinDiffuseFvf)
                {
                    attrs.push_back(nvrhi::VertexAttributeDesc().setName("DIFFUSE").setFormat(nvrhi::Format::R32_UINT)
                        .setBufferIndex(2).setOffset(0).setElementStride(4));
                }
                else
                {
                    fallback("DIFFUSE", nvrhi::Format::R32_UINT, 12);
                }
                fallback("SPECULAR", nvrhi::Format::R32_UINT, 16);
                own("TEXA", nvrhi::Format::RG32_FLOAT, 24);
                fallback("TEXB", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXC", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXD", nvrhi::Format::RGBA32_FLOAT, 20);
                own("BONES", nvrhi::Format::R32_UINT, 32);
                own("WEIGHTS", nvrhi::Format::RGBA32_FLOAT, 36);
                if (fvf == kSkinStreamFvf)
                {
                    // One DrawConstants record per command (ff.hlsl's SKIN_STREAM), the command's StartInstanceLocation
                    // its index.
                    auto instance = [&](const char* name, nvrhi::Format format, UINT at) {
                        attrs.push_back(nvrhi::VertexAttributeDesc().setName(name).setFormat(format).setBufferIndex(3)
                            .setOffset(at).setElementStride(sizeof(DrawConstants)).setIsInstanced(true));
                    };
                    instance("DRAWA", nvrhi::Format::RGBA32_UINT, 0);
                    instance("DRAWB", nvrhi::Format::RGBA32_UINT, 16);
                    instance("DRAWC", nvrhi::Format::R32_UINT, 32);
                }
                return finish();
            }
            if (fvf == kGroundOneFvf)
            {
                own("POSITION", nvrhi::Format::RG32_FLOAT, 0);
                fallback("NORMAL", nvrhi::Format::RGB32_FLOAT, 0);
                own("DIFFUSE", nvrhi::Format::R32_UINT, 8);
                fallback("SPECULAR", nvrhi::Format::R32_UINT, 16);
                fallback("TEXA", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXB", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXC", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXD", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("BONES", nvrhi::Format::R32_UINT, 36);
                fallback("WEIGHTS", nvrhi::Format::RGBA32_FLOAT, 40);
                own("UVA", nvrhi::Format::RGBA32_FLOAT, 12);
                own("UVB", nvrhi::Format::RGBA32_FLOAT, 28);
                own("UVC", nvrhi::Format::RGBA32_FLOAT, 44);
                own("ROLES", nvrhi::Format::R32_UINT, 60);
                return finish();
            }
            if (fvf == kGroundFvf)
            {
                own("POSITION", nvrhi::Format::RG32_FLOAT, 0);
                fallback("NORMAL", nvrhi::Format::RGB32_FLOAT, 0);
                own("DIFFUSE", nvrhi::Format::R32_UINT, 8);
                fallback("SPECULAR", nvrhi::Format::R32_UINT, 16);
                own("TEXA", nvrhi::Format::RG32_FLOAT, 12);
                own("TEXB", nvrhi::Format::RG32_FLOAT, 20);
                fallback("TEXC", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("TEXD", nvrhi::Format::RGBA32_FLOAT, 20);
                fallback("BONES", nvrhi::Format::R32_UINT, 36);
                fallback("WEIGHTS", nvrhi::Format::RGBA32_FLOAT, 40);
                if (g_shared->binding->bindless() && (Config::render.groundBindless || Config::render.luce))
                {
                    own("SLOTS", nvrhi::Format::R32_UINT, 28);     // the ground shaders' own input
                }
                return finish();
            }
            switch (fvf & D3DFVF_POSITION_MASK)
            {
            case D3DFVF_XYZRHW: own("POSITION", nvrhi::Format::RGBA32_FLOAT, 0); offset = 16; break;
            case D3DFVF_XYZB1: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 16; break;
            case D3DFVF_XYZB2: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 20; break;
            case D3DFVF_XYZB3: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 24; break;
            case D3DFVF_XYZB4: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 28; break;
            case D3DFVF_XYZB5: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 32; break;
            default: own("POSITION", nvrhi::Format::RGB32_FLOAT, 0); offset = 12; break;
            }
            if (fvf & D3DFVF_NORMAL)
            {
                own("NORMAL", nvrhi::Format::RGB32_FLOAT, offset);
                offset += 12;
            }
            else
            {
                fallback("NORMAL", nvrhi::Format::RGB32_FLOAT, 0);
            }
            if (fvf & D3DFVF_RESERVED1)
            {
                offset += 4;
            }
            if (fvf & D3DFVF_DIFFUSE)
            {
                own("DIFFUSE", nvrhi::Format::R32_UINT, offset);
                offset += 4;
            }
            else
            {
                fallback("DIFFUSE", nvrhi::Format::R32_UINT, 12);
            }
            if (fvf & D3DFVF_SPECULAR)
            {
                own("SPECULAR", nvrhi::Format::R32_UINT, offset);
                offset += 4;
            }
            else
            {
                fallback("SPECULAR", nvrhi::Format::R32_UINT, 16);
            }
            static const char* kTex[4] = {"TEXA", "TEXB", "TEXC", "TEXD"};
            static const nvrhi::Format kTexFormats[5] = {nvrhi::Format::UNKNOWN, nvrhi::Format::R32_FLOAT,
                nvrhi::Format::RG32_FLOAT, nvrhi::Format::RGB32_FLOAT, nvrhi::Format::RGBA32_FLOAT};
            const UINT sets = Fvf::texCount(fvf);
            for (UINT set = 0; set < 4; ++set)
            {
                if (set < sets)
                {
                    own(kTex[set], kTexFormats[Fvf::texCoordSize(fvf, set)], Fvf::texCoordOffset(fvf, set));
                }
                else
                {
                    fallback(kTex[set], nvrhi::Format::RGBA32_FLOAT, 20);
                }
            }
            fallback("BONES", nvrhi::Format::R32_UINT, 36);
            fallback("WEIGHTS", nvrhi::Format::RGBA32_FLOAT, 40);
            return finish();
        }

        DWORD primitiveCount(D3DPRIMITIVETYPE type, DWORD count)
        {
            switch (type)
            {
            case D3DPT_POINTLIST: return count;
            case D3DPT_LINELIST: return count / 2;
            case D3DPT_LINESTRIP: return count > 1 ? count - 1 : 0;
            case D3DPT_TRIANGLELIST: return count / 3;
            case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return count > 2 ? count - 2 : 0;
            default: return 0;
            }
        }

        D3DMATRIX identity()
        {
            D3DMATRIX m = {};
            m._11 = m._22 = m._33 = m._44 = 1.0f;
            return m;
        }

        D3DMATRIX multiply(const D3DMATRIX& a, const D3DMATRIX& b)
        {
            D3DMATRIX r;
            const float(*A)[4] = reinterpret_cast<const float(*)[4]>(&a);
            const float(*B)[4] = reinterpret_cast<const float(*)[4]>(&b);
            float(*R)[4] = reinterpret_cast<float(*)[4]>(&r);
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    R[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j] + A[i][3] * B[3][j];
            return r;
        }

        // The inverse transpose of the upper 3x3 (normals in camera space), as a 4x4 with no translation.
        void normalMatrix(const D3DMATRIX& m, float out[16])
        {
            const float a = m._11, b = m._12, c = m._13, d = m._21, e = m._22, f = m._23, g = m._31, h = m._32, i = m._33;
            const float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
            const float det = a * A + b * B + c * C;
            const float k = std::fabs(det) > 1e-20f ? 1.0f / det : 1.0f;
            // inverse = adjugate / det; transposed, so row r of the result is column r of the inverse.
            const float inv[9] = {A * k, -(b * i - c * h) * k, (b * f - c * e) * k,
                B * k, (a * i - c * g) * k, -(a * f - c * d) * k,
                C * k, -(a * h - b * g) * k, (a * e - b * d) * k};
            // out = transpose(inverse): out[r][c] = inv[c][r]
            std::memset(out, 0, 16 * sizeof(float));
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    out[row * 4 + col] = inv[col * 3 + row];
            out[15] = 1.0f;
        }

        void colorValue(const D3DCOLORVALUE& c, float out[4])
        {
            out[0] = c.r;
            out[1] = c.g;
            out[2] = c.b;
            out[3] = c.a;
        }

        void colorDword(DWORD c, float out[4])
        {
            out[0] = ((c >> 16) & 255) / 255.0f;
            out[1] = ((c >> 8) & 255) / 255.0f;
            out[2] = (c & 255) / 255.0f;
            out[3] = (c >> 24) / 255.0f;
        }

        nvrhi::BlendFactor blendFactor(DWORD b, bool targetHasAlpha)
        {
            switch (b)
            {
            case D3DBLEND_ZERO: return nvrhi::BlendFactor::Zero;
            case D3DBLEND_ONE: return nvrhi::BlendFactor::One;
            case D3DBLEND_SRCCOLOR: return nvrhi::BlendFactor::SrcColor;
            case D3DBLEND_INVSRCCOLOR: return nvrhi::BlendFactor::InvSrcColor;
            case D3DBLEND_SRCALPHA: return nvrhi::BlendFactor::SrcAlpha;
            case D3DBLEND_INVSRCALPHA: return nvrhi::BlendFactor::InvSrcAlpha;
            // X8R8G8B8 targets read alpha 1 (the GPU's BGRA8 keeps whatever was written)
            case D3DBLEND_DESTALPHA: return targetHasAlpha ? nvrhi::BlendFactor::DstAlpha : nvrhi::BlendFactor::One;
            case D3DBLEND_INVDESTALPHA: return targetHasAlpha ? nvrhi::BlendFactor::InvDstAlpha : nvrhi::BlendFactor::Zero;
            case D3DBLEND_DESTCOLOR: return nvrhi::BlendFactor::DstColor;
            case D3DBLEND_INVDESTCOLOR: return nvrhi::BlendFactor::InvDstColor;
            case D3DBLEND_SRCALPHASAT: return nvrhi::BlendFactor::SrcAlphaSaturate;
            default: return nvrhi::BlendFactor::One;
            }
        }

        nvrhi::ComparisonFunc compare(DWORD f)
        {
            switch (f)
            {
            case D3DCMP_NEVER: return nvrhi::ComparisonFunc::Never;
            case D3DCMP_LESS: return nvrhi::ComparisonFunc::Less;
            case D3DCMP_EQUAL: return nvrhi::ComparisonFunc::Equal;
            case D3DCMP_LESSEQUAL: return nvrhi::ComparisonFunc::LessOrEqual;
            case D3DCMP_GREATER: return nvrhi::ComparisonFunc::Greater;
            case D3DCMP_NOTEQUAL: return nvrhi::ComparisonFunc::NotEqual;
            case D3DCMP_GREATEREQUAL: return nvrhi::ComparisonFunc::GreaterOrEqual;
            default: return nvrhi::ComparisonFunc::Always;
            }
        }

        nvrhi::StencilOp stencilOp(DWORD op)
        {
            switch (op)
            {
            case D3DSTENCILOP_ZERO: return nvrhi::StencilOp::Zero;
            case D3DSTENCILOP_REPLACE: return nvrhi::StencilOp::Replace;
            case D3DSTENCILOP_INCRSAT: return nvrhi::StencilOp::IncrementAndClamp;
            case D3DSTENCILOP_DECRSAT: return nvrhi::StencilOp::DecrementAndClamp;
            case D3DSTENCILOP_INVERT: return nvrhi::StencilOp::Invert;
            case D3DSTENCILOP_INCR: return nvrhi::StencilOp::IncrementAndWrap;
            case D3DSTENCILOP_DECR: return nvrhi::StencilOp::DecrementAndWrap;
            default: return nvrhi::StencilOp::Keep;
            }
        }

        // Render states the shader or the pipeline handles; the rest are logged once if set to something that matters.
        bool handledRenderState(DWORD state)
        {
            switch (state)
            {
            case D3DRENDERSTATE_ZENABLE: case D3DRENDERSTATE_FILLMODE: case D3DRENDERSTATE_SHADEMODE:
            case D3DRENDERSTATE_ZWRITEENABLE: case D3DRENDERSTATE_ALPHATESTENABLE: case D3DRENDERSTATE_LASTPIXEL:
            case D3DRENDERSTATE_SRCBLEND: case D3DRENDERSTATE_DESTBLEND: case D3DRENDERSTATE_CULLMODE:
            case D3DRENDERSTATE_ZFUNC: case D3DRENDERSTATE_ALPHAREF: case D3DRENDERSTATE_ALPHAFUNC:
            case D3DRENDERSTATE_DITHERENABLE: case D3DRENDERSTATE_ALPHABLENDENABLE: case D3DRENDERSTATE_SPECULARENABLE:
            case D3DRENDERSTATE_STENCILENABLE: case D3DRENDERSTATE_STENCILFAIL: case D3DRENDERSTATE_STENCILZFAIL:
            case D3DRENDERSTATE_STENCILPASS: case D3DRENDERSTATE_STENCILFUNC: case D3DRENDERSTATE_STENCILREF:
            case D3DRENDERSTATE_STENCILMASK: case D3DRENDERSTATE_STENCILWRITEMASK: case D3DRENDERSTATE_TEXTUREFACTOR:
            case D3DRENDERSTATE_CLIPPING: case D3DRENDERSTATE_LIGHTING: case D3DRENDERSTATE_AMBIENT:
            case D3DRENDERSTATE_COLORVERTEX: case D3DRENDERSTATE_LOCALVIEWER: case D3DRENDERSTATE_NORMALIZENORMALS:
            case D3DRENDERSTATE_DIFFUSEMATERIALSOURCE: case D3DRENDERSTATE_SPECULARMATERIALSOURCE:
            case D3DRENDERSTATE_AMBIENTMATERIALSOURCE: case D3DRENDERSTATE_EMISSIVEMATERIALSOURCE:
            // no visible effect, or always on
            case D3DRENDERSTATE_ANTIALIAS: case D3DRENDERSTATE_TEXTUREPERSPECTIVE: case D3DRENDERSTATE_LINEPATTERN:
            case D3DRENDERSTATE_ZVISIBLE: case D3DRENDERSTATE_STIPPLEDALPHA: case D3DRENDERSTATE_EDGEANTIALIAS:
            case D3DRENDERSTATE_EXTENTS: case D3DRENDERSTATE_COLORKEYBLENDENABLE: case D3DRENDERSTATE_FOGCOLOR:
            case D3DRENDERSTATE_FOGSTART: case D3DRENDERSTATE_FOGEND: case D3DRENDERSTATE_FOGDENSITY:
            case D3DRENDERSTATE_RANGEFOGENABLE: case D3DRENDERSTATE_ZBIAS:
                return true;
            default:
                return state >= D3DRENDERSTATE_WRAP0 && state <= D3DRENDERSTATE_WRAP7 && false;
            }
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // Device description

    D3DDEVICEDESC7 deviceDescription(REFCLSID type)
    {
        D3DDEVICEDESC7 d = {};
        d.dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
            D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP |
            D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWRASTERIZATION |
            D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_TEXTURENONLOCALVIDMEM | D3DDEVCAPS_CANBLTSYSTONONLOCAL;
        if (type == IID_IDirect3DRGBDevice)
        {
            d.dwDevCaps &= ~(D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_HWTRANSFORMANDLIGHT);
        }
        else if (type == IID_IDirect3DHALDevice)
        {
            d.dwDevCaps &= ~D3DDEVCAPS_HWTRANSFORMANDLIGHT;
        }
        D3DPRIMCAPS p = {};
        p.dwSize = sizeof(p);
        p.dwMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
        p.dwRasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_FOGVERTEX |
            D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_ZBIAS | D3DPRASTERCAPS_ANISOTROPY;
        p.dwZCmpCaps = p.dwAlphaCmpCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL | D3DPCMPCAPS_LESSEQUAL |
            D3DPCMPCAPS_GREATER | D3DPCMPCAPS_NOTEQUAL | D3DPCMPCAPS_GREATEREQUAL | D3DPCMPCAPS_ALWAYS;
        p.dwSrcBlendCaps = p.dwDestBlendCaps = 0x1FFF;
        p.dwShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND |
            D3DPSHADECAPS_FOGGOURAUD | D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_SPECULARFLATRGB | D3DPSHADECAPS_ALPHAFLATBLEND |
            D3DPSHADECAPS_FOGFLAT;
        p.dwTextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TRANSPARENCY |
            D3DPTEXTURECAPS_BORDER | D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE;
        p.dwTextureFilterCaps = D3DPTFILTERCAPS_NEAREST | D3DPTFILTERCAPS_LINEAR | D3DPTFILTERCAPS_MIPNEAREST |
            D3DPTFILTERCAPS_MIPLINEAR | D3DPTFILTERCAPS_LINEARMIPNEAREST | D3DPTFILTERCAPS_LINEARMIPLINEAR |
            D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR |
            D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
        p.dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_DECALALPHA |
            D3DPTBLENDCAPS_MODULATEALPHA | D3DPTBLENDCAPS_DECALMASK | D3DPTBLENDCAPS_MODULATEMASK | D3DPTBLENDCAPS_COPY |
            D3DPTBLENDCAPS_ADD;
        p.dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
            D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV;
        d.dpcLineCaps = p;
        d.dpcTriCaps = p;
        d.dwDeviceRenderBitDepth = DDBD_16 | DDBD_32;
        d.dwDeviceZBufferBitDepth = DDBD_16 | DDBD_24 | DDBD_32;
        d.dwMinTextureWidth = 1;
        d.dwMinTextureHeight = 1;
        d.dwMaxTextureWidth = 16384;
        d.dwMaxTextureHeight = 16384;
        d.dwMaxTextureRepeat = 8192;
        d.dwMaxTextureAspectRatio = 16384;
        d.dwMaxAnisotropy = 16;
        d.dvGuardBandLeft = -16384.0f;
        d.dvGuardBandTop = -16384.0f;
        d.dvGuardBandRight = 16384.0f;
        d.dvGuardBandBottom = 16384.0f;
        d.dwStencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE | D3DSTENCILCAPS_INCRSAT |
            D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT | D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR;
        d.dwFVFCaps = 8 | D3DFVFCAPS_DONOTSTRIPELEMENTS;
        d.dwTextureOpCaps = 0x00FFFFFF;
        d.wMaxTextureBlendStages = 2;
        d.wMaxSimultaneousTextures = 2;
        d.dwMaxActiveLights = 8;
        d.dvMaxVertexW = 1e10f;
        d.deviceGUID = type;
        d.wMaxUserClipPlanes = 0;
        d.wMaxVertexBlendMatrices = 0;
        d.dwVertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS |
            D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
        return d;
    }

    // ------------------------------------------------------------------------------------------------------------
    // Creation

    Device::Device(DirectDraw* ddraw) : m_lock(Context::lock()), m_ddraw(ddraw)
    {
        m_ddraw->AddRef();
        if (!g_deviceVtable)
        {
            g_deviceVtable = *reinterpret_cast<void* const*>(static_cast<IDirect3DDevice7*>(this));
        }
    }

    Device* Device::from(const void* iface)
    {
        if (iface && g_deviceVtable && *static_cast<const void* const*>(iface) == g_deviceVtable)
        {
            return static_cast<Device*>(static_cast<IDirect3DDevice7*>(const_cast<void*>(iface)));
        }
        return nullptr;
    }

    Device::~Device()
    {
        {
            std::scoped_lock lock(m_lock);
            flushPending();
            if (g_shared)
            {
                g_shared->binding->forgetOwner(this);
            }
        }
        for (Surface*& texture : m_textures)
        {
            if (texture)
            {
                texture->Release();
            }
        }
        if (m_target)
        {
            m_target->Release();
        }
        Luce::forget(m_worldColor);
        Context::forget(m_worldColor);
        Context::forget(m_worldDepth);
        m_ddraw->Release();
    }

    Device::StateBlock::~StateBlock()
    {
        for (auto& [stage, texture] : textures)
        {
            if (texture)
            {
                texture->Release();
            }
        }
    }

    HRESULT Device::create(DirectDraw* ddraw, REFCLSID, Surface* target, Device** out)
    {
        *out = nullptr;
        if (target->kind() == Surface::Kind::Primary)
        {
            // A flip chain's primary: Direct3D draws into its back buffer.
            DDSCAPS2 caps = {DDSCAPS_BACKBUFFER};
            LPDIRECTDRAWSURFACE7 back = nullptr;
            if (FAILED(target->GetAttachedSurface(&caps, &back)))
            {
                return DDERR_INVALIDPARAMS;
            }
            target = Surface::from(back);
            back->Release();    // the primary keeps it alive; bindTarget takes the device's own reference
        }
        if (target->kind() != Surface::Kind::RenderTarget)
        {
            return DDERR_INVALIDPARAMS;
        }
        {
            std::scoped_lock lock(Context::lock());
            if (!Context::available() || !initShared())
            {
                return DDERR_GENERIC;
            }
        }
        auto* device = new Device(ddraw);
        const HRESULT hr = device->bindTarget(target);
        if (FAILED(hr))
        {
            device->Release();
            return hr;
        }
        device->initState();
        Surface* depth = target->attachedDepth();
        LOG("NVRHI backend: Direct3D 7 device on a {}x{} {} render target, z-buffer {}", target->width(), target->height(),
            Format::name(target->format()), depth ? Format::name(depth->format()) : std::string("none"));
        *out = device;
        return D3D_OK;
    }

    HRESULT Device::bindTarget(Surface* target)
    {
        if (!target || target->kind() != Surface::Kind::RenderTarget || !target->gpu())
        {
            return DDERR_INVALIDPARAMS;
        }
        stateChanged();
        target->AddRef();
        if (m_target)
        {
            m_target->Release();
        }
        m_target = target;
        // As in Direct3D 9, a new target resets the viewport to all of it.
        m_viewport = {0, 0, target->width(), target->height(), 0.0f, 1.0f};
        m_vsDirty = true;
        return D3D_OK;
    }

    Surface* Device::depthSurface() const
    {
        return m_target ? m_target->attachedDepth() : nullptr;
    }

    void Device::initState()
    {
        DWORD* rs = m_rs;
        rs[D3DRENDERSTATE_TEXTUREPERSPECTIVE] = TRUE;
        rs[D3DRENDERSTATE_ZENABLE] = depthSurface() ? D3DZB_TRUE : D3DZB_FALSE;
        rs[D3DRENDERSTATE_FILLMODE] = D3DFILL_SOLID;
        rs[D3DRENDERSTATE_SHADEMODE] = D3DSHADE_GOURAUD;
        rs[D3DRENDERSTATE_ZWRITEENABLE] = TRUE;
        rs[D3DRENDERSTATE_ALPHATESTENABLE] = FALSE;
        rs[D3DRENDERSTATE_LASTPIXEL] = TRUE;
        rs[D3DRENDERSTATE_SRCBLEND] = D3DBLEND_ONE;
        rs[D3DRENDERSTATE_DESTBLEND] = D3DBLEND_ZERO;
        rs[D3DRENDERSTATE_CULLMODE] = D3DCULL_CCW;
        rs[D3DRENDERSTATE_ZFUNC] = D3DCMP_LESSEQUAL;
        rs[D3DRENDERSTATE_ALPHAREF] = 0;
        rs[D3DRENDERSTATE_ALPHAFUNC] = D3DCMP_ALWAYS;
        rs[D3DRENDERSTATE_STENCILFUNC] = D3DCMP_ALWAYS;
        rs[D3DRENDERSTATE_STENCILFAIL] = D3DSTENCILOP_KEEP;
        rs[D3DRENDERSTATE_STENCILZFAIL] = D3DSTENCILOP_KEEP;
        rs[D3DRENDERSTATE_STENCILPASS] = D3DSTENCILOP_KEEP;
        rs[D3DRENDERSTATE_STENCILMASK] = 0xFFFFFFFF;
        rs[D3DRENDERSTATE_STENCILWRITEMASK] = 0xFFFFFFFF;
        rs[D3DRENDERSTATE_TEXTUREFACTOR] = 0xFFFFFFFF;
        rs[D3DRENDERSTATE_CLIPPING] = TRUE;
        rs[D3DRENDERSTATE_LIGHTING] = TRUE;
        rs[D3DRENDERSTATE_COLORVERTEX] = TRUE;
        rs[D3DRENDERSTATE_LOCALVIEWER] = TRUE;
        rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
        rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
        rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE] = D3DMCS_COLOR2;
        rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
        rs[D3DRENDERSTATE_FOGEND] = 0x3F800000;     // 1.0f
        rs[D3DRENDERSTATE_FOGDENSITY] = 0x3F800000;
        for (DWORD stage = 0; stage < kStages; ++stage)
        {
            DWORD* tss = m_tss[stage];
            tss[D3DTSS_COLOROP] = stage == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
            tss[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
            tss[D3DTSS_COLORARG2] = D3DTA_CURRENT;
            tss[D3DTSS_ALPHAOP] = stage == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
            tss[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
            tss[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
            tss[D3DTSS_TEXCOORDINDEX] = stage;
            tss[D3DTSS_ADDRESS] = tss[D3DTSS_ADDRESSU] = tss[D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
            tss[D3DTSS_MAGFILTER] = D3DTFG_POINT;
            tss[D3DTSS_MINFILTER] = D3DTFN_POINT;
            tss[D3DTSS_MIPFILTER] = D3DTFP_NONE;
            tss[D3DTSS_MAXANISOTROPY] = 1;
            tss[D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;
        }
        const D3DMATRIX id = identity();
        for (DWORD type = 0; type < kTransforms; ++type)
        {
            m_transforms[type] = id;
        }
        m_material = {};
        m_vsDirty = m_psDirty = true;
    }

    void Device::logRenderState(DWORD state, DWORD value)
    {
        if (handledRenderState(state))
        {
            return;
        }
        if ((state == D3DRENDERSTATE_FOGENABLE || state == D3DRENDERSTATE_FOGTABLEMODE || state == D3DRENDERSTATE_FOGVERTEXMODE)
            && value)
        {
            unsupported("fog");
        }
        else if (state == D3DRENDERSTATE_COLORKEYENABLE && value)
        {
            unsupported("D3DRENDERSTATE_COLORKEYENABLE (color keyed textures)");
        }
        else if (state == D3DRENDERSTATE_CLIPPLANEENABLE && value)
        {
            unsupported("user clip planes");
        }
        else if (state == D3DRENDERSTATE_VERTEXBLEND && value)
        {
            unsupported("vertex blending");
        }
        else if (state >= D3DRENDERSTATE_WRAP0 && state <= D3DRENDERSTATE_WRAP7 && value)
        {
            unsupported("texture coordinate wrapping (D3DRENDERSTATE_WRAP*)");
        }
        else if (state == D3DRENDERSTATE_FOGENABLE || state == D3DRENDERSTATE_FOGTABLEMODE ||
                 state == D3DRENDERSTATE_FOGVERTEXMODE || state == D3DRENDERSTATE_COLORKEYENABLE ||
                 state == D3DRENDERSTATE_CLIPPLANEENABLE || state == D3DRENDERSTATE_VERTEXBLEND ||
                 (state >= D3DRENDERSTATE_WRAP0 && state <= D3DRENDERSTATE_WRAP7))
        {
            // off: nothing to do
        }
        else
        {
            unsupported(Fmt::format("render state {}", state).c_str());
        }
    }

    void Device::logStageState(DWORD stage, DWORD type, DWORD value)
    {
        if (stage >= kShaderStages)
        {
            if (type == D3DTSS_COLOROP && value != D3DTOP_DISABLE)
            {
                unsupported("texture stages above 1");
            }
            return;
        }
        if (type == D3DTSS_TEXCOORDINDEX && (value & 0xFFFF0000))
        {
            unsupported("generated texture coordinates (D3DTSS_TCI_*)");
        }
        else if ((type == D3DTSS_COLOROP || type == D3DTSS_ALPHAOP) &&
                 (value == D3DTOP_PREMODULATE || value == D3DTOP_BUMPENVMAP || value == D3DTOP_BUMPENVMAPLUMINANCE))
        {
            unsupported(Fmt::format("texture operation {}", value).c_str());
        }
        else if ((type == D3DTSS_MAGFILTER || type == D3DTSS_MINFILTER) && value == D3DTFG_ANISOTROPIC)
        {
            unsupported("anisotropic filtering (linear instead)");
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // Drawing

    void Device::setWorldView(bool on)
    {
        std::scoped_lock lock(m_lock);
        stateChanged();
        m_worldView = on;
        if (on)
        {
            m_modelDepth = !m_inWorld && depthSurface();
            m_depthWritten = false;
        }
        m_band = 0;
        m_bandUsed = false;
        if (!on)
        {
            flushHeld();
        }
    }

    void Device::shiftWorld(float x, float y, const double* corner)
    {
        std::scoped_lock lock(m_lock);
        stateChanged();
        m_shift[0] = x;
        m_shift[1] = y;
        m_vsDirty = true;
        if (!corner || !m_inWorld || !m_light)
        {
            return;
        }
        m_corner[0] = corner[0];
        m_corner[1] = corner[1];
        m_cornerFrame = m_lightFrames;
        const Luce::Box before = m_worldFrame;
        m_worldFrame = Luce::settle(corner[0], corner[1], m_lightArt);
        m_worldDrawn = Luce::drawn(m_worldFrame, m_lightArt, m_lightPixel);
        m_psDirty = true;
        // What the frame had before the world (beginWorld), on the pixels that are the picture's only now.
        const LONG wide = static_cast<LONG>(m_target->width()), high = static_cast<LONG>(m_target->height());
        const Luce::Box& f = m_worldFrame;
        if (const LONG more = f.right - before.right; more > 0)
        {
            Context::copy(m_target->gpu(), {wide - more, 0, wide, high}, m_worldColor, {f.right - more, f.top, f.right, f.bottom}, false);
        }
        if (const LONG more = f.bottom - before.bottom; more > 0)
        {
            Context::copy(m_target->gpu(), {0, high - more, wide, high}, m_worldColor, {f.left, f.bottom - more, f.right, f.bottom}, false);
        }
    }

    void Device::openings(const Openings& where)
    {
        std::scoped_lock lock(m_lock);
        if (where == m_openings)
        {
            return;
        }
        stateChanged();
        m_openings = where;
        m_vsDirty = true;
    }

    void Device::behind(const Opening& about)
    {
        std::scoped_lock lock(m_lock);
        if (!m_inWorld || !m_light || !Luce::wantsBehind())
        {
            return;
        }
        stateChanged();
        Luce::behind(Context::commands(), static_cast<float>(m_worldFrame.left) + m_shift[0] + about.x * m_worldScale,
            static_cast<float>(m_worldFrame.top) + m_shift[1] + about.y * m_worldScale, about.reach * m_worldScale, m_lightArt);
        m_vsDirty = m_psDirty = true;
    }

    void Device::setModel(float ground, float glow, float x, float y, const Look& look, bool walks)
    {
        std::scoped_lock lock(m_lock);
        if (ground == m_model[0] && glow == m_model[1] && x == m_model[2] && y == m_model[3] && look == m_look && walks == m_walks)
        {
            return;
        }
        stateChanged();
        m_model[0] = ground;
        m_model[1] = glow;
        m_model[2] = x;
        m_model[3] = y;
        m_look = look;
        m_walks = walks;
        m_vsDirty = true;
        m_lightFire = m_lightFire || (m_light && glow > 0.0f);
    }

    void Device::setSunk(bool on)
    {
        std::scoped_lock lock(m_lock);
        if (on != m_sunk)
        {
            stateChanged();
            m_sunk = on;
        }
    }

    void Device::setSign(bool on)
    {
        std::scoped_lock lock(m_lock);
        bool stands = false;
        Place place = {};
        if (on && m_light && m_inWorld && m_cornerFrame == m_lightFrames && (Luce::jitter()[0] != 0.0f || Luce::jitter()[1] != 0.0f) && placeOfModels(place))
        {
            if (m_signsFrame != m_lightFrames)
            {
                m_signsBefore.swap(m_signs);
                m_signs.clear();
                if (m_signsFrame + 1 != m_lightFrames)
                {
                    m_signsBefore.clear();
                }
                m_signsFrame = m_lightFrames;
            }
            const std::array<double, 2> at = {m_corner[0] + place[3] / m_lightArt, m_corner[1] + place[7] / m_lightArt};
            m_signs.push_back(at);
            stands = std::ranges::any_of(m_signsBefore, [&at](const auto& was) { return std::abs(was[0] - at[0]) < 0.1 && std::abs(was[1] - at[1]) < 0.1; });
        }
        if (stands != m_sign)
        {
            stateChanged();
            m_sign = stands;
            m_vsDirty = true;
        }
    }

    bool Device::writeBlock(const void* data, size_t bytes, uint32_t& at)
    {
        Context::Upload block;
        if (!Context::upload(static_cast<uint32_t>(bytes), block))
        {
            return false;
        }
        std::memcpy(block.data, data, bytes);
        at = block.offset / 16;
        return true;
    }

    Device::DrawWords Device::drawWords() const
    {
        const DrawConstants c = {m_vsBase, m_mapSnow ? m_mapSnow : m_boneBase, m_textureFactor,
            m_alphaState | (m_spriteMips0 ? 64u : 0u) | (m_mapSnow ? 128u : 0u) | (m_light ? m_lightFine : m_mapInk == OfMap::Piece ? 1u << 16 : m_mapInk == OfMap::Dark ? 1u << 17 : 0u),
            m_stageState[0],
            m_stageState[1],
            m_stageState[2] | (m_light ? lightBits() : 0u), m_textureSlots, m_samplerSlots};
        static_assert(sizeof(c) == sizeof(DrawWords));
        DrawWords words;
        std::memcpy(words.data(), &c, sizeof(c));
        return words;
    }

    // What ff.hlsl's LUCE variant must know of the blending (its EXTRA_* bits).
    uint32_t Device::lightBits() const
    {
        uint32_t bits = (m_relief1 ? 1u << 15 : 0u) | (Luce::steady() && m_lightFine ? 1u << 31 : 0u);
        const DWORD src = m_rs[D3DRENDERSTATE_SRCBLEND], dst = m_rs[D3DRENDERSTATE_DESTBLEND];
        if (!m_rs[D3DRENDERSTATE_ALPHABLENDENABLE] || dst == D3DBLEND_ZERO && src != D3DBLEND_DESTCOLOR)
        {
            return bits | 1u << 29;
        }
        if (src == D3DBLEND_ZERO || src == D3DBLEND_DESTCOLOR || src == D3DBLEND_INVDESTCOLOR)
        {
            return bits | 1u << 30;
        }
        if (dst == D3DBLEND_ONE)
        {
            bits |= 1u << 13 | (src == D3DBLEND_SRCALPHA ? 1u << 14 : 0u);
        }
        return bits;
    }

    void Device::updateConstants(DWORD fvf)
    {
        const bool ground = groundKey(fvf);
        const bool skin = skinKey(fvf) && m_skin;
        const bool rhw = ground || (!skin && Fvf::pretransformed(fvf));
        // [Render] SpriteFilter: the world view's flat art (ground, sprites: pretransformed) with a point-sampled
        // texture goes through the 2D filter. It depends on the draw, so the pixel constants follow it.
        const bool filter = Config::render.spriteFilter && m_worldView && rhw && m_textures[0] &&
            m_tss[0][D3DTSS_MAGFILTER] == D3DTFG_POINT;
        if (filter != m_psFilter)
        {
            m_psFilter = filter;
            m_psDirty = true;
        }
        if (fvf != m_constantsFvf)
        {
            m_constantsFvf = fvf;
            m_vsDirty = true;
        }
        if (m_vsDirty)
        {
            m_vsDirty = false;
            VertexConstants c;
            std::memset(&c, 0, offsetof(VertexConstants, lights));
            const D3DMATRIX& view = m_transforms[D3DTRANSFORMSTATE_VIEW];
            // Pretransformed vertices (ff.hlsl's FLAG_RHW) read neither the matrices nor the material and lights: left
            // zero, so their block doesn't change with the 3D state and the same one serves draw after draw.
            if (!rhw)
            {
                const D3DMATRIX worldView = multiply(m_transforms[D3DTRANSFORMSTATE_WORLD], view);
                std::memcpy(c.worldView, &worldView, sizeof(c.worldView));
                std::memcpy(c.projection, &m_transforms[D3DTRANSFORMSTATE_PROJECTION], sizeof(c.projection));
                normalMatrix(worldView, c.normalMatrix);
            }
            for (DWORD s = 0; s < kShaderStages; ++s)
            {
                std::memcpy(c.texTransform[s], &m_transforms[D3DTRANSFORMSTATE_TEXTURE0 + s], sizeof(c.texTransform[s]));
                const DWORD flags = m_tss[s][D3DTSS_TEXTURETRANSFORMFLAGS];
                const DWORD count = flags & 0xFF;
                c.texCoords[s] = (m_tss[s][D3DTSS_TEXCOORDINDEX] & 0xFFFF) | (count != D3DTTFF_DISABLE ? count << 16 : 0) |
                    ((flags & D3DTTFF_PROJECTED) ? 1u << 24 : 0);
            }
            const float w = static_cast<float>(m_target->width()), h = static_cast<float>(m_target->height());
            c.target[0] = w;
            c.target[1] = h;
            c.target[2] = 1.0f / w;
            c.target[3] = 1.0f / h;
            if (!rhw)
            {
                colorValue(m_material.dcvDiffuse, c.materialDiffuse);
                colorValue(m_material.dcvAmbient, c.materialAmbient);
                colorValue(m_material.dcvSpecular, c.materialSpecular);
                colorValue(m_material.dcvEmissive, c.materialEmissive);
                colorDword(m_rs[D3DRENDERSTATE_AMBIENT], c.ambient);
                c.power = m_material.dvPower;
            }
            uint32_t flags = 0;
            if (rhw) flags |= kFlagRhw;
            if (!rhw && m_rs[D3DRENDERSTATE_LIGHTING]) flags |= kFlagLighting;
            if (ground)
            {
                flags |= kFlagGround | kFlagDiffuse;
                std::memcpy(c.groundTransform, m_ground, sizeof(m_ground));
            }
            else if (skin)
            {
                flags |= kFlagSkin;
                if (m_skin->normals) flags |= kFlagNormal;
                if (m_skin->normalizeSkinned) flags |= kFlagSkinNormalize;
                if (m_skin->vertexColor) flags |= kFlagDiffuse;
                if (m_skin->vertexColor && !m_skin->diffuse)
                {
                    flags |= kFlagSkinColor;
                    colorDword(m_skin->color, c.skinColor);
                }
            }
            else
            {
                if (fvf & D3DFVF_NORMAL) flags |= kFlagNormal;
                if (fvf & D3DFVF_DIFFUSE) flags |= kFlagDiffuse;
                if (fvf & D3DFVF_SPECULAR) flags |= kFlagSpecular;
            }
            if (!rhw)
            {
                // Read only by the lighting (not done for pretransformed vertices).
                if (m_rs[D3DRENDERSTATE_NORMALIZENORMALS]) flags |= kFlagNormalize;
                if (m_rs[D3DRENDERSTATE_LOCALVIEWER]) flags |= kFlagLocalViewer;
                if (m_rs[D3DRENDERSTATE_SPECULARENABLE]) flags |= kFlagSpecularOn;
                if (m_rs[D3DRENDERSTATE_COLORVERTEX]) flags |= kFlagColorVertex;
                c.materialSources = (m_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] & 3) | (m_rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE] & 3) << 2 |
                    (m_rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE] & 3) << 4 | (m_rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE] & 3) << 6;
            }
            if (m_depthBand)
            {
                flags |= kFlagDepthBand;
                c.depthMap[0] = m_depthMap[0];
                c.depthMap[1] = m_depthMap[1];
            }
            if (m_light)
            {
                if (!m_depthBand && !rhw)
                {
                    c.depthMap[0] = m_model[0];
                    c.depthMap[1] = m_model[1];
                }
                if (!rhw)
                {
                    std::memcpy(c.groundTransform, m_look.data(), sizeof(c.groundTransform));   // ff.hlsl's `veste`
                    if (m_look[1] >= 4.0f)
                    {
                        const uint32_t eyes = m_textures[0] ? m_textures[0]->eyes() : 0;
                        c.groundTransform[1] = m_look[1] >= 128.0f ? m_look[1] :       // the one who draws it has said which
                            eyes ? m_look[1] + 128.0f * static_cast<float>(eyes) : std::fmod(m_look[1], 4.0f);
                    }
                }
                c.depthMap[2] = m_worldScale;
                c.depthMap[3] = m_lightArt;
                // ff.hlsl's `vista` and `frameAt`. Untransformed vertices go through the viewport with Direct3D 9's pixel centers (half a
                // pixel down and right of today's); pretransformed ones are in the frame's pixels.
                const nvrhi::TextureDesc& world = m_worldColor->getDesc();
                const float s = m_worldScale, half = rhw ? 0.0f : 0.5f;
                const float vx = rhw ? 0.0f : static_cast<float>(m_viewport.dwX), vy = rhw ? 0.0f : static_cast<float>(m_viewport.dwY);
                const float vw = rhw ? w : static_cast<float>(m_viewport.dwWidth), vh = rhw ? h : static_cast<float>(m_viewport.dwHeight);
                const float across = 1.0f / static_cast<float>(world.width), down = 1.0f / static_cast<float>(world.height);
                const float x = static_cast<float>(m_worldFrame.left) + m_shift[0], y = static_cast<float>(m_worldFrame.top) + m_shift[1];
                const float* const beside = Luce::jitter();
                const float left = x + (vx + half) * s + (rhw ? 0.0f : m_model[2] + (m_sign ? beside[0] : 0.0f)),
                    top = y + (vy + half) * s + (rhw ? 0.0f : m_model[3] + (m_sign ? beside[1] : 0.0f));
                c.materialSpecular[0] = vw * s * across;
                c.materialSpecular[1] = vh * s * down;
                c.materialSpecular[2] = (2.0f * left + vw * s) * across - 1.0f;
                c.materialSpecular[3] = 1.0f - (2.0f * top + vh * s) * down;
                c.ambient[0] = x;
                c.ambient[1] = y;
                c.ambient[2] = Luce::jitter()[0];
                c.ambient[3] = Luce::jitter()[1];
                if (rhw && !ground)
                {
                    std::memcpy(c.groundTransform, Luce::wind(), sizeof(c.groundTransform));    // ff.hlsl's `vento`
                    const float* shore = Luce::shore();                                         // ... and its `riva`
                    c.skinColor[0] = shore[0] - static_cast<float>(m_worldFrame.left);
                    c.skinColor[1] = shore[1] - static_cast<float>(m_worldFrame.top);
                    c.skinColor[2] = shore[2];
                    // ... and its `opening`: these draws transform no texture coordinates.
                    static_assert(sizeof(m_openings) == sizeof(c.texTransform));
                    Openings where = m_openings;
                    for (Opening& o : where)
                    {
                        o = {x + o.x * s, y + o.y * s, o.reach * s, o.left};
                    }
                    std::memcpy(c.texTransform, where.data(), sizeof(c.texTransform));
                }
            }
            c.flags = flags;
            if (flags & kFlagLighting)
            {
                for (DWORD i = 0; i < m_lights.size() && c.lightCount < 8; ++i)
                {
                    const Light& slot = m_lights[i];
                    if (!slot.set || !slot.enabled)
                    {
                        continue;
                    }
                    const D3DLIGHT7& l = slot.light;
                    LightConstants& out = c.lights[c.lightCount++];
                    out = {};
                    colorValue(l.dcvDiffuse, out.diffuse);
                    colorValue(l.dcvSpecular, out.specular);
                    colorValue(l.dcvAmbient, out.ambient);
                    const D3DVECTOR& p = l.dvPosition;
                    out.position[0] = p.x * view._11 + p.y * view._21 + p.z * view._31 + view._41;
                    out.position[1] = p.x * view._12 + p.y * view._22 + p.z * view._32 + view._42;
                    out.position[2] = p.x * view._13 + p.y * view._23 + p.z * view._33 + view._43;
                    const float type = l.dltType == D3DLIGHT_PARALLELPOINT ? 3.0f : static_cast<float>(l.dltType);
                    out.position[3] = type;
                    const D3DVECTOR& d = l.dvDirection;
                    float dx = d.x * view._11 + d.y * view._21 + d.z * view._31;
                    float dy = d.x * view._12 + d.y * view._22 + d.z * view._32;
                    float dz = d.x * view._13 + d.y * view._23 + d.z * view._33;
                    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (len > 0.0f)
                    {
                        dx /= len;
                        dy /= len;
                        dz /= len;
                    }
                    out.direction[0] = dx;
                    out.direction[1] = dy;
                    out.direction[2] = dz;
                    out.attenuation[0] = l.dvRange > 0.0f ? l.dvRange : 3.4e38f;
                    out.attenuation[1] = l.dvAttenuation0;
                    out.attenuation[2] = l.dvAttenuation1;
                    out.attenuation[3] = l.dvAttenuation2;
                    out.spot[0] = l.dvFalloff;
                    out.spot[1] = std::cos(l.dvTheta * 0.5f);
                    out.spot[2] = std::cos(l.dvPhi * 0.5f);
                }
            }
            // Written again only when it differs from the last block of this command list.
            const uint32_t bytes = static_cast<uint32_t>(offsetof(VertexConstants, lights) + c.lightCount * sizeof(LightConstants));
            if (bytes != m_lastVsBytes || m_lastVsEpoch != Context::epoch() || std::memcmp(&c, m_lastVs, bytes) != 0)
            {
                if (writeBlock(&c, bytes, m_vsBase))
                {
                    std::memcpy(m_lastVs, &c, bytes);
                    m_lastVsBytes = bytes;
                    m_lastVsEpoch = Context::epoch();
                }
                else
                {
                    m_lastVsBytes = 0;
                }
            }
        }
        if (m_psDirty)
        {
            m_psDirty = false;
            const DWORD* s0 = m_tss[0];
            const DWORD* s1 = m_tss[1];
            const auto ops = [](DWORD colorOp, const DWORD* s) {
                return (colorOp & 255) | (s[D3DTSS_COLORARG1] & 255) << 8 | (s[D3DTSS_COLORARG2] & 255) << 16 |
                    (s[D3DTSS_ALPHAOP] & 255) << 24;
            };
            const auto args = [](const DWORD* s, const Surface* texture) {
                return (s[D3DTSS_ALPHAARG1] & 63) | (s[D3DTSS_ALPHAARG2] & 63) << 6 | (texture ? 1u << 12 : 0u);
            };
            m_stageState[0] = ops(s0[D3DTSS_COLOROP], s0);
            m_stageState[1] = ops(s0[D3DTSS_COLOROP] == D3DTOP_DISABLE ? D3DTOP_DISABLE : s1[D3DTSS_COLOROP], s1);
            m_stageState[2] = args(s0, m_textures[0]) | args(s1, m_textures[1]) << 16;
            // A drawing between two of its pictures: where they are written in the ring, in the factor's place.
            const uint32_t between = m_light && rhw && !ground ? Moves::place(m_rs[Moves::kState]) : 0;
            m_moves = between != 0;
            m_textureFactor = m_moves ? between : m_rs[D3DRENDERSTATE_TEXTUREFACTOR];
            m_mapSnow = m_light || skin || !m_textures[0] ? 0 : Luce::onMap(m_textures[0]->snows());
            m_mapInk = m_light || skin || !Config::ui.mapInk ? OfMap::None : m_ofMap;
            m_alphaState = (m_rs[D3DRENDERSTATE_ALPHATESTENABLE] ? m_rs[D3DRENDERSTATE_ALPHAFUNC] & 15 : 0) |
                (m_rs[D3DRENDERSTATE_SPECULARENABLE] ? 16u : 0u) | (m_psFilter ? 32u : 0u) |
                (m_rs[D3DRENDERSTATE_ALPHAREF] & 0xFF) << 8;
        }
    }

    namespace
    {
        // The bits of a pipeline's key (Shared::PipelineKey).
        constexpr uint32_t kBlendTargetAlpha = 1u << 11;                                    // blend: the target has an alpha of its own
        constexpr uint32_t kRasterWireframe = 4, kRasterSpriteArray = 8, kRasterLight = 16, kRasterMoves = 32,  // raster, beside the cull mode
            kRasterSunk = 64, kRasterSign = 128, kRasterHidden = 256, kRasterCovers = 512, kRasterShade = 1024, kRasterTouch = 2048;

        // What a pipeline is, all of it from its key.
        nvrhi::GraphicsPipelineDesc describe(const Shared::PipelineKey& key)
        {
            const DWORD fvf = key.fvf;
            const bool spriteArray = (key.raster & kRasterSpriteArray) != 0;
            nvrhi::GraphicsPipelineDesc desc;
            desc.VS = fvf == kSkinStreamFvf ? g_shared->binding->skinStreamShader(false) : groundOneKey(fvf)
                ? g_shared->binding->groundOnePassShader(false) : g_shared->binding->vertexShader(fvf == kGroundFvf || fvf == kGroundArrFvf);
            desc.PS = fvf == kSkinStreamFvf ? g_shared->binding->skinStreamShader(true) : spriteArray
                ? g_shared->binding->groundArrayShader(false) : groundArrKey(fvf)
                ? g_shared->binding->groundArrayShader(fvf == kGroundOneArrFvf) : fvf == kGroundOneFvf
                ? g_shared->binding->groundOnePassShader(true) : g_shared->binding->pixelShader(fvf == kGroundFvf);
            if (key.raster & kRasterLight)
            {
                // The targets beside the color, written with each output's alpha as its coverage: the ground says only what shape it shows and
                // how steep that is (ff.hlsl's psGround; the ways of drawing it without sheet arrays leave them as they were cleared).
                const bool ground = groundKey(fvf), steep = groundArrKey(fvf);
                // What isn't placed in the frame's pixels already moves: the models, the particles of spells and smoke. The shape's alpha says
                // how much of a pixel they are (luce.hlsl's Accumula); a drawing in front of them takes it away again.
                const bool moves = !ground && !Fvf::pretransformed(fvf), model = fvf == kSkinStreamFvf || skinKey(fvf) || (fvf & D3DFVF_NORMAL) != 0;
                if (steep)
                {
                    const bool one = fvf == kGroundOneArrFvf;
                    desc.VS = Luce::shader(one ? Luce::Draw::GroundVertex : Luce::Draw::GroundLayerVertex);
                    desc.PS = Luce::shader(one ? Luce::Draw::GroundPixel : Luce::Draw::GroundLayerPixel);
                }
                else if (!ground)
                {
                    const bool stream = fvf == kSkinStreamFvf;
                    desc.VS = Luce::shader(stream ? Luce::Draw::SkinVertex : Luce::Draw::Vertex);
                    desc.PS = Luce::shader(stream ? Luce::Draw::SkinPixel : spriteArray ? Luce::Draw::ArrayPixel : key.raster & kRasterMoves ? Luce::Draw::MovesPixel
                        : Luce::Draw::Pixel);
                }
                for (uint32_t i = 1; i <= Luce::kTargets; ++i)
                {
                    nvrhi::BlendState::RenderTarget& extra = desc.renderState.blendState.targets[i];
                    if (ground)
                    {
                        extra.setColorWriteMask(steep && i == 1 ? nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue
                            : nvrhi::ColorMask(0));
                    }
                    extra.setBlendEnable(true).setSrcBlend(i == Luce::kTargets ? nvrhi::BlendFactor::One : nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha).setSrcBlendAlpha(moves ? nvrhi::BlendFactor::One : nvrhi::BlendFactor::Zero)
                        .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
                    if (i == 1)
                    {
                        extra.setSrcBlendAlpha(nvrhi::BlendFactor::SrcAlpha);       // 1 again where something solid is drawn, a little less for ff.hlsl's mark
                    }
                    if (i == 2 && key.raster & kRasterMoves)
                    {
                        extra.setSrcBlendAlpha(nvrhi::BlendFactor::ConstantColor);  // it moves too, but it is no one (Luce::kStirs)
                    }
                    if (i == 2 && moves && !model)
                    {
                        extra.setColorWriteMask(nvrhi::ColorMask::Alpha);
                    }
                    if (i == 2 && key.raster & kRasterSign)
                    {
                        extra.setSrcBlendAlpha(nvrhi::BlendFactor::ConstantColor);  // it stands, but it beats (Luce::kSign)
                    }
                }
            }
            if (key.raster & kRasterSunk)
            {
                // Its color alone, and not the target's alpha: what shape is there, and how much water, stays as it was.
                const auto color = nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue;
                for (uint32_t i = 0; i <= Luce::kTargets; ++i)
                {
                    desc.renderState.blendState.targets[i].setColorWriteMask(i ? nvrhi::ColorMask(0) : color);
                }
            }
            desc.inputLayout = inputLayout(fvf);
            desc.primType = static_cast<nvrhi::PrimitiveType>(key.prim);
            g_shared->binding->addLayouts(desc);
            if (key.blend)
            {
                const bool targetAlpha = (key.blend & kBlendTargetAlpha) != 0;
                DWORD src = key.blend >> 1 & 31, dst = key.blend >> 6 & 31;
                if (src == D3DBLEND_BOTHSRCALPHA)
                {
                    src = D3DBLEND_SRCALPHA;
                    dst = D3DBLEND_INVSRCALPHA;
                }
                else if (src == D3DBLEND_BOTHINVSRCALPHA)
                {
                    src = D3DBLEND_INVSRCALPHA;
                    dst = D3DBLEND_SRCALPHA;
                }
                desc.renderState.blendState.targets[0].setBlendEnable(true).setSrcBlend(blendFactor(src, targetAlpha)).setDestBlend(blendFactor(dst, targetAlpha))
                    .setSrcBlendAlpha(blendFactor(src, targetAlpha)).setDestBlendAlpha(blendFactor(dst, targetAlpha));
            }
            if (key.raster & kRasterHidden)
            {
                // Its one target is the shape (Luce::hidden), and that is there or not. The alpha says where something is hidden, whatever covers it.
                desc.PS = Luce::shader(Luce::Draw::HiddenPixel);
                desc.renderState.blendState = {};
                desc.renderState.blendState.targets[0].setBlendEnable(true).setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                    .setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                    .setColorWriteMask(key.raster & kRasterCovers ? nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue : nvrhi::ColorMask::All);
            }
            if (key.raster & kRasterShade)
            {
                // A character laid down on the ground (Luce::shades): of all that lies there the most.
                const bool touch = (key.raster & kRasterTouch) != 0;
                desc.VS = Luce::shader(Luce::Draw::ShadeVertex);
                desc.PS = Luce::shader(touch ? Luce::Draw::TouchPixel : Luce::Draw::ShadePixel);
                desc.renderState.blendState = {};
                desc.renderState.blendState.targets[0].setBlendEnable(true).setSrcBlend(nvrhi::BlendFactor::One).setDestBlend(nvrhi::BlendFactor::One)
                    .setBlendOp(nvrhi::BlendOp::Max).setSrcBlendAlpha(nvrhi::BlendFactor::One).setDestBlendAlpha(nvrhi::BlendFactor::One).setBlendOpAlpha(nvrhi::BlendOp::Max)
                    .setColorWriteMask(touch ? nvrhi::ColorMask::Alpha : nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue);
                desc.renderState.blendState.targets[1] = desc.renderState.blendState.targets[0];
                desc.renderState.blendState.targets[1].setColorWriteMask(touch ? nvrhi::ColorMask(0) : nvrhi::ColorMask::Red);
            }
            nvrhi::DepthStencilState& ds = desc.renderState.depthStencilState;
            ds.setDepthTestEnable(key.depth != 0).setDepthWriteEnable((key.depth & 2) != 0).setDepthFunc(compare(key.depth >> 2)).setStencilEnable(key.stencil[0] != 0);
            if (key.stencil[0])
            {
                nvrhi::DepthStencilState::StencilOpDesc op;
                op.setFailOp(stencilOp(key.stencil[0] >> 5 & 15)).setDepthFailOp(stencilOp(key.stencil[0] >> 9 & 15))
                    .setPassOp(stencilOp(key.stencil[0] >> 13 & 15)).setStencilFunc(compare(key.stencil[0] >> 1 & 15));
                ds.setFrontFaceStencil(op).setBackFaceStencil(op).setStencilRefValue(static_cast<uint8_t>(key.stencil[1]))
                    .setStencilReadMask(static_cast<uint8_t>(key.stencil[2])).setStencilWriteMask(static_cast<uint8_t>(key.stencil[2] >> 16));
            }
            nvrhi::RasterState& raster = desc.renderState.rasterState;
            switch (key.raster & 3)
            {
            case D3DCULL_CW: raster.setCullFront(); break;
            case D3DCULL_CCW: raster.setCullBack(); break;
            default: raster.setCullNone(); break;
            }
            // The scissor is Direct3D 7's viewport (setup): NVRHI applies it only with scissorEnable, else the draws are
            // clipped to the NVRHI viewport, which is the whole target for pretransformed vertices (the overview map's
            // tiles reach far past its window).
            raster.setFrontCounterClockwise(false).setDepthClipEnable(true).setScissorEnable(true);
            if (key.raster & kRasterWireframe)
            {
                raster.setFillWireframe();
            }
            return desc;
        }
    }

    // The pipelines the world will want, to be made ahead (pipelines.h). They are what the logs of its first minutes say ([Debug] D3DStats); one that
    // is missing here is made when it is wanted, and one that is off by a state the shaders don't know costs next to nothing then.
    void Device::expectPipelines()
    {
        struct Used
        {
            DWORD fvf;
            uint32_t blend, depth;
        };
        static constexpr uint32_t kOver = 0x18B, kLayered = 0x185, kAdd = 0x85, kGlow = 0x8B;   // blend: alpha over the rest; the same, multiplied already; added; added by alpha
        static constexpr uint32_t kSeen = 0x11, kPlaced = 0x13;                                 // depth: tested; tested and written
        static constexpr Used kWorld[] = {
            {kGroundOneArrFvf, kLayered, 0}, {kGroundArrFvf, kOver, 0}, {0x1C4, kOver, 0}, {0x1C4, kOver, kSeen}, {kSkinStreamFvf, kOver, kPlaced},
            {kSkinDiffuseFvf, kOver, kPlaced}, {0x1C2, kOver, kSeen}, {0x1C2, kAdd, kSeen}, {0x1C2, kGlow, kSeen}, {0x1C4, kGlow, kSeen}, {0x112, kOver, kPlaced},
            {0x1E2, kOver, kPlaced}, {0x1E2, kGlow, kSeen}, {0x1E2, kOver, kSeen}, {0x1C2, kOver, 0}, {0x1C2, kGlow, 0}, {kSkinStreamFvf, kGlow, kSeen}, {0x244, kOver, 0},
            {kGroundFvf, kOver, 0},
        };
        static constexpr Used kFrame[] = {
            {0x244, kOver, 0}, {0x244, kGlow, 0}, {0x1C4, kOver, 0}, {0x1C4, kGlow, 0}, {0x1C4, kOver, kPlaced}, {0x112, kOver, kPlaced}, {0x112, kAdd, kSeen},
            {0x152, kOver, kSeen},
        };
        // Without the light the game's own shadows are there too.
        static constexpr Used kUnlit[] = {{0x1C4, kAdd, 0}, {kSkinStreamFvf, kOver, kSeen}};

        const bool light = Config::render.luce && bindlessTextures() && (Luce::reach(Hdr::most()), Luce::expect());
        const nvrhi::Format depth = gpuFormat(d9::D3DFMT_D24S8);
        const auto expect = [&](const Used& u, const nvrhi::FramebufferInfo& info, uint32_t raster) {
            Shared::PipelineKey key = {};
            key.fvf = u.fvf;
            key.prim = static_cast<uint32_t>(nvrhi::PrimitiveType::TriangleList);
            key.blend = u.blend | (m_target->format() == d9::D3DFMT_A8R8G8B8 ? kBlendTargetAlpha : 0u);
            key.depth = u.depth;
            key.raster = D3DCULL_NONE | raster;
            Pipelines::expect(describe(key), info);
        };
        nvrhi::FramebufferInfo world, lit;
        world.addColorFormat(nvrhi::Format::BGRA8_UNORM).setDepthFormat(depth);
        lit.addColorFormat(nvrhi::Format::BGRA8_UNORM).setDepthFormat(depth);
        Luce::addTargets(lit);
        if (light)
        {
            for (const Used& u : kWorld)
            {
                expect(u, lit, kRasterLight);
            }
            expect({kSkinStreamFvf, kOver, kPlaced}, lit, kRasterLight | kRasterSunk);
            nvrhi::FramebufferInfo hidden;
            Luce::addHidden(hidden);
            expect({0x1C4, kOver, 0}, hidden, kRasterLight | kRasterHidden);
            expect({0x1C4, kOver, 0}, hidden, kRasterLight | kRasterHidden | kRasterCovers);
            nvrhi::FramebufferInfo shades;
            Luce::addShades(shades);
            expect({kSkinStreamFvf, 0, 0}, shades, kRasterLight | kRasterShade);
            expect({kSkinStreamFvf, 0, 0}, shades, kRasterLight | kRasterShade | kRasterTouch);
            if (Config::render.smoothPictures)
            {
                Moves::prepare();
                expect({0x1C4, kOver, 0}, lit, kRasterLight | kRasterMoves);
            }
        }
        const nvrhi::Format color = m_target->gpu()->getDesc().format;
        if (Config::render.smaa > 0)
        {
            Smaa::expect(color);
        }
        Filtri::expect(color);      // whichever is chosen, also none: Ctrl and LuceKey ask for one while playing
        nvrhi::FramebufferInfo frame;
        frame.addColorFormat(color);
        if (Surface* z = depthSurface())
        {
            frame.setDepthFormat(z->gpu()->getDesc().format);
        }
        for (const Used& u : kFrame)
        {
            expect(u, frame, 0);
        }
        for (const Used& u : kWorld)
        {
            expect(u, world, 0);
        }
        for (const Used& u : kUnlit)
        {
            expect(u, world, 0);
        }
        Pipelines::makeExpected();
    }

    nvrhi::IGraphicsPipeline* Device::pipeline(DWORD fvf, nvrhi::PrimitiveType type, nvrhi::IFramebuffer* fb)
    {
        const nvrhi::FramebufferInfoEx& info = fb->getFramebufferInfo();
        Surface* depth = depthSurface();
        const bool hidden = m_light && m_rs[Luce::kHidden];
        const bool zOn = depth && !hidden && m_rs[D3DRENDERSTATE_ZENABLE] != D3DZB_FALSE;
        const bool stencilOn = depth && !hidden && m_rs[D3DRENDERSTATE_STENCILENABLE] && Format::stencil(depth->format());
        Shared::PipelineKey key = {};
        key.fvf = fvf;
        key.prim = static_cast<uint32_t>(type);
        key.blend = m_rs[D3DRENDERSTATE_ALPHABLENDENABLE] ? 1u | (m_rs[D3DRENDERSTATE_SRCBLEND] & 31) << 1 |
            (m_rs[D3DRENDERSTATE_DESTBLEND] & 31) << 6 | (m_target->format() == d9::D3DFMT_A8R8G8B8 ? kBlendTargetAlpha : 0u) : 0u;
        key.depth = zOn ? 1u | (m_rs[D3DRENDERSTATE_ZWRITEENABLE] ? 2u : 0u) | (m_rs[D3DRENDERSTATE_ZFUNC] & 15) << 2 : 0u;
        m_depthWritten |= (key.depth & 2u) != 0;
        const bool spriteArray = m_spriteArray0 && !groundKey(fvf) && fvf != kSkinStreamFvf;
        key.raster = (m_rs[D3DRENDERSTATE_CULLMODE] & 3) | (m_rs[D3DRENDERSTATE_FILLMODE] == D3DFILL_WIREFRAME ? kRasterWireframe : 0u) |
            (spriteArray ? kRasterSpriteArray : 0u) | (m_light ? kRasterLight : 0u) | (m_moves ? kRasterMoves : 0u) |
            (m_light && m_sunk ? kRasterSunk : 0u) | (m_light && m_sign ? kRasterSign : 0u) | (!hidden ? 0u : m_rs[Luce::kHidden] == 2 ? kRasterHidden | kRasterCovers : kRasterHidden);
        if (stencilOn)
        {
            key.stencil[0] = 1u | (m_rs[D3DRENDERSTATE_STENCILFUNC] & 15) << 1 | (m_rs[D3DRENDERSTATE_STENCILFAIL] & 15) << 5 |
                (m_rs[D3DRENDERSTATE_STENCILZFAIL] & 15) << 9 | (m_rs[D3DRENDERSTATE_STENCILPASS] & 15) << 13;
            key.stencil[1] = m_rs[D3DRENDERSTATE_STENCILREF] & 0xFF;
            key.stencil[2] = (m_rs[D3DRENDERSTATE_STENCILMASK] & 0xFF) | (m_rs[D3DRENDERSTATE_STENCILWRITEMASK] & 0xFF) << 16;
        }
        key.color = info.colorFormats.empty() ? nvrhi::Format::UNKNOWN : info.colorFormats[0];
        key.depthFormat = info.depthFormat;
        // Draw after draw mostly the same pipeline: compared with the last one before the map is asked (entries of the
        // map are never removed, so the pointer stays good).
        if (g_shared->lastPipeline && g_shared->lastPipelineKey == key)
        {
            return g_shared->lastPipeline;
        }
        auto it = g_shared->pipelines.find(key);
        if (it != g_shared->pipelines.end())
        {
            g_shared->lastPipelineKey = key;
            g_shared->lastPipeline = it->second;
            return g_shared->lastPipeline;
        }

        // The game draws its first picture itself, the films are over: time to make the world's.
        if (g_shared->pipelines.empty())
        {
            expectPipelines();
        }
        LARGE_INTEGER before, after, frequency;
        QueryPerformanceCounter(&before);
        nvrhi::GraphicsPipelineHandle pipeline = Pipelines::get(describe(key), info);
        QueryPerformanceCounter(&after);
        if (Config::debug.d3dStats && QueryPerformanceFrequency(&frequency))
        {
            LOG("NVRHI backend: pipeline {}: FVF {:x}, primitive type {}, blend {:x}, depth {:x}, raster {:x}, stencil {:x} {:x} {:x}, formats {} {}{}, {:.1f} ms",
                g_shared->pipelines.size() + 1, fvf, key.prim, key.blend, key.depth, key.raster, key.stencil[0], key.stencil[1], key.stencil[2],
                static_cast<int>(key.color), static_cast<int>(key.depthFormat), m_light ? ", light" : m_worldView ? ", world" : "",
                static_cast<double>(after.QuadPart - before.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart));
        }
        if (!pipeline)
        {
            LOG("NVRHI backend: pipeline for FVF {:x}, primitive type {}, blend {:x}, depth {:x} could not be created", fvf, key.prim, key.blend, key.depth);
        }
        g_shared->pipelines.emplace(key, pipeline);
        g_shared->lastPipelineKey = key;
        g_shared->lastPipeline = pipeline;
        static size_t logged = 0;
        if (g_shared->pipelines.size() >= logged + 64)
        {
            logged = g_shared->pipelines.size();
            LOG("NVRHI backend: {} pipelines", logged);
        }
        return pipeline;
    }

    void Device::keepBehindMap()
    {
        m_mapBegins = false;
        nvrhi::ITexture* const target = m_target ? m_target->gpu() : nullptr;
        if (!target)
        {
            return;
        }
        const nvrhi::TextureDesc& t = target->getDesc();
        if (!m_behindMap || m_behindMap->getDesc().width != t.width || m_behindMap->getDesc().height != t.height || m_behindMap->getDesc().format != t.format)
        {
            if (m_behindMap)
            {
                Context::forget(m_behindMap);
            }
            m_behindMap = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(t.width).setHeight(t.height).setFormat(t.format)
                .setDebugName("what the map lies on").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
        }
        if (m_behindMap)
        {
            Context::commands()->copyTexture(m_behindMap, nvrhi::TextureSlice(), target, nvrhi::TextureSlice());
        }
    }

    nvrhi::IBindingSet* Device::textureBindings(bool model)
    {
        TextureBinding::Stages stages;
        if (m_mapBegins && !m_light && Config::ui.mapInk)
        {
            keepBehindMap();
        }
        // Whether a texture has smaller sizes of itself, and whether it is an array.
        const bool bindless = g_shared->binding->bindless();
        const auto kind = [bindless](nvrhi::ITexture* texture) {
            struct { bool levels, array; } is = {false, false};
            if (texture && bindless)
            {
                const Bindless::Known k = Bindless::known(texture);
                is = {k.levels, k.array};
            }
            else if (texture)
            {
                const nvrhi::TextureDesc& d = texture->getDesc();
                is = {d.mipLevels > 1, d.dimension == nvrhi::TextureDimension::Texture2DArray};
            }
            return is;
        };
        for (DWORD s = 0; s < kShaderStages; ++s)
        {
            const bool modelMips = model && s == 0 && m_textures[s] && !m_groundArrays[s];
            nvrhi::ITexture* texture = s < 2 && m_groundArrays[s] ? m_groundArrays[s] : modelMips ? m_textures[s]->mipped()
                : m_textures[s] ? m_textures[s]->texture() : nullptr;    // uploads CPU changes
            stages.textures[s] = texture ? texture : Context::whiteTexture();
            const auto is = kind(texture);
            const DWORD* t = m_tss[s];
            // GroundMips: the ground's sheet arrays are sampled through their mips (the game asks for none: it has none).
            // SpriteMips: the batcher's atlas pages have levels too; in the world view they're used (zoomed out; zoomed in
            // level 0 is the one picked anyway), elsewhere (UI) not.
            // One of Ancaria's sheets drawn without her light: its pieces lie edge to edge, so nothing is blended across them,
            // neither texels nor sizes; the size nearest to the screen's is picked.
            const bool sheet = !m_light && m_textures[s] && m_textures[s]->relief() && !(s < 2 && m_groundArrays[s]);
            const bool spriteMips = (m_inWorld || m_worldView) && texture && !(s < 2 && m_groundArrays[s]) && is.levels && !sheet && !modelMips;
            // [Render] SpriteArrays: the slice rides in u; clamped to it (its rest repeats the piece's edges).
            const bool spriteArray = s == 0 && !m_groundArrays[0] && is.array;
            const DWORD addressU = spriteArray ? DWORD(D3DTADDRESS_CLAMP) : t[D3DTSS_ADDRESSU];
            const DWORD addressV = spriteArray ? DWORD(D3DTADDRESS_CLAMP) : t[D3DTSS_ADDRESSV];
            // A picture of Ancaria's in the interface (a pointer): drawn at whatever size the interface has, from the levels around it.
            const bool drawn = !m_inWorld && !m_worldView && m_textures[s] && m_textures[s]->ancaria() && !m_textures[s]->relief() &&
                !(s < 2 && m_groundArrays[s]) && is.levels;
            const bool mips = spriteMips || drawn || (s < 2 && m_groundArrays[s] && m_groundMipAnisotropy > 0);
            if (s == 0)
            {
                m_spriteMips0 = spriteMips;
                m_spriteArray0 = spriteArray;
            }
            if (modelMips && is.levels)
            {
                stages.samplers[s] = Context::sampler(addressU, addressV, true, true, D3DTFP_LINEAR, 0, 8);
                continue;
            }
            stages.samplers[s] = Context::sampler(addressU, addressV, (mips && !spriteMips) || t[D3DTSS_MAGFILTER] != D3DTFG_POINT,
                mips || t[D3DTSS_MINFILTER] != D3DTFN_POINT, mips ? DWORD(D3DTFP_LINEAR) : sheet ? DWORD(D3DTFP_POINT) : t[D3DTSS_MIPFILTER],
                t[D3DTSS_ADDRESSU] == D3DTADDRESS_BORDER || t[D3DTSS_ADDRESSV] == D3DTADDRESS_BORDER ? t[D3DTSS_BORDERCOLOR] : 0,
                mips && !spriteMips && !drawn ? static_cast<uint32_t>(m_groundMipAnisotropy) : 1u);
        }
        static_assert(kShaderStages == TextureBinding::kStages);
        // Ancaria: a picture's relief goes with it in stage 1, sampled the same way, while that stage does nothing (the game turns it
        // off and leaves the last ground layer's texture bound).
        m_relief1 = false;
        if (m_light && m_textures[0] && !m_groundArrays[0] && (!m_textures[1] || m_tss[1][D3DTSS_COLOROP] == D3DTOP_DISABLE))
        {
            if (nvrhi::ITexture* relief = m_textures[0]->relief())
            {
                m_relief1 = true;
                stages.textures[1] = relief;
                stages.samplers[1] = Context::sampler(D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP, true, true, D3DTFP_LINEAR, 0);
            }
            else if (model && Figures::on())
            {
                // What a character wears: what its texture shows as a shape, and how it shines (figures.h).
                if (nvrhi::ITexture* wears = m_textures[0]->wears())
                {
                    m_relief1 = true;
                    stages.textures[1] = wears;
                    stages.samplers[1] = stages.samplers[0];
                }
            }
        }
        if (m_light && m_rs[Moves::kState])
        {
            stages.samplers[1] = Context::sampler(D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP, true, true, D3DTFP_LINEAR, 0);
        }
        if (m_ofMap == OfMap::Dark && !m_light && m_behindMap)
        {
            stages.textures[1] = m_behindMap;
        }
        m_stages = stages;
        const TextureBinding::Prepared p = g_shared->binding->prepare(this, stages);
        m_textureSlots = p.textureSlots;
        m_samplerSlots = p.samplerSlots;
        return p.set;
    }

    bool Device::bindlessTextures() const
    {
        return g_shared && g_shared->binding->bindless();
    }

    namespace
    {
        Device* g_pendingDevice = nullptr;

        Device* g_heldDevice = nullptr;

        void flushHeldDevice()
        {
            if (g_heldDevice)
            {
                g_heldDevice->flushHeld();
            }
        }

        void flushPendingDevice()
        {
            if (g_pendingDevice)
            {
                g_pendingDevice->flushPending();
            }
        }

        // drawMerged hands over what it holds when it is that much, and when so many states are among it.
        constexpr size_t kHeldBytes = 1u << 20;
        constexpr uint32_t kHeldStates = 64;

        bool sameState(const nvrhi::GraphicsState& a, const nvrhi::GraphicsState& b)
        {
            if (a.pipeline != b.pipeline || a.framebuffer != b.framebuffer || a.bindings.size() != b.bindings.size() ||
                a.viewport.viewports.size() != b.viewport.viewports.size() || a.viewport.scissorRects.size() != b.viewport.scissorRects.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.bindings.size(); ++i)
            {
                if (a.bindings[i] != b.bindings[i])
                {
                    return false;
                }
            }
            for (size_t i = 0; i < a.viewport.viewports.size(); ++i)
            {
                if (a.viewport.viewports[i] != b.viewport.viewports[i])
                {
                    return false;
                }
            }
            for (size_t i = 0; i < a.viewport.scissorRects.size(); ++i)
            {
                if (a.viewport.scissorRects[i] != b.viewport.scissorRects[i])
                {
                    return false;
                }
            }
            return true;
        }
    }

    void Device::flushPending()
    {
        flushSkinBatch();
        flushMerged();
    }

    void Device::flushSkinBatch()
    {
        SkinBatch& b = m_skinBatch;
        if (!b.active)
        {
            return;
        }
        b.active = false;
        if (g_pendingDevice == this && !m_pending.active)
        {
            g_pendingDevice = nullptr;
        }
        const uint32_t n = static_cast<uint32_t>(b.args.size());
        Context::Upload args{}, words{};
        if (n && b.epoch == Context::epoch() &&
            Context::upload(n * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)), args) &&
            Context::upload(n * static_cast<uint32_t>(sizeof(DrawWords)), words))
        {
            std::memcpy(args.data, b.args.data(), n * sizeof(nvrhi::DrawIndexedIndirectArguments));
            std::memcpy(words.data, b.words.data(), n * sizeof(DrawWords));
            nvrhi::GraphicsState& state = b.state;
            bindBuffers(state, b.vertices, b.indices);
            state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(words.buffer).setSlot(3).setOffset(words.offset));
            state.indirectParams = args.buffer;
            Context::Cmd* cmd = Context::commandsKeepPending();
            cmd->mark("figures");
            cmd->setGraphicsState(state);
            cmd->setPushConstants(b.words.data(), sizeof(DrawWords));     // unread by the batch shaders; the layout has them
            cmd->drawIndexedMany(b.args.data(), args.offset, n);
            cmd->mark(nullptr);
            state.indirectParams = nullptr;
        }
        b.args.clear();
        b.words.clear();
    }

    void Device::drawShades(Context::Cmd* cmd, const Luce::View& view)
    {
        Shades& s = m_shades;
        nvrhi::IFramebuffer* const fb = s.count && s.epoch == Context::epoch() ? Luce::shades(cmd) : nullptr;
        if (fb)
        {
            float way[2] = {};
            const bool falls = Luce::falls(view, way);
            const nvrhi::TextureDesc& world = m_worldColor->getDesc();
            for (size_t i = 0; i < s.count; ++i)
            {
                Shades::Group& g = s.groups[i];
                const uint32_t n = static_cast<uint32_t>(g.args.size());
                Context::Upload args{}, words{};
                if (!Context::upload(n * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)), args) ||
                    !Context::upload(n * static_cast<uint32_t>(sizeof(DrawWords)), words))
                {
                    continue;
                }
                std::memcpy(args.data, g.args.data(), n * sizeof(nvrhi::DrawIndexedIndirectArguments));
                std::memcpy(words.data, g.words.data(), n * sizeof(DrawWords));
                nvrhi::GraphicsState state;
                state.framebuffer = fb;
                state.bindings = g.bindings;
                state.viewport.addViewport(nvrhi::Viewport(0.0f, static_cast<float>(world.width), 0.0f, static_cast<float>(world.height), 0.0f, 1.0f));
                state.viewport.addScissorRect(nvrhi::Rect(m_worldDrawn.left, m_worldDrawn.right, m_worldDrawn.top, m_worldDrawn.bottom));
                bindBuffers(state, g.vertices, g.indices);
                state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(words.buffer).setSlot(3).setOffset(words.offset));
                state.indirectParams = args.buffer;
                for (const int down : {0, 1})
                {
                    if (down ? falls && Luce::lighter() : !falls)       // a weak card draws them once: under the sun their feet's own shadow holds them to the ground
                    {
                        continue;
                    }
                    if (!s.pipelines[down])
                    {
                        Shared::PipelineKey key = {};
                        key.fvf = kSkinStreamFvf;
                        key.prim = static_cast<uint32_t>(nvrhi::PrimitiveType::TriangleList);
                        key.raster = D3DCULL_NONE | kRasterLight | kRasterShade | (down ? kRasterTouch : 0u);
                        s.pipelines[down] = Pipelines::get(describe(key), fb->getFramebufferInfo());
                    }
                    if (!s.pipelines[down])
                    {
                        continue;
                    }
                    state.pipeline = s.pipelines[down];
                    DrawWords push = {};
                    push[offsetof(DrawConstants, stage0) / 4] = std::bit_cast<uint32_t>(down ? 0.0f : way[0]);     // ff.hlsl, SHADE
                    push[offsetof(DrawConstants, stage1) / 4] = std::bit_cast<uint32_t>(down ? 0.0f : way[1]);
                    cmd->mark("figures' shadows");
                    cmd->setGraphicsState(state);
                    cmd->setPushConstants(push.data(), sizeof(push));
                    cmd->drawIndexedMany(g.args.data(), args.offset, n);
                    cmd->mark(nullptr);
                }
            }
        }
        s.count = 0;
    }

    void Device::flushHeld()
    {
        Held& h = m_held;
        if (h.pieces.empty())
        {
            return;
        }
        if (g_heldDevice == this)
        {
            g_heldDevice = nullptr;
        }
        // The same piece of every character together: one command each, its instances the characters. Grouped in
        // order of first appearance (a hash map and a counting pass, not a sort: thousands of pieces a frame).
        const uint32_t n = static_cast<uint32_t>(h.pieces.size());
        struct GroupKey
        {
            uint32_t state;
            const void* vertices;
            const void* indices;
            uint32_t firstIndex, indexCount;
            int32_t baseVertex;
            bool operator==(const GroupKey&) const = default;
        };
        struct GroupHash
        {
            size_t operator()(const GroupKey& k) const
            {
                size_t x = k.state * 0x9E3779B1u ^ reinterpret_cast<size_t>(k.vertices) ^ reinterpret_cast<size_t>(k.indices) * 31u;
                x = x * 0x9E3779B1u ^ k.firstIndex;
                x = x * 0x9E3779B1u ^ k.indexCount;
                return x * 0x9E3779B1u ^ static_cast<uint32_t>(k.baseVertex);
            }
        };
        static std::unordered_map<GroupKey, uint32_t, GroupHash> groups;
        groups.clear();
        h.order.resize(n);      // the group of each piece
        h.args.clear();
        // Groups with the same state and buffers next to each other: by state first (few), then buffers (few arenas).
        for (uint32_t i = 0; i < n; ++i)
        {
            const Held::Piece& p = h.pieces[i];
            const auto [it, added] = groups.try_emplace(GroupKey{p.state, p.vertices, p.indices, p.firstIndex, p.indexCount, p.baseVertex},
                static_cast<uint32_t>(h.args.size()));
            if (added)
            {
                nvrhi::DrawIndexedIndirectArguments a;
                a.indexCount = p.indexCount;
                a.instanceCount = 0;
                a.startIndexLocation = p.firstIndex;
                a.baseVertexLocation = p.baseVertex;
                a.startInstanceLocation = 0;
                h.args.push_back(a);
            }
            h.order[i] = it->second;
            ++h.args[it->second].instanceCount;
        }
        // Commands sorted by (state, buffers) so each run shares one state; then their instances' places.
        std::vector<uint32_t>& cmdOrder = h.cmdOrder;
        cmdOrder.resize(h.args.size());
        h.cmdHead.resize(h.args.size());
        for (uint32_t c = 0; c < cmdOrder.size(); ++c)
        {
            cmdOrder[c] = c;
        }
        for (uint32_t i = 0; i < n; ++i)
        {
            h.cmdHead[h.order[i]] = i;      // any piece of the command: its state and buffers
        }
        std::sort(cmdOrder.begin(), cmdOrder.end(), [&](uint32_t a, uint32_t b) {
            const Held::Piece& pa = h.pieces[h.cmdHead[a]];
            const Held::Piece& pb = h.pieces[h.cmdHead[b]];
            return std::make_tuple(pa.state, pa.vertices, pa.indices, a) < std::make_tuple(pb.state, pb.vertices, pb.indices, b);
        });
        std::vector<nvrhi::DrawIndexedIndirectArguments> sorted(h.args.size());
        std::vector<uint32_t>& remap = h.remap;
        remap.resize(h.args.size());
        uint32_t next = 0;
        for (uint32_t c = 0; c < cmdOrder.size(); ++c)
        {
            sorted[c] = h.args[cmdOrder[c]];
            sorted[c].startInstanceLocation = next;
            remap[cmdOrder[c]] = c;
            next += sorted[c].instanceCount;
        }
        h.args.swap(sorted);
        h.words.resize(n);
        std::vector<uint32_t>& fill = h.fill;
        fill.assign(h.args.size(), 0);
        std::vector<uint32_t> headOf(h.args.size());
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t c = remap[h.order[i]];
            h.words[h.args[c].startInstanceLocation + fill[c]++] = h.pieces[i].words;
            headOf[c] = i;
        }
        Context::Upload args{}, words{};
        const uint32_t commands = static_cast<uint32_t>(h.args.size());
        if (h.epoch == Context::epoch() &&
            Context::upload(commands * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)), args) &&
            Context::upload(n * static_cast<uint32_t>(sizeof(DrawWords)), words))
        {
            std::memcpy(args.data, h.args.data(), commands * sizeof(nvrhi::DrawIndexedIndirectArguments));
            std::memcpy(words.data, h.words.data(), n * sizeof(DrawWords));
            Context::Cmd* cmd = Context::commandsKeepPending();
            // One state and indirect call per run of commands with the same state and buffers.
            uint32_t first = 0;
            while (first < commands)
            {
                const Held::Piece& head = h.pieces[headOf[first]];
                uint32_t last = first + 1;
                while (last < commands)
                {
                    const Held::Piece& p = h.pieces[headOf[last]];
                    if (p.state != head.state || p.vertices != head.vertices || p.indices != head.indices)
                    {
                        break;
                    }
                    ++last;
                }
                nvrhi::GraphicsState& state = h.states[head.state];
                bindBuffers(state, head.vertices, head.indices);
                state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(words.buffer).setSlot(3).setOffset(words.offset));
                state.indirectParams = args.buffer;
                cmd->mark("figures held back");
                cmd->setGraphicsState(state);
                cmd->setPushConstants(h.words.data() + h.args[first].startInstanceLocation, sizeof(DrawWords));
                cmd->drawIndexedMany(h.args.data() + first,
                    args.offset + first * static_cast<uint32_t>(sizeof(nvrhi::DrawIndexedIndirectArguments)), last - first);
                cmd->mark(nullptr);
                state.indirectParams = nullptr;
                first = last;
            }
        }
        h.pieces.clear();
        h.states.clear();
        h.keep.clear();
    }

    void Device::flushMerged()
    {
        if (!m_pending.active)
        {
            return;
        }
        m_pending.active = false;
        if (g_pendingDevice == this && !m_skinBatch.active)
        {
            g_pendingDevice = nullptr;
        }
        Context::Cmd* cmd = Context::commandsKeepPending();
        Context::Upload vertices{}, idx{};
        const uint32_t vertexBytes = static_cast<uint32_t>(m_pending.vertices.size());
        const uint32_t indexCount = static_cast<uint32_t>(m_pending.indices.size());
        if (indexCount && m_pending.epoch == Context::epoch() && Context::upload(vertexBytes, vertices, m_pending.stride) &&
            Context::upload((indexCount * static_cast<uint32_t>(sizeof(WORD)) + 3) & ~3u, idx, sizeof(WORD)))
        {
            std::memcpy(vertices.data, m_pending.vertices.data(), vertexBytes);
            std::memcpy(idx.data, m_pending.indices.data(), indexCount * sizeof(WORD));
            const uint32_t firstIndex = idx.offset / sizeof(WORD), firstVertex = vertices.offset / m_pending.stride;
            uint32_t set = ~0u;
            for (size_t i = 0; i < m_pending.parts.size(); ++i)
            {
                const Pending::Part& part = m_pending.parts[i];
                const uint32_t end = i + 1 < m_pending.parts.size() ? m_pending.parts[i + 1].firstIndex : indexCount;
                if (end == part.firstIndex)
                {
                    continue;       // nothing of it is visible (trimSprite)
                }
                if (part.state != set)
                {
                    // The held state gets its buffers.
                    set = part.state;
                    nvrhi::GraphicsState& state = m_pending.states[set];
                    bindBuffers(state, vertices.buffer, idx.buffer);
                    cmd->setGraphicsState(state);
                }
                cmd->setPushConstants(part.words.data(), sizeof(DrawWords));
                cmd->drawIndexed(nvrhi::DrawArguments().setVertexCount(end - part.firstIndex).setStartIndexLocation(firstIndex + part.firstIndex)
                    .setStartVertexLocation(firstVertex + part.firstVertex));
            }
        }
        m_pending.parts.clear();
        m_pending.stateCount = 0;
        m_pending.vertices.clear();
        m_pending.indices.clear();
    }

    nvrhi::GraphicsState& Device::freshDrawState()
    {
        // Kept between draws (making one clears about a kilobyte); what draws leave in it is taken out again.
        nvrhi::GraphicsState& state = m_drawState;
        state.blendConstantColor = nvrhi::Color(m_sign ? Luce::kSign : Luce::kStirs);
        state.viewport.viewports.resize(0);
        state.viewport.scissorRects.resize(0);
        state.vertexBuffers.resize(0);
        state.indexBuffer = nvrhi::IndexBufferBinding();
        return state;
    }

    namespace
    {
        // [Render] TrimSprites: a sprite cell's outline, in texels of its texture: up to 8 rectangles stacked from top
        // to bottom around the texels that aren't fully transparent (with a margin for filtering).
        struct Outline
        {
            enum Kind : uint8_t
            {
                Whole,      // not worth it: the quad as it is
                Bands,
                Empty,      // nothing visible: not drawn
            };
            Kind kind = Whole;
            uint8_t count = 0;
            struct Band
            {
                uint16_t x0, x1, y0, y1;    // texels, end exclusive
            } bands[8];
        };

        struct OutlineKey
        {
            const void* texture;
            uint32_t gen;
            uint16_t x0, y0, x1, y1;
            bool operator==(const OutlineKey&) const = default;
        };

        struct OutlineHash
        {
            size_t operator()(const OutlineKey& k) const
            {
                size_t h = reinterpret_cast<size_t>(k.texture) * 0x9E3779B1u ^ k.gen;
                h = h * 0x9E3779B1u ^ (uint32_t(k.x0) | uint32_t(k.y0) << 16);
                return h * 0x9E3779B1u ^ (uint32_t(k.x1) | uint32_t(k.y1) << 16);
            }
        };

        constexpr UINT kTrimMargin = 2;     // texels around what is visible (bilinear and the 2D filter reach that far)

        Outline makeOutline(const Surface::AlphaMask& mask, UINT x0, UINT y0, UINT x1, UINT y1)
        {
            Outline out;
            const UINT rows = y1 - y0;
            // The visible extent of each row of the cell.
            thread_local std::vector<std::pair<int, int>> ext;
            ext.assign(rows, {-1, -1});
            int first = -1, last = -1;
            for (UINT r = 0; r < rows; ++r)
            {
                const uint64_t* row = mask.bits.data() + size_t(y0 + r) * mask.words;
                int lo = -1, hi = -1;
                for (UINT w = x0 >> 6; w <= (x1 - 1) >> 6; ++w)
                {
                    uint64_t bits = row[w];
                    if (w == x0 >> 6) bits &= ~uint64_t(0) << (x0 & 63);
                    if (w == (x1 - 1) >> 6 && ((x1 & 63) != 0)) bits &= ~uint64_t(0) >> (64 - (x1 & 63));
                    if (!bits) continue;
                    const int a = static_cast<int>(w * 64 + std::countr_zero(bits));
                    const int b = static_cast<int>(w * 64 + 63 - std::countl_zero(bits));
                    if (lo < 0) lo = a;
                    hi = b;
                }
                ext[r] = {lo, hi};
                if (lo >= 0)
                {
                    if (first < 0) first = static_cast<int>(r);
                    last = static_cast<int>(r);
                }
            }
            if (first < 0)
            {
                out.kind = Outline::Empty;
                return out;
            }
            const UINT span = static_cast<UINT>(last - first + 1);
            const UINT k = std::min<UINT>(8, std::max<UINT>(1, span / 4));
            const int m = static_cast<int>(kTrimMargin);
            uint64_t area = 0;
            for (UINT i = 0; i < k; ++i)
            {
                // Rows [ra, rb) of the cell; its width covers what is visible up to the margin above and below.
                const int ra = first + static_cast<int>(span * i / k), rb = first + static_cast<int>(span * (i + 1) / k);
                int lo = INT_MAX, hi = -1, vlo = -1, vhi = -1;
                for (int r = std::max(0, ra - m); r < std::min(static_cast<int>(rows), rb + m); ++r)
                {
                    if (ext[r].first >= 0)
                    {
                        lo = std::min(lo, ext[r].first);
                        hi = std::max(hi, ext[r].second);
                        if (vlo < 0) vlo = r;
                        vhi = r;
                    }
                }
                if (hi < 0)
                {
                    continue;
                }
                // Only the rows a visible one reaches (with the margin).
                const int ya = std::max(i == 0 ? std::max(0, first - m) : ra, vlo - m);
                const int yb = std::min(i == k - 1 ? std::min(static_cast<int>(rows), last + 1 + m) : rb, vhi + 1 + m);
                if (yb <= ya)
                {
                    continue;
                }
                Outline::Band b;
                b.x0 = static_cast<uint16_t>(std::max(static_cast<int>(x0), lo - m));
                b.x1 = static_cast<uint16_t>(std::min(static_cast<int>(x1), hi + 1 + m));
                b.y0 = static_cast<uint16_t>(static_cast<int>(y0) + ya);
                b.y1 = static_cast<uint16_t>(static_cast<int>(y0) + yb);
                if (out.count)
                {
                    Outline::Band& prev = out.bands[out.count - 1];
                    if (prev.x0 == b.x0 && prev.x1 == b.x1 && prev.y1 == b.y0)
                    {
                        prev.y1 = b.y1;
                        continue;
                    }
                }
                out.bands[out.count++] = b;
            }
            for (UINT i = 0; i < out.count; ++i)
            {
                area += uint64_t(out.bands[i].x1 - out.bands[i].x0) * (out.bands[i].y1 - out.bands[i].y0);
            }
            out.kind = area * 10 < uint64_t(x1 - x0) * (y1 - y0) * 8 && out.count ? Outline::Bands : Outline::Whole;
            return out;
        }

        // Whether pixels of fully transparent texels leave the target as it was in the current state.
        bool transparentIsNothing(const DWORD* rs, const DWORD* tss0, const DWORD* tss1)
        {
            const DWORD* tss[2] = {tss0, tss1};
            const DWORD aop = tss[0][D3DTSS_ALPHAOP];
            const auto tex = [](DWORD arg) { return (arg & (D3DTA_SELECTMASK | D3DTA_COMPLEMENT)) == D3DTA_TEXTURE; };
            const bool alphaFromTexture = (aop == D3DTOP_SELECTARG1 && tex(tss[0][D3DTSS_ALPHAARG1])) ||
                (aop == D3DTOP_SELECTARG2 && tex(tss[0][D3DTSS_ALPHAARG2])) ||
                (aop == D3DTOP_MODULATE && (tex(tss[0][D3DTSS_ALPHAARG1]) || tex(tss[0][D3DTSS_ALPHAARG2])));
            if (!alphaFromTexture || tss[0][D3DTSS_COLOROP] == D3DTOP_DISABLE || tss[1][D3DTSS_COLOROP] != D3DTOP_DISABLE)
            {
                return false;
            }
            if (rs[D3DRENDERSTATE_ALPHATESTENABLE])
            {
                const DWORD f = rs[D3DRENDERSTATE_ALPHAFUNC];
                if (f == D3DCMP_GREATER || f == D3DCMP_NOTEQUAL || (f == D3DCMP_GREATEREQUAL && rs[D3DRENDERSTATE_ALPHAREF] > 0))
                {
                    return true;
                }
            }
            if (rs[D3DRENDERSTATE_ALPHABLENDENABLE])
            {
                const DWORD src = rs[D3DRENDERSTATE_SRCBLEND], dst = rs[D3DRENDERSTATE_DESTBLEND];
                return src == D3DBLEND_BOTHSRCALPHA ||
                    (src == D3DBLEND_SRCALPHA && (dst == D3DBLEND_INVSRCALPHA || dst == D3DBLEND_ONE));
            }
            return false;
        }
    }

    bool Device::trimSprite(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount)
    {
        if (!Config::render.trimSprites || !m_worldView || source.count < 4 || Fvf::texCount(source.fvf) < 1 ||
            Fvf::texCoordSize(source.fvf, 0) != 2)
        {
            return false;
        }
        Surface* t = m_textures[0];
        if (!t || !t->alphaMask().gen)
        {
            return false;
        }
        if (!transparentIsNothing(m_rs, m_tss[0], m_tss[1]))
        {
            return false;
        }
        // One quad: four corners of the texture rectangle.
        const uint8_t* v[6];
        DWORD nv = 0;
        if ((type == D3DPT_TRIANGLESTRIP || type == D3DPT_TRIANGLEFAN) && !indices && source.count == 4)
        {
            for (DWORD i = 0; i < 4; ++i) v[nv++] = source.data + i * source.stride;
        }
        else if (type == D3DPT_TRIANGLELIST && indices && indexCount == 6 && source.count == 4)
        {
            for (DWORD i = 0; i < 4; ++i) v[nv++] = source.data + i * source.stride;
        }
        else if (type == D3DPT_TRIANGLELIST && !indices && source.count == 6)
        {
            for (DWORD i = 0; i < 6; ++i)
            {
                const uint8_t* p = source.data + i * source.stride;
                bool dup = false;
                for (DWORD j = 0; j < nv && !dup; ++j) dup = std::memcmp(v[j], p, source.stride) == 0;
                if (!dup) v[nv++] = p;
            }
        }
        else
        {
            return false;
        }
        if (nv != 4)
        {
            return false;
        }
        const UINT to = Fvf::texCoordOffset(source.fvf, 0);
        const auto uv = [&](const uint8_t* p) { return reinterpret_cast<const float*>(p + to); };
        float u0 = uv(v[0])[0], u1 = u0, v0 = uv(v[0])[1], v1 = v0;
        for (DWORD i = 1; i < 4; ++i)
        {
            u0 = std::min(u0, uv(v[i])[0]); u1 = std::max(u1, uv(v[i])[0]);
            v0 = std::min(v0, uv(v[i])[1]); v1 = std::max(v1, uv(v[i])[1]);
        }
        if (u0 < -1e-4f || v0 < -1e-4f || u1 > 1.0001f || v1 > 1.0001f || u1 - u0 < 1e-6f || v1 - v0 < 1e-6f)
        {
            return false;
        }
        // The corners by texture coordinates: 0 (u0, v0), 1 (u1, v0), 2 (u0, v1), 3 (u1, v1).
        const uint8_t* c[4] = {};
        const float eu = (u1 - u0) * 1e-3f, ev = (v1 - v0) * 1e-3f;
        for (DWORD i = 0; i < 4; ++i)
        {
            const float* q = uv(v[i]);
            const int cu = std::abs(q[0] - u0) <= eu ? 0 : std::abs(q[0] - u1) <= eu ? 1 : -1;
            const int cv = std::abs(q[1] - v0) <= ev ? 0 : std::abs(q[1] - v1) <= ev ? 1 : -1;
            if (cu < 0 || cv < 0 || c[cu + cv * 2])
            {
                return false;
            }
            c[cu + cv * 2] = v[i];
        }
        // Everything between the position and the texture coordinates (colors) the same at all corners.
        if (to > 16)
        {
            for (DWORD i = 1; i < 4; ++i)
            {
                if (std::memcmp(c[0] + 16, c[i] + 16, to - 16) != 0)
                {
                    return false;
                }
            }
        }
        const UINT texW = t->width(), texH = t->height();
        const UINT x0 = static_cast<UINT>(std::clamp(std::floor(u0 * texW + 0.01f), 0.0f, float(texW)));
        const UINT x1 = static_cast<UINT>(std::clamp(std::ceil(u1 * texW - 0.01f), 0.0f, float(texW)));
        const UINT y0 = static_cast<UINT>(std::clamp(std::floor(v0 * texH + 0.01f), 0.0f, float(texH)));
        const UINT y1 = static_cast<UINT>(std::clamp(std::ceil(v1 * texH - 0.01f), 0.0f, float(texH)));
        if (x1 <= x0 || y1 <= y0 || (x1 - x0) * (y1 - y0) < 256)
        {
            return false;
        }
        static std::unordered_map<OutlineKey, Outline, OutlineHash> cache;
        if (cache.size() > 100000)
        {
            cache.clear();
        }
        const Surface::AlphaMask& mask = t->alphaMask();
        const OutlineKey key{t, mask.gen, static_cast<uint16_t>(x0), static_cast<uint16_t>(y0), static_cast<uint16_t>(x1),
            static_cast<uint16_t>(y1)};
        auto it = cache.find(key);
        if (it == cache.end())
        {
            it = cache.emplace(key, makeOutline(mask, x0, y0, x1, y1)).first;
        }
        const Outline& o = it->second;
        if (o.kind == Outline::Empty)
        {
            return true;
        }
        if (o.kind == Outline::Whole || m_pending.partVertices() + o.count * 4u > 0xFFFF)
        {
            return false;
        }
        // The quad's winding, kept: its first triangle as the game gave it.
        const auto pos = [](const uint8_t* p) { return reinterpret_cast<const float*>(p); };
        const uint8_t* t0 = source.data + (indices ? indices[0] : 0) * source.stride;
        const uint8_t* t1 = source.data + (indices ? indices[1] : 1) * source.stride;
        const uint8_t* t2 = source.data + (indices ? indices[2] : 2) * source.stride;
        const auto cross = [&](const uint8_t* a, const uint8_t* b, const uint8_t* d) {
            return (pos(b)[0] - pos(a)[0]) * (pos(d)[1] - pos(a)[1]) - (pos(b)[1] - pos(a)[1]) * (pos(d)[0] - pos(a)[0]);
        };
        const bool flip = (cross(t0, t1, t2) > 0.0f) != (cross(c[0], c[1], c[3]) > 0.0f);
        const UINT tex1 = Fvf::texCount(source.fvf) > 1 ? Fvf::texCoordOffset(source.fvf, 1) / 4 : 0;
        const UINT tex1n = tex1 ? Fvf::texCoordSize(source.fvf, 1) : 0;
        for (UINT b = 0; b < o.count; ++b)
        {
            const Outline::Band& band = o.bands[b];
            const float s0 = (float(band.x0) / texW - u0) / (u1 - u0), s1 = (float(band.x1) / texW - u0) / (u1 - u0);
            const float r0 = (float(band.y0) / texH - v0) / (v1 - v0), r1 = (float(band.y1) / texH - v0) / (v1 - v0);
            const float ss[2] = {std::clamp(s0, 0.0f, 1.0f), std::clamp(s1, 0.0f, 1.0f)};
            const float rr[2] = {std::clamp(r0, 0.0f, 1.0f), std::clamp(r1, 0.0f, 1.0f)};
            const size_t base = m_pending.partVertices();
            for (int cy = 0; cy < 2; ++cy)
            {
                for (int cx = 0; cx < 2; ++cx)
                {
                    uint8_t* out = m_pending.vertices.grow(source.stride);
                    std::memcpy(out, c[0], source.stride);
                    const float s = ss[cx], r = rr[cy];
                    const float w00 = (1 - s) * (1 - r), w10 = s * (1 - r), w01 = (1 - s) * r, w11 = s * r;
                    const auto lerp = [&](UINT f) {
                        float* o2 = reinterpret_cast<float*>(out) + f;
                        *o2 = w00 * pos(c[0])[f] + w10 * pos(c[1])[f] + w01 * pos(c[2])[f] + w11 * pos(c[3])[f];
                    };
                    for (UINT f = 0; f < 4; ++f) lerp(f);
                    lerp(to / 4);
                    lerp(to / 4 + 1);
                    for (UINT f = 0; f < tex1n; ++f) lerp(tex1 + f);
                }
            }
            WORD* idx = m_pending.indices.grow(6);
            const WORD a = static_cast<WORD>(base), bb = static_cast<WORD>(base + 1), cc = static_cast<WORD>(base + 2),
                       d = static_cast<WORD>(base + 3);
            // (0,0) (1,0) (1,1) and (0,0) (1,1) (0,1), as c[0] c[1] c[3] goes.
            if (!flip)
            {
                idx[0] = a; idx[1] = bb; idx[2] = d; idx[3] = a; idx[4] = d; idx[5] = cc;
            }
            else
            {
                idx[0] = a; idx[1] = d; idx[2] = bb; idx[3] = a; idx[4] = cc; idx[5] = d;
            }
        }
        return true;
    }

    bool Device::drawMerged(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount)
    {
        const DWORD n = indices ? indexCount : source.count;
        if (!Config::render.mergeDraws || !Fvf::pretransformed(source.fvf) || skinKey(source.fvf) || source.fvf == kGroundFvf ||
            (type != D3DPT_TRIANGLELIST && type != D3DPT_TRIANGLESTRIP && type != D3DPT_TRIANGLEFAN) || n < 3 || source.count > 4096)
        {
            return false;
        }
        // A new command list, or another device's draws held: those go first. (Changed constants don't need it: the held
        // draws keep their own words, and constants written the same as before leave them mergeable.)
        if (Context::epoch() != m_epoch || (g_pendingDevice && g_pendingDevice != this))
        {
            flushPendingDevice();
        }
        if (Context::epoch() != m_epoch)
        {
            m_epoch = Context::epoch();
            m_vsDirty = m_psDirty = true;
        }
        // Draws are held and nothing their state is made of has changed since the last of them: no setter ran, the
        // bound textures are the same (looked at: that uploads their CPU changes, which draws what is held first, so
        // this checks again), the table and binding sets are as they were. Then setup and the comparisons would only
        // give the same state and words again.
        bool same = m_pending.active && m_pending.stateGen == m_stateGen && m_pending.fvf == source.fvf &&
            m_pending.stride == source.stride && m_pending.epoch == Context::epoch() &&
            m_pending.bindingGen == g_shared->binding->generation();
        for (DWORD s = 0; same && s < kShaderStages; ++s)
        {
            nvrhi::ITexture* texture = m_textures[s] ? m_textures[s]->texture() : nullptr;
            if (m_light && s == 1 && !texture && m_textures[0])
            {
                texture = m_textures[0]->relief();
            }
            same = m_pending.active && (texture ? texture : Context::whiteTexture()) == m_pending.textures[s];
        }
        const auto next = [&](const DrawWords& words, uint32_t state) {
            m_pending.parts.push_back({words, state, static_cast<uint32_t>(m_pending.vertexCount()), static_cast<uint32_t>(m_pending.indices.size())});
        };
        const auto made = [&] {
            m_pending.stateGen = m_stateGen;
            m_pending.fixedGen = m_fixedGen;
            m_pending.bindingGen = g_shared->binding->generation();
            for (DWORD s = 0; s < kShaderStages; ++s)
            {
                m_pending.textures[s] = m_stages.textures[s];
            }
        };
        if (!same && m_pending.active && m_pending.fixedGen == m_fixedGen && !m_vsDirty && !m_psDirty && m_constantsFvf == source.fvf &&
            m_pending.fvf == source.fvf && m_pending.stride == source.stride && g_shared->binding->bindless())
        {
            // Only the textures changed since the last draw held, and those are words here. Asked for, a texture may be written first, which
            // draws what is held: then nothing is, and all is made anew below.
            const bool array = m_spriteArray0;
            nvrhi::IBindingSet* set = textureBindings(false);
            if (m_pending.active && m_pending.epoch == Context::epoch() && array == m_spriteArray0 &&
                m_pending.states[m_pending.parts.back().state].bindings[0] == set)
            {
                if (const DrawWords words = drawWords(); m_pending.parts.back().words != words)
                {
                    next(words, m_pending.parts.back().state);
                }
                made();
                same = true;
            }
        }
        if (same && m_pending.partVertices() + source.count > 0xFFFF)
        {
            next(m_pending.parts.back().words, m_pending.parts.back().state);
        }
        if (!same)
        {
            // Texture uploads in bindings() go through Context::commands(), which draws what is held first.
            nvrhi::GraphicsState& state = m_mergeState;
            state.viewport.viewports.resize(0);
            state.viewport.scissorRects.resize(0);
            state.vertexBuffers.resize(0);
            state.indexBuffer = nvrhi::IndexBufferBinding();
            if (!setup(source.fvf, nvrhi::PrimitiveType::TriangleList, state))
            {
                return true;
            }
            const DrawWords words = drawWords();
            if (m_pending.active && (m_pending.fvf != source.fvf || m_pending.stride != source.stride || m_pending.epoch != Context::epoch() ||
                m_pending.vertices.size() > kHeldBytes || m_pending.stateCount == kHeldStates))
            {
                flushMerged();
            }
            if (!m_pending.active)
            {
                flushSkinBatch();
                m_pending.active = true;
                m_pending.fvf = source.fvf;
                m_pending.stride = source.stride;
                m_pending.epoch = Context::epoch();
                g_pendingDevice = this;
                Context::setPendingFlush(&flushPendingDevice);
            }
            const bool more = !m_pending.stateCount || !sameState(m_pending.states[m_pending.stateCount - 1], state);
            if (more)
            {
                if (m_pending.stateCount == m_pending.states.size())
                {
                    m_pending.states.emplace_back();
                }
                m_pending.states[m_pending.stateCount++] = state;
            }
            if (more || m_pending.parts.back().words != words || m_pending.partVertices() + source.count > 0xFFFF)
            {
                next(words, m_pending.stateCount - 1);
            }
            made();
        }
        if (trimSprite(type, source, indices, indexCount))
        {
            return true;
        }
        const size_t base = m_pending.partVertices();
        const size_t bytes = size_t(source.count) * source.stride;
        std::memcpy(m_pending.vertices.grow(bytes), source.data, bytes);
        const auto at = [&](DWORD i) { return static_cast<WORD>(base + (indices ? indices[i] : i)); };
        // Whole triangles only, written in place (the list's usual case: a straight rebase of the indices).
        const DWORD triangles = type == D3DPT_TRIANGLELIST ? n / 3 : n - 2;
        WORD* out = m_pending.indices.grow(size_t(triangles) * 3);
        if (type == D3DPT_TRIANGLELIST)
        {
            const DWORD count = triangles * 3;
            const WORD b = static_cast<WORD>(base);
            if (indices)
            {
                for (DWORD i = 0; i < count; ++i)
                {
                    out[i] = static_cast<WORD>(b + indices[i]);
                }
            }
            else
            {
                for (DWORD i = 0; i < count; ++i)
                {
                    out[i] = static_cast<WORD>(b + i);
                }
            }
        }
        else if (type == D3DPT_TRIANGLESTRIP)
        {
            // Odd triangles turned, as Direct3D keeps a strip's winding.
            for (DWORD i = 0; i < triangles; ++i, out += 3)
            {
                out[0] = at(i % 2 ? i + 1 : i);
                out[1] = at(i % 2 ? i : i + 1);
                out[2] = at(i + 2);
            }
        }
        else
        {
            for (DWORD i = 1; i <= triangles; ++i, out += 3)
            {
                out[0] = at(0);
                out[1] = at(i);
                out[2] = at(i + 1);
            }
        }
        return true;
    }

    HRESULT Device::draw(D3DPRIMITIVETYPE type, const VertexSource& source, const WORD* indices, DWORD indexCount)
    {
        if (!m_target || !source.count || !source.stride || m_muted)
        {
            return D3D_OK;
        }
        if (drawMerged(type, source, indices, indexCount))
        {
            return D3D_OK;
        }
        flushPendingDevice();
        if ((source.fvf & D3DFVF_POSITION_MASK) >= D3DFVF_XYZB1 && (source.fvf & D3DFVF_POSITION_MASK) <= D3DFVF_XYZB5)
        {
            unsupported("vertex blending weights in the vertex format (ignored)");
        }
        Context::Cmd* cmd = Context::commands();
        if (Context::epoch() != m_epoch)
        {
            m_epoch = Context::epoch();
            m_vsDirty = m_psDirty = true;
        }

        // Triangle fans become lists (Direct3D 12 and Vulkan have no fans... Vulkan has, NVRHI not): indexed.
        nvrhi::PrimitiveType prim = nvrhi::PrimitiveType::TriangleList;
        switch (type)
        {
        case D3DPT_POINTLIST: prim = nvrhi::PrimitiveType::PointList; break;
        case D3DPT_LINELIST: prim = nvrhi::PrimitiveType::LineList; break;
        case D3DPT_LINESTRIP: prim = nvrhi::PrimitiveType::LineStrip; break;
        case D3DPT_TRIANGLESTRIP: prim = nvrhi::PrimitiveType::TriangleStrip; break;
        default: break;
        }
        if (type == D3DPT_TRIANGLEFAN)
        {
            const DWORD n = indices ? indexCount : source.count;
            m_indexScratch.clear();
            for (DWORD i = 1; i + 1 < n; ++i)
            {
                m_indexScratch.push_back(indices ? indices[0] : WORD(0));
                m_indexScratch.push_back(indices ? indices[i] : static_cast<WORD>(i));
                m_indexScratch.push_back(indices ? indices[i + 1] : static_cast<WORD>(i + 1));
            }
            indices = m_indexScratch.data();
            indexCount = static_cast<DWORD>(m_indexScratch.size());
        }

        Context::Upload vertices, idx = {};
        const uint32_t vertexBytes = source.count * source.stride;
        if (!Context::upload(vertexBytes, vertices, source.stride))
        {
            unsupported("draws larger than the upload ring");
            return D3D_OK;
        }
        std::memcpy(vertices.data, source.data, vertexBytes);
        if (indices && !Context::upload(indexCount * sizeof(WORD), idx, sizeof(WORD)))
        {
            return D3D_OK;
        }
        if (indices)
        {
            std::memcpy(idx.data, indices, indexCount * sizeof(WORD));
        }

        nvrhi::GraphicsState& state = freshDrawState();
        if (!setup(source.fvf, prim, state))
        {
            return D3D_OK;
        }
        bindBuffers(state, vertices.buffer, indices ? idx.buffer : nullptr);
        cmd->setGraphicsState(state);
        const DrawWords words = drawWords();
        cmd->setPushConstants(words.data(), sizeof(words));
        if (indices)
        {
            cmd->drawIndexed(nvrhi::DrawArguments().setVertexCount(indexCount).setStartIndexLocation(idx.offset / sizeof(WORD))
                .setStartVertexLocation(vertices.offset / source.stride));
        }
        else
        {
            cmd->draw(nvrhi::DrawArguments().setVertexCount(source.count).setStartVertexLocation(vertices.offset / source.stride));
        }
        return D3D_OK;
    }

    bool Device::setup(DWORD fvf, nvrhi::PrimitiveType prim, nvrhi::GraphicsState& state)
    {
        // [Render] InstanceSkinned: the world's skinned pieces are drawn later than the game drew them (flushHeld), so the
        // depth buffer keeps the game's order. It is split in 256 bands, later bands nearer: the 3D draws keep their own
        // depth inside the band of their place in the order, and the 2D sprites that cover what came before them (alpha
        // tested: the trees, walls, statics) write the near edge of a new band where they are drawn. Held pieces of an
        // earlier band then stay behind them, those of a later one in front.
        //
        // Ancaria's light casts the shadows: the game's flattened models (all that uses the stencil) are left out.
        if (m_light && m_rs[D3DRENDERSTATE_STENCILENABLE] && !groundKey(fvf) && (skinKey(fvf) || !Fvf::pretransformed(fvf)))
        {
            return false;
        }
        DWORD saved[3] = {};
        bool overridden = false;
        bool band = false;
        if (m_worldView && Config::render.instanceSkinned && Config::render.batchSkinned && g_shared->binding->skinStreamShader(false) &&
            depthSurface() && !m_rs[Luce::kHidden])
        {
            const bool rhw = groundKey(fvf) || (!skinKey(fvf) && Fvf::pretransformed(fvf));
            if (rhw && !groundKey(fvf))
            {
                if (m_rs[D3DRENDERSTATE_ALPHATESTENABLE] && m_rs[D3DRENDERSTATE_ZENABLE] == D3DZB_FALSE)
                {
                    if (m_bandUsed)
                    {
                        if (m_band < kBands - 1)
                        {
                            ++m_band;
                        }
                        else
                        {
                            // Out of bands: what is held is drawn now, in front of this sprite's earlier ones.
                            flushMerged();
                            flushHeld();
                        }
                        m_bandUsed = false;
                    }
                    band = true;
                    m_depthMap[0] = 0.0f;
                    m_depthMap[1] = static_cast<float>(kBands - m_band) / kBands - 1.0f / (1 << 22);
                    saved[0] = m_rs[D3DRENDERSTATE_ZENABLE];
                    saved[1] = m_rs[D3DRENDERSTATE_ZWRITEENABLE];
                    saved[2] = m_rs[D3DRENDERSTATE_ZFUNC];
                    m_rs[D3DRENDERSTATE_ZENABLE] = D3DZB_TRUE;
                    m_rs[D3DRENDERSTATE_ZWRITEENABLE] = TRUE;
                    m_rs[D3DRENDERSTATE_ZFUNC] = D3DCMP_ALWAYS;
                    overridden = true;
                }
            }
            else if (!rhw)
            {
                // Blended 3D effects tested against the characters (not drawn later themselves): those held go first.
                if (!skinKey(fvf) && m_rs[D3DRENDERSTATE_ZENABLE] != D3DZB_FALSE)
                {
                    flushHeld();
                }
                m_bandUsed = true;
                band = true;
                m_depthMap[0] = 1.0f / kBands;
                m_depthMap[1] = static_cast<float>(kBands - 1 - m_band) / kBands;
            }
        }
        if (band != m_depthBand || (band && (m_depthMap[0] != m_lastDepthMap[0] || m_depthMap[1] != m_lastDepthMap[1])))
        {
            m_depthBand = band;
            m_lastDepthMap[0] = m_depthMap[0];
            m_lastDepthMap[1] = m_depthMap[1];
            m_vsDirty = true;
        }
        const bool ok = setupState(fvf, prim, state);
        if (overridden)
        {
            m_rs[D3DRENDERSTATE_ZENABLE] = saved[0];
            m_rs[D3DRENDERSTATE_ZWRITEENABLE] = saved[1];
            m_rs[D3DRENDERSTATE_ZFUNC] = saved[2];
        }
        return ok;
    }

    bool Device::setupState(DWORD fvf, nvrhi::PrimitiveType prim, nvrhi::GraphicsState& state)
    {
        // Uploads the textures' CPU changes first.
        nvrhi::IBindingSet* set = textureBindings(Config::render.modelMips && (m_inWorld || m_worldView) && !groundKey(fvf) &&
            (skinKey(fvf) || (!Fvf::pretransformed(fvf) && (fvf & D3DFVF_NORMAL))));
        updateConstants(fvf);
        if (m_rs[Moves::kState] && !m_moves)
        {
            return false;       // its coordinates mean nothing without them
        }
        Surface* depth = depthSurface();
        const bool hidden = m_rs[Luce::kHidden] != 0;
        if (hidden && (!m_light || m_spriteArray0 || groundKey(fvf) || skinKey(fvf) || !Fvf::pretransformed(fvf)))
        {
            return false;       // only the light sees it, and only pieces of a drawing can be drawn so
        }
        nvrhi::IFramebuffer* fb = hidden ? Luce::hidden(Context::commands()) : m_light ? Luce::framebuffer(m_worldColor, depth ? m_worldDepth.Get() : nullptr)
            : m_inWorld ? Context::framebuffer(m_worldColor, depth ? m_worldDepth.Get() : nullptr)
                        : Context::framebuffer(m_target->gpu(), depth ? depth->gpu() : nullptr);
        if (m_light && m_rs[D3DRENDERSTATE_ALPHABLENDENABLE] && m_rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ONE)
        {
            m_lightFire = true;
        }
        nvrhi::IGraphicsPipeline* pso = pipeline(fvf, prim, fb);
        if (!pso || !set)
        {
            return false;
        }
        // In the world's own target everything is `s` times larger; pretransformed positions stay in render target
        // pixels (the shader's normalized coordinates don't depend on the size), viewports and scissors scale.
        const float s = m_inWorld ? m_worldScale : 1.0f;
        state.pipeline = pso;
        state.framebuffer = fb;
        g_shared->binding->addBindings(state, set);
        // Direct3D 7's viewport, clipped to the target: the scissor for every draw. Untransformed vertices go through it
        // with Direct3D 9's pixel centers (half a pixel down and right of today's); pretransformed ones are already in
        // target pixels (the shader moves them) and only clipped.
        const LONG tw = static_cast<LONG>(m_target->width()), th = static_cast<LONG>(m_target->height());
        const LONG x0 = std::clamp<LONG>(static_cast<LONG>(m_viewport.dwX), 0, tw);
        const LONG y0 = std::clamp<LONG>(static_cast<LONG>(m_viewport.dwY), 0, th);
        const LONG x1 = std::clamp<LONG>(static_cast<LONG>(m_viewport.dwX + m_viewport.dwWidth), 0, tw);
        const LONG y1 = std::clamp<LONG>(static_cast<LONG>(m_viewport.dwY + m_viewport.dwHeight), 0, th);
        if (x1 <= x0 || y1 <= y0)
        {
            return false;
        }
        nvrhi::Viewport vp;
        nvrhi::Rect scissor(static_cast<int>(x0 * s), static_cast<int>(x1 * s), static_cast<int>(y0 * s), static_cast<int>(y1 * s));
        const bool rhw = groundKey(fvf) || (!skinKey(fvf) && Fvf::pretransformed(fvf));
        // The ground without sheet arrays (the void) has the shaders it has without the light: the frame alone.
        const bool alone = m_light && groundKey(fvf) && !groundArrKey(fvf);
        if (m_light && !alone)
        {
            // The vertex shader places everything (`vista`), so what lies beside the frame is drawn too.
            const nvrhi::TextureDesc& world = m_worldColor->getDesc();
            vp = nvrhi::Viewport(0.0f, static_cast<float>(world.width), 0.0f, static_cast<float>(world.height),
                rhw ? 0.0f : std::clamp(m_viewport.dvMinZ, 0.0f, 1.0f), rhw ? 1.0f : std::clamp(m_viewport.dvMaxZ, 0.0f, 1.0f));
            scissor.minX = x0 > 0 ? scissor.minX + m_worldFrame.left : m_worldDrawn.left;
            scissor.maxX = x1 < tw ? scissor.maxX + m_worldFrame.left : m_worldDrawn.right;
            scissor.minY = y0 > 0 ? scissor.minY + m_worldFrame.top : m_worldDrawn.top;
            scissor.maxY = y1 < th ? scissor.maxY + m_worldFrame.top : m_worldDrawn.bottom;
            if (hidden)
            {
                // Half the size, and the middle of its pixel (x, y) on that of the world's (2x, 2y), the one of four the light reads.
                vp = nvrhi::Viewport(0.25f, 0.25f + 0.5f * static_cast<float>(world.width), 0.25f, 0.25f + 0.5f * static_cast<float>(world.height), 0.0f, 1.0f);
                scissor = nvrhi::Rect(scissor.minX / 2, (scissor.maxX + 1) / 2, scissor.minY / 2, (scissor.maxY + 1) / 2);
            }
        }
        else if (rhw)
        {
            vp = nvrhi::Viewport(0.0f, static_cast<float>(tw) * s, 0.0f, static_cast<float>(th) * s, 0.0f, 1.0f);
        }
        else
        {
            const float vx = (static_cast<float>(m_viewport.dwX) + 0.5f) * s, vy = (static_cast<float>(m_viewport.dwY) + 0.5f) * s;
            vp = nvrhi::Viewport(vx, vx + static_cast<float>(m_viewport.dwWidth) * s, vy, vy + static_cast<float>(m_viewport.dwHeight) * s,
                std::clamp(m_viewport.dvMinZ, 0.0f, 1.0f), std::clamp(m_viewport.dvMaxZ, 0.0f, 1.0f));
        }
        if (alone)
        {
            const float x = static_cast<float>(m_worldFrame.left) + m_shift[0], y = static_cast<float>(m_worldFrame.top) + m_shift[1];
            vp.minX += x;
            vp.maxX += x;
            vp.minY += y;
            vp.maxY += y;
            scissor = nvrhi::Rect(scissor.minX + m_worldFrame.left, scissor.maxX + m_worldFrame.left, scissor.minY + m_worldFrame.top,
                scissor.maxY + m_worldFrame.top);
        }
        state.viewport.addViewport(vp);
        state.viewport.addScissorRect(scissor);
        return true;
    }

    bool Device::drawGround(nvrhi::IBuffer* buffer, uint32_t firstQuad, uint32_t quads, float scale, float offsetX,
        float offsetY, float z, bool onePass, nvrhi::ITexture* const* arrays, int mipAnisotropy, nvrhi::ITexture* const* shapes)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target || !buffer)
        {
            return false;
        }
        if (!quads)
        {
            return true;
        }
        // The game's ground always comes with the same states, and the shaders do what those say. What the device holds otherwise at the
        // moment (another of the game's threads changes them too, SpriteFilter wants its own sampling) is borrowed for this draw and given
        // back after it. Refused instead, a single draw cost the ground, and Ancaria's light with it, until the game was started again.
        struct Borrowed
        {
            explicit Borrowed(Device& d) : device(d) {}
            ~Borrowed()
            {
                while (count)
                {
                    --count;
                    *was[count].first = was[count].second;
                    device.m_vsDirty = device.m_psDirty = true;
                }
            }
            void need(DWORD& state, DWORD value)
            {
                if (state != value)
                {
                    was[count++] = {&state, state};
                    state = value;
                    device.m_vsDirty = device.m_psDirty = true;
                }
            }
            Device& device;
            std::array<std::pair<DWORD*, DWORD>, 40> was;
            size_t count = 0;
        } own(*this);
        own.need(m_rs[D3DRENDERSTATE_FOGENABLE], FALSE);
        own.need(m_rs[D3DRENDERSTATE_ZENABLE], D3DZB_FALSE);
        own.need(m_rs[D3DRENDERSTATE_ZWRITEENABLE], FALSE);
        own.need(m_rs[D3DRENDERSTATE_STENCILENABLE], FALSE);
        own.need(m_rs[D3DRENDERSTATE_ALPHATESTENABLE], FALSE);
        own.need(m_rs[D3DRENDERSTATE_SPECULARENABLE], FALSE);
        if (m_rs[D3DRENDERSTATE_CULLMODE] == D3DCULL_CW)
        {
            own.need(m_rs[D3DRENDERSTATE_CULLMODE], D3DCULL_NONE);      // seen from above it is there either way
        }
        own.need(m_rs[D3DRENDERSTATE_ALPHABLENDENABLE], TRUE);
        own.need(m_rs[D3DRENDERSTATE_SRCBLEND], D3DBLEND_SRCALPHA);
        own.need(m_rs[D3DRENDERSTATE_DESTBLEND], D3DBLEND_INVSRCALPHA);
        const bool named = onePass || (arrays && arrays[0]), two = named && !onePass && arrays[1];
        for (DWORD stage = 0; stage < 2; ++stage)
        {
            DWORD* t = m_tss[stage];
            own.need(t[D3DTSS_TEXCOORDINDEX], stage);
            own.need(t[D3DTSS_TEXTURETRANSFORMFLAGS], D3DTTFF_DISABLE);
            own.need(t[D3DTSS_ADDRESSU], D3DTADDRESS_WRAP);
            own.need(t[D3DTSS_ADDRESSV], D3DTADDRESS_WRAP);
            if (Config::render.spriteFilter && (onePass || m_light) && t[D3DTSS_MAGFILTER] == D3DTFG_POINT)
            {
                own.need(t[D3DTSS_MAGFILTER], D3DTFG_LINEAR);
            }
        }
        if (named)
        {
            // One texture and the light on it; of two the second is the first one's mask.
            DWORD* t = m_tss[0];
            own.need(t[D3DTSS_COLOROP], D3DTOP_MODULATE);
            own.need(t[D3DTSS_COLORARG1], D3DTA_TEXTURE);
            own.need(t[D3DTSS_COLORARG2], D3DTA_DIFFUSE);
            own.need(t[D3DTSS_ALPHAOP], D3DTOP_MODULATE);
            own.need(t[D3DTSS_ALPHAARG1], two ? D3DTA_DIFFUSE : D3DTA_TEXTURE);
            own.need(t[D3DTSS_ALPHAARG2], D3DTA_DIFFUSE);
            t = m_tss[1];
            own.need(t[D3DTSS_COLOROP], two ? D3DTOP_SELECTARG2 : D3DTOP_DISABLE);
            own.need(t[D3DTSS_COLORARG1], D3DTA_TEXTURE);
            own.need(t[D3DTSS_COLORARG2], D3DTA_CURRENT);
            own.need(t[D3DTSS_ALPHAOP], two ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE);
            own.need(t[D3DTSS_ALPHAARG1], D3DTA_TEXTURE);
            own.need(t[D3DTSS_ALPHAARG2], D3DTA_CURRENT);
        }
        static int s_told = 0;
        static std::string s_last;
        if (own.count && s_told < 20)
        {
            std::string held;
            for (size_t i = 0; i < own.count; ++i)
            {
                const auto [at, value] = own.was[i];
                const bool render = at >= m_rs && at < m_rs + kRenderStates;
                const size_t n = render ? at - m_rs : at - m_tss[0];
                held += render ? Fmt::format(" {}={}", n, value) : Fmt::format(" stage {}.{}={}", n / kStageStates, n % kStageStates, value);
            }
            if (held != s_last)
            {
                LOG("NVRHI backend: ground: drawn with states of its own, the device held{}{}", held, ++s_told == 20 ? " (not told again)" : "");
                s_last = std::move(held);
            }
        }
        Context::Cmd* cmd = Context::commands();
        if (Context::epoch() != m_epoch)
        {
            m_epoch = Context::epoch();
            m_vsDirty = m_psDirty = true;
        }
        if (!g_shared->quadIndices)
        {
            g_shared->quadIndices = Context::device()->createBuffer(nvrhi::BufferDesc().setByteSize(kQuadsPerDraw * 6 * sizeof(WORD))
                .setIsIndexBuffer(true).setDebugName("quad indices").setInitialState(nvrhi::ResourceStates::IndexBuffer)
                .setKeepInitialState(true));
        }
        if (!g_shared->quadIndices)
        {
            return false;
        }
        if (!g_shared->quadIndicesWritten)
        {
            std::vector<WORD> indices(kQuadsPerDraw * 6);
            for (uint32_t q = 0; q < kQuadsPerDraw; ++q)
            {
                const WORD v = static_cast<WORD>(q * 4);
                const WORD quad[6] = {v, static_cast<WORD>(v + 1), static_cast<WORD>(v + 2), static_cast<WORD>(v + 2),
                    static_cast<WORD>(v + 1), static_cast<WORD>(v + 3)};
                std::copy(std::begin(quad), std::end(quad), indices.begin() + q * 6);
            }
            cmd->writeBuffer(g_shared->quadIndices, indices.data(), indices.size() * sizeof(WORD));
            g_shared->quadIndicesWritten = true;
        }
        const float ground[4] = {scale, offsetX, offsetY, z};
        if (std::memcmp(ground, m_ground, sizeof(ground)) != 0)
        {
            std::memcpy(m_ground, ground, sizeof(ground));
            m_vsDirty = true;
        }
        nvrhi::GraphicsState& state = freshDrawState();
        // One pass: premultiplied (ONE, INVSRCALPHA) for the pipeline, the game's state put back after.
        const DWORD src = m_rs[D3DRENDERSTATE_SRCBLEND];
        if (onePass)
        {
            m_rs[D3DRENDERSTATE_SRCBLEND] = D3DBLEND_ONE;
        }
        // [Render] GroundArrays: both stages get a sheet array (the shader declares arrays for both).
        const bool arr = arrays && arrays[0];
        if (arr)
        {
            m_groundArrays[0] = arrays[0];
            m_groundArrays[1] = arrays[1] ? arrays[1] : arrays[0];
            m_groundMipAnisotropy = mipAnisotropy;
        }
        const bool ready = setup(arr ? (onePass ? kGroundOneArrFvf : kGroundArrFvf) : onePass ? kGroundOneFvf : kGroundFvf,
            nvrhi::PrimitiveType::TriangleList, state);
        m_groundArrays[0] = m_groundArrays[1] = nullptr;
        m_groundMipAnisotropy = 0;
        m_rs[D3DRENDERSTATE_SRCBLEND] = src;
        if (!ready)
        {
            return true;
        }
        g_shared->binding->beforeGroundDraw(cmd);
        DrawWords words = drawWords();
        // The second word, a skinned draw's bones: here where the shapes of the two arrays' sheets are in the table (ff.hlsl's shapeOf).
        words[1] = 0;
        for (int page = 0; page < 2 && m_light && arr && shapes; ++page)
        {
            if (nvrhi::ITexture* shape = shapes[page] ? shapes[page] : arrays[1] ? nullptr : shapes[0])
            {
                words[1] |= Bindless::texture(shape) << (16 * page);
                cmd->sample(shape);
            }
        }
        for (uint32_t done = 0; done < quads;)
        {
            const uint32_t n = std::min(quads - done, kQuadsPerDraw);
            bindBuffers(state, buffer, g_shared->quadIndices);
            cmd->setGraphicsState(state);
            cmd->setPushConstants(words.data(), sizeof(words));
            cmd->drawIndexed(nvrhi::DrawArguments().setVertexCount(n * 6).setStartVertexLocation((firstQuad + done) * 4));
            done += n;
        }
        return true;
    }

    // What the draws' matrices, their viewport and ff.hlsl's `veste` make of a point, from the frame's corner on. False: the camera of the models isn't
    // one that looks straight along one direction.
    bool Device::placeOfModels(Place& place) const
    {
        const auto at = [this](D3DTRANSFORMSTATETYPE which) { return reinterpret_cast<const float (*)[4]>(&m_transforms[which]); };
        const float (*const world)[4] = at(D3DTRANSFORMSTATE_WORLD);
        const float (*const view)[4] = at(D3DTRANSFORMSTATE_VIEW);
        const float (*const projection)[4] = at(D3DTRANSFORMSTATE_PROJECTION);
        double seen[4][3] = {};                 // of x, y, z and 1: x, y and w of the clip space
        for (int row = 0; row < 4; ++row)
        {
            double eye[4] = {};
            for (int k = 0; k < 4; ++k)
            {
                for (int i = 0; i < 4; ++i)
                {
                    eye[k] += static_cast<double>(world[row][i]) * view[i][k];
                }
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                for (int k = 0; k < 4; ++k)
                {
                    seen[row][axis] += eye[k] * projection[k][axis == 2 ? 3 : axis];
                }
            }
        }
        const double w = seen[3][2], s = m_worldScale;
        if (!(std::abs(w) > 1e-6) || std::abs(seen[0][2]) + std::abs(seen[1][2]) + std::abs(seen[2][2]) > 1e-9 * std::abs(w))
        {
            return false;
        }
        const double half[2] = {0.5 * m_viewport.dwWidth * s, -0.5 * m_viewport.dwHeight * s};
        const double middle[2] = {m_shift[0] + m_model[2] + (m_viewport.dwX + 0.5 * m_viewport.dwWidth) * s,
            m_shift[1] + m_model[3] + (m_viewport.dwY + 0.5 * m_viewport.dwHeight) * s};
        const double size = m_look[1] > 0.0f ? std::fmod(m_look[1], 4.0f) : 1.0, stands[3] = {m_look[2], m_look[3], m_model[0]};
        for (int axis = 0; axis < 2; ++axis)
        {
            double* const row = place.data() + axis * 4;
            row[3] = seen[3][axis] / w * half[axis] + middle[axis];
            for (int k = 0; k < 3; ++k)
            {
                const double x = seen[k][axis] / w * half[axis];
                row[k] = x * size;
                row[3] += (1.0 - size) * x * stands[k];
            }
        }
        return true;
    }

    bool Device::drawSkinned(nvrhi::IBuffer* vertices, uint32_t firstVertex, uint32_t vertexCount, nvrhi::IBuffer* indices,
        uint32_t firstIndex, uint32_t indexCount, const DDraw9::Skin::Draw& draw)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target || !vertices || !indices || !draw.palette || draw.bones == 0 || draw.bones > DDraw9::Skin::kMaxBonesNvrhi ||
            draw.paletteId == 0 || indexCount < 3)
        {
            return false;
        }
        // What the fixed-function pipeline would do that the skinning mode doesn't: the caller skins on the CPU instead.
        const bool lighting = m_rs[D3DRENDERSTATE_LIGHTING] != 0;
        if (m_rs[D3DRENDERSTATE_FOGENABLE] || m_rs[D3DRENDERSTATE_CLIPPLANEENABLE] ||
            m_rs[D3DRENDERSTATE_VERTEXBLEND] != D3DVBLEND_DISABLE || (lighting && !draw.normals))
        {
            return false;
        }
        for (DWORD stage = 0; stage < kStages && m_tss[stage][D3DTSS_COLOROP] != D3DTOP_DISABLE; ++stage)
        {
            const DWORD flags = m_tss[stage][D3DTSS_TEXTURETRANSFORMFLAGS];
            if (stage >= kShaderStages || m_tss[stage][D3DTSS_TEXCOORDINDEX] > 3 ||
                (flags != D3DTTFF_DISABLE && flags != D3DTTFF_COUNT2))
            {
                return false;
            }
        }
        DWORD lights = 0;
        for (const Light& l : m_lights)
        {
            if (l.set && l.enabled && (++lights > 8 || (l.light.dltType != D3DLIGHT_POINT && l.light.dltType != D3DLIGHT_SPOT &&
                l.light.dltType != D3DLIGHT_DIRECTIONAL)))
            {
                return false;
            }
        }
        if (lighting)
        {
            // A shadow's world matrix flattens it onto the ground (no inverse); lit draws need one for their normals.
            const D3DMATRIX wv = multiply(m_transforms[D3DTRANSFORMSTATE_WORLD], m_transforms[D3DTRANSFORMSTATE_VIEW]);
            const float det = wv._11 * (wv._22 * wv._33 - wv._23 * wv._32) - wv._12 * (wv._21 * wv._33 - wv._23 * wv._31) +
                wv._13 * (wv._21 * wv._32 - wv._22 * wv._31);
            if (std::fabs(det) < 1e-12f)
            {
                return false;
            }
        }

        // [Render] BatchSkinned: pieces are held and drawn together by one indirect call (flushSkinBatch) while their
        // state and buffers stay the same; anything else recorded draws them first (Context::setPendingFlush).
        const bool stream = draw.vertexColor && draw.diffuse;
        const bool batch = Config::render.batchSkinned && !stream && g_shared->binding->skinStreamShader(false);
        Context::Cmd* cmd = batch ? Context::commandsKeepPending() : Context::commands();
        if (batch)
        {
            if (g_pendingDevice && g_pendingDevice != this)
            {
                flushPendingDevice();
            }
            flushMerged();
        }
        if (Context::epoch() != m_epoch)
        {
            m_epoch = Context::epoch();
            m_vsDirty = m_psDirty = true;
        }
        // Per-vertex diffuse colors into the upload ring (slot 2).
        Context::Upload colors = {};
        if (stream)
        {
            if (!Context::upload(vertexCount * 4, colors))
            {
                return false;
            }
            auto* out = reinterpret_cast<DWORD*>(colors.data);
            const auto* in = reinterpret_cast<const uint8_t*>(draw.diffuse);
            for (uint32_t v = 0; v < vertexCount; ++v)
            {
                std::memcpy(out + v, in + size_t(v) * draw.diffuseStride, 4);
            }
        }
        // Bones: Granny's matrix rows with the translation in w. A character's shadow pass computes the same pose again
        // (another palette id, the same values): compared before writing.
        const size_t paletteFloats = size_t(draw.bones) * 12;
        if (draw.paletteId != m_paletteId && m_palette.size() == paletteFloats &&
            std::memcmp(m_palette.data(), draw.palette, paletteFloats * sizeof(float)) == 0)
        {
            m_paletteId = draw.paletteId;
        }
        Place place = {};
        const bool follows = m_light && draw.who && draw.normals && Luce::steady() && Figures::on() && placeOfModels(place);
        place = follows ? place : Place{};
        if (draw.paletteId != m_paletteId || m_paletteEpoch != m_epoch || place != m_palettePlace || m_walks != m_paletteWalks)
        {
            m_palette.assign(draw.palette, draw.palette + paletteFloats);
            const Pose* last = nullptr;
            if (follows)
            {
                Posed& p = m_posed[draw.who];
                if (p.now.frame != m_lightFrames)
                {
                    std::swap(p.now, p.last);
                    p.now.frame = m_lightFrames;
                }
                p.now.place = place;
                p.now.palette = m_palette;
                last = p.last.frame + 1 == m_lightFrames && p.last.palette.size() == paletteFloats ? &p.last : nullptr;
            }
            Context::Upload block;
            if (!Context::upload(static_cast<uint32_t>(kPoseHead * 16 + (last ? 2 : 1) * paletteFloats * sizeof(float)), block))
            {
                return false;
            }
            auto* rows = reinterpret_cast<float*>(block.data);     // write-combined: only written, in order
            // ff.hlsl's `went`: where the point of a model lies in the frame, by how much that is not where it lay in the last one, whether the
            // bones it had there follow (and whether it walks), where, and by what part of a pixel it is drawn beside its place.
            const Place& before = last ? last->place : place;
            const float* const beside = Luce::jitter();
            const auto put = [&rows](double a, double b, double c, double d) {
                for (const double x : {a, b, c, d})
                {
                    *rows++ = static_cast<float>(x);
                }
            };
            put(place[0], place[1], place[2], place[3] - before[3]);
            put(place[4], place[5], place[6], place[7] - before[7]);
            put(place[0] - before[0], place[1] - before[1], place[2] - before[2], 0.0);
            put(place[4] - before[4], place[5] - before[5], place[6] - before[6], 0.0);
            put(last ? m_walks ? 2.0 : 1.0 : m_walks ? -1.0 : 0.0, draw.bones * 3.0, last ? beside[0] : 0.0, last ? beside[1] : 0.0);
            for (const float* palette : {draw.palette, last ? last->palette.data() : nullptr})
            {
                for (uint32_t i = 0; palette && i < draw.bones; ++i)
                {
                    const float* m = palette + size_t(i) * 12;
                    for (int r = 0; r < 3; ++r)
                    {
                        *rows++ = m[r * 3];
                        *rows++ = m[r * 3 + 1];
                        *rows++ = m[r * 3 + 2];
                        *rows++ = m[9 + r];
                    }
                }
            }
            m_boneBase = block.offset / 16 + kPoseHead;
            m_palettePlace = place;
            m_paletteWalks = m_walks;
            m_followed = last != nullptr;
            m_paletteId = draw.paletteId;
            m_paletteEpoch = m_epoch;
        }
        if (m_followed)
        {
            D3DStats::count(D3DStats::CSkinFollowed);
        }
        const DWORD key = stream ? kSkinDiffuseFvf : batch ? kSkinStreamFvf : kSkinFvf;
        m_skin = &draw;
        m_vsDirty = true;       // the draw's own flags and color
        nvrhi::GraphicsState& state = freshDrawState();
        const bool ready = setup(key, nvrhi::PrimitiveType::TriangleList, state);
        m_skin = nullptr;
        m_constantsFvf = ~0u;   // the next draw writes its own
        if (!ready)
        {
            return true;
        }
        if (batch && Config::render.instanceSkinned && m_worldView)
        {
            Held& h = m_held;
            if (!h.pieces.empty() && h.epoch != Context::epoch())
            {
                flushHeld();
            }
            uint32_t at = 0;
            while (at < h.states.size() && !sameState(h.states[at], state))
            {
                ++at;
            }
            if (at == h.states.size())
            {
                h.states.push_back(state);
                for (nvrhi::IBindingSet* set : state.bindings)
                {
                    h.keep.push_back(set);
                }
            }
            if (h.pieces.empty())
            {
                h.epoch = Context::epoch();
                g_heldDevice = this;
                Context::setHeldFlush(&flushHeldDevice);
            }
            h.pieces.push_back({at, vertices, indices, firstIndex, indexCount, static_cast<int32_t>(firstVertex), drawWords()});
            return true;
        }
        if (batch)
        {
            SkinBatch& b = m_skinBatch;
            if (b.active && (b.epoch != Context::epoch() || b.vertices != vertices || b.indices != indices ||
                b.args.size() >= kSkinBatchMax || !sameState(b.state, state)))
            {
                flushSkinBatch();
            }
            if (!b.active)
            {
                b.active = true;
                b.state = state;
                b.vertices = vertices;
                b.indices = indices;
                b.epoch = Context::epoch();
                g_pendingDevice = this;
                Context::setPendingFlush(&flushPendingDevice);
            }
            nvrhi::DrawIndexedIndirectArguments a;
            a.indexCount = indexCount;
            a.instanceCount = 1;
            a.startIndexLocation = firstIndex;
            a.baseVertexLocation = static_cast<int32_t>(firstVertex);
            a.startInstanceLocation = static_cast<uint32_t>(b.args.size());
            b.args.push_back(a);
            b.words.push_back(drawWords());
            if (m_light)
            {
                Shades& s = m_shades;
                if (s.epoch != b.epoch)
                {
                    s.epoch = b.epoch;
                    s.count = 0;
                }
                size_t i = 0;
                while (i < s.count && !(s.groups[i].vertices == vertices && s.groups[i].indices == indices &&
                    std::equal(s.groups[i].bindings.begin(), s.groups[i].bindings.end(), state.bindings.begin(), state.bindings.end())))
                {
                    ++i;
                }
                if (i == s.count)
                {
                    ++s.count;
                    if (i == s.groups.size())
                    {
                        s.groups.emplace_back();
                    }
                    s.groups[i].bindings = state.bindings;
                    s.groups[i].vertices = vertices;
                    s.groups[i].indices = indices;
                    s.groups[i].args.clear();
                    s.groups[i].words.clear();
                }
                a.startInstanceLocation = static_cast<uint32_t>(s.groups[i].args.size());
                s.groups[i].args.push_back(a);
                s.groups[i].words.push_back(b.words.back());
            }
            return true;
        }
        // The color stream (slot 2) is indexed like the vertices and starts at this draw's data, so with one the mesh is
        // bound at its own start too; without, the arena is bound at its start and the base vertex names the mesh.
        bindBuffers(state, vertices, indices, stream ? uint64_t(firstVertex) * kSkinStride : 0);
        if (stream)
        {
            state.vertexBuffers.push_back(nvrhi::VertexBufferBinding().setBuffer(colors.buffer).setSlot(2).setOffset(colors.offset));
        }
        cmd->setGraphicsState(state);
        const DrawWords words = drawWords();
        cmd->setPushConstants(words.data(), sizeof(words));
        cmd->drawIndexed(nvrhi::DrawArguments().setVertexCount(indexCount).setStartIndexLocation(firstIndex)
            .setStartVertexLocation(stream ? 0 : firstVertex));
        return true;
    }

    void Device::beginWorld(float scale, float lightArt)
    {
        std::scoped_lock lock(m_lock);
        stateChanged();
        Moves::newFrame();
        Figures::newFrame();
        if (++m_lightFrames % 512 == 0)
        {
            std::erase_if(m_posed, [this](const auto& one) { return m_lightFrames - one.second.now.frame > 256; });
        }
        const bool light = lightArt > 0.0f && bindlessTextures();
        m_starved = false;
        if (!m_target || m_inWorld || (scale <= 1.0f && !light))
        {
            return;
        }
        // Smaller than it is shown only for the light, which brings it back to size.
        const bool smaller = scale < 1.0f && light && Luce::steady();
        scale = smaller ? scale : std::max(scale, 1.0f);
        const auto side = [&](LONG shown) { return smaller ? Luce::inner(static_cast<int>(shown), scale) : static_cast<int>(std::lround(shown * scale)); };
        const int wide = side(m_target->width()), high = side(m_target->height());
        const Luce::Edges room = light ? Luce::room(smaller ? scale : 1.0f) : Luce::Edges{};
        const auto whole = [light](int x) { return static_cast<uint32_t>(light ? (x + Luce::kBlock - 1) / Luce::kBlock * Luce::kBlock : x); };
        const int settles = light && !smaller ? Luce::kSettle - 1 : 0;
        const uint32_t w = whole(room.left + wide + settles + room.right), h = whole(room.top + high + settles + room.bottom);
        if (!m_worldColor || m_worldColor->getDesc().width != w || m_worldColor->getDesc().height != h)
        {
            if (m_worldColor)
            {
                Luce::forget(m_worldColor);
                Context::forget(m_worldColor);
                Context::forget(m_worldDepth);
            }
            nvrhi::IDevice* dev = Context::device();
            m_worldColor = dev->createTexture(nvrhi::TextureDesc().setWidth(w).setHeight(h).setFormat(nvrhi::Format::BGRA8_UNORM)
                .setIsRenderTarget(true).setDebugName("world").setInitialState(nvrhi::ResourceStates::RenderTarget)
                .setKeepInitialState(true));
            m_worldDepth = dev->createTexture(nvrhi::TextureDesc().setWidth(w).setHeight(h).setFormat(gpuFormat(d9::D3DFMT_D24S8))
                .setIsRenderTarget(true).setDebugName("world depth").setInitialState(nvrhi::ResourceStates::DepthWrite)
                .setKeepInitialState(true));
            if (!m_worldColor || !m_worldDepth)
            {
                LOG("NVRHI backend: the world's {}x{} target could not be created", w, h);
                m_worldColor = m_worldDepth = nullptr;
                m_starved = light;
                return;
            }
            LOG("NVRHI backend: the world view drawn at {}x{} ({:.2f} x the frame)", w, h, scale);
        }
        m_worldScale = scale;
        m_shift[0] = m_shift[1] = 0.0f;
        m_inWorld = true;
        m_openings = {};
        m_worldFrame = {room.left, room.top, room.left + wide, room.top + high};
        Luce::reach(Hdr::most());
        const Luce::Shown shown = smaller ? Luce::Shown{m_target->width(), m_target->height(), scale} : Luce::Shown{static_cast<uint32_t>(wide), static_cast<uint32_t>(high), 1.0f};
        m_light = light && Luce::begin(Context::commands(), m_worldColor, m_worldFrame, lightArt, shown);
        m_starved = light && !m_light && Luce::starved();
        m_worldFrame = m_light ? m_worldFrame : Luce::Box{0, 0, wide, high};
        m_worldDrawn = m_light ? Luce::drawn(m_worldFrame, lightArt, shown.pixel) : m_worldFrame;
        m_lightFire = false;
        m_lightArt = lightArt;
        m_lightPixel = shown.pixel;
        m_lightFine = smaller ? static_cast<uint32_t>(std::lround(256.0f * (1.0f - scale))) << 16 : 0u;       // ff.hlsl's FINE
        m_vsDirty = m_psDirty = true;
        // What the frame had before the world (the game cleared it) and an empty depth: the world starts from there.
        Context::Cmd* cmd = Context::commands();
        if (m_light)
        {
            cmd->clearTextureFloat(m_worldColor, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        Context::copy(m_target->gpu(), {0, 0, static_cast<LONG>(m_target->width()), static_cast<LONG>(m_target->height())},
            m_worldColor, {m_worldFrame.left, m_worldFrame.top, m_worldFrame.right, m_worldFrame.bottom}, false);
        cmd->clearDepthStencilTexture(m_worldDepth, nvrhi::AllSubresources, true, 1.0f, true, 0);
    }

    bool Device::drawTitle(const Titolo::View& view, double seconds)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return false;
        }
        Context::Cmd* cmd = Context::commands();    // draws what is held back first
        const LONG w = static_cast<LONG>(m_target->width()), h = static_cast<LONG>(m_target->height());
        nvrhi::ITexture* picture = Titolo::render(cmd, w, h, view, seconds);
        if (picture)
        {
            Pagine::ahead(cmd, h);
        }
        stateChanged();
        m_vsDirty = m_psDirty = true;
        if (!picture)
        {
            return false;
        }
        Context::copy(picture, {0, 0, w, h}, m_target->gpu(), {0, 0, w, h}, false);
        return true;
    }

    bool Device::drawPage(Pagine::Page page, const Titolo::View& view)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return false;
        }
        Context::Cmd* cmd = Context::commands();
        const LONG w = static_cast<LONG>(m_target->width()), h = static_cast<LONG>(m_target->height());
        nvrhi::ITexture* picture = Pagine::render(cmd, w, h, page, view, m_target->gpu());
        stateChanged();
        m_vsDirty = m_psDirty = true;
        if (!picture)
        {
            return false;
        }
        Context::copy(picture, {0, 0, w, h}, m_target->gpu(), {0, 0, w, h}, false);
        return true;
    }

    bool Device::unveil(float t)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return false;
        }
        Context::Cmd* cmd = Context::commands();
        const LONG w = static_cast<LONG>(m_target->width()), h = static_cast<LONG>(m_target->height());
        nvrhi::ITexture* picture = Pagine::unveil(cmd, m_target->gpu(), t);
        stateChanged();
        m_vsDirty = m_psDirty = true;
        if (!picture)
        {
            return false;
        }
        Context::copy(picture, {0, 0, w, h}, m_target->gpu(), {0, 0, w, h}, false);
        return true;
    }

    bool Device::drawLogo(Apertura::Logo logo, double seconds)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return false;
        }
        Context::Cmd* cmd = Context::commands();
        const LONG w = static_cast<LONG>(m_target->width()), h = static_cast<LONG>(m_target->height());
        nvrhi::ITexture* picture = Apertura::render(cmd, w, h, logo, seconds);
        stateChanged();
        m_vsDirty = m_psDirty = true;
        if (!picture)
        {
            return false;
        }
        Context::copy(picture, {0, 0, w, h}, m_target->gpu(), {0, 0, w, h}, false);
        return true;
    }

    bool Device::show(nvrhi::ITexture* picture, float aspect)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target || !picture || aspect <= 0)
        {
            return false;
        }
        Context::commands();
        const LONG w = static_cast<LONG>(m_target->width()), h = static_cast<LONG>(m_target->height());
        const LONG high = std::min(h, std::lround(static_cast<float>(w) / aspect)), wide = high < h ? w : std::min(w, std::lround(static_cast<float>(h) * aspect));
        const RECT to = {(w - wide) / 2, (h - high) / 2, (w - wide) / 2 + wide, (h - high) / 2 + high};
        if (wide < w || high < h)
        {
            const float black[4] = {0, 0, 0, 1};
            Context::fill(m_target->gpu(), nullptr, {0, 0, w, h}, black, true, false, 1.0f);
        }
        const nvrhi::TextureDesc& desc = picture->getDesc();
        Context::copy(picture, {0, 0, static_cast<LONG>(desc.width), static_cast<LONG>(desc.height)}, m_target->gpu(), to, true);
        stateChanged();
        m_vsDirty = m_psDirty = true;
        return true;
    }

    bool Device::over(void (*draw)(nvrhi::ITexture* target))
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return false;
        }
        Context::commands();
        stateChanged();
        m_vsDirty = m_psDirty = true;
        draw(m_target->gpu());
        return true;
    }

    void Device::veilTitle()
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return;
        }
        Context::Cmd* cmd = Context::commands();
        Titolo::Part part;
        if (nvrhi::ITexture* picture = Titolo::veil(cmd, m_target->gpu(), part))
        {
            const RECT r = {part.left, part.top, part.right, part.bottom};
            Context::copy(picture, r, m_target->gpu(), r, false);
        }
        stateChanged();
        m_vsDirty = m_psDirty = true;
    }

    void Device::mute(bool on)
    {
        std::scoped_lock lock(m_lock);
        m_muted = on;
    }

    nvrhi::ITexture* Device::renderTarget() const
    {
        return m_target ? m_target->gpu() : nullptr;
    }

    nvrhi::ITexture* Device::modelsDepth() const
    {
        const Surface* depth = m_modelDepth ? depthSurface() : nullptr;
        return depth ? depth->gpu() : nullptr;
    }

    void Device::endWorld(const Luce::View* view)
    {
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (!m_inWorld)
        {
            return;
        }
        nvrhi::ITexture* picture = m_worldColor;
        if (m_light)
        {
            Context::Cmd* cmd = Context::commands();    // draws what is held back into the world's targets first
            if (view)
            {
                Openings where = m_openings;
                for (Opening& o : where)
                {
                    o = {static_cast<float>(m_worldFrame.left) + m_shift[0] + o.x * m_worldScale, static_cast<float>(m_worldFrame.top) + m_shift[1] + o.y * m_worldScale,
                        o.reach * m_worldScale, o.left};
                }
                Luce::openings(&where[0].x, static_cast<uint32_t>(std::find_if(where.begin(), where.end(), [](const Opening& o) { return !(o.reach > 0.0f); }) - where.begin()));
                Context::part("ombre delle figure");
                drawShades(cmd, *view);
                Context::part("luce");
                picture = Luce::apply(cmd, m_worldColor, *view, m_lightFire || view->shines);
                Context::part("copia");
            }
            m_light = false;
            m_vsDirty = m_psDirty = true;
        }
        m_inWorld = false;
        const Luce::Box& f = m_worldFrame;
        const nvrhi::TextureDesc& finished = picture->getDesc();
        const RECT from = picture == m_worldColor ? RECT{f.left, f.top, f.right, f.bottom} : RECT{0, 0, static_cast<LONG>(finished.width), static_cast<LONG>(finished.height)};
        const bool same = from.right - from.left == static_cast<LONG>(m_target->width()) && from.bottom - from.top == static_cast<LONG>(m_target->height());
        Context::copy(picture, from, m_target->gpu(), {0, 0, static_cast<LONG>(m_target->width()), static_cast<LONG>(m_target->height())}, !same);
    }

    bool Device::gather(DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA& data, DWORD count)
    {
        struct Component
        {
            const D3DDP_PTRSTRIDE* source;
            UINT bytes;
        };
        Component components[4 + 8];
        UINT n = 0;
        UINT positionBytes = 12;
        switch (fvf & D3DFVF_POSITION_MASK)
        {
        case D3DFVF_XYZRHW: positionBytes = 16; break;
        case D3DFVF_XYZB1: positionBytes = 16; break;
        case D3DFVF_XYZB2: positionBytes = 20; break;
        case D3DFVF_XYZB3: positionBytes = 24; break;
        case D3DFVF_XYZB4: positionBytes = 28; break;
        case D3DFVF_XYZB5: positionBytes = 32; break;
        default: break;
        }
        static const D3DDP_PTRSTRIDE none = {};
        components[n++] = {&data.position, positionBytes};
        if (fvf & D3DFVF_NORMAL) components[n++] = {&data.normal, 12};
        if (fvf & D3DFVF_RESERVED1) components[n++] = {&none, 4};
        if (fvf & D3DFVF_DIFFUSE) components[n++] = {&data.diffuse, 4};
        if (fvf & D3DFVF_SPECULAR) components[n++] = {&data.specular, 4};
        const UINT sets = std::min<UINT>(Fvf::texCount(fvf), 8);
        for (UINT set = 0; set < sets; ++set)
        {
            components[n++] = {&data.textureCoords[set], Fvf::texCoordSize(fvf, set) * 4};
        }
        const UINT stride = Fvf::stride(fvf);
        m_scratch.resize(size_t(stride) * count);
        uint8_t* out = m_scratch.data();
        UINT offset = 0;
        for (UINT c = 0; c < n; ++c)
        {
            const D3DDP_PTRSTRIDE& src = *components[c].source;
            const UINT bytes = components[c].bytes;
            for (DWORD i = 0; i < count; ++i)
            {
                uint8_t* dst = out + size_t(i) * stride + offset;
                if (src.lpvData)
                {
                    std::memcpy(dst, static_cast<const uint8_t*>(src.lpvData) + size_t(i) * src.dwStride, bytes);
                }
                else
                {
                    std::memset(dst, 0, bytes);
                }
            }
            offset += bytes;
        }
        return offset == stride;
    }

    // ------------------------------------------------------------------------------------------------------------
    // IUnknown

    HRESULT Device::QueryInterface(REFIID riid, LPVOID* out)
    {
        if (!out)
        {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IDirect3DDevice7)
        {
            *out = static_cast<IDirect3DDevice7*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        unsupported("IDirect3DDevice7::QueryInterface for an interface other than IDirect3DDevice7");
        return E_NOINTERFACE;
    }

    ULONG Device::AddRef()
    {
        return static_cast<ULONG>(InterlockedIncrement(&m_refs));
    }

    ULONG Device::Release()
    {
        const LONG refs = InterlockedDecrement(&m_refs);
        if (refs == 0)
        {
            delete this;
        }
        return static_cast<ULONG>(refs);
    }

    // ------------------------------------------------------------------------------------------------------------
    // IDirect3DDevice7

    HRESULT Device::GetCaps(LPD3DDEVICEDESC7 desc)
    {
        if (!desc)
        {
            return DDERR_INVALIDPARAMS;
        }
        *desc = deviceDescription(IID_IDirect3DTnLHalDevice);
        return D3D_OK;
    }

    HRESULT Device::EnumTextureFormats(LPD3DENUMPIXELFORMATSCALLBACK callback, LPVOID context)
    {
        if (!callback)
        {
            return DDERR_INVALIDPARAMS;
        }
        // The game's callbacks keep the last match for a bit depth: 565 after 555 for 16-bit textures without alpha.
        for (d9::D3DFORMAT format : {d9::D3DFMT_A8R8G8B8, d9::D3DFMT_X8R8G8B8, d9::D3DFMT_X1R5G5B5, d9::D3DFMT_A1R5G5B5,
                 d9::D3DFMT_A4R4G4B4, d9::D3DFMT_R5G6B5})
        {
            DDPIXELFORMAT pf = Format::toPixelFormat(format);
            if (callback(&pf, context) == D3DENUMRET_CANCEL)
            {
                break;
            }
        }
        return D3D_OK;
    }

    HRESULT Device::BeginScene()
    {
        std::scoped_lock lock(m_lock);
        if (m_inScene)
        {
            return D3DERR_SCENE_IN_SCENE;
        }
        m_inScene = true;
        return D3D_OK;
    }

    HRESULT Device::EndScene()
    {
        std::scoped_lock lock(m_lock);
        if (!m_inScene)
        {
            return D3DERR_SCENE_NOT_IN_SCENE;
        }
        m_inScene = false;
        return D3D_OK;
    }

    HRESULT Device::GetDirect3D(LPDIRECT3D7* out)
    {
        if (!out)
        {
            return DDERR_INVALIDPARAMS;
        }
        *out = static_cast<IDirect3D7*>(m_ddraw);
        m_ddraw->AddRef();
        return D3D_OK;
    }

    HRESULT Device::SetRenderTarget(LPDIRECTDRAWSURFACE7 surface, DWORD)
    {
        std::scoped_lock lock(m_lock);
        return bindTarget(Surface::from(surface));
    }

    HRESULT Device::GetRenderTarget(LPDIRECTDRAWSURFACE7* out)
    {
        if (!out)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *out = m_target;
        if (m_target)
        {
            m_target->AddRef();
        }
        return D3D_OK;
    }

    HRESULT Device::Clear(DWORD count, LPD3DRECT rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil)
    {
        std::scoped_lock lock(m_lock);
        if (!m_target)
        {
            return D3D_OK;
        }
        Surface* depth = depthSurface();
        if (!depth)
        {
            flags &= ~(D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL);
        }
        else if (!Format::stencil(depth->format()))
        {
            flags &= ~D3DCLEAR_STENCIL;
        }
        if (!flags)
        {
            return D3D_OK;
        }
        if ((flags & D3DCLEAR_ZBUFFER) && m_depthWritten)
        {
            m_modelDepth = false;
        }
        // The viewport limits a clear, as in Direct3D 7 and 9.
        const LONG tw = static_cast<LONG>(m_target->width()), th = static_cast<LONG>(m_target->height());
        const RECT viewport = {std::clamp<LONG>(m_viewport.dwX, 0, tw), std::clamp<LONG>(m_viewport.dwY, 0, th),
            std::clamp<LONG>(m_viewport.dwX + m_viewport.dwWidth, 0, tw), std::clamp<LONG>(m_viewport.dwY + m_viewport.dwHeight, 0, th)};
        const bool whole = viewport.left == 0 && viewport.top == 0 && viewport.right == tw && viewport.bottom == th;
        Context::Cmd* cmd = Context::commands();
        float rgba[4];
        colorDword(color, rgba);
        if (flags & D3DCLEAR_STENCIL)
        {
            static bool logged = false;
            if (!logged && !whole)
            {
                logged = true;
                unsupported("clearing the stencil buffer in part of the target");
            }
        }
        nvrhi::ITexture* colorTarget = m_inWorld ? m_worldColor.Get() : m_target->gpu();
        nvrhi::ITexture* depthTarget = !depth ? nullptr : m_inWorld ? m_worldDepth.Get() : depth->gpu();
        if (whole && (!rects || !count))
        {
            if (flags & D3DCLEAR_TARGET)
            {
                cmd->clearTextureFloat(colorTarget, nvrhi::AllSubresources, nvrhi::Color(rgba[0], rgba[1], rgba[2], rgba[3]));
            }
            if (flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL))
            {
                cmd->clearDepthStencilTexture(depthTarget, nvrhi::AllSubresources, (flags & D3DCLEAR_ZBUFFER) != 0, z,
                    (flags & D3DCLEAR_STENCIL) != 0, static_cast<uint8_t>(stencil));
            }
            return D3D_OK;
        }
        const float s = m_inWorld ? m_worldScale : 1.0f;
        const LONG atX = m_inWorld ? m_worldFrame.left : 0, atY = m_inWorld ? m_worldFrame.top : 0;
        auto clearRect = [&](const RECT& r) {
            RECT clipped;
            if (IntersectRect(&clipped, &r, &viewport))
            {
                const RECT scaled = {atX + static_cast<LONG>(clipped.left * s), atY + static_cast<LONG>(clipped.top * s),
                    atX + static_cast<LONG>(clipped.right * s), atY + static_cast<LONG>(clipped.bottom * s)};
                Context::fill(colorTarget, depthTarget, scaled, rgba, (flags & D3DCLEAR_TARGET) != 0, (flags & D3DCLEAR_ZBUFFER) != 0, z);
            }
        };
        if (!rects || !count)
        {
            clearRect(viewport);
        }
        else
        {
            for (DWORD i = 0; i < count; ++i)
            {
                clearRect({rects[i].x1, rects[i].y1, rects[i].x2, rects[i].y2});
            }
        }
        return D3D_OK;
    }

    HRESULT Device::SetTransform(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m)
    {
        const DWORD i = static_cast<DWORD>(type);
        if (!m || i >= kTransforms)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->transforms.emplace_back(i, *m);
            return D3D_OK;
        }
        m_transforms[i] = *m;
        m_vsDirty = true;
        return D3D_OK;
    }

    HRESULT Device::GetTransform(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m)
    {
        const DWORD i = static_cast<DWORD>(type);
        if (!m || i >= kTransforms)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *m = m_transforms[i];
        return D3D_OK;
    }

    HRESULT Device::MultiplyTransform(D3DTRANSFORMSTATETYPE type, LPD3DMATRIX m)
    {
        const DWORD i = static_cast<DWORD>(type);
        if (!m || i >= kTransforms)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        D3DMATRIX product = multiply(*m, m_transforms[i]);
        return SetTransform(type, &product);
    }

    HRESULT Device::SetViewport(LPD3DVIEWPORT7 vp)
    {
        if (!vp)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->viewport = *vp;
            return D3D_OK;
        }
        m_viewport = *vp;
        m_vsDirty = m_vsDirty || m_light;
        return D3D_OK;
    }

    HRESULT Device::GetViewport(LPD3DVIEWPORT7 vp)
    {
        if (!vp)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *vp = m_viewport;
        return D3D_OK;
    }

    HRESULT Device::SetMaterial(LPD3DMATERIAL7 material)
    {
        if (!material)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->material = *material;
            return D3D_OK;
        }
        m_material = *material;
        m_vsDirty = true;
        return D3D_OK;
    }

    HRESULT Device::GetMaterial(LPD3DMATERIAL7 material)
    {
        if (!material)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *material = m_material;
        return D3D_OK;
    }

    HRESULT Device::SetLight(DWORD index, LPD3DLIGHT7 light)
    {
        if (!light || index >= 4096)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->lights.emplace_back(index, *light);
            return D3D_OK;
        }
        if (index >= m_lights.size())
        {
            m_lights.resize(index + 1);
        }
        m_lights[index].light = *light;
        m_lights[index].set = true;
        m_vsDirty = true;
        return D3D_OK;
    }

    HRESULT Device::GetLight(DWORD index, LPD3DLIGHT7 light)
    {
        if (!light)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        if (index >= m_lights.size() || !m_lights[index].set)
        {
            return DDERR_INVALIDPARAMS;
        }
        *light = m_lights[index].light;
        return D3D_OK;
    }

    HRESULT Device::LightEnable(DWORD index, BOOL enable)
    {
        if (index >= 4096)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->lightEnables.emplace_back(index, enable);
            return D3D_OK;
        }
        if (index >= m_lights.size())
        {
            m_lights.resize(index + 1);
        }
        Light& slot = m_lights[index];
        if (!slot.set)
        {
            // Enabling a light that was never set creates the default one: white, directional, along +Z.
            slot.light = {};
            slot.light.dltType = D3DLIGHT_DIRECTIONAL;
            slot.light.dcvDiffuse = {1.0f, 1.0f, 1.0f, 0.0f};
            slot.light.dvDirection = {0.0f, 0.0f, 1.0f};
            slot.set = true;
        }
        slot.enabled = enable;
        m_vsDirty = true;
        return D3D_OK;
    }

    HRESULT Device::GetLightEnable(DWORD index, BOOL* enable)
    {
        if (!enable)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        if (index >= m_lights.size() || !m_lights[index].set)
        {
            return DDERR_INVALIDPARAMS;
        }
        *enable = m_lights[index].enabled;
        return D3D_OK;
    }

    HRESULT Device::SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
    {
        const DWORD i = static_cast<DWORD>(state);
        if (i >= kRenderStates)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->renderStates.emplace_back(i, value);
            return D3D_OK;
        }
        if (m_rs[i] != value)
        {
            m_rs[i] = value;
            m_vsDirty = m_psDirty = true;
            logRenderState(i, value);
        }
        return D3D_OK;
    }

    HRESULT Device::GetRenderState(D3DRENDERSTATETYPE state, LPDWORD value)
    {
        const DWORD i = static_cast<DWORD>(state);
        if (!value || i >= kRenderStates)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *value = m_rs[i];
        return D3D_OK;
    }

    HRESULT Device::PreLoad(LPDIRECTDRAWSURFACE7 texture)
    {
        std::scoped_lock lock(m_lock);
        if (Surface* surface = Surface::from(texture))
        {
            Context::commands();
            surface->texture();
        }
        return D3D_OK;
    }

    HRESULT Device::DrawPrimitive(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID verts, DWORD count, DWORD)
    {
        if (!verts)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, count))
        {
            return D3D_OK;
        }
        std::scoped_lock lock(m_lock);
        return draw(type, {static_cast<const uint8_t*>(verts), fvf, Fvf::stride(fvf), count}, nullptr, 0);
    }

    HRESULT Device::DrawIndexedPrimitive(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID verts, DWORD vertCount, LPWORD indices,
        DWORD indexCount, DWORD)
    {
        if (!verts || !indices)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, indexCount) || !vertCount)
        {
            return D3D_OK;
        }
        std::scoped_lock lock(m_lock);
        return draw(type, {static_cast<const uint8_t*>(verts), fvf, Fvf::stride(fvf), vertCount}, indices, indexCount);
    }

    HRESULT Device::SetClipStatus(LPD3DCLIPSTATUS status)
    {
        if (!status)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        m_clipStatus = *status;
        return D3D_OK;
    }

    HRESULT Device::GetClipStatus(LPD3DCLIPSTATUS status)
    {
        if (!status)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *status = m_clipStatus;
        return D3D_OK;
    }

    HRESULT Device::DrawPrimitiveStrided(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data, DWORD count,
        DWORD flags)
    {
        if (!data)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, count))
        {
            return D3D_OK;
        }
        std::scoped_lock lock(m_lock);
        if (!gather(fvf, *data, count))
        {
            unsupported("strided draws of this vertex format");
            return DDERR_INVALIDPARAMS;
        }
        return DrawPrimitive(type, fvf, m_scratch.data(), count, flags);
    }

    HRESULT Device::DrawIndexedPrimitiveStrided(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
        DWORD vertCount, LPWORD indices, DWORD indexCount, DWORD flags)
    {
        if (!data || !indices)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, indexCount) || !vertCount)
        {
            return D3D_OK;
        }
        std::scoped_lock lock(m_lock);
        if (!gather(fvf, *data, vertCount))
        {
            unsupported("strided draws of this vertex format");
            return DDERR_INVALIDPARAMS;
        }
        return DrawIndexedPrimitive(type, fvf, m_scratch.data(), vertCount, indices, indexCount, flags);
    }

    HRESULT Device::DrawPrimitiveVB(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD count, DWORD)
    {
        VertexBuffer* buffer = VertexBuffer::from(vb);
        if (!buffer)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, count) || start >= buffer->vertices())
        {
            return D3D_OK;
        }
        count = std::min(count, buffer->vertices() - start);
        std::scoped_lock lock(m_lock);
        return draw(type, {buffer->data() + size_t(start) * buffer->stride(), buffer->fvf(), buffer->stride(), count}, nullptr, 0);
    }

    HRESULT Device::DrawIndexedPrimitiveVB(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 vb, DWORD start, DWORD vertCount,
        LPWORD indices, DWORD indexCount, DWORD)
    {
        VertexBuffer* buffer = VertexBuffer::from(vb);
        if (!buffer || !indices)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (!primitiveCount(type, indexCount) || !vertCount || start >= buffer->vertices())
        {
            return D3D_OK;
        }
        vertCount = std::min(vertCount, buffer->vertices() - start);
        std::scoped_lock lock(m_lock);
        return draw(type, {buffer->data() + size_t(start) * buffer->stride(), buffer->fvf(), buffer->stride(), vertCount},
            indices, indexCount);
    }

    HRESULT Device::ComputeSphereVisibility(LPD3DVECTOR, LPD3DVALUE, DWORD count, DWORD, LPDWORD result)
    {
        unsupported("IDirect3DDevice7::ComputeSphereVisibility (every sphere is reported visible)");
        if (result)
        {
            std::fill_n(result, count, 0);
        }
        return D3D_OK;
    }

    HRESULT Device::GetTexture(DWORD stage, LPDIRECTDRAWSURFACE7* out)
    {
        if (!out || stage >= kStages)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        *out = m_textures[stage];
        if (m_textures[stage])
        {
            m_textures[stage]->AddRef();
        }
        return D3D_OK;
    }

    HRESULT Device::SetTexture(DWORD stage, LPDIRECTDRAWSURFACE7 texture)
    {
        if (stage >= kStages)
        {
            return DDERR_INVALIDPARAMS;
        }
        Surface* surface = Surface::from(texture);
        if (texture && !surface)
        {
            unsupported("SetTexture with a surface of another DirectDraw implementation");
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        ++m_stateGen;
        if (m_recording)
        {
            if (surface)
            {
                surface->AddRef();
            }
            m_recording->textures.emplace_back(stage, surface);
            return D3D_OK;
        }
        if (surface != m_textures[stage])
        {
            Surface* const old = m_textures[stage];
            // A pixel's constants tell whether there is a texture, and what snow does to it if it is a piece of the map (m_mapSnow).
            m_psDirty = m_psDirty || (surface == nullptr) != (old == nullptr) || (stage == 0 && surface && surface->snows() != old->snows());
            if (stage == 0 && surface)
            {
                const OfMap was = m_ofMap;
                m_ofMap = surface->ofMap() ? OfMap::Piece : was != OfMap::None && surface->width() == 32 && surface->height() == 32 ? OfMap::Dark : OfMap::None;
                m_mapBegins = m_ofMap != OfMap::None && (m_mapBegins || was == OfMap::None);
                m_psDirty = m_psDirty || m_ofMap != was;
            }
            if (surface)
            {
                surface->AddRef();
            }
            if (old)
            {
                old->Release();     // it may have been the last one that held it
            }
            m_textures[stage] = surface;
            m_vsDirty = m_vsDirty || (stage == 0 && m_light && m_look[1] >= 4.0f);      // whether it has eyes that shine
        }
        return D3D_OK;
    }

    HRESULT Device::GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, LPDWORD value)
    {
        DWORD t = static_cast<DWORD>(type);
        if (!value || stage >= kStages || t >= kStageStates)
        {
            return DDERR_INVALIDPARAMS;
        }
        if (t == D3DTSS_ADDRESS)
        {
            t = D3DTSS_ADDRESSU;
        }
        std::scoped_lock lock(m_lock);
        *value = m_tss[stage][t];
        return D3D_OK;
    }

    HRESULT Device::SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
    {
        const DWORD t = static_cast<DWORD>(type);
        if (stage >= kStages || t >= kStageStates)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        stateChanged();
        if (m_recording)
        {
            m_recording->stageStates.push_back({stage, t, value});
            return D3D_OK;
        }
        if (m_tss[stage][t] == value && t != D3DTSS_ADDRESS)
        {
            return D3D_OK;
        }
        m_tss[stage][t] = value;
        if (t == D3DTSS_ADDRESS)
        {
            m_tss[stage][D3DTSS_ADDRESSU] = m_tss[stage][D3DTSS_ADDRESSV] = value;
        }
        if (stage < kShaderStages)
        {
            m_vsDirty = m_psDirty = true;
        }
        logStageState(stage, t, value);
        return D3D_OK;
    }

    HRESULT Device::ValidateDevice(LPDWORD passes)
    {
        if (passes)
        {
            *passes = 1;
        }
        return D3D_OK;
    }

    // ------------------------------------------------------------------------------------------------------------
    // State blocks

    Device::StateBlock* Device::stateBlock(DWORD handle)
    {
        return handle && handle <= m_stateBlocks.size() ? m_stateBlocks[handle - 1].get() : nullptr;
    }

    void Device::capture(StateBlock& block, D3DSTATEBLOCKTYPE type) const
    {
        const bool all = type == D3DSBT_ALL;
        const bool pixel = all || type == D3DSBT_PIXELSTATE;
        const bool vertex = all || type == D3DSBT_VERTEXSTATE;
        for (DWORD state = 1; state < kRenderStates; ++state)
        {
            block.renderStates.emplace_back(state, m_rs[state]);
        }
        if (pixel)
        {
            for (DWORD stage = 0; stage < kStages; ++stage)
            {
                for (DWORD t = 1; t <= D3DTSS_TEXTURETRANSFORMFLAGS; ++t)
                {
                    if (t != D3DTSS_ADDRESS)
                    {
                        block.stageStates.push_back({stage, t, m_tss[stage][t]});
                    }
                }
            }
        }
        if (all)
        {
            for (DWORD stage = 0; stage < kStages; ++stage)
            {
                if (m_textures[stage])
                {
                    m_textures[stage]->AddRef();
                }
                block.textures.emplace_back(stage, m_textures[stage]);
            }
            for (DWORD t = 0; t < kTransforms; ++t)
            {
                block.transforms.emplace_back(t, m_transforms[t]);
            }
            block.viewport = m_viewport;
            for (DWORD plane = 0; plane < kClipPlanes; ++plane)
            {
                block.clipPlanes.push_back({plane, {m_clipPlanes[plane][0], m_clipPlanes[plane][1], m_clipPlanes[plane][2], m_clipPlanes[plane][3]}});
            }
        }
        if (vertex)
        {
            block.material = m_material;
            for (DWORD i = 0; i < m_lights.size(); ++i)
            {
                if (m_lights[i].set)
                {
                    block.lights.emplace_back(i, m_lights[i].light);
                    block.lightEnables.emplace_back(i, m_lights[i].enabled);
                }
            }
        }
    }

    void Device::recapture(StateBlock& block) const
    {
        for (auto& [state, value] : block.renderStates) value = m_rs[state];
        for (auto& s : block.stageStates) s[2] = m_tss[s[0]][s[1]];
        for (auto& [stage, texture] : block.textures)
        {
            if (m_textures[stage]) m_textures[stage]->AddRef();
            if (texture) texture->Release();
            texture = m_textures[stage];
        }
        for (auto& [type, m] : block.transforms) m = m_transforms[type];
        if (block.viewport) block.viewport = m_viewport;
        if (block.material) block.material = m_material;
        for (auto& [index, light] : block.lights)
        {
            if (index < m_lights.size()) light = m_lights[index].light;
        }
        for (auto& [index, enabled] : block.lightEnables)
        {
            if (index < m_lights.size()) enabled = m_lights[index].enabled;
        }
        for (auto& [index, plane] : block.clipPlanes)
        {
            std::copy(std::begin(m_clipPlanes[index]), std::end(m_clipPlanes[index]), plane.begin());
        }
    }

    void Device::apply(const StateBlock& block)
    {
        for (const auto& [state, value] : block.renderStates) SetRenderState(static_cast<D3DRENDERSTATETYPE>(state), value);
        for (const auto& s : block.stageStates) SetTextureStageState(s[0], static_cast<D3DTEXTURESTAGESTATETYPE>(s[1]), s[2]);
        for (const auto& [stage, texture] : block.textures) SetTexture(stage, texture);
        for (auto [type, m] : block.transforms) SetTransform(static_cast<D3DTRANSFORMSTATETYPE>(type), &m);
        if (block.viewport)
        {
            D3DVIEWPORT7 vp = *block.viewport;
            SetViewport(&vp);
        }
        if (block.material)
        {
            D3DMATERIAL7 material = *block.material;
            SetMaterial(&material);
        }
        for (auto [index, light] : block.lights) SetLight(index, &light);
        for (const auto& [index, enabled] : block.lightEnables) LightEnable(index, enabled);
        for (auto [index, plane] : block.clipPlanes) SetClipPlane(index, plane.data());
    }

    HRESULT Device::BeginStateBlock()
    {
        std::scoped_lock lock(m_lock);
        if (m_recording)
        {
            return D3DERR_INBEGINSTATEBLOCK;
        }
        m_recording = std::make_unique<StateBlock>();
        return D3D_OK;
    }

    HRESULT Device::EndStateBlock(LPDWORD handle)
    {
        if (!handle)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        if (!m_recording)
        {
            return D3DERR_NOTINBEGINSTATEBLOCK;
        }
        m_stateBlocks.push_back(std::move(m_recording));
        *handle = static_cast<DWORD>(m_stateBlocks.size());
        return D3D_OK;
    }

    HRESULT Device::ApplyStateBlock(DWORD handle)
    {
        std::scoped_lock lock(m_lock);
        StateBlock* block = stateBlock(handle);
        if (!block || m_recording)
        {
            return D3DERR_INVALIDSTATEBLOCK;
        }
        apply(*block);
        return D3D_OK;
    }

    HRESULT Device::CaptureStateBlock(DWORD handle)
    {
        std::scoped_lock lock(m_lock);
        StateBlock* block = stateBlock(handle);
        if (!block || m_recording)
        {
            return D3DERR_INVALIDSTATEBLOCK;
        }
        recapture(*block);
        return D3D_OK;
    }

    HRESULT Device::DeleteStateBlock(DWORD handle)
    {
        std::scoped_lock lock(m_lock);
        if (!stateBlock(handle) || m_recording)
        {
            return D3DERR_INVALIDSTATEBLOCK;
        }
        m_stateBlocks[handle - 1].reset();
        return D3D_OK;
    }

    HRESULT Device::CreateStateBlock(D3DSTATEBLOCKTYPE type, LPDWORD handle)
    {
        if (!handle || (type != D3DSBT_ALL && type != D3DSBT_PIXELSTATE && type != D3DSBT_VERTEXSTATE))
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        if (m_recording)
        {
            return D3DERR_INBEGINSTATEBLOCK;
        }
        auto block = std::make_unique<StateBlock>();
        capture(*block, type);
        // In the place of one that is gone: somebody makes one for every frame.
        const auto free = std::ranges::find(m_stateBlocks, nullptr);
        *handle = static_cast<DWORD>(free - m_stateBlocks.begin()) + 1;
        if (free != m_stateBlocks.end())
        {
            *free = std::move(block);
        }
        else
        {
            m_stateBlocks.push_back(std::move(block));
        }
        return D3D_OK;
    }

    // ------------------------------------------------------------------------------------------------------------
    // The rest

    HRESULT Device::Load(LPDIRECTDRAWSURFACE7 dst, LPPOINT dstPoint, LPDIRECTDRAWSURFACE7 src, LPRECT srcRect, DWORD)
    {
        Surface* to = Surface::from(dst);
        Surface* from = Surface::from(src);
        if (!to || !from)
        {
            return DDERR_INVALIDPARAMS;
        }
        RECT area = srcRect ? *srcRect : RECT{0, 0, static_cast<LONG>(from->width()), static_cast<LONG>(from->height())};
        const POINT origin = dstPoint ? *dstPoint : POINT{0, 0};
        RECT target = {origin.x, origin.y, origin.x + area.right - area.left, origin.y + area.bottom - area.top};
        return to->Blt(&target, from, &area, DDBLT_WAIT, nullptr);
    }

    HRESULT Device::SetClipPlane(DWORD index, D3DVALUE* plane)
    {
        if (!plane || index >= kClipPlanes)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        if (m_recording)
        {
            m_recording->clipPlanes.push_back({index, {plane[0], plane[1], plane[2], plane[3]}});
            return D3D_OK;
        }
        std::copy(plane, plane + 4, m_clipPlanes[index]);
        return D3D_OK;
    }

    HRESULT Device::GetClipPlane(DWORD index, D3DVALUE* plane)
    {
        if (!plane || index >= kClipPlanes)
        {
            return DDERR_INVALIDPARAMS;
        }
        std::scoped_lock lock(m_lock);
        std::copy(std::begin(m_clipPlanes[index]), std::end(m_clipPlanes[index]), plane);
        return D3D_OK;
    }

    HRESULT Device::GetInfo(DWORD, LPVOID, DWORD)
    {
        return S_FALSE;
    }
}

namespace DDrawRhi::Titolo
{
    bool draw(IDirect3DDevice7* device, const View& view, double seconds)
    {
        Device* d = Device::from(device);
        return d && d->drawTitle(view, seconds);
    }

    void veil(IDirect3DDevice7* device)
    {
        if (Device* d = Device::from(device))
        {
            d->veilTitle();
        }
    }

    void mute(IDirect3DDevice7* device, bool on)
    {
        if (Device* d = Device::from(device))
        {
            d->mute(on);
        }
    }
}

namespace DDrawRhi::Pagine
{
    bool draw(IDirect3DDevice7* device, Page page, const Titolo::View& view)
    {
        Device* d = Device::from(device);
        return d && d->drawPage(page, view);
    }

    bool unveil(IDirect3DDevice7* device, float t)
    {
        Device* d = Device::from(device);
        return d && d->unveil(t);
    }
}

bool DDrawRhi::over(IDirect3DDevice7* device, void (*draw)(nvrhi::ITexture* target))
{
    Device* d = Device::from(device);
    return d && d->over(draw);
}

bool DDrawRhi::show(IDirect3DDevice7* device, nvrhi::ITexture* picture, float aspect)
{
    Device* d = Device::from(device);
    return d && d->show(picture, aspect);
}

namespace DDrawRhi::Apertura
{
    bool draw(IDirect3DDevice7* device, Logo logo, double seconds)
    {
        Device* d = Device::from(device);
        return d && d->drawLogo(logo, seconds);
    }
}

namespace DDrawRhi::World
{
    void begin(IDirect3DDevice7* device, float scale, float lightArt)
    {
        if (Device* d = Device::from(device))
        {
            d->beginWorld(scale, lightArt);
        }
    }

    void end(IDirect3DDevice7* device, const Luce::View* view)
    {
        if (Device* d = Device::from(device))
        {
            d->endWorld(view);
        }
    }
}
