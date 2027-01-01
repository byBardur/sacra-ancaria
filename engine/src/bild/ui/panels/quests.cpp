// The quests at the left of the screen (quests.h).
#include "ui/panels/quests.h"
#include "ddrawrhi/device.h"
#include "display/resolution.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/quest_log.h"
#include "log.h"
#include "render/device_proxy.h"
#include "sacred/object.h"
#include "settings/config.h"
#include "settings/config/ui.h"
#include "ui/panels/arrange.h"
#include "ui/panels/brush.h"
#include "ui/panels/steed.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>

namespace Panels::Quests
{
    namespace
    {
        using W = Sacred::cUI_Manager::Window;

        // In lines of a screen of 1440. In a network game the others' portraits hang above it.
        constexpr float kX = 30.0f, kY = 168.0f, kWide = 456.0f, kIn = 25.0f, kBelow = 330.0f;     // kBelow: what stays free at the bottom
        constexpr float kArrowRoom = 108.0f, kGap = 13.0f, kDisc = 28.0f;
        constexpr size_t kGoalLines = 2, kMost = 9;
        constexpr Style kHeadStyle{30.0f, 38.0f, Ink::Head, Letters::Face::Fancy}, kGroupStyle{22.0f, 29.0f, Ink::Amber}, kName{27.0f, 32.0f}, kGoal{23.0f, 27.0f, 0xFFCCC8B6},
            kAway{21.5f, 32.0f, Ink::Pale};
        constexpr Color kColors[] = {0xFFF2E48C, 0xFF8FC7E8, 0xFFE8785E};      // as the arrows at the small map have them, softer
        static_assert(std::size(kColors) == static_cast<size_t>(Group::count));

        struct Zone
        {
            float x, y, w, h;
            int id;
        };
        std::mutex g_lock;
        std::vector<Zone> g_zones;              // of what is on the screen
        std::atomic<int> g_clicked{kNothing};

        Color dim(Color c, float by) { return (c & 0x00FFFFFFu) | static_cast<Color>(static_cast<float>(c >> 24) * by) << 24; }

        // Cut with three dots where it would be wider.
        std::wstring cut(std::wstring text, const Style& style, float room)
        {
            if (Draw::wide(text, style) <= room)
            {
                return text;
            }
            while (!text.empty() && Draw::wide(text + L"...", style) > room)
            {
                text.pop_back();
            }
            while (!text.empty() && (text.back() == L' ' || text.back() == L',' || text.back() == L'.'))
            {
                text.pop_back();
            }
            return text + L"...";
        }

        std::vector<std::wstring> goalOf(const Row& row)
        {
            if (row.done || row.goal.empty() || row.goal == row.title)
            {
                return {};
            }
            constexpr float kRoom = kWide - kIn - 12.0f;
            std::vector<std::wstring> lines = Draw::wrap(row.goal, kGoal, kRoom);
            if (lines.size() > kGoalLines)
            {
                std::wstring last = lines[kGoalLines - 1] + L" " + lines[kGoalLines];
                lines.resize(kGoalLines);
                lines.back() = cut(std::move(last), kGoal, kRoom);
            }
            return lines;
        }

        std::wstring awayText(int away)
        {
            if (away < 1000)
            {
                return std::to_wstring(away) + L" m";
            }
            const bool point = Words::used() == 0 || Words::used() == 10;       // English and Japanese
            return std::to_wstring(away / 1000) + (point ? L"." : L",") + std::to_wstring(away / 100 % 10) + L" km";
        }

        void arrow(float x, float y, float size, int heading, Color color)
        {
            const float turn = 6.2831853f * static_cast<float>(heading) / kHeadings, c = std::cos(turn) * size, s = std::sin(turn) * size;
            const auto at = [&](float ax, float ay) { return Draw::Point{x + ax * c - ay * s, y + ax * s + ay * c}; };
            Draw::shape({at(1.12f, 0.0f), at(-0.82f, 0.66f), at(-0.44f, 0.0f), at(-0.82f, -0.66f)}, color);
        }

        void diamond(float x, float y, float size, Color color) { Draw::shape({{x, y - size}, {x + size, y}, {x, y + size}, {x - size, y}}, color); }

        void tick(float x, float y, Color color)
        {
            Draw::shape({{x - 8.0f, y + 0.5f}, {x - 5.2f, y - 2.3f}, {x - 1.6f, y + 1.8f}, {x + 6.0f, y - 7.6f}, {x + 8.8f, y - 5.2f}, {x - 1.6f, y + 7.4f}}, color);
        }

