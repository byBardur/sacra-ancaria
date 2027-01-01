// The window of the hero's mount (steed.h).
#include "ui/panels/steed.h"
#include "controller/keys.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/language.h"
#include "game/saddlebags.h"
#include "game/script.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "render/device_proxy.h"
#include "render/sounds.h"
#include "render/steed_figure.h"
#include "sacred/object.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/panels/codex.h"
#include "ui/panels/facts.h"
#include "ui/panels/facts_game.h"
#include "ui/panels/panels.h"
#include "ui/panels/quests.h"
#include "ui/panels/steed_parts.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <utility>

namespace Panels::Steed
{
    namespace
    {
        using W = Sacred::cUI_Manager::Window;

        enum : int { kNothing = -1, kDisc = -2, kPage = -3, kCross = -4, kStage = -5, kName = -6, kBags = -7, kOff = -8, kChip = 0 };

        // In lines of a screen of 1440, from its own corner.
        constexpr float kLeft = 64.0f, kWide = 1130.0f, kHigh = 776.0f, kMore = 236.0f, kEdge = 40.0f;
        constexpr float kStageY = 116.0f, kStageWide = 500.0f, kStageHigh = 520.0f, kTextX = 580.0f, kTextWide = kWide - kTextX - kEdge;
        constexpr int kFar = 12;                        // metres: from there on it is told where it stands
        constexpr int kAcross = 3, kDown = 2, kChips = kAcross * kDown;
        constexpr float kDiscX = 92.0f, kDiscY = 98.0f, kDiscRadius = 27.0f;       // beside the book's
        constexpr uint32_t kOpens = 7107, kTurns = 7106;
        constexpr uint8_t kKey = 'U';
        constexpr Style kHead{42.0f, 50.0f, Ink::Head, Letters::Face::Fancy}, kCalled{44.0f, 52.0f, Ink::White, Letters::Face::Fancy}, kNumber{38.0f, 44.0f, Ink::White, Letters::Face::Fancy};
        using Parts::kPlain, Parts::kLess, Parts::kPart;
        constexpr std::array<Color, 6> kGrades = {Ink::Pale, Ink::White, 0xFF8FC7E8, 0xFFF0E45A, 0xFF8FD07A, 0xFFF0A050};

        struct Zone
        {
            float x, y, w, h;
            int id;
        };
        std::mutex g_lock;
        std::vector<Zone> g_zones;                      // of what is on the screen
        std::wstring g_text;                            // the name as it is being written; g_lock held
        std::atomic<int> g_clicked{kNothing}, g_turned{0};
        std::atomic<bool> g_open{false}, g_wish{false}, g_leave{false}, g_disc{false}, g_any{false}, g_typing{false}, g_done{false}, g_undone{false}, g_held{false};
        std::array<std::atomic<bool>, 256> g_taken{};

        // One of the others.
        struct Chip
        {
            int place = -1;
            std::wstring name, where;
            int level = 0;
            bool here = false;
            bool operator==(const Chip&) const = default;
        };
        struct Shown
        {
            Steeds::Steed steed;
            Thing gear;
            uint32_t gearId = 0;
            const void* picture = nullptr;
            bool waits = false;                         // the picture isn't there yet, but comes with one of the next frames
            nvrhi::ITexture* bags = nullptr;            // as they are painted
            int inside = 0;                             // things in them
            bool reach = false;                         // near enough to open them
            bool typing = false, caret = false;
            std::wstring text;
            std::vector<Chip> chips;
            int leaf = 0, leaves = 1;
            int over = kNothing;
            int width = 0, height = 0;
            float by = 1.0f;                    // its size, of the one that suits the screen (arrange.h)
        };

        bool same(const Shown& a, const Shown& b)
        {
            return a.steed == b.steed && a.gearId == b.gearId && a.gear.name == b.gear.name && a.gear.lines.size() == b.gear.lines.size() && a.picture == b.picture && a.waits == b.waits && a.bags == b.bags && a.inside == b.inside && a.reach == b.reach && a.typing == b.typing &&
                a.caret == b.caret && a.text == b.text && a.chips == b.chips && a.leaf == b.leaf && a.leaves == b.leaves && a.over == b.over && a.width == b.width && a.height == b.height && a.by == b.by;
        }

        std::wstring awayText(int metres)
        {
            if (metres < 1000)
            {
                return std::to_wstring(metres) + L" m";
            }
            const bool point = Words::used() == 0 || Words::used() == 10;       // English and Japanese
            return std::to_wstring(metres / 1000) + (point ? L"." : L",") + std::to_wstring(metres / 100 % 10) + L" km";
        }

