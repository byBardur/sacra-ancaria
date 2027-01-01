// Lightning and its thunder (storm.h).
#include "pch.h"
#include "render/storm.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/sound.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace
{
    struct
    {
        bool heavy = false, storm = false;      // it pours; and this rain is a storm
        bool asked = false, first = false;      // the player's; and nothing of it has struck yet
        float wait = 0.0f;                      // seconds until the next one strikes
        float age = 100.0f;                     // since the last one did
        float close = 0.0f;                     // 0 far away, 1 close by
        float thunder = -1.0f;                  // seconds until its thunder is here; less than 0: it was, or there is none
        uint32_t seed = 0;
        Storm::Flash from;
        float held = -1.0f;
    } g;

    float roll()
    {
        static std::minstd_rand s_dice(Config::debug.storm ? 7u : static_cast<uint32_t>(GetTickCount64()) | 1u);     // [Debug] Storm: the same ones every time
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(s_dice);
    }

    // A far one is lower and softer. The sound system has one volume for all it plays: this channel's own is set right after it starts.
    void thunder(float close)
    {
        constexpr uint32_t kFirst = 200, kMany = 5;     // SOUND_FX_THUNDER01...
        Sacred::cMSS* const sound = Sacred::Addr::cMSS_play && Sacred::Addr::g_pSound ? *Sacred::Addr::g_pSound : nullptr;
        if (!sound)
        {
            return;
        }
        const uint32_t which = kFirst + std::min(static_cast<uint32_t>(roll() * kMany), kMany - 1);
        const float pitch = 0.5f - 0.13f * (1.0f - close) - 0.05f * roll(), pan = 0.3f + 0.4f * roll();
        const int16_t channel = Sacred::Addr::cMSS_play(sound, which, 0, pitch, pan, 0, -1, 1.0f, 0, 0);
        const float volume = std::clamp(sound->effects, 0.0f, 1.0f) * (0.26f + 0.44f * close);
        if (channel >= 0 && channel < static_cast<int16_t>(std::size(sound->channel)))
        {
            using Volume = void(__stdcall*)(void* sample, float volume);
            using VolumePan = void(__stdcall*)(void* sample, float volume, float pan);
            const HMODULE miles = GetModuleHandleW(L"mss32.dll");
            const Sacred::cMSS::Channel& c = sound->channel[channel];
            if (sound->in3D && c.sample3D)
            {
                if (const auto set = reinterpret_cast<Volume>(GetProcAddress(miles, "_AIL_set_3D_sample_volume@8")))
                {
                    set(c.sample3D, volume);
                }
            }
            else if (const auto set = reinterpret_cast<VolumePan>(GetProcAddress(miles, "_AIL_set_sample_volume_pan@12")); set && c.sample)
            {
                set(c.sample, volume, pan);
            }
        }
        LOG("Storm: thunder {} of a lightning {:.2f} close, channel {}, volume {:.2f} of {:.2f}", which - kFirst + 1, close, channel, volume, sound->effects);
    }
}

float Storm::pulse(float age, uint32_t seed)
{
    if (!(age >= 0.0f && age < 2.5f))
    {
        return 0.0f;
    }
    const auto chance = [seed](uint32_t salt) {
        uint32_t x = seed * 2654435761u + salt * 1013904223u;
        x = (x ^ (x >> 16)) * 2246822519u;
        x = (x ^ (x >> 13)) * 3266489917u;
        return static_cast<float>((x ^ (x >> 16)) >> 8) / 16777216.0f;
    };
    const auto one = [age](float at, float high, float fades) {
        const float t = age - at;
        return t <= 0.0f ? 0.0f : high * std::min(t / 0.02f, 1.0f) * std::exp(-std::max(t - 0.02f, 0.0f) / fades);
    };
    const float second = 0.11f + 0.08f * chance(1), third = second + 0.17f + 0.16f * chance(2);
    float bright = one(0.0f, 0.42f + 0.25f * chance(3), 0.045f) + one(second, 0.88f, 0.075f) + one(second, 0.12f, 0.45f);
    if (chance(4) < 0.6f)
    {
        bright += one(third, 0.28f + 0.30f * chance(5), 0.09f);
    }
    return bright > 0.003f ? std::min(bright, 1.0f) : 0.0f;
}

void Storm::hold(float age, float azimuth, float slope)
{
    g.held = age;
    g.from = {0.0f, azimuth, slope};
}

Storm::Flash Storm::now(float rain, float passed, bool asked)
{
    if (g.held >= 0.0f)
    {
        return {pulse(g.held, 7), g.from.azimuth, g.from.slope};
    }
    const int every = Config::debug.storm;
    if (!Config::render.storms || passed < 0.0f || passed > 5.0f)
    {
        g.heavy = g.storm = false;
        g.age = 100.0f;
        g.thunder = -1.0f;
        return {};
    }
    if (asked != g.asked)
    {
        g.asked = g.first = asked;
        g.heavy = false;        // the rain that is left of it is looked at anew
    }
    // The game's rains have 600 to 1200 drops: the half with the most of them, and of those two in three. Of Ancaria's own (weather.h) only the thunderstorms pour.
    const bool heavy = every > 0 || asked || rain > (g.heavy ? 0.60f : 0.74f);
    if (heavy && !g.heavy)
    {
        g.storm = every > 0 || asked || Config::render.weather || roll() < 0.67f;
        g.wait = every > 0 ? static_cast<float>(every) : asked ? 2.5f + 1.5f * roll() : 3.0f + 9.0f * roll();
    }
    g.heavy = heavy;
    g.age += passed;
    if (g.heavy && g.storm && (g.wait -= passed) <= 0.0f)
    {
        g.wait = every > 0 ? static_cast<float>(every) : asked ? 5.0f + std::min(-8.0f * std::log(1.0f - 0.98f * roll()), 25.0f)
            : 12.0f + std::min(-20.0f * std::log(1.0f - 0.98f * roll()), 60.0f);
        g.age = 0.0f;
        g.seed = static_cast<uint32_t>(roll() * 1e6f);
        g.close = g.first ? 0.70f + 0.30f * roll() : std::pow(roll(), 1.4f);
        g.first = false;
        g.thunder = 0.5f + 3.6f * (1.0f - g.close);     // sound takes three times as long, but nobody would hear the two as one
        // From where the sun and the moon stand by turns: the passes look for shadows on that side.
        g.from.azimuth = -36.0f + 52.0f * roll();
        g.from.slope = 0.42f + 0.45f * roll();
    }
    if (g.thunder >= 0.0f && (g.thunder -= passed) < 0.0f)
    {
        thunder(g.close);
    }
    return {pulse(g.age, g.seed) * (0.45f + 0.55f * g.close), g.from.azimuth, g.from.slope};
}