        // The soft dark it all stands on: gone to the right, and at its upper and lower end. In small pieces: of one with only a corner dark its two
        // triangles would show.
        void ground(float y, float h, float alpha, bool moved)
        {
            constexpr float kFade = 40.0f, kFull = 300.0f, kRight = kX + kWide + 110.0f, kSide = 96.0f;
            constexpr int kAcross = 12, kDown = 6;
            const auto soft = [](float t) { return t * t * (3.0f - 2.0f * t); };
            // Away from the end of the screen it fades at both.
            const int before = moved ? kDown : 0;
            const auto at = [&](int column, int row) {       // the corner's strength; rows: 0..kDown the upper end, then the lower one
                const int c = column - before;
                const float across = c < 0 ? soft(static_cast<float>(column) / kDown) : c == 0 ? 1.0f : soft(1.0f - static_cast<float>(c - 1) / kAcross);
                const float down = row <= kDown ? soft(static_cast<float>(row) / kDown) : soft(1.0f - static_cast<float>(row - kDown - 1) / kDown);
                return static_cast<Color>(alpha * across * down * 255.0f + 0.5f) << 24 | 0x0B0C0Eu;
            };
            const auto xOf = [&](int column) {
                const int c = column - before;
                return c < 0 ? kX - 6.0f - kSide * static_cast<float>(-c) / kDown : c == 0 ? (moved ? kX - 6.0f : 0.0f) : kFull + (kRight - kFull) * static_cast<float>(c - 1) / kAcross;
            };
            const auto yOf = [&](int row) { return row <= kDown ? y - kFade * (1.0f - static_cast<float>(row) / kDown) : y + h + kFade * static_cast<float>(row - kDown - 1) / kDown; };
            for (int row = 0; row < 2 * kDown + 1; ++row)
            {
                for (int column = 0; column <= kAcross + before; ++column)
                {
                    const float x0 = xOf(column), y0 = yOf(row);
                    Draw::shade(x0, y0, xOf(column + 1) - x0, yOf(row + 1) - y0, at(column, row), at(column + 1, row), at(column + 1, row + 1), at(column, row + 1));
                }
            }
        }

        struct Drawer
        {
            const Shown& what;
            std::vector<Zone> zones;

            void zone(float x, float y, float w, float h, int id)
            {
                const std::array<float, 4> b = Draw::onScreen(x, y, w, h);
                zones.push_back({b[0], b[1], b[2], b[3], id});
            }

            void folded()
            {
                const float x = kX + kDisc, y = kY + kDisc;
                const bool over = what.over == kHead;
                Draw::disc(x, y, kDisc, over ? 0xE0262119 : 0xB4131210);
                Draw::piece(Piece::DiscRing, x - kDisc, y - kDisc, 2.0f * kDisc, 2.0f * kDisc);
                Draw::piece(Piece::Booklet, x - 16.0f, y - 13.0f, 32.0f, 26.0f);
                Draw::layer();
                const std::wstring count = std::to_wstring(std::ranges::count(what.rows, false, &Row::done));
                const float bx = x + 21.0f, by = y + 20.0f;
                Draw::disc(bx, by, 14.0f, 0xFF15130F);
                Draw::disc(bx, by, 12.0f, what.news ? 0xFFE9B04A : 0xFF6E5637);
                Draw::textCenter(count, bx - 20.0f, by - 13.5f, 40.0f, Style{20.0f, 26.0f, what.news ? 0xFF1A140A : Ink::White, Letters::Face::Plain, !what.news});
                zone(kX - 6.0f, kY - 6.0f, 2.0f * kDisc + 20.0f, 2.0f * kDisc + 20.0f, kHead);
            }

            float rowHigh(const Row& row, size_t lines) const { return kName.line + (row.done ? 0.0f : static_cast<float>(lines) * kGoal.line); }