        std::wstring whereIs(const Steeds::Steed& s)
        {
            return !s.town.empty() ? Words::with(Word::SteedStable, s.town) : s.his && s.away < kFar ? std::wstring(Words::of(Word::SteedHere)) : Words::with(Word::SteedAway, awayText(s.away));
        }

        struct Drawer
        {
            const Shown& what;
            nvrhi::ITexture* picture;
            std::vector<Zone> zones;
            std::array<float, 4> gear{};                // where its figure goes, in the screen's pixels

            void zone(float x, float y, float w, float h, int id)
            {
                const std::array<float, 4> b = Draw::onScreen(x, y, w, h);
                zones.push_back({b[0], b[1], b[2], b[3], id});
            }

            void button(std::wstring_view says, float x, float y, float w, int id)
            {
                Parts::button(says, x, y, w, what.over == id);
                zone(x, y, w, Parts::kButtonHigh, id);
            }

            void stage()
            {
                const float x = kEdge, y = kStageY;
                Draw::fill(x, y, kStageWide, kStageHigh, picture || !what.waits ? 0xFF15120F : 0xFF241F1A);      // the second: the ground of the picture
                if (picture || what.waits)
                {
                    if (picture)
                    {
                        Draw::picture(picture, x, y, kStageWide, kStageHigh, 0.0f, 0.0f, 1.0f, 1.0f);
                        Draw::layer();
                    }
                    constexpr Color kDark = 0x90000000, kClear = 0x00000000;
                    Draw::shade(x, y, kStageWide, 90.0f, kDark, kDark, kClear, kClear);
                    Draw::shade(x, y + kStageHigh - 70.0f, kStageWide, 70.0f, kClear, kClear, kDark, kDark);
                    Draw::shade(x, y, 80.0f, kStageHigh, kDark, kClear, kClear, kDark);
                    Draw::shade(x + kStageWide - 80.0f, y, 80.0f, kStageHigh, kClear, kDark, kDark, kClear);
                }
                else
                {
                    Parts::shoe(x + 0.5f * kStageWide, y + 0.42f * kStageHigh, 4.4f, 0x40B08C5C, 0x40000000);
                    float line = y + 0.70f * kStageHigh;
                    for (const std::wstring& l : Draw::wrap(Words::of(Word::SteedUnseen), kPlain.in(Ink::Pale), kStageWide - 90.0f))
                    {
                        Draw::textCenter(l, x + 45.0f, line, kStageWide - 90.0f, kPlain.in(Ink::Pale));
                        line += kPlain.line;
                    }
                }
                Draw::layer();
                if (what.steed.rests)
                {
                    const std::wstring says = Words::with(Word::SteedDown, std::to_wstring(what.steed.rests));
                    Draw::fill(x, y + kStageHigh - 48.0f, kStageWide, 48.0f, 0xB0200806);
                    Draw::textCenter(says, x + 10.0f, y + kStageHigh - 42.0f, kStageWide - 20.0f, Draw::fit(says, kPlain.in(Ink::Red), kStageWide - 20.0f));
                }
                Draw::frame(Frame::Silver, x, y, kStageWide, kStageHigh);
                zone(x, y, kStageWide, kStageHigh, kStage);
                float below = y + kStageHigh + 14.0f;
                if (!what.steed.ridden && (what.steed.stable || what.steed.away > kFar))
                {
                    const std::wstring where = what.steed.stable ? whereIs(what.steed) : Words::with(Word::SteedAway, awayText(what.steed.away));
                    Draw::textCenter(where, x, below - 2.0f, kStageWide, Draw::fit(where, kPlain.in(Ink::Amber), kStageWide));
                    below += kPlain.line + 2.0f;
                }
                if (picture || what.waits)
                {
                    Draw::textCenter(Words::of(Word::SteedTurn), x, below, kStageWide, kLess);
                }
            }

