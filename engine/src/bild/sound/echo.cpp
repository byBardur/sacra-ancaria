// The echo of caves and rooms (echo.h).
#include "sound/echo.h"
#include "log.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "sacred/sound.h"
#include "settings/config/sound.h"
#include "sound/space.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    using namespace Sacred;

    constexpr Echo::Place kOutside{"outside", 0.0f, 0.0f, 1.0f, 0.0f};
    constexpr Echo::Place kCave{"cave", 2.1f, 0.022f, 0.7f, 0.30f};
    constexpr Echo::Place kRoom{"room", 0.45f, 0.006f, 0.6f, 0.12f};
    constexpr float kComes = 0.8f, kGoes = 0.5f;    // seconds an echo needs to come and to go when the hero walks in or out
    constexpr double kLooks = 0.1;                  // where he is
    constexpr double kStill = 1.5;                  // seconds without a picture of the world: the menus
    constexpr uint32_t kPlaying = 4;                // of a sample

    struct Miles
    {
        template <typename F>
        static F of(const char* name)
        {
            const HMODULE module = GetModuleHandleW(L"mss32.dll");
            return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
        }

        using Reverb = void(__stdcall*)(void* driver, float seconds, float after, float high);
        using Levels = void(__stdcall*)(void* driverOrSample, float dry, float wet);
        Reverb reverb = of<Reverb>("_AIL_set_digital_master_reverb@16");
        Levels master = of<Levels>("_AIL_set_digital_master_reverb_levels@12"), sample = of<Levels>("_AIL_set_sample_reverb_levels@12");
        bool all = reverb && master && sample;
    };

    // The first of a sample of Miles 6.6: looked at in every frame for each channel, it is read here and not asked for, since every question waits for the
    // library's lock, and the thread that mixes holds it. What is told is asked for once: `g.known`.
    struct HSample
    {
        uint8_t _00[0x08];
        uint32_t status;
        uint8_t _0c[0x74 - 0x0C];
        float wet, dry;
    };
    static_assert(offsetof(HSample, wet) == 0x74 && offsetof(HSample, dry) == 0x78);

    struct
    {
        const Echo::Place* place = &kOutside;       // whose echo the library was told of last
        const Echo::Place* here = &kOutside;        // where the hero is
        const Echo::Place* stands = &kOutside;      // ... and was when the world was last drawn
        float loud = 0.0f, told = 0.0f;
        double last = 0.0, looked = 0.0, drawn = -100.0;
        int known = 0;                              // the fields are where they are thought to be: 1; they aren't: -1
    } g;

    double seconds()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) * s_tick;
    }

    // Only while the world is drawn: when another is loaded its pieces are gone before the last pictures of the old one are.
    const Echo::Place* placeOfHero(bool dungeon)
    {
        if (dungeon)
        {
            return &kCave;
        }
        cObjectManager* const objects = Addr::g_pObjectManager ? cObjectManager::instance() : nullptr;
        const cCreature* const hero = objects ? objects->hero() : nullptr;
        if (!hero)
        {
            return &kOutside;
        }
        const double column = hero->x / 53.66563, row = hero->y / 53.66563;
        return WorldLight::underRoof(48.0 * (column - row), 24.0 * (column + row)) ? &kRoom : &kOutside;
    }

    // What part of a sound the place gives back, by its slot in sound.pak: none of music, jingles and clicks, half of a voice, which is there to be understood.
    float share(uint32_t sound)
    {
        const bool music = sound >= 6500 && sound < 6800, page = sound >= 7000 && sound < 7200 && !(sound >= 7012 && sound <= 7018);
        return music || page ? 0.0f : sound >= 16000 ? 0.5f : 1.0f;
    }

    void tell(const Miles& miles, void* driver, double passed)
    {
        const bool other = g.here != g.place;
        const float to = other ? 0.0f : g.place->loud, step = static_cast<float>(passed) * 0.3f / (to > g.loud ? kComes : kGoes);
        g.loud += std::clamp(to - g.loud, -step, step);
        if (other && g.loud <= 0.0f)
        {
            // One echo has gone before another comes: the library starts anew with it.
            g.place = g.here;
            if (g.place->loud > 0.0f)
            {
                miles.reverb(driver, g.place->seconds, g.place->after, g.place->high);
            }
            LOG("Echo: {}", g.place->name);
        }
        if (std::fabs(g.loud - g.told) > 0.004f || (g.loud != g.told && (g.loud <= 0.0f || g.loud == to)))
        {
            miles.master(driver, 1.0f, g.loud);
            g.told = g.loud;
        }
    }
}

void Echo::now(bool dungeon)
{
    g.drawn = seconds();
    if (g.drawn - g.looked > kLooks)
    {
        g.looked = g.drawn;
        g.stands = placeOfHero(dungeon);
    }
}

void Echo::onFrame()
{
    const double now = seconds(), passed = std::clamp(now - g.last, 0.0, 0.25);
    g.last = now;
    cMSS* const sound = Config::sound.echo && Addr::g_pSound ? *Addr::g_pSound : nullptr;
    if (!sound || !sound->driver)
    {
        return;
    }
    g.here = now - g.drawn > kStill ? &kOutside : g.stands;
    Space::place(*g.here);
    if (sound->in3D)
    {
        return;         // what places the sounds has an echo of its own
    }
    static const Miles s_miles;
    if (!s_miles.all || (g.here == g.place && g.place == &kOutside && g.told <= 0.0f))
    {
        return;
    }
    tell(s_miles, sound->driver, passed);
    if (g.told <= 0.0f || g.known < 0)
    {
        return;
    }
    for (const cMSS::Channel& c : sound->channel)
    {
        const HSample* const sample = static_cast<const HSample*>(c.sample);
        if (!sample || sample->status != kPlaying)
        {
            continue;
        }
        const float wet = share(c.sound);
        if (sample->wet == wet)
        {
            continue;
        }
        s_miles.sample(c.sample, 1.0f, wet);
        if (!g.known)
        {
            g.known = sample->wet == wet && sample->dry == 1.0f ? 1 : -1;
            LOG("Echo: a sample of the library is {}", g.known > 0 ? "as expected" : "another one: no echo");
            if (g.known < 0)
            {
                s_miles.sample(c.sample, 1.0f, 0.0f);
                s_miles.master(sound->driver, 1.0f, 0.0f);
                return;
            }
        }
    }
}