            void open()
            {
                // First how high it gets: it stands on something.
                struct Laid
                {
                    const Row* row;
                    std::vector<std::wstring> goal;
                    float y, h;
                    bool heads;
                };
                std::vector<Laid> laid;
                const float most = what.high - (what.moved ? 24.0f : kBelow);
                float y = kY + kHeadStyle.line + 8.0f;
                size_t left = 0;
                for (size_t i = 0; i < what.rows.size(); ++i)
                {
                    const Row& row = what.rows[i];
                    const bool heads = i == 0 || what.rows[i - 1].group != row.group;
                    std::vector<std::wstring> goal = goalOf(row);
                    const float h = rowHigh(row, goal.size()), from = y + (heads ? kGroupStyle.line + 6.0f : 0.0f);
                    if (laid.size() >= kMost || (from + h > most && !laid.empty()))
                    {
                        left = what.rows.size() - i;
                        break;
                    }
                    laid.push_back({&row, std::move(goal), from, h, heads});
                    y = from + h + kGap;
                    if (i + 1 < what.rows.size() && what.rows[i + 1].group != row.group)
                    {
                        y += 4.0f;
                    }
                }
                y += left ? kGoal.line : -kGap;
                ground(kY - 8.0f, y - kY + 14.0f, 0.60f, what.moved);
                Draw::layer();

                const bool over = what.over == kHead;
                Draw::piece(Piece::Booklet, kX, kY + 8.0f, 28.0f, 22.6f);
                Draw::text(Words::of(Word::QuestHead), kX + 40.0f, kY, over ? kHeadStyle.in(Ink::White) : kHeadStyle);
                {
                    const float x = kX + kWide - 14.0f, m = kY + 19.0f;
                    Draw::shape({{x + 4.0f, m - 9.0f}, {x + 7.0f, m - 6.2f}, {x + 0.6f, m}, {x + 7.0f, m + 6.2f}, {x + 4.0f, m + 9.0f}, {x - 5.2f, m}}, over ? Ink::White : Ink::Pale);
                }
                Draw::shade(kX, kY + kHeadStyle.line, kWide, 1.5f, 0xB08A6B43, 0x108A6B43, 0x108A6B43, 0xB08A6B43);
                zone(0.0f, kY - 8.0f, kX + kWide + 14.0f, kHeadStyle.line + 10.0f, kHead);

                constexpr Word kGroups[] = {Word::QuestStory, Word::QuestSide, Word::QuestEvent};
                for (const Laid& l : laid)
                {
                    const Row& row = *l.row;
                    const Color own = kColors[static_cast<size_t>(row.group)];
                    if (l.heads)
                    {
                        Draw::text(Words::of(kGroups[static_cast<size_t>(row.group)]), kX, l.y - kGroupStyle.line - 4.0f, kGroupStyle);
                    }
                    const float middle = l.y + 0.5f * kName.line;
                    const bool side = row.group == Group::Side && !row.done;
                    if (side && what.over == row.id)
                    {
                        Draw::shade(0.0f, l.y - 5.0f, kX + kWide + 40.0f, l.h + 9.0f, 0x30FFF4D8, 0x00FFF4D8, 0x00FFF4D8, 0x30FFF4D8);
                    }
                    const Color ended = row.failed ? Ink::Red : Ink::Green;
                    if (row.fresh || row.done)
                    {
                        Draw::fill(kX - 14.0f, l.y - 1.0f, 3.0f, l.h + 2.0f, row.done ? ended : 0xFFE9B04A);
                    }
                    if (row.done)
                    {
                        row.failed ? diamond(kX + 8.0f, middle, 6.0f, ended) : tick(kX + 8.0f, middle, ended);
                    }
                    else
                    {
                        diamond(kX + 8.0f, middle, 7.5f, own);
                        if (!row.followed)
                        {
                            diamond(kX + 8.0f, middle, 4.8f, 0xFF15140F);
                        }
                    }
                    const bool tells = row.done || row.away >= 0;
                    const std::wstring says = row.done ? std::wstring(Words::of(row.failed ? Word::QuestFailed : Word::QuestDone)) : row.away >= 0 ? awayText(row.away) : std::wstring();
                    const float taken = !tells ? 0.0f : row.done ? Draw::wide(says, kAway) + 14.0f : kArrowRoom;
                    const Color ink = row.done ? ended : row.followed ? Ink::Head : row.fresh ? Ink::Yellow : Ink::White;
                    Draw::text(cut(row.title, kName, kWide - kIn - taken), kX + kIn, l.y, kName.in(ink));
                    if (row.done)
                    {
                        Draw::textRight(says, kX, l.y, kWide, kAway.in(ended));
                    }
                    else if (tells)
                    {
                        Draw::textRight(says, kX, l.y, kWide - 28.0f, kAway);
                        arrow(kX + kWide - 11.0f, middle, 10.5f, row.heading, dim(own, 0.95f));
                    }
                    for (size_t i = 0; i < l.goal.size(); ++i)
                    {
                        Draw::text(l.goal[i], kX + kIn, l.y + kName.line + static_cast<float>(i) * kGoal.line, kGoal);
                    }
                    // All of it takes the clicks: they are not meant for the ground below.
                    zone(0.0f, l.y - 0.5f * kGap, kX + kWide + 14.0f, l.h + kGap, side ? row.id : kNothing);
                }
                if (left)
                {
                    Draw::text(Words::with(Word::QuestMore, std::to_wstring(left)), kX + kIn, y - kGoal.line, kGoal.in(Ink::Pale));
                }
            }
        };

