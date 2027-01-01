// The player's own layout of the interface (arrange.h).
#include "ui/panels/arrange.h"
#include "controller/keys.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "engine/build.h"
#include "game/files.h"
#include "game/language.h"
#include "log.h"
#include "render/device_proxy.h"
#include "render/sounds.h"
#include "sacred/object.h"
#include "settings/config.h"
#include "settings/config/ui.h"
#include "ui/panels/brush.h"
#include "ui/panels/codex.h"
#include "ui/panels/panels.h"
#include "ui/panels/small_map.h"
#include "ui/panels/steed.h"
#include "ui/panels/steed_parts.h"
#include "ui/panels/words.h"
#include "ui/ui_anchor.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>

namespace Panels::Arrange
{
    namespace
    {
        using W = Sacred::cUI_Manager::Window;

        constexpr uint8_t kKey = 'K';
        constexpr uint32_t kOpens = 7107, kTurns = 7106;
        constexpr float kLeast = 0.6f, kMost = 1.6f, kStep = 0.05f;
        constexpr float kNear = 10.0f, kGap = 8.0f;             // lines: an edge draws another one from so near; what stays between two pieces side by side

        struct Kind
        {
            const wchar_t* key;     // [UI.Arrange]
            Word name;
            float ax, ay;           // the edge of the screen it holds on to if nobody touched it: 0, 0.5, 1
        };
        constexpr Kind kKinds[kPieces] = {
            {L"Bar", Word::ArrangeBar, 0.5f, 1.0f},
            {L"Portraits", Word::ArrangePortraits, 1.0f, 0.0f},
            {L"Map", Word::ArrangeMap, 1.0f, 0.0f},
            {L"Quests", Word::QuestHead, 0.0f, 0.0f},
            {L"Discs", Word::ArrangeDiscs, 0.0f, 0.0f},
            {L"Lasting", Word::ArrangeLasting, 1.0f, 0.0f},
            {L"Fight", Word::ArrangeFight, 0.5f, 0.0f},
            {L"Notes", Word::ArrangeNotes, 0.5f, 0.0f},
            {L"Backpack", Word::ArrangePack, 0.0f, 1.0f},
            {L"Shops", Word::ArrangeStall, 0.0f, 0.0f},
            {L"Sheet", Word::ArrangeSheet, 1.0f, 0.0f},
            {nullptr, Word::count, 0.5f, 0.5f},
        };
        const Kind& kindOf(Piece p) { return kKinds[static_cast<size_t>(p)]; }
        constexpr bool isWindow(Piece p) { return p >= Piece::Pack; }

        struct Box
        {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;       // in the screen's pixels
            bool holds(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
        };

        // What the player did with a piece.
        struct Own
        {
            bool set = false;                       // it stands somewhere else
            bool shown = true;
            float ax = 0.0f, ay = 0.0f;             // there: from which edge of the screen (0, 0.5, 1)
            float dx = 0.0f, dy = 0.0f;             // ... and how far, in lines of the interface
            float by = 1.0f;                        // its size; that of a window is the size of all
            bool none() const { return !set && shown && by == 1.0f; }
        };
        std::mutex g_lock;
        std::array<Own, kPieces> g_own;             // g_lock held; of the windows `by` stands at the backpack
        bool g_read = false;
        std::atomic<int> g_now{0};                  // one more whenever something changed

        // How far the bar goes to either side of its middle, in the game's layout: farther with every place for weapons and arts the hero wins (measureBar).
        constexpr float kBarMiddle = 512.0f, kBarLeast = 286.0f, kBarEnd = 28.0f;    // the half round with the potions and the buttons; what stands out beside the last place
        std::atomic<float> g_barHalf{kBarLeast};
        std::atomic<float> g_barMost{kMost};        // never larger than that, while a window is open which it would lie on (roomForBar)

        float wide() { return static_cast<float>(Resolution::width()); }
        float high() { return static_cast<float>(Resolution::height()); }

        // Never larger than fits: the backpack and what stands over it take the whole height of the screen.
        float mostOf(Piece p)
        {
            return isWindow(p) ? std::max(1.0f, std::min(wide() / 1024.0f, high() / 768.0f) / UiCanvas::gameScale()) : kMost;
        }

        const std::wstring& file() { return ConfigFile::path(); }

