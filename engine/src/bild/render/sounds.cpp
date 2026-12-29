// One of the game's sounds, played from here (sounds.h).
#include "pch.h"
#include "render/sounds.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/sound.h"
#include "settings/config/debug.h"

#include <algorithm>
#include <iterator>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kPlaying = 4;                    // Miles' SMP_PLAYING

    using Status = uint32_t(__stdcall*)(void* sample);
    using End = void(__stdcall*)(void* sample);
    using Rate = int32_t(__stdcall*)(void* sample);
    using SetRate = void(__stdcall*)(void* sample, int32_t rate);
    using SetVolumePan = void(__stdcall*)(void* sample, float volume, float pan);
    using SetVolume = void(__stdcall*)(void* sample, float volume);

    template <typename F>
    F miles(const char* name)
    {
        const HMODULE module = GetModuleHandleW(L"mss32.dll");
        return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
    }

    // What of Miles is needed, for a sample on the two channels and for one in space.
    struct Miles
    {
        Status status = miles<Status>("_AIL_sample_status@4"), status3D = miles<Status>("_AIL_3D_sample_status@4");
        End end = miles<End>("_AIL_end_sample@4"), end3D = miles<End>("_AIL_end_3D_sample@4");
        Rate rate = miles<Rate>("_AIL_sample_playback_rate@4"), rate3D = miles<Rate>("_AIL_3D_sample_playback_rate@4");
        SetRate setRate = miles<SetRate>("_AIL_set_sample_playback_rate@8"), setRate3D = miles<SetRate>("_AIL_set_3D_sample_playback_rate@8");
        SetVolumePan setVolume = miles<SetVolumePan>("_AIL_set_sample_volume_pan@12");
        SetVolume setVolume3D = miles<SetVolume>("_AIL_set_3D_sample_volume@8");
        bool all = status && status3D && end && end3D && rate && rate3D && setRate && setRate3D && setVolume && setVolume3D;
    };

    const Miles& api()
    {
        static const Miles s_api;
        return s_api;
    }

    cMSS* system()
    {
        return Addr::cMSS_play && Addr::g_pSound && Addr::cMutex_lock && Addr::cMutex_unlock && api().all ? *Addr::g_pSound : nullptr;
    }

    // The sample a channel plays its sound on: which of its two the game has taken, their status tells.
    struct Sample
    {
        void* of = nullptr;
        bool in3D = false;
    };

    Sample sample(const cMSS& system, const Sounds::Playing& p)
    {
        if (p.channel < 0 || p.channel >= static_cast<int16_t>(std::size(system.channel)))
        {
            return {};
        }
        const cMSS::Channel& c = system.channel[p.channel];
        if (c.sound != p.sound)
        {
            return {};
        }
        if (c.sample && api().status(c.sample) == kPlaying)
        {
            return {c.sample, false};
        }
        return system.in3D && c.sample3D && api().status3D(c.sample3D) == kPlaying ? Sample{c.sample3D, true} : Sample{};
    }

    void set(const Sample& s, float recorded, float speed, float volume, float pan)
    {
        const auto rate = static_cast<int32_t>(std::lround(std::clamp(recorded * speed, 2000.0f, 88200.0f)));
        if (s.in3D)
        {
            api().setRate3D(s.of, rate);
            api().setVolume3D(s.of, volume);
        }
        else
        {
            api().setRate(s.of, rate);
            api().setVolume(s.of, volume, pan);
        }
    }
}

Sounds::Playing Sounds::play(uint32_t sound, float speed, float volume, float pan, bool loop)
{
    Playing p{sound};
    cMSS* const s = system();
    if (!s || !(volume > 0.0f) || !(s->effects > 0.0f))
    {
        return p;
    }
    const float loud = std::clamp(volume, 0.0f, 1.0f) * std::clamp(s->effects, 0.0f, 1.0f);
    // The game's player gives what it starts the volume of all effects. While it starts this one that is this one's: else its first moment could be
    // heard as loud as all the others. Nobody else plays meanwhile: the system's lock is ours, as often as a thread wants it.
    Addr::cMutex_lock(&s->mutex);
    const float effects = s->effects;
    s->effects = loud;
    p.channel = Addr::cMSS_play(s, sound, 0, 0.5f, pan, 0, -1, 1.0f, loop, 0);
    s->effects = effects;
    if (const Sample on = sample(*s, p); on.of)
    {
        p.rate = static_cast<float>(on.in3D ? api().rate3D(on.of) : api().rate(on.of));
        set(on, p.rate, speed, loud, pan);
    }
    Addr::cMutex_unlock(&s->mutex);
    static int s_told = 0;
    if (Config::debug.d3dStats && s_told < 4000)
    {
        ++s_told;
        LOG("Sounds: {} on channel {}, {:.0f} Hz x {:.2f}, volume {:.3f} of {:.2f}{}", sound, p.channel, p.rate, speed, volume, effects, s->in3D ? ", in space" : "");
    }
    return p;
}

bool Sounds::on(const Playing& playing)
{
    const cMSS* const s = system();
    return s && sample(*s, playing).of;
}

void Sounds::change(const Playing& playing, float speed, float volume, float pan)
{
    if (cMSS* const s = system())
    {
        if (const Sample on = sample(*s, playing); on.of)
        {
            set(on, playing.rate, speed, std::clamp(volume, 0.0f, 1.0f) * std::clamp(s->effects, 0.0f, 1.0f), pan);
        }
    }
}

void Sounds::end(Playing& playing)
{
    if (cMSS* const s = system())
    {
        if (const Sample on = sample(*s, playing); on.of)
        {
            (on.in3D ? api().end3D : api().end)(on.of);      // done, not stopped: the game looks for channels that are
        }
    }
    playing.channel = -1;
}