        std::vector<Zone> lay(const Shown& what, Recording& to)
        {
            Drawer d{what, {}};
            Draw::start(to);
            Draw::place(what.x, what.y, what.scale);
            what.folded ? d.folded() : d.open();
            Draw::finish();
            return std::move(d.zones);
        }

        // --- The game's

        constexpr float kTile = 53.66563f;              // a tile's edge, in the world's units
        constexpr DWORD kReads = 400, kFresh = 9000, kDone = 7000;     // milliseconds
        constexpr int kEvents = 1 << 20;                // the ids of what goes on and is no quest

        struct Known
        {
            std::wstring said;                          // its last text: another one is news
            DWORD since = 0;                            // when that came; 0: it was there from the start
            QuestLog::Quest quest;
        };
        struct Gone
        {
            QuestLog::Quest quest;
            DWORD since;
            bool failed;
        };

        struct
        {
            const void* hero = nullptr;
            DWORD read = 0;
            std::map<int, Known> open;
            std::vector<Gone> done;
            bool folded = false, asked = false, news = false;
            Shown shown;
            Recording drawn;
            std::vector<Zone> zones;                    // of `drawn`
        } g;

        bool wanted()
        {
            return GameFiles::adds(Config::ui.quests);
        }

        void zones(std::vector<Zone> now)
        {
            std::scoped_lock lock(g_lock);
            g_zones = std::move(now);
        }

        const Zone* zoneAt(float x, float y)            // g_lock held
        {
            const auto in = [&](const Zone& z) { return x >= z.x && y >= z.y && x < z.x + z.w && y < z.y + z.h; };
            const auto found = std::ranges::find_if(g_zones, in);
            return found != g_zones.end() ? &*found : nullptr;
        }

        void read(DWORD now, bool anew)
        {
            const std::vector<QuestLog::Quest> open = QuestLog::open();
            std::map<int, Known> next;
            for (const QuestLog::Quest& q : open)
            {
                const auto was = g.open.find(q.index);
                const bool same = was != g.open.end() && was->second.quest.number == q.number;
                const DWORD since = anew ? 0 : same && was->second.said == q.now ? was->second.since : std::max<DWORD>(now, 1);
                g.news = g.news || (g.folded && since == now);
                next[q.index] = {q.now, since, q};
            }
            for (const auto& [index, known] : g.open)
            {
                const QuestLog::End end = anew || next.contains(index) ? QuestLog::End::Not : QuestLog::ended(index, known.quest.number);
                if (end != QuestLog::End::Not)
                {
                    g.done.push_back({known.quest, now, end == QuestLog::End::Failed});
                }
            }
            g.open = std::move(next);
        }

        // Where it lies, for who stands there.
        void lead(Row& r, double toColumn, double toRow, float column, float row)
        {
            const float dc = static_cast<float>(toColumn) + 0.5f - column, dr = static_cast<float>(toRow) + 0.5f - row;
            r.away = rounded(std::hypot(dc, dr));
            r.heading = static_cast<int>(std::lround(std::atan2((dc + dr) * 0.5f, dc - dr) / 6.2831853f * kHeadings) + kHeadings) % kHeadings;
        }

        Row rowOf(const QuestLog::Quest& q, float column, float row)
        {
            Row r;
            r.id = q.index;
            r.group = q.kind == QuestLog::Kind::Story ? Group::Story : Group::Side;
            r.title = q.title;
            r.goal = q.now.empty() ? q.goal : q.goal.empty() ? q.now : q.goal;
            r.followed = q.followed;
            if (q.placed)
            {
                lead(r, q.column, q.row, column, row);
            }
            return r;
        }

        void fold(bool folded)
        {
            g.folded = folded;
            g.news = false;
            WritePrivateProfileStringW(L"UI", L"QuestsFolded", folded ? L"1" : L"0", ConfigFile::path().c_str());
        }
    }

    int rounded(float away)
    {
        const int a = static_cast<int>(std::lround(away));
        return a < 100 ? (a + 2) / 5 * 5 : a < 1000 ? (a + 5) / 10 * 10 : (a + 50) / 100 * 100;
    }

    bool taken()
    {
        constexpr W kThere[] = {W::inventory, W::blacksmith, W::merchant, W::chest, W::master, W::cube, W::trade, W::horse, W::questbook, W::escapeMenu, W::purchase, W::networkInfo};
        // The map over the world leaves room beside it, but not on a narrow screen.
        const bool map = UiState::shown(W::overviewMap) && Resolution::width() * 10 < Resolution::height() * 16;
        return map || UiState::messageBox() || Steed::open() || std::ranges::any_of(kThere, [](W w) { return UiState::shown(w); });
    }