        // g_lock held.
        void read()
        {
            if (std::exchange(g_read, true))
            {
                return;
            }
            for (size_t i = 0; i < kPieces; ++i)
            {
                wchar_t text[96] = {};
                int ax = 0, ay = 0, dx = 0, dy = 0, by = 100, shown = 1, set = 0;
                if (!kKinds[i].key || !GetPrivateProfileStringW(L"UI.Arrange", kKinds[i].key, L"", text, static_cast<DWORD>(std::size(text)), file().c_str()) ||
                    swscanf_s(text, L"%d %d %d %d %d %d %d", &set, &ax, &ay, &dx, &dy, &by, &shown) != 7)
                {
                    continue;
                }
                Own& o = g_own[i];
                o.set = set != 0;
                o.ax = 0.5f * static_cast<float>(std::clamp(ax, 0, 2));
                o.ay = 0.5f * static_cast<float>(std::clamp(ay, 0, 2));
                o.dx = 0.1f * static_cast<float>(std::clamp(dx, -100000, 100000));
                o.dy = 0.1f * static_cast<float>(std::clamp(dy, -100000, 100000));
                o.by = 0.01f * static_cast<float>(std::clamp(by, 60, 160));
                o.shown = shown != 0 || isWindow(static_cast<Piece>(i));
            }
        }

        void write(Piece p)
        {
            Own o;
            {
                std::scoped_lock lock(g_lock);
                o = g_own[static_cast<size_t>(p)];
            }
            const auto whole = [](float v) { return static_cast<int>(std::lround(v)); };
            wchar_t text[96] = {};
            swprintf_s(text, L"%d %d %d %d %d %d %d", o.set ? 1 : 0, whole(2.0f * o.ax), whole(2.0f * o.ay), whole(10.0f * o.dx), whole(10.0f * o.dy), whole(100.0f * o.by),
                o.shown ? 1 : 0);
            if (kindOf(p).key)
            {
                WritePrivateProfileStringW(L"UI.Arrange", kindOf(p).key, o.none() ? nullptr : text, file().c_str());
            }
        }

        // A part of the game's layout of 1024 x 768, which [UI.Layout] holds against an edge of the screen.
        Box ofGame(const Config::Ui::Position& at, float x, float y, float w, float h)
        {
            const float k = UiCanvas::gameScale();
            const UiCanvas::Frame corner = UiCanvas::placed(0.0f, 0.0f), f = Config::ui.anchor ? UiCanvas::placed(at.x / 4096.0f, at.y / 4096.0f) : UiCanvas::Frame{};
            return {(f.x - corner.x + x) * k, (f.y - corner.y + y) * k, w * k, h * k};
        }

        struct Put
        {
            Box from;               // where it stands if nobody touched it
            float x = 0.0f, y = 0.0f, by = 1.0f, side = 0.0f;
            bool shown = true, own = false;
            Box box() const { return {x, y, from.w * by, from.h * by}; }
        };
        Put put(Piece p, float barMost = g_barMost);

        Box natural(Piece p)
        {
            const float k = line(), w = wide(), h = high();
            switch (p)
            {
            case Piece::Bar:
            {
                const float half = g_barHalf;
                return ofGame(Config::ui.taskbar, kBarMiddle - half, 648.0f, 2.0f * half, 120.0f);
            }
            case Piece::Portraits: return ofGame(Config::ui.minimap, 912.0f, 0.0f, 112.0f, 130.0f);
            case Piece::Map: return {w - 540.0f * k, 12.0f * k, 296.0f * k, 296.0f * k};
            case Piece::Quests: return {24.0f * k, 160.0f * k, 470.0f * k, 330.0f * k};
            case Piece::Discs: return {24.0f * k, 92.0f * k, 128.0f * k, 66.0f * k};
            case Piece::Lasting:
            {
                const float right = w - std::max(186.0f, SmallMap::leftEnd() + 10.0f) * k;       // beside the small map
                return {right - 350.0f * k, 90.0f * k, 350.0f * k, 92.0f * k};
            }
            case Piece::Fight: return {0.5f * w - 380.0f * k, 14.0f * k, 760.0f * k, 176.0f * k};       // the bar, and the news below it
            case Piece::Notes:
            {
                const Box lines = ofGame({2048, 2048}, 0.0f, 170.0f, 1024.0f, 64.0f);           // the game's own large ones: two of them, from there
                const float top = std::min(0.125f * h, lines.y);
                return {0.5f * w - 450.0f * h / 1440.0f, top, 900.0f * h / 1440.0f, std::max(0.125f * h + 84.0f * h / 1440.0f, lines.y + lines.h) - top};
            }
            case Piece::Pack: return ofGame(Config::ui.inventory, 0.0f, 340.0f, 656.0f, 428.0f);
            case Piece::Stall: return ofGame(Config::ui.shops, 0.0f, 0.0f, 656.0f, 354.0f);
            case Piece::Sheet: return ofGame(Config::ui.stats, 652.0f, 0.0f, 260.0f, 760.0f);
            default: return ofGame({2048, 2048}, 0.0f, 0.0f, 1024.0f, 768.0f);
            }
        }

        float within(float at, float size, float screen) { return size >= screen ? 0.5f * (screen - size) : std::clamp(at, 0.0f, screen - size); }

