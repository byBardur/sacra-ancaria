#include "ui/panels/panels.h"
#include "controller/inject.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/surface.h"
#include "display/focus.h"
#include "display/resolution.h"
#include "engine/build.h"
#include "game/beasts.h"
#include "game/saddlebags.h"
#include "game/shared_chest.h"
#include "game/steeds.h"
#include "log.h"
#include "patch.h"
#include "render/device_proxy.h"
#include "render/fvf.h"
#include "sacred/mouse.h"
#include "sacred/ui.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui/panels/facts_game.h"
#include "ui/panels/arrange.h"
#include "ui/panels/codex.h"
#include "ui/panels/stable.h"
#include "ui/panels/steed.h"
#include "ui/panels/event_bar.h"
#include "ui/panels/map_marks.h"
#include "ui/panels/quests.h"
#include "ui/panels/small_map.h"
#include "ui/panels/windows.h"
#include "ui/ui_anchor.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"
#include "ui/ui_windows.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace Panels
{
    namespace
    {
        using Sacred::cEvent;
        using Sacred::cEventMouse;
        using Sacred::cMouse;
        using Sacred::cUI_Control2;
        using Sacred::cUI_Manager;
        using Sacred::cUI_TabControl;
        using Sacred::cUI_Window2;
        using Sacred::UiRect;
        using Of = UiWindows::Kind;
        using UiWindows::Owner;
        using W = cUI_Manager::Window;

        constexpr float kUnit = 1.875f;                 // lines of ours for one of the game's 768
        constexpr int kLift = 56;                       // of those: kTightUp

        // --- Something goes wrong: the game's own windows come back, and stay.

        std::atomic<bool> g_broken{false};

        bool guarded(void (*fn)(void*), void* context)
        {
            __try
            {
                fn(context);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        template <class F>
        bool safely(const char* doing, F fn)
        {
            if (guarded([](void* f) { (*static_cast<F*>(f))(); }, &fn))
            {
                return true;
            }
            if (!g_broken.exchange(true))
            {
                LOG("Panels: stopped while {}: the game's own windows are back until it is started again", doing);
            }
            return false;
        }

        // --- What both threads know. The game is never called with g_lock held.

        // A disc of the game's page of the arts, in its units.
        struct Disc
        {
            int x, y;
            int art = 0, asked = 0;                     // the one of the page (pageArt); how often its label was waited for
            int named = 0;                              // the one its label is about
            size_t said = 0;                            // that label
        };

        // What he clicked that takes the game more than a click to do.
        enum class Ask : uint8_t { None, Attribute, Skill, NewSkill, Pick, PickBack, Book };
        struct Task
        {
            Ask ask = Ask::None;
            int id = 0;
            Scene::Book book = Scene::Book::None;
        };

        std::mutex g_lock;
        struct Shared
        {
            std::vector<Zone> zones;            // the topmost first; none: no window of ours is there
            std::vector<Disc> discs;
            Scene::Left left = Scene::Left::None;
            bool holding = false;
            Sort filter = Sort::All;
            std::wstring search;
            std::array<std::pair<int, int>, 3> words;   // of the stable's window (Scene::Stable)
            std::vector<Scene::TabAt> packTabs, stallTabs;
            int bookSkill = 0, bookArt = 0, bookStep = 0;
            Task task;
            // Where the master exchanges runes: those of the backpack and the first of his places that is free (-1: none), as their windows have them. And one that is on
            // its way there: since when, 0: none.
            struct Rune
            {
                int id, x, y;
            };
            std::vector<Rune> runes;
            int bayX = -1, bayY = -1, toX = 0, toY = 0;
            DWORD carries = 0;
        };
        Shared g_shared;
        std::atomic<bool> g_live{false}, g_typing{false}, g_lift{false};
        std::array<std::atomic<bool>, 256> g_taken = {};        // keys that went down for the search: ours until they come up, also when that is over by then

        struct Fake
        {
            bool on = false;
            int x = 0, y = 0;
        };
        thread_local Fake t_fake;
        constexpr int kAway = -30000;                   // far off every window, still a short

        // --- The thread that draws.

        // What of the game's drawing of a window is left out.
        enum class Mute : uint8_t { None, Nothing, All, Cells, Lines, Arts, Combos, Sheet, Worn, Book, Bar, Smith, Master, Stable };    // Nothing: it is only looked through

        bool g_installed = false, g_ready = false;
        bool g_open = false;                            // something of ours was there the last frame
        bool g_on = false;                              // ... is there in this one
        Mute g_mute = Mute::None;
        int g_ours = 0;                             // Ours: how many of them live
        Scene g_scene;
        IDirect3DDevice7* g_device = nullptr;
        bool g_painted[static_cast<size_t>(Pass::count)] = {}, g_bookDrawn = false, g_fresh = false;
        int g_binding = 0;                              // tiles of the book's that were drawn in this frame
        Pass g_pass = Pass::Under;
        bool g_holding = false;                         // the hand holds a thing or an art
        bool g_cards = false;                           // the open card leads into the book: it stays while the mouse is on it
        uint32_t g_tick = 0, g_onAt = 0;

        // Something that takes the game a moment: past once so many frames and so many milliseconds went by. A fast card draws a dozen frames before the game's
        // window has seen the click they wait for, and while it loads time goes by without any.
        struct Moment
        {
            uint32_t tick = 0;
            DWORD at = 0;
            void now()
            {
                tick = g_tick;
                at = GetTickCount();
            }
            bool past(uint32_t frames, DWORD milliseconds) const { return g_tick - tick >= frames && GetTickCount() - at >= milliseconds; }
        };
        std::vector<const void*> g_silent;              // labels of the game's that aren't drawn in this frame

        // The page of the arts.
        std::vector<Disc> g_discs;
        struct Stranger
        {
            int x = 0, y = 0;
            uint32_t since = 0, seen = 0;
        };
        Stranger g_stranger;
        uint32_t g_pageSince = 0, g_artInHand = 0;      // the tick it was last drawn in
        int g_asking = -1;                              // the disc that has the pointer in this frame
        // A click takes an art into the hand, where it is drawn at the mouse: then the game is shown the true one.
        std::atomic<uint32_t> g_artClicks{0};
        std::atomic<bool> g_artDown{false};             // the button is still down
        uint32_t g_artClicked = 0, g_trueSince = 0;     // the clicks that were seen, the tick of the last one

        // The game's list in its sheet: the attributes, the skills, or those a new one is picked from.
        enum class List : uint8_t { Unknown, Attributes, Skills, Picks };
        List g_list = List::Unknown;
        std::array<std::wstring, 9> g_rows;
        std::vector<int> g_picks;                       // the skills of these rows
        bool g_hearing = false;
        Moment g_clicked;                               // our last click there
        int g_turns = 0;
        Task g_task;
        Moment g_taskSince;
        Task g_later;                                   // asked for in the book: done as soon as the hero's sheet is open
        Moment g_laterSince;
        int g_choosing = 0;                             // a new skill is picked: how many he may pick
        Moment g_choosingSince;
        bool g_turned = false, g_listed = false;        // the click that opens the list of those was sent; it has been open
        bool g_byHand = false;                          // it didn't open for us: he picks in the game's own sheet, until he closes it

        // How many points are left for the attributes is written above those only, in the game's list. What was read there holds until he is another, rises a level or
        // his sheet is closed.
        struct Count
        {
            uint32_t hero = 0;
            int level = 0;
            bool read = false;
        };
        Count g_count;

        int g_detail = -1;                              // the row of its sheet (Detail) the game is shown the mouse on in this frame

        // What the game's sheet writes while it is drawn: its texts in the order they come.
        struct Spoken
        {
            int x, y;
            float left, right;          // of its letters, while what a window draws is looked through; right < left: none was seen
            wchar_t text[400];          // the longest is what a dealer says
        };
        std::array<Spoken, 80> g_spoken;
        size_t g_spokenCount = 0;
        Spoken* g_speaking = nullptr;   // the one whose letters are being drawn

        // The tints the game lays over the cells with nothing in the hand. What else it lays there shows where a thing may go.
        std::array<uint32_t, 24> g_tints;
        size_t g_tintCount = 0;

        // --- Clicks handed on. The thread the game handles its events on.

        // The first left click there was, as the game made it: the pattern of those of ours.
        alignas(8) uint8_t g_pattern[0x20];
        std::atomic<bool> g_patterned{false};
        thread_local bool t_sending = false;
        uint32_t g_mine = 0, g_blocked = 0, g_passed = 0;       // the buttons whose going down was ours, was kept from the world, or went past the hero's sheet
        Zone g_downOn;

        uint32_t buttonOf(const cEventMouse* mouse)
        {
            return *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mouse) + 4);
        }
        uint32_t bitOf(const cEventMouse* mouse) { return 1u << (buttonOf(mouse) & 31); }

        // The event to a window as if it had happened at (x, y) of its layout.
        bool send(W w, cEventMouse* mouse, int x, int y, uint32_t& result)
        {
            cUI_Window2* const window = UiState::window(w);
            if (!window)
            {
                return false;
            }
            UiCanvas::Frame frame;
            UiAnchor::frame(window, frame);
            const int wasX = mouse->x, wasY = mouse->y;
            const Fake was = t_fake;
            mouse->x = static_cast<int>(std::lround(static_cast<float>(x) * frame.scale + frame.x));
            mouse->y = static_cast<int>(std::lround(static_cast<float>(y) * frame.scale + frame.y));
            t_fake = {true, x, y};
            t_sending = true;
            const bool ok = safely("handing on a click", [&] { result = window->vtable->receiveEvent(window, nullptr, mouse); });
            t_sending = false;
            t_fake = was;
            mouse->x = wasX;
            mouse->y = wasY;
            return ok;
        }

        const Zone* zoneAt(int x, int y);

        // On the page of the arts F1 to F6 over one of them make that key its own, and anywhere else the key picks the art that has it. The game's page asks itself where the
        // mouse is, and it has the arts elsewhere: so it is shown the mouse on the disc he points at, or on none. The same key once more takes it away again.
        bool pageKey(const Owner& owner, cEvent* event, uint32_t& result)
        {
            constexpr int kBeforeF1 = 0x10E, kKeys = 6;
            if (owner.kind != Of::Window || !owner.is(W::inventory) || !g_live || g_broken || !event || event->kind() != cEvent::key)
            {
                return false;
            }
            const auto* const said = reinterpret_cast<const uint16_t*>(event);       // after the table: 1 while it goes down, the key, its letter, Shift and the like
            const int key = said[3] - kBeforeF1;
            cUI_Window2* const window = UiState::window(W::inventory);
            if (key < 1 || key > kKeys || !window)
            {
                return false;
            }
            float x = 0.0f, y = 0.0f;
            UiCanvas::cursor(x, y);
            Disc disc = {};
            {
                std::scoped_lock lock(g_lock);
                if (g_shared.left != Scene::Left::Arts)
                {
                    return false;
                }
                if (const Zone* const zone = zoneAt(static_cast<int>(x), static_cast<int>(y)); zone && zone->spot == Spot::Art)
                {
                    const auto place = std::find_if(g_shared.discs.begin(), g_shared.discs.end(), [&](const Disc& d) { return d.art && d.art == zone->id; });
                    disc = place != g_shared.discs.end() ? *place : Disc{};
                }
            }
            const Fake was = t_fake;
            t_fake = disc.art ? Fake{true, disc.x + 32, disc.y + 32} : Fake{true, kAway, kAway};
            t_sending = true;
            const bool ok = safely("handing on a key", [&] {
                const bool up = !(said[2] & 1), again = up && disc.named && Live::keyOf(disc.named) == key;
                result = window->vtable->receiveEvent(window, nullptr, event);
                if (again)
                {
                    Live::freeKey(disc.named);
                }
                if (up)
                {
                    LOG("Panels: F{} on the page of the arts, art {}{}", key, disc.named, again ? ": taken away" : "");
                }
            });
            t_sending = false;
            t_fake = was;
            return ok;
        }

        void clickNow(void* packed)
        {
            const auto p = reinterpret_cast<uintptr_t>(packed);
            const W w = static_cast<W>(p >> 24);
            if (!g_patterned || g_broken || !UiState::shown(w) || UiState::messageBox())
            {
                return;
            }
            alignas(8) uint8_t copy[sizeof(g_pattern)];
            std::memcpy(copy, g_pattern, sizeof(copy));
            auto* const mouse = reinterpret_cast<cEventMouse*>(copy);
            const int x = static_cast<int>((p >> 12) & 0xFFF), y = static_cast<int>(p & 0xFFF);
            uint32_t result = 0;
            if (send(w, mouse, x, y, result))
            {
                mouse->vtable = Sacred::Addr::cEventMouseUp_vtable;
                send(w, mouse, x, y, result);
            }
        }

        // From any thread: a left click at (x, y) of the window's layout, down and up.
        void click(W w, int x, int y)
        {
            Inject::call(&clickNow, reinterpret_cast<void*>(static_cast<uintptr_t>(w) << 24 | static_cast<uintptr_t>(x & 0xFFF) << 12 | static_cast<uintptr_t>(y & 0xFFF)));
        }

        const Zone* zoneAt(int x, int y)                // g_lock held
        {
            const auto found = std::find_if(g_shared.zones.begin(), g_shared.zones.end(), [&](const Zone& z) { return z.holds(static_cast<float>(x), static_cast<float>(y)); });
            return found == g_shared.zones.end() ? nullptr : &*found;
        }

        // --- What the game's sheet says.

        using FontDraw = int(__fastcall*)(void* font, void* edx, IDirect3DDevice7* device, const UiRect* rect, const wchar_t* text, uint32_t color, uint32_t flags);
        struct FontTable
        {
            uintptr_t table;
            FontDraw original;
        };
        std::array<FontTable, 8> g_fonts;
        std::atomic<size_t> g_fontCount{0};

        Spoken* listen(const UiRect* rect, const wchar_t* text)
        {
            Spoken& s = g_spoken[g_spokenCount];
            __try
            {
                s.x = rect->x;
                s.y = rect->y;
                s.left = 1e9f;
                s.right = -1e9f;
                size_t n = 0;
                for (; n + 1 < std::size(s.text) && text[n]; ++n)
                {
                    s.text[n] = text[n];
                }
                s.text[n] = 0;
                g_spokenCount += n ? 1 : 0;
                return n ? &s : nullptr;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return nullptr;
            }
        }

        int __fastcall hookFontDraw(void* font, void* edx, IDirect3DDevice7* device, const UiRect* rect, const wchar_t* text, uint32_t color, uint32_t flags)
        {
            constexpr uint32_t kMeasures = 0x200;
            if (g_hearing && rect && text && !(flags & kMeasures) && g_spokenCount < g_spoken.size())
            {
                g_speaking = listen(rect, text);
            }
            const uintptr_t table = *static_cast<const uintptr_t*>(font);
            const size_t n = g_fontCount.load(std::memory_order_acquire);
            for (size_t i = 0; i < n; ++i)
            {
                if (g_fonts[i].table == table)
                {
                    const int result = g_fonts[i].original(font, edx, device, rect, text, color, flags);
                    g_speaking = nullptr;
                    return result;
                }
            }
            return 0;       // unreachable: only these tables lead here
        }

        // The fonts' function that writes a text, once for each class of them.
        void listenToFonts()
        {
            static bool s_done = false;
            Sacred::cFontManager* const manager = s_done ? nullptr : Sacred::cFontManager::instance();
            if (!manager || !manager->fonts.size() || manager->fonts.size() > 64)
            {
                return;
            }
            s_done = true;
            for (Sacred::cFont* font : manager->fonts)
            {
                const uintptr_t table = font ? reinterpret_cast<uintptr_t>(font->vtable) : 0;
                const size_t n = g_fontCount.load(std::memory_order_relaxed);
                if (!table || n == g_fonts.size() || std::any_of(g_fonts.begin(), g_fonts.begin() + n, [&](const FontTable& f) { return f.table == table; }))
                {
                    continue;
                }
                const uintptr_t slot = table + 0x18;
                g_fonts[n] = {table, *reinterpret_cast<const FontDraw*>(slot)};
                g_fontCount.store(n + 1, std::memory_order_release);
                Patch::value(slot, &hookFontDraw);
            }
        }

        bool numeric(const wchar_t* s)
        {
            return *s && std::all_of(s, s + std::wcslen(s), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
        }

        bool alike(std::wstring_view a, std::wstring_view b)
        {
            const auto bare = [](std::wstring_view s) {
                while (!s.empty() && (s.front() == L' ' || s.front() == L':'))
                {
                    s.remove_prefix(1);
                }
                while (!s.empty() && (s.back() == L' ' || s.back() == L':'))
                {
                    s.remove_suffix(1);
                }
                return s;
            };
            a = bare(a);
            b = bare(b);
            return !a.empty() && CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        // The sheet was drawn: what it wrote, by the rows it has them in (docs of the windows: the hero's name at 24, the list from 69 on every 19, ...).
        void understand()
        {
            if (!g_spokenCount)
            {
                return;
            }
            const int base = g_spoken[0].y - 24;
            const auto row = [&](int y, int about, size_t n) -> const wchar_t* {
                for (size_t i = 0; i < g_spokenCount; ++i)
                {
                    if (std::abs(g_spoken[i].y - base - y) <= about && n-- == 0)
                    {
                        return g_spoken[i].text;
                    }
                }
                return L"";
            };
            Source& source = Live::source();
            const wchar_t* title = L"";
            int points = 0;
            for (size_t i = 0; i < g_spokenCount; ++i)
            {
                if (const int y = g_spoken[i].y - base; y >= 46 && y <= 53)
                {
                    numeric(g_spoken[i].text) ? static_cast<void>(points = std::wcstol(g_spoken[i].text, nullptr, 10)) : static_cast<void>(title = g_spoken[i].text);
                }
            }
            const List list = alike(title, source.word(Game::Attributes)) ? List::Attributes : alike(title, source.word(Game::Skills)) ? List::Skills :
                alike(title, source.word(Game::NewSkill)) ? List::Picks : List::Unknown;
            // With the mouse on one of the rows below, what the game says of that stands where its list was: the list itself is as it was.
            const bool told = g_detail >= 0 && list == List::Unknown && g_list != List::Unknown;
            if (told)
            {
                std::vector<Line> lines;
                std::vector<int> at;
                for (size_t i = 0; i < g_spokenCount; ++i)
                {
                    const int y = g_spoken[i].y - base;
                    if (y < 44 || y > 212)          // below that the hero's own health goes on
                    {
                        continue;
                    }
                    // A word, then its value.
                    const auto same = std::find_if(at.begin(), at.end(), [&](int other) { return std::abs(other - y) <= 3; });
                    if (same == at.end())
                    {
                        const auto before = std::upper_bound(at.begin(), at.end(), y);
                        lines.insert(lines.begin() + (before - at.begin()), Line{plain(g_spoken[i].text), {}});
                        at.insert(before, y);
                    }
                    else
                    {
                        std::wstring& value = lines[static_cast<size_t>(same - at.begin())].value;
                        value += (value.empty() ? L"" : L" ") + plain(g_spoken[i].text);
                    }
                }
                Live::hearDetail(static_cast<Detail>(g_detail), lines);
            }
            else if (list != g_list)
            {
                static bool s_said = false;
                if (list == List::Unknown && !s_said)
                {
                    s_said = true;
                    LOG("Panels: the list of the hero's sheet has a title that isn't known");
                }
                if (Config::debug.uiTrace)
                {
                    constexpr const char* kNames[] = {"something else", "the attributes", "the skills", "the skills to pick from"};
                    LOG("Panels: the game's list turned from {} to {}", kNames[static_cast<size_t>(g_list)], kNames[static_cast<size_t>(list)]);
                }
                g_list = list;
            }
            if (!told)
            {
                bool other = list != List::Picks || g_picks.size() != g_rows.size();
                for (size_t i = 0; i < g_rows.size(); ++i)
                {
                    const wchar_t* const now = row(69 + static_cast<int>(i) * 19, 3, 0);
                    other = other || g_rows[i] != now;
                    g_rows[i] = now;
                }
                if (list != List::Picks)
                {
                    g_picks.clear();
                }
                else if (other)
                {
                    g_picks.assign(g_rows.size(), 0);
                    for (size_t i = 0; i < g_rows.size(); ++i)
                    {
                        for (int id = 1; id <= Game::kSkills && !g_picks[i]; ++id)
                        {
                            g_picks[i] = alike(g_rows[i], source.word(Game::SkillName + static_cast<uint32_t>(id))) ? id : 0;
                        }
                    }
                }
            }
            static Live::Heard s_heard;
            g_count.read = g_count.read || list == List::Attributes;
            s_heard.attributePoints = list == List::Attributes ? points : g_count.read ? s_heard.attributePoints : 0;
            // A word, then its value; the last foe's stand to the right of the attack and the defense.
            s_heard.experience = row(241, 1, 1);
            s_heard.hit = row(264, 1, 2)[0] ? row(283, 1, 2) : L"";
            s_heard.weapon = row(306, 1, 1);
            s_heard.arts = row(325, 1, 1);
            Live::hear(s_heard);
        }

        // --- The scene.

        struct Corner
        {
            float x, y, k;                              // on the screen, in pixels, and its pixels for a line
        };

        Corner cornerOf(W w)                            // in the canvas' frame
        {
            UiCanvas::Frame frame;
            UiAnchor::frame(UiState::window(w), frame);
            const UiCanvas::Placement canvas = UiCanvas::placement();
            return {canvas.originX + frame.x * canvas.scale, canvas.originY + frame.y * canvas.scale, canvas.scale * frame.scale / kUnit};
        }

        // Where the game has its first `count` tabs; false: they don't look like those.
        bool tabsOf(const cUI_TabControl* control, size_t count, std::vector<Scene::TabAt>& out)
        {
            out.clear();
            if (!control || control->pages.size() < count || control->pages.size() > 8 || control->activePage >= count)
            {
                return false;
            }
            for (size_t i = 0; i < count; ++i)
            {
                cUI_Control2* const button = control->pages[i].button;
                if (!button)
                {
                    return false;
                }
                const UiRect r = button->absoluteRect();
                if (r.width < 30 || r.width > 400 || r.x < -8 || r.x > 640 || r.y < 0 || r.y > 400)
                {
                    return false;
                }
                out.push_back({static_cast<float>(r.x) * kUnit, std::round(static_cast<float>(r.y) * kUnit), static_cast<float>(r.width) * kUnit});
            }
            return true;
        }

        // The merchant's stalls: looked for when he opens, and a while longer if they aren't there at once.
        Live::Stalls g_stalls;
        uint32_t g_tradeSince = 0;      // 0: he is not open
        int g_stallAt = -1;             // the container of the one that is shown

        const cUI_TabControl* merchantTabs()
        {
            if (!g_tradeSince || (!g_stalls.tabs && g_tick - g_tradeSince < 240 && (g_tick - g_tradeSince) % 40 == 0))
            {
                g_tradeSince = g_tradeSince ? g_tradeSince : std::max(g_tick, 1u);
                g_stalls = Live::stallsOf(UiState::window(W::merchant));
            }
            return static_cast<const cUI_TabControl*>(g_stalls.tabs);
        }

        // --- The smith and the combo master. Their walls are ours; what lies in their places, the discs, the arrows and the price are the game's, drawn over them.

        // What the game drew there the last time: the one way to know what there is.
        struct Drawn
        {
            std::array<int, 4> rings = {};              // pictures at each of the four: the ring itself, and what lies in it
            bool symbol = false;                        // of a combo, before the master
            bool beside = false, below = false;         // it writes to the right of the first place, below the rings
            int price = -1;                             // ... and below his button what he asks for it
            bool operator==(const Drawn&) const = default;
        };
        Drawn g_drawn, g_drawing;
        bool g_ringsKnown = false;                      // what lies in the smith's rings is known, all of it: our list says it, not the game's

        std::vector<int> g_benches;                     // the containers whose cells are the place before the smith
        uint32_t g_smithSince = 0;                      // 0: he is not open
        uint32_t g_onBench = 0;
        bool g_armour = false;                          // what lies there is worn, not wielded

        // What his three buttons do the game says only in the label it writes with the mouse on them.
        int g_working = -1;                             // the one it is shown the mouse on in this frame
        std::array<bool, 3> g_workHeard = {};
        std::array<int, 3> g_workAsked = {};

        // The game's units.
        struct Box4
        {
            float x, y, w, h;
        };
        constexpr float kBenchX = 16.0f, kBenchY = 64.0f, kBenchW = 96.0f, kBenchH = 160.0f;
        constexpr int kGoldX = 770, kGoldY = 378;       // the row of the gold in the window of his numbers
        constexpr float kSlotY = 92.0f, kSlotW = 89.0f, kSlotH = 88.0f, kRingY = 212.0f, kForgeY = 232.0f, kRing = 64.0f;
        constexpr std::array<float, 4> kRuneX = {16.0f, 121.0f, 226.0f, 331.0f}, kRingX = {16.0f, 104.0f, 192.0f, 280.0f};
        constexpr Box4 kSymbol = {27.0f, 103.0f, 64.0f, 64.0f}, kMade = {168.0f, 200.0f, 89.0f, 88.0f}, kMake = {432.0f, 212.0f, 61.0f, 60.0f};
        constexpr std::array<Box4, 3> kWorks = {{{512.0f, 192.0f, 61.0f, 60.0f}, {576.0f, 192.0f, 61.0f, 60.0f}, {544.0f, 256.0f, 61.0f, 60.0f}}};

        Scene::Bay bay(Scene::Bay::For what, uint32_t id, const Box4& at, bool filled = false)
        {
            return {what, id, at.x * kUnit, at.y * kUnit, at.w * kUnit, at.h * kUnit, filled};
        }

        bool smithNow()
        {
            if (!UiState::shown(W::blacksmith))
            {
                g_smithSince = 0;
                return false;
            }
            if (!g_smithSince || (g_benches.empty() && g_tick - g_smithSince < 240 && (g_tick - g_smithSince) % 40 == 0))
            {
                static bool s_told[2] = {};
                g_smithSince = g_smithSince ? g_smithSince : std::max(g_tick, 1u);
                g_drawn = {};
                g_onBench = 0;
                g_workHeard = {};
                g_workAsked = {};
                g_benches = Live::benches();
                if (!std::exchange(s_told[g_benches.empty()], true))
                {
                    LOG("Panels: the place before the smith {}", g_benches.empty() ? std::string("was not found, his window stays the game's") :
                        Fmt::format("shows container {}{}", g_benches[0], g_benches.size() > 1 ? Fmt::format(" ({} of them are as large)", g_benches.size()) : std::string()));
                }
            }
            return !g_benches.empty();
        }

        // What lies in the places of these windows, as the game has it.
        struct Lying
        {
            std::array<uint32_t, 4> things = {};        // the master's runes, what is in the smith's rings
            std::array<int, 4> arts = {};
            std::array<Live::Socket, 4> sockets = {};
        };

        // The places, once the things in them are known.
        void placesOf(Scene& s, const Lying& lying)
        {
            using For = Scene::Bay::For;
            s.bays.clear();
            const bool places = s.above == Scene::Above::Smith || s.above == Scene::Above::Master;
            g_ringsKnown = false;
            s.writesBeside = places && g_drawn.beside;
            s.writesBelow = places && g_drawn.below;
            s.price = places ? g_drawn.price : -1;
            if (s.above == Scene::Above::Smith)
            {
                uint32_t thing = 0;
                for (const int bench : g_benches)
                {
                    const std::vector<Live::Held>& lies = Live::contents(bench);
                    thing = thing || lies.empty() ? thing : lies[0].id;
                }
                s.bays.push_back(bay(For::Thing, thing, {kBenchX, kBenchY, kBenchW, kBenchH}));
                // A ring for each socket of it.
                int filled = 0, known = 0;
                for (size_t i = 0; i < kRingX.size(); ++i)
                {
                    const Live::Socket& in = lying.sockets[i];
                    filled += in.filled;
                    if (g_drawn.rings[i])
                    {
                        Scene::Bay b = bay(For::Socket, in.id, {kRingX[i], kForgeY, kRing, kRing}, in.filled || g_drawn.rings[i] > 1);
                        const Thing* const lies = in.id ? Live::source().thing(in.id) : in.work >= 0 ? Live::source().work(in.work) : nullptr;
                        b.work = in.work;
                        known += lies && !lies->name.empty();
                        s.bays.push_back(b);
                    }
                }
                g_ringsKnown = filled && known == filled;
                s.writesBeside = s.writesBeside && !g_ringsKnown;
                // What his buttons do may depend on what lies there.
                const Thing* const it = thing ? Live::source().thing(thing) : nullptr;
                const bool armour = it && sortOf(it->kind) == Sort::Armor;
                if (const bool other = thing != std::exchange(g_onBench, thing), kind = armour != std::exchange(g_armour, armour); other || kind)
                {
                    g_workHeard = {};
                    g_workAsked = {};
                }
            }
            else if (s.above == Scene::Above::Master && s.stall == 0)
            {
                s.bays.push_back(bay(For::Symbol, 0, {kRuneX[0], kSlotY, kSlotW, kSlotH}, g_drawn.symbol));
                int arts = 0;
                for (size_t i = 0; i < kRingX.size(); ++i)
                {
                    if (g_drawn.rings[i])
                    {
                        s.bays.push_back(bay(For::Art, static_cast<uint32_t>(lying.arts[i]), {kRingX[i], kRingY, kRing, kRing}, g_drawn.rings[i] > 1));
                        arts += g_drawn.rings[i] > 1;
                    }
                }
                if (s.bays.size() > 1)
                {
                    s.bays.push_back(bay(For::Button, arts > 0, kMake));
                }
            }
            else if (s.above == Scene::Above::Master)
            {
                int filled = 0;
                for (size_t i = 0; i < kRuneX.size(); ++i)
                {
                    s.bays.push_back(bay(For::Rune, lying.things[i], {kRuneX[i], kSlotY, kSlotW, kSlotH}));
                    filled += lying.things[i] != 0;
                }
                s.bays.push_back(bay(For::Made, 0, kMade));
                s.bays.push_back(bay(For::Button, filled > 1, kMake));
            }
        }

        // For who looks at the windows in the game ([Debug] UiTrace): what those are made of that are not ours yet, once each.
        void traceWindows()
        {
            static bool s_told[4] = {};
            constexpr std::pair<W, const char*> kOf[] = {{W::blacksmith, "smith's window"}, {W::master, "combo master's window"}, {W::purchase, "window of a purchase"}, {W::horse, "stable"}};
            for (size_t i = 0; i < std::size(kOf); ++i)
            {
                if (UiState::shown(kOf[i].first) && !std::exchange(s_told[i], true))
                {
                    Live::trace(kOf[i].second, UiState::window(kOf[i].first));
                }
            }
            // Where the smith and the master keep what is laid before them, and what they ask for.
            if (UiState::shown(W::blacksmith))
            {
                Live::watch("the smith's window", UiState::window(W::blacksmith), 0x1000);
                Live::watchContainers();
            }
            if (UiState::shown(W::master))
            {
                static const void* const s_combos = Live::part(UiState::window(W::master), "cUI_MasterCombo");
                static const void* const s_runes = Live::part(UiState::window(W::master), "cUI_MasterLotto");
                Live::watch("the master's page of the combos", s_combos, 0x900);
                Live::watch("the master's page of the runes", s_runes, 0x900);
                Live::watchContainers();
            }
            if (UiState::shown(W::horse))
            {
                Live::watch("the stable", UiState::window(W::horse), 0x600);
                Live::traceMount(Beasts::shown());
            }
        }

        // For the guide of the game (tour_guide.h), with [Debug] UiTrace, each time it changes: which windows are open, where their frame begins, its pixels for one of
        // the game's units, their place and size in those; and where the mouse finds what of ours (Spot, id), in parts of the screen.
        void tellWindows()
        {
            static std::string s_told;
            std::string now;
            const auto add = [&](const char* name, cUI_Window2* window) {
                UiCanvas::Frame frame;
                UiAnchor::frame(window, frame);
                const UiCanvas::Placement canvas = UiCanvas::placement();
                now += Fmt::format(" {} {:.1f} {:.1f} {:.4f} {} {} {} {};", name, canvas.originX + frame.x * canvas.scale, canvas.originY + frame.y * canvas.scale,
                    canvas.scale * frame.scale, window->x, window->y, window->width, window->height);
            };
            for (size_t i = 0; i < static_cast<size_t>(W::count); ++i)
            {
                if (UiState::shown(static_cast<W>(i)))
                {
                    add(UiState::name(static_cast<W>(i)), UiState::window(static_cast<W>(i)));
                }
            }
            if (Sacred::cUI_BusyDlg* const question = UiState::messageBox())
            {
                add("question", question);
            }
            now += cMouse::instance()->heldItem ? " hand;" : "";
            if (now != s_told)
            {
                s_told = now;
                LOG("Panels: open:{}", now);
            }
        }

        // What he asks for it: the number below his button; where runes are exchanged, beside the place of the new one.
        int priceHeard(bool runes)
        {
            for (size_t i = 0; i < g_spokenCount; ++i)
            {
                const Spoken& s = g_spoken[i];
                const bool there = runes ? s.x >= 280 && s.x < 420 && s.y >= 236 && s.y < 256 : s.x >= 400 && s.x < 480 && s.y >= 268 && s.y < 312;
                if (there && numeric(s.text) && std::wcslen(s.text) < 10)
                {
                    return static_cast<int>(std::wcstol(s.text, nullptr, 10));
                }
            }
            return -1;
        }

        std::string spokenNow()
        {
            std::string now;
            for (size_t i = 0; i < g_spokenCount; ++i)
            {
                now += Fmt::format(" {},{} «{}»", g_spoken[i].x, g_spoken[i].y, readable(g_spoken[i].text, 60));
            }
            return now;
        }

        // What the game writes in such a window, with its places, and what is at the rings: each once.
        void tellTexts(const char* of)
        {
            static std::vector<std::string> s_told;
            const std::string now = spokenNow();
            const auto once = [&](const std::string& line) {
                if (s_told.size() < 200 && std::find(s_told.begin(), s_told.end(), line) == s_told.end())
                {
                    s_told.push_back(line);
                    LOG("Panels: {}", line);
                }
            };
            if (!now.empty())
            {
                once(Fmt::format("{} writes:{}", of, now));
            }
            if (g_scene.above == Scene::Above::None)
            {
                return;
            }
            const Drawn& d = g_drawing;
            once(Fmt::format("{} has at its rings {} {} {} {}, a symbol {}, writes beside {}, below {}", of, d.rings[0], d.rings[1], d.rings[2], d.rings[3], d.symbol ? 1 : 0, d.beside ? 1 : 0, d.below ? 1 : 0));
        }

        // --- The stable: one box over all other windows, for a horse that is for sale or for his own. Ours says the same in its place. What the game writes there says
        // what there is: until that is known nothing of it is drawn, and if it can't be understood the box stays as it is.
        Scene::Stable g_stable;
        uint32_t g_stableSince = 0;                     // 0: it isn't open
        constexpr uint32_t kStableWaits = 4;            // frames

        const Spoken* spokenLike(std::wstring_view word)
        {
            const auto end = g_spoken.begin() + static_cast<ptrdiff_t>(g_spokenCount);
            const auto found = std::find_if(g_spoken.begin(), end, [&](const Spoken& s) { return alike(s.text, word); });
            return found == end ? nullptr : &*found;
        }

        // What stands to the right of a word of the game's; empty: nothing, or the word isn't there.
        std::wstring_view besideOf(std::wstring_view word)
        {
            const Spoken* const label = spokenLike(word);
            for (size_t i = 0; label && i < g_spokenCount; ++i)
            {
                if (const Spoken& s = g_spoken[i]; &s != label && s.x > label->x && std::abs(s.y - label->y) < 4)
                {
                    return s.text;
                }
            }
            return {};
        }

        void hearStable()
        {
            Source& source = Live::source();
            const auto count = [&](uint32_t word) {
                const std::wstring s(besideOf(source.word(word)));
                return numeric(s.c_str()) && s.size() < 10 ? static_cast<int>(std::wcstol(s.c_str(), nullptr, 10)) : -1;
            };
            // The horse the window was opened for has to be the one it tells of.
            Scene::Stable now;
            const uint32_t id = Beasts::shown();
            const Thing* const horse = id ? source.horse(id) : nullptr;
            const std::wstring* const level = horse ? horse->value(source.word(Game::Level)) : nullptr;
            const Spoken *const name = horse ? spokenLike(horse->name) : nullptr, *const price = spokenLike(source.word(Game::StablePrice));
            bool all = name && price && level && alike(besideOf(source.word(Game::Level)), *level);
            constexpr std::array<std::array<uint32_t, 2>, 3> kSays = {{{Game::Heal, Game::Heal}, {Game::Buy, Game::Sell}, {Game::Leave, Game::GoOn}}};       // the last: beside a horse for sale, beside his own
            for (size_t i = 0; all && i < g_spokenCount; ++i)
            {
                const Spoken& s = g_spoken[i];
                // Below it are the words to click on, and one of them tells whose it is. (The game writes "your horse" over one that is for sale too, for who has none.)
                if (s.y > price->y + 12)
                {
                    const auto which = std::find_if(kSays.begin(), kSays.end(), [&](const std::array<uint32_t, 2>& w) { return alike(s.text, source.word(w[0])) || alike(s.text, source.word(w[1])); });
                    all = which != kSays.end() && s.right > s.left;
                    now.his = now.his || alike(s.text, source.word(Game::Sell)) || alike(s.text, source.word(Game::Heal));
                    now.words[all ? static_cast<size_t>(which - kSays.begin()) : 0] = all ? std::pair{static_cast<int>(s.left), static_cast<int>(s.right)} : std::pair{0, 0};
                }
            }
            const Thing* const own = all && !now.his ? source.horse(0) : nullptr;
            now.beside = own && own->id != id ? own->id : 0;
            now.price = count(Game::StablePrice);
            now.healing = count(Game::HealingCosts);
            now.riding = besideOf(source.word(Game::Riding));
            for (const Steeds::Steed& s : Steeds::all())
            {
                now.called = s.id == id ? s.name : now.called;
                now.besideCalled = now.beside && s.id == now.beside ? s.name : now.besideCalled;
                now.gear = s.id == id ? s.gear != 0 : now.gear;
                now.bags = s.id == id ? s.bags != 0 : now.bags;
            }
            now.horse = all && now.price >= 0 && now.words[2].second ? id : 0;
            if (!now.horse && g_spokenCount == 2)
            {
                // It is of no horse: what he says, and far below it the word to go on with.
                const Spoken &first = g_spoken[0], &second = g_spoken[1], &says = first.y < second.y ? first : second, &word = first.y < second.y ? second : first;
                if (word.y > says.y + 200 && word.right > word.left && (alike(word.text, source.word(Game::Leave)) || alike(word.text, source.word(Game::GoOn))))
                {
                    now = {};
                    now.told = says.text;
                    now.words[2] = {static_cast<int>(word.left), static_cast<int>(word.right)};
                }
            }
            static bool s_told = false;
            if (!now.there() && g_tick - g_stableSince + 1 >= kStableWaits && !std::exchange(s_told, true))
            {
                LOG("Panels: what the stable's window says isn't understood, it stays the game's (horse {}, {}):{}", id, horse ? readable(horse->name, 60) : std::string("unknown"), spokenNow());
            }
            g_stable = now.there() ? std::move(now) : Scene::Stable();
        }

        void tellSpots(const std::vector<Zone>& all)
        {
            static std::string s_told;
            const float w = static_cast<float>(Resolution::width()), h = static_cast<float>(Resolution::height());
            std::vector<std::string> parts;
            std::string now;
            for (size_t i = 0; i < all.size(); ++i)
            {
                if (i % 24 == 0)
                {
                    parts.emplace_back();
                }
                const std::string one = Fmt::format(" {} {} {:.4f} {:.4f} {:.4f} {:.4f};", static_cast<int>(all[i].spot), all[i].id, all[i].x / w, all[i].y / h, all[i].w / w, all[i].h / h);
                parts.back() += one;
                now += one;
            }
            if (now != s_told)
            {
                s_told = now;
                LOG("Panels: spots 0/{}:", parts.size());
                for (size_t i = 0; i < parts.size(); ++i)
                {
                    LOG("Panels: spots {}/{}:{}", i + 1, parts.size(), parts[i]);
                }
            }
        }

        void cellsOf(int container, Word where, float top)
        {
            for (const Live::Held& h : Live::contents(container))
            {
                g_scene.cells.push_back({h.id, where, static_cast<float>(h.column) * 60.0f, top + static_cast<float>(h.row) * 60.0f, static_cast<float>(h.wide) * 60.0f, static_cast<float>(h.high) * 60.0f});
            }
        }

        // The window of the chest: the chest itself, or a mount's saddlebags.
        void bagsNow(const Saddlebags::Shown& chest)
        {
            Scene& s = g_scene;
            s.chestRows = chest.rows;
            s.side = !SharedChest::there() ? -1 : SharedChest::shown() ? 1 : 0;
            s.sideWaits = s.side == 1 ? SharedChest::waiting() : 0;
            s.bags = -1;
            s.bagsOf.clear();
            for (const Steeds::Steed& steed : chest.place >= 0 ? Steeds::all() : std::vector<Steeds::Steed>())
            {
                if (steed.place == chest.place)
                {
                    s.bags = steed.bags;
                    s.bagsOf = Words::with(Word::BagsOf, steed.name.empty() ? steed.kind : steed.name);
                }
            }
        }

        // What the mouse is on. A card that leads into the book stays open on the way to it.
        void look(bool away)
        {
            away = away || Arrange::open();
            Scene& s = g_scene;
            s.plain = Config::ui.oldCards != (Focus::keyDown(VK_SHIFT) || Inject::held(VK_SHIFT));
            float x = 0.0f, y = 0.0f;
            UiCanvas::cursor(x, y);
            const Zone* const zone = away ? nullptr : at(x, y, g_cards);
            const uint32_t now = GetTickCount();
            if (zone && (zone->spot == Spot::Card || zone->spot == Spot::BookSkill || zone->spot == Spot::BookArt))
            {
                g_onAt = now;
                return;
            }
            if (zone && zone->spot != Spot::Wall && zone->pass != static_cast<uint8_t>(Pass::Book))
            {
                s.over = zone->spot;
                s.overId = zone->id;
                g_onAt = now;
            }
            else if (away || !g_cards || now - g_onAt > 250)
            {
                s.over = Spot::None;
                s.overId = 0;
            }
            g_cards = s.over == Spot::Skill || s.over == Spot::SkillPoint || s.over == Spot::Art;
        }

        // The next or the previous page of the book.
        void turnPage(const Hero& hero, int step)
        {
            std::vector<int> all;
            int& page = g_scene.book == Scene::Book::Arts ? g_scene.bookArt : g_scene.bookSkill;
            if (g_scene.book == Scene::Book::Arts)
            {
                all = artPages(hero, g_scene.bookShown);
                page = artPage(hero, page, g_scene.bookShown);
            }
            else
            {
                for (const Hero::Skill& s : hero.skills)
                {
                    all.push_back(s.id);
                }
            }
            if (all.empty())
            {
                return;
            }
            const auto found = std::find(all.begin(), all.end(), page);
            const int count = static_cast<int>(all.size()), now = found == all.end() ? 0 : static_cast<int>(found - all.begin());
            page = all[static_cast<size_t>(((now + step) % count + count) % count)];
        }

        // The bookmarks of the hero's chapter.
        constexpr int kSkillsMark = 1, kBlowsMark = 2, kSpellsMark = 3;

        // The game's book: which of our pages is open, and the bookmarks that there are.
        void bookNow(cUI_Manager* manager)
        {
            Scene& s = g_scene;
            s.book = Scene::Book::None;
            s.bookShown = Scene::Shown::All;
            s.bookMarks = 0;
            const Sacred::cUI_Diary* const diary = UiState::shown(W::questbook) ? manager->questbook() : nullptr;
            if (!diary || diary->currentTab != 1 || diary->books.size() < 2 || diary->books.size() > Sacred::cUI_Diary::tabCount || !diary->books[1])
            {
                return;
            }
            const Sacred::cUI_Book& book = *diary->books[1];
            for (int i = 0; i < Sacred::cUI_Book::tabCount; ++i)
            {
                s.bookMarks = static_cast<uint8_t>(s.bookMarks | (book.tabs[i].visible() ? 1 << i : 0));
            }
            const int mark = book.selectedTab;
            if (mark == kSkillsMark)
            {
                s.book = Scene::Book::Skills;
            }
            else if (mark == kBlowsMark || mark == kSpellsMark)
            {
                s.book = Scene::Book::Arts;
                const bool both = book.tabs[kBlowsMark].visible() && book.tabs[kSpellsMark].visible();
                s.bookShown = !both ? Scene::Shown::All : mark == kBlowsMark ? Scene::Shown::Blows : Scene::Shown::Spells;
            }
        }

        // What is open, and where; false: nothing of it is ours.
        bool sceneNow()
        {
            cUI_Manager* const manager = UiState::manager();
            Scene& s = g_scene;
            const bool modal = UiState::messageBox() || UiState::escapeMenu() || UiState::shown(W::purchase) || UiState::shown(W::horse);

            // The pages.
            const Scene::Left was = s.left;
            s.left = Scene::Left::None;
            if (UiState::shown(W::inventory))
            {
                const Sacred::cUI_Inventory3* const pack = manager->inventory();
                const cUI_TabControl* const tabs = pack->tabs ? pack->tabs->tabControl : nullptr;
                if (tabsOf(tabs, 3, s.packTabs))
                {
                    s.left = tabs->activePage == 0 ? Scene::Left::Backpack : tabs->activePage == 1 ? Scene::Left::Arts : Scene::Left::Combos;
                }
            }
            if (s.left != was)
            {
                g_pageSince = g_tick;
                g_discs.clear();
                g_stranger = {};
                g_artInHand = g_trueSince = 0;
                g_artDown = false;
            }
            // What stands there in a network game stays the game's: the backpack is ours all the same.
            s.above = Scene::Above::None;
            s.stall = 0;
            Lying lying;
            if (UiState::shown(W::merchant))
            {
                if (const cUI_TabControl* const tabs = merchantTabs(); tabsOf(tabs, 3, s.stallTabs))
                {
                    s.above = Scene::Above::Merchant;
                    s.stall = tabs->activePage;
                    g_stallAt = g_stalls.containers[static_cast<size_t>(s.stall)];
                }
            }
            else
            {
                g_tradeSince = 0;
                s.above = UiState::shown(W::chest) ? Scene::Above::Chest : Scene::Above::None;
            }
            if (smithNow())
            {
                s.above = Scene::Above::Smith;
                lying.sockets = Live::socketsIn(UiState::window(W::blacksmith));
                std::transform(lying.sockets.begin(), lying.sockets.end(), lying.things.begin(), [](const Live::Socket& in) { return in.id; });
            }
            else if (UiState::shown(W::master))
            {
                if (const auto* const tabs = static_cast<const cUI_TabControl*>(Live::tabsOfMaster(UiState::window(W::master))); tabsOf(tabs, 2, s.stallTabs))
                {
                    s.above = Scene::Above::Master;
                    s.stall = tabs->activePage;
                    lying.things = Live::runesIn(tabs->pages[tabs->activePage].window);
                    lying.arts = Live::artsIn(tabs->pages[tabs->activePage].window);
                }
            }
            bookNow(manager);
            const bool sheet = UiState::shown(W::stats) && UiState::shown(W::equipment);
            g_choosing = sheet ? g_choosing : 0;
            g_byHand = g_byHand && sheet;

            // The hero and his things.
            Source& source = Live::source();
            const uint32_t hovered = s.over == Spot::Thing ? static_cast<uint32_t>(s.overId) : s.over == Spot::Worn ? source.wornAt(static_cast<Place>(s.overId)) :
                s.over == Spot::Bay && static_cast<size_t>(s.overId) < s.bays.size() ? s.bays[static_cast<size_t>(s.overId)].id : 0;
            const Saddlebags::Shown chest = Saddlebags::shown();
            const int one = s.above == Scene::Above::Merchant ? g_stallAt : chest.container;
            const bool stands = s.above == Scene::Above::Merchant || s.above == Scene::Above::Chest;
            Live::refresh(s.above == Scene::Above::Smith ? std::span<const int>(g_benches) : std::span(&one, stands ? 1u : 0u), lying.things, hovered);
            const Hero* const hero = source.hero();
            if (!hero)
            {
                return false;
            }
            if (g_choosing && hero->newSkills < g_choosing)
            {
                g_choosing = 0;
            }
            g_byHand = g_byHand && hero->newSkills > 0;
            if (!sheet || g_count.hero != hero->id || g_count.level != hero->level)
            {
                g_count = {hero->id, hero->level};
                g_turns = g_task.ask == Ask::None ? 0 : g_turns;
            }
            s.sheet = sheet && !g_byHand;
            s.picks.clear();
            for (size_t i = 0; g_choosing && g_list == List::Picks && i < g_picks.size(); ++i)
            {
                // Below the last of eight there is his health.
                if (g_picks[i] || (i < 8 && !g_rows[i].empty()))
                {
                    s.picks.push_back({static_cast<int>(i), g_picks[i], g_picks[i] ? source.word(Game::SkillName + static_cast<uint32_t>(g_picks[i])) : g_rows[i]});
                }
            }

            // The places: all windows are as large as each other, or they stay the game's.
            const Corner left = cornerOf(W::inventory), above = cornerOf(s.above == Scene::Above::Smith ? W::blacksmith : s.above == Scene::Above::Master ? W::master : W::merchant),
                right = cornerOf(W::stats), bar = cornerOf(W::taskbar), book = cornerOf(W::questbook);
            Corner worn = cornerOf(W::equipment);
            worn.y += g_lift ? static_cast<float>(kLift) * kUnit * worn.k : 0.0f;
            s.sheet = s.sheet && std::abs(worn.x - right.x) < 1.0f && std::abs(worn.y - right.y) < 1.0f && right.k == left.k;
            s.above = above.k == left.k ? s.above : Scene::Above::None;
            s.book = book.k == left.k ? s.book : Scene::Book::None;
            if (s.book == Scene::Book::None && std::exchange(g_bookDrawn, false))
            {
                leave(Pass::Book);          // closed, or at another chapter: where our pages were, the clicks are for what lies there
                g_fresh = true;
            }
            const float k = s.scale = left.k;
            s.leftX = left.x;
            s.leftY = left.y;
            s.aboveX = above.x;
            s.aboveY = above.y;
            s.rightX = right.x - 640.0f * k;
            s.rightY = right.y;
            s.bookX = book.x - 320.0f * k;
            s.bookY = book.y;
            s.screenHigh = static_cast<float>(Resolution::height());
            const bool moved = Arrange::of(Arrange::Piece::Pack).own || Arrange::of(Arrange::Piece::Stall).own || Arrange::of(Arrange::Piece::Sheet).own;
            s.screenWide = moved ? static_cast<float>(Resolution::width()) : 0.0f;

            // The bar's places: those for weapons end at its middle, those for arts begin there.
            float first = 1e9f, arts = 1e9f, last = -1e9f;
            if (Sacred::cUI_Taskbar2* const taskbar = manager->taskbar())
            {
                for (int i = 0; i < Sacred::cUI_Taskbar2::slotCount; ++i)
                {
                    if (cUI_Control2* const slot = taskbar->weaponSlots[i]; slot && slot->visible())
                    {
                        first = std::min(first, static_cast<float>(slot->absoluteRect().x));
                    }
                    if (cUI_Control2* const slot = taskbar->artSlots[i]; slot && slot->visible())
                    {
                        const UiRect r = slot->absoluteRect();
                        arts = std::min(arts, static_cast<float>(r.x));
                        last = std::max(last, static_cast<float>(r.x + r.width));
                    }
                }
            }
            // The player may have put the bar somewhere else (arrange.h): one makes room for the other only where they meet.
            const auto across = [&](float x) { return bar.x + x * kUnit * bar.k; };
            const float upper = bar.y + 1298.0f * bar.k, lower = bar.y + 1440.0f * bar.k;
            const bool meets = first < 1e8f && upper < s.leftY + 1440.0f * k && lower > s.leftY + 1206.0f * k && across(last > first ? last : first) > s.leftX;
            s.shelfRoom = meets ? (across(first) - s.leftX) / k : 798.0f;
            s.tight = last > -1e8f && across(last) > s.rightX + 1863.0f * k && across(arts) < s.rightX + 2350.0f * k && upper < s.rightY + 1425.0f * k && upper > s.rightY + 1280.0f * k;
            g_lift = s.sheet && s.tight;

            placesOf(s, lying);
            s.cells.clear();
            if (s.above == Scene::Above::Merchant)
            {
                cellsOf(g_stallAt, Word::OnSale, kStallCells);
            }
            else if (s.above == Scene::Above::Chest)
            {
                bagsNow(chest);
                cellsOf(chest.container, chest.place >= 0 ? Word::InBags : Word::InChest, s.chestTop());
            }
            if (s.left == Scene::Left::Backpack)
            {
                cellsOf(static_cast<int>(hero->id), Word::InPack, kPackCells);
            }

            // What he chose, and what he points at.
            g_holding = cMouse::instance()->heldItem != nullptr || (g_artInHand && g_tick - g_artInHand < 3);
            int step = 0;
            {
                std::scoped_lock lock(g_lock);
                if (s.left != Scene::Left::Backpack)
                {
                    g_shared.filter = Sort::All;
                    g_shared.search.clear();
                    g_typing = false;
                }
                s.filter = g_shared.filter;
                s.search = g_shared.search;
                s.bookSkill = g_shared.bookSkill;
                s.bookArt = g_shared.bookArt;
                step = std::exchange(g_shared.bookStep, 0);
                if (g_shared.task.ask != Ask::None)
                {
                    g_task = std::exchange(g_shared.task, {});
                    g_taskSince.now();
                    g_turns = 0;
                }
            }
            s.typing = g_typing;
            s.caret = s.typing && GetTickCount() / 500 % 2 == 0;
            if (step && s.book != Scene::Book::None)
            {
                turnPage(*hero, step);
                std::scoped_lock lock(g_lock);
                g_shared.bookSkill = s.bookSkill;
                g_shared.bookArt = s.bookArt;
            }
            look(modal || g_holding || UiState::shown(W::questbook));

            // The stable, over all of them.
            const bool stable = UiState::shown(W::horse);
            g_stableSince = stable && !g_stableSince ? std::max(g_tick, 1u) : g_stableSince;
            s.stable = g_stable;
            if (s.stable.there())
            {
                const Corner box = cornerOf(W::horse);
                s.stable.x = box.x;
                s.stable.y = box.y;
                s.stable.k = box.k;
                float x = 0.0f, y = 0.0f;
                UiCanvas::cursor(x, y);
                if (const Zone* const word = UiState::messageBox() || UiState::escapeMenu() || Arrange::open() ? nullptr : at(x, y, false); word && word->spot == Spot::Horse)
                {
                    s.over = Spot::Horse;
                    s.overId = word->id;
                }
            }
            // The book opens on the page it was closed on: on its way to the hero's own there is nothing of ours.
            return s.left != Scene::Left::None || s.above != Scene::Above::None || s.sheet || s.book != Scene::Book::None || g_byHand || g_task.ask == Ask::Book || stable;
        }

        // A rune that was clicked on with Ctrl: as soon as the hand has it, it goes to the master's place.
        void carryOn()
        {
            std::scoped_lock lock(g_lock);
            if (!g_shared.carries)
            {
                return;
            }
            const bool held = cMouse::instance()->heldItem != nullptr;
            if (held && g_scene.above == Scene::Above::Master && g_scene.stall == 1)
            {
                click(W::master, g_shared.toX, g_shared.toY);
            }
            g_shared.carries = held || g_scene.above != Scene::Above::Master || GetTickCount() - g_shared.carries > 1500 ? 0 : g_shared.carries;
        }

        void runesNow()                                 // g_lock held
        {
            g_shared.runes.clear();
            g_shared.bayX = g_shared.bayY = -1;
            if (g_scene.above != Scene::Above::Master || g_scene.stall != 1 || g_scene.left != Scene::Left::Backpack)
            {
                return;
            }
            const auto middle = [](float from, float size) { return static_cast<int>(std::lround((from + 0.5f * size) / kUnit)); };
            for (const Scene::Bay& b : g_scene.bays)
            {
                if (b.what == Scene::Bay::For::Rune && !b.full())
                {
                    g_shared.bayX = middle(b.x, b.w);
                    g_shared.bayY = middle(b.y, b.h);
                    break;
                }
            }
            for (const Scene::Cell& c : g_scene.cells)
            {
                const Thing* const t = c.where == Word::InPack ? Live::source().thing(c.id) : nullptr;
                if (t && t->kind == Kind::Rune)
                {
                    g_shared.runes.push_back({static_cast<int>(c.id), middle(c.x, c.w), middle(c.y, c.h)});
                }
            }
        }

        // --- What still lasts of the hero's arts, beside his portrait: the disc of each with the seconds that are left.

        void drawLasting()
        {
            struct Shown
            {
                int art, image, thing, seconds;
                bool operator==(const Shown&) const = default;
            };
            struct Laid
            {
                std::vector<Shown> all;
                int kind = 0;
                float x = 0.0f, y = 0.0f, k = 0.0f;
                float first = 0.0f, step = 0.0f;        // the left edge of the first disc, and how far it is to the next
                bool operator==(const Laid&) const = default;
            };
            static Laid s_laid;
            static Recording s_drawn;
            Laid now;
            for (const Live::Lasting& l : Live::lasting(now.kind))
            {
                now.all.push_back({l.art, l.image, l.thing, static_cast<int>(std::ceil(l.left))});
            }
            DeviceProxy* const proxy = DeviceProxy::instance();
            const Arrange::Place mine = Arrange::of(Arrange::Piece::Lasting);
            if (now.all.empty() || !proxy || !mine.shown)
            {
                return;
            }
            constexpr float kDisc = 56.0f, kStep = 70.0f, kTop = 92.0f;
            const float line = Arrange::line(), row = static_cast<float>(now.all.size() - 1) * kStep + kDisc;
            float wide = mine.wide / line;
            // The hero's sheet ends at the portrait: then they stand on its other side.
            if (!mine.own && !Arrange::of(Arrange::Piece::Sheet).own && (UiState::shown(W::stats) || UiState::shown(W::equipment)))
            {
                wide = std::min(wide, (static_cast<float>(Resolution::width()) - mine.left) / line - 710.0f);
            }
            now.x = mine.x + mine.left * mine.by;
            now.y = mine.y;
            now.k = line * mine.by;
            // At the right of the screen one more comes in at the left of the others.
            now.first = mine.side == 1.0f ? wide - kDisc : mine.side * (wide - row);
            now.step = mine.side == 1.0f ? -kStep : kStep;
            if (!(now == s_laid) || !Draw::good(s_drawn))
            {
                constexpr Style kSeconds = kText.at(27.0f, 32.0f);
                Draw::start(s_drawn);
                Draw::place(now.x, now.y, now.k);
                for (size_t i = 0; i < now.all.size(); ++i)
                {
                    const float x = now.first + static_cast<float>(i) * now.step;
                    if (now.all[i].thing >= 0)
                    {
                        Draw::disc(x + kDisc * 0.5f, kTop + kDisc * 0.5f, kDisc * 0.46f, 0xE60E0F12);
                        if (nvrhi::ITexture* const painted = Live::painted(now.all[i].thing))
                        {
                            constexpr float kIn = 7.0f;
                            Draw::picture(painted, x + kIn, kTop + kIn, kDisc - 2.0f * kIn, kDisc - 2.0f * kIn, 0.0f, 0.0f, 1.0f, 1.0f);
                        }
                    }
                    else if (!now.all[i].image)
                    {
                        Draw::art(now.kind, now.all[i].art, true, x, kTop, kDisc);
                    }
                    else if (const Picture bottle = Live::image(now.all[i].image); bottle.texture)
                    {
                        Draw::picture(bottle.texture, x, kTop, kDisc, kDisc, bottle.u0, bottle.v0, bottle.u1, bottle.v1);
                    }
                }
                for (size_t i = 0; i < now.all.size(); ++i)
                {
                    const float x = now.first + static_cast<float>(i) * now.step;
                    const int s = now.all[i].seconds;
                    Draw::piece(Piece::DiscRing, x, kTop, kDisc, kDisc);
                    const std::wstring says = s < 100 ? std::to_wstring(s) : std::to_wstring(s / 60) + (s % 60 < 10 ? L":0" : L":") + std::to_wstring(s % 60);
                    Draw::textCenter(says, x - 7.0f, kTop + kDisc + 1.0f, kStep, s > 5 ? kSeconds : kSeconds.in(Ink::Red));
                }
                Draw::finish();
                s_laid = std::move(now);
            }
            proxy->syncBatch();
            DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { safely("drawing what lasts", [target] { Draw::play(s_drawn, target); }); });
        }

        // --- What takes the game more than a click.

        void goOn(const Hero& hero)
        {
            cUI_Manager* const manager = UiState::manager();
            const bool waited = g_clicked.past(12, 120);        // between two clicks of ours
            if (g_task.ask != Ask::None && g_taskSince.past(400, 5000))
            {
                LOG("Panels: the game didn't do what was asked of it ({}, {})", static_cast<int>(g_task.ask), g_task.id);
                g_task = {};
            }
            // Points and new skills are given out in the hero's sheet: asked for in the book, that opens first. The game closes the book for it.
            if ((g_task.ask == Ask::Attribute || g_task.ask == Ask::Skill || g_task.ask == Ask::NewSkill) && !g_scene.sheet && UiState::shown(W::questbook))
            {
                g_later = std::exchange(g_task, {});
                g_laterSince.now();
                Inject::key('I', true);
                Inject::key('I', false);
                return;
            }
            if (g_later.ask != Ask::None && (g_scene.sheet || g_laterSince.past(1, 3000)))
            {
                g_task = g_scene.sheet ? g_later : Task();
                g_taskSince.now();
                g_turns = 0;
                g_later = {};
            }
            if (g_task.ask == Ask::NewSkill)
            {
                g_task = {};
                g_choosing = hero.newSkills;
                g_choosingSince.now();
                g_turned = g_listed = false;
                g_turns = 0;
            }
            if (g_task.ask == Ask::Book)
            {
                Sacred::cUI_Diary* const diary = UiState::shown(W::questbook) ? manager->questbook() : nullptr;
                if (!waited)
                {
                    return;
                }
                g_clicked.now();
                const auto at = [](cUI_Control2& control) {
                    const UiRect r = control.absoluteRect();
                    click(W::questbook, r.x + r.width / 2, r.y + r.height / 2);
                };
                if (!diary)
                {
                    if (g_turns++ == 0)
                    {
                        Inject::key('L', true);
                        Inject::key('L', false);
                    }
                }
                else if (diary->currentTab != 1)
                {
                    at(diary->tabs[1]);
                }
                else if (diary->books.size() == Sacred::cUI_Diary::tabCount && diary->books[1])
                {
                    // Without a page for its kind an art is on the other one; who knows none has neither.
                    Sacred::cUI_Book& book = *diary->books[1];
                    int wanted = g_task.book != Scene::Book::Arts ? kSkillsMark : isSpell(g_task.id) ? kSpellsMark : kBlowsMark;
                    wanted = wanted == kSkillsMark || book.tabs[wanted].visible() ? wanted : kBlowsMark + kSpellsMark - wanted;
                    if (book.selectedTab == wanted || !book.tabs[wanted].visible())
                    {
                        g_task = {};
                    }
                    else
                    {
                        at(book.tabs[wanted]);
                    }
                }
                return;
            }
            if (!g_scene.sheet)
            {
                return;
            }
            // A point given out meanwhile needs the list for itself.
            g_choosing = g_task.ask == Ask::Attribute || g_task.ask == Ask::Skill ? 0 : g_choosing;
            if (g_task.ask == Ask::Pick || g_task.ask == Ask::PickBack)
            {
                if (!waited)
                {
                    return;
                }
                const Task task = std::exchange(g_task, {});
                if (g_choosing && g_list == List::Picks)
                {
                    g_clicked.now();
                    click(W::stats, task.ask == Ask::Pick ? 896 : 784, task.ask == Ask::Pick ? 80 + 19 * task.id : 58);
                }
                return;
            }
            if (g_choosing)
            {
                g_listed = g_listed || g_list == List::Picks;
                g_turned = g_turned || g_listed;
                if (g_listed ? g_list == List::Attributes || g_list == List::Skills : g_choosingSince.past(240, 4000))
                {
                    if (!g_listed)
                    {
                        LOG("Panels: the game's list of the skills to pick from didn't open: he picks in the game's own sheet");
                        g_byHand = true;
                    }
                    g_choosing = 0;                     // he went back to his own
                    return;
                }
            }
            // The game's list shows what is asked of it. With nothing asked, the attributes, for how many points are left for them. A click on its title turns it, and
            // closes the list of those to pick from.
            const bool attributes = g_task.ask == Ask::Attribute || !g_count.read;
            const List wanted = g_task.ask == Ask::Skill || (g_choosing && !g_turned) ? List::Skills : attributes && !g_choosing ? List::Attributes : List::Unknown;
            if (wanted == List::Unknown || g_list == List::Unknown || !waited)
            {
                return;
            }
            if (g_list != wanted)
            {
                if (g_turns < 4)
                {
                    ++g_turns;
                    g_clicked.now();
                    click(W::stats, 784, 58);
                }
                return;
            }
            g_turned = g_turned || g_choosing;
            g_turns = 0;
            const auto called = [&](const std::wstring& name) { return std::find_if(g_rows.begin(), g_rows.end(), [&](const std::wstring& r) { return alike(r, name); }); };
            const auto plus = [&](auto row) {
                g_clicked.now();
                click(W::stats, 896, 80 + 19 * static_cast<int>(row - g_rows.begin()));
            };
            if (g_choosing)
            {
                // Its row "New skill" opens the list of those to pick from.
                if (const auto row = called(Live::source().word(Game::NewSkill)); row != g_rows.end())
                {
                    plus(row);
                }
                return;
            }
            if (g_task.ask != Ask::Attribute && g_task.ask != Ask::Skill)
            {
                return;
            }
            const bool attribute = g_task.ask == Ask::Attribute;
            const std::wstring& name = Live::source().word(attribute ? Game::Strength + static_cast<uint32_t>(g_task.id) : Game::SkillName + static_cast<uint32_t>(g_task.id));
            const auto row = called(name);
            if (row != g_rows.end() && (attribute ? hero.attributePoints : hero.skillPoints) > 0)
            {
                plus(row);
            }
            else if (row == g_rows.end())
            {
                LOG("Panels: no row of the game's list is called like {} {}: no point given out", attribute ? "attribute" : "skill", g_task.id);
            }
            g_task = {};
        }

        // --- Drawing.

        void close()
        {
            g_typing = false;
            g_live = false;
            g_lift = false;
            g_mute = Mute::None;
            if (!g_open)
            {
                return;
            }
            g_open = g_bookDrawn = g_cards = false;
            g_choosing = 0;
            g_byHand = false;
            g_count = {};
            g_task = {};
            g_list = List::Unknown;
            g_picks.clear();
            g_turns = 0;
            g_scene = Scene();
            g_discs.clear();
            leave();
            Live::rest();
            std::scoped_lock lock(g_lock);
            g_shared.zones.clear();
            if (Config::debug.uiTrace)
            {
                tellSpots(g_shared.zones);
            }
            g_shared.discs.clear();
            g_shared.left = Scene::Left::None;
            g_shared.filter = Sort::All;
            g_shared.search.clear();
            g_shared.task = {};
        }

        void drawFigures(Pass pass)
        {
            const std::vector<Figure>& all = figures(pass);
            if (all.empty())
            {
                return;
            }
            UiCanvas::FrameScope unconfined{{0.0f, 0.0f, false}};
            const UiCanvas::Placement p = UiCanvas::placement();
            for (const Figure& f : all)
            {
                if (!safely("drawing a thing", [&] { Live::figure(g_device, f.thing, (f.x - p.originX) / p.scale, (f.y - p.originY) / p.scale, f.w / p.scale, f.h / p.scale); }))
                {
                    return;
                }
            }
        }

        void paintOnce(Pass pass)
        {
            bool& done = g_painted[static_cast<size_t>(pass)];
            DeviceProxy* const proxy = DeviceProxy::instance();
            if (done || !g_on || g_broken || !proxy)
            {
                return;
            }
            if (pass != Pass::Under)
            {
                paintOnce(Pass::Under);
            }
            done = true;
            const Mute mute = g_mute;
            const Fake fake = t_fake;
            const bool hearing = g_hearing;
            g_mute = Mute::None;
            g_hearing = false;
            t_fake.on = false;
            g_pass = pass;
            proxy->syncBatch();
            DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { safely("drawing", [target] { paint(g_pass, Live::source(), g_scene, target); }); });
            if (!g_broken)
            {
                g_fresh = g_fresh || painted(pass).anew;
                drawFigures(pass);
            }
            g_mute = mute;
            g_hearing = hearing;
            t_fake = fake;
        }

        // A label's letters as the game hands them on: a vector of them.
        std::wstring_view lettersOf(const void* text)
        {
            const auto* const range = static_cast<const wchar_t* const*>(text);
            const size_t n = range[0] && range[1] > range[0] ? static_cast<size_t>(range[1] - range[0]) : 0;
            return n <= 4096 ? std::wstring_view(range[0], n) : std::wstring_view();
        }

        // The game's label of what our card is about.
        bool carded(Spot spot)
        {
            Source& source = Live::source();
            if (g_scene.over != spot)
            {
                return false;
            }
            if (spot == Spot::Worn)
            {
                const uint32_t id = source.wornAt(static_cast<Place>(g_scene.overId));
                return id && source.thing(id);
            }
            if (spot == Spot::Work)
            {
                return source.work(g_scene.overId) != nullptr;
            }
            if (spot == Spot::Make)
            {
                return !source.word(makes(g_scene)).empty();
            }
            if (spot == Spot::Bay)
            {
                using For = Scene::Bay::For;
                const Scene::Bay* const b = static_cast<size_t>(g_scene.overId) < g_scene.bays.size() ? &g_scene.bays[static_cast<size_t>(g_scene.overId)] : nullptr;
                // What goes to an empty place our window says beside it or below; what will come of the runes only the game knows.
                return b && (b->id ? b->what == For::Art || source.thing(b->id) : b->work >= 0 ? source.work(b->work) != nullptr : !b->full() && b->what != For::Made);
            }
            const Scene::Cell* const cell = g_scene.cell(g_scene.overId);
            return cell && source.thing(cell->id);
        }

        // On the page of the arts the game is shown the mouse where it has the disc he points at; else on a disc whose label isn't known yet, or no more: it has the
        // art's name and its numbers.
        void pointAtDisc()
        {
            g_asking = -1;
            if (const uint32_t clicks = g_artClicks; clicks != g_artClicked)
            {
                g_artClicked = clicks;
                g_trueSince = g_tick;
            }
            if (g_holding || g_artDown || (g_trueSince && g_tick - g_trueSince < 4) || g_scene.over == Spot::Tab)
            {
                return;
            }
            t_fake = {true, kAway, kAway};
            const bool on = g_scene.over == Spot::Art;
            for (size_t i = 0; i < g_discs.size() && g_asking < 0; ++i)
            {
                g_asking = on && g_discs[i].art == g_scene.overId ? static_cast<int>(i) : -1;
            }
            for (size_t i = 0; i < g_discs.size() && g_asking < 0; ++i)
            {
                if ((!g_discs[i].art || !Live::heardArt(g_discs[i].named)) && g_discs[i].asked < 6)
                {
                    ++g_discs[i].asked;
                    g_asking = static_cast<int>(i);
                }
            }
            if (g_asking >= 0)
            {
                const Disc& d = g_discs[static_cast<size_t>(g_asking)];
                t_fake = {true, d.x + 32, d.y + 32};
            }
        }

        // The game is shown the mouse on one of the smith's buttons after the other, until each has said what it does: first on the one it is on.
        void pointAtWork()
        {
            g_working = -1;
            if (g_holding || g_scene.over == Spot::Bay)
            {
                return;
            }
            const size_t first = g_scene.over == Spot::Work ? static_cast<size_t>(g_scene.overId) : 0;
            for (size_t n = 0; n < kWorks.size(); ++n)
            {
                const size_t i = (first + n) % kWorks.size();
                if (!g_workHeard[i] && g_workAsked[i] < 8)
                {
                    ++g_workAsked[i];
                    g_working = static_cast<int>(i);
                    t_fake = {true, static_cast<int>(kWorks[i].x + kWorks[i].w * 0.5f), static_cast<int>(kWorks[i].y + kWorks[i].h * 0.5f)};
                    return;
                }
            }
        }

        // The game's sheet sees the mouse only on those of its lower rows of which it says more (Detail). That takes the place of its list, so not while something is
        // asked of the list, and it closes that of the skills to pick from. On a row of the list it would explain that, and what it writes below would be gone.
        void pointAtRow()
        {
            t_fake = {true, kAway, kAway};
            g_detail = -1;
            constexpr std::array<int, static_cast<size_t>(Detail::count)> kRows = {286, 318, 337, 357};
            if (g_scene.over == Spot::Detail && g_scene.overId >= 0 && g_scene.overId < static_cast<int>(kRows.size()) && g_task.ask == Ask::None && g_list != List::Picks)
            {
                g_detail = g_scene.overId;
                t_fake = {true, g_detail ? 700 : 824, kRows[static_cast<size_t>(g_detail)]};
            }
        }

        struct Box
        {
            float left = 1e30f, top = 1e30f, right = -1e30f, bottom = -1e30f;
            bool sized(float w, float h) const { return std::abs(right - left - w) < 1.0f && std::abs(bottom - top - h) < 1.0f; }
            bool at(float x, float y) const { return std::abs(left - x) < 2.0f && std::abs(top - y) < 2.0f; }
        };

        // A flat square over the cells that isn't one of the usual tints: where the thing in the hand may go.
        bool marks(DWORD fvf, const void* verts)
        {
            if (!(fvf & D3DFVF_DIFFUSE))
            {
                return false;
            }
            const uint32_t color = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(verts) + 16);
            const bool known = std::find(g_tints.begin(), g_tints.begin() + g_tintCount, color) != g_tints.begin() + g_tintCount;
            if (!known && !g_holding && g_tintCount < g_tints.size())
            {
                g_tints[g_tintCount++] = color;
            }
            return g_holding && !known;
        }

        // One of the discs of the page, or its ring; false: it is the art in the hand.
        bool discAt(const Box& b)
        {
            const int x = static_cast<int>(std::lround(b.left)), y = static_cast<int>(std::lround(b.top));
            for (const Disc& d : g_discs)
            {
                if (d.x == x && d.y == y)
                {
                    return true;
                }
            }
            const bool opening = g_tick - g_pageSince < 3 && !cMouse::instance()->heldItem;
            if (g_stranger.x != x || g_stranger.y != y || g_tick - g_stranger.seen > 2)
            {
                g_stranger = {x, y, g_tick, g_tick};
            }
            g_stranger.seen = g_tick;
            // What stays where it is with the mouse elsewhere is a place of the page after all.
            int px = 0, py = 0;
            {
                const Fake fake = t_fake;
                t_fake.on = false;
                UiCanvas::frameCursor(px, py);
                t_fake = fake;
            }
            const bool under = px >= x - 8 && px < x + 72 && py >= y - 8 && py < y + 72;
            if (opening || (g_tick - g_stranger.since > 20 && !under))
            {
                g_discs.push_back({x, y});
                g_fresh = true;
                return true;
            }
            return false;
        }

        // Of the smith's and the combo master's windows: the back and its edges, the tabs, the face, the title, the name and the places, which we draw. What isn't
        // known stays, and tells what there is.
        bool ofTheWall(const Box& b, bool picture)
        {
            const bool master = g_mute == Mute::Master;
            const float w = b.right - b.left, h = b.bottom - b.top;
            if (w > 120.0f && h > 280.0f)
            {
                return true;
            }
            if (!picture)
            {
                return false;
            }
            constexpr float kEdges[][2] = {{6.0f, 32.0f}, {32.0f, 6.0f}, {32.0f, 5.0f}, {38.0f, 20.0f}, {38.0f, 18.0f}, {38.0f, 37.0f}, {96.0f, 128.0f}};
            const bool letter = w <= 40.0f && h <= 34.0f;
            if (std::any_of(std::begin(kEdges), std::end(kEdges), [&](const float (&e)[2]) { return b.sized(e[0], e[1]); }) ||
                (letter && b.right < 505.0f && b.top > (master ? 54.0f : 24.0f) && b.bottom < (master ? 91.0f : 62.0f)))
            {
                return true;
            }
            // His name may take two lines.
            if (master ? b.bottom < 50.0f || b.sized(kSlotW, kSlotH) || (b.top > 330.0f && h < 24.0f) || (letter && b.left > 505.0f && b.top > 180.0f && b.bottom < 262.0f) : b.sized(kBenchW, kBenchH))
            {
                return true;
            }
            const float ringY = master ? kRingY : kForgeY;
            g_drawing.symbol = g_drawing.symbol || (master && b.sized(kRing, kRing) && b.at(kSymbol.x, kSymbol.y));
            for (size_t i = 0; i < kRingX.size(); ++i)
            {
                if (w > 20.0f && h > 20.0f && b.left > kRingX[i] - 3.0f && b.right < kRingX[i] + kRing + 3.0f && b.top > ringY - 3.0f && b.bottom < ringY + kRing + 3.0f)
                {
                    ++g_drawing.rings[i];
                    return false;
                }
            }
            if (!letter || b.right >= 505.0f)
            {
                return false;
            }
            const bool beside = b.left > kBenchX + kBenchW && b.top > 55.0f && b.bottom < ringY - 4.0f;
            g_drawing.beside = g_drawing.beside || beside;
            // Below the smith's hammer stands what he asks for it.
            g_drawing.below = g_drawing.below || (b.top > ringY + kRing - 4.0f && (master || b.right < 400.0f));
            return beside && !master && g_ringsKnown;
        }

        // What of its texture such a draw shows.
        Picture pictureOf(DWORD fvf, const void* verts, DWORD count, UINT stride, IDirectDrawSurface7* texture)
        {
            Picture p;
            if (count != 4 || !Fvf::texCount(fvf))
            {
                return p;
            }
            if (DDrawRhi::Surface* const surface = DDrawRhi::Surface::from(texture))
            {
                std::scoped_lock lock(DDrawRhi::Context::lock());
                p.texture = surface->texture();
            }
            p.u0 = p.v0 = 1e30f;
            p.u1 = p.v1 = -1e30f;
            for (DWORD i = 0; i < count; ++i)
            {
                const auto* const uv = reinterpret_cast<const float*>(static_cast<const uint8_t*>(verts) + i * stride + Fvf::texCoordOffset(fvf, 0));
                p.u0 = std::min(p.u0, uv[0]);
                p.u1 = std::max(p.u1, uv[0]);
                p.v0 = std::min(p.v0, uv[1]);
                p.v1 = std::max(p.v1, uv[1]);
            }
            return p;
        }

        bool dropped(DWORD fvf, const void* verts, DWORD count, UINT stride, IDirectDrawSurface7* texture, const Box& b)
        {
            const float w = b.right - b.left, h = b.bottom - b.top;
            switch (g_mute)
            {
            case Mute::All: return true;
            case Mute::Cells: return texture ? !b.sized(8.0f, 8.0f) && !b.sized(17.0f, 16.0f) : !marks(fvf, verts);
            // Within the call that draws the cells: their lines, one picture each, and their tints. What lies there or in the hand is none of those.
            case Mute::Lines: return texture ? b.sized(32.0f, 32.0f) && std::abs(std::remainder(b.left, 32.0f)) < 0.5f : !marks(fvf, verts);
            case Mute::Worn: return texture ? !b.sized(8.0f, 8.0f) : !marks(fvf, verts);
            case Mute::Bar: return b.bottom < 100.0f;
            case Mute::Smith:
                for (size_t i = 0; texture && i < kWorks.size(); ++i)
                {
                    if (b.sized(kWorks[i].w, kWorks[i].h) && b.at(kWorks[i].x, kWorks[i].y))
                    {
                        if (const Picture disc = pictureOf(fvf, verts, count, stride, texture); disc.texture)
                        {
                            Live::hearWorkDisc(static_cast<int>(i), disc);
                        }
                        return false;
                    }
                }
                return ofTheWall(b, texture != nullptr);
            case Mute::Master: return ofTheWall(b, texture != nullptr);
            // Who keeps the stable, and the words to click on.
            case Mute::Stable: return !(texture && (b.sized(96.0f, 128.0f) || b.top > kStableWordsY - 4.0f));
            case Mute::Book:
                // First come the six tiles of its binding, the tabs and the bookmarks, which stay. Our pages go over them where its own begin, with the seventh tile,
                // and of all the game draws from there on only the corner that closes the book is left.
                if (const bool tile = texture && h > 200.0f; !g_painted[static_cast<size_t>(Pass::Book)] && (!tile || g_binding < 6))
                {
                    g_binding += tile ? 1 : 0;
                    return false;
                }
                paintOnce(Pass::Book);
                return !g_broken && !(b.sized(34.0f, 34.0f) && b.at(861.0f, 129.0f));
            case Mute::Combos: return !(texture && (w >= 200.0f || h >= 200.0f));
            case Mute::Arts:
                if (texture && b.sized(64.0f, 64.0f) && !discAt(b))
                {
                    g_artInHand = g_tick;
                    paintOnce(Pass::Over);
                    return false;
                }
                return !(texture && (w >= 200.0f || h >= 200.0f));
            case Mute::Sheet:
                if (texture && b.sized(40.0f, 40.0f) && b.at(804.0f, 264.0f))
                {
                    // The last foe's portrait.
                    if (const Picture foe = pictureOf(fvf, verts, count, stride, texture); foe.texture)
                    {
                        Live::hearFoe(foe);
                    }
                    return true;
                }
                return !(b.sized(34.0f, 33.0f) && b.at(898.0f, 10.0f));
            default: return false;
            }
        }
    }

    void install()
    {
        if (!Config::ddraw.nvrhi || !UiCanvas::enabled() || Sacred::reBorn())
        {
            return;
        }
        g_installed = Live::install();
        LOG("Panels: {}", g_installed ? "Ancaria's windows are ready" : "the game's windows stay");
    }

    void begin(IDirect3DDevice7* device)
    {
        g_on = false;
        g_silent.clear();
        std::fill(std::begin(g_painted), std::end(g_painted), false);
        if (Config::debug.uiTrace && UiState::mode() == UiState::Mode::Game)
        {
            safely("telling which windows are open", [] {
                tellWindows();
                traceWindows();
            });
        }
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!g_installed || !Config::ui.panels || g_broken || UiState::mode() != UiState::Mode::Game || !proxy || device != proxy)
        {
            close();
            return;
        }
        g_device = device;                      // figureAt() is asked without any of the game's windows, too
        // The pictures are read as a game begins, so that they are there when a window opens.
        g_ready = g_ready || Draw::ready();
        const bool stable = UiState::shown(W::horse);
        if (!stable)
        {
            g_stable = {};
            g_stableSince = 0;
        }
        const bool open = stable || UiState::shown(W::inventory) || UiState::shown(W::stats) || UiState::shown(W::merchant) || UiState::shown(W::chest) || UiState::shown(W::questbook) ||
            UiState::shown(W::blacksmith) || UiState::shown(W::master);
        if (!open || !g_ready || UiState::exclusive() != W::count || UiState::helpScreen())
        {
            close();
            return;
        }
        ++g_tick;
        listenToFonts();
        safely("looking at the game's windows", [] {
            g_on = sceneNow();
            if (g_on)
            {
                goOn(*Live::source().hero());
            }
        });
        g_on = g_on && !g_broken;
        if (!g_on)
        {
            close();
            return;
        }
        carryOn();
        g_open = true;
    }

    void end()
    {
        // Over all of it, and with none of it.
        const auto book = [] {
            if (Config::ui.panels && g_installed && g_ready && !g_broken && UiState::mode() == UiState::Mode::Game)
            {
                safely("marking the world map", [] { MapMarks::frame(); });
                safely("showing the book of beasts", [] { Codex::frame(); });
                safely("showing the hero's mount", [] { Steed::frame(); });
                safely("showing a stable", [] { Stall::frame(); });
                safely("arranging the interface", [] { Arrange::frame(); });
            }
        };
        struct Last
        {
            decltype(book)& show;
            ~Last() { show(); }
        } last{book};
        if (!g_on)
        {
            return;
        }
        paintOnce(Pass::Over);
        if (g_broken)
        {
            g_on = false;
            close();
            return;
        }
        static bool s_cards = false;
        if (g_fresh || s_cards != g_cards || !g_live)
        {
            g_fresh = false;
            s_cards = g_cards;
            std::scoped_lock lock(g_lock);
            zones(g_shared.zones, g_cards);
            g_shared.discs = g_discs;
            if (Config::debug.uiTrace)
            {
                tellSpots(g_shared.zones);
            }
        }
        {
            std::scoped_lock lock(g_lock);
            g_shared.left = g_scene.left;
            g_shared.words = g_scene.stable.words;
            g_shared.packTabs = g_scene.packTabs;
            g_shared.stallTabs = g_scene.stallTabs;
            g_shared.holding = g_holding;
            runesNow();
        }
        g_live = true;
        g_on = false;
        g_mute = Mute::None;
    }

    void before(const Owner& owner)
    {
        if (!g_on)
        {
            return;
        }
        g_mute = Mute::None;
        t_fake.on = false;
        if (owner.kind == Of::Popup || owner.kind == Of::MessageBox)
        {
            paintOnce(Pass::Over);
            g_mute = std::find(g_silent.begin(), g_silent.end(), owner.object) != g_silent.end() ? Mute::All : Mute::None;
            return;
        }
        if (owner.kind != Of::Window || !UiState::shown(owner.window()))
        {
            return;
        }
        Mute mute = Mute::None;
        switch (owner.window())
        {
        case W::merchant: mute = g_scene.above == Scene::Above::Merchant ? Mute::Cells : Mute::None; break;
        case W::chest: mute = g_scene.above == Scene::Above::Chest ? Mute::Cells : Mute::None; break;
        case W::blacksmith:
            mute = g_scene.above == Scene::Above::Smith ? Mute::Smith : Mute::None;
            g_drawing = {};
            if (mute == Mute::Smith)
            {
                safely("looking for what the smith does", [] { pointAtWork(); });
            }
            break;
        case W::master: mute = g_scene.above == Scene::Above::Master ? Mute::Master : Mute::None; g_drawing = {}; break;
        case W::inventory:
            mute = g_scene.left == Scene::Left::Backpack ? Mute::Cells : g_scene.left == Scene::Left::Arts ? Mute::Arts : g_scene.left == Scene::Left::Combos ? Mute::Combos : Mute::None;
            if (mute == Mute::Arts)
            {
                safely("looking for an art's disc", [] { pointAtDisc(); });
            }
            break;
        case W::taskbar: g_mute = g_scene.sheet ? Mute::Bar : Mute::None; return;
        case W::stats:
            mute = g_scene.sheet ? Mute::Sheet : Mute::None;
            g_hearing = true;
            g_spokenCount = 0;
            g_detail = -1;
            if (mute == Mute::Sheet)
            {
                safely("looking for an attribute's row", [] { pointAtRow(); });
            }
            break;
        case W::equipment: mute = g_scene.sheet ? Mute::Worn : Mute::None; break;
        case W::questbook:
            paintOnce(Pass::Over);
            if (g_scene.book != Scene::Book::None)
            {
                g_bookDrawn = true;
                g_binding = 0;
                g_mute = g_broken ? Mute::None : Mute::Book;        // our pages are drawn on its binding (dropped)
            }
            return;
        case W::horse:
            paintOnce(Pass::Over);
            if (g_broken)
            {
                return;
            }
            g_mute = g_scene.stable.there() ? Mute::Stable : g_tick - g_stableSince < kStableWaits ? Mute::All : Mute::Nothing;
            g_hearing = true;
            g_spokenCount = 0;
            if (g_scene.over == Spot::Horse)
            {
                const auto [from, to] = g_scene.stable.words[static_cast<size_t>(g_scene.overId)];
                t_fake = {true, (from + to) / 2, static_cast<int>(kStableWordsY) + 11};
            }
            return;
        case W::purchase: case W::escapeMenu: paintOnce(Pass::Over); return;
        default: return;
        }
        if (mute != Mute::None)
        {
            paintOnce(Pass::Under);
            g_mute = g_broken ? Mute::None : mute;
        }
        if (mute == Mute::Smith || mute == Mute::Master)
        {
            g_hearing = true;           // what he asks for it
            g_spokenCount = 0;
        }
    }

    void after(const Owner& owner)
    {
        if (owner.is(W::minimap) && Config::ui.panels && g_installed && g_ready && !g_broken && UiState::mode() == UiState::Mode::Game)
        {
            if (!g_painted[static_cast<size_t>(Pass::Under)])
            {
                Draw::frame();
            }
            safely("showing the small map", [] { SmallMap::frame(); });
            if (Config::ui.lasting)
            {
                safely("telling what lasts", [] { drawLasting(); });
            }
            safely("telling the quests", [] { Quests::frame(); });
            safely("telling how the fight goes", [] { EventBar::frame(); });
            safely("showing the book's disc", [] { Codex::mark(); });
            safely("showing the mount's disc", [] { Steed::mark(); });
        }
        if (std::exchange(g_hearing, false))
        {
            if (owner.is(W::stats))
            {
                safely("listening to the hero's sheet", [] { understand(); });
            }
            else if (owner.is(W::blacksmith) || owner.is(W::master))
            {
                safely("listening to what he asks for", [&] {
                    g_drawing.price = priceHeard(owner.is(W::master) && g_scene.stall == 1);
                    if (Config::debug.uiTrace)
                    {
                        tellTexts(owner.is(W::blacksmith) ? "the smith" : "the master");
                    }
                });
            }
            else if (owner.is(W::horse))
            {
                safely("reading the stable's window", [] {
                    hearStable();
                    if (Config::debug.uiTrace)
                    {
                        tellTexts("the stable");
                    }
                });
            }
        }
        if (g_mute == Mute::Book)
        {
            paintOnce(Pass::Book);
        }
        if (g_mute == Mute::Smith || g_mute == Mute::Master)
        {
            std::swap(g_drawn, g_drawing);
        }
        g_mute = Mute::None;
        t_fake.on = false;
        g_asking = g_working = -1;
    }

    void held(bool begins)
    {
        static Mute s_mute = Mute::None;
        if (!begins)
        {
            g_mute = s_mute;
            return;
        }
        if (g_on && !g_painted[static_cast<size_t>(Pass::Over)] && UiWindows::current().is(W::inventory) && cMouse::instance()->heldItem)
        {
            paintOnce(Pass::Over);
        }
        // The same call draws the cells: their lines and tints stay out all the same, only the marks for what he holds are seen.
        s_mute = g_mute;
        g_mute = g_mute == Mute::Cells ? Mute::Lines : Mute::None;
    }

    bool drawing()
    {
        return g_mute != Mute::None && !g_ours;
    }

    Ours::Ours()
    {
        ++g_ours;
    }

    Ours::~Ours()
    {
        --g_ours;
    }

    bool leavesThingOut()
    {
        return g_mute == Mute::All;
    }

    bool leavesOut(DWORD fvf, const void* verts, DWORD count, UINT stride, IDirectDrawSurface7* texture)
    {
        Box b;
        for (DWORD i = 0; i < count; ++i)
        {
            const auto* const p = reinterpret_cast<const float*>(static_cast<const uint8_t*>(verts) + i * stride);
            b.left = std::min(b.left, p[0]);
            b.right = std::max(b.right, p[0]);
            b.top = std::min(b.top, p[1]);
            b.bottom = std::max(b.bottom, p[1]);
        }
        if (g_speaking && texture)
        {
            g_speaking->left = std::min(g_speaking->left, b.left);
            g_speaking->right = std::max(g_speaking->right, b.right);
        }
        if (!dropped(fvf, verts, count, stride, texture, b))
        {
            return false;
        }
        // The window is as large as it was, for those who ask (Sacred Gear).
        UiWindows::noteDraw(b.left, b.top, b.right, b.bottom);
        return true;
    }

    void label(const void* popup, const void* text)
    {
        const Owner owner = UiWindows::current();
        if (!g_on || g_broken || owner.kind != Of::Window)
        {
            return;
        }
        if (Config::debug.uiTrace && (owner.is(W::blacksmith) || owner.is(W::master) || owner.is(W::horse) || (owner.is(W::inventory) && g_scene.left == Scene::Left::Combos)))
        {
            Live::noteLabel(UiState::name(owner.window()), text);
        }
        bool silent = false;
        switch (owner.window())
        {
        case W::inventory:
            silent = g_scene.left == Scene::Left::Arts || g_scene.left == Scene::Left::Combos || (g_scene.left == Scene::Left::Backpack && carded(Spot::Thing));
            if (g_scene.left == Scene::Left::Arts && text && g_asking >= 0 && static_cast<size_t>(g_asking) < g_discs.size())
            {
                safely("reading the label of an art", [&] {
                    const std::wstring_view all = lettersOf(text);
                    if (all.empty())
                    {
                        return;
                    }
                    Disc& disc = g_discs[static_cast<size_t>(g_asking)];
                    // Another label: the same art at another level, or the other one of the two that share the disc.
                    if (const size_t is = std::hash<std::wstring_view>()(all); !disc.named || is != disc.said)
                    {
                        disc.said = is;
                        disc.named = Live::artOf(all);
                        disc.art = disc.named ? pageArt(disc.named) : disc.art;
                        if (!disc.art && disc.asked == 6)
                        {
                            LOG("Panels: the art of the disc at {},{} isn't known by its label: {}", disc.x, disc.y, readable(all, 160));
                        }
                        g_fresh = true;
                    }
                    if (disc.named)
                    {
                        Live::hearArt(disc.named, all);
                    }
                });
            }
            break;
        case W::merchant: case W::chest: silent = g_scene.above != Scene::Above::None && carded(Spot::Thing); break;
        case W::blacksmith:
            if (g_scene.above == Scene::Above::Smith && text && g_working >= 0)
            {
                safely("reading what the smith does", [&] {
                    if (const std::wstring_view all = lettersOf(text); !all.empty())
                    {
                        Live::hearWork(g_working, g_armour, all);
                        g_workHeard[static_cast<size_t>(g_working)] = Live::source().work(g_working) != nullptr;
                    }
                });
            }
            silent = g_scene.above == Scene::Above::Smith && (t_fake.on || carded(Spot::Work) || carded(Spot::Bay) || carded(Spot::Make));
            break;
        case W::master: silent = g_scene.above == Scene::Above::Master && (carded(Spot::Bay) || carded(Spot::Make)); break;
        case W::equipment: silent = g_scene.sheet && carded(Spot::Worn); break;
        case W::stats: silent = g_scene.sheet; break;
        default: break;
        }
        if (silent)
        {
            g_silent.push_back(popup);
        }
    }

    bool pointing()
    {
        return t_fake.on;
    }

    int point(int at, bool vertical)
    {
        return !t_fake.on ? at : vertical ? t_fake.y : t_fake.x;
    }

    float lifted()
    {
        return g_lift ? static_cast<float>(kLift) : 0.0f;
    }

    bool event(const Owner& owner, cEvent* event, uint32_t& result)
    {
        cEventMouse* const mouse = cEventMouse::of(event);
        if (!mouse || t_sending)
        {
            return !t_sending && pageKey(owner, event, result);
        }
        const bool down = mouse->vtable == Sacred::Addr::cEventMouseDown_vtable;
        if (down && !g_patterned && buttonOf(mouse) == 0)
        {
            std::memcpy(g_pattern, mouse, sizeof(g_pattern));
            g_patterned = true;
        }
        const uint32_t bit = bitOf(mouse);
        if (!down && bit == 1)
        {
            g_artDown = false;
        }
        if (Arrange::button(bit, down, UiCanvas::toPhysicalX(mouse->x), UiCanvas::toPhysicalY(mouse->y)) ||
            Codex::button(bit, down, UiCanvas::toPhysicalX(mouse->x), UiCanvas::toPhysicalY(mouse->y)) ||
            Steed::button(bit, down, UiCanvas::toPhysicalX(mouse->x), UiCanvas::toPhysicalY(mouse->y)) ||
            Stall::button(bit, down, UiCanvas::toPhysicalX(mouse->x), UiCanvas::toPhysicalY(mouse->y)))
        {
            result = 1;
            return true;
        }
        // The words of the stable's window stand on plates a little larger than what the game takes for them.
        if (g_live && !g_broken && owner.kind == Of::Window && owner.is(W::horse) && !UiState::messageBox() && !UiState::escapeMenu())
        {
            std::pair<int, int> word;
            {
                std::scoped_lock lock(g_lock);
                const Zone* const found = zoneAt(UiCanvas::toPhysicalX(mouse->x), UiCanvas::toPhysicalY(mouse->y));
                word = found && found->spot == Spot::Horse ? g_shared.words[static_cast<size_t>(found->id)] : std::pair{0, 0};
            }
            if (word.second)
            {
                uint32_t said = 0;
                send(W::horse, mouse, (word.first + word.second) / 2, static_cast<int>(kStableWordsY) + 11, said);
                result = 1;
                return true;
            }
        }
        if (!g_live || g_broken || owner.kind != Of::Window || UiState::messageBox() || UiState::escapeMenu() || UiState::shown(W::purchase) || UiState::shown(W::horse) ||
            UiState::exclusive() != W::count)
        {
            g_mine &= down ? ~bit : ~0u;
            return false;
        }

        const int x = UiCanvas::toPhysicalX(mouse->x), y = UiCanvas::toPhysicalY(mouse->y);
        Zone zone;
        Scene::Left left;
        Disc disc = {};
        Scene::TabAt tab = {};
        bool holding;
        {
            std::scoped_lock lock(g_lock);
            if (const Zone* const found = zoneAt(x, y))
            {
                zone = *found;
            }
            left = g_shared.left;
            holding = g_shared.holding;
            if (const std::vector<Scene::TabAt>& tabs = zone.top > 600.0f ? g_shared.packTabs : g_shared.stallTabs; zone.spot == Spot::Tab && static_cast<size_t>(zone.id) < tabs.size())
            {
                tab = tabs[static_cast<size_t>(zone.id)];
            }
            const auto place = std::find_if(g_shared.discs.begin(), g_shared.discs.end(), [&](const Disc& d) { return d.art && d.art == zone.id; });
            if (zone.spot == Spot::Art && place != g_shared.discs.end())
            {
                disc = *place;
            }
        }
        // A click on the gold drops a tenth of it, or all when there is less than a thousand: the game's own row of it does that.
        if (zone.spot == Spot::Gold && bit == 1)
        {
            uint32_t said = 0;
            send(W::stats, mouse, kGoldX, kGoldY, said);
            result = 1;
            return true;
        }
        // What he wears stands higher in the short sheet, over the lowest rows of the window the game has there. That one is asked first, and a click on its row of the
        // gold drops of it: the click goes on to the window of what he wears.
        if (owner.is(W::stats))
        {
            const bool past = down ? zone.spot == Spot::Worn : (g_passed & bit) != 0;
            g_passed = down && past ? g_passed | bit : g_passed & ~bit;
            if (past)
            {
                g_mine &= ~bit;
                result = 0;
                return true;
            }
        }

        const bool inBook = zone.pass == static_cast<uint8_t>(Pass::Book);
        const bool arts = left == Scene::Left::Arts && !inBook;

        // The page of the arts: he takes one, or lets one go. The game has it elsewhere on the same page.
        if (arts && (zone.spot == Spot::Art || (zone.spot == Spot::Wall && zone.id == kShut && holding && zone.top == 700.0f)))
        {
            if (!owner.is(W::inventory))
            {
                return false;
            }
            result = 1;
            if (zone.spot == Spot::Art && !disc.art)
            {
                return true;            // its place isn't known (yet)
            }
            uint32_t said = 0;
            if (down && bit == 1)
            {
                g_artDown = true;
                ++g_artClicks;
            }
            zone.spot == Spot::Art ? send(W::inventory, mouse, disc.x + 32, disc.y + 32, said) : send(W::inventory, mouse, 600, 620, said);
            return true;
        }

        // Ctrl and a click where the master exchanges runes: the rune goes from the backpack to the first of his places that is free.
        if (down && bit == 1 && zone.spot == Spot::Thing && !holding && (Focus::keyDown(VK_CONTROL) || Inject::held(VK_CONTROL)))
        {
            std::scoped_lock lock(g_lock);
            const auto rune = std::find_if(g_shared.runes.begin(), g_shared.runes.end(), [&](const Shared::Rune& r) { return r.id == zone.id; });
            if (rune != g_shared.runes.end() && g_shared.bayX >= 0)
            {
                g_shared.toX = g_shared.bayX;
                g_shared.toY = g_shared.bayY;
                g_shared.carries = std::max<DWORD>(GetTickCount(), 1);
                click(W::inventory, rune->x, rune->y);
                g_mine |= bit;
                g_downOn = zone;
                result = 1;
                return true;
            }
        }

        // The tabs too: their plates are higher than the game's buttons.
        if (tab.w > 0.0f && (down || !(g_mine & bit)))
        {
            if (!owner.is(zone.top > 600.0f ? W::inventory : UiState::shown(W::merchant) ? W::merchant : W::master))
            {
                return false;
            }
            uint32_t said = 0;
            send(owner.window(), mouse, static_cast<int>((tab.x + tab.w * 0.5f) / kUnit), static_cast<int>(tab.y / kUnit) + 9, said);
            result = 1;
            return true;
        }

        if (!down)
        {
            if (!(g_mine & bit))
            {
                return false;
            }
            g_mine &= ~bit;
            result = 1;
            if (bit != 1 || zone.spot != g_downOn.spot || zone.id != g_downOn.id || zone.pass != g_downOn.pass)
            {
                return true;
            }
            std::scoped_lock lock(g_lock);
            switch (zone.spot)
            {
            case Spot::Sort: click(W::inventory, 15, 659); break;
            case Spot::AttributePoint: g_shared.task = {Ask::Attribute, zone.id}; break;
            case Spot::SkillPoint: g_shared.task = {Ask::Skill, zone.id}; break;
            case Spot::NewSkill: g_shared.task = {Ask::NewSkill, zone.id}; break;
            case Spot::PickPoint: g_shared.task = {Ask::Pick, zone.id}; break;
            case Spot::PickBack: g_shared.task = {Ask::PickBack, 0}; break;
            case Spot::BookSkill: g_shared.bookSkill = zone.id; g_shared.task = {Ask::Book, zone.id, Scene::Book::Skills}; break;
            case Spot::BookArt: g_shared.bookArt = pageArt(zone.id); g_shared.task = {Ask::Book, zone.id, Scene::Book::Arts}; break;
            default: break;
            }
            return true;
        }

        if (zone.spot != Spot::Search)
        {
            g_typing = false;
        }
        switch (zone.spot)
        {
        case Spot::None: case Spot::Tab: case Spot::Thing: case Spot::Worn: case Spot::BookMark: case Spot::Bay: case Spot::Work: case Spot::Make: case Spot::Combo: case Spot::Horse:
            return false;               // the game has them in the same place
        case Spot::Wall:
            if (zone.id != kShut)
            {
                return false;
            }
            break;
        case Spot::Art:
            if (!inBook)
            {
                return false;           // on the page of the combos
            }
            break;
        default: break;
        }
        g_mine |= bit;
        g_downOn = zone;
        result = 1;
        if (bit != 1)
        {
            return true;
        }
        std::scoped_lock lock(g_lock);
        if (zone.spot == Spot::Filter)
        {
            g_shared.filter = g_shared.filter == static_cast<Sort>(zone.id) ? Sort::All : static_cast<Sort>(zone.id);
        }
        else if (zone.spot == Spot::Search)
        {
            g_typing = true;
        }
        else if (zone.spot == Spot::Side)
        {
            SharedChest::choose(zone.id != 0);
        }
        else if (zone.spot == Spot::BookNext)
        {
            g_shared.bookStep += 1;
        }
        else if (inBook && zone.spot == Spot::Skill)
        {
            g_shared.bookSkill = zone.id;
        }
        else if (inBook && zone.spot == Spot::Art)
        {
            g_shared.bookArt = zone.id;
        }
        return true;
    }

    std::vector<Stop> stops()
    {
        std::vector<Stop> out;
        for (const std::array<float, 4>& s : Arrange::stops())
        {
            out.push_back({s[0], s[1], s[2], s[3]});
        }
        if (Arrange::open())
        {
            return out;
        }
        for (const std::array<float, 4>& s : Codex::stops())
        {
            out.push_back({s[0], s[1], s[2], s[3]});
        }
        if (Codex::open())
        {
            return out;
        }
        for (const std::array<float, 4>& s : Steed::stops())
        {
            out.push_back({s[0], s[1], s[2], s[3]});
        }
        if (Steed::open())
        {
            return out;
        }
        for (const std::array<float, 4>& s : Stall::stops())
        {
            out.push_back({s[0], s[1], s[2], s[3]});
        }
        if (!g_live)
        {
            return out;
        }
        std::scoped_lock lock(g_lock);
        for (const Zone& z : g_shared.zones)
        {
            // Not what only tells something, nor what lies below something else.
            const bool stop = z.spot != Spot::None && z.spot != Spot::Wall && z.spot != Spot::Card && z.spot != Spot::Search && z.spot != Spot::Detail && z.spot != Spot::Attribute;
            const Zone* const top = stop ? zoneAt(static_cast<int>(z.x + 0.5f * z.w), static_cast<int>(z.y + 0.5f * z.h)) : nullptr;
            if (top && (top == &z || (z.spot == Spot::Skill && top->spot == Spot::SkillPoint)))
            {
                out.push_back({z.x, z.y, z.x + z.w, z.y + z.h});
            }
        }
        return out;
    }

    bool packTab(int page, float& x, float& y)
    {
        if (!g_live)
        {
            return false;
        }
        std::scoped_lock lock(g_lock);
        const auto at = std::find_if(g_shared.zones.begin(), g_shared.zones.end(), [&](const Zone& z) { return z.spot == Spot::Tab && z.id == page && z.top > 600.0f; });
        if (at == g_shared.zones.end())
        {
            return false;
        }
        x = at->x + 0.5f * at->w;
        y = at->y + 0.5f * at->h;
        return true;
    }

    InBook bookEntry(int step, float& x, float& y)
    {
        std::scoped_lock lock(g_lock);
        std::vector<const Zone*> all;
        bool ours = false;
        for (const Zone& z : g_shared.zones)
        {
            ours = ours || z.spot == Spot::BookMark;
            if (z.pass == static_cast<uint8_t>(Pass::Book) && (z.spot == Spot::Skill || z.spot == Spot::Art))
            {
                all.push_back(&z);
            }
        }
        if (!ours || !g_live)
        {
            return InBook::NotOurs;
        }
        // As one reads: row by row, in the arts' from left to right.
        std::sort(all.begin(), all.end(), [](const Zone* a, const Zone* b) { return std::abs(a->y - b->y) > 0.4f * a->h ? a->y < b->y : a->x < b->x; });
        const auto open = std::find_if(all.begin(), all.end(), [&](const Zone* z) { return z->spot == Spot::Art ? pageArt(z->id) == g_shared.bookArt : z->id == g_shared.bookSkill; });
        const int to = (open == all.end() ? 0 : static_cast<int>(open - all.begin())) + step;     // none chosen yet: the book is open at the first
        if (to < 0 || to >= static_cast<int>(all.size()))
        {
            return InBook::Nothing;
        }
        x = all[to]->x + 0.5f * all[to]->w;
        y = all[to]->y + 0.5f * all[to]->h;
        return InBook::There;
    }

    namespace
    {
        InBook inBook(Spot spot, bool open, float& x, float& y)
        {
            std::scoped_lock lock(g_lock);
            InBook found = InBook::NotOurs;
            const auto skill = [](const Zone& z) { return z.pass == static_cast<uint8_t>(Pass::Book) && z.spot == Spot::Skill; };
            const auto first = std::ranges::find_if(g_shared.zones, skill);
            const bool chosen = std::ranges::any_of(g_shared.zones, [&](const Zone& z) { return skill(z) && z.id == g_shared.bookSkill; });
            const int at = chosen || first == g_shared.zones.end() ? g_shared.bookSkill : first->id;      // the skill the book is open at
            for (const Zone& z : g_shared.zones)
            {
                if (z.pass == static_cast<uint8_t>(Pass::Book) && z.spot == spot && (!open || z.id == at))
                {
                    x = z.x + 0.5f * z.w;
                    y = z.y + 0.5f * z.h;
                    return InBook::There;
                }
                found = z.spot == Spot::BookMark ? InBook::Nothing : found;
            }
            return g_live ? found : InBook::NotOurs;
        }
    }

    InBook bookLeaf(float& x, float& y) { return inBook(Spot::BookNext, false, x, y); }
    InBook bookPlus(float& x, float& y) { return inBook(Spot::SkillPoint, true, x, y); }

    bool windowAt(int x, int y)
    {
        if (Stall::covers(x, y))
        {
            return true;
        }
        std::scoped_lock lock(g_lock);
        return g_live && zoneAt(x, y) != nullptr;
    }

    bool covers(int x, int y)
    {
        if (Arrange::open() || Quests::covers(x, y) || SmallMap::covers(x, y) || Codex::covers(x, y) || Steed::covers(x, y) || Stall::covers(x, y))
        {
            return true;
        }
        if (!g_live)
        {
            return false;
        }
        std::scoped_lock lock(g_lock);
        return zoneAt(x, y) != nullptr;
    }

    bool blocks(const cEventMouse* mouse, bool down, int x, int y)
    {
        const uint32_t bit = bitOf(mouse);
        if (Arrange::button(bit, down, x, y) || Codex::button(bit, down, x, y) || Steed::button(bit, down, x, y) || Stall::button(bit, down, x, y) || SmallMap::button(bit, down, x, y))
        {
            return true;
        }
        if (down)
        {
            const bool ours = covers(x, y);
            Quests::click(x, y, bit == 1);
            g_blocked = ours ? g_blocked | bit : g_blocked & ~bit;
            return ours;
        }
        // It comes up where it went down: a walk that began in the world ends there too.
        const bool was = (g_blocked & bit) != 0;
        g_blocked &= ~bit;
        return was;
    }

    void figureAt(const Thing& thing, float x, float y, float w, float h)
    {
        if (!g_device)
        {
            return;
        }
        UiCanvas::FrameScope unconfined{{0.0f, 0.0f, false}};
        const UiCanvas::Placement p = UiCanvas::placement();
        Live::figure(g_device, thing, (x - p.originX) / p.scale, (y - p.originY) / p.scale, w / p.scale, h / p.scale);
    }

    bool typing(int key)
    {
        return g_typing || g_taken[key & 0xFF] || Steed::typing(key) || Arrange::typing(key);
    }

    bool message(UINT message, WPARAM wParam, LPARAM lParam)
    {
        // The last key that went down was ours: so are the characters Windows sends after it. The game acts on those, not on the keys.
        static bool s_ours = false;
        if (message == WM_CHAR || message == WM_DEADCHAR || message == WM_UNICHAR)
        {
            return g_typing || s_ours;
        }
        if (message == WM_KILLFOCUS)
        {
            s_ours = false;
            for (std::atomic<bool>& taken : g_taken)
            {
                taken = false;      // it comes up over another window
            }
            return false;
        }
        const size_t key = wParam & 0xFF;
        if (message == WM_KEYUP && g_taken[key])
        {
            g_taken[key] = false;
            return true;
        }
        if (message != WM_KEYDOWN)
        {
            return false;
        }
        s_ours = (key < VK_F1 || key > VK_F24) && (g_typing || g_taken[key]);
        if (!s_ours)
        {
            return false;
        }
        g_taken[key] = true;
        if (!g_typing)
        {
            return true;        // Esc, still held
        }
        constexpr size_t kMost = 24;
        std::scoped_lock lock(g_lock);
        std::wstring& search = g_shared.search;
        if (key == VK_ESCAPE || key == VK_RETURN)
        {
            if (key == VK_ESCAPE)
            {
                search.clear();
            }
            g_typing = false;
            return true;
        }
        if (key == VK_BACK)
        {
            if (!search.empty())
            {
                search.pop_back();
            }
            return true;
        }
        BYTE keys[256] = {};
        wchar_t written[8] = {};
        constexpr UINT kLeaveDeadKeys = 4;
        const int n = GetKeyboardState(keys) ? ToUnicode(static_cast<UINT>(key), (static_cast<UINT>(lParam) >> 16) & 0xFF, keys, written, 7, kLeaveDeadKeys) : 0;
        for (int i = 0; i < n && search.size() < kMost; ++i)
        {
            if (written[i] >= L' ' && written[i] != 0x7F)
            {
                search += written[i];
            }
        }
        return true;
    }
}
