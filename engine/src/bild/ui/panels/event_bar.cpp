// The bar of an event (event_bar.h).
#include "ui/panels/event_bar.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/arena.h"
#include "game/happenings.h"
#include "game/invasions.h"
#include "game/language.h"
#include "render/device_proxy.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <utility>

namespace Panels::EventBar
{
    namespace
    {
        // In lines of a screen of 1440.
        constexpr float kWide = 660.0f, kTop = 14.0f, kHigh = 86.0f, kSoft = 90.0f;
        constexpr float kBar = 372.0f, kThick = 15.0f, kBarTop = 57.0f, kApart = 18.0f;
        constexpr Style kTitleStyle{31.0f, 38.0f, Ink::Head, Letters::Face::Fancy}, kNumbers{28.0f, 33.0f, Ink::White};
        constexpr DWORD kGlows = 420;           // milliseconds
        // The news: where they begin, below the bar's place; the room their letters have; how they come, stay and go.
        constexpr float kNewsTop = kTop + kHigh + 5.0f, kNewsRoom = 720.0f, kNewsSoft = 110.0f;
        constexpr Style kNews{37.0f, 42.0f, Ink::Head, Letters::Face::Fancy}, kAside{24.0f, 29.0f, Ink::White};
        constexpr float kComes = 0.25f, kStays = 6.5f, kGoes = 0.7f;

        std::wstring clockOf(int seconds)
        {
            const int s = std::max(seconds, 0), rest = s % 60;
            return std::to_wstring(s / 60) + (rest < 10 ? L":0" : L":") + std::to_wstring(rest);
        }

        Color mix(Color a, Color b, float t)
        {
            Color out = 0;
            for (int shift = 0; shift < 32; shift += 8)
            {
                const float from = static_cast<float>(a >> shift & 0xFF), to = static_cast<float>(b >> shift & 0xFF);
                out |= static_cast<Color>(std::lround(from + (to - from) * t)) << shift;
            }
            return out;
        }

        void lay(const Shown& what, Recording& to)
        {
            Draw::start(to);
            Draw::place(what.x, what.y, what.scale);
            const float x = 0.5f * (what.wide - kWide), middle = 0.5f * what.wide;
            constexpr Color kDark = 0x9C100C08, kNone = 0x00100C08;
            Draw::fill(x + kSoft, kTop, kWide - 2.0f * kSoft, kHigh, kDark);
            Draw::shade(x, kTop, kSoft, kHigh, kNone, kDark, kDark, kNone);
            Draw::shade(x + kWide - kSoft, kTop, kSoft, kHigh, kDark, kNone, kNone, kDark);
            for (const float y : {kTop, kTop + kHigh - 1.5f})
            {
                Draw::shade(x + 30.0f, y, 0.5f * kWide - 30.0f, 1.5f, 0x008A6B43, 0xB08A6B43, 0xB08A6B43, 0x008A6B43);
                Draw::shade(middle, y, 0.5f * kWide - 30.0f, 1.5f, 0xB08A6B43, 0x008A6B43, 0x008A6B43, 0xB08A6B43);
            }

            const float left = middle - 0.5f * kBar, top = kTop + kBarTop - 7.0f, glow = static_cast<float>(what.glow) / 100.0f;
            Draw::fill(left - 3.0f, top - 3.0f, kBar + 6.0f, kThick + 6.0f, 0xFF17100B);
            Draw::fill(left - 2.0f, top - 2.0f, kBar + 4.0f, kThick + 4.0f, 0xFF8A6B43);
            Draw::fill(left, top, kBar, kThick, 0xFF1C1410);
            const float full = std::clamp(static_cast<float>(what.full) / 1000.0f, 0.0f, 1.0f) * kBar;
            if (full > 0.5f)
            {
                const Color high = mix(0xFFD9573A, 0xFFFFD98A, glow), low = mix(0xFF7E1D14, 0xFFC8742E, glow);
                Draw::shade(left, top, full, kThick, high, high, low, low);
                Draw::fill(left, top + 1.0f, full, 2.0f, 0x38FFFFFF);
                if (full < kBar - 1.0f)
                {
                    Draw::fill(left + full - 1.5f, top, 1.5f, kThick, 0xB0FFE2A8);
                }
            }

            Draw::layer();
            Draw::textCenter(what.title, x + 40.0f, kTop + 5.0f, kWide - 80.0f, Draw::fit(what.title, kTitleStyle, kWide - 80.0f));
            const float row = top + 0.5f * kThick - 0.5f * kNumbers.line - 1.0f, room = 0.5f * (kWide - kBar) - kApart;
            Draw::textRight(std::to_wstring(what.done) + L" / " + std::to_wstring(what.goal), x, row, room, kNumbers.in(glow > 0.3f ? Ink::Yellow : Ink::White));
            Draw::text(clockOf(what.seconds), left + kBar + kApart, row, kNumbers.in(what.seconds < 60 ? Ink::Red : Ink::White));
            Draw::finish();
        }