        Put put(Piece p, float barMost)
        {
            const Kind& kind = kindOf(p);
            Put out;
            out.from = natural(p);
            out.x = out.from.x;
            out.y = out.from.y;
            out.side = kind.ax;
            if (!wanted())
            {
                return out;
            }
            Own o;
            {
                std::scoped_lock lock(g_lock);
                read();
                o = g_own[static_cast<size_t>(p)];
                o.by = isWindow(p) ? g_own[static_cast<size_t>(Piece::Pack)].by : o.by;
            }
            if (o.none())
            {
                return out;
            }
            const float k = line();
            out.own = true;
            out.shown = o.shown;
            out.by = std::min(o.by, p == Piece::Bar ? barMost : mostOf(p));
            const auto at = [&](float from, float size, float screen, float a, float d) {
                const float edge = o.set ? a * screen + d * k : from + a * size, now = within(edge - a * size * out.by, size * out.by, screen);
                return from + std::round(now - from);       // whole pixels from where it was: the game's pictures are made for those
            };
            const float ax = o.set ? o.ax : kind.ax, ay = o.set ? o.ay : kind.ay;
            out.x = at(out.from.x, out.from.w, wide(), ax, o.dx);
            out.y = at(out.from.y, out.from.h, high(), ay, o.dy);
            out.side = ax;
            return out;
        }

        // Made larger the bar grows up into the windows, and the game draws it over them: over the corner of the backpack, the last rows of the hero's sheet and the
        // foot of the book (a player's report, 1/1/2027). While one of them is open the bar is as large as fits below it, and then as large as he wants it again. Not
        // if they would lie on each other even at the size the game has: then it is he who has put them so.
        float roomForBar()
        {
            struct Solid
            {
                W window;
                Piece piece;
                float x, y;                     // where the piece begins in the game's layout (natural)
                float left, top, right, bottom; // what of it is not to be covered
            };
            static constexpr Solid kSolids[] = {
                {W::inventory, Piece::Pack, 0.0f, 340.0f, 0.0f, 354.0f, 654.0f, 658.0f},
                {W::stats, Piece::Sheet, 652.0f, 0.0f, 652.0f, 0.0f, 917.0f, 680.0f},
                {W::questbook, Piece::Middle, 0.0f, 0.0f, 129.0f, 0.0f, 895.0f, 640.0f},
            };
            constexpr float kRound = 76.0f, kRoundTop = 659.0f, kPlacesTop = 692.0f, kFoot = 768.0f, kTop = 648.0f;     // the half round with the potions; the round places beside it
            const float wanted = put(Piece::Bar, kMost).by, unit = UiCanvas::gameScale(), half = g_barHalf;
            if (wanted <= 1.0f)
            {
                return kMost;
            }
            const auto free = [&](float by) {
                const Put bar = put(Piece::Bar, by);
                const float k = unit * bar.by, middle = bar.x + half * k;
                for (const Solid& s : kSolids)
                {
                    if (!UiState::shown(s.window))
                    {
                        continue;
                    }
                    const Put at = put(s.piece);
                    const float w = unit * at.by, left = at.x + (s.left - s.x) * w, top = at.y + (s.top - s.y) * w, right = at.x + (s.right - s.x) * w, bottom = at.y + (s.bottom - s.y) * w;
                    const auto meets = [&](float beside, float from) {
                        return middle - beside * k < right && middle + beside * k > left && bar.y + (from - kTop) * k < bottom && bar.y + (kFoot - kTop) * k > top;
                    };
                    if (meets(kRound, kRoundTop) || meets(half, kPlacesTop))
                    {
                        return false;
                    }
                }
                return true;
            };
            for (float by = wanted; by > 0.995f; by -= 0.01f)
            {
                if (free(by))
                {
                    return by;
                }
            }
            return free(1.0f) ? 1.0f : kMost;
        }

        // --- The page.

        enum : int { kNothing = -1, kPanel = -2, kDone = -3, kReset = -4, kAlways = -5, kWindows = -6 };       // from 0 on: a Piece

        struct Zone
        {
            Box box;
            int id;
        };
        std::vector<Zone> g_zones;                  // g_lock held: what the panel in the middle has, for the gamepad
        std::atomic<bool> g_open{false}, g_wish{false}, g_leave{false}, g_held{false};
        std::atomic<uint64_t> g_pressed{0}, g_right{0};     // where a button went down: 1 << 63 | x << 32 | y
        std::atomic<int> g_turned{0};
        std::atomic<uint32_t> g_down{0};                    // the buttons that went down on the page
        std::array<std::atomic<bool>, 256> g_taken{};