            void name(float& y)
            {
                const Steeds::Steed& s = what.steed;
                const bool over = what.over == kName;
                if (what.typing)
                {
                    Draw::fill(kTextX - 10.0f, y - 4.0f, kTextWide + 10.0f, 60.0f, 0xD00C0A08);
                    Draw::rule(kTextX - 10.0f, y - 4.0f, kTextWide + 10.0f, Ink::StrongLine, 1.5f);
                    Draw::rule(kTextX - 10.0f, y + 54.5f, kTextWide + 10.0f, Ink::StrongLine, 1.5f);
                    const Style style = Draw::fit(what.text, kCalled, kTextWide - 24.0f);
                    Draw::text(what.text, kTextX, y, style);
                    if (what.caret)
                    {
                        Draw::fill(kTextX + Draw::wide(what.text, style) + 4.0f, y + 6.0f, 3.0f, 38.0f, Ink::White);
                    }
                    y += 62.0f;
                    y = Parts::paragraph(Words::of(Word::SteedKeep), kTextX, y, kTextWide, kLess, 2) + 6.0f;
                }
                else
                {
                    const std::wstring& says = s.name.empty() ? s.kind : s.name;
                    const Style style = Draw::fit(says, kCalled.in(over ? Ink::Yellow : Ink::White), kTextWide - 50.0f);
                    Draw::text(says, kTextX, y, style);
                    // A quill.
                    const float qx = std::min(kTextX + Draw::wide(says, style) + 30.0f, kWide - kEdge - 16.0f), qy = y + 28.0f;
                    const Color ink = over ? Ink::Yellow : Ink::Amber;
                    Draw::shape({{qx - 11.0f, qy + 13.0f}, {qx - 8.0f, qy + 5.0f}, {qx + 6.0f, qy - 11.0f}, {qx + 12.0f, qy - 6.0f}, {qx - 3.0f, qy + 9.0f}}, ink);
                    zone(kTextX - 10.0f, y - 4.0f, kTextWide + 10.0f, 60.0f, kName);
                    y += 54.0f;
                    const Word ranks[] = {Word::SteedCommon, Word::SteedGood, Word::SteedRare, Word::SteedLegend};
                    const size_t rank = static_cast<size_t>(std::clamp(s.rank, 0, 3));
                    constexpr Color kRanks[] = {Ink::Pale, 0xFF8FC7E8, 0xFFF0E45A, 0xFFF0A050};
                    const std::wstring rare = Words::capital(Words::of(ranks[rank]));
                    Draw::textRight(rare, kTextX, y, kTextWide, kPlain.in(kRanks[rank]));
                    Draw::text(s.name.empty() ? std::wstring_view(Words::of(Word::SteedNameIt)) : std::wstring_view(s.kind), kTextX, y, kPlain.in(s.name.empty() ? (over ? Ink::Yellow : Ink::Amber) : Ink::Pale));
                    y += 40.0f;
                }
            }

            void numbers(float& y)
            {
                const Steeds::Steed& s = what.steed;
                Draw::rule(kTextX, y, kTextWide);
                y += 12.0f;
                const std::wstring level = Words::capital(Words::with(Word::Level, std::to_wstring(s.level)));
                Draw::text(level, kTextX, y, kNumber);
                Draw::text(Words::with(Word::SteedOf, std::to_wstring(Steeds::kTop)), kTextX + Draw::wide(level, kNumber) + 12.0f, y + 11.0f, kPlain.in(Ink::Pale));
                const std::wstring faster = Words::with(Word::SteedFaster, std::to_wstring(s.faster));
                Draw::textRight(faster, kTextX, y + 10.0f, kTextWide, kPlain.in(s.faster ? Ink::Green : Ink::Pale));
                y += 50.0f;
                Parts::bar(kTextX, y, kTextWide, s.part, 0xFFD9A35E);
                y += 22.0f;
                const std::wstring next = s.level >= Steeds::kTop ? std::wstring(Words::of(Word::SteedLearned)) : Words::with(Word::SteedSteps, std::to_wstring(s.steps));
                Draw::text(next, kTextX, y, Draw::fit(next, kLess, kTextWide));
                y += 38.0f;
                const std::wstring health = std::to_wstring(s.health) + L" / " + std::to_wstring(s.maxHealth);
                Draw::text(Words::capital(Words::of(Word::Health)), kTextX, y, kPlain);
                Draw::textRight(health, kTextX, y, kTextWide, kPlain.in(Ink::White));
                y += 33.0f;
                Parts::bar(kTextX, y, kTextWide, s.maxHealth ? static_cast<float>(s.health) / static_cast<float>(s.maxHealth) : 0.0f, 0xFFB8332A);
                y += 34.0f;
            }

