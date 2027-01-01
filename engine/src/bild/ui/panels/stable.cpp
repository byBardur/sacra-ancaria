// The window of a stable (stable.h).
#include "ui/panels/stable.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/language.h"
#include "game/saddlebags.h"
#include "game/script.h"
#include "game/stables.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "render/device_proxy.h"
#include "render/sounds.h"
#include "render/steed_figure.h"
#include "sacred/object.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/panels/facts.h"
#include "ui/panels/facts_game.h"
#include "ui/panels/steed_parts.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <utility>

namespace Panels::Stall
{
    namespace
    {
        using W = Sacred::cUI_Manager::Window;
        using Parts::kPlain, Parts::kLess, Parts::kPart;

        enum : int { kNothing = -1, kPage = -2, kBuy = -3, kLeave = -4, kFetch = 0 };

        // In lines of a screen of 1440, from its own corner. The dealer's window ends at kBoxEnd of the 1920 the game's layout has, its middle is at kMiddle.
        constexpr float kBoxEnd = 1452.0f, kLayout = 1920.0f, kMiddle = 770.0f, kGap = 24.0f;
        constexpr float kWide = 600.0f, kEdge = 34.0f, kTop = 142.0f, kStallHigh = 226.0f, kStallGap = 16.0f, kPicture = 176.0f, kForSale = 520.0f;
        constexpr uint32_t kTurns = 7106, kOpens = 7107;
        constexpr Style kHead{42.0f, 50.0f, Ink::Head, Letters::Face::Fancy}, kCalled{34.0f, 42.0f, Ink::White, Letters::Face::Fancy};
        constexpr std::array<Color, 6> kGrades = {Ink::Pale, Ink::White, 0xFF8FC7E8, 0xFFF0E45A, 0xFF8FD07A, 0xFFF0A050};

        struct Zone
        {
            float x, y, w, h;
            int id;
            bool can;
        };
        std::mutex g_lock;
        std::vector<Zone> g_zones;                      // of what is on the screen
        std::atomic<int> g_clicked{kNothing};

        struct Stand                                    // of the two
        {
            Steeds::Steed steed;
            Thing gear;
            const void* picture = nullptr;
            int inside = 0;                             // things in its saddlebags
        };
        struct Shown
        {
            Stables::Stable stable;
            std::array<Stand, Stables::kStalls> stands;
            std::wstring mine;                          // what he calls the mount he has; empty: he has none
            int gold = 0;
            int over = kNothing;
            int width = 0, height = 0;
            float by = 1.0f;                    // the size of the dealer's window (arrange.h)
        };

        bool same(const Stand& a, const Stand& b) { return a.steed == b.steed && a.gear.name == b.gear.name && a.picture == b.picture && a.inside == b.inside; }
        bool same(const Shown& a, const Shown& b)
        {
            return a.stable == b.stable && same(a.stands[0], b.stands[0]) && same(a.stands[1], b.stands[1]) && a.mine == b.mine && a.gold == b.gold && a.over == b.over && a.width == b.width &&
                a.height == b.height && a.by == b.by;
        }

        struct Drawer
        {
            const Shown& what;
            const std::array<nvrhi::ITexture*, Stables::kStalls>& pictures;
            std::vector<Zone> zones;

            void zone(float x, float y, float w, float h, int id, bool can = true)
            {
                const std::array<float, 4> b = Draw::onScreen(x, y, w, h);
                zones.push_back({b[0], b[1], b[2], b[3], id, can});
            }

            void button(std::wstring_view says, float x, float y, float w, int id, bool can = true)
            {
                Parts::button(says, x, y, w, what.over == id, can);
                zone(x, y, w, Parts::kButtonHigh, id, can);
            }