        struct
        {
            const void* hero = nullptr;
            bool windows = false;                   // the page of the windows
            int held = kNothing;                    // a piece, or the panel
            float gripX = 0.0f, gripY = 0.0f;       // where on it he holds it
            float panelX = -1.0f, panelY = -1.0f;   // the middle of the panel; less than 0: where there is room
            Box panel;
            float guideX = -1.0f, guideY = -1.0f;   // the lines a piece has just been drawn to
            std::array<bool, kPieces> changed{};
            std::vector<Zone> zones;                // the panel's buttons
            Recording drawn;
        } g;

        uint64_t packed(int x, int y) { return 1ull << 63 | static_cast<uint64_t>(static_cast<uint32_t>(x) & 0x7FFFFFFF) << 32 | static_cast<uint32_t>(y); }
        bool unpacked(uint64_t of, float& x, float& y)
        {
            x = static_cast<float>(static_cast<int>(of >> 32 & 0x7FFFFFFF)) + 0.5f;
            y = static_cast<float>(static_cast<int>(static_cast<uint32_t>(of))) + 0.5f;
            return of != 0;
        }

        const Sacred::cCreature* hero()
        {
            Sacred::cObjectManager* const objects = wanted() ? Sacred::cObjectManager::instance() : nullptr;
            return objects ? objects->hero() : nullptr;
        }

        // On the game's thread. What the player has moved stays where it is with its edge, or with its middle, and gets longer from there.
        void measureBar()
        {
            Sacred::cUI_Manager* const manager = Sacred::cUI_Manager::instance();
            Sacred::cUI_Taskbar2* const bar = manager && UiState::shown(W::taskbar) ? manager->taskbar() : nullptr;
            if (!bar)
            {
                return;
            }
            float half = kBarLeast;
            for (const auto& places : {std::to_array(bar->weaponSlots), std::to_array(bar->artSlots)})
            {
                for (Sacred::cUI_Control2* const place : places)
                {
                    if (place && place->visible())
                    {
                        const auto r = place->absoluteRect();
                        half = std::max({half, kBarMiddle - static_cast<float>(r.x) + kBarEnd, static_cast<float>(r.x + r.width) - kBarMiddle + kBarEnd});
                    }
                }
            }
            half = std::min(half, kBarMiddle);
            if (g_barHalf.exchange(half) != half)
            {
                LOG("Arrange: the bar is {} wide", 2.0f * half);
                ++g_now;
                UiAnchor::rearranged();
            }
        }

        std::vector<Piece> pieces()
        {
            std::vector<Piece> out;
            for (size_t i = 0; i < kPieces; ++i)
            {
                if (const Piece p = static_cast<Piece>(i); isWindow(p) == g.windows && p != Piece::Middle)
                {
                    out.push_back(p);
                }
            }
            return out;
        }

        bool anyWindow()
        {
            constexpr W kOurs[] = {W::inventory, W::stats, W::equipment, W::blacksmith, W::merchant, W::master, W::chest, W::cube, W::trade};
            return std::ranges::any_of(kOurs, [](W w) { return UiState::shown(w); });
        }
        bool isOpen(Piece p)
        {
            constexpr W kStalls[] = {W::blacksmith, W::merchant, W::master, W::chest, W::cube, W::trade};
            return p == Piece::Pack ? UiState::shown(W::inventory) : p == Piece::Sheet ? UiState::shown(W::stats) :
                p == Piece::Stall && std::ranges::any_of(kStalls, [](W w) { return UiState::shown(w); });
        }

        // The panel's button, the panel, the smallest piece there.
        int at(float x, float y)
        {
            for (const Zone& z : g.zones)
            {
                if (z.box.holds(x, y))
                {
                    return z.id;
                }
            }
            if (g.panel.holds(x, y))
            {
                return kPanel;
            }
            int found = kNothing;
            float least = 1e30f;
            for (const Piece p : pieces())
            {
                if (const Box b = put(p).box(); b.holds(x, y) && b.w * b.h < least)
                {
                    least = b.w * b.h;
                    found = static_cast<int>(p);
                }
            }
            return found;
        }

        void touched(Piece p)
        {
            g.changed[static_cast<size_t>(isWindow(p) ? Piece::Pack : p)] = true;
            g.changed[static_cast<size_t>(p)] = true;
            ++g_now;
        }

        // It goes there, and holds on to what is nearest of the screen.
        void stand(Piece p, float x, float y, float w, float h)
        {
            const float k = line();
            const auto hold = [&](float from, float size, float screen, float& a, float& d) {
                const float left = std::abs(from), middle = std::abs(from + 0.5f * size - 0.5f * screen), right = std::abs(screen - from - size);
                a = left <= middle && left <= right ? 0.0f : right <= middle ? 1.0f : 0.5f;
                d = (from + a * size - a * screen) / k;
            };
            {
                std::scoped_lock lock(g_lock);
                Own& o = g_own[static_cast<size_t>(p)];
                o.set = true;
                hold(x, w, wide(), o.ax, o.dx);
                hold(y, h, high(), o.ay, o.dy);
            }
            touched(p);
        }

