// What is seen of an art ends with the art (endings.h).
#include "pch.h"
#include "render/endings.h"
#include "log.h"
#include "patch.h"
#include "settings/config/ui.h"
#include "sig.h"

#include <cstring>

namespace
{
    constexpr float kEnds = 2.0f;                   // seconds: what the game gives both

    uintptr_t g_look = 0, g_whirl = 0;
    void(__fastcall* g_origLook)(void*, void*, float) = nullptr;
    void(__fastcall* g_origWhirl)(void*, void*, float) = nullptr;

    const Sig::Entry kSigs[] = {
        {"cObject3D: how long it looks as it does", "A1 ?? ?? ?? ?? 89 41 58 8B 41 60 48 83 F8 14", 0, Sig::Take::Match, &g_look},                      // 0044A520
        {"cParticleSystem_twister goes on", "51 D9 44 24 08 56 57 8B F9 D8 87 A8 20 00 00", 0, Sig::Take::Match, &g_whirl},                             // 007888E0
    };

    template <class T>
    T get(const void* self, size_t at)
    {
        T value;
        std::memcpy(&value, static_cast<const uint8_t*>(self) + at, sizeof(value));
        return value;
    }

    template <class T>
    void put(void* self, size_t at, T value)
    {
        std::memcpy(static_cast<uint8_t*>(self) + at, &value, sizeof(value));
    }

    // Once a frame for whoever is there. A skin of stone is a look of its own for as long as the art lasts, and then the game gives him the one that comes and
    // goes five times a second, for two seconds. He gets it before the end instead, for the time that is left; at the end of that one the game undoes it itself.
    void __fastcall hookLook(void* self, void* edx, float seconds)
    {
        constexpr size_t kHow = 0x60, kLeft = 0x68;
        constexpr uint32_t kStone = 7, kStoneBlinks = 8;
        g_origLook(self, edx, seconds);
        if (Config::ui.lasting && get<uint32_t>(self, kHow) == kStone && get<float>(self, kLeft) <= kEnds)
        {
            put(self, kHow, kStoneBlinks);
        }
    }

    // The whirlwind: it rises, turns until its time is over, and unwinds, half of it in a second.
    void __fastcall hookWhirl(void* self, void* edx, float seconds)
    {
        constexpr size_t kAge = 0x20A8, kState = 0x20B4, kLife = 0x20C8;
        constexpr uint32_t kTurns = 1, kUnwinds = 2;
        if (Config::ui.lasting && get<uint32_t>(self, kState) == kTurns && get<float>(self, kAge) + seconds > get<float>(self, kLife) - kEnds)
        {
            put(self, kState, kUnwinds);
        }
        g_origWhirl(self, edx, seconds);
    }
}

void Endings::install()
{
    Sig::resolve(kSigs);
    if (g_look)
    {
        Patch::hook(g_origLook, g_look, &hookLook, "cObject3D: how long it looks as it does");
    }
    if (g_whirl)
    {
        Patch::hook(g_origWhirl, g_whirl, &hookWhirl, "cParticleSystem_twister goes on");
    }
    if (!g_look || !g_whirl)
    {
        LOG("Endings: not all of it was found in this build, some arts are seen for two seconds more than they last");
    }
}
