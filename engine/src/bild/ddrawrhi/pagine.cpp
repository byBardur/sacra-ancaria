// Ancaria's other menu pages on the NVRHI backend (pagine.h): reads their pictures, says what moves on each of them and runs the
// compute passes of shaders/pagine.hlsl.
#include "ddrawrhi/pagine.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace DDrawRhi::Pagine
{
    namespace
    {
        using F = nvrhi::Format;

        // pagine.hlsl's constants.
        struct Pagina
        {
            uint32_t dim[2];
            float scala, tempo;
            float origine[2], topo[2];
            float apre, livello, quante, respiro;
            float sorgente[4], raggio[4], tinta[4], nebbia[4], corrente[4], acqua[4];
            float fiamma[4][4], fuoco[4][4];
            float cuore[4], manto[4], occhio[4];
            float tocco[8][4];
            float carico[4];
        };
        static_assert(sizeof(Pagina) % 16 == 0);
        struct Passo
        {
            uint32_t v[4] = {};
        };

        // What moves on a page; the measures are the page's units, the colours linear light. See the shader's cbuffer.
        struct Flame { float x, y, high, leans, seed, wide, lights, heat; };
        struct Scene
        {
            const char* name;
            float source[4], beam[4], tint[4], mist[4], stream[4], water[4];
            int flames;
            Flame flame[4];
            float heart[4], mantle[4], eye[4];
        };
        constexpr Scene kScenes[] = {
            {"eroi", {-21, -14, -0.05f, 1.32f}, {0.110f, 560, 0.85f, 0.34f}, {0.78f, 0.86f, 0.84f, 0.55f}, {0.50f, 0.62f, 0.78f, 0.34f}, {58, 7, 24, 0.90f},
                {250, 0.105f, 0.42f, 632}, 0, {}, {}, {}, {}},
            {"carica", {1174, 88, -1.45f, 0.30f}, {0.090f, 760, 0.95f, 0.36f}, {0.42f, 0.86f, 0.84f, 0.60f}, {0.030f, 0.120f, 0.118f, 0.42f}, {40, 5, 30, 0.75f},
                {250, 0, 0, 0}, 3, {{180.5f, 465, 66, 0.02f, 0.13f, 0.21f, 0.40f, 1.25f}, {361, 448, 78, 0.01f, 0.51f, 0.20f, 0.40f, 1.25f}, {541, 435, 58, 0.03f, 0.83f, 0.21f, 0.40f, 1.25f}},
                {0.66f, 0.75f, 1.00f, 1.1f}, {0.040f, 0.085f, 0.640f, 0.40f}, {}},
            {"opzioni", {716, 408, -2.50f, -0.95f}, {0.085f, 640, 0.80f, 0.32f}, {0.52f, 0.86f, 0.80f, 0.55f}, {0.028f, 0.110f, 0.095f, 0.40f}, {40, 5, 30, 0.70f},
                {250, 0, 0, 0}, 2, {{175, 221.5f, 61, 0.20f, 0.21f, 0.38f, 0.38f, 1.50f}, {111.5f, 496, 48, 0.08f, 0.67f, 0.19f, 0.36f, 1.45f}},
                {0.86f, 1.00f, 0.88f, 1.5f}, {0.010f, 0.560f, 0.230f, 0.42f}, {65, 216, 2.6f, 0.75f}},
            {"rete", {180, -260, -0.70f, 1.10f}, {0.020f, 900, 0.50f, 0.46f}, {0.74f, 0.80f, 0.86f, 0.40f}, {0.020f, 0.024f, 0.028f, 0.10f}, {30, 4, 30, 0},
                {250, 0, 0, 0}, 0, {}, {}, {}, {}},
            {"sigillo", {}, {}, {0.012f, 0.50f, 0.43f, 0}, {0.0205f, 0.0335f, 0.0440f, 0}, {}, {}, 0, {}, {0.26f, 0.96f, 0.86f, 0}, {}, {}},
            {"demone", {512, 100, -3.0f, 3.0f}, {0, 600, 0.8f, 0}, {0.30f, 0.92f, 0.88f, 0.30f}, {0.004f, 0.255f, 0.245f, 0.26f}, {52, -9, 26, 0.90f},
                {250, 0, 0, 0}, 0, {}, {}, {}, {}},
        };
        static_assert(std::size(kScenes) == static_cast<size_t>(Page::count));

        constexpr int kNoise = 512;
        constexpr uint32_t kWaveW = 1024, kWaveH = 256;
        constexpr float kSeal = 544.0f;             // the seal's picture is a square of so many units
        constexpr float kNear = 768.0f, kFocal = 1000.0f, kCell = 3.0f, kFirst = -240.0f;     // the shader's plane of the water

        struct Pictures
        {
            std::shared_ptr<Anc::Reading> reading;
            nvrhi::TextureHandle painting, maps;
            nvrhi::BindingSetHandle sets[2];
            double opened = 0.0;            // for so many seconds
            uint64_t last = 0;              // the frame it was drawn in last
            bool missing = false;           // the file does not have it
        };
        struct Drip { float x = 0, land = 0, wait = 0; };

        struct State
        {
            int ready = 0;                  // 0 not tried, 1 ready, -1 unavailable
            Pictures pages[static_cast<size_t>(Page::count)];
            nvrhi::TextureHandle noise, waves[2], out;
            std::vector<uint16_t> clouds;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle clamp, wrap;
            nvrhi::BindingLayoutHandle waveLayout, sceneLayout;
            nvrhi::ComputePipelineHandle wavePipeline, scenePipeline, loadingPipeline, unveilPipeline;
            nvrhi::BindingSetHandle waveSets[2], unveilSet;
            nvrhi::TextureHandle before, after, unveiled;   // the loading: what was on the screen, what the game draws after it, both
            Pagina last = {};
            int wave = 0;
            bool wavesCleared = false;
            uint64_t frame = 1000;
            uint32_t idle = 0, waited = 0;

            double time = 100.0, step = 0.0, due = 0.0;     // step: the frame before this one lasted so long
            float done = 0.0f, shown = 0.0f, front = 0.0f;  // of the loading: so much is done, so much is lit, how bright its edge is
            float behind = 0.0f, stays = 0.0f;              // and what is seen of `before`, now and in the end
            float lastX = -1e6f, lastY = 0.0f;
            bool pressed = false;
            std::mt19937 dice{20261223};
            std::vector<std::array<float, 4>> touches;
            Drip drips[2];

            bool measure = false;
            nvrhi::TimerQueryHandle timers[4];
            bool timerBusy[4] = {};
            uint32_t timer = 0;
            float ms = 0.0f;
        };
        State g;

        std::wstring path() { return Anc::path(L"pagine.anc", L"ANCARIA_PAGINE"); }
        float random(float from, float to) { return std::uniform_real_distribution<float>(from, to)(g.dice); }

        nvrhi::ComputePipelineHandle pipeline(const char* entry, const void* dxil, size_t dxilSize, const void* spirv, size_t spirvSize, nvrhi::IBindingLayout* layout)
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
                LOG("Menu pages: need Direct3D 12; the game's own stay");
                return false;
            }
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Pagina), "menu page", 16));
            g.clamp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.wrap = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));
            using L = nvrhi::BindingLayoutItem;
            nvrhi::BindingLayoutDesc wave, scene;
            wave.visibility = scene.visibility = nvrhi::ShaderType::Compute;
            wave.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Passo)), L::Texture_SRV(5), L::Texture_UAV(0)};
            scene.bindings = {L::VolatileConstantBuffer(0), L::Sampler(0), L::Sampler(1), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_SRV(4), L::Texture_SRV(5),
                L::Texture_UAV(1), L::PushConstants(1, sizeof(Passo))};
            g.waveLayout = dev->createBindingLayout(wave);
            g.sceneLayout = dev->createBindingLayout(scene);
            g.wavePipeline = pipeline("PagineOnde", kPagineOndeDxil, sizeof(kPagineOndeDxil), kPagineOndeSpirv, sizeof(kPagineOndeSpirv), g.waveLayout);
            g.scenePipeline = pipeline("PagineScena", kPagineScenaDxil, sizeof(kPagineScenaDxil), kPagineScenaSpirv, sizeof(kPagineScenaSpirv), g.sceneLayout);
            g.loadingPipeline = pipeline("PagineCarico", kPagineCaricoDxil, sizeof(kPagineCaricoDxil), kPagineCaricoSpirv, sizeof(kPagineCaricoSpirv), g.sceneLayout);
            g.unveilPipeline = pipeline("PagineSvela", kPagineSvelaDxil, sizeof(kPagineSvelaDxil), kPagineSvelaSpirv, sizeof(kPagineSvelaSpirv), g.sceneLayout);
            if (!g.constants || !g.clamp || !g.wrap || !g.wavePipeline || !g.scenePipeline || !g.loadingPipeline || !g.unveilPipeline)
            {
                LOG("Menu pages: their shaders could not be created");
                return false;
            }
            g.clouds = Luce::clouds(kNoise);
            g.ready = 1;
            return true;
        }

        void release()
        {
            for (Pictures& p : g.pages)
            {
                p = {};
            }
            g.idle = 0;
            g.noise = g.waves[0] = g.waves[1] = g.out = g.before = g.after = g.unveiled = nullptr;
            g.waveSets[0] = g.waveSets[1] = g.unveilSet = nullptr;
            g.wavesCleared = false;
        }

        // What all of them share.
        bool shared(Context::Cmd* cmd)
        {
            if (g.noise)
            {
                return true;
            }
            nvrhi::IDevice* dev = Context::device();
            const auto ask = [&](nvrhi::TextureDesc d, const char* name) {
                return dev->createTexture(d.setDebugName(name).setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            };
            g.noise = ask(nvrhi::TextureDesc().setWidth(kNoise).setHeight(kNoise).setFormat(F::R16_UNORM), "menu page noise");
            for (nvrhi::TextureHandle& w : g.waves)
            {
                w = ask(nvrhi::TextureDesc().setWidth(kWaveW).setHeight(kWaveH).setFormat(F::RG32_FLOAT).setIsUAV(true), "menu page waves");
            }
            if (g.noise && g.waves[0] && g.waves[1])
            {
                cmd->writeTexture(g.noise, 0, 0, g.clouds.data(), kNoise * sizeof(uint16_t));
                using B = nvrhi::BindingSetItem;
                for (int i = 0; i < 2; ++i)
                {
                    nvrhi::BindingSetDesc wave;
                    wave.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Passo)), B::Texture_SRV(5, g.waves[i]), B::Texture_UAV(0, g.waves[1 - i])};
                    g.waveSets[i] = dev->createBindingSet(wave, g.waveLayout);
                }
            }
            if (!g.waveSets[0] || !g.waveSets[1])
            {
                LOG("Menu pages: their textures could not be created");
                release();
                g.ready = -1;
                return false;
            }
            return true;
        }

        // The page's pictures: read, then textures. True when they are there.
        bool load(Context::Cmd* cmd, Page page, uint32_t height)
        {
            Pictures& p = g.pages[static_cast<size_t>(page)];
            if (p.painting || p.missing)
            {
                return !p.missing;
            }
            if (!p.reading)
            {
                const std::string name = kScenes[static_cast<size_t>(page)].name;
                p.reading = Anc::read("Menu page", path(), {name, name + "_m"}, page == Page::Loading ? static_cast<uint32_t>(height * kSeal / kHigh) : height);
            }
            for (int i = 0; (page == Page::Loading || page == Page::Demon) && !p.reading->state && i < 600; ++i)
            {
                Sleep(1);
            }
            if (p.reading->state < 0 && page == Page::Demon)
            {
                p.reading.reset();          // a file without it: the game's own picture stays
                p.missing = true;
                return false;
            }
            if (p.reading->state < 0)
            {
                g.ready = -1;
            }
            if (p.reading->state != 1)
            {
                return false;
            }
            const std::string name = std::string("menu page ") + kScenes[static_cast<size_t>(page)].name;
            const size_t bytes = p.reading->pictures[0].data.size() + p.reading->pictures[1].data.size();
            p.maps = Anc::upload(cmd, p.reading->pictures[1], name + " maps");
            p.painting = Anc::upload(cmd, p.reading->pictures[0], name);
            p.reading.reset();
            if (!p.painting || !p.maps)
            {
                LOG("Menu pages: no memory for a page of {} MB", bytes >> 20);
                release();
                g.ready = -1;
                return false;
            }
            LOG("Menu pages: {}, {}x{}, {} MB", kScenes[static_cast<size_t>(page)].name, p.painting->getDesc().width, p.painting->getDesc().height, bytes >> 20);
            return true;
        }

        // What is on the screen as the loading starts, kept behind it.
        void keep(Context::Cmd* cmd, nvrhi::ITexture* screen)
        {
            const nvrhi::TextureDesc& d = screen->getDesc();
            if (!g.before || g.before->getDesc().width != d.width || g.before->getDesc().height != d.height || g.before->getDesc().format != d.format)
            {
                g.before = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(d.width).setHeight(d.height).setFormat(d.format)
                    .setDebugName("before the loading").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
                Pictures& p = g.pages[static_cast<size_t>(Page::Loading)];
                p.sets[0] = p.sets[1] = nullptr;
            }
            if (g.before)
            {
                cmd->copyTexture(g.before, nvrhi::TextureSlice(), screen, nvrhi::TextureSlice());
            }
        }

        bool target(uint32_t width, uint32_t height, Pictures& p)
        {
            nvrhi::IDevice* dev = Context::device();
            if (!g.out || g.out->getDesc().width != width || g.out->getDesc().height != height)
            {
                for (Pictures& each : g.pages)
                {
                    each.sets[0] = each.sets[1] = nullptr;
                }
                g.unveilSet = nullptr;
                g.out = dev->createTexture(nvrhi::TextureDesc().setWidth(width).setHeight(height).setFormat(F::RGBA8_UNORM).setIsUAV(true)
                    .setDebugName("menu page").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
                if (!g.out)
                {
                    LOG("Menu pages: no {}x{} picture", width, height);
                    return false;
                }
            }
            using B = nvrhi::BindingSetItem;
            const bool loading = &p == &g.pages[static_cast<size_t>(Page::Loading)] && g.before;
            for (int i = 0; i < 2 && !p.sets[i]; ++i)
            {
                nvrhi::BindingSetDesc scene;
                scene.bindings = {B::ConstantBuffer(0, g.constants), B::Sampler(0, g.clamp), B::Sampler(1, g.wrap), B::Texture_SRV(0, p.painting), B::Texture_SRV(1, p.maps),
                    B::Texture_SRV(4, g.noise), B::Texture_SRV(5, loading ? g.before : g.waves[i]), B::Texture_UAV(1, g.out), B::PushConstants(1, sizeof(Passo))};
                p.sets[i] = dev->createBindingSet(scene, g.sceneLayout);
            }
            return p.sets[0] && p.sets[1];
        }

        // The shader's rumore().
        float noiseAt(float u, float v)
        {
            const float x = (u - std::floor(u)) * kNoise - 0.5f, y = (v - std::floor(v)) * kNoise - 0.5f;
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
            const float fx = x - ix, fy = y - iy;
            const auto at = [&](int i, int j) { return g.clouds[size_t((j + kNoise) % kNoise) * kNoise + (i + kNoise) % kNoise] / 65535.0f; };
            return (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) + (at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy;
        }

        // Rings on the water where something meets it: at (x, y) of the page.
        void touch(float horizon, float x, float y, float radius, float strength)
        {
            const float s = (kNear - horizon) / std::max(y - horizon, 24.0f);
            if (g.touches.size() < 8)
            {
                g.touches.push_back({(x - 512.0f) * s / kCell + kWaveW / 2, (kFocal * (s - 1) - kFirst) / kCell, radius, strength});
            }
        }

        // The water: a drop now and then from the rocks above, and the mouse.
        void live(const Scene& s, float dt, const Titolo::View& v)
        {
            const float horizon = s.water[0];
            for (Drip& d : g.drips)
            {
                d.wait -= dt;
                if (d.wait <= 0.0f)
                {
                    if (d.land > 0.0f)
                    {
                        touch(horizon, d.x, d.land, random(2.6f, 3.6f), -random(0.10f, 0.20f));
                    }
                    d.x = random(40.0f, 980.0f);
                    d.land = random(585.0f, 700.0f);
                    d.wait = random(1.2f, 4.5f);
                }
            }
            if (g.lastX > -1e5f && v.mouseY > 575.0f)
            {
                const float speed = std::hypot(v.mouseX - g.lastX, v.mouseY - g.lastY) / std::max(dt, 0.001f);
                if (speed > 40.0f)
                {
                    touch(horizon, v.mouseX, v.mouseY, 3.6f, -0.055f * std::min(speed / 700.0f, 1.0f));
                }
                if (v.pressed && !g.pressed)
                {
                    touch(horizon, v.mouseX, v.mouseY, 3.8f, -0.32f);
                }
            }
            g.pressed = v.pressed;
            g.lastX = v.mouseX;
            g.lastY = v.mouseY;
        }

        Pagina constants(const Scene& s, const Pictures& p, uint32_t width, uint32_t height, const Titolo::View& v, float high)
        {
            Pagina o = {};
            const float t = std::fmod(static_cast<float>(g.time), 7200.0f);
            o.dim[0] = width;
            o.dim[1] = height;
            o.scala = v.scale;
            o.tempo = t;
            o.origine[0] = v.left;
            o.origine[1] = v.top;
            o.topo[0] = v.mouseX;
            o.topo[1] = v.mouseY;
            o.apre = static_cast<float>(p.opened);
            o.livello = std::max(std::log2(p.painting->getDesc().height / (high * std::max(v.scale, 0.01f))) - 0.5f, 0.0f);
            o.quante = static_cast<float>(s.flames);
            o.respiro = 0.82f + 0.36f * noiseAt(t * 0.021f, 0.61f);
            const auto put = [](float (&to)[4], const float (&from)[4]) { std::copy(from, from + 4, to); };
            put(o.sorgente, s.source);
            put(o.raggio, s.beam);
            put(o.tinta, s.tint);
            put(o.nebbia, s.mist);
            put(o.corrente, s.stream);
            put(o.acqua, s.water);
            put(o.cuore, s.heart);
            put(o.manto, s.mantle);
            put(o.occhio, s.eye);
            // The light of the sky comes and goes a little.
            o.raggio[0] *= 0.70f + 0.60f * noiseAt(t * 0.017f, 0.27f);
            for (int i = 0; i < s.flames; ++i)
            {
                const Flame& f = s.flame[i];
                const float flicker = 0.62f * noiseAt(t * 0.55f + f.seed, f.seed) + 0.38f * noiseAt(t * 1.7f + f.seed, 0.4f + f.seed);
                const float now = f.heat * (0.74f + 0.52f * flicker);
                const float place[4] = {f.x, f.y, f.high * (0.90f + 0.20f * noiseAt(t * 0.33f + f.seed, 0.8f)), f.leans};
                const float burn[4] = {now, f.lights, f.seed, f.wide};
                std::copy(place, place + 4, o.fiamma[i]);
                std::copy(burn, burn + 4, o.fuoco[i]);
            }
            o.occhio[3] *= 0.45f + 0.55f * std::pow(0.5f + 0.5f * std::sin(t * 0.9f), 1.5f);
            for (size_t i = 0; i < g.touches.size() && i < 8; ++i)
            {
                std::copy(g.touches[i].begin(), g.touches[i].end(), o.tocco[i]);
            }
            o.carico[0] = g.shown;
            o.carico[1] = g.front;
            const float in = std::clamp(o.apre / 0.32f, 0.0f, 1.0f), seal = std::max(in * in * (3.0f - 2.0f * in), 0.0001f);
            o.carico[2] = g.before ? 1.0f - (1.0f - g.stays) * seal : 0.0f;
            o.carico[3] = seal;
            return o;
        }
    }

    Titolo::Place place(uint32_t width, uint32_t height)
    {
        const float w = static_cast<float>(width), h = static_cast<float>(height), scale = std::min(w / 1024.0f, h / kHigh);
        return {(w - 1024.0f * scale) * 0.5f, (h - kHigh * scale) * 0.5f, scale};
    }

    bool available()
    {
        static const bool s_there = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES;
        return s_there && g.ready >= 0;
    }

    bool coming(Page page)
    {
        return available() && page < Page::count && !g.pages[static_cast<size_t>(page)].painting;
    }

    void ahead(Context::Cmd* cmd, uint32_t height)
    {
        g.idle = 0;
        // One step every half second or so, once the start page has opened: a page's picture is 20 MB.
        if (++g.waited % 60 || g.waited < 600 || !available() || !init())
        {
            return;
        }
        for (int i = 0; i < static_cast<int>(Page::count); ++i)
        {
            if (!g.pages[i].painting && !g.pages[i].missing)
            {
                load(cmd, static_cast<Page>(i), height);
                return;
            }
        }
    }

    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, Page page, const Titolo::View& view, nvrhi::ITexture* screen)
    {
        if (page >= Page::count || !available() || !init())
        {
            return nullptr;
        }
        const Scene& scene = kScenes[static_cast<size_t>(page)];
        Pictures& pictures = g.pages[static_cast<size_t>(page)];
        g.idle = 0;
        const bool seal = page == Page::Loading, loading = seal || page == Page::Demon;
        if (!shared(cmd) || !load(cmd, page, height))
        {
            return nullptr;
        }
        if (seal && screen && g.frame - pictures.last > 2)
        {
            keep(cmd, screen);
        }
        if (!target(width, height, pictures))
        {
            return nullptr;
        }
        const float dt = static_cast<float>(std::clamp(g.step, 0.0, 0.1));
        if (g.frame - pictures.last > 2)
        {
            pictures.opened = 0.0;
            g.lastX = -1e6f;
        }
        else if (pictures.last != g.frame)
        {
            pictures.opened += dt;
        }
        pictures.last = g.frame;
        const bool water = scene.water[2] > 0.0f;
        if (water)
        {
            live(scene, dt, view);
        }
        if (!g.wavesCleared)
        {
            g.wavesCleared = true;
            cmd->clearTextureFloat(g.waves[0], nvrhi::AllSubresources, nvrhi::Color(0.0f));
            cmd->clearTextureFloat(g.waves[1], nvrhi::AllSubresources, nvrhi::Color(0.0f));
        }
        g.due = water ? std::min(g.due + dt * 60.0, 5.0) : 0.0;
        if (loading)
        {
            // What is lit follows what is done, a little behind; its edge shines while it moves.
            const float before = pictures.opened > 0.0 ? g.shown : 0.0f;
            g.shown = std::max(before, before + (g.done - before) * (1.0f - std::exp(-dt * 7.0f)));
            const float speed = dt > 0.0f ? (g.shown - before) / dt : 0.0f, front = std::min(speed * 5.0f, 1.0f) * (g.shown < 0.995f ? 1.0f : 0.0f);
            g.front += (std::max(front, g.shown < 0.995f ? 0.35f : 0.0f) - g.front) * (1.0f - std::exp(-dt * 5.0f));
        }
        Pagina o = constants(scene, pictures, width, height, view, seal ? kSeal : kHigh);
        o.carico[3] = loading ? o.carico[3] : 0.0f;
        g.last = o;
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
            ++p.v[0];
            g.touches.clear();
        }
        cmd->dispatch(seal ? g.loadingPipeline : g.scenePipeline, pictures.sets[g.wave], &p, sizeof(p), (width + 7) / 8, (height + 7) / 8);
        if (timed)
        {
            cmd->endTimerQuery(g.timers[timer]);
            g.timerBusy[timer] = true;
            g.timer = (timer + 1) % std::size(g.timers);
        }
        return g.out;
    }

    void progress(float done, float behind)
    {
        g.done = std::clamp(done, 0.0f, 1.0f);
        g.stays = std::clamp(behind, 0.0f, 1.0f);
    }

    nvrhi::ITexture* unveil(Context::Cmd* cmd, nvrhi::ITexture* screen, float t)
    {
        const auto done = [] {
            g.unveilSet = nullptr;
            g.after = g.unveiled = nullptr;
            return nullptr;
        };
        const nvrhi::TextureDesc& d = screen->getDesc();
        if (g.ready <= 0 || !g.out || !g.noise || t >= 1.0f || g.out->getDesc().width != d.width || g.out->getDesc().height != d.height)
        {
            return done();
        }
        if (!g.unveilSet || g.after->getDesc().format != d.format)
        {
            nvrhi::IDevice* dev = Context::device();
            nvrhi::TextureDesc like = nvrhi::TextureDesc().setWidth(d.width).setHeight(d.height).setFormat(d.format)
                .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true);
            g.after = dev->createTexture(like.setDebugName("after the loading"));
            g.unveiled = dev->createTexture(like.setFormat(F::RGBA8_UNORM).setIsUAV(true).setDebugName("out of the loading"));
            if (!g.after || !g.unveiled)
            {
                return done();
            }
            using B = nvrhi::BindingSetItem;
            nvrhi::BindingSetDesc set;
            set.bindings = {B::ConstantBuffer(0, g.constants), B::Sampler(0, g.clamp), B::Sampler(1, g.wrap), B::Texture_SRV(0, g.out), B::Texture_SRV(1, g.after),
                B::Texture_SRV(4, g.noise), B::Texture_SRV(5, g.waves[0]), B::Texture_UAV(1, g.unveiled), B::PushConstants(1, sizeof(Passo))};
            g.unveilSet = dev->createBindingSet(set, g.sceneLayout);
            if (!g.unveilSet)
            {
                return done();
            }
        }
        g.idle = 0;
        cmd->copyTexture(g.after, nvrhi::TextureSlice(), screen, nvrhi::TextureSlice());
        cmd->writeBuffer(g.constants, &g.last, sizeof(g.last));
        Passo p;
        p.v[0] = static_cast<uint32_t>(std::clamp(t, 0.0f, 1.0f) * 65535.0f);
        cmd->dispatch(g.unveilPipeline, g.unveilSet, &p, sizeof(p), (d.width + 7) / 8, (d.height + 7) / 8);
        return g.unveiled;
    }

    void onFrame(double seconds)
    {
        ++g.frame;
        g.step = std::max(seconds, 0.0);
        g.time += std::min(g.step, 0.1);
        if (++g.idle == 900 && (g.noise || std::any_of(std::begin(g.pages), std::end(g.pages), [](const Pictures& p) { return p.painting || p.reading; })))
        {
            release();
        }
    }

    void restart(double seconds)
    {
        for (Pictures& p : g.pages)
        {
            p.opened = std::max(seconds, 0.0);
        }
        g.time = 100.0 + std::max(seconds, 0.0);
        g.shown = g.done;
        g.front = g.done < 0.995f ? 0.7f : 0.0f;
        g.dice.seed(20261223);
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