        struct
        {
            Shown shown;
            Recording drawn;
            float full = 0.0f;
            int done = -1;
            DWORD at = 0, glows = 0;
        } g;

        struct News
        {
            std::wstring line, aside;
        };
        std::mutex g_newsLock;
        std::deque<News> g_news;                // g_newsLock held; the first is the one to be seen
        std::atomic<DWORD> g_seen{0};           // when the bar was last asked for: 0, never
        struct
        {
            float age = 0.0f;                   // of the first one, seconds
            DWORD at = 0;
            Recording drawn;
        } g_told;

        Color pale(Color color, float t) { return (color & 0x00FFFFFFu) | static_cast<Color>(std::lround(static_cast<float>(color >> 24) * std::clamp(t, 0.0f, 1.0f))) << 24; }

        void lay(const News& news, float t, const Arrange::Place& at, Recording& to)
        {
            const float scale = Arrange::line() * at.by, middle = 0.5f * static_cast<float>(Resolution::width()) / Arrange::line();
            Draw::start(to);
            Draw::place(at.x, at.y, scale);
            const Style line = Draw::fit(news.line, kNews, kNewsRoom), aside = Draw::fit(news.aside, kAside, kNewsRoom);
            const float w = std::max(Draw::wide(news.line, line), Draw::wide(news.aside, aside)), h = 8.0f + line.line + (news.aside.empty() ? 0.0f : aside.line), x = middle - 0.5f * w;
            const Color dark = pale(0xA8100C08, t), none = dark & 0x00FFFFFFu;
            Draw::fill(x, kNewsTop, w, h, dark);
            Draw::shade(x - kNewsSoft, kNewsTop, kNewsSoft, h, none, dark, dark, none);
            Draw::shade(x + w, kNewsTop, kNewsSoft, h, dark, none, none, dark);
            Draw::layer();
            Draw::textCenter(news.line, middle - 0.5f * kNewsRoom, kNewsTop + 2.0f, kNewsRoom, line.in(pale(line.color, t)));
            Draw::textCenter(news.aside, middle - 0.5f * kNewsRoom, kNewsTop + 3.0f + line.line, kNewsRoom, aside.in(pale(aside.color, t)));
            Draw::finish();
        }

