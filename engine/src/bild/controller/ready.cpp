// The hero answers at once (ready.h).
#include "controller/ready.h"
#include "game/files.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "settings/config/input.h"
#include "sig.h"
#include "ui/ui_state.h"

#include <windows.h>
#include <cstdint>
#include <cstring>

namespace
{
    using namespace Sacred;

    // Of a creature: what it is about and what it does, each followed by how far it is with it.
    constexpr size_t kAbout = 0xFC, kDoes = 0x150;
    enum : uint16_t { Blow = 4, Shot = 8 };                                     // about
    enum : uint16_t { Stands = 0, Walks = 1, Halts = 2, Strikes = 3, Shoots = 5 };  // does
    constexpr uint16_t kDone = 2;                                               // how far, of a walk
    constexpr DWORD kRhythm = 350;                                              // milliseconds after a swing that stay the game's

    // The parts of a creature's step: what it is about decides what it does next, what it does goes on. Both are cases of a switch, `mov ecx, ebp; call`.
    using Part = void(__fastcall*)(cCreature* self);
    Part g_abouts[15] = {}, g_doings[17] = {};
    void(__fastcall* g_step)(cCreature* self, void* edx, float seconds) = nullptr;
    uintptr_t g_stepAt = 0, g_aboutTable = 0, g_doingTable = 0;

    const Sig::Entry kSigs[] = {
        {"step of a creature", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 A1 ?? ?? ?? ?? 64 89 25 00 00 00 00 81 EC 30 02 00 00 53 33 DB 55 56 3B C3 57 8B E9", 0, Sig::Take::Match, &g_stepAt},   // 005375C0
        {"what it is about", "33 C0 66 8B 85 FC 00 00 00 83 F8 0E 0F 87 ?? ?? ?? ?? FF 24 85", 21, Sig::Take::Abs32, &g_aboutTable},                                                                 // 00539821
        {"what it does", "33 C0 66 8B 85 50 01 00 00 83 F8 10 0F 87 ?? ?? ?? ?? FF 24 85", 21, Sig::Take::Abs32, &g_doingTable},                                                                     // 00539916
    };

    bool g_ready = false;
    DWORD g_swung = 0;                      // when the last swing was over
    uint32_t g_was = 0;                     // what he was about a frame ago

    template <class T>
    T& at(cCreature* creature, size_t offset)
    {
        return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(creature) + offset);
    }

    Part part(uintptr_t table, size_t i)
    {
        const auto* code = reinterpret_cast<const uint8_t*>(reinterpret_cast<const uint32_t*>(table)[i]);
        if (code[0] != 0x8B || code[1] != 0xCD || code[2] != 0xE8)
        {
            return nullptr;
        }
        int32_t to;
        memcpy(&to, code + 3, sizeof(to));
        return reinterpret_cast<Part>(reinterpret_cast<uintptr_t>(code) + 7 + to);
    }

    cCreature* hero()
    {
        cObjectManager* const manager = UiState::mode() == UiState::Mode::Game ? cObjectManager::instance() : nullptr;
        cCreature* const who = manager ? manager->hero() : nullptr;
        return who && who->health > 0 ? who : nullptr;
    }

    bool fights(uint16_t about) { return about == Blow || about == Shot; }
    bool swings(uint16_t does) { return does == Strikes || does == Shoots; }

    // What he would do at his next steps without anything having to end first. `fresh`: the order is new, and he may be walking.
    void settle(cCreature* who, bool fresh)
    {
        for (int i = 0; i < 6; ++i)
        {
            const uint32_t about = at<uint32_t>(who, kAbout), does = at<uint32_t>(who, kDoes);
            const uint16_t whom = static_cast<uint16_t>(about), what = static_cast<uint16_t>(does);
            const bool over = what == Halts || does == (Walks | kDone << 16);
            if (!over && !(fights(whom) && (what == Stands || (fresh && what == Walks))))
            {
                return;
            }
            fresh = false;
            if (fights(whom))
            {
                g_abouts[whom](who);
            }
            const uint16_t now = at<uint16_t>(who, kDoes);
            if (now == Walks || now == Halts || swings(now))
            {
                g_doings[now](who);
            }
            if (at<uint32_t>(who, kAbout) == about && at<uint32_t>(who, kDoes) == does)
            {
                return;
            }
        }
    }

    void __fastcall step(cCreature* self, void* edx, float seconds)
    {
        const bool his = GameFiles::adds(Config::input.ready) && self == hero();
        const uint16_t did = his ? at<uint16_t>(self, kDoes) : 0;
        g_step(self, edx, seconds);
        if (!his)
        {
            return;
        }
        const DWORD now = GetTickCount();
        if (swings(did) && !swings(at<uint16_t>(self, kDoes)))
        {
            g_swung = now;
        }
        if (now - g_swung > kRhythm && GameScript::alone())
        {
            settle(self, false);
        }
    }
}

void Ready::install()
{
    Sig::resolve(kSigs);
    if (!g_stepAt || !g_aboutTable || !g_doingTable)
    {
        LOG("Ready: not with this game");
        return;
    }
    for (size_t i = 0; i < std::size(g_abouts); ++i)
    {
        g_abouts[i] = part(g_aboutTable, i);
    }
    for (size_t i = 0; i < std::size(g_doings); ++i)
    {
        g_doings[i] = part(g_doingTable, i);
    }
    g_ready = g_abouts[Blow] && g_abouts[Shot] && g_doings[Walks] && g_doings[Halts] && g_doings[Strikes] && g_doings[Shoots];
    if (g_ready)
    {
        Patch::hook(g_step, g_stepAt, &step, "cCreature::step");
    }
    LOG("Ready: {}", !g_ready ? "the steps are not where they were" : GameFiles::adds(Config::input.ready) ? "on" : "off");
}

void Ready::onFrame()
{
    if (!g_ready || !GameFiles::adds(Config::input.ready))
    {
        return;
    }
    cCreature* const who = hero();
    const uint32_t about = who ? at<uint32_t>(who, kAbout) : 0;
    if (who && about != g_was && fights(static_cast<uint16_t>(about)) && GetTickCount() - g_swung > kRhythm && GameScript::alone())
    {
        settle(who, true);
    }
    g_was = who ? at<uint32_t>(who, kAbout) : 0;
}
