#include "menu_tour.h"
#include "controller/aim_assist.h"
#include "controller/controller.h"
#include "controller/options_screen.h"
#include "display/resolution.h"
#include "display/window_mode.h"
#include "display/zoom.h"
#include "game/screenshot.h"
#include "render/film_clock.h"
#include "render/tour_guide.h"
#include "render/world_light.h"
#include "sacred/render.h"
#include "sacred/ui.h"
#include "rhi/rhi.h"
#include "settings/config/debug.h"
#include "diag/d3d_stats.h"
#include "log.h"
#include "sig.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr const char* kNames[cUI_Manager::menuCount] = {"home", "heroes", "options", "savegames", "network"};
    constexpr int kOptions = 2;     // Ancaria's page lies over it (controller/options_screen.h)
    constexpr int kNetwork = 4;     // its Esc does nothing: no screen of its own is open yet

    // The interface's event that shows or hides the window of that name (cUI_Character's Back, ENG 0070D89D, sends both).
    uintptr_t g_eventVtable = 0;
    const Sig::Entry kSigs[] = {
        {"the interface's events", "BF ?? ?? ?? ?? BE 05 00 00 00 89 BC 24 EC 00 00 00 89 B4 24 F4 00 00 00", 1, Sig::Take::Abs32, &g_eventVtable},
    };
    struct WindowEvent : cEvent
    {
        uint32_t what;
        uint32_t kind = 5;
        uint32_t values[5] = {};
        uint32_t _20[2] = {};
        char from[0x20] = {};
        char to[0x20] = {};
        const wchar_t* text[3];     // begin, end, end of the storage
    };
    static_assert(offsetof(WindowEvent, from) == 0x28 && offsetof(WindowEvent, to) == 0x48 && offsetof(WindowEvent, text) == 0x68);

    // [Debug] Eat, EatAt, MemoryTrace: the game with less of its two gigabytes of addresses left, as on another computer. Eat under zero: all
    // that is free of the first two gigabytes taken away but as many MB, for a game that has four.
    void eat()
    {
        static bool s_eaten = false;
        if (Config::debug.eat < 0 && !std::exchange(s_eaten, true))
        {
            // Every address free under two gigabytes but as many MB as asked: what the game takes from here on lies above (started from an exe
            // with the large address aware flag). What an old program does wrong with such addresses shows at once, not after hours.
            constexpr uint64_t kHalf = 0x80000000;
            size_t keep = size_t(-Config::debug.eat) << 20, taken = 0;
            MEMORY_BASIC_INFORMATION mbi = {};
            for (uint64_t p = 0x10000; p < kHalf && VirtualQuery(reinterpret_cast<void*>(uintptr_t(p)), &mbi, sizeof(mbi)) && mbi.RegionSize;)
            {
                const uint64_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress), next = base + mbi.RegionSize;
                uint64_t at = (base + 0xFFFF) & ~uint64_t(0xFFFF);
                const uint64_t end = std::min(next, kHalf) & ~uint64_t(0xFFFF);
                if (mbi.State == MEM_FREE && end > at)
                {
                    const uint64_t left = std::min<uint64_t>(keep, end - at);
                    keep -= size_t(left);
                    at += left;
                    if (end > at && VirtualAlloc(reinterpret_cast<void*>(uintptr_t(at)), size_t(end - at), MEM_RESERVE, PAGE_NOACCESS))
                    {
                        taken += size_t(end - at);
                    }
                }
                p = next;
            }
            // What is free inside the heaps as well, or the small things would still find room below: blocks of every size until they come from above.
            HANDLE heaps[128];
            size_t small = 0, above = 0;
            const DWORD count = std::min<DWORD>(GetProcessHeaps(128, heaps), 128);
            for (DWORD h = 0; h < count; ++h)
            {
                if (*reinterpret_cast<const DWORD*>(static_cast<const uint8_t*>(heaps[h]) + 0x40) & HEAP_NO_SERIALIZE)
                {
                    continue;
                }
                for (size_t size = 256 << 10; size >= 16; size = size > 64 ? size * 3 / 4 & ~size_t(7) : size - 8)
                {
                    for (size_t got = 0, high = 0; got < (24u << 20) && high < 64;)
                    {
                        const void* block = HeapAlloc(heaps[h], 0, size);
                        if (!block)
                        {
                            break;
                        }
                        got += size;
                        small += size;
                        if (reinterpret_cast<uintptr_t>(block) >= kHalf)
                        {
                            ++high;
                            ++above;
                        }
                    }
                }
            }
            LOG("Menu tour: {} MB of addresses under 2 GB taken away, {} MB of small blocks in {} heaps ({} came from above); now {}", taken >> 20, small >> 20,
                count, above, D3DStats::memorySummary());
        }
        if (Config::debug.eat > 0)
        {
            // Out of the largest free block, and what it has not out of the next.
            size_t left = size_t(Config::debug.eat) << 20, into = size_t(Config::debug.eatAt) << 20;
            std::string from;
            for (int piece = 0; left && piece < 8; ++piece)
            {
                uint8_t* best = nullptr;
                size_t size = 0;
                MEMORY_BASIC_INFORMATION mbi = {};
                for (auto* p = static_cast<uint8_t*>(nullptr) + 0x10000; VirtualQuery(p, &mbi, sizeof(mbi)) && mbi.RegionSize; p += mbi.RegionSize)
                {
                    if (mbi.State == MEM_FREE && mbi.RegionSize > size)
                    {
                        size = mbi.RegionSize;
                        best = static_cast<uint8_t*>(mbi.BaseAddress);
                    }
                }
                const uintptr_t at = (reinterpret_cast<uintptr_t>(best) + into + 0xFFFF) & ~uintptr_t(0xFFFF);
                const size_t taken = into + 0x20000 < size ? std::min(left, (size - into - 0x20000) & ~size_t(0xFFFF)) : 0;
                if (!taken || !VirtualAlloc(reinterpret_cast<void*>(at), taken, MEM_RESERVE, PAGE_NOACCESS))
                {
                    break;
                }
                from += Fmt::format(" {} at {:08x} of {}", taken >> 20, at, size >> 20);
                left -= taken;
                into = 0;
            }
            LOG("Menu tour: {} MB of addresses taken away of {}:{}; now {}", Config::debug.eat - (left >> 20), Config::debug.eat, from,
                D3DStats::memorySummary());
        }
        if (Config::debug.memoryTrace > 0)
        {
            std::thread([] {
                for (int i = 0; i < Config::debug.memoryTrace * 10; ++i)
                {
                    LOG("Memory trace: {}", D3DStats::memorySummary());
                    Sleep(100);
                }
            }).detach();
        }
    }

    void show(cUI_Manager* manager, const cUI_Window2* window, bool visible, uint32_t page = 0)
    {
        static const wchar_t s_empty[4] = {};
        WindowEvent event;
        event.vtable = g_eventVtable;
        event.what = visible ? 0x11 : 0x12;
        event.values[0] = page;
        std::memcpy(event.to, window->name, sizeof(event.to));
        event.text[0] = event.text[1] = s_empty;
        event.text[2] = s_empty + std::size(s_empty);
        using Receive = uint32_t(__fastcall*)(cUI_Manager*, void*, cEvent*);
        (**reinterpret_cast<Receive**>(manager))(manager, nullptr, &event);
    }

    int g_next = 1;                 // the screen that comes after the home, menuCount: the tour is over
    bool g_open = false;            // it is shown
    bool g_taken = false;           // and pictured
    double g_time = 0;              // for how long it, or the home before it, is shown

    // [Debug] Ways: the window in each of its ways in turn, then as it was; true while that goes on.
    struct Ways
    {
        const char* where;
        int next = 0;
        double time = 0;
        WindowMode::Kind own = WindowMode::Kind::Borderless;
    };
    Ways g_homeWays = {"home"}, g_worldWays = {"world"};
    bool through(Ways& w, double seconds)
    {
        constexpr int kCount = static_cast<int>(WindowMode::Kind::count);
        if (Config::debug.ways <= 0 || w.next > kCount + 1)
        {
            return false;
        }
        w.time += seconds < 0.25 ? seconds : 0.25;
        if (w.time < Config::debug.ways)
        {
            return true;
        }
        w.time = 0;
        w.own = w.next ? w.own : WindowMode::kind();
        if (w.next <= kCount)
        {
            WindowMode::want(w.next < kCount ? static_cast<WindowMode::Kind>(w.next) : w.own);
            LOG("Menu tour: the window's way {} ({})", w.next < kCount ? w.next : static_cast<int>(w.own), w.where);
        }
        ++w.next;
        return true;
    }

    // [Debug] TourLoad, after the tour: the first savegame is loaded as its window's own button does it, and the world is shown, with
    // the savegame and the options window over it; then the same savegame is loaded from there. Nothing is ever saved.
    // With [Debug] TourClicks the home is clicked through instead (a new game: a campaign, a hero, the start), each click pictured first.
    enum class Load { Home, Clicks, List, Loading, World, Savegames, Options, Closing, Again, After, Over, Zooms, Walks, Strolls, Freely, Route, Windows, Pictures, Twice, Leaving };
    Load g_load = Load::Home;
    int g_pictures = 0;

    // cUI_Savegame's actions (ENG 0071CC90) as its Esc (0071D880) calls them: push 12, call, mov al 1, ret.
    using ActionFn = uint32_t(__fastcall*)(cUI_Window2*, void*, int);
    constexpr int kLoadSelected = 6;
    ActionFn savegameActions(cUI_Window2* window)
    {
        const auto* code = reinterpret_cast<const uint8_t*>(window->vtbl()->escape);
        return code[0] == 0x6A && code[1] == 0x0C && code[2] == 0xE8 ? reinterpret_cast<ActionFn>(reinterpret_cast<uintptr_t>(code) + 7 + *reinterpret_cast<const int32_t*>(code + 3)) : nullptr;
    }

    void picture()
    {
        if (dxDriver7* driver = *Addr::g_pDxDriver)
        {
            driver->captureFramesTaken = 0;
            driver->captureFramesLeft = 1;
        }
    }

    // The savegame that is selected in the list, the first otherwise.
    bool loadSelected(cUI_Window2* list, const char* where)
    {
        const ActionFn act = savegameActions(list);
        uint16_t& selected = *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(list) + 0x156);
        selected = selected ? selected : 1;
        LOG("Menu tour: loading savegame {} of the list{}{}", selected, where, act ? "" : ", but its window's actions are not known");
        if (act)
        {
            act(list, nullptr, kLoadSelected);
        }
        return act != nullptr;
    }

    void escape(cUI_Window2* window) { reinterpret_cast<uint32_t(__fastcall*)(cUI_Window2*, void*)>(window->vtbl()->escape)(window, nullptr); }

    // Places on the screen and for how long each: [Debug] Walk, where the hero is sent, and [Debug] TourClicks, where the menus are clicked.
    struct Step { double x, y, seconds; bool right; };
    std::vector<Step> stepsOf(const std::string& text)
    {
        std::vector<Step> steps;
        const char* at = text.c_str();
        int read = 0;
        for (Step step{}; std::sscanf(at, "%lf,%lf,%lf%n", &step.x, &step.y, &step.seconds, &read) == 3; ++at)
        {
            step.right = at[read] == 'r';
            steps.push_back(step);
            at = std::strchr(at, ';');
            if (!at)
            {
                break;
            }
        }
        return steps;
    }
    const std::vector<Step>& route()
    {
        static const std::vector<Step> s_route = stepsOf(Config::debug.walk);
        return s_route;
    }
    const std::vector<Step>& clicks()
    {
        static const std::vector<Step> s_clicks = stepsOf(Config::debug.tourClicks);
        return s_clicks;
    }

    // [Debug] Windows: what the game's keys open in the world, one after the other; the inventory's pages are its own (its event's value).
    struct Shown { cUI_Manager::Window windows[3]; uint32_t page; const char* name; };
    constexpr cUI_Manager::Window kNone = cUI_Manager::Window::count;
    constexpr Shown kShown[] = {
        {{cUI_Manager::Window::inventory, cUI_Manager::Window::equipment, cUI_Manager::Window::stats}, 1, "inventory"},
        {{cUI_Manager::Window::inventory, cUI_Manager::Window::equipment, cUI_Manager::Window::stats}, 2, "combat arts"},
        {{cUI_Manager::Window::inventory, cUI_Manager::Window::equipment, cUI_Manager::Window::stats}, 3, "combos"},
        {{cUI_Manager::Window::questbook, kNone, kNone}, 0, "log book"},
        {{cUI_Manager::Window::escapeMenu, kNone, kNone}, 0, "escape menu"},
        {{cUI_Manager::Window::megamap, kNone, kNone}, 0, "world map"},
        {{cUI_Manager::Window::overviewMap, kNone, kNone}, 0, "overview map"},
    };
    void show(cUI_Manager* manager, const Shown& what, bool visible)
    {
        for (const cUI_Manager::Window w : what.windows)
        {
            if (cUI_Window2* window = w == kNone ? nullptr : manager->window(w))
            {
                show(manager, window, visible, w == cUI_Manager::Window::inventory ? what.page : 0);
            }
        }
    }

    void loadAndLook(cUI_Manager* manager, double seconds)
    {
        using W = cUI_Manager::Window;
        constexpr uint32_t kMenus = cUI_Manager::inMenus | cUI_Manager::menusCreated, kGame = cUI_Manager::inGame | cUI_Manager::windowsCreated, kLoading = 0x10000;
        const auto next = [](Load to) { g_load = to; g_time = 0; g_pictures = 0; };
        const auto pictureAt = [](double when) { if (!g_pictures && g_time > when) { g_pictures = 1; picture(); } };
        if (TourGuide::on())
        {
            const uint32_t flags = manager ? manager->flags : 0u;
            static bool s_eaten = false;
            if (!s_eaten)
            {
                s_eaten = true;
                eat();
            }
            const bool world = (flags & (kGame | cUI_Manager::inMenus | kLoading)) == kGame, menus = (flags & kMenus) == kMenus;
            if ((world || menus) && !TourGuide::onFrame(world, seconds < 0.25 ? seconds : 0.25))
            {
                LOG("Menu tour: over");
                next(Load::Over);
            }
            return;
        }
        if (g_load <= Load::List)
        {
            if (!manager || (manager->flags & kMenus) != kMenus || !manager->menus[0] || !manager->menus[cUI_Manager::savegameMenu])
            {
                return;
            }
            cUI_Window2* home = manager->menus[0];
            cUI_Window2* list = manager->menus[cUI_Manager::savegameMenu];
            g_time += seconds < 0.25 ? seconds : 0.25;
            if (g_load == Load::Home && g_time > 2.0 && !clicks().empty())
            {
                next(Load::Clicks);
            }
            else if (g_load == Load::Clicks)
            {
                static size_t s_click = 0;
                const Step& step = clicks()[s_click];
                pictureAt(step.seconds - 0.5);
                if (g_time > step.seconds)
                {
                    LOG("Menu tour: click {} at {},{}", s_click + 1, step.x, step.y);
                    Controller::clickAt(static_cast<int>(step.x * Resolution::width()), static_cast<int>(step.y * Resolution::height()), step.right);
                    next(++s_click < clicks().size() ? Load::Clicks : Load::Loading);
                    if (g_load == Load::Loading)
                    {
                        eat();
                    }
                }
            }
            else if (g_load == Load::Home && g_time > 2.0)
            {
                show(manager, home, false);
                show(manager, list, true);
                next(Load::List);
            }
            else if (g_load == Load::List && g_time > 2.5)
            {
                next(Load::Loading);
                eat();
                if (!loadSelected(list, ""))
                {
                    next(Load::Over);
                }
            }
            return;
        }
        static bool s_away = false;         // the world was left since: something is being loaded
        if (!manager || (manager->flags & (kGame | cUI_Manager::inMenus | kLoading)) != kGame)
        {
            g_time = 0;
            s_away = true;
            return;
        }
        if (g_load == Load::World && through(g_worldWays, seconds))
        {
            return;
        }
        g_time += seconds < 0.25 ? seconds : 0.25;
        if (Config::debug.lose > 0 && g_load != Load::Loading && g_time > Config::debug.lose)
        {
            Config::debug.lose = 0;
            MenuTour::lose();
        }
        const double stay = Config::debug.menuTour;
        cUI_Window2* list = manager->window(W::savegame);
        cUI_Window2* options = manager->window(W::options);
        switch (g_load)
        {
        case Load::Loading:
            if (static bool s_twice = false; Config::debug.twice && !s_twice && list)
            {
                if (g_time > 1.0)
                {
                    s_twice = true;
                    show(manager, list, true);
                    next(Load::Twice);
                }
                break;
            }
            LOG("Menu tour: in the world");
            next(Load::World);
            break;
        // [Debug] Twice: around a hero who was moved in a copy of a savegame the people, the animals and the fires are there from the second time on.
        case Load::Twice:
            if (g_time > 2.0)
            {
                s_away = false;
                next(loadSelected(list, " once more, from the world") ? Load::Leaving : Load::Loading);
            }
            break;
        case Load::Leaving:
            if (s_away || g_time > 10.0)
            {
                next(Load::Loading);
            }
            break;
        // [Debug] Frames: the zoom goes closer by a notch and by two in a row, then farther by three, recorded; then the hero walks off to the
        // right, recorded; then both again without a record, for the log's numbers.
        case Load::Zooms:
        {
            const int at = Config::debug.frames - Screenshot::seriesLeft();
            for (static int s_next = 0; s_next < 6 && at >= (s_next + 1) * Config::debug.frames / 10; ++s_next)
            {
                Zoom::wheel(s_next < 3 ? 120 : -120);
            }
            if (Screenshot::seriesLeft() == 0)
            {
                Controller::clickAt(Resolution::width() / 2 + 420, Resolution::height() / 2 + 60);
                Screenshot::series("cammina", Config::debug.frames);
                next(Load::Walks);
            }
            break;
        }
        case Load::Walks:
            if (Screenshot::seriesLeft() == 0)
            {
                Screenshot::series("passo", 1500, false);
                next(Load::Strolls);
            }
            break;
        // Back and forth at the pace of the game, only the places recorded: from the farthest zoom, from the closest, from the middle.
        case Load::Strolls:
        {
            static const char* const kStrolls[] = {"passo", "passo_05", "passo_1"};
            static int s_way = 0, s_zoom = 0;
            if (g_time > 1.4 * s_way)
            {
                double x = 0.0, y = 0.0, zoom = 1.0;
                WorldLight::middle(x, y, zoom);
                const int side = s_way++ % 2 ? 1 : -1, far_ = std::min(static_cast<int>(640.0 / zoom), Resolution::width() / 2 - 60);
                Controller::clickAt(Resolution::width() / 2 + side * far_, Resolution::height() / 2 + side * (far_ / 7 + s_way % 3 * 12));
            }
            if (Screenshot::seriesLeft() > 0)
            {
                break;
            }
            static double s_closer = 0.0;
            if (s_closer == 0.0 && s_zoom < 2)
            {
                for (int i = 0; i < (s_zoom ? 5 : 11); ++i)
                {
                    Zoom::wheel(s_zoom ? -120 : 120);
                }
                s_closer = g_time;
            }
            else if (s_zoom == 2)
            {
                LOG("Menu tour: zooming freely");
                next(Load::Freely);
            }
            else if (g_time > s_closer + 1.0)
            {
                Screenshot::series(kStrolls[++s_zoom], 1500, false);
                s_closer = 0.0;
            }
            break;
        }
        case Load::Freely:
        {
            static double s_notch = 0.0;
            if (g_time > s_notch + 0.12)
            {
                s_notch = g_time;
                Zoom::wheel(std::fmod(g_time, 3.0) < 1.5 ? -120 : 120);
            }
            if (g_time > Config::debug.tourLoad)
            {
                LOG("Menu tour: over");
                next(Load::Over);
            }
            break;
        }
        case Load::Route:
        {
            static size_t s_step = 0;
            static double s_until = 0.0, s_look = 0.0;
            if (s_look > 0.0 && g_time > s_look)
            {
                s_look = 0.0;
                picture();
            }
            if (g_time < s_until)
            {
                break;
            }
            if (s_step == route().size())
            {
                LOG("Menu tour: where the hero was sent");
                next(Load::World);
                break;
            }
            const Step& step = route()[s_step++];
            int x = static_cast<int>(step.x * Resolution::width()), y = static_cast<int>(step.y * Resolution::height());
            if (step.x < 0.0)
            {
                AimAssist::Target enemy;
                if (!AimAssist::find(AimAssist::Kind::Enemy, 0.0f, 0.0f, 2000.0f, 90.0f, enemy))
                {
                    LOG("Menu tour: no enemy near");
                    s_until += std::abs(step.seconds);
                    break;
                }
                x = static_cast<int>(std::lround(enemy.x));
                y = static_cast<int>(std::lround(enemy.y));
                LOG("Menu tour: the enemy at {},{}", x, y);
            }
            if (step.seconds < 0.0)
            {
                Controller::pointAt(x, y, static_cast<unsigned long>(-1000.0 * step.seconds));
                s_look = s_until - 0.5 * step.seconds;
            }
            else
            {
                Controller::clickAt(x, y, step.right);
                s_look = step.right ? s_until + 0.6 : 0.0;
            }
            s_until += std::abs(step.seconds);
            break;
        }
        case Load::Windows:
        {
            static size_t s_window = 0;
            static bool s_open = false;
            if (!s_open)
            {
                s_open = true;
                show(manager, kShown[s_window], true);
                LOG("Menu tour: the world's {}", kShown[s_window].name);
                next(Load::Windows);
                break;
            }
            pictureAt(Config::debug.windows - 0.4);
            if (g_time > Config::debug.windows)
            {
                s_open = false;
                show(manager, kShown[s_window], false);
                next(++s_window < std::size(kShown) ? Load::Windows : Load::World);
            }
            break;
        }
        case Load::Pictures:
        {
            // From where it stands; with [Debug] Zooms also from the closest zoom and from between, and back.
            static constexpr int kNotches[] = {-22, 11, -5};
            static int s_zoom = 0;
            static bool s_moved = true;
            if (!s_moved && g_time > 0.5)
            {
                s_moved = true;
                for (int i = 0; i < std::abs(kNotches[s_zoom]); ++i)
                {
                    Zoom::wheel(kNotches[s_zoom] > 0 ? 120 : -120);
                }
            }
            if (g_time > (s_zoom ? 3.0 : Config::debug.pictures))
            {
                picture();
                s_zoom = Config::debug.zooms ? (s_zoom + 1) % static_cast<int>(std::size(kNotches)) : 0;
                s_moved = !Config::debug.zooms;
                next(Load::Pictures);
            }
            break;
        }
        case Load::World:
            pictureAt(3.0);
            if (static bool s_closer = false; !s_closer && g_time > 1.0)
            {
                s_closer = true;
                for (int i = 0; i < Config::debug.closer; ++i)
                {
                    Zoom::wheel(120);
                }
            }
            if (static bool s_walked = false; !s_walked && g_time > 4.0 && !route().empty())
            {
                s_walked = true;
                next(Load::Route);
                break;
            }
            if (static bool s_shown = false; !s_shown && g_time > 4.0 && Config::debug.windows > 0)
            {
                s_shown = true;
                next(Load::Windows);
                break;
            }
            if (Config::debug.pictures > 0 && g_time > 4.0)
            {
                next(Load::Pictures);
                break;
            }
            if (Config::debug.frames > 0 && g_time > 6.0)
            {
                Screenshot::series("zoom", Config::debug.frames);
                next(Load::Zooms);
                break;
            }
            if (Config::debug.frames > 0)
            {
                break;
            }
            if (g_time > 4.0)
            {
                if (list)
                {
                    show(manager, list, true);
                }
                LOG("Menu tour: the world's savegames ({})", list && list->visible() ? "shown" : "not shown");
                next(Load::Savegames);
            }
            break;
        case Load::Savegames:
            pictureAt(stay - 0.5);
            if (g_time > stay)
            {
                if (list && list->visible())
                {
                    escape(list);
                }
                if (options)
                {
                    show(manager, options, true);
                }
                LOG("Menu tour: the world's options ({})", options && options->visible() ? "shown" : "not shown");
                next(Load::Options);
            }
            break;
        case Load::Options:
            pictureAt(stay - 0.5);
            if (g_time > stay)
            {
                if (options && options->visible() && !OptionsScreen::cancel())
                {
                    escape(options);
                }
                next(Load::Closing);
            }
            break;
        case Load::Closing:
            if (g_time > 1.5)
            {
                if (list)
                {
                    show(manager, list, true);
                }
                next(Load::Again);
            }
            break;
        case Load::Again:
            if (g_time > 2.0)
            {
                next(Load::After);
                if (list && list->visible())
                {
                    loadSelected(list, " again, from the world");
                }
                else
                {
                    LOG("Menu tour: the world's savegames did not come back");
                }
            }
            break;
        case Load::After:
            pictureAt(1.5);
            if (g_time > Config::debug.tourLoad)
            {
                LOG("Menu tour: over");
                next(Load::Over);
            }
            break;
        default:
            break;
        }
    }

    double sinceLast()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / double(f.QuadPart); }();
        static LARGE_INTEGER s_last = {};
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        now.QuadPart = FilmClock::counter(now.QuadPart);
        const double seconds = s_last.QuadPart ? double(now.QuadPart - s_last.QuadPart) * s_tick : 0.0;
        s_last = now;
        return seconds;
    }
}