        // The map, the character, a question of the game's lie over the world these are about: meanwhile their clock stands still.
        void tellNews(const Arrange::Place& mine)
        {
            News now;
            {
                std::scoped_lock lock(g_newsLock);
                if (g_news.empty())
                {
                    g_told.at = 0;
                    return;
                }
                now = g_news.front();
            }
            using W = Sacred::cUI_Manager::Window;
            const DWORD tick = GetTickCount();
            const float passed = g_told.at ? static_cast<float>(std::min<DWORD>(tick - g_told.at, 200)) / 1000.0f : 0.0f;
            g_told.at = tick;
            if (UiState::exclusiveWindow() || UiState::shown(W::overviewMap) || UiState::shown(W::escapeMenu) || UiState::shown(W::questbook) || UiState::messageBox())
            {
                return;
            }
            g_told.age += passed;
            if (g_told.age >= kComes + kStays + kGoes || !mine.shown)
            {
                g_told.age = 0.0f;
                std::scoped_lock lock(g_newsLock);
                g_news.pop_front();
                return;
            }
            const float t = std::clamp(std::min(g_told.age / kComes, (kComes + kStays + kGoes - g_told.age) / kGoes), 0.0f, 1.0f);
            lay(now, t * t * (3.0f - 2.0f * t), mine, g_told.drawn);
            DeviceProxy* const proxy = DeviceProxy::instance();
            if (proxy && Draw::good(g_told.drawn))
            {
                proxy->syncBatch();
                DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { Draw::play(g_told.drawn, target); });
            }
        }
    }

    bool tell(std::wstring line, std::wstring aside)
    {
        const DWORD seen = g_seen;
        if (!seen || GetTickCount() - seen > 2000)
        {
            return false;
        }
        std::scoped_lock lock(g_newsLock);
        g_news.push_back({std::move(line), std::move(aside)});
        return true;
    }

    void draw(const Shown& what, nvrhi::ITexture* target)
    {
        static Recording s_drawn;
        lay(what, s_drawn);
        Draw::play(s_drawn, target);
    }

    void frame()
    {
        struct
        {
            int slain = 0, all = 1, seconds = 0;
            float goes = 0.0f;                  // 0 to 1
            Happenings::Which which = Happenings::Which::Invasion;
            uint32_t town = 0;
        } now;
        const Invasions::Now& orcs = Invasions::now();
        const Arena::Now& pit = Arena::now();
        const bool fights = pit.stage == Arena::Stage::Fight || orcs.stage == Invasions::Stage::Fight;
        if (pit.stage == Arena::Stage::Fight)
        {
            now = {pit.slain, std::max(pit.all, 1), pit.seconds, pit.done, Happenings::Which::Arena, 0};
        }
        else if (fights)
        {
            now = {orcs.slain, std::max(orcs.needed, 1), orcs.seconds, static_cast<float>(orcs.slain) / static_cast<float>(std::max(orcs.needed, 1)), Happenings::Which::Invasion, orcs.town};
        }
        DeviceProxy* const proxy = DeviceProxy::instance();
        using W = Sacred::cUI_Manager::Window;
        const Arrange::Place mine = Arrange::of(Arrange::Piece::Fight);
        g_seen = std::max<DWORD>(GetTickCount(), 1);
        tellNews(mine);
        if (!proxy || !fights || !mine.shown || UiState::shown(W::overviewMap) || UiState::shown(W::escapeMenu) || UiState::shown(W::questbook) || UiState::messageBox())
        {
            g.done = fights ? g.done : -1;
            return;
        }
        const DWORD tick = GetTickCount();
        const float passed = static_cast<float>(std::min<DWORD>(tick - g.at, 100)) / 1000.0f;
        if (g.done < 0)
        {
            g.full = now.goes;
            g.glows = 0;
        }
        else if (now.slain > g.done)
        {
            g.glows = tick;
        }
        g.done = now.slain;
        g.at = tick;
        g.full = std::abs(now.goes - g.full) < 0.0008f ? now.goes : g.full + (now.goes - g.full) * std::min(1.0f, 9.0f * passed);

        Shown shown;
        shown.scale = Arrange::line() * mine.by;
        shown.x = mine.x;
        shown.y = mine.y;
        shown.wide = static_cast<float>(Resolution::width()) / Arrange::line();
        const auto& row = Happenings::all()[static_cast<size_t>(now.which)];
        const std::wstring more = now.which == Happenings::Which::Arena ? pit.title : Language::text(now.town);
        shown.title = (row ? row->title : std::wstring()) + (more.empty() ? L"" : L"  \x00B7  ") + more;
        shown.done = now.slain;
        shown.goal = now.all;
        shown.seconds = now.seconds;
        shown.full = static_cast<int>(std::lround(g.full * 1000.0f));
        const DWORD since = tick - g.glows;
        shown.glow = g.glows && since < kGlows ? static_cast<int>(std::lround(100.0f * (1.0f - static_cast<float>(since) / static_cast<float>(kGlows)))) : 0;
        if (!(shown == g.shown) || !Draw::good(g.drawn))
        {
            lay(shown, g.drawn);
            g.shown = std::move(shown);
        }
        proxy->syncBatch();
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { Draw::play(g.drawn, target); });
    }
}
