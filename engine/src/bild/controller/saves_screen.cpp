// The savegames' page in the place of the game's window (saves_screen.h).
#include "controller/saves_screen.h"
#include "controller/inject.h"
#include "engine/sacred_addr.h"
#include "game/autosave.h"
#include "game/language.h"
#include "game/savegames.h"
#include "game/saving.h"
#include "log.h"
#include "overlay/overlay.h"
#include "patch.h"
#include "sacred/object.h"
#include "sacred/ui.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"
#include "ui/saves_page.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

namespace
{
    using namespace Sacred;
    using SavesPage::Answer;

    // cUI_Savegame_command's.
    constexpr uint32_t kLoadIt = 6, kReadAgain = 10, kBack = 12;
    constexpr DWORD kCloseGraceMs = 750;

    decltype(cUI_Window2::Vtable::show) g_origShow = nullptr;
    decltype(cUI_Window2::Vtable::render) g_origRender = nullptr;
    decltype(cUI_Window2::Vtable::render2) g_origRender2 = nullptr;
    decltype(cUI_Window2::Vtable::receiveEvent) g_origReceiveEvent = nullptr;

    std::atomic<cUI_Savegame*> g_window{nullptr};   // the game's, while the page stands in for it and a moment longer
    std::atomic<bool> g_screen{false};              // the page is up
    std::atomic<bool> g_changed{false};             // the files are others now
    std::atomic<DWORD> g_hideUntil{0}, g_openTick{0};
    bool g_saving = false;                          // the window was opened in the game

    // As a click on its row does, in the list the window has read itself.
    bool choose(cUI_Savegame* w, uint32_t number)
    {
        char file[24];
        std::snprintf(file, sizeof(file), "GAME%02u.PAK", number);
        if (_stricmp(w->quicksave.name, file) == 0)
        {
            w->selectRow(0);
            return true;
        }
        const uint32_t n = static_cast<uint32_t>(w->entries.size());
        for (uint32_t i = 0; i < n; ++i)
        {
            if (_stricmp(w->entries.begin()[i].name, file) == 0)
            {
                const uint32_t first = std::min(i, n > 3 ? n - 3 : 0u);     // in rows 1 to 3
                w->slider.setValue(first);
                w->selectRow(static_cast<uint16_t>(1 + i - first));
                return true;
            }
        }
        return false;
    }

    // On the game's thread. Every order comes by itself: one that is given while a file is still being deleted isn't lost.
    void carryOut(void* given)
    {
        const std::unique_ptr<const Answer> mine(static_cast<const Answer*>(given));
        const Answer& order = *mine;
        cUI_Savegame* const w = g_window.load();
        if (!w)
        {
            return;
        }
        const char* why = nullptr;
        switch (order.what)
        {
        case Answer::Load:
            if (g_saving)
            {
                Addr::cUI_Savegame_command(w, kBack);
                why = Saving::load(order.number);
            }
            else if (choose(w, order.number))
            {
                Addr::cUI_Savegame_command(w, kLoadIt);
            }
            else
            {
                why = "the game's list doesn't have it";
            }
            break;
        case Answer::Save:
            why = Saving::ask(order.number, order.name.c_str(), false, true);
            AutoSave::own(!why);
            Addr::cUI_Savegame_command(w, kBack);
            break;
        case Answer::Erase:
            Addr::cUI_Savegame_command(w, kReadAgain);
            break;
        default:
            Addr::cUI_Savegame_command(w, kBack);
            break;
        }
        LOG("Savegames' page: {} {}{}{}", order.what == Answer::Load ? "load" : order.what == Answer::Save ? "save" : order.what == Answer::Erase ? "deleted" : "back",
            order.what == Answer::Back ? 0 : order.number, why ? ": not done, " : "", why ? why : "");
    }

    void give(const Answer& order) { Inject::call(&carryOut, new Answer(order)); }

    bool draw()
    {
        if (!g_window.load() || !g_screen.load())
        {
            LOG("Savegames' page: closed (the game's window went)");
            g_screen = false;
            return false;
        }
        if (g_changed.exchange(false))
        {
            SavesPage::again();
        }
        const Answer answer = SavesPage::draw();
        if (answer.what == Answer::None)
        {
            return true;
        }
        if (answer.what == Answer::Erase)
        {
            std::thread([answer] {
                const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
                if (Savegames::erase(answer.number))
                {
                    give(answer);
                }
                g_changed = true;
                if (com)
                {
                    CoUninitialize();
                }
            }).detach();
            return true;
        }
        g_hideUntil = GetTickCount() + kCloseGraceMs;
        g_screen = false;
        give(answer);
        return false;
    }