        // To an edge or the middle of the screen, or to an edge of another piece, if one of its own is near. Returns where the line runs; less than 0: nowhere.
        float drawn(float& from, float size, float screen, const std::vector<std::pair<float, float>>& others)
        {
            const float k = line(), near_ = kNear * k, gap = kGap * k;
            float best = near_, move = 0.0f, guide = -1.0f;
            const auto to = [&](float own, float line_) {
                if (const float d = line_ - own; std::abs(d) < best)
                {
                    best = std::abs(d);
                    move = d;
                    guide = line_;
                }
            };
            to(from, 0.0f);
            to(from + size, screen);
            to(from + 0.5f * size, 0.5f * screen);
            for (const auto& [low, high_] : others)
            {
                to(from, low);
                to(from + size, high_);
                to(from, high_ + gap);
                to(from + size, low - gap);
            }
            from += move;
            return guide;
        }

        void drag(float x, float y)
        {
            if (g.held == kPanel)
            {
                g.panelX = std::clamp(x - g.gripX, 0.5f * g.panel.w, std::max(0.5f * g.panel.w, wide() - 0.5f * g.panel.w));
                g.panelY = std::clamp(y - g.gripY, 0.5f * g.panel.h, std::max(0.5f * g.panel.h, high() - 0.5f * g.panel.h));
                return;
            }
            const Piece p = static_cast<Piece>(g.held);
            const Box b = put(p).box();
            float toX = x - g.gripX, toY = y - g.gripY;
            std::vector<std::pair<float, float>> across, down;
            for (const Piece other : pieces())
            {
                if (const Put o = put(other); other != p && o.shown)
                {
                    across.emplace_back(o.box().x, o.box().x + o.box().w);
                    down.emplace_back(o.box().y, o.box().y + o.box().h);
                }
            }
            g.guideX = drawn(toX, b.w, wide(), across);
            g.guideY = drawn(toY, b.h, high(), down);
            toX = within(toX, b.w, wide());
            toY = within(toY, b.h, high());
            if (std::abs(toX - b.x) > 0.6f || std::abs(toY - b.y) > 0.6f)
            {
                stand(p, toX, toY, b.w, b.h);
            }
        }

        void resize(Piece p, int notches)
        {
            {
                std::scoped_lock lock(g_lock);
                Own& o = g_own[static_cast<size_t>(isWindow(p) ? Piece::Pack : p)];
                const float now = std::min(o.by, mostOf(p)), steps = std::round(now / kStep) + static_cast<float>(notches);
                o.by = std::clamp(steps * kStep, kLeast, mostOf(p));
            }
            touched(p);
        }

        void save()
        {
            for (size_t i = 0; i < kPieces; ++i)
            {
                if (std::exchange(g.changed[i], false))
                {
                    write(static_cast<Piece>(i));
                }
            }
        }

        void reset()
        {
            for (const Piece p : pieces())
            {
                {
                    std::scoped_lock lock(g_lock);
                    g_own[static_cast<size_t>(p)] = {};
                }
                touched(p);
            }
            save();
        }

        void openIt()
        {
            g.windows = anyWindow();
            g.held = kNothing;
            g.panelX = g.panelY = -1.0f;
            g_pressed = g_right = 0;
            g_turned = 0;
            g_down = 0;
            g_open = true;
            Codex::leave();
            Steed::leave();
            Sounds::play(kOpens, 1.0f, 0.6f);
            LOG("Arrange: open, the page of {}", g.windows ? "the windows" : "what is always there");
        }

        void close()
        {
            save();
            g_open = false;
            g.held = kNothing;
            g.drawn = {};
            std::scoped_lock lock(g_lock);
            g_zones.clear();
        }

        struct Drawer
        {
            float k = line();                       // pixels for a line
            float over = 0.0f, down = 0.0f;         // the pointer
            int on = kNothing;

            float lines(float pixels) const { return pixels / k; }

            void edge(const Box& b, Color color, float thick)
            {
                const float x = lines(b.x), y = lines(b.y), w = lines(b.w), h = lines(b.h);
                Draw::fill(x, y, w, thick, color);
                Draw::fill(x, y + h - thick, w, thick, color);
                Draw::fill(x, y + thick, thick, h - 2.0f * thick, color);
                Draw::fill(x + w - thick, y + thick, thick, h - 2.0f * thick, color);
            }