            void things(float y)
            {
                constexpr float kBox = 78.0f;
                const float x = kTextX + kBox + 16.0f, w = kTextWide - kBox - 16.0f;
                Draw::rule(kTextX, y, kTextWide);
                y += 12.0f;
                Draw::text(Words::of(Word::SteedGear), kTextX, y, kPart);
                y += 36.0f;
                Draw::fill(kTextX, y, kBox, kBox, 0xB00C0A08);
                Draw::rule(kTextX, y, kBox);
                Draw::rule(kTextX, y + kBox - 1.0f, kBox);
                Draw::ruleDown(kTextX, y, kBox);
                Draw::ruleDown(kTextX + kBox - 1.0f, y, kBox);
                if (what.gearId)
                {
                    gear = Draw::onScreen(kTextX + 5.0f, y + 5.0f, kBox - 10.0f, kBox - 10.0f);
                    const Style name = Draw::fit(what.gear.name, kPlain.in(what.gear.color), w);
                    Draw::text(what.gear.name, x, y - 2.0f, name);
                    float at = y + 28.0f;
                    int left = 2;
                    for (const Line& l : what.gear.lines)
                    {
                        if (left-- <= 0)
                        {
                            break;
                        }
                        const std::wstring says = l.value.empty() ? l.label : l.label + L": " + l.value;
                        Draw::text(says, x, at, Draw::fit(says, kLess, w));
                        at += kLess.line;
                    }
                }
                else
                {
                    Parts::paragraph(Words::of(Word::SteedNoGear), x, y - 2.0f, w, kLess, 3);
                }
                y += kBox + 20.0f;
                Draw::rule(kTextX, y, kTextWide);
                y += 12.0f;
                Draw::text(Words::of(Word::SteedBags), kTextX, y, kPart);
                y += 36.0f;
                Draw::fill(kTextX, y, kBox, kBox, 0xB00C0A08);
                Draw::rule(kTextX, y, kBox);
                Draw::rule(kTextX, y + kBox - 1.0f, kBox);
                Draw::ruleDown(kTextX, y, kBox);
                Draw::ruleDown(kTextX + kBox - 1.0f, y, kBox);
                const int bags = what.steed.bags;
                if (what.bags)
                {
                    Draw::picture(what.bags, kTextX + 4.0f, y + 4.0f, kBox - 8.0f, kBox - 8.0f, 0.0f, 0.0f, 1.0f, 1.0f);
                }
                else
                {
                    Parts::saddlebags(kTextX + 0.5f * kBox, y + 0.5f * kBox, 1.1f, bags ? 0xFF7A4E2A : 0x507A6A58, bags ? 0xFF5A361A : 0x505A4A38);
                }
                if (!bags)
                {
                    Parts::paragraph(Words::of(Word::SteedNoBags), x, y - 2.0f, w, kLess, 3);
                    return;
                }
                const std::wstring& name = Things::name(Things::Sacks + bags - 1);
                Draw::text(name, x, y - 4.0f, Draw::fit(name, kPlain.in(kGrades[static_cast<size_t>(bags)]), w));
                const std::wstring room = Words::with(Word::SteedRoom, std::to_wstring(Saddlebags::cells(bags, what.steed.rank))) +
                    (what.inside ? L" \u00B7 " + Words::with(Word::SteedInside, std::to_wstring(what.inside)) : std::wstring());
                Draw::text(room, x, y + 24.0f, Draw::fit(room, kLess, w));
                if (what.reach)
                {
                    button(Words::of(Word::SteedOpen), x, y + 52.0f, what.inside ? 190.0f : 170.0f, kBags);
                    if (!what.inside)
                    {
                        button(Words::of(Word::SteedOff), x + 184.0f, y + 52.0f, 170.0f, kOff);
                    }
                }
                else
                {
                    const std::wstring far_ = what.steed.stable ? whereIs(what.steed) : Words::with(Word::SteedReach, std::to_wstring(Saddlebags::kReach));
                    Draw::text(far_, x, y + 54.0f, Draw::fit(far_, kLess, w));
                }
            }

