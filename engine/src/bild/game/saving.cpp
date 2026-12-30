// A savegame by the game's own hand (saving.h).
#include "game/saving.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "game/savegames.h"
#include "render/frame_hooks.h"
#include "log.h"
#include "patch.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "sacred/ui.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

using namespace Sacred;

namespace
{
    // The savegame window's request (its class is made by the factory ENG 008080A0). cEngine::receiveEvent notes the number and the name and
    // sets kQueued in the engine's flags; its loop then writes Save\\GAMEnn.PAK.
    struct SaveEvent
    {
        uintptr_t vtable = Addr::cSaveEvent_vtable;
        uint32_t code = 0xF;
        uint32_t sub = 2;               // save
        uint32_t slot = Saving::kFirstFree;
        uint32_t flags = 0;             // goes into the savegame's header
        uint32_t picture = 0;           // 1: takes one of the frame, which there is not any more
        uint32_t checkWindows = 1;      // refused while a trade, a chest, ... is open
        uint32_t unused = 0;
        const char* name = nullptr;     // at most 60 characters, Windows-1252
    };
    static_assert(sizeof(SaveEvent) == 0x24);

    constexpr uint32_t kSave = 2, kLoad = 1;                // of the event
    constexpr uint32_t kSaving = 0xC0, kQueuedLoad = 0x200, kBusy = 0x2C0;       // of the engine's flags: asked for / being written, and loading
    constexpr size_t kSlot = 0x68;                          // uint16 in the engine: the number it writes

    constexpr uint32_t kOwn = Savegames::kAuto - 1, kHighest = 0x7FFE;           // the player's numbers; the game sorts them as signed words

    cEngine* g_engine = nullptr;

    // Only when Windows says that there is no such file. (The game took every number whose file it could not open: also one that something held.)
    bool isFree(uint32_t number)
    {
        if (GetFileAttributesA(Saving::file(number).c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            return false;
        }
        const DWORD why = GetLastError();
        return why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND;
    }

    // In the place of ENG 00619B80, which looks for the first free number up to 509 and says 511 for ever when they are all taken. The engine asks when it was
    // given none: the game's own savegame window for a new one, and its scripts. (Sacred Gear replaces that function by one that looks in the game's own
    // folder, wherever this way to play keeps its savegames: every new one went to the same number, over the last.)
    uint32_t __fastcall hookFirstFree(void*, void*)
    {
        const uint32_t n = Saving::unused();
        LOG("Saving: a number for a new savegame: {}", n);
        return n ? n : kHighest + 1;
    }

    const char* reason(bool loading)
    {
        g_engine = FrameHooks::engine();
        if (!g_engine || !Addr::cSaveEvent_vtable || !Addr::g_pUiManager || !Addr::g_pObjectManager || !Addr::cObjectManager_hero)
        {
            return "there is no world";
        }
        const cUI_Manager* ui = *Addr::g_pUiManager;
        if (!ui || (ui->flags & (cUI_Manager::inGame | cUI_Manager::inMenus | cUI_Manager::cinematic)) != cUI_Manager::inGame ||
            (g_engine->flags & (kBusy | cEngine::loading)))
        {
            return "the game is in its menus, loads, saves or shows a scene";
        }
        if (!Addr::g_hasAddon.address || *Addr::g_hasAddon)     // set in a network game
        {
            return "it is a network game";
        }
        if (loading)
        {
            return nullptr;             // a fallen hero is what it is wanted for: the game's own key for it asks for no more than this, either (ENG 006187E3)
        }
        cObjectManager* objects = cObjectManager::instance();
        const cCreature* hero = objects ? objects->hero() : nullptr;
        return !hero || hero->health <= 0 ? "the hero is not alive" : nullptr;
    }

    // Also asked when the card is lost: the world is as the last frame left it then, but nobody knows what the driver did on its way out. No C++
    // objects here (__try).
    const char* send(uint32_t sub, uint32_t number, const char* name, bool picture, bool anyWindow)
    {
        __try
        {
            if (const char* why = reason(sub == kLoad))
            {
                return why;
            }
            SaveEvent event;
            event.sub = sub;
            event.slot = number;
            event.picture = picture ? 1 : 0;
            event.checkWindows = anyWindow ? 0 : 1;
            event.name = name;
            using ReceiveEvent = uint32_t(__thiscall*)(void*, void*);
            (*reinterpret_cast<ReceiveEvent* const*>(g_engine))[0](g_engine, &event);
            return g_engine->flags & (sub == kLoad ? kQueuedLoad : kSaving) ? nullptr : "the game refused (a trade, a chest or another window is open)";
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return "the world could not be read";
        }
    }
}

const char* Saving::refusal()
{
    return reason(false);
}

void Saving::install()
{
    if (!Addr::saveFirstFreeCall || !Patch::redirectCall(Addr::saveFirstFreeCall, reinterpret_cast<const void*>(&hookFirstFree)))
    {
        LOG("Saving: the game looks for free numbers itself");
    }
}

uint32_t Saving::unused()
{
    const std::string one = file(1);
    uint32_t highest = 0;
    WIN32_FIND_DATAA found;
    const HANDLE h = FindFirstFileA((one.substr(0, one.find_last_of("\\/") + 1) + "GAME*.PAK").c_str(), &found);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            const uint32_t n = static_cast<uint32_t>(std::strtoul(found.cFileName + 4, nullptr, 10));
            highest = n <= kOwn ? std::max(highest, n) : highest;
        } while (FindNextFileA(h, &found));
        FindClose(h);
    }
    for (uint32_t n = highest + 1; n <= kOwn; ++n)
    {
        if (isFree(n))
        {
            return n;
        }
    }
    for (uint32_t n = 1; n <= kHighest; ++n)
    {
        if ((n <= kOwn || n > Savegames::kAutoLast) && isFree(n))
        {
            return n;
        }
    }
    return 0;
}

const char* Saving::ask(uint32_t number, const char* name, bool picture, bool anyWindow)
{
    if (number == kFirstFree && !(number = unused()))
    {
        return "there is no free number";
    }
    return send(kSave, number, name, picture, anyWindow);
}

const char* Saving::load(uint32_t number)
{
    if (const char* why = refusal())
    {
        LOG("Saving: number {} is asked for although {}", number, why);
    }
    return send(kLoad, number, nullptr, false, true);
}

bool Saving::busy()
{
    const cEngine* const engine = FrameHooks::engine();
    return engine && (engine->flags & kSaving);
}

void Saving::forget()
{
    if (g_engine)
    {
        g_engine->flags &= ~kSaving;
    }
}

uint32_t Saving::number()
{
    return g_engine ? *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(g_engine) + kSlot) : 0;
}

std::string Saving::file(uint32_t number)
{
    char name[32];
    std::snprintf(name, sizeof(name), "Save\\GAME%02u.PAK", number);
    return GameFiles::opened(name);
}
