#include "diag/silence.h"
#include "settings/config/debug.h"
#include "log.h"
#include "patch.h"

#include <windows.h>

namespace
{
    // Miles' ways to say how loud something is, and to start it: a sample, one in space, a stream (the music, the speech).
    using Volume = void(__stdcall*)(void* sound, float volume);
    using VolumePan = void(__stdcall*)(void* sound, float volume, float pan);
    using Start = void(__stdcall*)(void* sound);
    using Read = float(__stdcall*)(void* sound);
    using ReadPan = void(__stdcall*)(void* sound, float* volume, float* pan);
    Volume g_volume3D = nullptr;
    VolumePan g_volume = nullptr, g_volumeStream = nullptr;
    Start g_start = nullptr, g_start3D = nullptr, g_startStream = nullptr;
    Read g_read3D = nullptr;
    ReadPan g_read = nullptr, g_readStream = nullptr;
    float g_part = 0.0f;        // so much of every volume is left

    void __stdcall volume(void* sound, float volume, float pan) { g_volume(sound, volume * g_part, pan); }
    void __stdcall volumeStream(void* sound, float volume, float pan) { g_volumeStream(sound, volume * g_part, pan); }
    void __stdcall volume3D(void* sound, float volume) { g_volume3D(sound, volume * g_part); }

    // What starts without having been told a volume, or was told before this was here, is louder than a whisper can be.
    void hush(void* sound, VolumePan set, ReadPan read)
    {
        float now = 1.0f, pan = 0.5f;
        if (read)
        {
            read(sound, &now, &pan);
        }
        if (now > g_part)
        {
            set(sound, now * g_part, pan);
        }
    }
    void __stdcall start(void* sound)
    {
        hush(sound, g_volume, g_read);
        g_start(sound);
    }
    void __stdcall startStream(void* sound)
    {
        hush(sound, g_volumeStream, g_readStream);
        g_startStream(sound);
    }
    void __stdcall start3D(void* sound)
    {
        if (const float now = g_read3D ? g_read3D(sound) : 1.0f; now > g_part)
        {
            g_volume3D(sound, now * g_part);
        }
        g_start3D(sound);
    }
}

bool Silence::on() { return Config::debug.silent != 0; }

void Silence::install()
{
    if (!on())
    {
        return;
    }
    g_part = Config::debug.silent > 1 ? 0.001f * static_cast<float>(Config::debug.silent) : 0.0f;
    const HMODULE miles = GetModuleHandleW(L"mss32.dll");
    const auto find = [miles](const char* name) { return reinterpret_cast<uintptr_t>(miles ? GetProcAddress(miles, name) : nullptr); };
    const auto hook = [&find](auto& original, const char* name, auto detour) { return Patch::hook(original, find(name), detour, name); };
    g_read = reinterpret_cast<ReadPan>(find("_AIL_sample_volume_pan@12"));
    g_readStream = reinterpret_cast<ReadPan>(find("_AIL_stream_volume_pan@12"));
    g_read3D = reinterpret_cast<Read>(find("_AIL_3D_sample_volume@4"));
    const bool all = hook(g_volume, "_AIL_set_sample_volume_pan@12", &volume) & hook(g_volumeStream, "_AIL_set_stream_volume_pan@12", &volumeStream) &
        hook(g_volume3D, "_AIL_set_3D_sample_volume@8", &volume3D) & hook(g_start, "_AIL_start_sample@4", &start) &
        hook(g_startStream, "_AIL_start_stream@4", &startStream) & hook(g_start3D, "_AIL_start_3D_sample@4", &start3D);
    LOG("Silent: {}", !all ? "NOT everything could be silenced" : g_part > 0.0f ? "this run only whispers ([Debug] Silent)" : "nothing is heard of this run ([Debug] Silent)");
}