            void others()
            {
                float y = kHigh - 22.0f;
                Draw::rule(kEdge, y, kWide - 2.0f * kEdge);
                y += 12.0f;
                Draw::text(Words::of(Word::SteedAll), kEdge, y, kPart);
                if (what.leaves > 1)
                {
                    Draw::textRight(std::to_wstring(what.leaf + 1) + L"/" + std::to_wstring(what.leaves), kEdge, y, kWide - 2.0f * kEdge, kLess);
                }
                y += 42.0f;
                const float w = (kWide - 2.0f * kEdge - 14.0f * (kAcross - 1)) / kAcross, h = 70.0f;
                for (size_t i = 0; i < what.chips.size(); ++i)
                {
                    const Chip& c = what.chips[i];
                    const float x = kEdge + (w + 14.0f) * static_cast<float>(i % kAcross), top = y + (h + 12.0f) * static_cast<float>(i / kAcross);
                    const bool here = c.place == what.steed.place, over = what.over == kChip + c.place;
                    Draw::fill(x, top, w, h, here ? 0xB05A3A1C : over ? 0xA0402A16 : 0x90140E0A);
                    const Color edge = here ? Ink::StrongLine : Ink::Line;
                    Draw::rule(x, top, w, edge, 1.5f);
                    Draw::rule(x, top + h - 1.5f, w, edge, 1.5f);
                    Draw::fill(x, top, 1.5f, h, edge);
                    Draw::fill(x + w - 1.5f, top, 1.5f, h, edge);
                    const std::wstring level = std::to_wstring(c.level);
                    Draw::textRight(level, x, top + 6.0f, w - 12.0f, kPlain.in(Ink::Amber));
                    const float room = w - 34.0f - Draw::wide(level, kPlain);
                    Draw::text(c.name, x + 12.0f, top + 6.0f, Draw::fit(c.name, kPlain.in(Ink::White), room));
                    Draw::text(c.where, x + 12.0f, top + 37.0f, Draw::fit(c.where, kLess.in(c.here ? Ink::Green : Ink::Pale), w - 24.0f));
                    zone(x, top, w, h, kChip + c.place);
                }
            }

            void all()
            {
                const float w = static_cast<float>(what.width), h = static_cast<float>(what.height), high = kHigh + (what.chips.size() > 1 ? kMore : 0.0f);
                const float k = std::min({h / 1440.0f * what.by, w / (kWide + 2.0f * kLeft), 0.94f * h / high});
                Draw::place(std::floor(kLeft * k), std::floor(std::max(40.0f * k, 0.5f * (h * 0.93f - high * k))), k);
                for (int i = 6; i > 0; --i)
                {
                    const float out = 7.0f * static_cast<float>(i);
                    Draw::fill(-out + 5.0f, -out + 10.0f, kWide + 2.0f * out, high + 2.0f * out, 0x12000000);
                }
                Draw::leather(0.0f, 0.0f, kWide, high);
                Draw::shade(0.0f, 0.0f, kWide, high, 0x00000000, 0x00000000, 0x48000000, 0x48000000);
                zone(0.0f, 0.0f, kWide, high, kPage);
                Draw::layer();
                Draw::textCenter(Words::of(Word::SteedTitle), 0.0f, 22.0f, kWide, kHead);
                Draw::piece(Piece::BookFlourish, 0.5f * (kWide - 566.0f), 74.0f, 0.0f, 0.0f, 0xFFB08C5C);
                stage();
                float y = kStageY - 6.0f;
                name(y);
                numbers(y);
                things(y);
                if (what.chips.size() > 1)
                {
                    others();
                }
                Draw::layer();
                Draw::frame(Frame::Silver, 0.0f, 0.0f, kWide, high, true);
                const float x = kWide - 46.0f, cy = 46.0f;
                const Color c = what.over == kCross ? Ink::Red : Ink::Amber;
                for (const float s : {1.0f, -1.0f})
                {
                    Draw::shape({{x - 11.0f, cy - 11.0f * s - 2.0f}, {x - 9.0f, cy - 11.0f * s - 2.0f * s}, {x + 12.5f, cy + 11.0f * s}, {x + 9.5f, cy + 11.0f * s + 2.5f}}, c);
                }
                zone(x - 24.0f, cy - 24.0f, 48.0f, 48.0f, kCross);
            }
        };

        // --- The game's

        struct Marked
        {
            bool over = false, down = false;
            uint8_t key = 0;                            // that opens it
            std::wstring name;
            float scale = 1.0f, x = 0.0f, y = 0.0f;
            bool operator==(const Marked&) const = default;
        };

        struct
        {
            const void* hero = nullptr;
            uint32_t windows = 0;                       // those of the game that were there when it was opened
            int place = -1;                             // whose it is; -1: his that he has
            int leaf = 0;
            float turn = 42.0f, mouse = 0.0f;
            bool drags = false;
            Shown shown;
            nvrhi::ITexture* picture = nullptr;
            uint32_t awaited = 0;                       // the mount whose picture isn't there yet, and since when
            DWORD since = 0;
            Recording drawn;
            std::vector<Zone> zones;
            std::array<float, 4> gear{};
            bool anew = false, atMap = false;
            Marked marked;
            std::wstring key;
            Recording disc;
            std::vector<Zone> discZones;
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

        uint32_t windowsNow()
        {
            uint32_t now = 0;
            for (int i = 0; i < static_cast<int>(W::count) && i < 32; ++i)
            {
                const W w = static_cast<W>(i);
                now |= w != W::taskbar && w != W::minimap && w != W::overviewMap && w != W::console && w != W::netPortraits && UiState::shown(w) ? 1u << i : 0u;
            }
            return now;
        }