            void piece(Piece p)
            {
                const Put at = put(p);
                const Box b = at.box();
                const bool held = g.held == static_cast<int>(p), lit = held || (g.held == kNothing && on == static_cast<int>(p));
                const float x = lines(b.x), y = lines(b.y), w = lines(b.w), h = lines(b.h);
                if (g.windows && !isOpen(p))
                {
                    Draw::fill(x, y, w, h, lit ? 0xE6281B12 : 0xD81C130D);
                    Draw::frame(Frame::Silver, x, y, w, h);
                }
                else
                {
                    Draw::fill(x, y, w, h, !at.shown ? 0xB0080604 : lit ? 0x40D9B56A : 0x3A100C08);
                }
                Draw::layer();
                edge(b, held ? Ink::Yellow : lit ? 0xFFF0C890 : at.shown ? 0xC8B08C5C : 0x80806A50, lit ? 3.0f : 2.0f);

                const std::wstring name = Words::of(kindOf(p).name);
                const std::wstring more = !at.shown ? std::wstring(Words::of(Word::ArrangeHidden)) : std::to_wstring(std::lround(100.0f * at.by)) + L"%";
                const Style style = Parts::kPlain.in(lit ? Ink::White : at.shown ? Ink::Soft : Ink::Pale), aside = Parts::kLess.in(at.shown ? Ink::Amber : Ink::Pale);
                const float nameWide = Draw::wide(name, style), all = nameWide + 14.0f + Draw::wide(more, aside), plate = all + 28.0f, plateHigh = 38.0f;
                const bool inside = plate + 8.0f <= w && plateHigh + 16.0f <= h;
                float tx = std::clamp(x + 0.5f * (w - plate), 6.0f, std::max(6.0f, lines(wide()) - plate - 6.0f));
                float ty = inside ? y + 0.5f * (h - plateHigh) : y + h + 6.0f + plateHigh < lines(high()) ? y + h + 6.0f : y - plateHigh - 6.0f;
                Draw::fill(tx, ty, plate, plateHigh, 0xC8100C08);
                Draw::layer();
                Draw::text(name, tx + 14.0f, ty + 4.0f, style);
                Draw::text(more, tx + 14.0f + nameWide + 14.0f, ty + 6.0f, aside);
            }

            void button(std::wstring_view says, float x, float y, float w, int id, bool here = false)
            {
                Parts::button(says, x, y, w, on == id || here);
                if (here)
                {
                    Draw::fill(x + 6.0f, y + Parts::kButtonHigh - 5.0f, w - 12.0f, 2.5f, Ink::Amber);
                }
                const std::array<float, 4> b = Draw::onScreen(x, y, w, Parts::kButtonHigh);
                g.zones.push_back({{b[0], b[1], b[2], b[3]}, id});
            }

            void panel()
            {
                constexpr float kWide = 600.0f, kEdge = 34.0f, kHelp = 166.0f;
                constexpr Style kHead{40.0f, 48.0f, Ink::Head, Letters::Face::Fancy};
                const std::vector<std::wstring> help = Draw::wrap(Words::of(g.windows ? Word::ArrangeHelpWindows : Word::ArrangeHelp), Parts::kPlain, kWide - 2.0f * kEdge);
                const float below = kHelp + static_cast<float>(help.size()) * Parts::kPlain.line + 16.0f, tall = below + Parts::kButtonHigh + 30.0f;
                g.panel = {0.0f, 0.0f, kWide * k, tall * k};
                float x = g.panelX, y = g.panelY;
                if (x < 0.0f)
                {
                    // Between the backpack and the hero's sheet, if they leave so much room.
                    const Box pack = put(Piece::Pack).box(), sheet = put(Piece::Sheet).box();
                    const float from = pack.x + pack.w;
                    x = g.windows && sheet.x - from > g.panel.w ? 0.5f * (from + sheet.x) : 0.5f * wide();
                    y = 0.5f * high();
                }
                g.panel.x = std::floor(x - 0.5f * g.panel.w);
                g.panel.y = std::floor(y - 0.5f * g.panel.h);
                Draw::place(g.panel.x, g.panel.y, k);
                for (int i = 6; i > 0; --i)
                {
                    const float out = 7.0f * static_cast<float>(i);
                    Draw::fill(-out + 5.0f, -out + 10.0f, kWide + 2.0f * out, tall + 2.0f * out, 0x12000000);
                }
                Draw::leather(0.0f, 0.0f, kWide, tall);
                Draw::shade(0.0f, 0.0f, kWide, tall, 0x00000000, 0x00000000, 0x48000000, 0x48000000);
                Draw::layer();
                const std::wstring title = Words::of(Word::ArrangeTitle);
                Draw::textCenter(title, 0.0f, 18.0f, kWide, Draw::fit(title, kHead, kWide - 2.0f * kEdge));
                Draw::piece(Panels::Piece::BookFlourish, 0.5f * (kWide - 460.0f), 68.0f, 460.0f, 0.0f, 0xFFB08C5C);
                constexpr float kHalf = 0.5f * (kWide - 2.0f * kEdge - 14.0f);
                button(Words::of(Word::ArrangeAlways), kEdge, 104.0f, kHalf, kAlways, !g.windows);
                button(Words::of(Word::ArrangeWindows), kEdge + kHalf + 14.0f, 104.0f, kHalf, kWindows, g.windows);
                float ty = kHelp;
                for (const std::wstring& l : help)
                {
                    Draw::textCenter(l, kEdge, ty, kWide - 2.0f * kEdge, Parts::kPlain);
                    ty += Parts::kPlain.line;
                }
                button(Words::of(Word::ArrangeReset), kEdge, below, kHalf, kReset);
                button(Words::of(Word::ArrangeDone), kEdge + kHalf + 14.0f, below, kHalf, kDone);
                Draw::layer();
                Draw::frame(Frame::Silver, 0.0f, 0.0f, kWide, tall, true);
            }