    void draw(const Shown& what, nvrhi::ITexture* target)
    {
        static Recording s_drawn;
        lay(what, s_drawn);
        Draw::play(s_drawn, target);
    }

    void frame()
    {
        Sacred::cObjectManager* const objects = wanted() && QuestLog::there() ? Sacred::cObjectManager::instance() : nullptr;
        const Sacred::cCreature* const hero = objects ? objects->hero() : nullptr;
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!hero || !proxy)
        {
            g.hero = nullptr;
            zones({});
            return;
        }
        const DWORD now = GetTickCount();
        const bool anew = hero != g.hero;
        if (!g.asked)
        {
            g.asked = true;
            g.folded = Config::ui.questsFolded;
        }
        if (anew)
        {
            g.hero = hero;
            g.done.clear();
            g.news = false;
        }
        if (anew || now - g.read > kReads)
        {
            g.read = now;
            read(now, anew);
        }
        std::erase_if(g.done, [&](const Gone& d) { return now - d.since > kDone; });
        const Happenings::All& going = Happenings::all();
        const Arrange::Place mine = Arrange::of(Arrange::Piece::Quests);
        if (taken() || !mine.shown || (g.open.empty() && g.done.empty() && std::ranges::none_of(going, [](const auto& h) { return h.has_value(); })))
        {
            zones({});
            g_clicked = kNothing;
            return;
        }
        if (const int clicked = g_clicked.exchange(kNothing); clicked == kHead)
        {
            fold(!g.folded);
        }
        else if (clicked >= 0 && QuestLog::follow(clicked))
        {
            g.read = now - kReads - 1;      // the mark goes over at once
            read(now, false);
        }

        Shown shown;
        shown.scale = Arrange::line() * mine.by;
        shown.x = mine.x;
        shown.y = mine.y;
        shown.high = (static_cast<float>(Resolution::height()) - mine.y) / shown.scale;
        shown.moved = mine.own && (std::abs(mine.x) > 4.0f || mine.side > 0.0f);
        shown.folded = g.folded;
        shown.news = g.news;
        {
            float x = 0.0f, y = 0.0f;
            UiCanvas::cursor(x, y);
            std::scoped_lock lock(g_lock);
            const Zone* const zone = zoneAt(x, y);
            shown.over = zone ? zone->id : kNothing;
        }
        const float column = hero->x / kTile, row = hero->y / kTile;
        for (const auto& [index, known] : g.open)
        {
            shown.rows.push_back(rowOf(known.quest, column, row));
            shown.rows.back().fresh = known.since && now - known.since < kFresh;
        }
        for (const Gone& d : g.done)
        {
            shown.rows.push_back(rowOf(d.quest, column, row));
            shown.rows.back().done = true;
            shown.rows.back().failed = d.failed;
        }
        for (size_t i = 0; i < going.size(); ++i)
        {
            if (const std::optional<Happenings::Happening>& h = going[i])
            {
                using End = Happenings::Happening::End;
                Row r;
                r.id = kEvents + static_cast<int>(i);
                r.group = Group::Event;
                r.title = h->title;
                r.goal = h->says;
                r.done = h->end != End::Not;
                r.failed = h->end == End::Bad;
                if (h->placed && !r.done)
                {
                    lead(r, h->column, h->row, column, row);
                }
                shown.rows.push_back(std::move(r));
            }
        }
        // The story, then the others: what was just done, the one that is followed, and the newest first.
        std::ranges::stable_sort(shown.rows, [](const Row& a, const Row& b) {
            return a.group != b.group ? a.group < b.group : a.done != b.done ? a.done : a.followed != b.followed ? a.followed : a.id > b.id;
        });
        if (!(shown == g.shown) || !Draw::good(g.drawn))
        {
            Words::use(Language::ofOurs(Language::ofTheWords()));
            g.zones = lay(shown, g.drawn);
            g.shown = std::move(shown);
        }
        zones(g.zones);
        proxy->syncBatch();
        DDrawRhi::over(proxy->real(), [](nvrhi::ITexture* target) { Draw::play(g.drawn, target); });
    }

    bool covers(int x, int y)
    {
        std::scoped_lock lock(g_lock);
        return zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f) != nullptr;
    }

    void click(int x, int y, bool left)
    {
        std::scoped_lock lock(g_lock);
        const Zone* const zone = zoneAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
        if (left && zone && zone->id != kNothing)
        {
            g_clicked = zone->id;
        }
    }
}
