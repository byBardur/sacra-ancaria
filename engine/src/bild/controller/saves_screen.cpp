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
    constexpr DWORD kAnswerMs = 5000;           // so long the game may take to do what he asked for
    constexpr DWORD kDrawnMs = 1500;            // and the page to draw its next frame
    constexpr DWORD kPatienceMs = 4000;         // without the page, as long as the game draws: then it is the game's own window
    constexpr int kPatienceFrames = 60;

    decltype(cUI_Window2::Vtable::show) g_origShow = nullptr;
    decltype(cUI_Window2::Vtable::render) g_origRender = nullptr;
    decltype(cUI_Window2::Vtable::render2) g_origRender2 = nullptr;
    decltype(cUI_Window2::Vtable::receiveEvent) g_origReceiveEvent = nullptr;
    decltype(cUI_Window2::Vtable::enter) g_origEnter = nullptr;

    // Of the page: it is wanted and not there yet, it is there, he has answered and the game's window is still open.
    enum class Page { None, Wanted, Up, Answered };

    std::atomic<cUI_Savegame*> g_window{nullptr};   // the game's, which isn't seen and does nothing by itself as long as it is this
    std::atomic<Page> g_page{Page::None};
    std::atomic<bool> g_changed{false};             // the files are others now
    std::atomic<DWORD> g_seen{0};                   // when the page was drawn last, or he answered
    bool g_saving = false;                          // the window was opened in the game
    int g_without = 0;                              // frames of the game in a row without the page ...
    DWORD g_since = 0;                              // ... and since when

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

    // To the game's window, if it is still there: Esc closes it, too.
    void command(uint32_t what)
    {
        if (cUI_Savegame* const w = g_window.load())
        {
            Addr::cUI_Savegame_command(w, what);
        }
    }

    // On the game's thread. Every order comes by itself: one that is given while a file is still being deleted isn't lost.
    void carryOut(void* given)
    {
        const std::unique_ptr<const Answer> mine(static_cast<const Answer*>(given));
        const Answer& order = *mine;
        const char* why = nullptr;
        switch (order.what)
        {
        case Answer::Load:
            if (g_saving)
            {
                command(kBack);
                why = Saving::load(order.number);
            }
            else if (cUI_Savegame* const w = g_window.load(); w && !choose(w, order.number) && (command(kReadAgain), !choose(w, order.number)))
            {
                why = "the game's list doesn't have it";
                g_page = Page::Wanted;
            }
            else
            {
                command(kLoadIt);
            }
            break;
        case Answer::Save:
            AutoSave::own(order.name, order.shown, order.number);       // whatever has become of the window
            command(kBack);
            break;
        case Answer::Erase:
            command(kReadAgain);
            break;
        default:
            command(kBack);
            break;
        }
        LOG("Savegames' page: {} {}{}{}", order.what == Answer::Load ? "load" : order.what == Answer::Save ? "save" : order.what == Answer::Erase ? "deleted" : "back",
            order.what == Answer::Back ? 0 : order.number, why ? ": not done, " : "", why ? why : "");
    }

    void give(const Answer& order) { Inject::call(&carryOut, new Answer(order)); }

    bool draw()
    {
        if (!g_window.load() || g_page.load() != Page::Up)
        {
            LOG("Savegames' page: closed (the game's window went)");
            return false;
        }
        g_seen = GetTickCount();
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
        g_page = Page::Answered;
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

    // As soon as a frame can be drawn over the game's and no other screen has it.
    void bringUp()
    {
        Page was = g_page.load();
        if (!Overlay::available() || (was == Page::Wanted && Overlay::isOpen()))
        {
            return;
        }
        if (was == Page::Wanted)
        {
            SavesPage::open(g_saving, Language::ofTheWords(), g_saving ? whereHeIs() : std::string());
            g_changed = false;
        }
        g_seen = GetTickCount();
        g_page = Page::Up;
        Overlay::open(&draw, true);
        Overlay::setGamepadNavigation(false);
        LOG("Savegames' page: {}, for {}", was == Page::Wanted ? "open" : "back again", g_saving ? "saving" : "loading");
    }

    // The game is about to draw its window. A page that went without an answer (no frames for two seconds, on a slow computer), or whose answer led to nothing,
    // comes back; the game's own window only takes over where ours can't be drawn at all.
    bool hidden(const cUI_Control2* self)
    {
        if (self != g_window.load())
        {
            return false;
        }
        const DWORD now = GetTickCount(), ago = now - g_seen.load();
        const Page page = g_page.load();
        if (page == Page::Answered ? ago < kAnswerMs : page == Page::Up && Overlay::isOpen() && ago < kDrawnMs)
        {
            g_without = 0;
            return true;
        }
        if (!g_without++)
        {
            g_since = now;
        }
        if (g_without > kPatienceFrames && now - g_since > kPatienceMs)
        {
            LOG("Savegames' page: it can't be shown, the game's window instead");
            g_page = Page::None;
            g_window = nullptr;
            return false;
        }
        bringUp();
        return true;
    }

    bool networkGame() { return Addr::g_hasAddon.address && *Addr::g_hasAddon; }

    // Only the savegame window has this vtable.
    uint32_t __fastcall hookShow(cUI_Window2* self, void* edx, uint32_t show)
    {
        const uint32_t result = g_origShow(self, edx, show);
        if (show & 0xFF)
        {
            if (!networkGame() && SavesPage::available())
            {
                g_saving = static_cast<cUI_Savegame*>(self)->mode == cUI_Savegame::saving;
                g_without = 0;
                g_page = Page::Wanted;
                g_window = static_cast<cUI_Savegame*>(self);
                bringUp();
            }
        }
        else if (self == g_window.load())
        {
            g_page = Page::None;
            g_window = nullptr;
        }
        return result;
    }

    // The window that isn't seen hears of no mouse and no keys: the click that opened it would hit one of its rows, and Enter save over what is chosen there.
    uint32_t __fastcall hookReceiveEvent(cUI_Control2* self, void* edx, cEvent* event)
    {
        const uint32_t kind = self == g_window.load() && event ? event->kind() : 0;
        return kind == cEvent::mouse || kind == cEvent::key ? 0 : g_origReceiveEvent(self, edx, event);
    }

    uint32_t __fastcall hookEnter(cUI_Window2* self) { return self == g_window.load() ? 1 : g_origEnter(self); }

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
    g_origEnter = table->enter;
    const bool ok = patchSlot(table->show, &hookShow) && patchSlot(table->render, &hookRender) && patchSlot(table->render2, &hookRender2) &&
        patchSlot(table->receiveEvent, &hookReceiveEvent) && patchSlot(table->enter, &hookEnter);
    LOG("Savegames' page: the game's window {}", ok ? "wrapped" : "could not be wrapped");
}