            void all()
            {
                g.zones.clear();
                Draw::place(0.0f, 0.0f, k);
                Draw::fill(0.0f, 0.0f, lines(wide()), lines(high()), 0x58000000);
                if (g.guideX >= 0.0f)
                {
                    Draw::fill(std::min(lines(g.guideX), lines(wide()) - 2.0f), 0.0f, 2.0f, lines(high()), 0xB0F0E45A);
                }
                if (g.guideY >= 0.0f)
                {
                    Draw::fill(0.0f, std::min(lines(g.guideY), lines(high()) - 2.0f), lines(wide()), 2.0f, 0xB0F0E45A);
                }
                // The one he holds over all others.
                for (const Piece p : pieces())
                {
                    if (g.held != static_cast<int>(p))
                    {
                        Draw::layer();
                        piece(p);
                    }
                }
                Draw::layer();
                panel();
                if (g.held >= 0)
                {
                    Draw::place(0.0f, 0.0f, k);
                    Draw::layer();
                    piece(static_cast<Piece>(g.held));
                }
            }
        };

        void clicked(int id)
        {
            if (id == kDone)
            {
                g_leave = true;
            }
            else if (id == kReset)
            {
                reset();
                Sounds::play(kTurns, 0.9f, 0.7f);
            }
            else if (id == kAlways || id == kWindows)
            {
                g.windows = id == kWindows;
                g.panelX = g.panelY = -1.0f;
                Sounds::play(kTurns, 1.05f, 0.6f);
            }
        }
    }

    bool wanted()
    {
        return Config::ui.panels && UiCanvas::enabled() && !Sacred::reBorn() && GameFiles::adds(Config::ui.arrange);
    }

    float line() { return UiCanvas::gameScale() / 1.875f; }

    float barHalf() { return g_barHalf; }

    int changes() { return g_now; }

    Place of(Piece piece)
    {
        const Put p = put(piece);
        return {p.x - p.from.x * p.by, p.y - p.from.y * p.by, p.by, p.from.x, p.from.w, p.side, p.shown, p.own};
    }

    UiCanvas::Frame of(Piece piece, const UiCanvas::Frame& frame)
    {
        const Put p = put(piece);
        if (!p.own)
        {
            return frame;
        }
        // The canvas' corner on the screen, and that of the frame.
        const float k = UiCanvas::gameScale();
        const UiCanvas::Frame corner = UiCanvas::placed(0.0f, 0.0f);
        const float left = -corner.x * k, top = -corner.y * k, x = left + frame.x * k, y = top + frame.y * k;
        UiCanvas::Frame out = frame;
        out.x = (p.x + (x - p.from.x) * p.by - left) / k;
        out.y = (p.y + (y - p.from.y) * p.by - top) / k;
        out.scale = frame.scale * p.by;
        if (!p.shown)
        {
            out.y += 4.0f * 768.0f;         // below all there is to see; not cut to its own layout, of which nothing would be left
            out.confine = false;
        }
        return out;
    }

