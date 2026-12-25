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
    Volume g_volume3D = nullptr;
    VolumePan g_volume = nullptr, g_volumeStream = nullptr;
    Start g_start = nullptr, g_start3D = nullptr, g_startStream = nullptr;

    void __stdcall volume(void* sound, float, float pan) { g_volume(sound, 0.0f, pan); }
    void __stdcall volumeStream(void* sound, float, float pan) { g_volumeStream(sound, 0.0f, pan); }
    void __stdcall volume3D(void* sound, float) { g_volume3D(sound, 0.0f); }
    void __stdcall start(void* sound)
    {
        g_volume(sound, 0.0f, 0.5f);
        g_start(sound);
    }
    void __stdcall startStream(void* sound)
    {
        g_volumeStream(sound, 0.0f, 0.5f);
        g_startStream(sound);
    }
    void __stdcall start3D(void* sound)
    {
        g_volume3D(sound, 0.0f);
        g_start3D(sound);
    }
}

bool Silence::on() { return Config::debug.silent; }

void Silence::install()
{
    if (!on())
    {
        return;
    }
    const HMODULE miles = GetModuleHandleW(L"mss32.dll");
    const auto hook = [miles](auto& original, const char* name, auto detour) {
        return Patch::hook(original, reinterpret_cast<uintptr_t>(miles ? GetProcAddress(miles, name) : nullptr), detour, name);
    };
    const bool all = hook(g_volume, "_AIL_set_sample_volume_pan@12", &volume) & hook(g_volumeStream, "_AIL_set_stream_volume_pan@12", &volumeStream) &
        hook(g_volume3D, "_AIL_set_3D_sample_volume@8", &volume3D) & hook(g_start, "_AIL_start_sample@4", &start) &
        hook(g_startStream, "_AIL_start_stream@4", &startStream) & hook(g_start3D, "_AIL_start_3D_sample@4", &start3D);
    LOG("Silent: {}", all ? "nothing is heard of this run ([Debug] Silent)" : "NOT everything could be silenced");
}
