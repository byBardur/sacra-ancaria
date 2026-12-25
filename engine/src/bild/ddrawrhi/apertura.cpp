// The two opening logos on the NVRHI backend (apertura.h): where everything is at a given moment of each film, and the compute passes of
// shaders/apertura.hlsl. Nothing is kept from one frame to the next: a picture depends on its moment only.
#include "ddrawrhi/apertura.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/luce_shaders.inc"

#include <nvrhi/utils.h>

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace DDrawRhi::Apertura
{
    namespace
    {
        using F = nvrhi::Format;
        constexpr float kPi = 3.14159265f;
        constexpr float kRate = 25.0f;              // the films' frames a second: the moments below are in frames
        constexpr uint32_t kSparks = 256;

        // apertura.hlsl's constants.
        struct Film
        {
            uint32_t dim[2];
            float s, t;
            float centre[2], half[2];
            float camera[4], bend[4];
            float v[8][4];
            float ring[3][4], disc[3][4];
            uint32_t count[4];
            float spark[2 * kSparks][4];
        };
        static_assert(sizeof(Film) % 16 == 0);
        struct Step
        {
            float par[4] = {};
        };

        enum Picture { Tracciato, Percorso, Drago, Rilievo, Lettere, Bollo, Sopra, Parole, Pictures };
        const std::vector<std::string> kNames = {"tracciato", "percorso", "drago", "rilievo", "lettere", "bollo", "sopra", "parole"};
        constexpr int kNoise = 512;
        constexpr int kLevels = 7;

        struct Spark { float x, y, vx, vy, born, life, size, force, weight, cool; };      // cool: how cold it starts, seconds of calore()
        struct Dot { float x, y, at, size; };

        struct State
        {
            int ready = 0;                          // 0 not tried, 1 ready, -1 unavailable
            std::shared_ptr<Anc::Reading> reading;
            nvrhi::TextureHandle pictures[Pictures], noise, light, art, out, down[kLevels], up[kLevels], rays;
            nvrhi::BufferHandle constants;
            nvrhi::SamplerHandle clamp, wrap, fine;
            nvrhi::BindingLayoutHandle sceneLayout, filterLayout, endLayout;
            nvrhi::ComputePipelineHandle ascaron, nvidia, downPipeline, upPipeline, rayPipeline, endPipeline;
            nvrhi::BindingSetHandle ascaronSet, nvidiaSet, downSet[kLevels], upSet[kLevels], raySet, endSet;
            int levels = 0;
            std::vector<std::array<float, 2>> path; // where the pen is, kNames[Percorso]: 4 seconds
            std::vector<Spark> sparks;
            std::vector<Dot> dots;

            bool measure = false;
            nvrhi::TimerQueryHandle timers[4];
            bool timerBusy[4] = {};
            uint32_t timer = 0;
            float ms = 0.0f;
        };
        State g;

        float smooth(float a, float b, float x)
        {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        // A curve through `keys` {frame, value} that never goes beyond them.
        struct Key { float n, v; };
        template <size_t N>
        float along(const Key (&k)[N], float n)
        {
            if (n <= k[0].n) { return k[0].v; }
            if (n >= k[N - 1].n) { return k[N - 1].v; }
            size_t i = 0;
            while (n > k[i + 1].n) { ++i; }
            const auto rise = [&](size_t j) { return (k[j + 1].v - k[j].v) / (k[j + 1].n - k[j].n); };
            const auto slope = [&](size_t j) {
                if (j == 0 || j == N - 1) { return 0.0f; }
                const float a = rise(j - 1), b = rise(j);
                return a * b <= 0 ? 0.0f : 2 * a * b / (a + b);
            };
            const float h = k[i + 1].n - k[i].n, u = (n - k[i].n) / h;
            return (1 + 2 * u) * (1 - u) * (1 - u) * k[i].v + u * (1 - u) * (1 - u) * h * slope(i) + u * u * (3 - 2 * u) * k[i + 1].v + u * u * (u - 1) * h * slope(i + 1);
        }

        void put(float (&to)[4], float x, float y = 0, float z = 0, float w = 0)
        {
            to[0] = x; to[1] = y; to[2] = z; to[3] = w;
        }

        // ---------------------------------------------------------------- Ascaron: 327 frames of 640x360

        // The film's camera (menu\film\geometria.py): scale, shift and perspective, until the logo stands still.
        void camera(float n, float (&c)[4], float (&b)[4])
        {
            static constexpr Key s[] = {{0, .700f}, {8, .706f}, {20, .713f}, {28, .722f}, {36, .775f}, {44, .862f}, {52, .925f}, {60, .972f}, {70, 1.008f}, {82, 1.028f}, {96, 1.040f}, {112, 1.034f}, {134, 1.018f}, {160, 1.0f}};
            static constexpr Key x[] = {{0, 0}, {8, 0}, {20, .5f}, {28, 2.0f}, {36, 2.4f}, {44, 3.0f}, {52, 1.8f}, {60, 2.4f}, {70, 2.2f}, {82, 1.0f}, {96, 0}, {160, 0}};
            static constexpr Key y[] = {{0, 0}, {8, .5f}, {20, .2f}, {28, 3.4f}, {36, 2.6f}, {44, 2.2f}, {52, -1.6f}, {60, -3.2f}, {70, -1.2f}, {82, -.5f}, {96, .8f}, {112, .4f}, {134, 0}};
            static constexpr Key px[] = {{0, 0}, {8, .10f}, {20, .46f}, {28, .42f}, {36, .66f}, {44, .76f}, {52, .26f}, {60, .02f}, {70, -.42f}, {82, -.42f}, {96, -.18f}, {112, -.12f}, {134, -.03f}, {160, 0}};
            static constexpr Key py[] = {{0, -.10f}, {8, -.05f}, {20, .15f}, {28, 1.0f}, {36, 1.16f}, {44, 1.0f}, {52, .62f}, {60, .36f}, {70, .18f}, {82, -.08f}, {96, -.27f}, {112, -.24f}, {134, -.10f}, {160, 0}};
            put(c, along(s, n), along(x, n), along(y, n));
            put(b, along(px, n) / 1000, along(py, n) / 1000);
        }

        std::array<float, 2> pen(float t)
        {
            const float a = std::clamp(t / 4.0f * g.path.size() - 0.5f, 0.0f, float(g.path.size() - 1.001f));
            const size_t i = static_cast<size_t>(a);
            const float u = a - i;
            return {g.path[i][0] * (1 - u) + g.path[i + 1][0] * u, g.path[i][1] * (1 - u) + g.path[i + 1][1] * u};
        }

        // Every spark of the film, once: from the pen, then from the dragon that heats up; and the white dots that run before the pen.
        void makeSparks()
        {
            std::mt19937 dice(20261222);
            const auto random = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(dice); };
            g.sparks.clear();
            g.dots.clear();
            for (float t = 0.13f; t < 3.47f; t += random(0.0030f, 0.0110f))
            {
                const auto a = pen(t - 0.006f), b = pen(t + 0.006f);
                const float sx = (b[0] - a[0]) / 0.012f, sy = (b[1] - a[1]) / 0.012f, along = random(-0.06f, 0.24f);
                const float turn = random(0, 2 * kPi), speed = random(0, 1) < 0.25f ? random(110, 230) : random(15, 95);
                Spark s = {};
                s.x = (a[0] + b[0]) / 2 + random(-.7f, .7f);
                s.y = (a[1] + b[1]) / 2 + random(-.7f, .7f);
                s.vx = sx * along + speed * std::cos(turn);
                s.vy = sy * along + speed * std::sin(turn) - 28;
                s.born = t;
                s.life = random(0.30f, 1.0f) * random(0.7f, 1.6f);
                s.size = random(0.26f, 0.62f);
                s.force = random(0.7f, 1.7f);
                s.weight = random(120, 210);
                s.cool = 0.10f;
                g.sparks.push_back(s);
            }
            for (int i = 0; i < 150; ++i)
            {
                const auto a = pen(random(0.15f, 3.45f));
                Spark s = {};
                const float turn = random(0, 2 * kPi), speed = random(10, 75);
                s.x = a[0];
                s.y = a[1];
                s.vx = speed * std::cos(turn);
                s.vy = speed * std::sin(turn) * 0.6f - 30;
                s.born = 6.35f + 0.95f * std::sqrt(random(0, 1));
                s.life = random(0.45f, 1.1f);
                s.size = random(0.28f, 0.60f);
                s.force = random(0.6f, 1.3f);
                s.weight = -random(20, 70);
                s.cool = 0.85f;
                g.sparks.push_back(s);
            }
            float gone = 0, next = 0;
            auto last = pen(0.12f);
            for (float t = 0.12f; t < 3.46f; t += 0.0005f)
            {
                const auto p = pen(t);
                gone += std::hypot(p[0] - last[0], p[1] - last[1]);
                last = p;
                if (gone >= next)
                {
                    next = gone + random(3.0f, 4.4f);
                    g.dots.push_back({p[0] + random(-1.1f, 1.1f), p[1] + random(-1.1f, 1.1f), t, random(0.38f, 0.62f)});
                }
            }
        }

        void ascaron(Film& o, uint32_t w, uint32_t h, float t)
        {
            const float n = t * kRate;
            o.s = h / 360.0f * 0.87f;
            camera(n, o.camera, o.bend);
            const float flash = smooth(179.0f, 187.0f, n);
            put(o.v[0], 0.9f * smooth(150, 167, n), smooth(168.0f, 183.0f, n), flash * flash, smooth(181.0f, 185.6f, n));
            put(o.v[1], smooth(180.5f, 186.5f, n), n > 192.5f ? 112 + (n - 192.5f) / 12.5f * 520 : 0.0f, -120 + (n - 207) / 44 * 900, n > 181.8f ? std::exp(-(n - 181.8f) / 1.9f) : 1.0f);
            const float line = 1 - smooth(181, 186, n);
            const auto tip = pen(t);
            put(o.v[2], tip[0], tip[1], n > 3 && n < 87 ? 1.0f : 0.0f, line);
            put(o.v[6], 0, 0, 0, n < 254 ? 1.0f : std::max(0.0f, (322 - n) / 68));
            put(o.v[7], 1.1f * smooth(177.5f, 184, n) * (1 - smooth(183.5f, 186.5f, n)), 1.1f + 0.7f * smooth(95, 150, n) - 1.25f * smooth(158, 172, n) + 0.7f * smooth(179, 185, n), 0.30f * (1 - smooth(158, 172, n)), 0.0f);

            // The sparks alive now, where the camera sees them.
            const auto seen = [&](float x, float y) {
                x -= 320;
                y -= 180;
                const float d = 1 + o.bend[0] * x + o.bend[1] * y;
                return std::array<float, 2>{o.camera[0] * x / d + o.camera[1], o.camera[0] * y / d + o.camera[2]};
            };
            uint32_t made = 0;
            const auto add = [&](std::array<float, 2> a, std::array<float, 2> b, float size, float heat, float force) {
                if (made < kSparks && force > 0.003f)
                {
                    put(o.spark[2 * made], a[0], a[1], b[0], b[1]);
                    put(o.spark[2 * made + 1], size * o.camera[0], heat, force);
                    ++made;
                }
            };
            if (n > 3 && n < 87)
            {
                const auto a = pen(t - 0.009f), b = pen(t);
                add(seen(a[0], a[1]), seen(b[0], b[1]), 1.9f, 0, 1.6f);
            }
            for (const Dot& d : g.dots)
            {
                const float in = d.at - t;
                if (in > -0.02f && in < 0.27f)
                {
                    const float twinkle = 0.65f + 0.35f * std::sin(d.at * 911 + t * 61);
                    const auto p = seen(d.x, d.y);
                    add(p, p, d.size, 0, twinkle * (0.05f + 0.60f * smooth(0.27f, 0.0f, in) * smooth(0.27f, 0.12f, in)) * smooth(0.27f, 0.22f, in));
                }
            }
            constexpr float kDrag = 1.7f, kShutter = 1 / 70.0f;
            for (const Spark& s : g.sparks)
            {
                const float age = t - s.born;
                if (age <= 0 || age >= s.life)
                {
                    continue;
                }
                const auto at = [&](float a) {
                    a = std::max(a, 0.0f);
                    const float e = (1 - std::exp(-kDrag * a)) / kDrag;
                    return seen(s.x + s.vx * e + 2.2f * std::sin(a * 9 + s.born * 70) * std::min(a, 1.0f), s.y + s.vy * e + s.weight * (a - e) / kDrag);
                };
                const float left = 1 - age / s.life, flicker = 0.75f + 0.25f * std::sin(age * 47 + s.born * 300);
                add(at(age - kShutter), at(age), s.size * (0.55f + 0.45f * left), s.cool + 2.5f * (1 - left) * (1 - left) + 0.5f * (1 - left), s.force * smooth(0, 0.45f, left) * flicker * line);
            }
            o.count[0] = made;
            (void)w;
        }

        // ---------------------------------------------------------------- Nvidia: 101 frames of 640x480

        struct Matrix { float m[3][3]; };       // m[column][row]

        Matrix product(const Matrix& a, const Matrix& b)
        {
            Matrix r = {};
            for (int c = 0; c < 3; ++c)
            {
                for (int i = 0; i < 3; ++i)
                {
                    r.m[c][i] = a.m[0][i] * b.m[c][0] + a.m[1][i] * b.m[c][1] + a.m[2][i] * b.m[c][2];
                }
            }
            return r;
        }

        // By `turn` degrees about the line at `axis` degrees on the screen (x to the right, y down, z to the eye): what lies clockwise of the
        // line goes away from the eye.
        Matrix tilt(float axis, float turn)
        {
            const float a = axis * kPi / 180, f = turn * kPi / 180, x = std::cos(a), y = std::sin(a), c = std::cos(f), s = std::sin(f);
            // b = (-y, x): b -> b c - z s, z -> z c + b s
            Matrix r;
            const float bx = -y, by = x;
            const float in[3][2] = {{x, bx}, {y, by}, {0, 0}};      // the first two columns' shares of the axis and of b
            for (int i = 0; i < 2; ++i)
            {
                r.m[i][0] = in[i][0] * x + in[i][1] * bx * c;
                r.m[i][1] = in[i][0] * y + in[i][1] * by * c;
                r.m[i][2] = -in[i][1] * s;
            }
            r.m[2][0] = bx * s;
            r.m[2][1] = by * s;
            r.m[2][2] = c;
            return r;
        }

        Matrix roll(float turn)     // clockwise
        {
            const float f = turn * kPi / 180, c = std::cos(f), s = std::sin(f);
            return {{{c, s, 0}, {-s, c, 0}, {0, 0, 1}}};
        }

        void nvidia(Film& o, uint32_t w, uint32_t h, float t)
        {
            const float n = t * kRate;
            o.s = h / 480.0f;
            static constexpr Key burst[] = {{0, 0}, {1, .55f}, {2, .95f}, {4, 1.35f}, {5.5f, 1.25f}, {7, .80f}, {9, .34f}, {11, .12f}, {13, .03f}, {15, 0}};
            static constexpr Key reach[] = {{0, 40}, {1, 200}, {2, 330}, {3, 620}, {5, 1900}};
            static constexpr Key hot[] = {{4, 1.6f}, {9, 1.35f}, {18, 1.1f}, {24, .85f}, {27, .42f}, {30.5f, 0}};
            static constexpr Key size[] = {{4, 6}, {6, 30}, {8, 42}, {11, 58}, {13, 68}, {15, 85}, {18, 98}, {21, 115}, {24, 127}, {27, 138}, {30, 147}, {34, 149}};
            static constexpr Key turn1[] = {{6, 0}, {9, 14}, {11, 30}, {13, 50}, {15, 83}, {18, 113}, {21, 149}, {24.5f, 180}};
            static constexpr Key axis1[] = {{11, -85}, {14, -88}, {18, -100}, {24, -106}};
            static constexpr Key turn2[] = {{24.5f, 0}, {27, 14}, {30, 48}, {33, 72}, {35, 86}, {37, 97}, {39, 110}, {41, 124}, {43, 138}, {45, 151}, {47, 162}, {49, 169}, {52, 175}, {57, 180}};
            static constexpr Key lean[] = {{13, 84}, {18, 70}, {21, 60}, {24, 56}, {27, 50}, {30, 44}, {33, 37}, {35, 32}, {37, 28}, {39, 24}, {41, 20}, {43, 16.5f}, {45, 13}, {47, 10}, {49, 7}, {51, 4.7f}, {53, 2.8f}, {57, 0}};
            static constexpr Key spin[] = {{13, 170}, {20, 146}, {27, 119}, {30, 100}, {33, 81}, {35, 67}, {37, 54}, {39, 43}, {41, 35}, {43, 28}, {45, 22}, {47, 16.5f}, {49, 12}, {51, 8}, {53, 4.8f}, {57, 0}};
            static constexpr Key grown[] = {{13, .66f}, {20, .80f}, {30, 1.0f}};
            static constexpr Key back[] = {{22, .55f}, {25, .28f}, {28, .19f}, {31, .13f}, {38, .06f}, {46, 0}};
            static constexpr Key eye[] = {{27, .80f}, {30, .56f}, {34, .46f}, {41, .26f}, {47, .10f}, {53, 0}};
            static constexpr Key word[] = {{27, .48f}, {30, .34f}, {35, .25f}, {41, .14f}, {47, .05f}, {52, 0}};
            static constexpr Key pulse[] = {{57, 0}, {60, .90f}, {66, .85f}, {72, 1.0f}, {78, .70f}, {84, .10f}, {88, 0}};
            static constexpr Key halo[] = {{59, 0}, {66, .55f}, {72, 1.0f}, {78, .62f}, {84, .26f}, {92, .08f}, {101, .05f}};
            const float rest = smooth(50, 57, n);
            put(o.v[0], along(burst, n), along(reach, n), along(hot, n), 1 - smooth(51, 58.5f, n));
            put(o.v[1], n > 4 ? along(size, n) : 0.0f, along(grown, n), smooth(14.5f, 20, n), smooth(22, 26.5f, n));
            put(o.v[2], along(back, n), along(eye, n), along(word, n), smooth(27.5f, 37, n));
            put(o.v[3], rest, along(pulse, n), along(halo, n), -0.38f + 1.25f * smooth(57, 90, n));
            put(o.v[6], 0, 0, 0, 1 - smooth(94, 100.5f, n));
            put(o.v[7], 0, 0.62f, 0.16f, 0.50f);
            const Matrix ring = product(tilt(30, along(turn2, n)), tilt(along(axis1, n), along(turn1, n)));
            const Matrix disc = product(tilt(30, -along(lean, n)), roll(along(spin, n)));
            for (int c = 0; c < 3; ++c)
            {
                put(o.ring[c], ring.m[c][0], ring.m[c][1], ring.m[c][2]);
                put(o.disc[c], disc.m[c][0], disc.m[c][1], disc.m[c][2]);
            }
            (void)w;
        }

        // ----------------------------------------------------------------

        std::wstring path() { return Anc::path(L"film.anc", L"ANCARIA_FILM"); }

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
                LOG("Opening: needs Direct3D 12; the films stay");
                return false;
            }
            g.constants = dev->createBuffer(nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Film), "opening", 16));
            g.clamp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            g.wrap = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setMipFilter(false).setAllAddressModes(nvrhi::SamplerAddressMode::Wrap));
            g.fine = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp).setMaxAnisotropy(8));
            using L = nvrhi::BindingLayoutItem;
            nvrhi::BindingLayoutDesc scene, filter, end;
            scene.visibility = filter.visibility = end.visibility = nvrhi::ShaderType::Compute;
            scene.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Step)), L::Sampler(0), L::Sampler(1), L::Sampler(2), L::Texture_SRV(0), L::Texture_SRV(1),
                L::Texture_SRV(2), L::Texture_SRV(3), L::Texture_SRV(4), L::Texture_UAV(0), L::Texture_UAV(1)};
            filter.bindings = {L::PushConstants(1, sizeof(Step)), L::Sampler(0), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_UAV(0)};
            end.bindings = {L::VolatileConstantBuffer(0), L::PushConstants(1, sizeof(Step)), L::Sampler(0), L::Sampler(1), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_SRV(2),
                L::Texture_SRV(3), L::Texture_SRV(4), L::Texture_SRV(5), L::Texture_SRV(6), L::Texture_UAV(1)};
            g.sceneLayout = dev->createBindingLayout(scene);
            g.filterLayout = dev->createBindingLayout(filter);
            g.endLayout = dev->createBindingLayout(end);