        void show(void (*draw)(nvrhi::ITexture* target))
        {
            DeviceProxy* const proxy = DeviceProxy::instance();
            proxy->syncBatch();
            DDrawRhi::over(proxy->real(), draw);
        }

        void words() { Words::use(Language::ofOurs(Language::ofTheWords())); }

        void close()
        {
            if (g_open.exchange(false))
            {
                Sounds::play(kTurns, 0.92f, 0.5f);
                SteedFigure::forget();
                g.picture = nullptr;
                g.drawn = {};
            }
            g_typing = false;
            g_held = false;
            put({});
        }

        void openIt()
        {
            Codex::leave();
            g_open = true;
            g_typing = g_done = g_undone = false;
            g_clicked = kNothing;
            g_turned = 0;
            g.place = -1;
            g.leaf = 0;
            g.awaited = 0;
            g.windows = windowsNow();
            Sounds::play(kOpens, 0.9f, 0.6f);
        }

        void clicked(int id)
        {
            if (id == kCross)
            {
                close();
            }
            else if (id == kName && !g_typing)
            {
                std::scoped_lock lock(g_lock);
                g_text = g.shown.steed.name;
                g_typing = true;
            }
            else if (id == kBags)
            {
                g_typing = false;
                Saddlebags::open(g.shown.steed.place);          // its window comes, and this one goes
            }
            else if (id == kOff && Saddlebags::takeOff(g.shown.steed.place))
            {
                Sounds::play(kTurns, 0.9f, 0.7f);
            }
            else if (id >= kChip && id < kChip + Steeds::kPlaces && id != g.shown.steed.place)
            {
                g_typing = false;
                g.place = id - kChip;
                Sounds::play(kTurns, 1.0f, 0.55f);
            }
        }

        std::vector<Zone> layDisc(const Marked& m, Recording& to)
        {
            std::vector<Zone> zones;
            Draw::start(to);
            Draw::place(m.x, m.y, m.scale);
            const float x = kDiscX + kDiscRadius, y = kDiscY + kDiscRadius;
            if (m.over)
            {
                const std::wstring says = (m.name.empty() ? std::wstring(Words::of(Word::SteedTitle)) : m.name) + L"  (" + g.key + L")";
                const Style style{27.0f, 32.0f, Ink::White};
                constexpr float kSoft = 70.0f;
                const float from = x + 8.0f, wide = kDiscRadius + 20.0f + Draw::wide(says, style), high = 2.0f * kDiscRadius + 12.0f;
                Draw::fill(from, kDiscY - 6.0f, wide, high, 0xB00B0C0E);
                Draw::shade(from + wide, kDiscY - 6.0f, kSoft, high, 0xB00B0C0E, 0x000B0C0E, 0x000B0C0E, 0xB00B0C0E);
                Draw::layer();
                Draw::text(says, x + kDiscRadius + 18.0f, y - 16.0f, style);
            }
            Draw::disc(x, y, kDiscRadius, m.over ? 0xF0302018 : 0xC8181310);
            Draw::piece(Piece::DiscRing, x - kDiscRadius, y - kDiscRadius, 2.0f * kDiscRadius, 2.0f * kDiscRadius);
            Parts::shoe(x, y + 1.0f, 0.92f, m.down ? 0xFFB8332A : m.over ? 0xFFF0C890 : 0xFFC9A06A, 0xFF1A1410);
            const std::array<float, 4> b = Draw::onScreen(kDiscX - 5.0f, kDiscY - 5.0f, 2.0f * kDiscRadius + 10.0f, 2.0f * kDiscRadius + 10.0f);
            zones.push_back({b[0], b[1], b[2], b[3], kDisc});
            Draw::finish();
            return zones;
        }

        const Sacred::cCreature* hero()
        {
            Sacred::cObjectManager* const objects = Steeds::wanted() && GameScript::alone() ? Sacred::cObjectManager::instance() : nullptr;
            return objects ? objects->hero() : nullptr;
        }