            void forSale()
            {
                const float w = kWide - 2.0f * kEdge;
                float y = Parts::paragraph(Words::of(Word::StableSays), kEdge, kTop, w, kPlain, 7) + 16.0f;
                Draw::rule(kEdge, y, w);
                y += 14.0f;
                const bool can = what.gold >= what.stable.price;
                Draw::text(Words::of(Word::StableCosts), kEdge, y, kPlain);
                Draw::textRight(std::to_wstring(what.stable.price), kEdge, y, w, kPlain.in(can ? Ink::White : Ink::Red));
                y += 34.0f;
                Draw::text(Words::of(Word::YourGold), kEdge, y, kPlain);
                Draw::textRight(std::to_wstring(what.gold), kEdge, y, w, kPlain.in(Ink::Yellow));
                button(Words::of(can ? Word::StableBuy : Word::NotEnough), 0.5f * (kWide - 340.0f), kForSale - kEdge - Parts::kButtonHigh - 6.0f, 340.0f, kBuy, can);
            }

            void stall(size_t which)
            {
                const float y = kTop + (kStallHigh + kStallGap) * static_cast<float>(which), w = kWide - 2.0f * kEdge;
                Draw::fill(kEdge, y, w, kStallHigh, 0x90100C09);
                Draw::rule(kEdge, y, w);
                Draw::rule(kEdge, y + kStallHigh - 1.0f, w);
                Draw::ruleDown(kEdge, y, kStallHigh);
                Draw::ruleDown(kEdge + w - 1.0f, y, kStallHigh);
                const Stand& s = what.stands[which];
                const float px = kEdge + 12.0f, py = y + 25.0f, x = px + kPicture + 18.0f, room = kEdge + w - 14.0f - x, by = y + kStallHigh - Parts::kButtonHigh - 14.0f;
                Draw::fill(px, py, kPicture, kPicture, 0xFF15120F);
                if (pictures[which])
                {
                    Draw::picture(pictures[which], px, py, kPicture, kPicture, 0.0f, 0.0f, 1.0f, 1.0f);
                    Draw::layer();
                }
                else
                {
                    Parts::shoe(px + 0.5f * kPicture, py + 0.5f * kPicture, 2.7f, s.steed.id ? 0x60B08C5C : 0x30B08C5C, 0x40000000);
                }
                Draw::frame(Frame::Silver, px, py, kPicture, kPicture);
                if (!s.steed.id)
                {
                    Draw::text(Words::of(Word::StableEmpty), x, y + 24.0f, kCalled.in(Ink::Pale));
                    if (what.mine.empty())
                    {
                        Parts::paragraph(Words::of(Word::StableNone), x, y + 74.0f, room, kLess, 4);
                    }
                    else if (!what.stable.reach)
                    {
                        Parts::paragraph(Words::with(Word::StableFar, what.mine), x, y + 74.0f, room, kLess, 4);
                    }
                    else
                    {
                        button(Words::with(Word::StableLeave, what.mine), x, by, room, kLeave);
                    }
                    return;
                }
                const std::wstring level = Words::capital(Words::with(Word::Level, std::to_wstring(s.steed.level)));
                const std::wstring& name = s.steed.name.empty() ? s.steed.kind : s.steed.name;
                Draw::text(name, x, y + 12.0f, Draw::fit(name, kCalled, room));
                Draw::text(level, x, y + 56.0f, kPlain.in(Ink::Amber));
                const std::wstring faster = Words::with(Word::SteedFaster, std::to_wstring(s.steed.faster));
                Draw::textRight(faster, x, y + 56.0f, room, Draw::fit(faster, kPlain.in(s.steed.faster ? Ink::Green : Ink::Pale), room - Draw::wide(level, kPlain) - 14.0f));
                const bool worn = !s.gear.name.empty();
                const std::wstring gear = worn ? s.gear.name : std::wstring(Words::of(Word::SteedGear)) + L": \u2013";
                Draw::text(gear, x, y + 90.0f, Draw::fit(gear, kLess.in(worn ? s.gear.color : Ink::Pale), room));
                const std::wstring bags = s.steed.bags ? Things::name(Things::Sacks + s.steed.bags - 1) + (s.inside ? L" (" + std::to_wstring(s.inside) + L")" : L"") :
                    std::wstring(Words::of(Word::SteedBags)) + L": \u2013";
                Draw::text(bags, x, y + 120.0f, Draw::fit(bags, kLess.in(s.steed.bags ? kGrades[static_cast<size_t>(s.steed.bags)] : Ink::Pale), room));
                // The one he has goes in for it.
                const bool can = what.mine.empty() || what.stable.reach;
                const std::wstring says = what.mine.empty() ? std::wstring(Words::of(Word::StableTake)) : Words::with(can ? Word::StableSwap : Word::StableFar, what.mine);
                button(says, x, by, room, kFetch + static_cast<int>(which), can);
            }