#define PASS(name, layout) pipeline(#name, k##name##Dxil, sizeof(k##name##Dxil), k##name##Spirv, sizeof(k##name##Spirv), layout)
            g.ascaron = PASS(AperturaAscaron, g.sceneLayout);
            g.nvidia = PASS(AperturaNvidia, g.sceneLayout);
            g.downPipeline = PASS(AperturaGiu, g.filterLayout);
            g.upPipeline = PASS(AperturaSu, g.filterLayout);
            g.rayPipeline = PASS(AperturaRaggi, g.filterLayout);
            g.endPipeline = PASS(AperturaFine, g.endLayout);
#undef PASS
            if (!g.constants || !g.clamp || !g.wrap || !g.fine || !g.ascaron || !g.nvidia || !g.downPipeline || !g.upPipeline || !g.rayPipeline || !g.endPipeline)
            {
                LOG("Opening: its shaders could not be created");
                return false;
            }
            g.ready = 1;
            return true;
        }

        void drop()
        {
            for (nvrhi::TextureHandle& t : g.pictures)
            {
                t = nullptr;
            }
            for (int i = 0; i < kLevels; ++i)
            {
                g.down[i] = g.up[i] = nullptr;
                g.downSet[i] = g.upSet[i] = nullptr;
            }
            g.noise = g.light = g.art = g.out = g.rays = nullptr;
            g.ascaronSet = g.nvidiaSet = g.raySet = g.endSet = nullptr;
            g.reading.reset();
        }

        // The pictures read become textures; false until they are.
        bool load(Context::Cmd* cmd)
        {
            if (g.pictures[Drago])
            {
                return true;
            }
            prepare();
            if (!g.reading || g.reading->state != 1)
            {
                return false;
            }
            Anc::Picture& way = g.reading->pictures[Percorso];
            g.path.resize(way.data.size() / 4);
            for (size_t i = 0; i < g.path.size(); ++i)
            {
                uint16_t p[2];
                std::memcpy(p, way.data.data() + 4 * i, 4);
                g.path[i] = {p[0] / 65535.0f * 640, p[1] / 65535.0f * 360};
            }
            bool ok = g.path.size() > 16 && g.reading->pictures[Tracciato].format == F::RG16_UNORM;
            size_t bytes = 0;
            for (int i = 0; ok && i < Pictures; ++i)
            {
                bytes += g.reading->pictures[i].data.size();
                g.pictures[i] = Anc::upload(cmd, g.reading->pictures[i], kNames[i]);
                ok = g.pictures[i] != nullptr;
            }
            if (ok)
            {
                g.noise = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(kNoise).setHeight(kNoise).setFormat(F::R16_UNORM).setDebugName("opening noise")
                    .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
                ok = g.noise != nullptr;
            }
            if (!ok)
            {
                LOG("Opening: its pictures could not be used");
                drop();
                g.ready = -1;
                return false;
            }
            const std::vector<uint16_t> clouds = Luce::clouds(kNoise);
            cmd->writeTexture(g.noise, 0, 0, clouds.data(), kNoise * sizeof(uint16_t));
            makeSparks();
            LOG("Opening: {} MB of pictures, {} sparks", bytes >> 20, g.sparks.size());
            return true;
        }

        bool target(uint32_t width, uint32_t height)
        {
            if (g.out && g.out->getDesc().width == width && g.out->getDesc().height == height)
            {
                return true;
            }
            nvrhi::IDevice* dev = Context::device();
            const auto ask = [&](uint32_t w, uint32_t h, F format, const char* name) {
                return dev->createTexture(nvrhi::TextureDesc().setWidth(std::max(w, 1u)).setHeight(std::max(h, 1u)).setFormat(format).setIsUAV(true).setDebugName(name)
                    .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            };
            g.light = ask(width, height, F::R11G11B10_FLOAT, "opening light");
            g.art = ask(width, height, F::RGBA8_UNORM, "opening art");
            g.out = ask(width, height, F::RGBA8_UNORM, "opening");
            // The glow: halves down to some twenty lines, so that it is as wide on every screen.
            g.levels = std::clamp(static_cast<int>(std::lround(std::log2(height / 22.0f))), 4, kLevels);
            bool ok = g.light && g.art && g.out;
            for (int i = 0; i < g.levels; ++i)
            {
                g.down[i] = ask((width + (1u << i)) >> (i + 1), (height + (1u << i)) >> (i + 1), F::R11G11B10_FLOAT, "opening glow");
                g.up[i] = i + 1 < g.levels ? ask(g.down[i]->getDesc().width, g.down[i]->getDesc().height, F::R11G11B10_FLOAT, "opening glow") : g.down[i];
                ok = ok && g.down[i] && g.up[i];
            }
            g.rays = ok ? ask(g.down[1]->getDesc().width, g.down[1]->getDesc().height, F::R11G11B10_FLOAT, "opening rays") : nullptr;
            ok = ok && g.rays;
            using B = nvrhi::BindingSetItem;
            const auto scene = [&](Picture a, Picture b, Picture c, Picture d) {
                nvrhi::BindingSetDesc s;
                s.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Step)), B::Sampler(0, g.clamp), B::Sampler(1, g.wrap), B::Sampler(2, g.fine),
                    B::Texture_SRV(0, g.pictures[a]), B::Texture_SRV(1, g.pictures[b]), B::Texture_SRV(2, g.pictures[c]), B::Texture_SRV(3, g.pictures[d]), B::Texture_SRV(4, g.noise),
                    B::Texture_UAV(0, g.light), B::Texture_UAV(1, g.art)};
                return dev->createBindingSet(s, g.sceneLayout);
            };
            const auto filter = [&](nvrhi::ITexture* a, nvrhi::ITexture* b, nvrhi::ITexture* to) {
                nvrhi::BindingSetDesc s;
                s.bindings = {B::PushConstants(1, sizeof(Step)), B::Sampler(0, g.clamp), B::Texture_SRV(0, a), B::Texture_SRV(1, b), B::Texture_UAV(0, to)};
                return dev->createBindingSet(s, g.filterLayout);
            };
            if (ok)
            {
                g.ascaronSet = scene(Tracciato, Drago, Rilievo, Lettere);
                g.nvidiaSet = scene(Bollo, Sopra, Parole, Parole);
                ok = g.ascaronSet && g.nvidiaSet;
                for (int i = 0; ok && i < g.levels; ++i)
                {
                    nvrhi::ITexture* from = i ? g.down[i - 1] : g.light;
                    g.downSet[i] = filter(from, from, g.down[i]);
                    g.upSet[i] = i + 1 < g.levels ? filter(g.up[i + 1], g.down[i], g.up[i]) : nullptr;
                    ok = g.downSet[i] && (i + 1 == g.levels || g.upSet[i]);
                }
                g.raySet = ok ? filter(g.down[1], g.down[1], g.rays) : nullptr;
                nvrhi::BindingSetDesc s;
                s.bindings = {B::ConstantBuffer(0, g.constants), B::PushConstants(1, sizeof(Step)), B::Sampler(0, g.clamp), B::Sampler(1, g.wrap), B::Texture_SRV(0, g.light),
                    B::Texture_SRV(1, g.art), B::Texture_SRV(2, g.up[0]), B::Texture_SRV(3, g.rays), B::Texture_SRV(4, g.noise), B::Texture_SRV(5, g.pictures[Drago]),
                    B::Texture_SRV(6, g.pictures[Rilievo]), B::Texture_UAV(1, g.out)};
                g.endSet = ok ? dev->createBindingSet(s, g.endLayout) : nullptr;
                ok = ok && g.raySet && g.endSet;
            }
            if (!ok)
            {
                LOG("Opening: no {}x{} picture", width, height);
                g.out = nullptr;
            }
            return ok;
        }
    }

    Logo which(const char* path)
    {
        const char* name = path ? std::max({std::strrchr(path, '\\'), std::strrchr(path, '/'), path - 1}) + 1 : "";
        return _stricmp(name, "ASCARON.WMV") == 0 ? Logo::Ascaron : _stricmp(name, "OEM.WMV") == 0 ? Logo::Nvidia : Logo::None;
    }

    double length(Logo logo) { return logo == Logo::Ascaron ? 327 / 25.0 : logo == Logo::Nvidia ? 101 / 25.0 : 0.0; }

    bool available()
    {
        static const bool s_there = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES;
        return s_there && g.ready >= 0;
    }

    void prepare()
    {
        if (available() && !g.reading && !g.pictures[Drago])
        {
            g.reading = Anc::read("Opening", path(), kNames, 0);
        }
    }

    bool coming() { return available() && !g.pictures[Drago] && g.reading && g.reading->state == 0; }
    bool ready() { return available() && (g.pictures[Drago] || (g.reading && g.reading->state == 1)); }

    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, Logo logo, double seconds)
    {
        if (logo == Logo::None || !init() || !load(cmd) || !target(width, height))
        {
            return nullptr;
        }
        Film o = {};
        const float t = static_cast<float>(std::clamp(seconds, 0.0, length(logo)));
        o.dim[0] = width;
        o.dim[1] = height;
        o.t = t;
        o.centre[0] = width * 0.5f;
        o.centre[1] = height * 0.5f;
        (logo == Logo::Ascaron ? ascaron : nvidia)(o, width, height, t);
        o.count[1] = logo == Logo::Ascaron ? 0 : 1;
        o.half[0] = o.centre[0] / o.s;
        o.half[1] = o.centre[1] / o.s;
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
        Step p;
        const auto run = [&](nvrhi::IComputePipeline* pipeline, nvrhi::IBindingSet* set, uint32_t w, uint32_t h) {
            cmd->dispatch(pipeline, set, &p, sizeof(p), (w + 7) / 8, (h + 7) / 8);
        };
        run(logo == Logo::Ascaron ? g.ascaron : g.nvidia, logo == Logo::Ascaron ? g.ascaronSet : g.nvidiaSet, width, height);
        const auto size = [&](nvrhi::ITexture* of, float& x, float& y) { x = 1.0f / of->getDesc().width; y = 1.0f / of->getDesc().height; };
        for (int i = 0; i < g.levels; ++i)
        {
            size(i ? g.down[i - 1] : g.light, p.par[0], p.par[1]);
            size(g.down[i], p.par[2], p.par[3]);
            run(g.downPipeline, g.downSet[i], g.down[i]->getDesc().width, g.down[i]->getDesc().height);
        }
        for (int i = g.levels - 2; i >= 0; --i)
        {
            size(g.up[i], p.par[2], p.par[3]);
            p.par[0] = i == 0 && g.levels > 6 ? 0.85f : 0.68f;
            run(g.upPipeline, g.upSet[i], g.up[i]->getDesc().width, g.up[i]->getDesc().height);
        }
        if (o.v[7][0] > 0)
        {
            size(g.rays, p.par[2], p.par[3]);
            p.par[0] = 0.5f + 4 * o.s / width;
            p.par[1] = 0.5f - 6 * o.s / height;
            run(g.rayPipeline, g.raySet, g.rays->getDesc().width, g.rays->getDesc().height);
        }
        run(g.endPipeline, g.endSet, width, height);
        if (timed)
        {
            cmd->endTimerQuery(g.timers[timer]);
            g.timerBusy[timer] = true;
            g.timer = (timer + 1) % std::size(g.timers);
        }
        return g.out;
    }

    void release() { drop(); }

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
