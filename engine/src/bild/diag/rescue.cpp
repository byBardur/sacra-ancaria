#include "diag/rescue.h"
#include "game/files.h"
#include "log.h"
#include "render/frame_hooks.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "sacred/ui.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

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
        uint32_t slot = kFirstFree;
        uint32_t flags = 0;             // goes into the savegame's header
        uint32_t picture = 0;           // 1: takes one of the frame, which there is not any more
        uint32_t checkWindows = 1;      // refused while a trade, a chest, ... is open
        uint32_t unused = 0;
        const char* name = nullptr;     // at most 60 characters, Windows-1252

        static constexpr uint32_t kFirstFree = 0xFFFF;
    };
    static_assert(sizeof(SaveEvent) == 0x24);

    constexpr uint32_t kSaving = 0xC0, kBusy = 0x2C0;       // of the engine's flags: asked for / being written, and loading
    constexpr size_t kSlot = 0x68;                          // uint16 in the engine: the number it writes

    Rescue::State g_state = Rescue::State::None;
    cEngine* g_engine = nullptr;
    char g_name[32] = {};           // as the game calls it: Save\\GAMEnn.PAK
    std::string g_file;             // where that is: each of the launcher's ways to play has a folder of its own for them (26/12/2026: looked for in the
                                    // one of Vanilla, what the game had saved well was told as lost)

    bool there()
    {
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        return GetFileAttributesExA(g_file.c_str(), GetFileExInfoStandard, &data) && !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            (data.nFileSizeLow || data.nFileSizeHigh);
    }

    // Why the world cannot be saved now, nullptr if it can.
    const char* refusal()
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
        cObjectManager* objects = cObjectManager::instance();
        const cCreature* hero = objects ? objects->hero() : nullptr;
        return !hero || hero->health <= 0 ? "the hero is not alive" : nullptr;
    }

    // The world is as the last frame left it, but nobody knows what the driver did on its way out. No C++ objects here (__try).
    const char* send()
    {
        __try
        {
            if (const char* why = refusal())
            {
                return why;
            }
            SaveEvent event;
            event.name = "Sacra Ancaria";
            using ReceiveEvent = uint32_t(__thiscall*)(void*, void*);
            (*reinterpret_cast<ReceiveEvent* const*>(g_engine))[0](g_engine, &event);
            return g_engine->flags & kSaving ? nullptr : "the game refused (a trade, a chest or another window is open)";
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return "the world could not be read";
        }
    }
}

bool Rescue::ask()
{
    if (const char* why = send())
    {
        LOG("Rescue: nothing is saved: {}", why);
        return false;
    }
    const unsigned slot = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(g_engine) + kSlot);
    std::snprintf(g_name, sizeof(g_name), "Save\\GAME%02u.PAK", slot);
    g_file = GameFiles::opened(g_name);
    if (there())        // never over one that is there, whatever the game says
    {
        g_engine->flags &= ~kSaving;
        LOG("Rescue: nothing is saved: number {} is taken", slot);
        return false;
    }
    LOG("Rescue: the game saves to the free number {}", slot);
    g_state = State::Writing;
    return true;
}

Rescue::State Rescue::state()
{
    if (g_state == State::Writing && !(g_engine->flags & kSaving))
    {
        g_state = there() ? State::Written : State::Failed;
        LOG("Rescue: {} {}", g_name, g_state == State::Written ? "is written" : "was not written");
    }
    return g_state;
}

void Rescue::giveUp()
{
    if (g_state == State::Writing)
    {
        g_state = State::Failed;
        LOG("Rescue: the game did not come to the end of it{}", there() && DeleteFileA(g_file.c_str()) ? "; the half file is gone" : "");
    }
}
