// What flies leaves an even trail (flights.h).
#include "pch.h"
#include "render/flights.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"
#include "controller/ui_nav.h"
#include "render/world_light.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace Sacred;

    Thiscall<void(void* manager, void* device, uint32_t slot, const void* matrix)> g_draw{};
    void(__fastcall* g_origDraw)(void*, void*, void*, uint32_t, const void*) = nullptr;

    const Sig::Entry kSigs[] = {
        {"cParticleManager draws a system", "83 EC 40 53 55 56 57 8B E9 E8 ?? ?? ?? ?? 8B 5C 24 58 8B 45 18 81 E3 FF FF 00 00 C1 E3 02", 0, Sig::Take::Match, &g_draw},     // 007CB770
    };

    struct Vec
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;

        Vec operator-(const Vec& o) const { return {x - o.x, y - o.y, z - o.z}; }
        Vec operator+(const Vec& o) const { return {x + o.x, y + o.y, z + o.z}; }
        float length() const { return std::sqrt(x * x + y * y + z * z); }
    };

    // One of the particles of a system, as the game has it.
    struct Particle
    {
        Vec place;
        uint8_t _0C[0x18 - 0x0C];
        Vec speed;
        float falls;
        float size;
        float alpha;                // up to 255; 0 or less: this one is free, the next that is let go takes it
        uint8_t _30[0x40 - 0x30];

        bool there() const { return size > 0.0f && alpha > 0.0f; }
    };
    static_assert(offsetof(Particle, speed) == 0x18 && offsetof(Particle, alpha) == 0x2C && sizeof(Particle) == 0x40);

    // A system of the game's: what one effect is made of.
    struct System
    {
        void* vtable;
        uint8_t _04[4];
        Vec place;                  // where it lets its particles go ...
        uint8_t _14[0x38 - 0x14];
        Vec also[3];                // ... and three more such places, for some
        uint8_t _5C[0x68 - 0x5C];
        Particle* first;
        Particle* end;
        uint8_t _70[0x7C - 0x70];
        uint32_t flags;
    };
    static_assert(offsetof(System, place) == 0x08 && offsetof(System, also) == 0x38 && offsetof(System, first) == 0x68 && offsetof(System, flags) == 0x7C);

    constexpr size_t kSystems = 0x18;               // of the manager
    constexpr uint32_t kCarried = 2;                // a system's flag: the places of its particles are told from its own, they go along with it anyway
    constexpr int kPlaces = 4;
    constexpr float kFar = 90.0f;                   // units: who is farther from all four was not let go there, and nobody is taken farther along
    constexpr double kRare = 0.25;                  // seconds: what comes less often is no trail
    constexpr size_t kMost = 1200;

    // What is known of a particle while it is there.
    struct Known
    {
        Vec seen, from;             // where it was; where the one who let it go was then
        Vec by;                     // so far it was taken along
        float alpha = 0.0f;
        int8_t at = -1;             // the place it was let go at; -1: at none of them
        double born = 0.0, left = 0.0;      // left: when the next one was there, and it stayed behind; 0: it goes along
        bool there = false;
    };

    struct Trail
    {
        const void* vtable = nullptr;
        std::vector<Known> all;
        std::array<Vec, kPlaces> was;
        std::array<double, kPlaces> born{}, every{};            // when something was let go there last, and how often that is
        std::array<float, kPlaces> goes{};                      // units a second
        double at = 0.0;
    };

    struct Kept
    {
        Particle* which;
        Vec place;
        float alpha;
    };

    struct
    {
        std::unordered_map<const System*, Trail> trails;
        std::vector<Kept> kept;
        std::vector<float> were;    // the alphas of a system that is drawn thinner
        double swept = 0.0;
    } g;

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    float smooth(float low, float high, float v)
    {
        const float t = std::clamp((v - low) / (high - low), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // The particles as they are to be drawn; g.kept says what they were.
    void even(System& system)
    {
        const size_t count = system.first && system.end > system.first ? static_cast<size_t>(system.end - system.first) : 0;
        if (!count || count > kMost || (system.flags & kCarried))
        {
            return;
        }
        const double now = seconds();
        Trail& t = g.trails[&system];
        const std::array<Vec, kPlaces> places = {system.place, system.also[0], system.also[1], system.also[2]};
        const bool fresh = t.vtable != system.vtable || t.all.size() != count || now - t.at > kRare;
        if (fresh)
        {
            t = {};
            t.vtable = system.vtable;
            t.all.resize(count);
            t.was = places;
        }
        const double passed = now - t.at;
        t.at = now;
        for (int k = 0; k < kPlaces && !fresh && passed > 0.0; ++k)
        {
            const float speed = (places[k] - t.was[k]).length() / static_cast<float>(passed);
            t.goes[k] += (std::min(speed, 4000.0f) - t.goes[k]) * 0.3f;
            t.was[k] = places[k];
        }
        // Who is new, and at which of the places.
        std::array<bool, kPlaces> let{};
        for (size_t i = 0; i < count; ++i)
        {
            const Particle& p = system.first[i];
            Known& k = t.all[i];
            // The first of all was let go before the game drew any.
            const bool there = p.there(), first = fresh && (p.place - system.place).length() < 12.0f;
            const bool born = there && (first || (!fresh && (!k.there || (p.alpha > k.alpha + 4.0f && (p.place - k.seen).length() > 2.0f))));
            if (born || !there)
            {
                k = {};
            }
            if (born)
            {
                float nearest = kFar;
                for (int n = 0; n < kPlaces; ++n)
                {
                    if (const float away = (p.place - places[n]).length(); away < nearest)
                    {
                        nearest = away;
                        k.at = static_cast<int8_t>(n);
                    }
                }
                if (k.at >= 0)
                {
                    let[k.at] = true;
                    k.from = places[k.at];
                    k.born = now;
                }
            }
            k.there = there;
            k.seen = p.place;
            k.alpha = p.alpha;
        }
        for (int n = 0; n < kPlaces; ++n)
        {
            if (let[n])
            {
                const double since = now - t.born[n];
                t.every[n] = since > kRare ? 0.0 : t.every[n] > 0.0 ? 0.5 * (t.every[n] + since) : since;
                t.born[n] = now;
            }
        }
        g.kept.clear();
        for (size_t i = 0; i < count; ++i)
        {
            Known& k = t.all[i];
            if (!k.there)
            {
                continue;
            }
            float shown = 1.0f;
            Particle& p = system.first[i];
            if (k.at >= 0)
            {
                const int n = k.at;
                if (k.left == 0.0)
                {
                    const Vec by = places[n] - k.from;
                    const bool along = by.length() < kFar && now - k.born < kRare;
                    k.by = along ? by : k.by;
                    k.left = !along || (let[n] && k.born < now) ? now : 0.0;
                }
                // The next one takes its place at the head, and what stays behind comes up while the two part, if they do: who stands still has his
                // particles as he always had them.
                if (k.left > 0.0 && t.every[n] > 0.0)
                {
                    const float apart = smooth(0.2f, 0.7f, t.goes[n] * static_cast<float>(t.every[n]) / p.size);
                    shown = 1.0f - apart * (1.0f - std::min(static_cast<float>((now - k.left) / t.every[n]), 1.0f));
                }
            }
            if (shown < 1.0f || k.by.x != 0.0f || k.by.y != 0.0f || k.by.z != 0.0f)
            {
                g.kept.push_back({&p, p.place, p.alpha});
                p.place = p.place + k.by;
                p.alpha *= shown;
            }
        }
        if (now - g.swept > 5.0)
        {
            g.swept = now;
            std::erase_if(g.trails, [now](const auto& one) { return now - one.second.at > 2.0; });
        }
    }

    // How much of a system's particles is left in the light. The dust of the mage's gust was laid over the game's flat picture as thick as smoke, and
    // whoever stood in it was gone for a second. In the light it is worse: it only gives its color to what is behind it, which keeps its own shape, so
    // people turn into figures of wax, and at night a fire nearby lights all of it (Marco, 30/12/2026). Who fights in it is to be seen.
    float leftOf(const System& system)
    {
        static std::unordered_map<const void*, float> known;
        const auto [it, fresh] = known.try_emplace(system.vtable, 1.0f);
        if (fresh)
        {
            const std::string name = UiNav::className(&system);
            it->second = name == "cParticleSystem_windstrike" ? 0.30f : 1.0f;
            if (Config::debug.uiTrace)
            {
                LOG("Flights: {} is drawn, {:.2f} of it in the light", name, it->second);
            }
        }
        return it->second;
    }

    void __fastcall hookDraw(void* manager, void* edx, void* device, uint32_t slot, const void* matrix)
    {
        System* const* const systems = *reinterpret_cast<System* const* const*>(static_cast<const uint8_t*>(manager) + kSystems);
        System* const system = systems ? systems[slot & 0xFFFF] : nullptr;
        const float left = system && WorldLight::active() ? leftOf(*system) : 1.0f;
        g.kept.clear();
        g.were.clear();
        for (const Particle* p = system && left < 1.0f ? system->first : nullptr; p && p < system->end; ++p)
        {
            g.were.push_back(p->alpha);
        }
        if (system && Config::render.smoothFlights)
        {
            even(*system);
        }
        for (size_t i = 0; i < g.were.size(); ++i)
        {
            // All of it comes out of the one who casts it, a hundred clouds in one place: there each is thinner still.
            system->first[i].alpha *= left * (0.2f + 0.8f * smooth(30.0f, 170.0f, (system->first[i].place - system->place).length()));
        }
        g_origDraw(manager, edx, device, slot, matrix);
        for (const Kept& k : g.kept)
        {
            k.which->place = k.place;
            k.which->alpha = k.alpha;
        }
        for (size_t i = 0; i < g.were.size(); ++i)
        {
            system->first[i].alpha = g.were[i];
        }
        g.kept.clear();
        g.were.clear();
    }
}

void Flights::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Flights: how the game draws its effects was not found in this build, they leave their trails as they always did");
        return;
    }
    Patch::hook(g_origDraw, g_draw.address, &hookDraw, "cParticleManager draws a system");
}
