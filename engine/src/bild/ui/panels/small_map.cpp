// The small map (small_map.h).
#include "ui/panels/small_map.h"
#include "controller/inject.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "settings/config.h"
#include "game/arena.h"
#include "game/bestiary.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/invasions.h"
#include "game/language.h"
#include "game/quest_log.h"
#include "game/returns.h"
#include "game/steeds.h"
#include "game/talk.h"
#include "render/device_proxy.h"
#include "render/film_clock.h"
#include "render/frame_hooks.h"
#include "render/world_light.h"
#include "sacred/engine.h"
#include "settings/config/ui.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/panels/codex.h"
#include "ui/panels/panels.h"
#include "ui/panels/signs.h"
#include "ui/panels/steed.h"
#include "ui/panels/views.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace Panels::SmallMap
{
    namespace
    {
        using W = UiState::Window;
        using Sacred::cCreature;
        using Sacred::cObject;

        // In lines of a screen of 1440. The frame's picture has its glass, of a radius of 0.43 of the picture's edge, in the middle.
        constexpr float kGlass = 132.0f, kFrame = kGlass / 0.86f, kRing = 1.118f * kGlass;
        constexpr float kFromRight = 392.0f, kFromTop = 160.0f;     // left of the portraits and of the button that says a level was gained
        constexpr float kKnob = 13.0f;                              // the two at the frame that show more and less
        constexpr double kReaches[] = {2000.0, 2800.0, 4000.0, 5600.0, 8000.0};
        constexpr int kReachesOf = static_cast<int>(std::size(kReaches));
        constexpr Color kStory = 0xFFF2E48C, kSide = 0xFF8FC7E8, kEvent = 0xFFE8785E;       // as in the list of the quests (quests.cpp)

        std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
        nvrhi::TextureHandle g_pictures[2];                         // the frame, the signs
        Recording g_drawn;
        Shown g_shown;                                              // the game's

        constexpr float sizeOf(Sign s)      // half of it
        {
            return s == Sign::Hero ? 15.0f : s == Sign::Foe ? 7.0f : s == Sign::Friend || s == Sign::Mate ? 7.5f : s == Sign::Goal ? 12.5f : s == Sign::Asks ? 11.5f : s == Sign::Toward ? 13.0f : 13.5f;
        }

        // Of the game's own metal (signs.h): the same as on the two maps of the game. -1: one of this map's alone.
        int ofBoth(Sign s)
        {
            using Signs::Of;
            switch (s)
            {
            case Sign::Mount: return static_cast<int>(Of::Mount);
            case Sign::Stable: return static_cast<int>(Of::Groom);
            case Sign::Smith: return static_cast<int>(Of::Smith);
            case Sign::Merchant: return static_cast<int>(Of::Merchant);
            case Sign::Master: return static_cast<int>(Of::Master);
            case Sign::Boss: return static_cast<int>(Of::Boss);
            case Sign::Arena: return static_cast<int>(Of::Arena);
            case Sign::Caravan: return static_cast<int>(Of::Caravan);
            case Sign::Orcs: return static_cast<int>(Of::Orcs);
            default: return -1;
            }
        }

        void sign(Sign s, float x, float y, float half, float toX = 1.0f, float toY = 0.0f, Color tint = Ink::None)
        {
            if (const int both = ofBoth(s); both >= 0 && Signs::ready())
            {
                Signs::draw(static_cast<Signs::Of>(both), true, x, y, 1.1f * half);
                return;
            }
            const int at = static_cast<int>(s);
            const nvrhi::TextureDesc& d = g_pictures[1]->getDesc();
            const float across = static_cast<float>(d.width) / 64.0f, down = static_cast<float>(d.height) / 64.0f;
            const float u = static_cast<float>(at % 8), v = static_cast<float>(at / 8);
            Draw::turned(g_pictures[1], x, y, half, toX, toY, u / across, v / down, (u + 1.0f) / across, (v + 1.0f) / down, tint);
        }

        // The land goes dark with the night, but not so far that nobody can read it.
        Color daylight(float hour, bool below)
        {
            if (below)
            {
                return Ink::None;
            }
            const float m = hour * 60.0f;
            const float night = m < 200.0f || m >= 1340.0f ? 1.0f : m < 320.0f ? (320.0f - m) / 120.0f : m >= 1220.0f ? (m - 1220.0f) / 120.0f : 0.0f;
            const float dusk = std::max(0.0f, 1.0f - std::abs(m - 1200.0f) / 90.0f) * (1.0f - night) + std::max(0.0f, 1.0f - std::abs(m - 340.0f) / 80.0f) * (1.0f - night);
            const auto part = [&](float dark, float warm) { return static_cast<Color>(std::lround(255.0f * std::clamp(1.0f - night * dark - dusk * warm, 0.0f, 1.0f))); };
            return 0xFF000000u | part(0.50f, 0.02f) << 16 | part(0.42f, 0.12f) << 8 | part(0.20f, 0.22f);
        }

        struct Knob
        {
            float x, y;
        };
        // On the frame, below at the right.
        const Knob kKnobs[] = {{kRing * 0.8660f * 0.945f, kRing * 0.5f * 0.945f}, {kRing * 0.7071f * 0.945f, kRing * 0.7071f * 0.945f}};     // closer, farther

        // What the pointer is on: a knob, 0 or 1; -1: something else.
        int knobAt(float x, float y)
        {
            for (int i = 0; i < 2; ++i)
            {
                if (std::hypot(x - kKnobs[i].x, y - kKnobs[i].y) < kKnob + 2.0f)
                {
                    return i;
                }
            }
            return -1;
        }

        void lay(const Shown& s, Recording& to)
        {
            static std::vector<Views::Piece> s_pieces;
            Draw::start(to);
            Draw::place(s.x, s.y, s.scale);
            Draw::inDisc(nullptr, -kGlass, -kGlass, 2.0f * kGlass, 2.0f * kGlass, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, kGlass, s.below ? 0xFF060505 : 0xFF14110D);
            const double k = kGlass / s.reach;
            Views::within(s.below, s.heroX - s.reach, s.heroY - s.reach, s.heroX + s.reach, s.heroY + s.reach, s.reach / (kGlass * s.scale), s_pieces);
            const Color light = daylight(s.hour, s.below);
            for (const Views::Piece& p : s_pieces)
            {
                Draw::inDisc(p.picture, static_cast<float>((p.x - s.heroX) * k), static_cast<float>((p.y - s.heroY) * k), static_cast<float>(p.w * k), static_cast<float>(p.h * k), p.u0, p.v0, p.u1, p.v1,
                    0.0f, 0.0f, kGlass, light);
            }

            const Mark* on = nullptr;
            float nearest = 15.0f;
            for (const Mark& m : s.marks)
            {
                float x = static_cast<float>((m.x - s.heroX) * k), y = static_cast<float>((m.y - s.heroY) * k);
                const float half = sizeOf(m.sign), away = std::hypot(x, y), room = kGlass - 0.62f * half - 3.0f;
                if (away <= room)
                {
                    sign(m.sign, x, y, half, 1.0f, 0.0f, m.tint);
                }
                else if (m.stays)
                {
                    const float r = kGlass - 15.0f;
                    x *= r / away;
                    y *= r / away;
                    sign(Sign::Toward, x, y, sizeOf(Sign::Toward), x / r, y / r, m.tint);
                }
                else
                {
                    continue;
                }
                if (const float d = std::hypot(x - s.pointerX, y - s.pointerY); s.over && !m.says.empty() && d <= nearest)
                {
                    nearest = d;
                    on = &m;
                }
            }
            sign(Sign::Hero, 0.0f, 0.0f, sizeOf(Sign::Hero), s.toX, s.toY);
            Draw::picture(g_pictures[0], -kFrame, -kFrame, 2.0f * kFrame, 2.0f * kFrame, 0.0f, 0.0f, 1.0f, 1.0f);
            if (s.over)
            {
                const int at = knobAt(s.pointerX, s.pointerY);
                for (int i = 0; i < 2; ++i)
                {
                    const bool last = i ? s.reach >= kReaches[kReachesOf - 1] * 0.99 : s.reach <= kReaches[0] * 1.01;
                    sign(i ? Sign::Farther : Sign::Closer, kKnobs[i].x, kKnobs[i].y, i == at ? kKnob + 2.0f : kKnob, 1.0f, 0.0f, last ? 0x80FFFFFF : Ink::None);
                }
            }
            if (on)
            {
                const Style style = Draw::fit(on->says, kSmall, 420.0f);
                const float w = Draw::wide(on->says, style), y = kRing + 12.0f;
                Draw::fill(-0.5f * w, y, w, 31.0f, 0xB4100C08);
                Draw::shade(-0.5f * w - 26.0f, y, 26.0f, 31.0f, 0x00100C08, 0xB4100C08, 0xB4100C08, 0x00100C08);
                Draw::shade(0.5f * w, y, 26.0f, 31.0f, 0xB4100C08, 0x00100C08, 0x00100C08, 0xB4100C08);
                Draw::layer();
                Draw::textCenter(on->says, -220.0f, y + 1.5f, 440.0f, style);
            }
            Draw::finish();
        }

        // --- The game's

        constexpr DWORD kLooks = 125, kReads = 500;     // milliseconds: who is there, what the log book says
        constexpr double kPixelsOf = 1.0 / Creatures::kTile;

        struct Somebody
        {
            uint32_t id = 0, type = 0;
            const cObject* object = nullptr;
            Mark mark;
        };
        struct
        {
            std::vector<Somebody> there;
            std::vector<Mark> places;                   // what stands still: quests, events, lairs
            const void* hero = nullptr;
            DWORD looked = 0, read = 0;
            double x = 0.0, y = 0.0, reach = 0.0, last = 0.0;
            bool asked = false;
        } g;
        std::atomic<int> g_step{2};                     // among kReaches
        std::atomic<DWORD> g_stepped{0};                // when, if that isn't written down yet
        std::atomic<bool> g_open{false};                // the map is to be opened
        std::mutex g_lock;
        struct
        {
            bool shown = false;
            float x = 0.0f, y = 0.0f, scale = 1.0f;
        } g_at;                                         // g_lock

        double secondsNow()
        {
            static const double s_each = [] {
                LARGE_INTEGER f;
                QueryPerformanceFrequency(&f);
                return 1.0 / static_cast<double>(f.QuadPart);
            }();
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            return static_cast<double>(FilmClock::counter(now.QuadPart)) * s_each;
        }

        bool wanted() { return GameFiles::adds(Config::ui.smallMap); }

        void step(int by)
        {
            const int was = g_step, to = std::clamp(was + by, 0, kReachesOf - 1);
            if (to != was)
            {
                g_step = to;
                g_stepped = std::max<DWORD>(GetTickCount(), 1);
            }
        }

        void at(const cObject* o, double& x, double& y)
        {
            const double column = o->x * kPixelsOf, row = o->y * kPixelsOf;
            x = 48.0 * (column - row);
            y = 24.0 * (column + row);
        }

        Mark markAt(Sign s, double column, double row, Color tint, bool stays, std::wstring says)
        {
            return {s, 48.0 * (column - row), 24.0 * (column + row + 1.0), tint, stays, std::move(says)};      // the middle of the tile
        }

        std::wstring named(const cObject* o)
        {
            const uint32_t own = Creatures::at<uint32_t>(o, Creatures::kNameText);
            std::wstring name = own ? Creatures::nameOf(own) : std::wstring();
            return name.empty() ? Creatures::nameOf(o->type) : name;
        }

        // Who is there, as far as the glass reaches.
        void look(cCreature* hero, uint32_t controlled, double reach)
        {
            constexpr uint32_t kSmith = 0x1000, kSells = 0x2000, kTeaches = 0x4000, kGroom = 0x4000000;
            g.there.clear();
            Creatures::everything([&](cObject* o) {
                double x = 0.0, y = 0.0;
                at(o, x, y);
                if (std::hypot(x - g.x, y - g.y) > reach || o->id == hero->id || o->id == controlled)
                {
                    return;
                }
                cCreature* const c = o->asCreature();
                if (!c || c->health <= 0 || Creatures::dead(c))
                {
                    return;
                }
                Somebody s{o->id, o->type, o, {}};
                const uint32_t trades = Creatures::at<uint32_t>(c, Creatures::kTrades);
                if (Steeds::placeOf(o) >= 0)
                {
                    s.mark.sign = Sign::Mount;
                    const std::vector<Steeds::Steed> all = Steeds::all();
                    const auto which = std::find_if(all.begin(), all.end(), [&](const Steeds::Steed& t) { return t.id == o->id; });
                    if (which == all.end() || which->stable)
                    {
                        return;
                    }
                    s.mark.says = which->name.empty() ? which->kind : which->name;
                }
                else if (hero->isEnemy(c))
                {
                    // No more than the screen shows him.
                    if (!Creatures::inSight(static_cast<float>(o->x) / Creatures::kTile, static_cast<float>(o->y) / Creatures::kTile, hero, 60.0))
                    {
                        return;
                    }
                    s.mark.sign = Sign::Foe;
                }
                else if (Creatures::at<uint32_t>(c, Creatures::kMaster) == hero->id)
                {
                    s.mark.sign = Sign::Friend;
                    s.mark.says = named(o);
                }
                else if (trades & (kSmith | kSells | kTeaches | kGroom))
                {
                    s.mark.sign = trades & kGroom ? Sign::Stable : trades & kSmith ? Sign::Smith : trades & kTeaches ? Sign::Master : Sign::Merchant;
                    s.mark.says = named(o);
                }
                else if (const int32_t over = Talk::over(o); over == 1 || over == 4 || over == 5)
                {
                    s.mark.sign = Sign::Asks;
                    s.mark.says = named(o);
                }
                else
                {
                    return;
                }
                g.there.push_back(std::move(s));
            });
            // The foes below, then who goes along, then those who matter.
            std::ranges::stable_sort(g.there, {}, [](const Somebody& s) { return s.mark.sign == Sign::Foe ? 0 : s.mark.sign == Sign::Friend ? 1 : 2; });
        }

        void read()
        {
            g.places.clear();
            for (const Returns::Lair& l : Returns::lairs())
            {
                if (l.placed && l.back)
                {
                    g.places.push_back(markAt(Sign::Boss, l.mapColumn, l.mapRow, Ink::None, false, Bestiary::name(l.beast)));
                }
            }
            if (Arena::now().told)
            {
                g.places.push_back(markAt(Sign::Arena, Arena::kColumn, Arena::kRow, Ink::None, false, Arena::onTheMap().title));
            }
            const Happenings::All& going = Happenings::all();
            for (size_t i = 0; i < going.size(); ++i)
            {
                const auto& h = going[i];
                const auto which = static_cast<Happenings::Which>(i);
                if (h && h->placed && h->end == Happenings::Happening::End::Not && which != Happenings::Which::Arena)
                {
                    const bool orcs = which == Happenings::Which::Invasion;
                    g.places.push_back(markAt(orcs ? Sign::Orcs : Sign::Caravan, h->column, h->row, orcs ? kEvent : Ink::None, orcs, h->title));
                }
            }
            if (QuestLog::there())
            {
                // Those that lead the farthest away below; the story's and the one that is followed have their arrows.
                for (const QuestLog::Quest& q : QuestLog::open())
                {
                    if (q.placed)
                    {
                        const bool story = q.kind == QuestLog::Kind::Story;
                        g.places.push_back(markAt(Sign::Goal, q.column, q.row, story ? kStory : kSide, story || q.followed, q.title));
                    }
                }
            }
        }

        // Another window lies there, or over all of it.
        bool taken(float x, float y, float r)
        {
            constexpr W kRight[] = {W::questbook, W::networkInfo, W::trade, W::equipment, W::stats};
            // Under the hero's sheet it lies as both come; where one of them stands now is seen below.
            const size_t sure = std::size(kRight) - (Arrange::of(Arrange::Piece::Map).own || Arrange::of(Arrange::Piece::Sheet).own ? 2 : 0);
            if (UiState::messageBox() || Codex::open() || std::any_of(kRight, kRight + sure, [](W w) { return UiState::shown(w); }))
            {
                return true;
            }
            for (int i = 0; i < 9; ++i)
            {
                const float turn = 0.7853982f * static_cast<float>(i), far_ = i == 8 ? 0.0f : r;
                const int atX = static_cast<int>(x + far_ * std::cos(turn)), atY = static_cast<int>(y + far_ * std::sin(turn));
                if (Panels::windowAt(atX, atY) || (Steed::open() && Steed::covers(atX, atY)))
                {
                    return true;
                }
            }
            return false;
        }

        void gone()
        {
            std::scoped_lock lock(g_lock);
            g_at.shown = false;
        }
    }

    bool ready()
    {
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("The small map", DDrawRhi::Anc::path(L"minimappa.anc", L"ANCARIA_MINIMAPPA"), {"cornice", "segni"}, 0);
        }
        const bool land = Views::ready();
        return land && g_reading->state > 0;
    }

    void draw(const Shown& what, nvrhi::ITexture* target)
    {
        for (size_t i = 0; i < std::size(g_pictures) && g_reading && g_reading->state > 0; ++i)
        {
            if (!g_pictures[i] && !g_reading->pictures[i].levels.empty())
            {
                g_pictures[i] = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[i], "the small map");
            }
        }
        if (g_pictures[0] && g_pictures[1])
        {
            Views::frame();
            lay(what, g_drawn);
            Draw::play(g_drawn, target);
        }
    }

    void frame()
    {
        Sacred::cObjectManager* const objects = wanted() && ready() ? Sacred::cObjectManager::instance() : nullptr;
        cCreature* const hero = objects ? objects->hero() : nullptr;
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!hero || !proxy)
        {
            g.hero = nullptr;
            return gone();
        }
        Shown s;
        const Arrange::Place mine = Arrange::of(Arrange::Piece::Map);
        const float line = Arrange::line();
        s.scale = line * mine.by;
        s.x = mine.x + (static_cast<float>(Resolution::width()) - kFromRight * line) * mine.by;
        s.y = mine.y + kFromTop * line * mine.by;
        if (!mine.shown || taken(s.x, s.y, kRing * s.scale))
        {
            return gone();
        }
        if (!g.asked)
        {
            g.asked = true;
            g_step = std::clamp(Config::ui.smallMapStep, 0, kReachesOf - 1);
        }

        // He who rides looks where his mount goes.
        const Sacred::cEngine* const engine = FrameHooks::engine();
        const cObject* const mount = engine && engine->controlled && engine->controlled != hero->id ? objects->object(engine->controlled) : nullptr;
        const cObject* const who = mount ? mount : hero;
        double x = 0.0, y = 0.0;
        at(who, x, y);
        const double now = secondsNow(), passed = std::clamp(now - g.last, 0.0, 0.25);
        g.last = now;
        const bool anew = hero != g.hero || std::hypot(x - g.x, y - g.y) > 900.0;
        const double follow = anew ? 1.0 : 1.0 - std::exp(-passed / 0.05);
        g.hero = hero;
        g.x += (x - g.x) * follow;
        g.y += (y - g.y) * follow;
        const double reach = kReaches[g_step];
        g.reach = g.reach <= 0.0 ? reach : g.reach * std::pow(reach / g.reach, 1.0 - std::exp(-passed / 0.09));

        const DWORD ticks = GetTickCount();
        if (DWORD since = g_stepped; since && ticks - since > 2000 && g_stepped.compare_exchange_strong(since, 0))
        {
            Config::ui.smallMapStep = g_step;
            WritePrivateProfileStringW(L"UI", L"SmallMapStep", std::to_wstring(Config::ui.smallMapStep).c_str(), ConfigFile::path().c_str());
        }
        if (anew || ticks - g.looked > kLooks)
        {
            g.looked = ticks;
            look(hero, engine ? engine->controlled : 0, g.reach * 1.02);
        }
        if (anew || ticks - g.read > kReads)
        {
            g.read = ticks;
            read();
        }

        s.heroX = g.x;
        s.heroY = g.y;
        s.reach = g.reach;
        s.below = Views::below(who->x / static_cast<double>(Creatures::kTile), who->y / static_cast<double>(Creatures::kTile));
        const float dc = Creatures::at<float>(who, 0x70), dr = Creatures::at<float>(who, 0x74), tx = dc - dr, ty = 0.5f * (dc + dr), far_ = std::hypot(tx, ty);
        s.toX = far_ > 0.01f ? tx / far_ : 0.7071f;
        s.toY = far_ > 0.01f ? ty / far_ : 0.7071f;
        WorldLight::Sight sight;
        float minutes = 750.0f;
        int day = 0;
        s.hour = WorldLight::sight(sight) ? sight.hour : WorldLight::clock(minutes, day) ? minutes / 60.0f : 12.5f;
        s.marks = g.places;
        for (Somebody& b : g.there)
        {
            if (const cObject* const o = Creatures::still(b.id, b.object, b.type))
            {
                at(o, b.mark.x, b.mark.y);
                s.marks.push_back(b.mark);
            }
        }
        float px = 0.0f, py = 0.0f;
        UiCanvas::cursor(px, py);
        s.pointerX = (px - s.x) / s.scale;
        s.pointerY = (py - s.y) / s.scale;
        s.over = std::hypot(s.pointerX, s.pointerY) < kRing;
        {
            std::scoped_lock lock(g_lock);
            g_at.shown = true;
            g_at.x = s.x;
            g_at.y = s.y;
            g_at.scale = s.scale;
        }
        Words::use(Language::ofOurs(Language::ofTheWords()));
        proxy->syncBatch();
        g_shown = std::move(s);
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { draw(g_shown, target); });
        if (g_open.exchange(false))
        {
            Inject::key('M', true);
            Inject::key('M', false);
        }
    }

    float leftEnd()
    {
        std::scoped_lock lock(g_lock);
        // What counts is whether it stands beside the portraits, there where the lasting arts have their row.
        const float line = Arrange::line(), wide = static_cast<float>(Resolution::width()), r = kRing * g_at.scale;
        return g_at.shown && g_at.x > 0.5f * wide && g_at.y - r < 184.0f * line && g_at.y + r > 88.0f * line ? (wide - g_at.x + r) / line : 0.0f;
    }

    bool covers(int x, int y)
    {
        std::scoped_lock lock(g_lock);
        return g_at.shown && std::hypot(static_cast<float>(x) + 0.5f - g_at.x, static_cast<float>(y) + 0.5f - g_at.y) < kRing * g_at.scale;
    }

    bool button(uint32_t bit, bool down, int x, int y)
    {
        static std::atomic<uint32_t> s_ours{0};
        if (!down)
        {
            return (s_ours.fetch_and(~bit) & bit) != 0;     // it comes up where it went down
        }
        if (!covers(x, y))
        {
            s_ours &= ~bit;
            return false;
        }
        s_ours |= bit;
        if (bit == 1)
        {
            int knob = -1;
            {
                std::scoped_lock lock(g_lock);
                knob = knobAt((static_cast<float>(x) + 0.5f - g_at.x) / g_at.scale, (static_cast<float>(y) + 0.5f - g_at.y) / g_at.scale);
            }
            if (knob >= 0)
            {
                step(knob ? 1 : -1);
            }
            else
            {
                g_open = true;
            }
        }
        return true;
    }

    bool wheel(int delta)
    {
        float x = 0.0f, y = 0.0f;
        UiCanvas::cursor(x, y);
        if (!covers(static_cast<int>(x), static_cast<int>(y)))
        {
            return false;
        }
        step(delta > 0 ? -1 : 1);
        return true;
    }
}
