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

    struct Matrix
    {
        float v[16];
    };

    Thiscall<void(void* manager, void* device, uint32_t slot, const void* matrix)> g_draw{};
    void(__fastcall* g_origDraw)(void*, void*, void*, uint32_t, const void*) = nullptr;
    uintptr_t g_clouds = 0;
    void(__fastcall* g_origClouds)(void*, void*, void*, Matrix, uint32_t, const uint32_t*, int, int, float, int, int) = nullptr;

    const Sig::Entry kSigs[] = {
        {"cParticleManager draws a system", "83 EC 40 53 55 56 57 8B E9 E8 ?? ?? ?? ?? 8B 5C 24 58 8B 45 18 81 E3 FF FF 00 00 C1 E3 02", 0, Sig::Take::Match, &g_draw},     // 007CB770
    };
    const Sig::Entry kCloudSigs[] = {
        {"cParticleSystem draws its particles", "81 EC C8 01 00 00 DB 84 24 18 02 00 00 8B 84 24 18 02 00 00 53 55 8B E9", 0, Sig::Take::Match, &g_clouds},                  // 00761B00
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
        float own[3];               // some systems' own numbers for it
        Vec speed;
        float falls;
        float size;
        float alpha;                // up to 255; 0 or less: this one is free, the next that is let go takes it
        float turned;
        uint32_t color;             // without its alpha
        uint8_t _38[0x40 - 0x38];

        bool there() const { return size > 0.0f && alpha > 0.0f; }
    };
    static_assert(offsetof(Particle, speed) == 0x18 && offsetof(Particle, alpha) == 0x2C && offsetof(Particle, color) == 0x34 && sizeof(Particle) == 0x40);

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

    // One of a gust's particles, as it lies in the picture.
    struct Puff
    {
        float x, y, size, alpha;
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
        std::vector<Particle> were;     // a gust's or a whirlwind's, as the game has them
        std::vector<Puff> puffs;
        const System* owns = nullptr;   // the one that is drawn now, each of its particles in a color and as thick as it says itself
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

    // The dust of the mage's gust. The game lays it over its flat picture as thick as smoke, and whoever stands in it is gone for a second. In the light that
    // is worse: it only gives its color to what is behind it, which keeps its own shape, so people and walls turn into wax, and at night a fire nearby lights
    // all of it. Made thin, there was nothing left of it to be seen in the desert, neither by day nor at night, for it has the color of the ground it comes
    // from (a player, 30/12/2026). So fewer clouds of it, each by itself lighter or darker than the ground, as sand is that the wind carries; many of them in one
    // place cover no more than a few do; and they go behind whoever is there: in the same place of the picture, but farther from the eye.
    constexpr float kStay = 0.40f, kMuch = 1.0f, kFull = 1.3f, kOnPale = -0.30f, kOnDark = 0.35f, kVaries = 1.0f, kBack = 450.0f;

    // His whirlwind is the same dust, round him for half a minute and more: two hundred and fifty clouds of one color, each as thick as can be, whatever the game
    // has as their alpha; most of them low. In the light that was a flat patch as bright as paint with his boots in it, and on grass a dark hole. They are thin
    // here, and not so many of them are on the ground; a band winds up through them, thicker than the rest and lighter or darker, so that one sees it turn; they are
    // thinner still where they pass before him, and gone when it has unwound instead of from one frame to the next.
    constexpr float kThick = 1.0f, kLowThick = 0.35f, kBetween = 0.45f, kBefore = 0.35f;       // most of a cloud's alpha; of that, while it is low, between the bands, before him
    constexpr float kEven = 0.6f;                               // how evenly they are spread from the ground to the top
    constexpr float kSmall = 9.5f, kGrows = 9.5f;               // how large they are, at the ground and more at the top, units
    constexpr float kWinds = 14.0f, kTurns = 5.0f;              // the band: how far round from the ground to the top, and in a second
    constexpr float kTall = 88.0f, kBroad = 9.0f;               // the mage in the middle of it, units

    // What it is made of: 007888E0. Of each of its clouds, in the place of the bytes at +0xC: the angle, how far from the middle, how high (0 to 1).
    constexpr size_t kAge = 0x20A8, kHeight = 0x20AC, kUnwound = 0x20B0, kColor = 0x20B8;       // unwound: 1, and at the end on to 2 in two seconds
    constexpr float kHighest = 100.0f;

    enum class Dust
    {
        None,
        Gust,
        Whirl,
    };

    Dust dustIn(const System& system)
    {
        static std::unordered_map<const void*, Dust> known;
        const auto [it, fresh] = known.try_emplace(system.vtable, Dust::None);
        if (fresh)
        {
            const std::string name = UiNav::className(&system);
            it->second = name == "cParticleSystem_windstrike" ? Dust::Gust : name == "cParticleSystem_twister" ? Dust::Whirl : Dust::None;
        }
        return it->second;
    }

    // The mean color of the ground of this mod, over all of Ancaria, for each nature of it: 1 sand, 2 snow, 3 earth, 4 grass, 9 and 10 water, of which it is the spray,
    // 15 the stony desert.
    constexpr uint32_t kDust[16] = {0x4D4836, 0xDDBA8A, 0xE0E0EF, 0x605237, 0x64673E, 0x4F502B, 0x555455, 0x767154,
                                    0x443F2F, 0x9DB3B5, 0x9DB3B5, 0x8F7B60, 0x80725E, 0x595C59, 0x4A493F, 0xB6966A};
    // And the game's (00418EF3).
    constexpr uint32_t kTheirs[16] = {0, 0xEFEFC0, 0xE0E0EF, 0x304010, 0x304010, 0x869A26, 0xEF9019, 0x808080,
                                      0xC0C0C0, 0x19C1EF, 0x194AEF, 0x808080, 0x808080, 0xB5B3B3, 0xE3752B, 0xECCB30};

    // What the game was given last for its dust, and what it is to be instead; the newest is at `g_newest`.
    struct Rise
    {
        uint32_t theirs = 0, ours = 0;
        bool there = false;
    };
    std::array<Rise, 16> g_rises;
    size_t g_newest = 0;

    float part(uint32_t of, int at) { return static_cast<float>(of >> at & 255); }

    // The ground that a cloud's color stands for.
    struct Ground
    {
        std::array<float, 3> color{};       // red, green, blue
        float bright = 0.0f, pale = 0.0f;   // pale: 0 grass and earth, 1 sand and snow
    };

    Ground groundOf(uint32_t color)
    {
        constexpr float kAlike = 17.0f;     // no two clouds of the game's are of quite the same color
        const auto alike = [&](uint32_t theirs)
        {
            const auto close = [&](int at) { return std::abs(part(color, at) - part(theirs, at)) <= kAlike; };
            return close(16) && close(8) && close(0);
        };
        Rise from;
        for (size_t i = 0; i < g_rises.size() && !from.there; ++i)
        {
            const Rise& r = g_rises[(g_newest + g_rises.size() - i) % g_rises.size()];
            from = r.there && alike(r.theirs) ? r : from;
        }
        for (size_t i = 1; i < std::size(kTheirs) && !from.there; ++i)          // what came with a savegame was not asked for here
        {
            from = alike(kTheirs[i]) ? Rise{kTheirs[i], kDust[i], true} : from;
        }
        const auto is = [&](int at) { return std::clamp(part(color, at) + part(from.ours, at) - part(from.theirs, at), 0.0f, 255.0f); };
        Ground made{{is(16), is(8), is(0)}};
        made.bright = 0.30f * made.color[0] + 0.59f * made.color[1] + 0.11f * made.color[2];
        made.pale = smooth(90.0f, 170.0f, made.bright);
        return made;
    }

    // The color of one cloud, which is that of the ground it comes from, with a little more or less of everything; `own` is the cloud's, from 0 to 1.
    // On pale ground dust is seen when it is darker, on grass and earth when it is lighter, and grayer then: never twice as bright as the ground, or on dark earth a
    // fire nearby makes a tongue of light of it.
    uint32_t dusty(const Ground& ground, float own)
    {
        constexpr float kGray[3] = {1.040f, 0.995f, 0.885f};    // red, green, blue of dust as bright as 1
        constexpr float kGrayer = 0.4f;
        const float light = kOnDark + (kOnPale - kOnDark) * ground.pale + kVaries * (own - 0.5f);
        const float gray = kGrayer * std::clamp(light / 0.3f, 0.0f, 1.0f);
        uint32_t made = 0;
        for (int i = 0; i < 3; ++i)
        {
            const float c = ground.color[i];
            made |= static_cast<uint32_t>(std::clamp((c + (kGray[i] * ground.bright - c) * gray) * (1.0f + light), 0.0f, 255.0f)) << (16 - 8 * i);
        }
        return made;
    }

    // The game's own view of the world, which has no perspective: whatever goes along its third axis stays where it is in the picture.
    struct View
    {
        float v[16]{};

        explicit View(void* device)
        {
            constexpr size_t kGetTransform = 0x30 / 4;
            constexpr uint32_t kView = 2;
            void* const* const vtable = *static_cast<void* const* const*>(device);
            reinterpret_cast<int32_t(__stdcall*)(void*, uint32_t, float*)>(vtable[kGetTransform])(device, kView, v);
        }
        float along(const Vec& p, int axis) const { return p.x * v[axis] + p.y * v[4 + axis] + p.z * v[8 + axis]; }
        Vec back(float units) const { return {v[2] * units, v[6] * units, v[10] * units}; }
    };

    // What is a cloud's own, from 0 to 255.
    uint32_t own(size_t i, int at) { return static_cast<uint32_t>(i) * 2654435761u >> at & 255; }

    void gust(System& system, void* device)
    {
        const View view(device);
        g.puffs.assign(g.were.size(), {});
        for (size_t i = 0; i < g.puffs.size(); ++i)
        {
            const Particle& p = system.first[i];
            if (p.there() && static_cast<float>(own(i, 24)) < kStay * 256.0f)
            {
                g.puffs[i] = {view.along(p.place, 0), view.along(p.place, 1), p.size, (std::min)(1.0f, p.alpha / 255.0f * kMuch)};
            }
        }
        for (size_t i = 0; i < g.puffs.size(); ++i)
        {
            Particle& p = system.first[i];
            const Puff& it = g.puffs[i];
            if (it.alpha <= 0.0f)
            {
                p.alpha = 0.0f;
                continue;
            }
            float all = 0.0f;
            for (const Puff& other : g.puffs)
            {
                const float x = other.x - it.x, y = other.y - it.y, far2 = x * x + y * y, size2 = other.size * other.size;
                if (far2 < size2)
                {
                    const float part = 1.0f - far2 / size2;
                    all += other.alpha * part * part;
                }
            }
            p.alpha = 255.0f * it.alpha * (std::min)(1.0f, kFull / all);
            p.color = (p.color & 0xFF000000) | dusty(groundOf(p.color), static_cast<float>(own(i, 16)) / 255.0f);
            p.place = p.place + view.back(kBack);
        }
    }

    void whirl(System& system, void* device)
    {
        const View view(device);
        const auto its = [&system](size_t at) { return *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(&system) + at); };
        const Ground ground = groundOf(*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(&system) + kColor));
        const float age = its(kAge), height = its(kHeight), risen = std::clamp(height / kHighest, 0.0f, 1.0f);
        const float most = 255.0f * kThick * (kLowThick + (1.0f - kLowThick) * risen) * (1.0f - smooth(1.2f, 1.9f, its(kUnwound)));
        const float middle = view.along(system.place, 0), low = view.along(system.place, 1), top = view.along(system.place + Vec{0.0f, 0.0f, kTall}, 1);
        for (size_t i = 0; i < g.were.size(); ++i)
        {
            Particle& p = system.first[i];
            const float angle = p.own[0], high = kEven * std::cbrt(p.own[2]) + (1.0f - kEven) * p.own[2], away = p.own[1] * (1.0f + 0.6f * high);
            p.place = system.place + Vec{away * std::cos(angle), away * std::sin(angle), height * high};
            p.size = kSmall + kGrows * high;
            const float band = 0.5f + 0.5f * std::cos(angle - kWinds * high - kTurns * age);
            const float across = view.along(p.place, 0) - middle, at = view.along(p.place, 1), up = at - std::clamp(at, (std::min)(low, top), (std::max)(low, top));
            const float covers = (1.0f - smooth(kBroad + 0.4f * p.size, kBroad + 1.4f * p.size, std::sqrt(across * across + up * up))) *
                                 smooth(-6.0f, 6.0f, p.place.y - system.place.y);
            p.alpha = most * (kBetween + (1.0f - kBetween) * smooth(0.15f, 0.9f, band)) * (1.0f - 0.8f * smooth(0.82f, 1.0f, high)) * (1.0f - (1.0f - kBefore) * covers);
            // The band is what is seen best on this ground, so it is the lighter one on grass and the darker one on sand.
            const float light = (0.12f + 0.76f * band) * (1.0f - ground.pale) + (0.75f - 0.40f * band) * ground.pale;
            p.color = dusty(ground, std::clamp(light + 0.35f * (static_cast<float>(own(i, 16)) / 255.0f - 0.5f), 0.0f, 1.0f));
        }
        g.owns = &system;
    }

    // All of a system's particles, or as good as all systems': `how` are its ways, a bit each.
    void __fastcall hookClouds(void* self, void* edx, void* device, Matrix matrix, uint32_t how, const uint32_t* corners, int a, int b, float c, int d, int e)
    {
        constexpr uint32_t kEachItsOwn = 0x20;      // its color, and its alpha
        g_origClouds(self, edx, device, matrix, self == g.owns ? how | kEachItsOwn : how, corners, a, b, c, d, e);
    }

    void __fastcall hookDraw(void* manager, void* edx, void* device, uint32_t slot, const void* matrix)
    {
        System* const* const systems = *reinterpret_cast<System* const* const*>(static_cast<const uint8_t*>(manager) + kSystems);
        System* const system = systems ? systems[slot & 0xFFFF] : nullptr;
        g.kept.clear();
        g.were.clear();
        if (system && Config::render.smoothFlights)
        {
            even(*system);
        }
        g.owns = nullptr;
        if (system && system->first && system->end > system->first && WorldLight::active())
        {
            const Dust dust = dustIn(*system);
            if (dust != Dust::None)
            {
                g.were.assign(system->first, system->end);
            }
            if (dust == Dust::Gust)
            {
                gust(*system, device);
            }
            else if (dust == Dust::Whirl && g_origClouds)
            {
                whirl(*system, device);
            }
        }
        g_origDraw(manager, edx, device, slot, matrix);
        g.owns = nullptr;
        std::copy(g.were.begin(), g.were.end(), system ? system->first : nullptr);
        for (const Kept& k : g.kept)
        {
            k.which->place = k.place;
            k.which->alpha = k.alpha;
        }
        g.kept.clear();
        g.were.clear();
    }
}

uint32_t Flights::dustOf(uint32_t nature)
{
    return 0xFF000000 | kDust[nature >> 4 & 15];
}

void Flights::rises(uint32_t theirs, uint32_t ours)
{
    g_newest = (g_newest + 1) % g_rises.size();
    g_rises[g_newest] = {theirs, ours, true};
}

void Flights::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Flights: how the game draws its effects was not found in this build, they leave their trails as they always did");
        return;
    }
    Patch::hook(g_origDraw, g_draw.address, &hookDraw, "cParticleManager draws a system");
    if (Sig::resolve(kCloudSigs) == 0)
    {
        Patch::hook(g_origClouds, g_clouds, &hookClouds, "cParticleSystem draws its particles");
    }
}