            void all()
            {
                const float high = what.stable.bought ? kTop + 2.0f * kStallHigh + kStallGap + kEdge : kForSale;
                const float w = static_cast<float>(what.width), h = static_cast<float>(what.height), line = h / 1440.0f * what.by;
                // What is free beside the dealer's window; on a screen that isn't wide it is little.
                const float from = 0.5f * (w - kLayout * line) + kBoxEnd * line, free = w - from, k = std::min(line, free / (kWide + 2.0f * kGap));
                Draw::place(std::floor(from + std::min(0.5f * (free - kWide * k), 60.0f * line)), std::floor(std::min(0.5f * h + (kMiddle - 720.0f) * line - 0.5f * high * k, h - (high + kGap) * k)), k);
                for (int i = 6; i > 0; --i)
                {
                    const float out = 7.0f * static_cast<float>(i);
                    Draw::fill(-out + 5.0f, -out + 10.0f, kWide + 2.0f * out, high + 2.0f * out, 0x12000000);
                }
                Draw::leather(0.0f, 0.0f, kWide, high);
                Draw::shade(0.0f, 0.0f, kWide, high, 0x00000000, 0x00000000, 0x48000000, 0x48000000);
                zone(0.0f, 0.0f, kWide, high, kPage);
                Draw::layer();
                Draw::textCenter(Words::of(Word::StableTitle), 0.0f, 20.0f, kWide, kHead);
                Draw::textCenter(what.stable.town, kEdge, 68.0f, kWide - 2.0f * kEdge, Draw::fit(what.stable.town, kPlain.in(Ink::Amber), kWide - 2.0f * kEdge));
                Draw::piece(Piece::BookFlourish, 0.5f * (kWide - 500.0f), 102.0f, 500.0f, 0.0f, 0xFFB08C5C);
                if (what.stable.bought)
                {
                    stall(0);
                    stall(1);
                }
                else
                {
                    forSale();
                }
                Draw::layer();
                Draw::frame(Frame::Silver, 0.0f, 0.0f, kWide, high, true);
            }
        };

        // --- The game's

        struct
        {
            bool open = false, anew = false;
            Shown shown;
            std::array<nvrhi::ITexture*, Stables::kStalls> pictures{};
            Recording drawn;
            std::vector<Zone> zones;
        } g;

        const Zone* zoneAt(float x, float y)            // g_lock held; the last one lies on top
        {
            for (auto z = g_zones.rbegin(); z != g_zones.rend(); ++z)
            {
                if (x >= z->x && y >= z->y && x < z->x + z->w && y < z->y + z->h)
                {
                    return &*z;
                }
            }
            return nullptr;
        }

        void put(std::vector<Zone> now)
        {
            std::scoped_lock lock(g_lock);
            g_zones = std::move(now);
        }

        int underMouse()
        {
            float x = 0.0f, y = 0.0f;
            UiCanvas::cursor(x, y);
            std::scoped_lock lock(g_lock);
            const Zone* const zone = zoneAt(x, y);
            return zone ? zone->id : kNothing;
        }

        void clicked(int id)
        {
            const Shown& s = g.shown;
            const bool done = id == kBuy ? Stables::buy() : id == kLeave ? Stables::leave() :
                id >= kFetch && id < kFetch + Stables::kStalls ? Stables::fetch(s.stable.in[static_cast<size_t>(id - kFetch)]) : false;
            if (done)
            {
                Sounds::play(id == kBuy ? kOpens : kTurns, 0.92f, 0.7f);
            }
        }

