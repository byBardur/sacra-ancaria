// Ancaria's light on the NVRHI backend (luce.h): the targets the world view is drawn into and the compute passes of
// shaders/luce.hlsl that light it.
#include "ddrawrhi/luce.h"
#include "ddrawrhi/ore.h"
#include "ddrawrhi/bindless.h"
#include "ddrawrhi/figures.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "settings/config/debug.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <random>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace DDrawRhi::Luce
{
    namespace
    {
        using F = nvrhi::Format;

        // luce.hlsl's constants.
        struct Ora
        {
            uint32_t dim[2];
            float S, tempo;
            float cielo[3], rilievo, sole[3], lucido, verso[3], apertura, dirc[3], colori, coloreNebbia[3], nebbia, riflesso[3], specchio,
                tintaAcqua[3], scintille, lampade, vetro, esposizione, nubi;
            uint32_t nLamp;
            float saturo, zMax, vetroMedio;
            float lucciole, bagliore, mondo[2];
            float alza, fuoco, aperto, deriva;
            float pioggia, bagnato, vento, foschia;
            float neviga, manto, innevato, farfalle, clima[4];
            int32_t finestra[4], vivo[4];       // the picture in the world's target; what of that is drawn: left, top, right, bottom
            float prima[4];     // where a pixel lay in the last picture: times x, plus y and z; w: there is one (over 0), and what of it that is gone fades in a frame
            float unione[4];    // the frame's jitter; how narrow the filter over its pixels is; the least the newest frame counts
            float varia[4];     // what the noise moves by from frame to frame; how much the picture is sharpened; how much brighter than white it can be; how much light the ground throws back
            float griglia[4];   // where the squares of that light begin in the picture: now, and in the last one
            float figura[4];    // the characters' own jitter; how narrow the filter over them is (0: they are the newest frame's); the least the newest counts
            float orlo[4], comparsa[4], dettaglio[4];         // how far out, at half size, what casts a shadow counts; one over the width in which it comes in there
            float uscita[4];    // the finished picture's size; how many of the world's pixels one of its is wide; what a frame weighs there on the average
            float hearths[6][4];        // fires on the ground, where the snow has melted: x, row, how far
            float lamp[kLamps][4];
            float tint[kLamps][4];
            float walls[kLamps / 4][4]; // Lamp::wall, four lamps in one
            float roots[kRoots][12];
            uint32_t orme[4];           // the prints in the snow, in the upload ring (16-byte elements): where they are, their squares, the squares' lists; squares in a row (0: none)
            float volo[4], ali[4];      // the shadow of a bird: where, pixels for one of the game's, how dark (0: none); where it flies to, half its span now
            float pesci[kFish * 2][4], anelli[kRings][4];       // fish and the rings they leave (luce.h)
            uint32_t quanti[4];         // how many of both, of the open doors, and of the places where the drawings open
            float vani[kDoorways][2][4];
            uint32_t chiome[4];         // the trees' shadows, in the upload ring: where, how many; how long they get at half size, a float
            uint32_t tetti[4];          // the ground under roofs, in the upload ring: where, words in a row, rows (0: none); after how many words that of tents (0: none)
            float tettoia[4];           // where its first square begins, one over a square's side
            float onde[4];              // `verso` for the crests of the water: from the sun to the moon it turns instead of jumping (ore.h); how much of the prints in the sand shows
            float varchi[kOpenings][4]; // openings()
            float volta[4];             // how much of the wide shade of the sky shows (skyShade()); the flakes in a hard wind: View's fell, driftPace, fallPace
            float avanzo[4];            // aside(): how far beside its whole pixels the world is shown, and how much of that (0: it rests)
            float sagome[4];            // shades(): how soft each part of them is, in pixels of half the size (0: there are none in this frame)
            float addosso[4];           // figureLight()
        };
        static_assert(sizeof(Ora) % 16 == 0);
        struct Passo
        {
            uint32_t rett[4] = {};
            float par[4] = {};
        };
        static_assert(sizeof(Passo) == 32);

        struct Code
        {
            std::string_view name;
            const void* dxil;
            size_t dxilSize;
            const void* spirv;
            size_t spirvSize;
        };
#define LUCE_CODE(n) {#n, kLuce##n##Dxil, sizeof(kLuce##n##Dxil), kLuce##n##Spirv, sizeof(kLuce##n##Spirv)}
        const Code kCode[] = {
            LUCE_CODE(Chiaro), LUCE_CODE(Quota), LUCE_CODE(Prepara), LUCE_CODE(Tinta), LUCE_CODE(OmbraSole),
            LUCE_CODE(SfumaOmbra), LUCE_CODE(OmbraLampada), LUCE_CODE(Maschere), LUCE_CODE(Riduci), LUCE_CODE(Rogo), LUCE_CODE(Sfoca),
            LUCE_CODE(Illumina), LUCE_CODE(Acqua), LUCE_CODE(Accumula), LUCE_CODE(Aria), LUCE_CODE(Fumo), LUCE_CODE(Lucciole), LUCE_CODE(Farfalle), LUCE_CODE(Finale), LUCE_CODE(Case), LUCE_CODE(Stanze), LUCE_CODE(Dintorni), LUCE_CODE(Radice),
            LUCE_CODE(AccumulaR), LUCE_CODE(Vista), LUCE_CODE(Posa), LUCE_CODE(FinaleH), LUCE_CODE(Fasce), LUCE_CODE(Riquadri), LUCE_CODE(Larga), LUCE_CODE(Specchi), LUCE_CODE(Varchi), LUCE_CODE(Dietro), LUCE_CODE(Bagliore), LUCE_CODE(SfocaOltre), LUCE_CODE(SfocaGiu), LUCE_CODE(Quarto), LUCE_CODE(Volta), LUCE_CODE(SfumaVolta), LUCE_CODE(Rimbalza), LUCE_CODE(SfumaRimbalzo),
            // For weak cards (lighter()).
            LUCE_CODE(CaseChiuse), LUCE_CODE(Chiusa), LUCE_CODE(TrovaSagome), LUCE_CODE(SfumaSagome), LUCE_CODE(Addosso), LUCE_CODE(AddossoL),
            LUCE_CODE(LargaL), LUCE_CODE(SpecchiL), LUCE_CODE(QuotaL), LUCE_CODE(DintorniL), LUCE_CODE(PreparaL), LUCE_CODE(DietroL), LUCE_CODE(OmbraSoleL), LUCE_CODE(OmbraLampadaL), LUCE_CODE(MaschereL),
            LUCE_CODE(IlluminaL), LUCE_CODE(AcquaL), LUCE_CODE(AccumulaL), LUCE_CODE(AriaL), LUCE_CODE(FinaleL),
            // For a dry world (Sky::Dry), by day (Sky::DryDay), and underground (Sky::Dungeon).
            LUCE_CODE(PreparaA), LUCE_CODE(PreparaLA), LUCE_CODE(IlluminaA), LUCE_CODE(IlluminaLA), LUCE_CODE(IlluminaG), LUCE_CODE(IlluminaLG),
            LUCE_CODE(IlluminaS), LUCE_CODE(IlluminaLS),
        };
#undef LUCE_CODE

        // What the weather and the hour leave out. A pass that gains by it exists for each, with a letter at the end of its name.
        enum class Sky : uint8_t { Any, Dry, DryDay, Dungeon, Count };
        constexpr const char* kSky[] = {"", "A", "G", "S"};

        struct Pass
        {
            nvrhi::BindingLayoutHandle layout;
            nvrhi::ComputePipelineDesc desc[int(Sky::Count)];       // without a shader: that of the one before
            nvrhi::ComputePipelineHandle pipeline[int(Sky::Count)];
        };

        enum class When : uint8_t { Always, Sun, Fire, Fireflies, Firefly, Butterfly, AnyLamp, CopyLamps, CopyHeros, Lamps, Roots, CopySmoke, Smoke, CopyScene, Look, Even, Odd, Opens, Behind, Hides, Shades, Worn };

        // Where a pass works. All that is drawn of the world (from and to a multiple of `pad`, if there is one), or the picture and some pixels around it: its textures are the world's target
        // halved `level` times, and rett tells it the rectangle. The picture alone: its textures are of that size (w x h). Or it knows by itself.
        enum class Zone : uint8_t { World, Around, Picture, Own };
        struct Area
        {
            Zone zone = Zone::Own;
            int level = 0, pad = 0;
            uint32_t w = 0, h = 0;
        };

        struct Step
        {
            When when;
            nvrhi::IComputePipeline* pipeline;
            const Pass* pass;               // the same for another sky
            nvrhi::BindingSetHandle set;
            Passo passo;
            Area area;
            bool byArt = false; // the blur's width goes with the size of the art
            const char* name = "";
            std::vector<nvrhi::ITexture*> reads, writes;
            int level = 0;      // steps of the same one touch nothing of one another (order)
            // profile(): its own timer.
            nvrhi::TimerQueryHandle timer;
            bool busy = false;
            double sum = 0.0;
            int times = 0;
        };

        constexpr uint32_t kRing = 15;      // the upload ring's register (luce.hlsl's Anello)

        uint32_t after(uint32_t slot) { return slot + 1 == kRing ? slot + 2 : slot + 1; }       // the register of the next texture a pass reads

        using Read = std::initializer_list<nvrhi::ITexture*>;
        using Write = std::initializer_list<std::pair<uint32_t, nvrhi::ITexture*>>;

        struct State
        {
            int ready = 0;      // 0 not tried, 1 ready, -1 unavailable
            std::unordered_map<std::string_view, Pass> passes;
            bool listing = false;                           // prepare() only says which passes there are (expect())
            nvrhi::ShaderHandle draws[int(Draw::Count)];
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle clamp, wrap;
            nvrhi::TextureHandle noise, black;
            bool noiseWritten = false;
            nvrhi::TextureHandle outlines;                  // the trees' (outlines())
            std::vector<uint8_t> outline;                   // ... not written yet
            bool outlined = false;
            float outlineHeight[kOutlines] = {};

            // Per size of the world target.
            uint32_t w = 0, h = 0;
            Box picture;
            Shown shown;
            nvrhi::ITexture* color = nullptr;
            nvrhi::TextureHandle relief, shape, fire;       // drawn into
            nvrhi::TextureHandle hidden;                    // ... and the shape of what an open house hides, at half the size
            nvrhi::FramebufferHandle hiddenTarget;
            bool hides = false;                             // there is some in this frame
            nvrhi::TextureHandle shades;                    // the characters laid down on the ground (shades())
            nvrhi::TextureHandle tall;                      // ... and how high up what is nearest to the sun there is
            nvrhi::FramebufferHandle shadesTarget;
            bool shadesOn = true, shaded = false;           // wanted; there are some in this frame
            float figureLight[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            nvrhi::TextureHandle C, N, G;                   // the passes' inputs (luce.hlsl's Prepara)
            nvrhi::TextureHandle scene, sceneCopy, lamps, lampsBefore, lampShadows, rootMap, out;     // scene, sceneCopy, out: of the finished picture's size
            bool rootsDrawn = true;                         // rootMap holds some: cleared before the next
            std::vector<Step> steps;
            struct Go                                       // a dispatch of the level that is being put together
            {
                nvrhi::IComputePipeline* pipeline;
                nvrhi::IBindingSet* set;
                Passo passo;
                uint32_t x, y;
                nvrhi::ITexture* after;
                const char* name;
            };
            std::vector<Go> side;
            std::vector<nvrhi::IBindingSet*> sides;
            bool lampsCleared = false;
            std::unordered_map<nvrhi::ITexture*, nvrhi::FramebufferHandle> framebuffers;    // by depth texture

            // The still world of the last frames put together (luce.hlsl's Accumula): `past[turn]` is what the next picture is made from.
            struct Before
            {
                bool known = false, dungeon = false;
                double x = 0.0, y = 0.0, art = 1.0;
                float squares[2] = {};
                float seconds = 0.0f;
            };
            nvrhi::TextureHandle past[2], moving;
            Before before;
            nvrhi::TextureHandle heros, herosBefore;        // the shadows of the hero's light, of what stands still: they come after it little by little
            struct Heros
            {
                bool known = false, dungeon = false;
                float corner[2] = {}, art = 0.0f, seconds = 0.0f;
                float shift[2] = {}, comes = 1.0f;          // where the last frame had a place of this one, at half size; how much of the new one counts
            };
            Heros hero;
            struct Rests                                    // settle(): where the picture's corner is in the world, and which pixel that counts as
            {
                double at[2] = {};
                int64_t pixel[2] = {};
                float art = 0.0f;
                bool now = false;           // of this frame
            };
            Rests rests;
            uint32_t frame = 0, turn = 0;
            float jitter[2] = {}, loose = 0.0f, aside[4] = {}, lies = 0.0f, sharpness = 0.0f, groundSharpness = 0.0f, bounce = 0.0f, skyShade = 0.0f, colours = 0.0f, night = 1.0f, wind[4] = {}, shore[3] = {}, varchi[kOpenings][4] = {};
            uint32_t openings = 0;
            Box behind = {};                                // what of N and G holds what lies behind them, for the frame that is being drawn
            bool wet = false;                               // the last picture had snow, or wet ground
            bool steady = true, together = false;           // wanted; the last picture was put together
            nvrhi::TextureHandle beyond;                    // the light brighter than white (reach)
            float most = 0.0f;
            bool shines = false;                            // ... of the last picture, not asked for yet

            bool lighter = false, starved = false;
            bool measure = false, profile = false;
            int look = 0;
            nvrhi::TimerQueryHandle timers[4];
            bool timerBusy[4] = {};
            uint64_t timerSerial[4] = {};                   // of the list it is in: NVRHI sets the query up on the thread that hands that over
            uint32_t timer = 0;
            float ms = 0.0f;
        };
        State g;

        // Clouds that tile: 8 cells, four octaves of cubic noise, 0..1.
        std::vector<uint16_t> noise(int n)
        {
            std::vector<float> t(size_t(n) * n, 0.0f);
            std::mt19937 gen(5);
            std::uniform_real_distribution<float> u;
            float weight = 1.0f;
            for (int o = 0; o < 4; o++, weight *= o == 3 ? 0.48f : 0.5f)
            {
                const int c = 8 << o;
                std::vector<float> cells(size_t(c) * c);
                for (float& x : cells)
                {
                    x = u(gen);
                }
                const auto spline = [](float f, float* w) {
                    w[0] = (1 - f) * (1 - f) * (1 - f) / 6;
                    w[1] = (4 - 6 * f * f + 3 * f * f * f) / 6;
                    w[3] = f * f * f / 6;
                    w[2] = 1 - w[0] - w[1] - w[3];
                };
                for (int y = 0; y < n; y++)
                {
                    for (int x = 0; x < n; x++)
                    {
                        const float fx = (x + 0.5f) * c / n, fy = (y + 0.5f) * c / n;
                        const int ix = int(fx), iy = int(fy);
                        float wx[4], wy[4], s = 0;
                        spline(fx - ix, wx);
                        spline(fy - iy, wy);
                        for (int j = 0; j < 4; j++)
                        {
                            for (int i = 0; i < 4; i++)
                            {
                                s += wx[i] * wy[j] * cells[size_t((iy + j - 1 + c) % c) * c + (ix + i - 1 + c) % c];
                            }
                        }
                        t[size_t(y) * n + x] += s * weight * 1.6f;
                    }
                }
            }
            const auto [low, high] = std::minmax_element(t.begin(), t.end());
            const float a = *low, d = *high - a;
            std::vector<uint16_t> r(t.size());
            for (size_t i = 0; i < t.size(); i++)
            {
                r[i] = static_cast<uint16_t>((t[i] - a) / d * 65535);
            }
            return r;
        }
        constexpr int kNoise = 512;
        constexpr uint32_t kOutline = 128, kOutlineLevels = 3;      // an outline's side in the texture; the smaller ones are for a world drawn small

        nvrhi::ShaderHandle makeShader(nvrhi::ShaderType type, const char* entry, const void* dxil, size_t dxilSize, const void* spirv, size_t spirvSize)
        {
            return Rhi::createShader(type, entry, dxil, dxilSize, spirv, spirvSize);
        }

        bool init()
        {
            if (g.ready)
            {
                return g.ready > 0;
            }
            g.ready = -1;
            nvrhi::IDevice* dev = Context::device();
            if (dev->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            {
                LOG("Luce: needs Direct3D 12 ([Render] Api=d3d12); the world keeps the game's light");
                return false;
            }
            using T = nvrhi::ShaderType;
            g.draws[int(Draw::Vertex)] = Rhi::createShader(T::Vertex, "vsMain", kLuceFixedVSDxil, kLuceFixedVSSpirv);
            g.draws[int(Draw::Pixel)] = Rhi::createShader(T::Pixel, "psLuce", kLuceFixedPSDxil, kLuceFixedPSSpirv);
            g.draws[int(Draw::MovesPixel)] = Rhi::createShader(T::Pixel, "psLuce", kLuceMovesPSDxil, kLuceMovesPSSpirv);
            g.draws[int(Draw::HiddenPixel)] = Rhi::createShader(T::Pixel, "psHidden", kLuceHiddenPSDxil, kLuceHiddenPSSpirv);
            g.draws[int(Draw::SkinVertex)] = Rhi::createShader(T::Vertex, "vsMain", kLuceSkinStreamVSDxil, kLuceSkinStreamVSSpirv);
            g.draws[int(Draw::SkinPixel)] = Rhi::createShader(T::Pixel, "psLuce", kLuceSkinStreamPSDxil, kLuceSkinStreamPSSpirv);
            g.draws[int(Draw::ArrayPixel)] = Rhi::createShader(T::Pixel, "psLuce", kLuceArrayPSDxil, kLuceArrayPSSpirv);
            g.draws[int(Draw::GroundVertex)] = Rhi::createShader(T::Vertex, "vsMain", kLuceGroundVSDxil, kLuceGroundVSSpirv);
            g.draws[int(Draw::GroundPixel)] = Rhi::createShader(T::Pixel, "psGround", kLuceGroundPSDxil, kLuceGroundPSSpirv);
            g.draws[int(Draw::GroundLayerVertex)] = Rhi::createShader(T::Vertex, "vsMain", kLuceGroundLayerVSDxil, kLuceGroundLayerVSSpirv);
            g.draws[int(Draw::GroundLayerPixel)] = Rhi::createShader(T::Pixel, "psGround", kLuceGroundLayerPSDxil, kLuceGroundLayerPSSpirv);
            g.draws[int(Draw::ShadeVertex)] = Rhi::createShader(T::Vertex, "vsMain", kLuceShadeVSDxil, kLuceShadeVSSpirv);
            g.draws[int(Draw::ShadePixel)] = Rhi::createShader(T::Pixel, "psShade", kLuceShadePSDxil, kLuceShadePSSpirv);
            g.draws[int(Draw::TouchPixel)] = Rhi::createShader(T::Pixel, "psShade", kLuceTouchPSDxil, kLuceTouchPSSpirv);
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Ora), "luce", 16));
            g.clamp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.wrap = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));
            g.noise = dev->createTexture(nvrhi::TextureDesc().setWidth(kNoise).setHeight(kNoise).setFormat(F::R16_UNORM).setDebugName("luce noise")
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            g.black = dev->createTexture(nvrhi::TextureDesc().setWidth(1).setHeight(1).setFormat(F::RGBA8_UNORM).setDebugName("luce black")
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            g.outlines = dev->createTexture(nvrhi::TextureDesc().setWidth(16 * kOutline).setHeight(kOutlines / 16 * kOutline).setMipLevels(kOutlineLevels).setFormat(F::R8_UNORM).setDebugName("luce outlines")
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            bool ok = g.constants && g.clamp && g.wrap && g.noise && g.black && g.outlines;
            for (const nvrhi::ShaderHandle& s : g.draws)
            {
                ok = ok && s;
            }
            if (!ok)
            {
                LOG("Luce: its shaders or textures could not be created");
                return false;
            }
            g.ready = 1;
            return true;
        }

        // Its pipelines, made ahead or now.
        bool made(Pass& p)
        {
            for (int sky = 0; sky < int(Sky::Count) && !g.listing; sky++)
            {
                if (!p.pipeline[sky])
                {
                    p.pipeline[sky] = p.desc[sky].CS ? Pipelines::get(p.desc[sky]) : sky ? p.pipeline[sky - 1] : nullptr;
                }
            }
            return g.listing || (p.pipeline[0] && p.pipeline[1] && p.pipeline[2] && p.pipeline[3]);
        }

        Pass* pass(std::string_view name, const Read& read, const Write& write)
        {
            const auto known = g.passes.find(name);
            if (known != g.passes.end())
            {
                return made(known->second) ? &known->second : nullptr;
            }
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::Compute;
            layout.bindings = {
                nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
                nvrhi::BindingLayoutItem::PushConstants(1, sizeof(Passo)),
                nvrhi::BindingLayoutItem::Sampler(0),
                nvrhi::BindingLayoutItem::Sampler(1),
            };
            for (uint32_t i = 0; i < 4; ++i)
            {
                layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(i));
            }
            uint32_t slot = 4;
            for (nvrhi::ITexture* t : read)
            {
                if (t)
                {
                    layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_SRV(slot));
                }
                slot = after(slot);
            }
            for (const auto& [u, t] : write)
            {
                layout.bindings.push_back(nvrhi::BindingLayoutItem::Texture_UAV(u));
            }
            layout.bindings.push_back(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(kRing));
            Pass p;
            p.layout = Context::device()->createBindingLayout(layout);
            for (int sky = 0; sky < int(Sky::Count) && p.layout; sky++)
            {
                const Code* code = std::find_if(std::begin(kCode), std::end(kCode), [&](const Code& c) { return c.name == std::string(name) + kSky[sky]; });
                nvrhi::ShaderHandle cs = code == std::end(kCode) ? nullptr
                    : makeShader(nvrhi::ShaderType::Compute, code->name.data(), code->dxil, code->dxilSize, code->spirv, code->spirvSize);
                if (cs)
                {
                    p.desc[sky].setComputeShader(cs).addBindingLayout(p.layout);
                    if (g.listing)
                    {
                        Pipelines::expect(p.desc[sky]);
                    }
                }
            }
            if (!p.desc[0].CS || !made(p))
            {
                LOG("Luce: the pass {} could not be created", name);
                return nullptr;
            }
            return &g.passes.emplace(name, p).first->second;
        }

        uint32_t half(uint32_t x, int times)
        {
            while (times--)
            {
                x = (x + 1) / 2;
            }
            return x;
        }

        int blocks(int x, int block = kBlock) { return (x + block - 1) / block * block; }

        // A pass's rectangle in its own pixels. What a pyramid is built on goes to whole blocks of it.
        Box place(const Area& a, const Box& picture, const Box& drawn)
        {
            if (a.zone == Zone::Picture)
            {
                return {0, 0, int(a.w), int(a.h)};
            }
            Box b = drawn;
            if (a.zone == Zone::World && a.pad)
            {
                b = {b.left / a.pad * a.pad, b.top / a.pad * a.pad, blocks(b.right, a.pad), blocks(b.bottom, a.pad)};
            }
            if (a.zone == Zone::Around)
            {
                const int block = a.pad % kBlock ? 1 << a.level : kBlock;
                b = {std::max(drawn.left, picture.left - a.pad), std::max(drawn.top, picture.top - a.pad),
                    std::min(drawn.right, blocks(picture.right + a.pad, block)), std::min(drawn.bottom, blocks(picture.bottom + a.pad, block))};
            }
            const int most = (1 << a.level) - 1;
            return {b.left >> a.level, b.top >> a.level, (b.right + most) >> a.level, (b.bottom + most) >> a.level};
        }

        // The widest squares of the light that the ground throws back, in pixels across (luce.hlsl's Rimbalza).
        constexpr uint32_t kBounce = 128;

        // The world's targets beside the color (addTargets).
        constexpr F kRelief = F::RGBA8_SNORM, kShape = F::RGBA16_FLOAT, kFire = F::R11G11B10_FLOAT, kShades = F::RGBA8_UNORM, kTall = F::R16_FLOAT;
        const nvrhi::Color kPlain(0.0f, 0.0f, 0.0f, 1.0f);      // no relief, and nothing that opens over it (ff.hlsl)

        // Each step right after the last one it has to wait for: most have nothing to do with the one before, and on a fast card waiting for that one
        // took longer than the work.
        void order()
        {
            const auto meet = [](const std::vector<nvrhi::ITexture*>& a, const std::vector<nvrhi::ITexture*>& b) {
                return std::any_of(a.begin(), a.end(), [&](nvrhi::ITexture* x) { return std::find(b.begin(), b.end(), x) != b.end(); });
            };
            for (size_t i = 0; i < g.steps.size(); i++)
            {
                Step& s = g.steps[i];
                for (size_t j = 0; j < i; j++)
                {
                    const Step& before = g.steps[j];
                    if (before.level >= s.level && (meet(before.writes, s.reads) || meet(before.writes, s.writes) || meet(before.reads, s.writes)))
                    {
                        s.level = before.level + 1;
                    }
                }
            }
            std::stable_sort(g.steps.begin(), g.steps.end(), [](const Step& a, const Step& b) { return a.level < b.level; });
        }

        // The textures and steps for a world target like `color` with the picture there.
        bool prepare(nvrhi::ITexture* color, const Box& picture, const Shown& result)
        {
            const nvrhi::TextureDesc& t = color->getDesc();
            if (g.color == color && g.w == t.width && g.h == t.height && g.picture.right - g.picture.left == picture.right - picture.left &&
                g.picture.bottom - g.picture.top == picture.bottom - picture.top && g.shown.width == result.width && g.shown.height == result.height &&
                g.shown.pixel == result.pixel)
            {
                g.picture = picture;
                return true;
            }
            nvrhi::IDevice* dev = Context::device();
            const uint32_t w = t.width, h = t.height, pw = uint32_t(picture.right - picture.left), ph = uint32_t(picture.bottom - picture.top);
            const bool smaller = result.pixel < 1.0f;       // than it is shown
            g.color = nullptr;
            g.steps.clear();
            g.framebuffers.clear();
            g.before.known = g.together = false;
            g.past[0] = g.past[1] = g.moving = g.beyond = nullptr;
            bool ok = true;
            uint64_t bytes = 0;
            const auto target = [&](F format, const char* name, nvrhi::Color clear) {
                nvrhi::TextureHandle x = dev->createTexture(nvrhi::TextureDesc().setWidth(w).setHeight(h).setFormat(format).setIsRenderTarget(true)
                    .setDebugName(name).setClearValue(clear).setInitialState(nvrhi::ResourceStates::RenderTarget).setKeepInitialState(true));
                ok = ok && x;
                bytes += uint64_t(w) * h * nvrhi::getFormatInfo(format).bytesPerBlock;
                return x;
            };
            const auto sized = [&](uint32_t wide, uint32_t high, F format, const char* name, uint32_t slices) {
                nvrhi::TextureDesc d = nvrhi::TextureDesc().setWidth(wide).setHeight(high).setFormat(format).setIsUAV(true)
                    .setDebugName(name).setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true);
                if (slices > 1)
                {
                    d.setArraySize(slices).setDimension(nvrhi::TextureDimension::Texture2DArray);
                }
                nvrhi::TextureHandle x = dev->createTexture(d);
                ok = ok && x;
                bytes += uint64_t(d.width) * d.height * nvrhi::getFormatInfo(format).bytesPerBlock * slices;
                return x;
            };
            // As large as the world's target, or as the picture in it, or as the finished picture, halved so many times.
            const auto work = [&](F format, const char* name, int times, uint32_t slices = 1) { return sized(half(w, times), half(h, times), format, name, slices); };
            const auto seen = [&](F format, const char* name, int times) { return sized(half(pw, times), half(ph, times), format, name, 1); };
            const auto shown = [&](F format, const char* name, int times) { return sized(half(result.width, times), half(result.height, times), format, name, 1); };
            g.relief = target(kRelief, "luce relief", kPlain);
            g.shape = target(kShape, "luce shape", nvrhi::Color(0.0f));
            g.fire = target(kFire, "luce fire", nvrhi::Color(0.0f));
            g.C = work(F::RGBA8_UNORM, "luce C", 0);
            g.N = work(F::RGBA8_SNORM, "luce N", 0);
            g.G = work(F::RGBA16_FLOAT, "luce G", 0);
            g.scene = shown(F::RGBA16_FLOAT, "luce scene", 0);
            g.sceneCopy = shown(F::RGBA16_FLOAT, "luce scene copy", 0);     // first the scene with its water (scene2)
            g.lampShadows = work(F::R8_UNORM, "luce lamp shadows", 1, 16);
            g.heros = work(F::R32_FLOAT, "luce hero shadows", 1);
            g.herosBefore = work(F::R32_FLOAT, "luce hero shadows before", 1);
            g.hero = {};
            g.out = shown(F::RGBA8_UNORM, "luce out", 0);
            // What the picture says of every lamp (luce.hlsl's Posa), and the same of the frame before: where it stands, how strong it is,
            // which one it is.
            // Two more rows: the open doors.
            const auto table = [&](const char* name) {
                return dev->createTexture(nvrhi::TextureDesc().setWidth(kLamps).setHeight(5).setFormat(F::RGBA32_FLOAT)
                    .setIsUAV(true).setDebugName(name).setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            };
            const nvrhi::TextureHandle lamps = g.lamps = table("luce lamps");
            g.lampsBefore = table("luce lamps before");
            ok = ok && lamps && g.lampsBefore;
            const nvrhi::TextureHandle scene1 = smaller ? seen(F::RGBA16_FLOAT, "luce scene small", 0) : g.scene;
            nvrhi::TextureHandle scene2 = smaller ? seen(F::RGBA16_FLOAT, "luce scene small 2", 0) : g.sceneCopy, light = seen(F::R11G11B10_FLOAT, "luce light", 0);
            nvrhi::TextureHandle wide = work(F::RG16_FLOAT, "luce ground wide", 1), height = work(F::R16_FLOAT, "luce ground height", 0), tint = work(F::RGBA16_FLOAT, "luce ground tint", 5);
            nvrhi::TextureHandle g2 = work(F::RGBA16_FLOAT, "luce half", 1), closed = work(F::RGBA16_FLOAT, "luce half closed", 1);     // as if no house were open
            g.hidden = dev->createTexture(nvrhi::TextureDesc().setWidth(half(w, 1)).setHeight(half(h, 1)).setFormat(kShape).setIsRenderTarget(true).setDebugName("luce hidden")
                .setClearValue(nvrhi::Color(0.0f)).setInitialState(nvrhi::ResourceStates::RenderTarget).setKeepInitialState(true));
            g.hiddenTarget = g.hidden ? dev->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(g.hidden)) : nullptr;
            g.shades = target(kShades, "luce shades", nvrhi::Color(0.0f));
            g.tall = target(kTall, "luce tall", nvrhi::Color(0.0f));
            g.shadesTarget = g.shades && g.tall ? dev->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(g.shades).addColorAttachment(g.tall)) : nullptr;
            nvrhi::TextureHandle worn = seen(F::RGBA8_UNORM, "luce worn", 0);      // on the characters: how much of the sun and of the sky gets there
            ok = ok && g.hiddenTarget && g.shadesTarget;
            nvrhi::TextureHandle shades = work(kShades, "luce shades soft", 1), shadesT = work(kShades, "luce shades t", 1), shadesAt = work(F::R8_UNORM, "luce shades at", 4);
            nvrhi::TextureHandle closedHouses = work(F::RG32_FLOAT, "luce closed houses", 3), closedHousesT = work(F::RG32_FLOAT, "luce closed houses t", 3);
            // Between which depths the things that throw a shadow stand, in squares of 8, 16, 32 and 64 pixels of `half` (luce.hlsl's Fasce).
            const auto squares = [](uint32_t x, uint32_t side) { return (half(x, 1) + side - 1) / side; };
            nvrhi::TextureHandle bands = sized(std::max(squares(w, 8), squares(w, 16) + squares(w, 32) + squares(w, 64)), squares(h, 8) + squares(h, 16), F::RGBA32_FLOAT, "luce bands", 1);
            // And at which height above its ground, for what the water mirrors.
            nvrhi::TextureHandle tops = sized(bands ? bands->getDesc().width : 1, bands ? bands->getDesc().height : 1, F::RG16_FLOAT, "luce tops", 1);
            nvrhi::TextureHandle houses = work(F::RG32_FLOAT, "luce houses", 3), housesT = work(F::RG32_FLOAT, "luce houses t", 3);
            nvrhi::TextureHandle strips = work(F::RG32_FLOAT, "luce strips", 3), walls = work(F::RG32_FLOAT, "luce walls", 3);      // of open rooms
            g.rootMap = work(F::RGBA16_FLOAT, "luce roots", 0);
            nvrhi::TextureHandle near4 = work(F::RGBA16_FLOAT, "luce around", 2), near4T = work(F::RGBA16_FLOAT, "luce around t", 2);
            nvrhi::TextureHandle om = work(F::R8_UNORM, "luce sun shadow", 1), omT = work(F::R8_UNORM, "luce sun shadow 2", 1);
            nvrhi::TextureHandle c2 = work(F::RGBA16_FLOAT, "luce ground 2", 1), c4 = work(F::RGBA16_FLOAT, "luce ground 4", 2),
                c8 = work(F::RGBA16_FLOAT, "luce ground 8", 3), c8t = work(F::RG16_FLOAT, "luce ground 8t", 3),
                c8a = work(F::RG16_FLOAT, "luce ground 8a", 3), c8b = work(F::RG16_FLOAT, "luce ground 8b", 3),
                c16 = work(F::RGBA16_FLOAT, "luce ground 16", 4), c16t = work(F::RGBA16_FLOAT, "luce ground 16t", 4);
            nvrhi::TextureHandle m[4], mT[4], l[5], lT, b[6], bT, f[5], fT[5];
            for (int i = 0; i < 4; i++)
            {
                m[i] = work(F::RGBA16_FLOAT, "luce masks", i + 2);
                mT[i] = i ? work(F::RGBA16_FLOAT, "luce masks t", i + 2) : nullptr;
            }
            for (int i = 0; i < 5; i++)
            {
                l[i] = i ? seen(F::RGBA16_FLOAT, "luce light pyramid", i + 1) : nullptr;       // from a quarter on
                f[i] = work(F::RGBA16_FLOAT, "luce fire pyramid", i + 1);
                fT[i] = i == 2 || i == 4 ? work(F::RGBA16_FLOAT, "luce fire t", i + 1) : nullptr;
            }
            lT = seen(F::RGBA16_FLOAT, "luce light t", 5);
            for (int i = 0; i < 6; i++)
            {
                b[i] = i ? shown(F::RGBA16_FLOAT, "luce glow", i + 1) : nullptr;
            }
            bT = shown(F::RGBA16_FLOAT, "luce glow t", 3);
            if (!ok)
            {
                LOG("Luce: its {}x{} textures could not be created", w, h);
                g.starved = !g.listing;
                return false;
            }

            nvrhi::ITexture* fixed[4] = {color, g.relief, g.shape, g.noise};
            const auto add = [&](When when, std::string_view name, Read read, Write write, const Area& area, Passo p = {}) {
                if (g.lighter)
                {
                    const auto cheap = std::find_if(std::begin(kCode), std::end(kCode), [&](const Code& c) { return c.name == std::string(name) + "L"; });
                    name = cheap != std::end(kCode) ? cheap->name : name;
                }
                Pass* q = pass(name, read, write);
                if (!q)
                {
                    ok = false;
                    return;
                }
                if (g.listing)
                {
                    g.steps.push_back({when, nullptr, nullptr, nullptr, p, area});
                    return;
                }
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::ConstantBuffer(0, g.constants),
                    nvrhi::BindingSetItem::PushConstants(1, sizeof(Passo)),
                    nvrhi::BindingSetItem::Sampler(0, g.clamp),
                    nvrhi::BindingSetItem::Sampler(1, g.wrap),
                };
                for (uint32_t i = 0; i < 4; ++i)
                {
                    set.bindings.push_back(nvrhi::BindingSetItem::Texture_SRV(i, fixed[i]));
                }
                uint32_t slot = 4;
                for (nvrhi::ITexture* x : read)
                {
                    if (x)
                    {
                        set.bindings.push_back(nvrhi::BindingSetItem::Texture_SRV(slot, x));
                    }
                    slot = after(slot);
                }
                for (const auto& [u, x] : write)
                {
                    set.bindings.push_back(nvrhi::BindingSetItem::Texture_UAV(u, x));
                }
                set.bindings.push_back(nvrhi::BindingSetItem::StructuredBuffer_SRV(kRing, Context::uploadRing()));
                nvrhi::BindingSetHandle handle = dev->createBindingSet(set, q->layout);
                ok = ok && handle;
                Step step{when, q->pipeline[0], q, handle, p, area};
                step.name = name.data();
                step.reads.assign(fixed, fixed + 3);
                std::copy_if(read.begin(), read.end(), std::back_inserter(step.reads), [](nvrhi::ITexture* x) { return x != nullptr; });
                std::transform(write.begin(), write.end(), std::back_inserter(step.writes), [](const auto& w) { return w.second; });
                g.steps.push_back(std::move(step));
            };
            const auto copied = [](When when, nvrhi::ITexture* from, nvrhi::ITexture* to) {
                Step step{when};
                step.name = "copia";
                step.reads = {from};
                step.writes = {to};
                g.steps.push_back(std::move(step));
            };
            const auto everywhere = [](int level) { return Area{Zone::World, level}; };
            const auto around = [](int level, int pad) { return Area{Zone::Around, level, pad}; };
            const auto whole = [](const nvrhi::TextureHandle& x) { return Area{Zone::Picture, 0, 0, x->getDesc().width, x->getDesc().height}; };
            const auto reduce = [&](When when, nvrhi::ITexture* from, const nvrhi::TextureHandle& to, const Area& area, float cap = 0, float threshold = 0, float enters = 0) {
                Passo p;
                p.par[1] = enters;
                p.par[2] = cap;
                p.par[3] = threshold;
                add(when, "Riduci", {from}, {{0, to}}, area, p);
            };
            const auto quarter = [&](nvrhi::ITexture* from, const nvrhi::TextureHandle& to, float cap, float threshold) {      // twice at once
                Passo p;
                p.par[2] = cap;
                p.par[3] = threshold;
                add(When::Always, "Quarto", {from}, {{0, to}}, whole(to), p);
            };
            const auto blur = [&](When when, const nvrhi::TextureHandle& from, const nvrhi::TextureHandle& between, const nvrhi::TextureHandle& to, const Area& area, float sigma) {
                Passo p;
                p.par[0] = 1;
                p.par[2] = sigma;
                add(when, "Sfoca", {from}, {{0, between}}, area, p);
                p.par[0] = 0;
                p.par[1] = 1;
                add(when, "Sfoca", {between}, {{0, to}}, area, p);
            };

            // What the game drew -> the passes' inputs. The ground's relief comes from its brightness at three scales.
            // They reach some 110 pixels around what they are read for.
            add(When::Always, "Chiaro", {}, {{0, c2}}, around(1, 128));
            reduce(When::Always, c2, c4, around(2, 128));
            reduce(When::Always, c4, c8, around(3, 128));
            reduce(When::Always, c8, c16, around(4, 128));
            blur(When::Always, c8, c8t, c8a, around(3, 128), 0.6f);
            blur(When::Always, c8, c8t, c8b, around(3, 128), 1.07f);
            blur(When::Always, c16, c16t, c16, around(4, 128), 1.63f);
            add(When::Always, "Larga", {c4, c8a, c8b, c16}, {{0, wide}}, around(1, 32));
            add(When::Always, "Quota", {wide}, {{5, height}}, around(0, 32));
            add(When::Always, "Case", {}, {{0, houses}, {1, strips}}, everywhere(3));
            blur(When::Always, houses, housesT, houses, everywhere(3), 5.0f);
            g.steps[g.steps.size() - 1].byArt = g.steps[g.steps.size() - 2].byArt = true;
            add(When::Always, "Stanze", {strips}, {{0, walls}}, everywhere(3));
            add(When::Hides, "CaseChiuse", {g.hidden}, {{0, closedHouses}}, everywhere(3));
            blur(When::Hides, closedHouses, closedHousesT, closedHouses, everywhere(3), 5.0f);
            g.steps[g.steps.size() - 1].byArt = g.steps[g.steps.size() - 2].byArt = true;
            add(When::Always, "Dintorni", {}, {{0, near4}}, around(2, 48));
            blur(When::Always, near4, near4T, near4, around(2, 48), 1.8f);
            g.steps[g.steps.size() - 1].byArt = g.steps[g.steps.size() - 2].byArt = true;
            add(When::Roots, "Radice", {}, {{0, g.rootMap}}, {});
            fixed[1] = g.N;
            fixed[2] = g.G;
            add(When::Behind, "Dietro", {houses, c16, c4, near4, nullptr, nullptr, height, nullptr, nullptr, g.rootMap}, {{0, scene1}}, {});
            fixed[1] = g.relief;
            fixed[2] = g.shape;
            add(When::Always, "Prepara", {houses, c16, c4, near4, scene1, walls, height, nullptr, nullptr, g.rootMap},
                {{0, g.N}, {1, g2}, {6, g.C}, {7, g.G}}, everywhere(0));
            add(When::Fireflies, "Tinta", {}, {{0, tint}}, around(5, 128));

            fixed[0] = g.C;
            fixed[1] = g.N;
            fixed[2] = g.G;
            add(When::Hides, "Chiusa", {g.hidden, closedHouses, g2}, {{0, closed}}, everywhere(1));
            add(When::Always, "Fasce", {g2, nullptr, nullptr, closed}, {{0, bands}, {1, tops}}, Area{Zone::World, 4, 128});
            Passo p;
            p.par[0] = 1;
            add(When::Shades, "TrovaSagome", {g.shades}, {{0, shadesAt}}, everywhere(4));
            add(When::Shades, "SfumaSagome", {g.shades, shadesAt}, {{0, shadesT}}, around(1, 16), p);
            p.par[0] = 0;
            p.par[1] = 1;
            add(When::Shades, "SfumaSagome", {shadesT, shadesAt}, {{0, shades}}, around(1, 16), p);
            add(When::Worn, "Addosso", {g.tall}, {{4, worn}}, whole(scene1));
            add(When::Sun, "OmbraSole", {g2, bands, g.outlines, closed, g.shades}, {{2, om}}, around(1, 16));
            p.par[0] = 1;
            p.par[1] = 0;
            add(When::Sun, "SfumaOmbra", {g2, om}, {{2, omT}}, around(1, 16), p);
            p.par[0] = 0;
            p.par[1] = 1;
            add(When::Sun, "SfumaOmbra", {g2, omT}, {{2, om}}, around(1, 16), p);
            // How much of the sky each place sees: eight rays from every fourth pixel, sixteen neighbours as one (luce.hlsl's Volta).
            const bool vault = g.skyShade > 0.0f && !g.lighter;
            nvrhi::TextureHandle sky4 = vault || g.listing ? work(F::R8_UNORM, "luce sky", 2) : nullptr, sky2 = vault || g.listing ? work(F::R8_UNORM, "luce sky 2", 1) : nullptr;
            if (vault || g.listing)
            {
                add(When::Always, "Volta", {g2, bands, nullptr, closed}, {{2, sky4}}, around(2, 16));
                add(When::Always, "SfumaVolta", {g2, sky4}, {{2, sky2}}, around(1, 16));
            }
            copied(When::CopyLamps, g.lamps, g.lampsBefore);
            add(When::AnyLamp, "Posa", {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, g.lampsBefore},
                {{0, lamps}}, {});
            copied(When::CopyHeros, g.heros, g.herosBefore);
            g.steps.back().writes.push_back(g.heros);       // emptied, once it is copied
            add(When::Lamps, "OmbraLampada", {g2, bands, g.herosBefore, closed, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, lamps},
                {{3, g.lampShadows}, {5, g.heros}}, {});
            add(When::Always, "Maschere", {}, {{0, m[0]}}, everywhere(2));
            // Close to the foot of what stands on the ground.
            nvrhi::TextureHandle foot = work(F::R8_UNORM, "luce foot", 2), footT = work(F::R8_UNORM, "luce foot t", 2);
            blur(When::Always, m[0], footT, foot, around(2, 16), 1.0f);
            g.steps[g.steps.size() - 1].byArt = g.steps[g.steps.size() - 2].byArt = true;
            for (int i = 1; i < 4; i++)
            {
                reduce(When::Always, m[i - 1], m[i], everywhere(i + 2));
            }
            const size_t masks = g.steps.size();
            blur(When::Always, m[1], mT[1], m[1], everywhere(3), 2.0f);
            blur(When::Always, m[2], mT[2], m[2], everywhere(4), 1.75f);
            blur(When::Always, m[3], mT[3], m[3], everywhere(5), 2.5f);
            for (size_t i = masks; i < g.steps.size(); i++)
            {
                g.steps[i].byArt = true;
            }
            for (int i = 0; i < 5; i++)
            {
                // Lava comes into what is drawn by whole blocks, close enough to be seen on the rocks in the picture: from its edges in it shines little by little.
                reduce(When::Fire, i ? f[i - 1].Get() : g.fire.Get(), f[i], everywhere(i + 1), 0, 0, i ? 0.0f : 1.0f);
            }
            blur(When::Fire, f[2], fT[2], f[2], everywhere(3), 1.8f);
            blur(When::Fire, f[4], fT[4], f[4], everywhere(5), 2.2f);
            add(When::Fire, "Rogo", {f[4]}, {{0, fT[4]}}, everywhere(5));       // and in a how much of a great fire is near
            const nvrhi::TextureHandle fires32 = fT[4];
            // From here on the picture alone; from Accumula on the finished one.
            const Area inside = whole(scene1), all = whole(g.out);
            // Which lamps and open doors reach each square of 16 pixels, and of every lamp what is the same everywhere (luce.hlsl's Riquadri).
            nvrhi::TextureHandle squareLamps = sized((pw + 15) / 16, 2 * ((ph + 15) / 16), F::RGBA32_UINT, "luce squares", 1), lampLight = sized(kLamps, 2, F::RGBA32_FLOAT, "luce lamp light", 1);
            add(When::AnyLamp, "Riquadri", {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, fires32, nullptr, lamps}, {{0, lampLight}, {8, squareLamps}},
                Area{Zone::Picture, 0, 0, std::max((pw + 15) / 16, kLamps), (ph + 15) / 16});
            // The light the ground throws back at what stands on it, of the last picture: squares of 16 pixels (8 high), 32, 64 and 128 of it (luce.hlsl's Rimbalza).
            const uint32_t across = (pw + 2 * kBounce - 1) / kBounce * 8, down = (ph + kBounce - 1) / (kBounce / 2) * 8;
            nvrhi::TextureHandle lit = sized(across, down * 3 / 2, F::RGBA16_FLOAT, "luce ground lit", 1), bounce = sized(across, down * 3 / 2, F::RGBA16_FLOAT, "luce bounce", 1);
            add(When::Always, "Illumina", {om, m[1], m[2], m[3], bounce, g.lampShadows, squareLamps, f[2], fires32, lampLight, lamps, foot, g.relief, sky2 ? sky2 : om, shades, worn},
                {{0, scene1}, {1, light}}, inside);
            if (g.bounce > 0.0f || g.listing)
            {
                add(When::Always, "Rimbalza", {scene1}, {{0, lit}}, Area{Zone::Picture, 0, 0, across, down});
                add(When::Always, "SfumaRimbalzo", {lit}, {{0, bounce}}, whole(bounce));
            }
            // Which steps up from each square of 16 pixels can meet something for the water there to mirror.
            nvrhi::TextureHandle mirrored = sized((pw + 15) / 16, (ph + 15) / 16, F::RG32_UINT, "luce mirrored", 1);
            add(When::Always, "Specchi", {tops}, {{8, mirrored}}, Area{Zone::Picture, 0, 0, (pw + 15) / 16, (ph + 15) / 16});
            // Where a drawing opens about the hero its light and the one of what is behind go over into each other as far as it opens (luce.hlsl's Varchi).
            const auto twice = [&](const char* name) { return sized(2 * half(pw, 3), half(ph, 3), F::RGBA16_FLOAT, name, 1); };     // what is behind, and the drawing
            nvrhi::TextureHandle opened = twice("luce opened"), openedT = twice("luce opened t"), openedWide = twice("luce opened wide");
            add(When::Opens, "Varchi", {scene1, g.relief, g.shape}, {{0, opened}}, {});
            for (const auto& [to, sigma] : {std::pair(opened, 1.6f), std::pair(openedWide, 9.0f)})
            {
                blur(When::Opens, opened, openedT, to, {}, sigma);
                g.steps[g.steps.size() - 1].byArt = g.steps[g.steps.size() - 2].byArt = true;
            }
            quarter(light, l[1], 0.0f, 0.0f);
            for (int i = 2; i < 5; i++)
            {
                reduce(When::Always, l[i - 1], l[i], whole(l[i]));
            }
            blur(When::Always, l[4], lT, l[4], whole(l[4]), 1.9f);
            add(When::Always, "Acqua", {scene1, tops, opened, openedWide, g.relief, nullptr, mirrored, g.fire, g.shape, m[2], nullptr, nullptr, l[4]}, {{0, scene2}}, inside);
            if (g.steady)
            {
                g.past[0] = shown(F::RGBA16_UNORM, "luce past", 0);
                g.past[1] = shown(F::RGBA16_UNORM, "luce past 2", 0);
                g.moving = shown(F::R8_UNORM, "luce moving", 0);
                Passo packed;
                packed.par[0] = 1;
                for (int i = 0; i < 2 && ok; i++)
                {
                    const When when = i ? When::Odd : When::Even;
                    add(when, smaller ? "AccumulaR" : "Accumula", {scene2, g.past[i], g.shape, nullptr, g.relief, nullptr, nullptr, g.fire, g.shape}, {{0, g.past[1 - i]}, {2, g.moving}}, all);
                    add(when, "Aria", {g.past[1 - i], m[1], fires32, om, g.relief, nullptr, squareLamps, g.fire, g.shape, lampLight, lamps}, {{0, g.scene}}, all, packed);
                }
            }
            else
            {
                add(When::Always, "Aria", {scene2, m[1], fires32, om, g.relief, nullptr, squareLamps, g.fire, g.shape, lampLight, lamps}, {{0, g.scene}}, all);
            }
            copied(When::CopySmoke, g.scene, g.sceneCopy);
            add(When::Smoke, "Fumo", {g.sceneCopy, tint, l[4]}, {{0, g.scene}}, {});
            copied(When::CopyScene, g.scene, g.sceneCopy);
            add(When::Firefly, "Lucciole", {g.sceneCopy, tint}, {{0, g.scene}}, {});
            add(When::Butterfly, "Farfalle", {g.sceneCopy, tint}, {{0, g.scene}}, {});
            quarter(g.scene, b[1], 40.0f, 0.85f);
            for (int i = 2; i < 6; i++)
            {
                reduce(When::Always, b[i - 1], b[i], whole(b[i]));
            }
            // Beside the picture there is no scene, but there are the fires and the lava of what is drawn there (luce.hlsl's SfocaOltre): `times` readings of `fires` a side.
            const auto glow = [&](int i, nvrhi::ITexture* fires, int times, float sigma) {
                const auto& d = b[i]->getDesc();
                Passo p;
                p.par[0] = static_cast<float>(2 << i);
                p.par[1] = std::ceil(sigma * 2.6f);
                p.par[2] = sigma;
                p.par[3] = static_cast<float>(times);
                nvrhi::TextureHandle taller = sized(d.width, d.height + 2 * static_cast<uint32_t>(p.par[1]), F::RGBA16_FLOAT, "luce glow taller", 1);
                add(When::Always, "SfocaOltre", {b[i], nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, fires}, {{0, taller}}, whole(taller), p);
                add(When::Always, "SfocaGiu", {taller}, {{0, b[i]}}, whole(b[i]), p);
            };
            glow(2, f[1], 2, 1.25f);
            glow(3, f[1], 4, 2.25f);
            glow(5, f[3], 4, 1.9f);
            add(When::Always, "Bagliore", {b[2], b[3], b[5]}, {{0, bT}}, whole(bT));       // the three as one
            if (g.most > 0.0f)
            {
                g.beyond = shown(F::R11G11B10_FLOAT, "luce beyond white", 0);
                add(When::Always, "FinaleH", {g.scene, bT, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, fires32}, {{4, g.out}, {1, g.beyond}}, all);
            }
            else
            {
                add(When::Always, "Finale", {g.scene, bT}, {{4, g.out}}, all);
            }
            add(When::Look, "Vista", {om, closed, g2, nullptr, nullptr, nullptr, nullptr, g.fire, nullptr, nullptr, lamps}, {{4, g.out}}, all);
            if (!ok)
            {
                LOG("Luce: its passes could not be prepared");
                g.steps.clear();
                return false;
            }
            if (g.listing)
            {
                g.steps.clear();
                return true;
            }
            order();
            g.color = color;
            g.w = w;
            g.h = h;
            g.picture = picture;
            g.shown = result;
            g.lampsCleared = false;
            g.rootsDrawn = true;
            LOG("Luce: ready at {}x{}{} in a world of {}x{}, {} passes in {} turns, {} MB of video memory", pw, ph,
                smaller ? std::format(" for a picture of {}x{}", result.width, result.height) : "", w, h, g.steps.size(), g.steps.back().level + 1, bytes >> 20);
            if (Config::debug.slow > 1)
            {
                LOG("Luce: a test ([Debug] Slow): all of its passes {} times over; a card that is slow by itself gives up at that", Config::debug.slow);
            }
            return true;
        }

        void copy(float* d, const Colore& c)
        {
            d[0] = c.r;
            d[1] = c.g;
            d[2] = c.b;
        }

        // Now and then a bird of prey crosses the sky, too high to be seen: its shadow does. The world is parted into large pieces, each with a bird of
        // its own that comes by about once a minute, always another way.
        void hawk(Ora& o, const View& v, float left, float top, float fine)
        {
            constexpr double kWide = 2800.0, kDeep = 1400.0, kEvery = 53.0, kTakes = 9.5;
            const float sun = 0.3f * o.sole[0] + 0.5f * o.sole[1] + 0.2f * o.sole[2], sky = 0.3f * o.cielo[0] + 0.5f * o.cielo[1] + 0.2f * o.cielo[2];
            if (!(fine > 0.0f) || !v.placed || !(sun > 0.02f))
            {
                return;
            }
            const double w = (g.picture.right - g.picture.left) / v.art, h = (g.picture.bottom - g.picture.top) / v.art;
            const auto column = static_cast<int32_t>(std::floor((v.cornerX + 0.5 * w) / kWide - 0.5)), row = static_cast<int32_t>(std::floor((v.cornerY + 0.5 * h) / kDeep - 0.5));
            for (int i = 0; i < 4; ++i)
            {
                const int32_t c = column + (i & 1), r = row + (i >> 1);
                const auto chance = [c, r](int32_t turn, uint32_t salt) {
                    uint32_t x = static_cast<uint32_t>(c) * 1664525u + static_cast<uint32_t>(r) * 1013904223u + static_cast<uint32_t>(turn) * 2654435761u + salt;
                    x = (x ^ (x >> 16)) * 2246822519u;
                    x = (x ^ (x >> 13)) * 3266489917u;
                    return static_cast<double>((x ^ (x >> 16)) >> 8) / 16777216.0;
                };
                const double clock = v.seconds + kEvery * chance(-1, 5), t = std::fmod(clock, kEvery), s = 2.0 * t / kTakes - 1.0;
                if (!(s < 1.0))
                {
                    continue;
                }
                const auto turn = static_cast<int32_t>(clock / kEvery);
                const double way = 6.2831853 * chance(turn, 11), x = std::cos(way), y = std::sin(way), bend = 230.0 * (chance(turn, 17) < 0.5 ? -1.0 : 1.0), from = 6.28 * chance(turn, 23);
                const double along = 1500.0 * s, aside = bend * std::sin(1.7 * s + from), turns = bend * 1.7 * std::cos(1.7 * s + from) / 1500.0;
                const double atX = (c + 0.5 + 0.40 * (chance(turn, 29) - 0.5)) * kWide + x * along - y * aside;
                const double atY = (r + 0.5 + 0.40 * (chance(turn, 31) - 0.5)) * kDeep + 0.5 * (y * along + x * aside);
                const float dark = static_cast<float>(std::min(5.0 * (1.0 - std::abs(s)), 1.0)) * 0.90f * fine * sun / (sun + sky);
                const double inX = atX - v.cornerX, inY = atY - v.cornerY;
                if (inX < -80.0 || inY < -80.0 || inX > w + 80.0 || inY > h + 80.0 || dark <= o.volo[3])
                {
                    continue;
                }
                o.volo[0] = static_cast<float>(inX * v.art) + left;
                o.volo[1] = static_cast<float>(inY * v.art) + top;
                o.volo[2] = v.art;
                o.volo[3] = dark;
                const double goes = std::hypot(1.0, turns);
                o.ali[0] = static_cast<float>((x - y * turns) / goes);
                o.ali[1] = static_cast<float>((y + x * turns) / goes);
                // It sails; a few beats of the wings now and then.
                const double beats = std::clamp(4.0 * std::sin(1.3 * t + from) - 2.6, 0.0, 1.0);
                o.ali[2] = static_cast<float>(46.0 * (1.0 - 0.20 * beats * (1.0 + std::sin(17.0 * t))));
            }
        }

        // In how many places the frames of a smaller world look (begin()): eight for each pixel shown.
        uint32_t places(float pixel) { return std::clamp(static_cast<uint32_t>(std::lround(8.0f / (pixel * pixel))), 8u, 40u); }

        // The light of that hour and weather.
        Momento sky(const View& v)
        {
            Momento m = v.dungeon ? SOTTERRANEO : momento(v.hour);
            if (!v.dungeon && g.night < 1.0f)       // [Render] Night: comes with the dusk, goes with the dawn
            {
                const float t = std::clamp(v.hour > 12.0f ? (v.hour - 20.0f) / 2.33f : (4.7f - v.hour) / 1.37f, 0.0f, 1.0f);
                const float k = 1.0f - (1.0f - g.night) * t * t * (3.0f - 2.0f * t);
                for (Colore* c : {&m.cielo, &m.sole, &m.coloreNebbia, &m.riflesso, &m.acqua}) *c = {c->r * k, c->g * k, c->b * k};
            }
            if (!v.dungeon && (v.overcast > 0.0f || v.fog > 0.0f))
            {
                // Under clouds: a soft grey light from everywhere, hardly a shadow, the lamps and windows lit by day too, no
                // fireflies. Fog and rain thicken the mist over the ground.
                const float c = v.overcast;
                const auto to = [c](float x, float y) { return x + (y - x) * c; };
                const float sky = (0.3f * m.cielo.r + 0.5f * m.cielo.g + 0.2f * m.cielo.b) * 1.25f;
                m.cielo = {to(m.cielo.r, 0.97f * sky), to(m.cielo.g, sky), to(m.cielo.b, 1.06f * sky)};
                m.riflesso = {to(m.riflesso.r, 1.02f * sky), to(m.riflesso.g, 1.06f * sky), to(m.riflesso.b, 1.14f * sky)};
                const float sun = 1.0f - (m.lampade > 0.9f ? 0.60f : 0.75f) * c;
                m.sole = {m.sole.r * sun, m.sole.g * sun, m.sole.b * sun};
                // Those of a downpour are black: less light yet, and colder. The night is dark enough.
                const float black = v.gloom * (1.0f - 0.65f * std::min(m.lampade, 1.0f));
                const auto dims = [black](Colore& x, float r, float g1, float b) { x = {x.r * (1.0f - r * black), x.g * (1.0f - g1 * black), x.b * (1.0f - b * black)}; };
                dims(m.cielo, 0.27f, 0.25f, 0.20f);
                dims(m.sole, 0.40f, 0.40f, 0.36f);
                dims(m.riflesso, 0.30f, 0.28f, 0.23f);
                m.acqua = {m.acqua.r * to(1.0f, 0.62f), m.acqua.g * to(1.0f, 0.64f), m.acqua.b * to(1.0f, 0.62f)};
                m.apertura = to(m.apertura, 0.12f);
                m.nubi *= 1.0f - c;
                m.scintille *= 1.0f - 0.8f * c;
                m.lucciole *= 1.0f - c;
                m.saturo = to(m.saturo, 0.94f * m.saturo);
                m.lampade = std::max(m.lampade, 0.35f * c + 0.12f * v.gloom);
                m.vetro = std::max(m.vetro, 0.19f * c + 0.09f * v.gloom);
                m.nebbia = std::min(m.nebbia + 0.05f * v.rain + 0.04f * v.snow + 0.26f * v.fog, 0.34f);
            }
            if (!v.dungeon && v.flash > 0.0f)
            {
                // Lightning: the brighter of the two, it or what comes from the sun and the moon, throws the shadows. The clouds glow with it, and
                // so does what mirrors them. By day less of it, the eye is used to the light; by night the land has its colors for a moment.
                const float f = v.flash * (1.15f + 0.65f * m.lampade), cold[3] = {0.60f, 0.78f, 1.16f};
                const float sun = 0.3f * m.sole.r + 0.5f * m.sole.g + 0.2f * m.sole.b, share = f / (f + sun + 0.001f);
                if (share > 0.5f)
                {
                    m.azimut = m.azimutAcqua = v.flashAzimuth;
                    m.pendenza = m.pendenzaAcqua = v.flashSlope;
                    m.apertura += (0.03f - m.apertura) * (2.0f * share - 1.0f);
                }
                const auto add = [&](Colore& c, float much) { c = {c.r + cold[0] * f * much, c.g + cold[1] * f * much, c.b + cold[2] * f * much}; };
                add(m.sole, 1.0f);
                add(m.cielo, 0.09f);
                add(m.riflesso, 0.38f);
                add(m.coloreNebbia, 0.05f);
                m.colori += (std::max(m.colori, 0.60f) - m.colori) * std::min(1.5f * f, 1.0f);
            }
            return m;
        }

        // Toward what comes from there: right, toward the viewer, up.
        void towards(float azimuth, float slope, float* d)
        {
            const float a = azimuth * 3.14159265f / 180.0f, l = std::sqrt(1.0f + slope * slope);
            d[0] = -std::cos(a) / l;
            d[1] = std::sin(a) / l;
            d[2] = slope / l;
        }

        Ora constants(const View& v, bool fire)
        {
            const Momento m = sky(v);
            Ora o = {};
            o.dim[0] = g.w;
            o.dim[1] = g.h;
            o.S = v.art;
            o.tempo = v.seconds;
            copy(o.cielo, m.cielo);
            copy(o.sole, m.sole);
            copy(o.coloreNebbia, m.coloreNebbia);
            copy(o.riflesso, m.riflesso);
            copy(o.tintaAcqua, m.acqua);
            float to[3];
            towards(m.azimut, m.pendenza, to);
            std::copy(to, to + 3, o.verso);
            towards(v.dungeon ? m.azimut : m.azimutAcqua, v.dungeon ? m.pendenza : m.pendenzaAcqua, o.onde);
            o.dirc[0] = to[0];
            o.dirc[1] = -0.5f * to[1] + 0.866f * to[2];
            o.dirc[2] = 0.866f * to[1] + 0.5f * to[2];
            o.rilievo = m.rilievo;
            o.lucido = m.lucido;
            o.apertura = m.apertura;
            o.colori = m.colori;
            o.nebbia = m.nebbia;
            o.specchio = m.specchio;
            o.scintille = m.scintille;
            o.lampade = m.lampade;
            o.vetro = m.vetro;
            o.esposizione = m.esposizione;
            o.nubi = m.nubi;
            o.saturo = m.saturo;
            o.nLamp = std::min(v.lamps, kLamps);
            o.zMax = 1400.0f * v.art;       // the tallest drawing of the game has 1344 pixels
            o.vetroMedio = 0.17f;
            o.lucciole = m.lucciole;
            o.bagliore = v.dungeon ? 1.0f : 1.0f - 0.4f * m.lampade;     // di notte le case non devono abbagliare
            o.alza = m.alza;
            o.fuoco = fire ? 1.0f : 0.0f;
            o.aperto = v.dungeon ? 0.0f : 1.0f;
            o.pioggia = v.rain;
            o.bagnato = v.wet;
            o.vento = v.wind;
            o.deriva = v.drift;
            o.volta[1] = v.fell;
            o.volta[2] = v.driftPace;
            o.volta[3] = v.fallPace;
            o.dettaglio[3] = v.slips;
            o.foschia = v.fog;
            o.neviga = v.snow;
            o.manto = v.dungeon ? 0.0f : v.cover;
            o.innevato = v.painted;
            o.onde[3] = v.sand;
            std::copy(v.climate, v.climate + 4, o.clima);
            o.lucciole *= 1.0f - std::min(2.0f * v.cover, 1.0f);
            float fine = 0.0f;
            if (v.wildlife && !v.dungeon && !g.lighter)
            {
                const auto part = [](float x) { return std::clamp(x, 0.0f, 1.0f); };
                fine = part((v.hour - 7.6f) / 1.2f) * part((18.6f - v.hour) / 1.0f) * part(1.0f - 1.6f * v.overcast) * part(1.0f - 3.0f * v.fog);
                o.farfalle = g.shown.pixel < 1.0f ? 0.0f : fine * part(1.0f - 3.0f * v.wet) * part(1.0f - 2.0f * v.cover);    // the butterflies know nothing of a smaller world
            }
            // The view speaks of the picture; the passes, of the world's target around it.
            const Box& in = g.picture;
            const Box all = drawn(in, v.art, g.shown.pixel);
            const Edges e = edges(v.art, g.shown.pixel);
            const float left = static_cast<float>(in.left), top = static_cast<float>(in.top);
            hawk(o, v, left, top, fine);
            o.quanti[0] = v.fish ? std::min(v.fishes, kFish) : 0;
            o.quanti[1] = v.ring ? std::min(v.rings, kRings) : 0;
            o.quanti[2] = std::min(v.doorways, kDoorways);
            for (uint32_t i = 0; i < o.quanti[2]; ++i)
            {
                const Doorway& d = v.doorway[i];
                const float at[2][4] = {{d.x0 + left, d.row0 + top, d.x1 + left, d.row1 + top}, {d.height, d.sill, d.wall, d.lit}};
                std::memcpy(o.vani[i], at, sizeof(at));
            }
            for (uint32_t i = 0; i < o.quanti[0]; ++i)
            {
                std::memcpy(o.pesci[2 * i], &v.fish[i], sizeof(Fish));
                o.pesci[2 * i][0] += left;
                o.pesci[2 * i][1] += top;
            }
            for (uint32_t i = 0; i < o.quanti[1]; ++i)
            {
                std::memcpy(o.anelli[i], &v.ring[i], sizeof(Ring));
                o.anelli[i][0] += left;
                o.anelli[i][1] += top;
            }
            o.mondo[0] = v.originX - left;
            o.mondo[1] = v.originY - top;
            if (g.rests.now)
            {
                // The same, but what is left of a pixel never comes to a whole one: the shader rounds it down.
                const int corner[2] = {in.left, in.top};
                for (int i = 0; i < 2; ++i)
                {
                    o.mondo[i] = static_cast<float>(g.rests.pixel[i] - corner[i]) + static_cast<float>(std::clamp(g.rests.at[i] - static_cast<double>(g.rests.pixel[i]), 0.05, 0.95));
                }
            }
            std::memcpy(o.finestra, &in, sizeof(o.finestra));
            std::memcpy(o.vivo, &all, sizeof(o.vivo));
            const int out[4] = {in.left - e.left, in.top - e.top, in.right + e.right, in.bottom + e.bottom}, wide[4] = {e.left, e.top, e.right, e.bottom};
            for (int i = 0; i < 4; ++i)
            {
                o.orlo[i] = 0.5f * static_cast<float>(out[i]);
                o.comparsa[i] = 1.0f / std::max((i < 2 && !g.lighter ? 0.3f : 0.6f) * 0.5f * static_cast<float>(wide[i]), 1.0f);
            }
            for (uint32_t i = 0; i < o.nLamp; ++i)
            {
                std::memcpy(o.lamp[i], &v.lamp[i].x, sizeof(o.lamp[i]));
                std::memcpy(o.tint[i], &v.lamp[i].red, sizeof(o.tint[i]));
                const float room = v.lamp[i].room;      // luce.hlsl: restaIn
                o.walls[i / 4][i % 4] = v.lamp[i].wall < 0.0f ? -1.0f - room : v.lamp[i].wall + 256.0f * room;
                o.lamp[i][0] += left;
                o.lamp[i][1] += top;
                if (const Lamp& one = v.lamp[i]; one.phase >= Lamp::Glow && one.phase < Lamp::Still)
                {
                    // For the shader (FALO): how far it is a fire on the ground, in the thousands.
                    o.tint[i][3] = Lamp::Glow + std::fmod(one.phase, 1000.0f) + 1000.0f * std::round(9.0f * std::clamp(one.fire, 0.0f, 1.0f));
                }
            }
            for (uint32_t i = 0, n = 0; i < o.nLamp && n < 6 && o.manto > 0.0f; ++i)
            {
                // A flame the game draws low over the ground, wide enough to be a fire (candles and torches shine less far), or embers.
                const Lamp& one = v.lamp[i];
                const bool flame = one.phase >= Lamp::Drawn && one.phase < Lamp::Glow && one.radius > 395.0f * v.art;
                const bool embers = one.phase >= Lamp::Own && one.radius > 100.0f * v.art && one.red > 2.2f * one.blue;
                if (one.burns > 0.0f || ((flame || embers) && one.height < 60.0f * v.art))
                {
                    o.hearths[n][0] = one.x + left;
                    o.hearths[n][1] = one.row + top;
                    o.hearths[n++][2] = one.burns > 0.0f ? one.burns : 58.0f * v.art;
                }
            }
            for (uint32_t i = 0; i < std::min(v.roots, kRoots); ++i)
            {
                Root r = v.root[i];
                r.x += left;
                r.row += top;
                r.ground += top;
                std::memcpy(o.roots[i], &r, sizeof(r));
            }
            return o;
        }
    }

    namespace
    {
        // The prints in the snow, for the shader: all of them, then what of them reaches into every square of 64 pixels of the picture (and
        // 16 around it): how many in the low byte, and where in the list, which comes last, theirs begin.
        void prints(Ora& o, const View& v)
        {
            constexpr int kSquare = 64, kAround = 16;
            constexpr uint32_t kMost = 48;                  // in a square: the newest. A print is in all of its squares or in none, or it would end along their edges
            if (!v.prints || !v.print || !(o.manto > 0.0f || o.innevato > 0.02f || v.sand > 0.0f))
            {
                return;
            }
            const Box& in = g.picture;
            const int wide = (in.right - in.left + 2 * kAround + kSquare - 1) / kSquare, high = (in.bottom - in.top + 2 * kAround + kSquare - 1) / kSquare;
            const uint32_t count = std::min(v.prints, kPrints);
            static std::vector<uint32_t> s_many, s_from, s_list;
            static std::vector<uint8_t> s_kept;
            s_many.assign(size_t(wide) * high, 0);
            s_kept.assign(count, 0);
            const auto squares = [&](const Print& p, const auto& each) {
                const float reach = 1.75f * std::max(p.halfLength, p.halfWidth) + 2.0f, down = 0.46f * reach + 2.0f;
                const auto at = [](float x, int most) { return std::clamp(static_cast<int>(std::floor(x / kSquare)), 0, most - 1); };
                if (p.x + reach < -kAround || p.y + down < -kAround || p.x - reach > in.right - in.left + kAround || p.y - down > in.bottom - in.top + kAround)
                {
                    return;
                }
                for (int y = at(p.y - down + kAround, high); y <= at(p.y + down + kAround, high); ++y)
                {
                    for (int x = at(p.x - reach + kAround, wide); x <= at(p.x + reach + kAround, wide); ++x)
                    {
                        each(size_t(y) * wide + x);
                    }
                }
            };
            for (uint32_t i = 0; i < count; ++i)
            {
                bool room = true;
                squares(v.print[i], [&](size_t s) { room = room && s_many[s] < kMost; });
                if (room)
                {
                    s_kept[i] = 1;
                    squares(v.print[i], [&](size_t s) { ++s_many[s]; });
                }
            }
            s_from.resize(s_many.size());
            uint32_t all = 0;
            for (size_t s = 0; s < s_many.size(); ++s)
            {
                s_from[s] = all;
                all += s_many[s];
            }
            if (!all)
            {
                return;
            }
            s_list.resize(all);
            s_many.assign(s_many.size(), 0);
            for (uint32_t i = 0; i < count; ++i)
            {
                if (s_kept[i])
                {
                    squares(v.print[i], [&](size_t s) { s_list[s_from[s] + s_many[s]++] = i; });
                }
            }
            const uint32_t squareWords = (static_cast<uint32_t>(s_many.size()) + 3) / 4, listWords = (all + 3) / 4;
            Context::Upload block;
            if (!Context::upload((count * 2 + squareWords + listWords) * 16, block))
            {
                return;
            }
            std::memcpy(block.data, v.print, count * sizeof(Print));
            auto* square = reinterpret_cast<uint32_t*>(block.data + size_t(count) * sizeof(Print));
            for (size_t s = 0; s < s_many.size(); ++s)
            {
                square[s] = s_from[s] << 8 | s_many[s];
            }
            std::memcpy(square + size_t(squareWords) * 4, s_list.data(), size_t(all) * 4);
            o.orme[0] = block.offset / 16;
            o.orme[1] = o.orme[0] + count * 2;
            o.orme[2] = o.orme[1] + squareWords;
            o.orme[3] = static_cast<uint32_t>(wide);
        }
    }

    namespace
    {
        // The trees' shadows, for the shader: those that can reach the picture with the sun where it is.
        void crowns(Ora& o, const View& v)
        {
            const float flat = std::hypot(o.verso[0], o.verso[1]);
            if (!v.casts || !v.cast || !g.outlined || !(o.sole[0] + o.sole[1] + o.sole[2] > 0.001f) || !(flat > 1e-4f))
            {
                return;
            }
            static std::vector<Cast> s_near;
            s_near.clear();
            const float wide = float(g.picture.right - g.picture.left), high = float(g.picture.bottom - g.picture.top);
            // Where the shadow of the highest twig lies, for one pixel of its height: away from the sun; on the screen the ground is half as deep.
            const float slope = std::max(o.verso[2] / flat, 0.05f), dx = -o.verso[0] / flat / slope, dy = -0.5f * o.verso[1] / flat / slope, longest = kShadow * v.art;
            for (uint32_t i = 0; i < std::min(v.casts, kCasts); ++i)
            {
                const Cast& c = v.cast[i];
                const float tall = 2.6f * c.size, thrown = std::min(tall, longest * slope), tipX = c.x + dx * thrown, tipY = c.row + dy * thrown, side = 1.3f * c.size;
                // What stands in the shadow is that much higher on the screen.
                if (std::max(c.x, tipX) + side < 0.0f || std::min(c.x, tipX) - side > wide || std::max(c.row, tipY) + side < 0.0f || std::min(c.row, tipY) - side - tall > high)
                {
                    continue;
                }
                s_near.push_back({c.x + g.picture.left, c.row + g.picture.top, c.size, c.cell});
            }
            Context::Upload block;
            if (s_near.empty() || !Context::upload(static_cast<uint32_t>(s_near.size() * sizeof(Cast)), block))
            {
                return;
            }
            std::memcpy(block.data, s_near.data(), s_near.size() * sizeof(Cast));
            o.chiome[0] = block.offset / 16;
            o.chiome[1] = static_cast<uint32_t>(s_near.size());
            const float half = 0.5f * longest;
            std::memcpy(&o.chiome[2], &half, sizeof(half));
        }
    }

    namespace
    {
        // The ground under roofs, for the shader.
        void roofs(Ora& o, const View& v)
        {
            const uint32_t words = v.roofWords * v.roofRows, bytes = words * (v.tents ? 8 : 4);
            Context::Upload block;
            if (!v.roof || !bytes || !Context::upload(bytes, block))
            {
                return;
            }
            std::memcpy(block.data, v.roof, bytes);
            o.tetti[0] = block.offset / 16;
            o.tetti[1] = v.roofWords;
            o.tetti[2] = v.roofRows;
            o.tetti[3] = v.tents ? words : 0;
            o.tettoia[0] = v.roofX + static_cast<float>(g.picture.left);
            o.tettoia[1] = v.roofY + static_cast<float>(g.picture.top);
            o.tettoia[2] = 1.0f / v.roofSquare;
        }
    }

    namespace
    {
        // The smoke, for the shader: where it is in the upload ring, and of every cloud the part of the picture it can be in (whole groups of 8).
        struct Clouds
        {
            uint32_t first = 0, count = 0;
            bool dust = false;              // it takes the color of the ground
            Box box[kPuffs], all;
        };

        Clouds puffs(const View& v)
        {
            Clouds c;
            const uint32_t count = v.puff ? std::min(v.puffs, kPuffs) : 0;
            Context::Upload block;
            if (!count || !Context::upload(count * static_cast<uint32_t>(sizeof(Puff)), block))
            {
                return c;
            }
            std::memcpy(block.data, v.puff, count * sizeof(Puff));
            c.first = block.offset / 16;
            c.count = count;
            const int w = int(g.shown.width), h = int(g.shown.height);
            const float larger = 1.0f / g.shown.pixel;
            c.all = {w, h, 0, 0};
            for (uint32_t i = 0; i < count; ++i)
            {
                const Puff& p = v.puff[i];
                if (g.lighter && p.kind >= 7.0f && p.kind < 9.5f)
                {
                    c.box[i] = {};          // no leaves on a weak card: they would have the whole picture copied
                    continue;
                }
                c.dust = c.dust || (p.kind > 2.5f && p.kind < 3.5f);
                // As far as luce.hlsl's pennacchio goes.
                const float tall = (p.kind > 1.5f ? 0.0f : p.kind > 0.5f ? 138.0f : 195.0f) * v.art, wide = p.kind > 1.5f ? p.width : 1.75f * p.width + 0.27f * tall + 4.0f * v.art;
                const float side = 1.25f * p.leans * tall;
                const auto to = [larger](float x, int most) { return std::clamp(static_cast<int>(std::floor(x * larger)), 0, most); };
                Box& b = c.box[i];
                if (p.kind > 9.5f)
                {
                    b = {to(p.x - 2.1f * p.width, w) & ~7, to(p.row - 5.2f * p.width, h) & ~7, std::min((to(p.x + 2.1f * p.width, w) + 8) & ~7, w),
                        std::min((to(p.row + 1.05f * p.width, h) + 8) & ~7, h)};
                }
                else if (p.kind > 8.5f)
                {
                    const float around = 12.0f * v.art, up = p.leans + 0.5f * p.row, down = 0.5f * p.row + 0.36f * p.width;
                    b = {to(p.x - p.row - around, w) & ~7, to(p.y - up - around, h) & ~7, std::min((to(p.x + p.width + p.row + around, w) + 8) & ~7, w),
                        std::min((to(p.y + down + around, h) + 8) & ~7, h)};
                }
                else
                b = {to(p.x - wide + std::min(side, 0.0f), w) & ~7, to(p.y - (tall > 0.0f ? tall : p.width), h) & ~7,
                    std::min((to(p.x + wide + std::max(side, 0.0f), w) + 8) & ~7, w), std::min((to(p.y + (tall > 0.0f ? std::max(5.0f * v.art, 0.8f * p.width) : p.width), h) + 8) & ~7, h)};
                if (b.right > b.left && b.bottom > b.top)
                {
                    c.all = {std::min(c.all.left, b.left), std::min(c.all.top, b.top), std::max(c.all.right, b.right), std::max(c.all.bottom, b.bottom)};
                }
            }
            c.count = c.all.right > c.all.left && c.all.bottom > c.all.top ? count : 0;
            return c;
        }
    }

    Edges room(float pixel)
    {
        const Edges most = g.lighter ? Edges{256, 256, 64, 64} : Edges{832, 640, 192, 160};
        const auto part = [pixel](int x) { return pixel < 1.0f ? blocks(static_cast<int>(std::ceil(static_cast<float>(x) * pixel))) : x; };
        return {part(most.left), part(most.top), part(most.right), part(most.bottom)};
    }

    Edges edges(float art, float pixel)
    {
        // Sun and moon stand at the left, and a shadow is up to 840 pixels long (luce.hlsl, faiOmbraSole): whoever throws it has to be drawn that far out,
        // or it grows in the middle of the picture as one walks up to him (27/12/2026). From farther away the shadows are shorter in the picture. A house
        // that stands above it reaches its light over 400 of the game's pixels, and throws that shadow down into it (the rows it stands on:
        // WorldLight::rowsAbove).
        const Edges most = room(pixel);
        const auto side = [](float x, int highest) { return std::clamp(static_cast<int>(x), 0, highest); };
        if (g.lighter)
        {
            constexpr float kPart = 0.57f;
            return {side(kPart * (256.0f * pixel + 192.0f * art), most.left), side(kPart * (96.0f * pixel + 320.0f * art), most.top),
                side(kPart * (48.0f * pixel + 24.0f * art), most.right), side(kPart * (48.0f * pixel + 24.0f * art), most.bottom)};
        }
        const float l = static_cast<float>(most.left) / pixel, t = static_cast<float>(most.top) / pixel, r = static_cast<float>(most.right) / pixel, b = static_cast<float>(most.bottom) / pixel;
        return {side(0.15f * l * pixel + 0.85f * l * art, most.left), side(0.15f * t * pixel + 0.85f * t * art, most.top), side(0.5f * r * pixel + 0.5f * r * art, most.right),
            side(0.5f * b * pixel + 0.5f * b * art, most.bottom)};
    }

    Box drawn(const Box& picture, float art, float pixel)
    {
        const Edges e = edges(art, pixel);
        const auto down = [](int x) { return x < 0 ? -blocks(-x) : x / kBlock * kBlock; };
        return {down(picture.left - e.left), down(picture.top - e.top), blocks(picture.right + e.right), blocks(picture.bottom + e.bottom)};
    }

    uint32_t casters() { return g.lighter ? 8 : 16; }

    int inner(int shown, float pixel) { return static_cast<int>(std::ceil(static_cast<float>(shown) * pixel - 0.001f)); }

    const Box& settle(double x, double y, float art)
    {
        State::Rests& r = g.rests;
        const double now[2] = {x, y};
        int further[2] = {};
        for (int i = 0; i < 2; ++i)
        {
            // The view goes by whole pixels, but seldom lies on one: they are counted on from the last frame, or one would now and then round to the next.
            const double went = now[i] - r.at[i];
            const int64_t next = r.pixel[i] + std::llround(went);
            const double part = now[i] - static_cast<double>(next);
            r.pixel[i] = art == r.art && std::abs(went - std::round(went)) < 0.01 && part > -0.1 && part < 1.1 ? next : static_cast<int64_t>(std::floor(now[i]));
            r.at[i] = now[i];
            further[i] = static_cast<int>(r.pixel[i] & (kSettle - 1));
        }
        r.art = art;
        if (g.shown.pixel >= 1.0f)
        {
            r.now = true;
            g.picture = {g.picture.left + further[0], g.picture.top + further[1], g.picture.right + further[0], g.picture.bottom + further[1]};
        }
        return g.picture;
    }

    bool begin(Context::Cmd* cmd, nvrhi::ITexture* color, const Box& picture, float art, const Shown& shown)
    {
        g.jitter[0] = g.jitter[1] = g.loose = 0.0f;
        g.starved = false;
        g.behind = {};
        g.hides = g.shaded = false;
        g.rests.now = false;
        if (!init() || !prepare(color, picture, shown))
        {
            return false;
        }
        if (!g.noiseWritten)
        {
            g.noiseWritten = true;
            const std::vector<uint16_t> pixels = noise(kNoise);
            cmd->writeTexture(g.noise, 0, 0, pixels.data(), kNoise * sizeof(uint16_t));
            const uint32_t black = 0;
            cmd->writeTexture(g.black, 0, 0, &black, sizeof(black));
        }
        if (!g.outline.empty())
        {
            const uint8_t* level = g.outline.data();
            for (uint32_t i = 0; i < kOutlineLevels; ++i)
            {
                const uint32_t side = kOutline >> i;
                cmd->writeTexture(g.outlines, 0, i, level, 16 * side);
                level += size_t(16 * side) * (kOutlines / 16 * side);
            }
            g.outline = {};
            g.outlined = true;
        }
        if (g.steady)
        {
            ++g.frame;
            // At the game's closest zoom a pixel is one texel of the art, and stays that. From there out it takes in more.
            g.loose = std::clamp((2.0f / std::max(art, 0.01f) - 1.0f) * 5.0f, 0.0f, 1.0f);
            // At full size everything is drawn where it is, in every frame. A part of a pixel beside the last one (up to 0.9.5) the edges came out
            // softer still, but wherever one frame can't be put to the others (wind in the leaves, a light that changes, a flag) they trembled.
            if (shown.pixel < 1.0f)
            {
                // Drawn smaller, each frame looks between the pixels of the others. The more of the shown ones a pixel drawn here stands for, the
                // more places it takes until each of them has been seen (Halton's 2 and 3).
                const auto part = [](uint32_t i, uint32_t base) {
                    float at = 0.0f, digit = 1.0f;
                    for (; i; i /= base)
                    {
                        digit /= static_cast<float>(base);
                        at += digit * static_cast<float>(i % base);
                    }
                    return at - 0.5f;
                };
                const uint32_t i = g.frame % places(shown.pixel) + 1;
                g.loose = 1.0f;
                g.jitter[0] = part(i, 2);
                g.jitter[1] = part(i, 3);
            }
        }
        cmd->clearTextureFloat(g.relief, nvrhi::AllSubresources, kPlain);
        cmd->clearTextureFloat(g.shape, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        cmd->clearTextureFloat(g.fire, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        return true;
    }

    bool outlined() { return g.outlined || !g.outline.empty(); }

    float outlineHeight(uint32_t cell) { return cell < kOutlines ? g.outlineHeight[cell] : 0.0f; }

    void outlines(const std::vector<uint8_t>& dark, uint32_t width, uint32_t height)
    {
        const int cell = static_cast<int>(width / 16), rows = static_cast<int>(kOutlines / 16);
        if (outlined() || cell < 8 || height < width / 16 * rows || dark.size() < size_t(width) * height)
        {
            return;
        }
        const uint8_t darkest = *std::max_element(dark.begin(), dark.begin() + size_t(width) * cell * rows);
        if (!darkest)
        {
            return;
        }
        // The game's are 32 pixels a side and lie on the ground ten times as large: a crown was a grey patch without a shape. Here they are four
        // times as fine, with a sharp edge again, and what is a crown gets the edge of leaves and a little light between them; the trunk stays
        // straight. The noise for that goes round, and every outline takes it from elsewhere.
        constexpr int n = static_cast<int>(kOutline);
        const auto noise = [](int x, int y, int knots, uint32_t seed)
        {
            const auto knot = [knots, seed](int i, int j)
            {
                uint32_t h = static_cast<uint32_t>(i % knots) * 374761393u + static_cast<uint32_t>(j % knots) * 668265263u + seed * 974634777u;
                h = (h ^ (h >> 13)) * 1274126177u;
                return ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
            };
            const float x1 = float(x) * knots / n, y1 = float(y) * knots / n;
            const int i = static_cast<int>(x1), j = static_cast<int>(y1);
            const float u = x1 - i, v = y1 - j, u1 = u * u * (3.0f - 2.0f * u), v1 = v * v * (3.0f - 2.0f * v);
            return (knot(i, j) * (1.0f - u1) + knot(i + 1, j) * u1) * (1.0f - v1) + (knot(i, j + 1) * (1.0f - u1) + knot(i + 1, j + 1) * u1) * v1;
        };
        struct Leaves { float x, y, gap; };
        std::vector<Leaves> leaves(size_t(n) * n);
        for (int i = 0; i < n * n; ++i)
        {
            const int x = i % n, y = i / n;
            const float gap = 0.6f * noise(x, y, 28, 5) + 0.4f * noise(x, y, 14, 6);
            leaves[i] = {noise(x, y, 18, 1) + 0.5f * noise(x, y, 42, 2) - 0.75f, noise(x, y, 18, 3) + 0.5f * noise(x, y, 42, 4) - 0.75f,
                std::clamp((gap - 0.56f) / 0.12f, 0.0f, 1.0f)};
        }
        const auto weights = [](float f, float sharp, float* w)         // a cubic B-spline, or as sharp as a Catmull-Rom
        {
            const float f2 = f * f, f3 = f2 * f, soft = (1.0f - sharp) / 6.0f, hard = 0.5f * sharp;
            w[0] = soft * (1.0f - 3.0f * f + 3.0f * f2 - f3) + hard * (2.0f * f2 - f - f3);
            w[1] = soft * (4.0f - 6.0f * f2 + 3.0f * f3) + hard * (2.0f - 5.0f * f2 + 3.0f * f3);
            w[2] = soft * (1.0f + 3.0f * f + 3.0f * f2 - 3.0f * f3) + hard * (f + 4.0f * f2 - 3.0f * f3);
            w[3] = soft * f3 + hard * (f3 - f2);
        };
        const size_t wide = size_t(16) * n, high = size_t(rows) * n;
        std::vector<uint8_t> out(wide * high);
        for (int c = 0; c < 16 * rows; ++c)
        {
            const uint8_t* in = dark.data() + size_t(c / 16 * cell) * width + size_t(c % 16 * cell);
            uint8_t* to = out.data() + size_t(c / 16 * n) * wide + size_t(c % 16 * n);
            // A bare tree is all pale twigs: nothing is taken from it.
            float all = 0.001f, pale = 0.0f;
            int top = cell;
            for (int i = 0; i < cell * cell; ++i)
            {
                const float v = in[size_t(i / cell) * width + i % cell] / float(darkest);
                all += v;
                pale += v * (1.0f - v);
                top = v > 0.25f ? std::min(top, i / cell) : top;
            }
            g.outlineHeight[c] = 1.0f - float(top) / cell;
            const float bare = std::clamp((pale / all - 0.22f) / 0.12f, 0.0f, 1.0f);
            const float low = 0.16f + 0.06f * bare, span = 0.34f + 0.20f * bare, wave = (5.2f - 3.8f * bare) * cell / n;
            for (int i = 0; i < n * n; ++i)
            {
                const int x = i % n, y = i / n;
                const Leaves& l = leaves[size_t((y + c * 53) % n) * n + size_t((x + c * 37) % n)];
                const float up = std::clamp((0.80f - float(y) / n) / 0.25f, 0.0f, 1.0f);
                const float atX = (x + 0.5f) * cell / n - 0.5f + wave * up * l.x, atY = (y + 0.5f) * cell / n - 0.5f + wave * up * l.y;
                const int fromX = static_cast<int>(std::floor(atX)) - 1, fromY = static_cast<int>(std::floor(atY)) - 1;
                float wx[4], wy[4], sum = 0.0f;
                weights(atX - std::floor(atX), bare, wx);
                weights(atY - std::floor(atY), bare, wy);
                for (int k = 0; k < 16; ++k)
                {
                    // Nothing comes in from the outline beside.
                    sum += wx[k & 3] * wy[k >> 2] * in[size_t(std::clamp(fromY + (k >> 2), 0, cell - 1)) * width + std::clamp(fromX + (k & 3), 0, cell - 1)];
                }
                const float t = std::clamp((sum / darkest - low) / span, 0.0f, 1.0f);
                to[size_t(y) * wide + x] = static_cast<uint8_t>(0.5f + 255.0f * t * t * (3.0f - 2.0f * t) * (1.0f - up * (1.0f - bare) * (0.08f + 0.50f * l.gap)));
            }
        }
        size_t from = 0;
        for (uint32_t i = 1; i < kOutlineLevels; ++i)
        {
            const size_t w = wide >> (i - 1), h = high >> (i - 1), next = out.size();
            out.resize(next + w / 2 * (h / 2));
            for (size_t k = 0; k < w / 2 * (h / 2); ++k)
            {
                const uint8_t* p = out.data() + from + k / (w / 2) * 2 * w + k % (w / 2) * 2;
                out[next + k] = static_cast<uint8_t>((p[0] + p[1] + p[w] + p[w + 1] + 2) / 4);
            }
            from = next;
        }
        g.outline = std::move(out);
    }

    const float* jitter() { return g.jitter; }

    void snowLies(float cover)
    {
        g.lies = std::clamp(cover, 0.0f, 1.0f);
    }

    uint32_t onMap(uint32_t corners)
    {
        if (!corners || g.lies <= 0.0f)
        {
            return 0;
        }
        uint32_t all = 0;
        for (int at = 0; at < 32; at += 8)
        {
            all |= static_cast<uint32_t>(std::lround(g.lies * static_cast<float>((corners >> at) & 255))) << at;
        }
        return all;
    }

    float free() { return g.loose; }

    void steady(bool on)
    {
        if (g.steady != on)
        {
            g.steady = on;
            g.color = nullptr;      // its passes again
        }
    }

    bool steady() { return g.steady; }

    bool starved() { return g.starved; }

    void forget(nvrhi::ITexture* color)
    {
        if (color && g.color == color)
        {
            g.color = nullptr;
            g.steps.clear();
            g.framebuffers.clear();
        }
    }

    nvrhi::ITexture* moving() { return g.together ? g.moving.Get() : nullptr; }

    void reach(float most)
    {
        if ((most > 0.0f) != (g.most > 0.0f))
        {
            g.color = nullptr;      // its passes again
        }
        g.most = most;
    }

    nvrhi::ITexture* beyond() { return std::exchange(g.shines, false) ? g.beyond.Get() : nullptr; }

    void aside(float x, float y, float much)
    {
        g.aside[0] = x;
        g.aside[1] = y;
        g.aside[2] = much;
    }

    void sharpness(float amount, float ground)
    {
        g.sharpness = std::clamp(amount, 0.0f, 1.0f);
        g.groundSharpness = std::clamp(ground, 0.0f, 1.0f);
    }

    void bounce(float amount)
    {
        if ((amount > 0.0f) != (g.bounce > 0.0f))
        {
            g.color = nullptr;      // its passes again
        }
        g.bounce = std::max(amount, 0.0f);
    }

    void skyShade(float amount)
    {
        if ((amount > 0.0f) != (g.skyShade > 0.0f))
        {
            g.color = nullptr;      // its passes again
        }
        g.skyShade = std::clamp(amount, 0.0f, 1.0f);
    }

    void colours(float amount) { g.colours = std::clamp(amount, 0.0f, 1.0f); }
    void night(float amount) { g.night = std::clamp(amount, 0.0f, 1.0f); }

    void wind(const float (&v)[4]) { std::copy(std::begin(v), std::end(v), g.wind); }
    const float* wind() { return g.wind; }
    void shore(const float (&v)[3]) { std::copy(std::begin(v), std::end(v), g.shore); }
    const float* shore() { return g.shore; }
    bool wantsBehind() { return g.wet; }
    void behind(Context::Cmd* cmd, float x, float y, float reach, float art)
    {
        const auto box = [&](float left, float top, float right, float bottom) {
            const auto at = [](float v, uint32_t most) { return std::clamp(static_cast<int>(std::floor(v)), 0, static_cast<int>(most)); };
            return Box{at(x - reach - left, g.w), at(y - reach - top, g.h), at(x + reach + right + 1.0f, g.w), at(y + reach + bottom + 1.0f, g.h)};
        };
        // The snow on a pixel looks that far about, mostly upwards (luce.hlsl, imbiancaCosa and imbiancaTerra).
        const Box all = box(24.0f * art, 170.0f * art, 24.0f * art, 72.0f * art), own = box(0.0f, 0.0f, 0.0f, 0.0f);
        if (!g.color || own.right <= own.left || own.bottom <= own.top)
        {
            return;
        }
        const auto part = nvrhi::TextureSlice().setOrigin(all.left, all.top).setWidth(all.right - all.left).setHeight(all.bottom - all.top);
        cmd->copyTexture(g.N, part, g.relief, part);
        cmd->copyTexture(g.G, part, g.shape, part);
        const Box& b = g.behind;
        g.behind = b.right > b.left ? Box{std::min(b.left, own.left), std::min(b.top, own.top), std::max(b.right, own.right), std::max(b.bottom, own.bottom)} : own;
    }
    void openings(const float* v, uint32_t n)
    {
        g.openings = std::min(n, kOpenings);
        std::copy(v, v + 4 * g.openings, &g.varchi[0][0]);
    }

    nvrhi::IFramebuffer* framebuffer(nvrhi::ITexture* color, nvrhi::ITexture* depth)
    {
        nvrhi::FramebufferHandle& fb = g.framebuffers[depth];
        if (!fb)
        {
            nvrhi::FramebufferDesc desc;
            desc.addColorAttachment(color).addColorAttachment(g.relief).addColorAttachment(g.shape).addColorAttachment(g.fire);
            if (depth)
            {
                desc.setDepthAttachment(depth);
            }
            fb = Context::device()->createFramebuffer(desc);
        }
        return fb;
    }

    nvrhi::IFramebuffer* hidden(Context::Cmd* cmd)
    {
        if (!g.hides && g.hiddenTarget)
        {
            g.hides = true;
            cmd->clearTextureFloat(g.hidden, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        return g.hiddenTarget;
    }

    void addHidden(nvrhi::FramebufferInfo& info) { info.addColorFormat(kShape); }

    void shadesOn(bool on) { g.shadesOn = on; }

    void figureLight(const float (&parts)[4]) { std::copy(std::begin(parts), std::end(parts), g.figureLight); }

    nvrhi::IFramebuffer* shades(Context::Cmd* cmd)
    {
        if (!g.shadesOn || !g.shadesTarget)
        {
            return nullptr;
        }
        g.shaded = true;
        cmd->clearTextureFloat(g.shades, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        cmd->clearTextureFloat(g.tall, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        return g.shadesTarget;
    }

    void addShades(nvrhi::FramebufferInfo& info) { info.addColorFormat(kShades).addColorFormat(kTall); }

    bool falls(const View& view, float (&way)[2])
    {
        const Momento m = sky(view);
        float to[3];
        towards(m.azimut, m.pendenza, to);
        way[0] = to[0] / to[2];
        way[1] = to[1] / to[2];
        return m.sole.r + m.sole.g + m.sole.b > 0.001f;
    }

    void addTargets(nvrhi::FramebufferInfo& info)
    {
        info.addColorFormat(kRelief).addColorFormat(kShape).addColorFormat(kFire);
    }

    nvrhi::IShader* shader(Draw which)
    {
        return g.draws[static_cast<int>(which)];
    }

    bool expect()
    {
        if (!init())
        {
            return false;
        }
        if (g.color)
        {
            return true;    // it runs already
        }
        // prepare() itself says which there are and what they read, for a world of one block: its little textures go when the real ones come.
        const nvrhi::TextureHandle tiny = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(kBlock).setHeight(kBlock).setFormat(F::BGRA8_UNORM)
            .setIsRenderTarget(true).setDebugName("luce block").setInitialState(nvrhi::ResourceStates::RenderTarget).setKeepInitialState(true));
        if (!tiny)
        {
            return true;
        }
        const bool lighter = g.lighter;
        g.listing = true;
        for (const bool other : {false, true})
        {
            g.lighter = lighter != other;
            prepare(tiny, {0, 0, kBlock, kBlock}, {kBlock, kBlock, 1.0f});
        }
        prepare(tiny, {0, 0, kBlock / 2, kBlock / 2}, {kBlock, kBlock, 0.5f});
        g.listing = false;
        g.lighter = lighter;
        return true;
    }

    nvrhi::ITexture* apply(Context::Cmd* cmd, nvrhi::ITexture* color, const View& view, bool fire)
    {
        if (g.color != color || g.steps.empty())
        {
            return color;
        }
        Ora o = constants(view, fire);
        prints(o, view);
        crowns(o, view);
        roofs(o, view);
        const Clouds smoke = puffs(view);
        o.quanti[3] = g.openings | (g.behind.right > g.behind.left && (o.manto > 0.0f || o.bagnato > 0.0f) ? 256u : 0u) | (g.hides ? 512u : 0u);
        std::copy(&g.varchi[0][0], &g.varchi[0][0] + 4 * g.openings, &o.varchi[0][0]);
        o.volta[0] = g.lighter ? 0.0f : g.skyShade;
        if (g.shaded)
        {
            // The sun isn't a point: what is higher up, and farther along the ray, has a softer shadow. Less than those of houses and trees (OmbraSole), or an arm and a
            // blade would be gone; the last, straight down, is the shade of what stands close.
            static constexpr float kHigh[3] = {10.0f, 32.0f, 80.0f};
            for (int i = 0; i < 3; i++)
            {
                o.sagome[i] = std::clamp(0.42f * o.apertura * kHigh[i] / std::max(o.verso[2], 0.2f) * 0.5f * view.art, 0.5f + 0.08f * static_cast<float>(i), 9.0f);
            }
            o.sagome[3] = std::clamp(2.2f * view.art, 0.8f, 9.0f);
        }
        std::copy(std::begin(g.figureLight), std::end(g.figureLight), o.addosso);
        std::copy(std::begin(g.aside), std::end(g.aside), o.avanzo);
        std::fill(std::begin(g.aside), std::end(g.aside), 0.0f);
        o.varia[1] = g.sharpness;
        o.dettaglio[0] = g.groundSharpness;
        o.dettaglio[2] = g.colours;
        o.varia[2] = g.most;
        g.shines = g.beyond && !g.look;
        g.together = g.steady;
        {
            // The view only moves and zooms over the flat world: where each pixel's place was in the last picture is known exactly.
            State::Before& b = g.before;
            const float passed = view.seconds >= b.seconds ? view.seconds - b.seconds : 1.0f;
            bool whole = false;
            const float pixel = g.shown.pixel;
            if (b.known && view.placed && view.dungeon == b.dungeon && passed < 0.25f)
            {
                double x = (view.cornerX - b.x) * b.art / pixel, y = (view.cornerY - b.y) * b.art / pixel;
                whole = b.art == view.art && std::abs(x - std::round(x)) < 0.002 && std::abs(y - std::round(y)) < 0.002;
                if (whole)
                {
                    x = std::round(x);
                    y = std::round(y);
                }
                o.prima[0] = static_cast<float>(b.art / view.art);
                o.prima[1] = static_cast<float>(x);
                o.prima[2] = static_cast<float>(y);
                // What is no longer there fades in some seven hundredths of a second, so that a leaf the wind moves from one pixel to the next never makes
                // it jump. While the zoom changes, at once: read between the pixels, the old picture is a little softer every time.
                o.prima[3] = whole ? 1.0f - std::exp(-std::clamp(passed, 0.001f, 0.1f) / 0.07f) : 1.0f;
            }
            constexpr float kNarrow = 0.47f;        // of a pixel shown
            // A pixel shown that is one texel, at the closest zoom, as begin() has it for a world of full size.
            o.dettaglio[1] = pixel < 1.0f ? 1.0f - std::clamp((2.0f * pixel / std::max(view.art, 0.01f) - 1.0f) * 5.0f, 0.0f, 1.0f) : 0.0f;
            o.unione[0] = g.jitter[0];
            o.unione[1] = g.jitter[1];
            o.unione[2] = 0.5f / (kNarrow * kNarrow);
            // Four tenths of a second of frames: the newest one shows by its share, and as the places come round every eighth frame an edge that had an
            // eighth of it, or a tenth, trembled. No more than one of each place when they have to be brought over by parts of a pixel (a zoom), which
            // softens them a little every time.
            o.unione[3] = 1.0f / (whole ? std::clamp(0.4f / std::clamp(passed, 0.001f, 0.1f), 16.0f, 48.0f) : 8.0f);
            if (pixel < 1.0f)
            {
                // All the places the frames look in, several times over, or half of them when they are brought over by parts of a pixel. A card that needs
                // the world drawn smaller shows few frames a second: with two seconds of them (up to 0.9.8) that were some fifty, and everything that
                // stood still quivered twice as much as at sixty.
                const float all = static_cast<float>(places(pixel));
                o.unione[3] = 1.0f / (whole ? std::clamp(5.3f / std::clamp(passed, 0.001f, 0.1f), all, 137.0f) : std::max(0.5f * all, 8.0f));
            }
            o.uscita[0] = static_cast<float>(g.shown.width);
            o.uscita[1] = static_cast<float>(g.shown.height);
            o.uscita[2] = pixel;
            o.uscita[3] = (o.dettaglio[1] + (1.0f - o.dettaglio[1]) * 3.14159265f / o.unione[2]) * pixel * pixel;
            o.varia[0] = 5.588238f * static_cast<float>(g.frame % 64);
            o.figura[0] = g.jitter[0];
            o.figura[1] = g.jitter[1];
            o.figura[2] = g.steady && Figures::on() ? 0.5f / (0.34f * 0.34f) : 0.0f;
            o.figura[3] = 1.0f / 8.0f;
            // The squares of the light that bounces keep their places in the world.
            const auto begins = [](float at, float every) { return -(std::floor(at) - every * std::floor(std::floor(at) / every)); };
            o.griglia[0] = begins(view.originX, float(kBounce));
            o.griglia[1] = begins(view.originY, float(kBounce / 2));
            o.griglia[2] = b.squares[0];
            o.griglia[3] = b.squares[1];
            o.varia[3] = o.prima[3] > 0.0f ? g.bounce : 0.0f;
            b = {view.placed, view.dungeon, view.cornerX, view.cornerY, view.art, {o.griglia[0], o.griglia[1]}, view.seconds};
        }
        const Box& in = g.picture;
        const Box world = drawn(in, view.art, g.shown.pixel);
        cmd->writeBuffer(g.constants, &o, sizeof(o));
        if (!g.lampsCleared)
        {
            g.lampsCleared = true;
            cmd->clearTextureFloat(g.lampShadows, nvrhi::AllSubresources, nvrhi::Color(1.0f));
            cmd->clearTextureFloat(g.lamps, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        if (g.rootsDrawn)
        {
            g.rootsDrawn = false;
            cmd->clearTextureFloat(g.rootMap, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        g.wet = o.manto > 0.0f || o.bagnato > 0.0f;
        const bool sun = o.sole[0] + o.sole[1] + o.sole[2] > 0.001f;
        const bool dry = !(o.pioggia > 0.0f || o.bagnato > 0.0f || o.neviga > 0.0f || o.manto > 0.0f || o.innevato > 0.0f);
        const Sky sky = !dry ? Sky::Any : view.dungeon ? Sky::Dungeon : o.lampade > 0.0f || o.vetro > 0.0f ? Sky::Dry : Sky::DryDay;
        const uint32_t timer = g.timer;
        if (g.measure && !g.timers[timer])
        {
            g.timers[timer] = Context::device()->createTimerQuery();
        }
        const bool timed = g.measure && g.timers[timer] && !g.timerBusy[timer];
        if (timed)
        {
            cmd->beginTimerQuery(g.timers[timer]);
        }
        const bool found = (o.lampade > 0 && o.nLamp) || (o.vetro > 0 && o.quanti[2]);        // what Posa looks for in the picture
        // The dispatches of a level wait for one another; then they go together.
        const auto go = [&](const Step& s, nvrhi::IComputePipeline* pipeline, const Passo& p, int x, int y, nvrhi::ITexture* after = nullptr) {
            g.side.push_back({pipeline, s.set, p, uint32_t(x), uint32_t(y), after, s.name});
        };
        const auto level = [&] {
            const bool several = g.side.size() > 1;
            if (several)
            {
                g.sides.clear();
                for (const State::Go& a : g.side)
                {
                    if (g.sides.empty() || g.sides.back() != a.set)
                    {
                        g.sides.push_back(a.set);
                    }
                }
                cmd->together(g.sides.data(), uint32_t(g.sides.size()));
            }
            for (const State::Go& a : g.side)
            {
                cmd->mark(a.name);
                cmd->dispatch(a.pipeline, a.set, &a.passo, sizeof(a.passo), a.x, a.y, 1, a.after);
                cmd->mark(nullptr);
            }
            if (several)
            {
                cmd->together(nullptr, 0);
            }
            g.side.clear();
        };
        const auto run = [&](const Step& s) {
            switch (s.when)
            {
            case When::Fire:
                if (!fire)
                {
                    return;
                }
                break;
            case When::Sun:
                if (!sun)
                {
                    return;
                }
                break;
            case When::AnyLamp:
                if (!found)
                {
                    return;
                }
                break;
            case When::CopyLamps:
                if (found)
                {
                    cmd->copyTexture(g.lampsBefore, nvrhi::TextureSlice(), g.lamps, nvrhi::TextureSlice());
                }
                return;
            case When::CopyHeros:
            {
                State::Heros& h = g.hero;
                if (o.lampade <= 0 || !o.nLamp || view.lamp[0].phase != Lamp::Still)
                {
                    h.known = false;
                    return;
                }
                const float passed = view.seconds - h.seconds;
                const bool follows = h.known && h.dungeon == view.dungeon && h.art == view.art && passed > 0.0f && passed < 0.3f;
                for (int i = 0; i < 2; ++i)
                {
                    h.shift[i] = follows ? std::round((o.mondo[i] - h.corner[i]) * 0.5f) : 0.0f;
                    h.corner[i] = o.mondo[i];
                }
                h.comes = follows ? 1.0f - std::exp(-passed / 0.25f) : 1.0f;
                h.known = true;
                h.dungeon = view.dungeon;
                h.art = view.art;
                h.seconds = view.seconds;
                if (follows)
                {
                    cmd->copyTexture(g.herosBefore, nvrhi::TextureSlice(), g.heros, nvrhi::TextureSlice());
                }
                else
                {
                    cmd->clearTextureFloat(g.herosBefore, nvrhi::AllSubresources, nvrhi::Color(-1.0f));
                }
                cmd->clearTextureFloat(g.heros, nvrhi::AllSubresources, nvrhi::Color(-1.0f));
                return;
            }
            case When::Fireflies:
                if (o.lucciole <= 0.01f && o.farfalle <= 0.01f && !smoke.dust)
                {
                    return;
                }
                break;
            case When::Firefly:
                if (o.lucciole > 0.01f)
                {
                    // One in every cell of the world the picture shows (luce.hlsl's CELLA, at 2x), and one around it: they stray that far.
                    const float unit = std::max(view.art * 0.5f, 0.1f);
                    const Passo none;
                    go(s, s.pipeline, none, int((in.right - in.left) / (286.0f * unit)) + 4, int((in.bottom - in.top) / (143.0f * unit)) + 4);
                }
                return;
            case When::Butterfly:
                if (o.farfalle > 0.01f)
                {
                    const float unit = std::max(view.art * 0.5f, 0.1f);     // luce.hlsl's PRATO
                    const Passo none;
                    go(s, s.pipeline, none, int((in.right - in.left) / (560.0f * unit)) + 4, int((in.bottom - in.top) / (280.0f * unit)) + 4);
                }
                return;
            case When::CopySmoke:
                if (smoke.count)
                {
                    const auto part = nvrhi::TextureSlice().setOrigin(smoke.all.left, smoke.all.top).setWidth(smoke.all.right - smoke.all.left)
                        .setHeight(smoke.all.bottom - smoke.all.top);
                    cmd->copyTexture(g.sceneCopy, part, g.scene, part);
                }
                return;
            case When::Smoke:
                // Each cloud where it can be; where two of them meet both draw the same.
                for (uint32_t i = 0; i < smoke.count; i++)
                {
                    const Box& b = smoke.box[i];
                    if (b.right > b.left && b.bottom > b.top)
                    {
                        Passo p;
                        p.rett[0] = b.left;
                        p.rett[1] = b.top;
                        p.rett[2] = smoke.first;
                        p.rett[3] = smoke.count;
                        go(s, s.pipeline, p, (b.right - b.left + 7) / 8, (b.bottom - b.top + 7) / 8);
                    }
                }
                return;
            case When::CopyScene:
                if (o.lucciole > 0.01f || o.farfalle > 0.01f)
                {
                    cmd->copyTexture(g.sceneCopy, nvrhi::TextureSlice(), g.scene, nvrhi::TextureSlice());
                }
                return;
            case When::Lamps:
                for (uint32_t i = 0; o.lampade > 0 && i < std::min(o.nLamp, casters()); i++)
                {
                    // Only where it can shine, at half size.
                    const float* q = o.lamp[i];
                    const auto at = [](float v, int least, int most) { return std::clamp(int(std::floor(v * 0.5f)), least / 2 - 2, (most + 1) / 2 + 2); };
                    const int x0 = at(q[0] - q[3], in.left, in.right), x1 = at(q[0] + q[3] + 2, in.left, in.right);
                    const int y0 = at(q[1] - q[2] - 1.2f * q[3], in.top, in.bottom), y1 = at(q[1] + 0.7f * q[3] + 2 + 74.0f * view.art, in.top, in.bottom);      // Posa's
                    if (x1 > x0 && y1 > y0)
                    {
                        Passo p;
                        p.rett[0] = x0;
                        p.rett[1] = y0;
                        p.rett[2] = i;
                        p.par[0] = view.lamp[i].casts;
                        if (i == 0 && view.lamp[0].phase == Lamp::Still)
                        {
                            p.par[1] = g.hero.shift[0];
                            p.par[2] = g.hero.shift[1];
                            p.par[3] = g.hero.comes;
                        }
                        go(s, s.pipeline, p, (x1 - x0 + 7) / 8, (y1 - y0 + 7) / 8);
                    }
                }
                return;
            case When::Roots:
            {
                // Where the roots of two trees meet, those of the one drawn later win, in every frame.
                std::array<int, 4> together[kRoots];
                size_t count = 0;
                for (uint32_t i = 0; i < std::min(view.roots, kRoots); i++)
                {
                    const Root& r = view.root[i];
                    const auto across = [&](float x) { return std::clamp(int(std::floor(x)) + in.left, world.left, world.right); };
                    const auto down = [&](float y) { return std::clamp(int(std::floor(y)) + in.top, world.top, world.bottom); };
                    const int x0 = across(r.x - r.halfWidth), x1 = across(r.x + r.halfWidth + 1.0f), y0 = down(r.row - 2.0f), y1 = down(r.row + r.depth + 1.0f);
                    if (x1 > x0 && y1 > y0)
                    {
                        Passo p;
                        p.rett[0] = x0;
                        p.rett[1] = y0;
                        p.rett[2] = i;
                        const bool meets = std::any_of(together, together + count, [&](const std::array<int, 4>& o) {
                            return x0 < o[2] && o[0] < x1 && y0 < o[3] && o[1] < y1;
                        });
                        count = meets ? 0 : count;
                        together[count++] = {x0, y0, x1, y1};
                        go(s, s.pipeline, p, (x1 - x0 + 7) / 8, (y1 - y0 + 7) / 8, meets ? g.rootMap.Get() : nullptr);
                        g.rootsDrawn = true;
                    }
                }
                return;
            }
            case When::Hides:
                if (!g.hides)
                {
                    return;
                }
                break;
            case When::Shades:
                if (!g.shaded)
                {
                    return;
                }
                break;
            case When::Worn:
                if (!g.shaded || std::all_of(std::begin(g.figureLight), std::end(g.figureLight), [](float much) { return much <= 0.0f; }))
                {
                    return;
                }
                break;
            case When::Behind:
                if (o.quanti[3] & 256u)
                {
                    const Box& b = g.behind;
                    const int rett[4] = {std::max(b.left, in.left), std::max(b.top, in.top), std::min(b.right, in.right), std::min(b.bottom, in.bottom)};
                    if (rett[2] > rett[0] && rett[3] > rett[1])
                    {
                        Passo p;
                        std::copy(rett, rett + 4, p.rett);
                        go(s, s.pipeline, p, (rett[2] - rett[0] + 7) / 8, (rett[3] - rett[1] + 7) / 8);
                    }
                }
                return;
            case When::Opens:
            {
                // An eighth of the picture, no farther than that light is looked at.
                float a[4] = {1e9f, 1e9f, -1e9f, -1e9f};
                for (uint32_t i = 0; i < g.openings; i++)
                {
                    const float* v = o.varchi[i];
                    const float round = 1.05f * v[2];
                    a[0] = std::min(a[0], v[0] - round);
                    a[1] = std::min(a[1], v[1] - round);
                    a[2] = std::max(a[2], v[0] + round);
                    a[3] = std::max(a[3], v[1] + round);
                }
                const auto at = [](float x, int from, int most) { return std::clamp(static_cast<int>(std::floor((x - static_cast<float>(from)) / 8.0f)), 0, most); };
                const int across = (in.right - in.left + 7) / 8, down = (in.bottom - in.top + 7) / 8;
                const int x0 = at(a[0], in.left, across), y0 = at(a[1], in.top, down), x1 = at(a[2] + 8.0f, in.left, across), y1 = at(a[3] + 8.0f, in.top, down);
                if (x1 > x0 && y1 > y0)
                {
                    Passo p = s.passo;
                    p.par[2] = s.byArt ? std::max(p.par[2] * view.art * 0.5f, 0.4f) : p.par[2];
                    for (int side = 0; side < (s.byArt ? 2 : 1); side++)
                    {
                        const int rett[4] = {x0 + side * across, y0, x1 + side * across, y1};
                        std::copy(rett, rett + 4, p.rett);
                        go(s, s.pipeline, p, (x1 - x0 + 7) / 8, (y1 - y0 + 7) / 8);
                    }
                }
                return;
            }
            case When::Even:
            case When::Odd:
                if ((s.when == When::Odd) != (g.turn == 1))
                {
                    return;
                }
                break;
            case When::Look:
                if (!g.look)
                {
                    return;
                }
                break;
            default:
                break;
            }
            Passo p = s.passo;
            if (s.when == When::Look)
            {
                p.par[0] = static_cast<float>(g.look);
            }
            if (s.byArt)
            {
                p.par[2] = std::max(p.par[2] * view.art * 0.5f, 0.4f);
            }
            if (s.area.zone == Zone::Own)
            {
                go(s, s.pipeline, p, 1, 1);
                return;
            }
            const Box b = place(s.area, in, world);
            const int rett[4] = {b.left, b.top, b.right, b.bottom};
            std::copy(rett, rett + 4, p.rett);
            go(s, s.pass->pipeline[int(sky)], p, (b.right - b.left + 7) / 8, (b.bottom - b.top + 7) / 8);
        };
        for (int again = g.profile ? 1 : 0; again < std::max(Config::debug.slow, 1); ++again)
        {
            for (size_t i = 0; i < g.steps.size(); i++)
            {
                run(g.steps[i]);
                if (i + 1 == g.steps.size() || g.steps[i + 1].level != g.steps[i].level)
                {
                    level();
                }
            }
        }
        // To time them, one at a time.
        for (size_t i = 0; g.profile && i < g.steps.size(); i++)
        {
            Step& s = g.steps[i];
            if (s.busy)
            {
                run(s);
                level();
                continue;
            }
            if (!s.timer)
            {
                s.timer = Context::device()->createTimerQuery();
            }
            cmd->beginTimerQuery(s.timer);
            run(s);
            level();
            cmd->endTimerQuery(s.timer);
            s.busy = true;
        }
        g.turn ^= g.steady ? 1 : 0;
        if (timed)
        {
            cmd->endTimerQuery(g.timers[timer]);
            g.timerBusy[timer] = true;
            g.timerSerial[timer] = Context::recordingSerial();
            g.timer = (timer + 1) % std::size(g.timers);
        }
        return g.out;
    }

    bool root(Root& out, const float trunk[9], float x, float y, float unit, float row)
    {
        const float cut = y + trunk[1] * unit, gap = row - cut, width = trunk[2] * unit;
        if (width <= 0.0f || gap <= 10.0f * unit)
        {
            return false;
        }
        out.x = x + trunk[0] * unit;
        out.row = cut;
        out.halfWidth = 1.15f * width;
        out.depth = std::max(2.6f * gap, 0.75f * width);
        out.ground = std::max(row, cut);
        out.halfTrunk = std::max(0.5f * width, 1.0f);
        std::copy(trunk + 3, trunk + 9, out.left);      // left, middle, right
        return true;
    }

    std::vector<uint16_t> clouds(int n) { return noise(n); }

    void look(int what) { g.look = what; }

    void lighter(bool on)
    {
        if (g.lighter != on)
        {
            g.lighter = on;
            g.color = nullptr;      // its passes again
        }
    }

    bool lighter() { return g.lighter; }

    void measure(bool on)
    {
        g.measure = on;
    }

    void profile(bool on) { g.profile = on; }

    std::vector<std::pair<std::string, float>> profiled()
    {
        std::vector<std::pair<std::string, float>> all;
        nvrhi::IDevice* dev = Context::device();
        for (Step& s : g.steps)
        {
            if (dev && s.busy && dev->pollTimerQuery(s.timer))
            {
                s.sum += dev->getTimerQueryTime(s.timer) * 1000.0;
                ++s.times;
                dev->resetTimerQuery(s.timer);
                s.busy = false;
            }
            all.emplace_back(s.name, s.times ? static_cast<float>(s.sum / s.times) : 0.0f);
        }
        return all;
    }

    float milliseconds()
    {
        nvrhi::IDevice* dev = Context::device();
        for (size_t i = 0; i < std::size(g.timers); ++i)
        {
            if (dev && g.timerBusy[i] && Context::serialDone(g.timerSerial[i]) && dev->pollTimerQuery(g.timers[i]))
            {
                g.ms = dev->getTimerQueryTime(g.timers[i]) * 1000.0f;
                dev->resetTimerQuery(g.timers[i]);
                g.timerBusy[i] = false;
            }
        }
        return g.ms;
    }
}
