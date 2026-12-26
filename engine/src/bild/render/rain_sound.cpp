// The rain is heard (rain_sound.h).
#include "pch.h"
#include "render/rain_sound.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/sound.h"
#include "settings/config/render.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
    constexpr uint32_t kRain = 205, kRush = 208;        // SOUND_FX_RAIN01, SOUND_FX_WATERFALL_LOOP: both in stereo, three seconds that join
    constexpr uint32_t kPlaying = 4;                    // Miles' SMP_PLAYING

    struct Loop
    {
        uint32_t sound = 0;
        int16_t channel = -1;
        float volume = 0.0f, set = -1.0f;       // how loud it is, before the game's own volume; what the channel was told last
        double again = 0.0;                     // not started before
    };

    struct
    {
        Loop loops[2] = {{kRain}, {kRush}};
        float rain = 0.0f;
        double shown = -100.0, last = 0.0;      // when the lit world was drawn last; the last picture
        bool told = false;
    } g;

    double seconds() { return static_cast<double>(GetTickCount64()) * 0.001; }

    template <typename F>
    F miles(const char* name)
    {
        const HMODULE module = GetModuleHandleW(L"mss32.dll");
        return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
    }

    using Status = uint32_t(__stdcall*)(void* sample);
    using End = void(__stdcall*)(void* sample);
    using VolumePan = void(__stdcall*)(void* sample, float volume, float pan);

    // The sample it plays on; null: the channel has gone to another sound, or stands still.
    void* sample(const Sacred::cMSS& sound, const Loop& loop)
    {
        static const Status s_status = miles<Status>("_AIL_sample_status@4");
        if (loop.channel < 0 || loop.channel >= static_cast<int16_t>(std::size(sound.channel)) || !s_status)
        {
            return nullptr;
        }
        const Sacred::cMSS::Channel& c = sound.channel[loop.channel];
        return c.sound == loop.sound && c.sample && s_status(c.sample) == kPlaying ? c.sample : nullptr;
    }

    void play(Sacred::cMSS* sound, Loop& loop, float volume, double now)
    {
        static const VolumePan s_volume = miles<VolumePan>("_AIL_set_sample_volume_pan@12");
        static const End s_end = miles<End>("_AIL_end_sample@4");
        void* on = sample(*sound, loop);
        if (!on && volume > 0.0f && now >= loop.again && s_volume && s_end)
        {
            loop.again = now + 2.0;         // no channel free, no sound at all: not every frame
            loop.set = -1.0f;
            loop.channel = Sacred::Addr::cMSS_play(sound, loop.sound, 0, 0.5f, 0.5f, 0, -1, 1.0f, 1, 0);
            on = sample(*sound, loop);
            if (!g.told)
            {
                g.told = true;
                LOG("Rain: heard on channel {}{}", loop.channel, on ? "" : ", not as it should be");
            }
        }
        if (!on)
        {
            loop.channel = -1;
            return;
        }
        if (volume <= 0.0f)
        {
            s_end(on);                      // done, not stopped: the game looks for channels that are
            loop.channel = -1;
            loop.again = now + 0.5;
            return;
        }
        const float loud = std::clamp(volume * std::clamp(sound->effects, 0.0f, 1.0f), 0.0f, 1.0f);
        if (std::abs(loud - loop.set) > 0.002f)
        {
            loop.set = loud;
            s_volume(on, loud, 0.5f);
        }
    }
}

void RainSound::now(float rain)
{
    g.rain = rain;
    g.shown = seconds();
}

void RainSound::onFrame()
{
    const double now = seconds();
    const float passed = static_cast<float>(std::clamp(now - g.last, 0.0, 0.25));
    g.last = now;
    // The world stands still for a moment now and then (the game saves): that is no end of the rain.
    const float rain = Config::render.rainSound && now - g.shown < 0.4 ? g.rain : 0.0f;
    if (rain <= 0.0f && g.loops[0].volume <= 0.0f && g.loops[1].volume <= 0.0f)
    {
        return;
    }
    Sacred::cMSS* const sound = Sacred::Addr::cMSS_play && Sacred::Addr::g_pSound ? *Sacred::Addr::g_pSound : nullptr;
    if (!sound)
    {
        return;
    }
    // Alone the drops are as soft as a wood by day (-36 LUFS at full volume); with the rush a storm comes up to it, well below its thunder.
    const float loud[2] = {std::min(1.7f * rain, 1.0f), 0.6f * std::pow(rain, 1.3f)};
    for (int i = 0; i < 2; ++i)
    {
        Loop& loop = g.loops[i];
        const float to = rain > 0.02f ? loud[i] : 0.0f, most = passed / (to > loop.volume ? 2.0f : 1.2f);
        loop.volume += std::clamp(to - loop.volume, -most, most);
        play(sound, loop, loop.volume, now);
    }
}