void MenuTour::lose()
{
    const nvrhi::ObjectType kind = nvrhi::ObjectTypes::D3D12_Device;
    auto* device = Rhi::api() == Rhi::Api::D3D12 && Rhi::device() ? static_cast<ID3D12Device*>(Rhi::device()->getNativeObject(kind).pointer) : nullptr;
    ID3D12Device5* five = nullptr;
    if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&five))))
    {
        LOG("Menu tour: the graphics card is taken away");
        five->RemoveDevice();
        five->Release();
    }
}

void MenuTour::eat() { ::eat(); }

void MenuTour::onFrame()
{
    if (Config::debug.menuTour <= 0 || (g_next >= cUI_Manager::menuCount && (Config::debug.tourLoad <= 0 || g_load == Load::Over)))
    {
        return;
    }
    static const bool s_found = Sig::resolve(kSigs) == 0;
    if (!s_found)
    {
        return;
    }
    cUI_Manager* manager = cUI_Manager::instance();
    if (g_next >= cUI_Manager::menuCount)
    {
        loadAndLook(manager, sinceLast());
        return;
    }
    constexpr uint32_t kMenus = cUI_Manager::inMenus | cUI_Manager::menusCreated;
    const double seconds = sinceLast();
    if (!manager || (manager->flags & kMenus) != kMenus || !manager->menus[0] || !manager->menus[g_next])
    {
        return;
    }
    cUI_Window2* home = manager->menus[0];
    cUI_Window2* page = manager->menus[g_next];
    if (!(g_open ? page : home)->visible())
    {
        g_time = 0;
        return;
    }
    if (!g_open && through(g_homeWays, seconds))
    {
        return;
    }
    g_time += seconds < 0.25 ? seconds : 0.25;
    if (!g_open)
    {
        if (g_time >= (g_next == 1 ? Config::debug.menuTour : 1.5))
        {
            show(manager, home, false);
            show(manager, page, true);
            LOG("Menu tour: {} ({})", kNames[g_next], page->visible() ? "shown" : "not shown");
            g_open = true;
            g_taken = false;
            g_time = 0;
        }
        return;
    }
    if (!g_taken && g_time > Config::debug.menuTour - 0.5)
    {
        g_taken = true;
        picture();
    }
    if (g_time >= Config::debug.menuTour)
    {
        if (g_next == kNetwork)
        {
            show(manager, page, false);
            show(manager, home, true);
        }
        else if (g_next != kOptions || !OptionsScreen::cancel())
        {
            escape(page);
        }
        g_open = false;
        g_time = 0;
        if (++g_next == cUI_Manager::menuCount)
        {
            LOG("Menu tour: {}", Config::debug.tourLoad > 0 ? "through the menus" : "over");
        }
    }
}
