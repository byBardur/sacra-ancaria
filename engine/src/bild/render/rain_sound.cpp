// The rain is heard (rain_sound.h).
#include "pch.h"
#include "render/rain_sound.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "render/sounds.h"
#include "sacred/sound.h"
#include "settings/config/render.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
    constexpr uint32_t kRain = 205, kRush = 208;        // SOUND_FX_RAIN01, SOUND_FX_WATERFALL_LOOP: both in stereo, three seconds that join
    struct Loop
    {
        uint32_t sound = 0;
        Sounds::Playing on;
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

    void play(const Sacred::cMSS& sound, Loop& loop, float volume, double now)
    {
        if (!Sounds::on(loop.on))
        {
            loop.on = {};
            if (volume <= 0.0f || now < loop.again)
            {
                return;
            }
            loop.again = now + 2.0;         // no channel free, no sound at all: not every frame
            loop.on = Sounds::play(loop.sound, 1.0f, volume, 0.5f, true);
            loop.set = volume * sound.effects;
            if (!g.told)
            {
                g.told = true;
                LOG("Rain: heard on channel {}{}", loop.on.channel, Sounds::on(loop.on) ? "" : ", not as it should be");
            }
            return;
        }
        if (volume <= 0.0f)
        {
            Sounds::end(loop.on);
            loop.again = now + 0.5;
            return;
        }
        if (const float loud = volume * sound.effects; std::abs(loud - loop.set) > 0.002f)
        {
            loop.set = loud;
            Sounds::change(loop.on, 1.0f, volume);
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
    // Alone the drops are as soft as a wood by day (-36 LUFS at full volume), and nobody would hear them under the music; the rush (-25.5) makes a rain of them:
    // about -30 for one as it mostly comes, -27 for a storm, which is less than its thunder.
    const float loud[2] = {std::min(1.7f * rain, 1.0f), std::min(rain, 0.85f)};
    for (int i = 0; i < 2; ++i)
    {
        Loop& loop = g.loops[i];
        const float to = rain > 0.02f ? loud[i] : 0.0f, most = passed / (to > loop.volume ? 2.0f : 1.2f);
        loop.volume += std::clamp(to - loop.volume, -most, most);
        play(*sound, loop, loop.volume, now);
    }
}