    void frame()
    {
        const Sacred::cCreature* const who = hero();
        const bool may = who && DeviceProxy::instance() && UiState::exclusive() == W::count && !UiState::messageBox() && !UiState::escapeMenu() && !UiState::shown(W::overviewMap);
        const bool leave = g_leave.exchange(false), wish = g_wish.exchange(false);
        if (who != std::exchange(g.hero, who) && g_open)
        {
            close();
        }
        if (who)
        {
            measureBar();
        }
        if (const float most = who && !g_open && wanted() ? roomForBar() : kMost; most != g_barMost.exchange(most))
        {
            ++g_now;
            UiAnchor::rearranged();         // the button for a new level belongs to the bar and stands beside the portrait
        }
        if (!g_open)
        {
            if (!may || !wish)
            {
                return;
            }
            openIt();
        }
        else if (!may || leave || wish)
        {
            close();
            Sounds::play(kTurns, 0.95f, 0.6f);
            return;
        }
        Words::use(Language::ofOurs(Language::ofTheWords()));

        float x = 0.0f, y = 0.0f, px = 0.0f, py = 0.0f;
        UiCanvas::cursor(x, y);
        g.guideX = g.guideY = -1.0f;
        if (unpacked(g_pressed.exchange(0), px, py))
        {
            const int id = at(px, py);
            if (id >= 0)
            {
                const Box b = put(static_cast<Piece>(id)).box();
                g.held = id;
                g.gripX = px - b.x;
                g.gripY = py - b.y;
            }
            else if (id == kPanel)
            {
                g.held = id;
                g.gripX = px - g.panel.x - 0.5f * g.panel.w;
                g.gripY = py - g.panel.y - 0.5f * g.panel.h;
            }
            else
            {
                clicked(id);
            }
        }
        if (g.held != kNothing)
        {
            drag(x, y);
            if (!g_held)
            {
                g.held = kNothing;
                save();
            }
        }
        const int on = at(x, y), turned = g_turned.exchange(0);
        if (turned && on >= 0)
        {
            resize(static_cast<Piece>(on), turned);
            save();
        }
        if (unpacked(g_right.exchange(0), px, py))
        {
            if (const int id = at(px, py); id >= 0 && !isWindow(static_cast<Piece>(id)) && g.held == kNothing)
            {
                {
                    std::scoped_lock lock(g_lock);
                    Own& o = g_own[static_cast<size_t>(id)];
                    o.shown = !o.shown;
                    LOG("Arrange: piece {} is {}", id, o.shown ? "there" : "put away");
                }
                touched(static_cast<Piece>(id));
                save();
                Sounds::play(kTurns, 1.1f, 0.5f);
            }
        }

        static int s_told = 0;
        if (const int now = g_now; std::exchange(s_told, now) != now)
        {
            UiAnchor::rearranged();
        }

        DeviceProxy* const proxy = DeviceProxy::instance();
        static float s_x = 0.0f, s_y = 0.0f;
        s_x = x;
        s_y = y;
        proxy->syncBatch();
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) {
            Drawer d;
            d.on = at(s_x, s_y);
            Draw::start(g.drawn);
            d.all();
            Draw::finish();
            Draw::play(g.drawn, target);
        });
        std::scoped_lock lock(g_lock);
        g_zones = g.zones;
    }

    bool open() { return g_open; }

    bool button(uint32_t bit, bool down, int x, int y)
    {
        if (!down)
        {
            if (bit == 1)
            {
                g_held = false;
            }
            return (g_down.fetch_and(~bit) & bit) != 0;     // it comes up where it went down
        }
        if (!g_open)
        {
            g_down &= ~bit;
            return false;
        }
        if (g_down.fetch_or(bit) & bit)
        {
            return true;        // the game tells it more than once, its windows and then the world
        }
        if (bit == 1)
        {
            g_held = true;
            g_pressed = packed(x, y);
        }
        else if (bit == 4)       // the right one
        {
            g_right = packed(x, y);
        }
        return true;
    }

    bool wheel(int delta)
    {
        if (!g_open)
        {
            return false;
        }
        g_turned += delta > 0 ? 1 : -1;
        return true;
    }

    std::vector<std::array<float, 4>> stops()
    {
        std::vector<std::array<float, 4>> out;
        if (!g_open)
        {
            return out;
        }
        std::scoped_lock lock(g_lock);
        for (const Zone& z : g_zones)
        {
            out.push_back({z.box.x, z.box.y, z.box.x + z.box.w, z.box.y + z.box.h});
        }
        return out;
    }

    bool typing(int key) { return g_open || g_taken[key & 0xFF]; }

    bool message(unsigned message, uintptr_t wParam, intptr_t lParam)
    {
        // The last key that went down was ours: so are the characters Windows sends after it.
        static bool s_ours = false;
        if (message == WM_CHAR || message == WM_DEADCHAR || message == WM_UNICHAR)
        {
            return s_ours;
        }
        if (message == WM_KILLFOCUS)
        {
            s_ours = false;
            g_held = false;
            for (std::atomic<bool>& taken : g_taken)
            {
                taken = false;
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
        s_ours = false;
        const bool again = (lParam & 1 << 30) != 0;
        if (g_open && (key < VK_F1 || key > VK_F24))
        {
            g_leave = g_leave || (!again && (key == VK_ESCAPE || key == VK_RETURN || key == kKey));
            s_ours = g_taken[key] = true;
            return true;
        }
        // K, a key the game has nothing for, or the one the player has in its place (controller/keys.h).
        if (key == kKey && wanted() && UiState::mode() == UiState::Mode::Game && !UiState::typing() && !Panels::typing() && !(GetKeyState(VK_CONTROL) & 0x8000))
        {
            g_wish = g_wish || !again;
            s_ours = g_taken[key] = true;
            return true;
        }
        return false;
    }
}