    // What a new savegame is called: the town he is in or near.
    std::string whereHeIs()
    {
        constexpr float kTile = 53.66563f, kNear = 80.0f;
        struct Place
        {
            uint32_t name;
            float column, row, degrees, wagonColumn, wagonRow;
            int32_t more;
        };
#include "game/caravan_places.inc"
        cObjectManager* const objects = cObjectManager::instance();
        const cCreature* const hero = objects ? objects->hero() : nullptr;
        const Place* nearest = nullptr;
        float least = kNear;
        for (const Place& p : kPlaces)
        {
            const float away = hero ? std::hypot(static_cast<float>(hero->x) / kTile - p.column, static_cast<float>(hero->y) / kTile - p.row) : kNear;
            if (p.name && away < least)
            {
                least = away;
                nearest = &p;
            }
        }
        const std::wstring w = nearest ? Language::text(nearest->name) : std::wstring();
        std::string s(static_cast<size_t>(std::max(WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
        return s;
    }

    void open(cUI_Savegame* window)
    {
        g_saving = window->mode == cUI_Savegame::saving;
        g_changed = false;
        SavesPage::open(g_saving, Language::ofTheWords(), g_saving ? whereHeIs() : std::string());
        g_window = window;
        g_openTick = GetTickCount();
        g_screen = true;
        Overlay::setGamepadNavigation(false);
        Overlay::open(&draw, true);
        LOG("Savegames' page: open, for {}", g_saving ? "saving" : "loading");
    }

    bool hidden(const cUI_Control2* self)
    {
        if (self != g_window.load())
        {
            return false;
        }
        if (g_screen.load())
        {
            if (Overlay::isOpen() || GetTickCount() - g_openTick.load() < 500)
            {
                return true;
            }
            g_screen = false;   // the overlay couldn't show the page: the game's own window it is
            LOG("Savegames' page: not shown, the game's window instead");
        }
        else if (static_cast<int>(GetTickCount() - g_hideUntil.load()) < 0)
        {
            return true;
        }
        g_window = nullptr;     // it is still there: it takes over
        return false;
    }

    bool networkGame() { return Addr::g_hasAddon.address && *Addr::g_hasAddon; }

    // Only the savegame window has this vtable.
    uint32_t __fastcall hookShow(cUI_Window2* self, void* edx, uint32_t show)
    {
        const uint32_t result = g_origShow(self, edx, show);
        if (show & 0xFF)
        {
            if (Overlay::available() && !Overlay::isOpen() && !networkGame() && SavesPage::available())
            {
                open(static_cast<cUI_Savegame*>(self));
            }
        }
        else if (self == g_window.load())
        {
            g_screen = false;
            g_window = nullptr;
        }
        return result;
    }

    // While the page covers it, the game's window gets no events: the click that opened it would hit its hidden rows.
    uint32_t __fastcall hookReceiveEvent(cUI_Control2* self, void* edx, cEvent* event)
    {
        return self == g_window.load() && g_screen.load() && cEventMouse::of(event) ? 0 : g_origReceiveEvent(self, edx, event);
    }

    uint32_t __fastcall hookRender(cUI_Control2* self, void* edx, IDirect3DDevice7* device) { return hidden(self) ? 0 : g_origRender(self, edx, device); }

    uint32_t __fastcall hookRender2(cUI_Window2* self, void* edx, IDirect3DDevice7* device, uint32_t a, uint32_t b)
    {
        return hidden(self) ? 0 : g_origRender2(self, edx, device, a, b);
    }

    template <class F>
    bool patchSlot(F& slot, F hook)
    {
        return Patch::value(reinterpret_cast<uintptr_t>(&slot), hook);
    }
}

void SavesScreen::install()
{
    if (!Config::ui.savesPage || !Config::ddraw.own() || !Addr::cUI_Savegame_vtable || !Addr::cUI_Savegame_command)
    {
        return;
    }
    auto* const table = reinterpret_cast<cUI_Window2::Vtable*>(Addr::cUI_Savegame_vtable);
    g_origShow = table->show;
    g_origRender = table->render;
    g_origRender2 = table->render2;
    g_origReceiveEvent = table->receiveEvent;
    const bool ok = patchSlot(table->show, &hookShow) && patchSlot(table->render, &hookRender) && patchSlot(table->render2, &hookRender2) &&
        patchSlot(table->receiveEvent, &hookReceiveEvent);
    LOG("Savegames' page: the game's window {}", ok ? "wrapped" : "could not be wrapped");
}