        // What is to be seen; false: he has none.
        bool look(Shown& s)
        {
            const std::vector<Steeds::Steed> all = Steeds::all();
            const auto it = std::ranges::find(all, g.place, &Steeds::Steed::place);
            if (all.empty())
            {
                return false;
            }
            s.steed = it != all.end() ? *it : all.front();
            g.place = s.steed.his ? -1 : s.steed.place;
            if (s.steed.bags)
            {
                s.bags = Live::painted(Things::Sacks + s.steed.bags - 1);
                s.inside = Saddlebags::things(s.steed.place);
                s.reach = Saddlebags::inReach(s.steed.place);
            }
            s.width = Resolution::width();
            s.height = Resolution::height();
            s.by = Arrange::of(Arrange::Piece::Middle).by;
            if (s.steed.gear)
            {
                if (const Thing* const t = Live::labelled(s.steed.gear))
                {
                    s.gear = *t;
                    s.gearId = s.steed.gear;
                }
            }
            if (all.size() > 1)
            {
                s.leaves = (static_cast<int>(all.size()) + kChips - 1) / kChips;
                g.leaf = s.leaf = std::clamp(g.leaf, 0, s.leaves - 1);
                for (size_t i = static_cast<size_t>(s.leaf) * kChips; i < all.size() && s.chips.size() < kChips; ++i)
                {
                    const Steeds::Steed& a = all[i];
                    Chip c;
                    c.place = a.place;
                    c.name = a.name.empty() ? a.kind : a.name;
                    c.level = a.level;
                    c.here = a.his;
                    c.where = whereIs(a);
                    s.chips.push_back(std::move(c));
                }
            }
            return true;
        }
    }

    bool open() { return g_open; }
    bool shown() { return g_disc; }
    void leave() { g_leave = true; }

    void mark()
    {
        g.atMap = true;
        Steeds::Steed s;
        const bool there = hero() && DeviceProxy::instance() && Steeds::his(s);
        g_disc = there;
        const Arrange::Place place = Arrange::of(Arrange::Piece::Discs);
        if (!there || g_open || !place.shown || Codex::open() || Quests::taken())
        {
            if (!g_open)
            {
                put({});
            }
            return;
        }
        Marked m;
        m.over = underMouse() == kDisc;
        m.down = s.rests > 0;
        m.key = Keys::keyFor(Keys::now(), kKey);
        m.name = s.name;
        m.scale = Arrange::line() * place.by;
        m.x = place.x;
        m.y = place.y;
        if (!(m == g.marked) || !Draw::good(g.disc))
        {
            words();
            if (m.key != g.marked.key)
            {
                const std::string label = Keys::label(m.key);
                wchar_t wide[64] = {};
                MultiByteToWideChar(CP_UTF8, 0, label.c_str(), -1, wide, static_cast<int>(std::size(wide)) - 1);
                g.key = wide;
            }
            g.discZones = layDisc(m, g.disc);
            g.marked = std::move(m);
        }
        put(g.discZones);
        show([](nvrhi::ITexture* target) { Draw::play(g.disc, target); });
    }