        // What is to be seen; false: no dealer's window is open.
        bool look(Shown& s)
        {
            s.stable = Stables::at();
            Sacred::cObjectManager* const objects = s.stable.keeper ? Sacred::cObjectManager::instance() : nullptr;
            const Sacred::cCreature* const hero = objects ? objects->hero() : nullptr;
            if (!hero || hero->type == 8)               // a dwarf never sits on one
            {
                return false;
            }
            s.gold = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x3EE);
            s.width = Resolution::width();
            s.height = Resolution::height();
            s.by = Arrange::of(Arrange::Piece::Middle).by;
            const float k = static_cast<float>(s.height) / 1440.0f;
            for (const Steeds::Steed& a : Steeds::all())
            {
                if (a.his)
                {
                    s.mine = a.name.empty() ? a.kind : a.name;
                }
                const auto at = std::ranges::find(s.stable.in, a.place);
                if (at == s.stable.in.end())
                {
                    continue;
                }
                const auto i = static_cast<size_t>(at - s.stable.in.begin());
                Stand& stand = s.stands[i];
                stand.steed = a;
                stand.steed.away = 0;                   // nobody asks, and he walks about
                stand.inside = a.bags ? Saddlebags::things(a.place) : 0;
                if (const Thing* const t = a.gear ? Live::labelled(a.gear) : nullptr)
                {
                    stand.gear = *t;
                }
                g.pictures[i] = SteedFigure::picture(a.id, 42.0f, static_cast<int>(2.0f * kPicture * k), static_cast<int>(2.0f * kPicture * k));
                stand.picture = g.pictures[i];
            }
            return true;
        }
    }

    void frame()
    {
        const int click = g_clicked.exchange(kNothing);
        const bool may = DeviceProxy::instance() && UiState::shown(W::horse) && !UiState::messageBox() && !UiState::escapeMenu();
        if (may && g.open && click != kNothing)
        {
            clicked(click);
        }
        Shown s;
        g.pictures = {};
        if (!may || !look(s))
        {
            if (std::exchange(g.open, false))
            {
                SteedFigure::forget();
                g.drawn = {};
                put({});
            }
            return;
        }
        g.open = true;
        Words::use(Language::ofOurs(Language::ofTheWords()));
        s.over = underMouse();
        g.anew = !same(s, g.shown) || !Draw::good(g.drawn);
        g.shown = std::move(s);
        DeviceProxy* const proxy = DeviceProxy::instance();
        proxy->syncBatch();
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) {
            if (g.anew)
            {
                Drawer d{g.shown, g.pictures, {}};
                Draw::start(g.drawn);
                d.all();
                Draw::finish();
                g.zones = std::move(d.zones);
            }
            Draw::play(g.drawn, target);
        });
        put(g.zones);
    }

    bool covers(int x, int y)
    {
        std::scoped_lock lock(g_lock);
        return zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f) != nullptr;
    }

    bool button(uint32_t bit, bool down, int x, int y)
    {
        static std::atomic<uint32_t> s_ours{0};
        if (!down)
        {
            return (s_ours.fetch_and(~bit) & bit) != 0;     // it comes up where it went down
        }
        std::scoped_lock lock(g_lock);
        const Zone* const zone = zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
        if (!zone)
        {
            s_ours &= ~bit;
            return false;
        }
        s_ours |= bit;
        if (bit == 1 && zone->can)
        {
            g_clicked = zone->id;
        }
        return true;
    }

    std::vector<std::array<float, 4>> stops()
    {
        std::vector<std::array<float, 4>> out;
        std::scoped_lock lock(g_lock);
        for (const Zone& z : g_zones)
        {
            if (z.id != kPage && z.can)
            {
                out.push_back({z.x, z.y, z.x + z.w, z.y + z.h});
            }
        }
        return out;
    }
}
