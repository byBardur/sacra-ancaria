// Ancaria's start menu on the NVRHI backend (titolo.h): reads the page's pictures, moves what lives in it (moon, seal, drops,
// leaves, embers, fireflies) and runs the two compute passes of shaders/titolo.hlsl.
#include "ddrawrhi/titolo.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace DDrawRhi::Titolo
{
    namespace
    {
        using F = nvrhi::Format;

        // titolo.hlsl's constants.
        struct Pagina
        {
            uint32_t dim[2];
            float scala, tempo;
            float origine[2], topo[2];
            float luna, battito, apre, conTopo;
            float libero[2], largo, livello;
            float vento, acceso, lampo, riflessi;
            float tocco[8][4];
            float goccia[4][4];
            float foglia[6][4];
            float brace[18][4];
            float lucciola[6][4];
            float voce[8][4];
        };
        static_assert(sizeof(Pagina) % 16 == 0);
        struct Passo
        {
            uint32_t rett[4] = {};
            float par[4] = {};
        };

        enum Picture { Quadro, Mappe, Normali, Fondo, Altre, Lettere, Pictures };
        const std::vector<std::string> kNames = {"quadro", "mappe", "normali", "fondo", "altre", "lettere"};

        constexpr int kNoise = 512;
        constexpr uint32_t kWaveW = 1024, kWaveH = 256;
        constexpr float kMoonX = 52.0f, kMoonY = 93.0f, kSealR = 188.0f;
        // titolo.hlsl's plane of the pond: the eye's height, the row at distance 0, the focal length, the waves' cells and the first one.
        constexpr float kHorizon = 345.0f, kNear = 768.0f, kFocal = 1000.0f, kCell = 3.0f, kFirst = -240.0f;

        struct Leaf { float x = 0, y = 0, angle = 0, spin = 0, phase = 0, fall = 0, land = 0, sway = 0, age = -1, floating = -1; };
        struct Drip { float x = 0, from = 0, land = 0, age = -1; };
        struct Ember { float x = 0, y = 0, vx = 0, vy = 0, size = 0, life = 0, age = -1; };

        struct State
        {
            int ready = 0;                  // 0 not tried, 1 ready, -1 unavailable
            std::shared_ptr<Anc::Reading> reading;
            uint32_t skipFor = 0;           // the target's height the painting's level was chosen for
            nvrhi::TextureHandle pictures[Pictures], noise, waves[2], out, screen, veiled, halo[2];
            float units = 0.0f;
            uint32_t paintingHeight = 0;
            std::vector<uint16_t> clouds;   // the noise, for the moon
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle clamp, wrap;
            nvrhi::BindingLayoutHandle waveLayout, sceneLayout, haloLayout, veilLayout;
            nvrhi::ComputePipelineHandle wavePipeline, scenePipeline, haloPipelines[2], veilPipeline;
            nvrhi::BindingSetHandle waveSets[2], sceneSets[2], haloSets[2], veilSet;
            int wave = 0;                   // waves[wave] holds the water now
            bool wavesCleared = false;
            uint32_t idle = 0;

            double time = 0.0, opened = 0.0, still = 0.0;
            bool shown = false;             // the opening has been seen
            double due = 0.0;               // of the waves' steps
            float moon = 1.0f, lantern = 0.0f, lastX = -1e6f, lastY = 0.0f;
            bool pressed = false;
            std::mt19937 dice{20261222};
            std::vector<std::array<float, 4>> touches;
            std::vector<Entry> entries;     // what the game drew this frame
            float glow[8] = {}, glowTop[8] = {};    // each one's, and where it stood
            float step = 0.0f;              // the last frame's seconds
            Pagina last = {};
            Leaf leaves[6];
            Drip drips[3];
            Ember embers[18];
            float nextLeaf = 4.0f, nextDrip = 1.5f, nextEmber = 0.0f;
            bool burst = false;

            bool measure = false;
            nvrhi::TimerQueryHandle timers[4];
            bool timerBusy[4] = {};
            uint32_t timer = 0;
            float ms = 0.0f;
        };
        State g;

        std::wstring path() { return Anc::path(L"home.anc", L"ANCARIA_HOME"); }

        float random(float from, float to) { return std::uniform_real_distribution<float>(from, to)(g.dice); }
        float smooth(float a, float b, float x)
        {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        nvrhi::ComputePipelineHandle pipeline(const char* entry, const void* dxil, size_t dxilSize, const void* spirv, size_t spirvSize,
            nvrhi::IBindingLayout* layout)
        {
            const nvrhi::ShaderHandle cs = Rhi::createShader(nvrhi::ShaderType::Compute, entry, dxil, dxilSize, spirv, spirvSize);
            return cs && layout ? Pipelines::get(nvrhi::ComputePipelineDesc().setComputeShader(cs).addBindingLayout(layout)) : nullptr;
        }

        bool init()
        {
            if (g.ready)
            {
                return g.ready > 0;
            }
            g.ready = -1;
            nvrhi::IDevice* dev = Context::device();
            if (!dev || dev->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            {
                LOG("Start page: needs Direct3D 12; the game's own stays");
                return false;
            }
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Pagina), "start page", 16));
            g.clamp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.wrap = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));
            using L = nvrhi::BindingLayoutItem;
            nvrhi::BindingLayoutDesc wave, scene, halo, veil;
            wave.visibility = scene.visibility = halo.visibility = veil.visibility = nvrhi::ShaderType::Compute;
            halo.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Passo)), L::Sampler(0), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_SRV(8), L::Texture_UAV(2)};
            veil.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Passo)), L::Sampler(0), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_SRV(8), L::Texture_UAV(1)};
            wave.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Passo)), L::Texture_SRV(5), L::Texture_UAV(0)};
            scene.bindings = {L::VolatileConstantBuffer(0), L::Sampler(0), L::Sampler(1), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_SRV(2),
                L::Texture_SRV(3), L::Texture_SRV(4), L::Texture_SRV(5), L::Texture_SRV(6), L::Texture_SRV(7),
                L::Texture_UAV(1), L::PushConstants(1, sizeof(Passo))};
            g.waveLayout = dev->createBindingLayout(wave);
            g.sceneLayout = dev->createBindingLayout(scene);
            g.haloLayout = dev->createBindingLayout(halo);
            g.veilLayout = dev->createBindingLayout(veil);
            g.wavePipeline = pipeline("TitoloOnde", kTitoloOndeDxil, sizeof(kTitoloOndeDxil), kTitoloOndeSpirv, sizeof(kTitoloOndeSpirv), g.waveLayout);
            g.scenePipeline = pipeline("TitoloScena", kTitoloScenaDxil, sizeof(kTitoloScenaDxil), kTitoloScenaSpirv, sizeof(kTitoloScenaSpirv), g.sceneLayout);
            g.haloPipelines[0] = pipeline("TitoloAloneX", kTitoloAloneXDxil, sizeof(kTitoloAloneXDxil), kTitoloAloneXSpirv, sizeof(kTitoloAloneXSpirv), g.haloLayout);
            g.haloPipelines[1] = pipeline("TitoloAloneY", kTitoloAloneYDxil, sizeof(kTitoloAloneYDxil), kTitoloAloneYSpirv, sizeof(kTitoloAloneYSpirv), g.haloLayout);
            g.veilPipeline = pipeline("TitoloVoci", kTitoloVociDxil, sizeof(kTitoloVociDxil), kTitoloVociSpirv, sizeof(kTitoloVociSpirv), g.veilLayout);
            if (!g.constants || !g.clamp || !g.wrap || !g.wavePipeline || !g.scenePipeline || !g.haloPipelines[0] || !g.haloPipelines[1] || !g.veilPipeline)
            {
                LOG("Start page: its shaders could not be created");
                return false;
            }
            g.clouds = Luce::clouds(kNoise);
            g.ready = 1;
            return true;
        }

        void releaseEntries()
        {
            g.screen = g.veiled = g.halo[0] = g.halo[1] = nullptr;
            g.haloSets[0] = g.haloSets[1] = g.veilSet = nullptr;
        }

        void release()
        {
            for (nvrhi::TextureHandle& t : g.pictures)
            {
                t = nullptr;
            }
            g.noise = g.waves[0] = g.waves[1] = g.out = nullptr;
            releaseEntries();
            for (int i = 0; i < 2; ++i)
            {
                g.waveSets[i] = g.sceneSets[i] = nullptr;
            }
            g.reading.reset();
        }

        void startReading(uint32_t height)
        {
            if (!g.reading && !g.pictures[Quadro])
            {
                g.reading = Anc::read("Start page", path(), kNames, height);     // of the painting only what a screen of this height can show
            }
        }

        // The pictures read become textures; false until they are.
        bool load(Context::Cmd* cmd, uint32_t height)
        {
            if (g.pictures[Quadro])
            {
                return true;
            }
            startReading(height);
            if (g.reading->state != 1)
            {
                if (g.reading->state < 0)
                {
                    g.ready = -1;
                }
                return false;
            }
            nvrhi::IDevice* dev = Context::device();
            const auto ask = [&](nvrhi::TextureDesc d, const char* name) {
                return dev->createTexture(d.setDebugName(name).setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            };
            size_t bytes = 0;
            bool ok = true;
            for (int i = Pictures - 1; i >= 0; --i)
            {
                bytes += g.reading->pictures[i].data.size();
                g.pictures[i] = Anc::upload(cmd, g.reading->pictures[i], kNames[i]);
                ok = ok && g.pictures[i];
            }
            g.units = g.reading->units;
            g.noise = ask(nvrhi::TextureDesc().setWidth(kNoise).setHeight(kNoise).setFormat(F::R16_UNORM), "start page noise");
            for (nvrhi::TextureHandle& w : g.waves)
            {
                w = ask(nvrhi::TextureDesc().setWidth(kWaveW).setHeight(kWaveH).setFormat(F::RG32_FLOAT).setIsUAV(true), "start page waves");
                ok = ok && w;
            }
            if (!ok || !g.noise)
            {
                LOG("Start page: its textures could not be created");
                release();
                g.ready = -1;
                return false;
            }
            cmd->writeTexture(g.noise, 0, 0, g.clouds.data(), kNoise * sizeof(uint16_t));
            g.paintingHeight = g.pictures[Quadro]->getDesc().height;
            g.wavesCleared = false;
            LOG("Start page: {}x{} painting, {} MB of pictures", g.pictures[Quadro]->getDesc().width, g.paintingHeight, bytes >> 20);
            return true;
        }

        bool target(uint32_t width, uint32_t height)
        {
            if (g.out && g.out->getDesc().width == width && g.out->getDesc().height == height)
            {
                return true;
            }
            nvrhi::IDevice* dev = Context::device();
            releaseEntries();
            g.out = dev->createTexture(nvrhi::TextureDesc().setWidth(width).setHeight(height).setFormat(F::RGBA8_UNORM).setIsUAV(true)
                .setDebugName("start page").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            using B = nvrhi::BindingSetItem;
            bool ok = g.out != nullptr;
            for (int i = 0; ok && i < 2; ++i)
            {
                nvrhi::BindingSetDesc wave, scene;
                wave.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Passo)), B::Texture_SRV(5, g.waves[i]), B::Texture_UAV(0, g.waves[1 - i])};
                scene.bindings = {B::ConstantBuffer(0, g.constants), B::Sampler(0, g.clamp), B::Sampler(1, g.wrap), B::Texture_SRV(0, g.pictures[Quadro]),
                    B::Texture_SRV(1, g.pictures[Mappe]), B::Texture_SRV(2, g.pictures[Normali]), B::Texture_SRV(3, g.pictures[Fondo]), B::Texture_SRV(4, g.noise),
                    B::Texture_SRV(5, g.waves[i]), B::Texture_SRV(6, g.pictures[Altre]), B::Texture_SRV(7, g.pictures[Lettere]), B::Texture_UAV(1, g.out), B::PushConstants(1, sizeof(Passo))};
                g.waveSets[i] = dev->createBindingSet(wave, g.waveLayout);
                g.sceneSets[i] = dev->createBindingSet(scene, g.sceneLayout);
                ok = g.waveSets[i] && g.sceneSets[i];
            }
            if (!ok)
            {
                LOG("Start page: no {}x{} picture", width, height);
                g.out = nullptr;
            }
            return ok;
        }

        // The shader's rumore(), for the moon.
        float noiseAt(float u, float v)
        {
            const float x = (u - std::floor(u)) * kNoise - 0.5f, y = (v - std::floor(v)) * kNoise - 0.5f;
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
            const float fx = x - ix, fy = y - iy;
            const auto at = [&](int i, int j) { return g.clouds[size_t((j + kNoise) % kNoise) * kNoise + (i + kNoise) % kNoise] / 65535.0f; };
            return (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) + (at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy;
        }
        // titolo.hlsl's nuvola().
        float cloud(float x, float y, float t)
        {
            const float u = x / 900 - t * 0.0050f, v = y / 420 + 0.13f;
            return smooth(0.50f, 0.80f, 0.65f * noiseAt(u, v) + 0.35f * noiseAt(u * 2.3f - t * 0.0035f, v * 2.3f + 0.37f));
        }

        // Rings on the pond where something meets it: at (x, y) of the page.
        void touch(float x, float y, float radius, float strength)
        {
            const float s = (kNear - kHorizon) / std::max(y - kHorizon, 24.0f);
            if (g.touches.size() < 8)
            {
                g.touches.push_back({(x - 512.0f) * s / kCell + kWaveW / 2, (kFocal * (s - 1) - kFirst) / kCell, radius, strength});
            }
        }

        // Everything that moves, `dt` seconds on.
        void live(float dt, const View& v)
        {
            g.time += dt;
            g.opened += dt;
            const float t = static_cast<float>(g.time), open = static_cast<float>(g.opened);

            float covered = 0.0f;
            for (const auto& [x, y] : {std::pair{0.0f, 0.0f}, {-38.0f, 0.0f}, {38.0f, 0.0f}, {0.0f, -38.0f}, {0.0f, 38.0f}})
            {
                covered += cloud(kMoonX + x, kMoonY + y, t) / 5;
            }
            g.moon += (1.0f - 0.68f * covered - g.moon) * std::min(1.0f, dt * 2.0f);

            // The mouse carries a small light; the picture itself stands still.
            const bool moved = std::abs(v.mouseX - g.lastX) + std::abs(v.mouseY - g.lastY) > 0.5f;
            g.still = moved ? 0.0 : g.still + dt;
            g.lantern += ((g.still < 5.0 ? 0.34f : 0.15f) - g.lantern) * std::min(1.0f, dt * 1.5f);

            // The mouse in the water.
            if (g.lastX > -1e5f && v.mouseY > 662.0f)
            {
                const float speed = std::hypot(v.mouseX - g.lastX, v.mouseY - g.lastY) / std::max(dt, 0.001f);
                if (speed > 40.0f)
                {
                    touch(v.mouseX, v.mouseY, 3.0f, -0.16f * std::min(speed / 700.0f, 1.0f));
                }
                if (v.pressed && !g.pressed)
                {
                    touch(v.mouseX, v.mouseY, 3.5f, -1.0f);
                }
            }
            g.pressed = v.pressed;
            g.lastX = v.mouseX;
            g.lastY = v.mouseY;

            // Drops from the branches.
            g.nextDrip -= dt;
            for (Drip& d : g.drips)
            {
                if (d.age < 0)
                {
                    if (g.nextDrip <= 0)
                    {
                        g.nextDrip = random(0.9f, 3.4f);
                        d.age = 0;
                        d.x = random(-620.0f, 1640.0f);
                        d.land = random(700.0f, 860.0f);
                        d.from = d.land - random(520.0f, 680.0f);
                    }
                    continue;
                }
                d.age += dt;
                if (d.from + 700.0f * d.age * d.age >= d.land)
                {
                    touch(d.x, d.land, random(1.6f, 2.4f), -random(0.40f, 0.85f));
                    d.age = -1;
                }
            }

            // Leaves: from the crowns above, down to the water, where they stay a while.
            g.nextLeaf -= dt;
            for (Leaf& l : g.leaves)
            {
                if (l.age < 0)
                {
                    if (g.nextLeaf <= 0)
                    {
                        g.nextLeaf = random(3.5f, 9.0f);
                        l = {};
                        l.age = 0;
                        l.x = random(0.0f, 1.0f) < 0.5f ? random(-430.0f, 250.0f) : random(760.0f, 1430.0f);
                        l.y = random(-60.0f, 60.0f);
                        l.phase = random(0.0f, 6.28f);
                        l.fall = random(24.0f, 36.0f);
                        l.land = random(724.0f, 850.0f);
                        l.sway = random(14.0f, 30.0f);
                        l.spin = random(-1.0f, 1.0f);
                    }
                    continue;
                }
                l.age += dt;
                if (l.floating < 0)
                {
                    l.x += (l.sway * 1.6f * std::cos(l.age * 1.6f + l.phase) + 9.0f) * dt;
                    l.y += l.fall * (1.0f + 0.55f * std::sin(l.age * 3.2f + 2 * l.phase)) * dt;
                    l.angle = 0.9f * std::sin(l.age * 1.6f + l.phase + 0.8f) + l.spin * l.age * 0.7f;
                    if (l.y >= l.land)
                    {
                        l.floating = 0;
                        touch(l.x, l.y, 3.0f, -0.55f);
                    }
                }
                else
                {
                    l.floating += dt;
                    l.x += 3.0f * dt;
                    l.angle += 0.05f * dt;
                    l.age = l.floating > 9.0f ? -1.0f : l.age;
                }
            }

            // Embers: few, more when the seal lights up.
            if (!g.burst && open > 3.1f)
            {
                g.burst = true;
                g.nextEmber = -1e3f;
                touch(512.0f, 680.0f, 6.0f, -1.1f);
            }
            const bool lit = open > 2.6f;
            g.nextEmber -= dt;
            for (Ember& e : g.embers)
            {
                if (e.age < 0)
                {
                    if (lit && g.nextEmber <= 0)
                    {
                        const bool all = g.nextEmber < -100.0f;
                        // At the seal's sides only: small bright points between the entries look like specks on them.
                        const float a = random(-0.35f, 0.85f), r = kSealR * random(0.84f, 0.97f), side = random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;
                        e.age = 0;
                        e.x = kSealX + side * r * std::cos(a);
                        e.y = kSealY + r * std::sin(a);
                        e.vx = random(-5.0f, 5.0f) + (all ? 9.0f * side : 0.0f);
                        e.vy = -random(13.0f, 24.0f) * (all ? 1.6f : 1.0f);
                        e.size = random(1.15f, 1.60f);
                        e.life = random(2.2f, 3.6f);
                        if (!all)
                        {
                            g.nextEmber = random(1.3f, 3.0f);
                        }
                    }
                    continue;
                }
                e.age += dt;
                e.x += (e.vx + 11.0f * std::sin(e.age * 2.3f + e.life * 9)) * dt;
                e.y += e.vy * dt;
                e.age = e.age > e.life ? -1.0f : e.age;
            }
            if (g.nextEmber < -100.0f)
            {
                g.nextEmber = 1.5f;
            }
        }

        Pagina constants(uint32_t width, uint32_t height, const View& v)
        {
            Pagina o = {};
            const float t = static_cast<float>(g.time), open = static_cast<float>(g.opened);
            o.dim[0] = width;
            o.dim[1] = height;
            o.scala = v.scale;
            o.tempo = std::fmod(t, 7200.0f);
            o.origine[0] = v.left;
            o.origine[1] = v.top;
            o.topo[0] = v.mouseX;
            o.topo[1] = v.mouseY;
            o.luna = g.moon;
            const float beat = std::fmod(t / 4.4f, 1.0f);
            const auto pulse = [&](float at, float wide) { return std::exp(-((beat - at) / wide) * ((beat - at) / wide)); };
            o.battito = 0.50f + 0.42f * pulse(0.16f, 0.075f) + 0.28f * pulse(0.38f, 0.095f) + 0.12f * (noiseAt(t * 0.05f, 0.5f) - 0.5f);
            o.apre = open;
            o.conTopo = g.lantern * smooth(1.5f, 4.0f, open);
            o.largo = g.units;
            o.livello = std::max(std::log2(g.paintingHeight / (kHigh * std::max(v.scale, 0.01f))) - 0.5f, 0.0f);
            o.vento = smooth(0.45f, 0.75f, noiseAt(t * 0.012f, 0.83f));
            o.acceso = smooth(1.5f, 3.3f, open);
            o.lampo = smooth(2.7f, 3.7f, open) * std::exp(-std::max(open - 3.7f, 0.0f) / 0.9f);        // a breath, not a flash
            o.riflessi = -620.0f + std::fmod(t, 12.0f) * 330.0f;
            for (size_t i = 0; i < g.touches.size() && i < 8; ++i)
            {
                std::copy(g.touches[i].begin(), g.touches[i].end(), o.tocco[i]);
            }
            for (size_t i = 0; i < std::size(g.drips); ++i)
            {
                const Drip& d = g.drips[i];
                if (d.age >= 0)
                {
                    const float y = d.from + 700.0f * d.age * d.age;
                    const float put[4] = {d.x, y, 4.0f + 0.028f * 1400.0f * d.age, 0.5f * smooth(0.0f, 0.25f, d.age)};
                    std::copy(put, put + 4, o.goccia[i]);
                }
            }
            for (size_t i = 0; i < std::size(o.goccia); ++i)
            {
                o.goccia[i][2] = std::max(o.goccia[i][2], 1.0f);
            }
            for (size_t i = 0; i < std::size(g.leaves); ++i)
            {
                const Leaf& l = g.leaves[i];
                if (l.age >= 0)
                {
                    const float turned = l.floating < 0 ? 0.12f + 0.88f * std::abs(std::sin(l.age * 1.35f + l.phase)) : 0.34f;
                    const float there = smooth(0.0f, 1.0f, l.age) * (1.0f - smooth(6.0f, 9.0f, l.floating));
                    const float put[4] = {l.x, l.y, l.angle, std::max(turned * there, 0.001f)};
                    std::copy(put, put + 4, o.foglia[i]);
                }
            }
            for (size_t i = 0; i < std::size(g.embers); ++i)
            {
                const Ember& e = g.embers[i];
                if (e.age >= 0)
                {
                    const float flicker = 0.7f + 0.3f * std::sin(e.age * 17.0f + e.life * 40.0f);
                    const float put[4] = {e.x, e.y, e.size, 0.42f * smooth(0.0f, 0.5f, e.age) * (1.0f - smooth(0.45f * e.life, e.life, e.age)) * flicker};
                    std::copy(put, put + 4, o.brace[i]);
                }
            }
            // Two fireflies, faint, each in its corner far from the entries (one or two, delicate).
            static constexpr float kHomes[2][3] = {{-215.0f, 545.0f, 0.0f}, {1110.0f, 540.0f, 1.1f}};
            for (int i = 0; i < 2; ++i)
            {
                const float p = kHomes[i][2], a = t * (0.21f + 0.03f * i) + p;
                const float on = smooth(0.40f, 0.62f, noiseAt(t * 0.035f + 0.37f * i, 0.29f + 0.31f * i));
                const float put[4] = {kHomes[i][0] + 46.0f * std::sin(a) + 17.0f * std::sin(2.7f * a + p), kHomes[i][1] + 24.0f * std::sin(1.6f * a + 1.0f) + 9.0f * std::cos(3.1f * a),
                    1.25f, 0.36f * on * (0.72f + 0.28f * std::sin(t * 5.0f + 3 * p)) * smooth(3.0f, 6.0f, open)};
                std::copy(put, put + 4, o.lucciola[i]);
            }
            for (int i = 0; i < 18; ++i)
            {
                o.brace[i][2] = std::max(o.brace[i][2], 0.3f);
            }
            for (int i = 0; i < 6; ++i)
            {
                o.lucciola[i][2] = std::max(o.lucciola[i][2], 0.3f);
            }
            return o;
        }
    }

    Place place(uint32_t width, uint32_t height)
    {
        const float w = static_cast<float>(width), h = static_cast<float>(height);
        const float scale = std::max({h / kHigh, std::min(h / 768.0f, 1.0f), w / kWide});
        const float cut = kHigh - h / scale;
        return {w * 0.5f - 512.0f * scale, -(kTop + 0.62f * cut) * scale, scale};
    }

    bool available()
    {
        static const bool s_there = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES;
        return s_there && g.ready >= 0;
    }

    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, const View& view, double seconds)
    {
        if (!init())
        {
            return nullptr;
        }
        if (g.idle > 20 && g.shown)
        {
            g.opened = std::max(g.opened, 60.0);    // back from another window: no opening again
        }
        g.idle = 0;
        if (!load(cmd, height) || !target(width, height))
        {
            return nullptr;
        }
        g.shown = true;
        g.entries.clear();
        const float dt = g.step = static_cast<float>(std::clamp(seconds, 0.0, 0.1));
        live(dt, view);
        if (!g.wavesCleared)
        {
            g.wavesCleared = true;
            cmd->clearTextureFloat(g.waves[0], nvrhi::AllSubresources, nvrhi::Color(0.0f));
            cmd->clearTextureFloat(g.waves[1], nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        g.due = std::min(g.due + dt * 60.0, 5.0);
        const Pagina& o = g.last = constants(width, height, view);
        cmd->writeBuffer(g.constants, &o, sizeof(o));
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
        Passo p;
        for (; g.due >= 1.0; g.due -= 1.0)
        {
            cmd->dispatch(g.wavePipeline, g.waveSets[g.wave], &p, sizeof(p), kWaveW / 8, kWaveH / 8);
            g.wave = 1 - g.wave;
            ++p.rett[0];
            g.touches.clear();
        }
        cmd->dispatch(g.scenePipeline, g.sceneSets[g.wave], &p, sizeof(p), (width + 7) / 8, (height + 7) / 8);
        if (timed)
        {
            cmd->endTimerQuery(g.timers[timer]);
            g.timerBusy[timer] = true;
            g.timer = (timer + 1) % std::size(g.timers);
        }
        return g.out;
    }

    void prepare(uint32_t height)
    {
        if (available())
        {
            startReading(height);
        }
    }

    bool coming()
    {
        return available() && !g.pictures[Quadro] && (!g.reading || g.reading->state >= 0);
    }

    void entries(const Entry* list, int count)
    {
        g.entries.assign(list, list + std::clamp(count, 0, 8));
        for (int i = 0; i < 8; ++i)
        {
            const Entry* e = i < count ? &list[i] : nullptr;
            if (!e || std::abs(e->top - g.glowTop[i]) > 0.5f)       // another screen's
            {
                g.glow[i] = 0.0f;
            }
            if (e)
            {
                g.glowTop[i] = e->top;
                const float want = e->under ? 1.0f : 0.0f;
                g.glow[i] += (want - g.glow[i]) * (1.0f - std::exp(-g.step / (e->under ? 0.07f : 0.20f)));
                g.glow[i] = std::abs(want - g.glow[i]) < 0.004f ? want : g.glow[i];
            }
        }
    }

    nvrhi::ITexture* veil(Context::Cmd* cmd, nvrhi::ITexture* screen, Part& part)
    {
        const float shows = smooth(1.9f, 3.4f, static_cast<float>(g.opened));
        if (g.ready <= 0 || !g.out || !screen || g.entries.empty())
        {
            return nullptr;
        }
        const nvrhi::TextureDesc& d = screen->getDesc();
        const Pagina& page = g.last;
        if (d.width != g.out->getDesc().width || d.height != g.out->getDesc().height || page.scala <= 0.0f)
        {
            return nullptr;
        }
        // The part of the screen they take, and as far as their glow reaches.
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const Entry& e : g.entries)
        {
            x0 = std::min(x0, e.left);
            y0 = std::min(y0, e.top);
            x1 = std::max(x1, e.left + e.width);
            y1 = std::max(y1, e.top + e.height);
        }
        constexpr float kReach = 18.0f;
        const auto pixel = [&](float v, float origin, uint32_t most) {
            return static_cast<uint32_t>(std::clamp(std::lround((v * page.scala + origin) / 2.0f) * 2L, 0L, static_cast<long>(most)));
        };
        const uint32_t left = pixel(x0 - kReach, page.origine[0], d.width), top = pixel(y0 - kReach, page.origine[1], d.height);
        const uint32_t right = pixel(x1 + kReach, page.origine[0], d.width), bottom = pixel(y1 + kReach, page.origine[1], d.height);
        if (right <= left || bottom <= top)
        {
            return nullptr;
        }
        const uint32_t w = right - left, h = bottom - top;
        nvrhi::IDevice* dev = Context::device();
        if (!g.veilSet || g.halo[0]->getDesc().width < (w + 1) / 2 || g.halo[0]->getDesc().height < (h + 1) / 2)
        {
            releaseEntries();
            nvrhi::TextureDesc like = nvrhi::TextureDesc().setWidth(d.width).setHeight(d.height).setFormat(d.format)
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true);
            g.screen = dev->createTexture(like.setDebugName("start page entries"));
            g.veiled = dev->createTexture(like.setFormat(F::RGBA8_UNORM).setIsUAV(true).setDebugName("start page veiled"));
            like.setFormat(F::RGBA16_FLOAT).setWidth((w + 1) / 2).setHeight((h + 1) / 2);
            g.halo[0] = dev->createTexture(like.setDebugName("start page glow across"));
            g.halo[1] = dev->createTexture(like.setDebugName("start page glow"));
            if (!g.screen || !g.veiled || !g.halo[0] || !g.halo[1])
            {
                releaseEntries();
                return nullptr;
            }
            using B = nvrhi::BindingSetItem;
            nvrhi::BindingSetDesc across, down, set;
            across.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Passo)), B::Sampler(0, g.clamp), B::Texture_SRV(0, g.out), B::Texture_SRV(1, g.screen),
                B::Texture_SRV(8, g.halo[1]), B::Texture_UAV(2, g.halo[0])};
            down.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Passo)), B::Sampler(0, g.clamp), B::Texture_SRV(0, g.out), B::Texture_SRV(1, g.screen),
                B::Texture_SRV(8, g.halo[0]), B::Texture_UAV(2, g.halo[1])};
            set.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Passo)), B::Sampler(0, g.clamp), B::Texture_SRV(0, g.out), B::Texture_SRV(1, g.screen),
                B::Texture_SRV(8, g.halo[1]), B::Texture_UAV(1, g.veiled)};
            g.haloSets[0] = dev->createBindingSet(across, g.haloLayout);
            g.haloSets[1] = dev->createBindingSet(down, g.haloLayout);
            g.veilSet = dev->createBindingSet(set, g.veilLayout);
            if (!g.haloSets[0] || !g.haloSets[1] || !g.veilSet)
            {
                releaseEntries();
                return nullptr;
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            const bool there = i < static_cast<int>(g.entries.size());
            const float put[4] = {there ? g.entries[i].top : 1e6f, there ? g.entries[i].top + g.entries[i].height : 1e6f, there ? g.glow[i] : 0.0f, 0.0f};
            std::copy(put, put + 4, g.last.voce[i]);
        }
        cmd->writeBuffer(g.constants, &g.last, sizeof(g.last));
        const nvrhi::TextureSlice slice = nvrhi::TextureSlice().setOrigin(left, top).setSize(w, h);
        cmd->copyTexture(g.screen, slice, screen, slice);
        Passo p;
        p.rett[0] = left;
        p.rett[1] = top;
        p.rett[2] = w;
        p.rett[3] = h;
        p.par[0] = shows;
        for (int i = 0; i < 2; ++i)
        {
            cmd->dispatch(g.haloPipelines[i], g.haloSets[i], &p, sizeof(p), (w + 15) / 16, (h + 15) / 16);
        }
        cmd->dispatch(g.veilPipeline, g.veilSet, &p, sizeof(p), (w + 7) / 8, (h + 7) / 8);
        part = {static_cast<long>(left), static_cast<long>(top), static_cast<long>(right), static_cast<long>(bottom)};
        return g.veiled;
    }

    void rest()
    {
        if (++g.idle == 900 && g.pictures[Quadro])
        {
            release();
        }
    }

    void restart(double seconds)
    {
        g.opened = std::max(seconds, 0.0);
        g.time = g.opened;
        g.burst = seconds > 3.1;
        g.dice.seed(20261222);
    }

    void measure(bool on) { g.measure = on; }

    float milliseconds()
    {
        nvrhi::IDevice* dev = Context::device();
        for (size_t i = 0; i < std::size(g.timers); ++i)
        {
            if (dev && g.timerBusy[i] && dev->pollTimerQuery(g.timers[i]))
            {
                g.ms = dev->getTimerQueryTime(g.timers[i]) * 1000.0f;
                dev->resetTimerQuery(g.timers[i]);
                g.timerBusy[i] = false;
            }
        }
        return g.ms;
    }
}