    void frame()
    {
        const Sacred::cCreature* const who = hero();
        g_any = who && Steeds::any();
        if (who != g.hero)
        {
            g.hero = who;
            g.place = -1;
            close();
        }
        const bool may = who && DeviceProxy::instance() && UiState::exclusive() == W::count && !UiState::messageBox() && !UiState::escapeMenu();
        const bool leave = g_leave.exchange(false), wish = g_wish.exchange(false), done = g_done.exchange(false), undone = g_undone.exchange(false);
        const int click = g_clicked.exchange(kNothing), turned = g_turned.exchange(0);
        const bool atMap = std::exchange(g.atMap, false);
        if (!g_open)
        {
            if (may && (wish || click == kDisc))
            {
                openIt();
            }
        }
        else if (!may || leave || wish || Codex::open() || (windowsNow() & ~g.windows))
        {
            close();
        }
        else
        {
            g.windows &= windowsNow();
            g.leaf += turned;
            if (done)
            {
                std::wstring text;
                {
                    std::scoped_lock lock(g_lock);
                    text = g_text;
                }
                Steeds::call(g.shown.steed.place, text);
                Sounds::play(kTurns, 1.05f, 0.6f);
            }
            if (done || undone)
            {
                g_typing = false;
            }
            if (click != kNothing)
            {
                clicked(click);
            }
        }
        if (!g_open)
        {
            if (!atMap)
            {
                put({});        // no disc without the small map
            }
            return;
        }
        words();
        Shown s;
        if (!look(s))
        {
            close();
            return;
        }
        // Turned by whoever drags it.
        float x = 0.0f, y = 0.0f;
        UiCanvas::cursor(x, y);
        const float k = std::min(static_cast<float>(s.height) / 1440.0f, static_cast<float>(s.width) / (kWide + 2.0f * kLeft));
        const bool drags = g_held;
        if (drags && g.drags)
        {
            g.turn = std::remainder(g.turn - 0.42f * (x - g.mouse) / k, 360.0f);
        }
        g.drags = drags;
        g.mouse = x;
        g.picture = SteedFigure::picture(s.steed.id, g.turn, static_cast<int>(2.0f * kStageWide * k), static_cast<int>(2.0f * kStageHigh * k));
        s.picture = g.picture;
        // The game draws it once more before there is a picture of it: until then the stage is empty, without a word about its being away.
        if (g.picture || g.awaited != s.steed.id)
        {
            g.awaited = s.steed.id;
            g.since = GetTickCount();
        }
        s.waits = !g.picture && !s.steed.stable && s.steed.away <= kFar && GetTickCount() - g.since < 400;
        s.over = underMouse();
        s.typing = g_typing;
        s.caret = s.typing && GetTickCount() / 500 % 2 == 0;
        if (s.typing)
        {
            std::scoped_lock lock(g_lock);
            s.text = g_text;
        }
        g.anew = !same(s, g.shown) || !Draw::good(g.drawn);
        g.shown = std::move(s);
        show([](nvrhi::ITexture* target) {
            if (g.anew)
            {
                Drawer d{g.shown, g.picture, {}, {}};
                Draw::start(g.drawn);
                d.all();
                Draw::finish();
                g.zones = std::move(d.zones);
                g.gear = d.gear;
            }
            Draw::play(g.drawn, target);
        });
        put(g.zones);
        if (g.shown.gearId && g.gear[2] > 0.0f)
        {
            Panels::figureAt(g.shown.gear, g.gear[0], g.gear[1], g.gear[2], g.gear[3]);
        }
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
            if (bit == 1)
            {
                g_held = false;
            }
            return (s_ours.fetch_and(~bit) & bit) != 0;     // it comes up where it went down
        }
        if (!covers(x, y))
        {
            s_ours &= ~bit;
            return false;
        }
        s_ours |= bit;
        std::scoped_lock lock(g_lock);
        if (const Zone* const zone = zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f); zone && bit == 1)
        {
            g_clicked = zone->id;
            g_held = zone->id == kStage;
        }
        return true;
    }

    bool wheel(int delta)
    {
        const int over = g_open ? underMouse() : kNothing;
        if (over == kNothing || over == kDisc)
        {
            return false;
        }
        g_turned += delta < 0 ? 1 : -1;
        return true;
    }

    std::vector<std::array<float, 4>> stops()
    {
        std::vector<std::array<float, 4>> out;
        std::scoped_lock lock(g_lock);
        for (const Zone& z : g_zones)
        {
            if (z.id != kPage && z.id != kStage)
            {
                out.push_back({z.x, z.y, z.x + z.w, z.y + z.h});
            }
        }
        return out;
    }

    bool typing(int key) { return g_typing || g_taken[key & 0xFF]; }

    bool message(UINT message, WPARAM wParam, LPARAM lParam)
    {
        // The last key that went down was ours: so are the characters Windows sends after it.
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
        const bool again = (lParam & 1 << 30) != 0;
        s_ours = false;
        if (g_typing && (key < VK_F1 || key > VK_F24))
        {
            s_ours = g_taken[key] = true;
            if (key == VK_ESCAPE || key == VK_RETURN)
            {
                (key == VK_RETURN ? g_done : g_undone) = true;
                g_typing = false;
                return true;
            }
            std::scoped_lock lock(g_lock);
            if (key == VK_BACK)
            {
                if (!g_text.empty())
                {
                    g_text.pop_back();
                }
                return true;
            }
            BYTE keys[256] = {};
            wchar_t written[8] = {};
            constexpr UINT kLeaveDeadKeys = 4;
            const int n = GetKeyboardState(keys) ? ToUnicode(static_cast<UINT>(key), (static_cast<UINT>(lParam) >> 16) & 0xFF, keys, written, 7, kLeaveDeadKeys) : 0;
            for (int i = 0; i < n && g_text.size() < Steeds::kLetters; ++i)
            {
                if (written[i] >= L' ' && written[i] != 0x7F)
                {
                    g_text += written[i];
                }
            }
            return true;
        }
        if (key == VK_ESCAPE && g_open)
        {
            g_leave = true;
            s_ours = g_taken[key] = true;
            return true;
        }
        // U, a key the game has nothing for, or the one the player has in its place (controller/keys.h).
        if (key == kKey && g_any && UiState::mode() == UiState::Mode::Game && !UiState::typing() && !Panels::typing() && !(GetKeyState(VK_CONTROL) & 0x8000))
        {
            g_wish = g_wish || !again;
            s_ours = g_taken[key] = true;
            return true;
        }
        return false;
    }
}
