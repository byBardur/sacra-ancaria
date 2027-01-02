#include "ui/panels/cards.h"
#include "fmt.h"
#include "game/arts.h"
#include "game/things.h"
#include "ui/panels/curves.h"
#include "ui/panels/lore.h"
#include <tuple>

namespace Panels::Cards
{
    namespace
    {
        using Style = Panels::Style;
        constexpr Style kPale = kText.in(Ink::Pale), kSmallPale = kSmall.in(Ink::Pale), kSmallHead = kSmall.in(Ink::Head);
        // The windows on the left end at the backpack's right edge.
        constexpr float kPackRight = 1230.0f;
        constexpr float kTallest = 1424.0f - kAside.y - 128.0f;         // of a card beside the backpack, without its foot: what lies in the sockets is told in short before it goes over that

        Room g_room;

        // Where the windows stand somewhere else a card may have no room there: the corner of all that is still to be drawn of it goes along.
        void settle(float x, float y, float w, float h)
        {
            if (g_room.wide <= 0.0f)
            {
                return;
            }
            const float gap = 8.0f * Draw::scale();
            const std::array<float, 4> b = Draw::onScreen(x, y, w, h);
            const float top = std::max(gap, std::min(b[1], g_room.high - gap - b[3]));
            const auto fits = [&](float at) {
                const bool lies = at < g_room.right - gap && at + b[2] > g_room.left + gap && top < g_room.bottom - gap && top + b[3] > g_room.top + gap;
                return !lies && at >= gap - 1.0f && at + b[2] <= g_room.wide - gap + 1.0f;
            };
            float left = std::max(gap, std::min(b[0], g_room.wide - gap - b[2]));
            for (const float at : {b[0], left, g_room.right + gap, g_room.left - gap - b[2]})
            {
                if (fits(at))
                {
                    left = at;
                    break;
                }
            }
            Draw::move(std::round(left - b[0]), std::round(top - b[1]));
        }

        void sheetOf(float x, float y, float w, float h)
        {
            settle(x, y, w, h);
            Draw::layer();
            Zones::add(Spot::Card, 0, x, y, w, h);
            hideFigures(x, y, w, h);
            Draw::leather(x + 6.0f, y + 6.0f, w - 12.0f, h - 12.0f);
            Draw::frame(Frame::Silver, x, y, w, h, true);
        }

        // Which of the four kinds of damage and resistance a label is of: by its shield alone (what an armour is made of) or by its word (what a weapon does, and what
        // a jewel gives to the thing it is set in); -1: of none.
        int kindOf(Source& source, const std::wstring& label)
        {
            for (int k = 0; k < 4; ++k)
            {
                if ((label.size() == 1 && label[0] == kResist + k) || label == source.word(Game::Physical + static_cast<uint32_t>(k)))
                {
                    return k;
                }
            }
            return -1;
        }

        Color inkOfKind(int kind)
        {
            constexpr Color kInks[] = {0xFFF2E6A8, 0xFFF29A6A, 0xFFA9BCFF, 0xFF9FDC8C};
            return kInks[kind];
        }

        // Those a thing is made of, the strongest first; of the weak ones beside it none.
        std::vector<int> kindsOf(Source& source, const Thing& t)
        {
            std::array<float, 4> much = {};
            for (const Line& l : t.lines)
            {
                float low = 0.0f, high = 0.0f;
                wchar_t unit = 0;
                if (const int k = kindOf(source, l.label); k >= 0 && number(l.value, low, high, unit) && !unit)
                {
                    much[static_cast<size_t>(k)] = std::max(much[static_cast<size_t>(k)], high);
                }
            }
            const float most = *std::max_element(much.begin(), much.end());
            std::vector<int> out;
            for (int k = 0; k < 4; ++k)
            {
                if (most > 0.0f && much[static_cast<size_t>(k)] >= most * 0.35f)
                {
                    out.push_back(k);
                }
            }
            std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return much[static_cast<size_t>(a)] > much[static_cast<size_t>(b)]; });
            return out;
        }

        // "Dottrina della spada - livello 3", what of it is known, and the shields of its kinds; a jewel's has the word too.
        std::wstring subtitle(const Thing& t, Source& source)
        {
            std::wstring s = t.sort;
            // A fish has no level that says anything.
            if (const std::wstring* level = t.value(source.word(Game::Level)); level && Things::of(t.type) < 0)
            {
                std::wstring l = Words::with(Word::Level, *level);
                // The level somebody has to have for it is another one than its own: with a chest for all heroes it may be for one who isn't here (a player's report, 1/1/2027).
                if (const std::wstring* from = t.value(source.word(Game::LowestLevel)); from && std::wcstol(from->c_str(), nullptr, 10) > 1)
                {
                    l += L" (" + Words::with(Word::LevelFrom, *from) + L")";
                }
                s += s.empty() ? Words::capital(l) : L" \u00B7 " + l;
            }
            const std::vector<int> kinds = kindsOf(source, t);
            for (size_t i = 0; i < kinds.size(); ++i)
            {
                s += i || s.empty() ? L"" : L" \u00B7 ";
                s += static_cast<wchar_t>(kResist + kinds[i]);
                if (kinds.size() == 1 && sortOf(t.kind) == Sort::Jewels)
                {
                    s += L" " + source.word(Game::Physical + static_cast<uint32_t>(kinds[i]));
                }
            }
            return s;
        }

        Color inkOf(int better)
        {
            return better > 0 ? Ink::Green : better < 0 ? Ink::Red : Ink::Pale;
        }

        // Of the label's colours those that say something: a bonus is blue there, what the hero can't do red.
        Color inkOf(const Line& l)
        {
            const uint32_t r = l.color >> 16 & 0xFF, g = l.color >> 8 & 0xFF, b = l.color & 0xFF;
            return b > g && b > r ? Ink::Green : r > g + 60 ? Ink::Red : Ink::White;
        }

        // The two inks of the game's bonuses, a little softer: blue for attack, defence, speed, skills and what comes back sooner; gold for stolen life, for what adds to
        // all damage or to every resistance, and for chances. The players know them by it (one of them missed it, 1/1/2027).
        Color inkOfBonus(Color game, Color else_)
        {
            const uint32_t rgb = game & 0xFFFFFFu;
            return rgb == 0x449BEAu ? Ink::Blue : rgb == 0xD8AB30u ? Ink::Gold : else_;
        }

        bool ofKind(const std::wstring& label)
        {
            return label.size() == 1 && label[0] >= kResist && label[0] < kResist + 4;
        }

        // One of the four kinds with its shield and its word.
        std::wstring labelOf(Source& source, const std::wstring& label)
        {
            if (label == L"As")        // what the game's English makes of the speed of an attack: "As: - 8.16%"
            {
                return L"Attack Speed";
            }
            const int kind = kindOf(source, label);
            return kind < 0 ? label : std::wstring(1, static_cast<wchar_t>(kResist + kind)) + L" " + source.word(Game::Physical + static_cast<uint32_t>(kind));
        }

        // ... and in its colour.
        Color inkOfLabel(Source& source, const std::wstring& label, Color else_)
        {
            const int kind = kindOf(source, label);
            return kind < 0 ? else_ : inkOfKind(kind);
        }
        Color inkOfLabel(Source& source, const Line& l, Color else_) { return inkOfLabel(source, l.label, inkOfBonus(l.color, else_)); }

        std::vector<std::wstring> leftOut(Source& source)
        {
            return {source.word(Game::Price), source.word(Game::Level), source.word(Game::LowestLevel)};
        }

        struct Text
        {
            std::wstring text;
            Color color;
        };

        // What of a label is no number to compare: "Danno armi Fisico: +36% Destrezza", sentences. A line that is a little too long is drawn smaller
        // (Draw::fit, where it is drawn): its last word would stand on a line of its own.
        std::vector<Text> others(Source& source, const Thing& t, const std::vector<std::wstring>& skip, const std::vector<Row>& rows, const Style& style, float room)
        {
            std::vector<Text> out;
            for (const Line& l : t.lines)
            {
                // The price has a place of its own. Were it ever written in a way that isn't understood here, the game's line for it stays.
                const bool unread = t.price < 0 && l.label == source.word(Game::Price);
                if ((std::find(skip.begin(), skip.end(), l.label) != skip.end() && !unread) ||
                    std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return !l.value.empty() && r.label == l.label && (r.mine == l.value || r.other == l.value); }))
                {
                    continue;
                }
                const Color bonus = inkOfBonus(l.color, 0);
                const bool good = l.value.empty() && !bonus && inkOf(l) == Ink::Green;     // a sentence in another blue: what a fish is good for
                const Color color = good ? Ink::Green : l.value.empty() ? (bonus ? bonus : Ink::Pale) : inkOfLabel(source, l, Ink::Soft);
                std::wstring all = l.value.empty() ? l.label : labelOf(source, l.label) + L": " + l.value;
                all.erase(std::unique(all.begin(), all.end(), [](wchar_t a, wchar_t b) { return a == L' ' && b == L' '; }), all.end());     // "+12%  a  Attacco"
                for (std::wstring& s : Draw::wide(all, style) <= room * 1.12f ? std::vector<std::wstring>{all} : Draw::wrap(all, style, room))
                {
                    out.push_back({std::move(s), color});
                }
            }
            return out;
        }

        // What lies in its sockets, one below the other: the picture, what it is called, and what of the numbers of the whole comes from it.
        struct Within
        {
            struct One
            {
                const Inside* what;                 // null: all of them, by their names alone
                std::wstring name;                  // together with what it adds if that goes on one line
                std::vector<std::wstring> adds;
                float high;
            };
            std::vector<One> all;
            float high = 0.0f;                      // with the head of it; 0: nothing is in there
        };
        constexpr float kInside = 42.0f, kInsideHead = 36.0f;       // the picture, the head
        constexpr Style kInsideText = kSmall.at(24.0f, 29.0f);

        // One after the other as far as the room goes; what one of them says is only torn where it doesn't fit on a line of its own.
        std::vector<std::wstring> flowed(const std::vector<std::wstring>& parts, const Style& style, float room)
        {
            std::vector<std::wstring> out;
            for (const std::wstring& part : parts)
            {
                if (!out.empty() && Draw::wide(out.back() + L" \u00B7 " + part, style) <= room)
                {
                    out.back() += L" \u00B7 " + part;
                    continue;
                }
                for (std::wstring& s : Draw::wide(part, style) <= room * 1.06f ? std::vector<std::wstring>{part} : Draw::wrap(part, style, room))
                {
                    out.push_back(std::move(s));
                }
            }
            return out;
        }

        // `brief`: only what they are called, one after the other; for what would not fit on the screen.
        Within within(Source& source, const Thing& t, float room, bool brief = false)
        {
            Within out;
            if (brief && !t.inside.empty())
            {
                std::vector<std::wstring> names;
                for (const Inside& i : t.inside)
                {
                    names.push_back(i.name.empty() ? std::wstring(L"\u2026") : i.name);
                }
                std::vector<std::wstring> lines = flowed(names, kInsideText, room);
                Within::One one = {nullptr, std::move(lines.front()), {std::make_move_iterator(lines.begin() + 1), std::make_move_iterator(lines.end())}, 0.0f};
                one.high = 29.0f * static_cast<float>(1 + one.adds.size());
                out.high = kInsideHead + one.high + 6.0f;
                out.all.push_back(std::move(one));
                return out;
            }
            const std::vector<std::wstring> skip = leftOut(source);
            const float along = room - kInside - 12.0f;
            std::vector<std::vector<std::wstring>> adds;
            bool short_ = true;             // every one of them fits on a line together with its name; if not, all of them have theirs below
            for (const Inside& i : t.inside)
            {
                std::vector<std::wstring>& its = adds.emplace_back();
                std::wstring both = i.name;
                for (const Line& l : i.lines)
                {
                    if (std::find(skip.begin(), skip.end(), l.label) != skip.end())
                    {
                        continue;
                    }
                    std::wstring says = l.value.empty() ? l.label : labelOf(source, l.label) + L": " + l.value;
                    says.erase(std::unique(says.begin(), says.end(), [](wchar_t a, wchar_t b) { return a == L' ' && b == L' '; }), says.end());
                    if (const Color bonus = inkOfBonus(l.color, 0))
                    {
                        says = (bonus == Ink::Blue ? kInkBlue : kInkGold) + says + kInkOwn;
                    }
                    both += (both.empty() ? L"" : L" \u00B7 ") + says;
                    its.push_back(std::move(says));
                }
                short_ = short_ && Draw::wide(both, kInsideText) <= along;
            }
            for (size_t i = 0; i < t.inside.size(); ++i)
            {
                Within::One one = {&t.inside[i], t.inside[i].name, {}, kInside};
                if (short_ || one.name.empty())
                {
                    adds[i].insert(adds[i].begin(), std::move(one.name));
                    adds[i].erase(std::remove(adds[i].begin(), adds[i].end(), std::wstring()), adds[i].end());
                    std::vector<std::wstring> lines = flowed(adds[i], kInsideText, along);
                    one.name = lines.empty() ? std::wstring() : std::move(lines.front());
                    one.adds.assign(std::make_move_iterator(lines.begin() + (lines.empty() ? 0 : 1)), std::make_move_iterator(lines.end()));
                }
                else
                {
                    one.adds = flowed(adds[i], kInsideText, along);
                }
                one.high = std::max(kInside, 29.0f * static_cast<float>(1 + one.adds.size()));
                out.high += one.high + 6.0f;
                out.all.push_back(std::move(one));
            }
            out.high += out.all.empty() ? 0.0f : kInsideHead;
            return out;
        }

        void drawWithin(const Within& in, std::wstring_view head, float x, float y, float room)
        {
            Draw::text(head, x, y, Draw::fit(head, kSmallHead, room));
            y += kInsideHead;
            for (const Within::One& one : in.all)
            {
                const float at = one.what ? x + kInside + 12.0f : x, along = x + room - at;
                if (one.what)
                {
                    Thing shown;
                    shown.type = one.what->type;
                    shown.kind = one.what->kind;
                    shown.wide = one.what->wide;
                    shown.high = one.what->high;
                    figure(shown, x, y + (one.high - kInside) * 0.5f, kInside, kInside);
                }
                float next = y + std::max((one.high - 29.0f * static_cast<float>(1 + one.adds.size())) * 0.5f, 0.0f);
                Draw::text(one.name, at, next, Draw::fit(one.name, kInsideText.in(Ink::Soft), along));
                for (const std::wstring& s : one.adds)
                {
                    next += 29.0f;
                    Draw::text(s, at, next, Draw::fit(s, kInsideText.in(one.what ? Ink::Pale : Ink::Soft), along));
                }
                y += one.high + 6.0f;
            }
        }

        // What two things side by side are called, and what of them is told.
        struct Sides
        {
            const wchar_t *mine, *other, *none;     // over each of them; when there is no other
            bool figures = true;
            std::wstring less;                      // the line of which less is better
            std::vector<std::wstring> whole;        // the lines that are too long for a column: they go across
            bool buys = true;                       // the right button buys it
            bool alone = false;                     // there is no other, and nothing to be said of that: one head over all of it
            bool framed = true;                     // on leather of its own
        };

        void header(Source& source, const Thing& t, const wchar_t* head, bool figured, float x, float y, float w)
        {
            const float at = figured ? y + 160.0f : y + 56.0f;
            Draw::textCenter(head, x, y + 22.0f, w, Draw::fit(head, kSmallHead, w));
            if (figured)
            {
                figure(t, x + 10.0f, y + 55.0f, w - 20.0f, 105.0f);         // clear of the word over it: a lance fills all of its place
            }
            Draw::textCenter(t.name, x - 6.0f, at, w + 12.0f, Draw::fit(t.name, kTitle.in(t.color), w - 4.0f));
            const std::wstring sub = subtitle(t, source);
            Draw::textCenter(sub, x, at + 39.0f, w, Draw::fit(sub, kSmallPale, w - 14.0f));
        }

        const wchar_t* useWord(const Thing& t)
        {
            return Words::of(t.kind == Kind::HorseArmor ? Word::PutOnMount : sortOf(t.kind) == Sort::Weapons ? Word::Wield : Word::PutOn);
        }

        // The price of a thing, and what stays of the hero's gold.
        void priceLines(Source& source, const Thing& t, bool buys, float x, float y, float w)
        {
            // Large, and red where the gold isn't enough, as the game wrote it: at the foot of a long card it was overlooked.
            const Hero* hero = source.hero();
            const bool lacks = hero && hero->gold >= 0 && hero->gold < t.price;
            const Style large = kText.at(42.0f, 48.0f).in(lacks ? Ink::Red : Ink::Yellow);
            const std::wstring price = source.word(Game::Price) + L" " + std::to_wstring(t.price);
            Draw::fill(x + 26.0f, y + 1.0f, w - 52.0f, 53.0f, lacks ? 0x2CFF5030 : 0x26FFC850);
            Draw::text(price, x + 30.0f, y + 3.0f, large);
            if (hero && hero->gold >= 0)
            {
                const int left = hero->gold - t.price;
                const std::wstring s = Words::with(left >= 0 ? Word::GoldLeft : Word::GoldShort, std::to_wstring(hero->gold), std::to_wstring(std::abs(left)));
                const float from = 50.0f + Draw::wide(price, large);
                Draw::textRight(s, x + from, y + 12.0f, w - 32.0f - from, Draw::fit(s, kText.in(left >= 0 ? Ink::Green : Ink::Red), w - 32.0f - from));
                if (buys || left < 0)
                {
                    const std::wstring worth = t.worth >= 0 ? Words::with(Word::WorthOf, std::to_wstring(t.worth)) : std::wstring();
                    const float right = worth.empty() ? 0.0f : Draw::wide(worth, kSmall) + 16.0f;
                    const wchar_t* const says = Words::of(left >= 0 ? Word::BuyNow : Word::NotEnough);
                    Draw::text(says, x + 30.0f, y + 56.0f, Draw::fit(says, kSmallPale, w - 62.0f - right));
                    Draw::textRight(worth, x + w * 0.5f, y + 56.0f, w * 0.5f - 32.0f, kSmall.in(Ink::Amber));
                }
            }
        }

        // What a merchant gives for it; for a hero who has learned to trade, what it is worth, too.
        std::wstring sellsFor(const Thing& t)
        {
            return t.price < 0 ? std::wstring() : Words::with(Word::SellsFor, std::to_wstring(t.price)) +
                (t.worth < 0 ? std::wstring() : L" \u00B7 " + Words::with(Word::WorthOf, std::to_wstring(t.worth)));
        }

        // What the right button does to it in the backpack, and what a merchant gives.
        void footLines(const Thing& t, Word where, float x, float y, float w)
        {
            const std::wstring sells = sellsFor(t);
            const float room = w - 80.0f - Draw::wide(sells, kSmall);
            const std::wstring use = where == Word::InPack ? useWord(t) : L"";
            Draw::text(use, x + 30.0f, y, Draw::fit(use, kSmallPale, room));
            Draw::textRight(sells, x + 30.0f, y, w - 60.0f, Draw::fit(sells, kSmall.in(Ink::Amber), w - 60.0f));
        }

        // The free sockets of two things, as a line of what is compared; without a label: neither has any.
        Row freeSlots(const Thing& t, const Thing* other)
        {
            Row r;
            if (const int mine = t.socketsFree(), its = other ? other->socketsFree() : 0; mine || its)
            {
                r.label = Words::of(Word::FreeSlots);
                r.mine = t.socketCount() ? std::to_wstring(mine) : std::wstring();
                r.other = other && other->socketCount() ? std::to_wstring(its) : std::wstring();
                r.change = mine == its ? std::wstring(L"=") : (mine > its ? L"+" : L"\u2212") + std::to_wstring(std::abs(mine - its));
                r.better = mine > its ? 1 : mine < its ? -1 : 0;
            }
            return r;
        }

        // Two things side by side. `measure`: only says how tall it is.
        float pair(Source& source, const Thing& t, const Thing* other, Word where, const Sides& sides, float x, float y, float w, bool measure)
        {
            const bool sale = where == Word::OnSale;
            const float top = sides.figures ? 248.0f : 144.0f;      // of the table
            const float cw = sides.alone ? w - 60.0f : (w - 76.0f) * 0.5f, right = x + w * 0.5f + 8.0f;
            std::vector<std::wstring> skip = leftOut(source);
            // What goes across: its own, and the other's if that isn't the same.
            std::vector<std::pair<std::wstring, std::wstring>> across;
            for (const std::wstring& whole : sides.whole)
            {
                const std::wstring *mine = t.value(whole), *its = other ? other->value(whole) : nullptr;
                if (mine)
                {
                    across.emplace_back(whole, *mine);
                }
                if (its && (!mine || *its != *mine))
                {
                    across.emplace_back(sides.other, *its);
                }
                skip.push_back(whole);
            }
            std::vector<Row> rows = compare(t, other, skip, sides.less);
            // Those with something in them aren't told: what that gives is in the numbers above.
            if (Row r = freeSlots(t, other); !r.label.empty())
            {
                rows.push_back(std::move(r));
            }
            // Numbers in the table, words below it.
            std::vector<Row> table;
            for (Row& r : rows)
            {
                if (!r.change.empty() || (!r.mine.empty() && !r.other.empty() && r.mine.size() < 9 && r.other.size() < 9))
                {
                    table.push_back(r);
                }
            }
            // Too many: what only one of them has goes below, each under its own name.
            const bool many = table.size() > 9;
            if (many)
            {
                std::erase_if(table, [](const Row& r) { return r.mine.empty() || r.other.empty(); });
            }
            std::vector<Draw::Label> labels;
            float rowsHigh = static_cast<float>(across.size()) * 36.0f;
            for (const Row& r : table)
            {
                labels.push_back(Draw::label(labelOf(source, r.label), kPale.in(inkOfLabel(source, r.label, inkOfBonus(r.color, Ink::Pale))), w - (sides.alone ? 30.0f : 276.0f) - 30.0f - 112.0f));
                rowsHigh += 36.0f + labels.back().more;
            }
            const Style small = kSmall.at(24.0f, 29.0f);
            const std::vector<Text> its = other ? others(source, *other, skip, table, small, cw) : std::vector<Text>();
            const float mineWide = its.empty() ? w - 60.0f : cw;
            const std::vector<Text> mine = others(source, t, skip, table, small, mineWide);
            const float textHigh = static_cast<float>(std::max(mine.size(), its.size())) * 29.0f;
            // Before the smith a thing shows its sockets itself.
            const bool inside = sides.framed && sides.figures;
            Within in = inside ? within(source, t, w - 60.0f) : Within(), itsIn = other && inside ? within(source, *other, w - 60.0f) : Within();
            const float below = y + top + rowsHigh, inner = below + (textHigh > 0.0f ? textHigh + 14.0f : 0.0f);
            const auto end = [&] { return inner + (in.high > 0.0f ? in.high + 14.0f : 0.0f) + (itsIn.high > 0.0f ? itsIn.high + 14.0f : 0.0f); };
            if (other && inside && end() - y > kTallest)
            {
                itsIn = within(source, *other, w - 60.0f, true);
            }
            if (inside && end() - y > kTallest)
            {
                in = within(source, t, w - 60.0f, true);
            }
            const float foots = end();
            const Hero* hero = source.hero();
            const bool says = sides.buys || (hero && hero->gold >= 0 && hero->gold < t.price);      // below the price
            // What the smith has before him says another price than it brings.
            const bool foot = where == Word::InPack || ((where == Word::InChest || where == Word::InBags) && t.price >= 0);
            const float high = foots - y + (sale && t.price >= 0 ? says ? 128.0f : 88.0f : foot ? 72.0f : 24.0f);
            if (measure)
            {
                return high;
            }
            if (sides.framed)
            {
                sheetOf(x, y, w, high);
            }
            header(source, t, sides.mine, sides.figures, x + 30.0f, y, cw);
            if (other)
            {
                header(source, *other, sides.other, sides.figures, right, y, cw);
            }
            else if (!sides.alone)
            {
                Draw::textCenter(sides.other, right, y + 22.0f, cw, Draw::fit(sides.other, kSmallHead, cw));
                Draw::textCenter(sides.none, right, y + (sides.figures ? 116.0f : 72.0f), cw, Draw::fit(sides.none, kSmallPale, cw));
            }
            if (!sides.alone)
            {
                Draw::ruleDown(x + w * 0.5f - 1.0f, y + 26.0f, top - 48.0f);
            }
            Draw::rule(x + 26.0f, y + top - 12.0f, w - 52.0f);
            const float edge = x + w - 30.0f, edgeMine = sides.alone ? edge : x + w - 276.0f, edgeOther = x + w - 156.0f;
            float next = y + top;
            for (size_t i = 0; i < table.size(); ++i)
            {
                const Row& r = table[i];
                Draw::text(labels[i], x + 30.0f, next);
                const float at = next + labels[i].more * 0.5f;
                next += 36.0f + labels[i].more;
                // Nothing to be compared with: its own numbers alone. A thing to wear is beside bare skin.
                const bool two = other || sides.figures;
                const std::wstring a = r.mine.empty() ? L"\u2014" : r.mine, b = !two ? L"" : r.other.empty() ? L"\u2014" : r.other;
                Draw::textRight(a, edgeMine - 110.0f, at, 110.0f, Draw::fit(a, kText, 112.0f));
                Draw::textRight(b, edgeOther - 110.0f, at, 110.0f, Draw::fit(b, kText, 112.0f));
                if (two)
                {
                    Draw::textRight(r.change, edge - 122.0f, at, 122.0f, Draw::fit(r.change, kText.in(inkOf(r.better)), 108.0f));      // clear of the number before it
                }
            }
            for (size_t i = 0; i < across.size(); ++i)
            {
                const float at = next + static_cast<float>(i) * 36.0f;
                const float room = w - 80.0f - std::min(Draw::wide(across[i].second, kText), w * 0.6f);
                Draw::text(across[i].first, x + 30.0f, at, Draw::fit(across[i].first, kPale, room));
                Draw::textRight(across[i].second, x + w * 0.4f - 30.0f, at, w * 0.6f, Draw::fit(across[i].second, kText, w * 0.6f));
            }
            if (sides.framed || textHigh > 0.0f)
            {
                Draw::rule(x + 26.0f, below + 6.0f, w - 52.0f);
            }
            if (!mine.empty() && !its.empty())
            {
                Draw::ruleDown(x + w * 0.5f - 1.0f, below + 17.0f, textHigh - 2.0f);        // whose words they are: "Two-handed" is the bow's, not the dagger's
            }
            for (const auto& [column, room, texts] : {std::tuple{x + 30.0f, mineWide, &mine}, {right, cw, &its}})
            {
                for (size_t i = 0; i < texts->size(); ++i)
                {
                    const auto& [words, color] = (*texts)[i];
                    Draw::text(words, column, below + 15.0f + static_cast<float>(i) * 29.0f, Draw::fit(words, small.in(color), room));
                }
            }
            float inAt = inner;
            for (const auto& [what, whose] : {std::pair{&in, std::wstring(Words::of(Word::InSlots))}, {&itsIn, std::wstring(sides.other) + L" \u00B7 " + Words::lower(Words::of(Word::InSlots))}})
            {
                if (what->high > 0.0f)
                {
                    if (inAt > below)
                    {
                        Draw::rule(x + 26.0f, inAt + 6.0f, w - 52.0f);      // where nothing is above it the table has one already
                    }
                    drawWithin(*what, whose, x + 30.0f, inAt + 14.0f, w - 60.0f);
                    inAt += what->high + 14.0f;
                }
            }
            if (sale && t.price >= 0)
            {
                if (textHigh > 0.0f || foots > inner)
                {
                    Draw::rule(x + 26.0f, foots + 8.0f, w - 52.0f);
                }
                priceLines(source, t, sides.buys, x, foots + 8.0f, w);
            }
            else if (foot)
            {
                footLines(t, where, x, foots + 16.0f, w);
            }
            return high;
        }

        // A ring or an amulet for which no place is free: it takes the place of one of those he wears, and under each of them stands what that would change.
        float several(Source& source, const Thing& t, const std::vector<const Thing*>& worn, Word where, float x, float y, float w, bool measure)
        {
            const bool sale = where == Word::OnSale;
            const float at = x + 176.0f, room = w - 206.0f, from = x + 104.0f, along = w - 134.0f;
            const Style body = kText.at(26.0f, 32.0f), small = kSmall.at(24.0f, 29.0f);
            std::vector<std::wstring> skip = leftOut(source);
            skip.push_back(source.word(Game::RightToUse));          // the card says it itself, or there it buys
            // Its own: the numbers beside their words, then what is no number.
            std::vector<const Line*> values;
            std::vector<Text> texts;
            for (const Line& l : t.lines)
            {
                if (std::find(skip.begin(), skip.end(), l.label) != skip.end())
                {
                    continue;
                }
                if (!l.value.empty())
                {
                    values.push_back(&l);
                }
                else
                {
                    for (std::wstring& s : Draw::wrap(l.label, small, room))
                    {
                        texts.push_back({std::move(s), inkOfBonus(l.color, Ink::Pale)});
                    }
                }
            }
            if (t.socketCount())
            {
                texts.insert(texts.begin(), {std::wstring(Words::of(Word::FreeSlots)) + L": " + std::to_wstring(t.socketsFree()), Ink::Soft});
            }
            const float own = static_cast<float>(values.size()) * 32.0f + static_cast<float>(texts.size()) * 29.0f;
            const float head = std::max(142.0f + own + 12.0f, 196.0f);
            // What each of them loses or gains, one beside the other for as long as the line has room.
            struct Said
            {
                std::wstring label, change;
                Color color, of;
                float x, wide;
                int line;
            };
            struct Other
            {
                const Thing* thing;
                std::vector<Said> said;
                int lines = 0;
                float high = 0.0f;
            };
            std::vector<Other> others;
            float high = head + 44.0f;
            for (const Thing* const other : worn)
            {
                Other o{other};
                std::vector<Row> rows = compare(t, other, skip);
                if (Row r = freeSlots(t, other); !r.label.empty())
                {
                    rows.push_back(std::move(r));
                }
                float next = 0.0f;
                const auto add = [&](std::wstring label, std::wstring change, Color color, Color of = Ink::Pale) {
                    const float wide = std::min(Draw::wide(label, small) + (change.empty() ? 0.0f : 8.0f + Draw::wide(change, small)), along);
                    if (next > 0.0f && next + wide > along)
                    {
                        next = 0.0f;
                        ++o.lines;
                    }
                    o.said.push_back({std::move(label), std::move(change), color, of, next, wide, o.lines});
                    next += wide + 26.0f;
                };
                for (const Row& r : rows)
                {
                    if (r.better)
                    {
                        add(labelOf(source, r.label), r.change, inkOf(r.better), inkOfLabel(source, r.label, inkOfBonus(r.color, Ink::Pale)));
                    }
                }
                // What only the worn one says in words goes with it.
                for (const Line& l : other->lines)
                {
                    float low = 0.0f, most = 0.0f;
                    wchar_t unit = 0;
                    if (!l.value.empty() && !number(l.value, low, most, unit) && !t.value(l.label) && std::find(skip.begin(), skip.end(), l.label) == skip.end())
                    {
                        add(labelOf(source, l.label) + L": " + l.value, {}, Ink::Pale, inkOfLabel(source, l, Ink::Pale));
                    }
                }
                if (o.said.empty())
                {
                    add(L"=", {}, Ink::Pale);
                }
                ++o.lines;
                o.high = std::max(76.0f, 40.0f + static_cast<float>(o.lines) * 29.0f + 10.0f);
                high += o.high;
                others.push_back(std::move(o));
            }
            const float foots = high;
            const bool foot = where == Word::InPack || ((where == Word::InChest || where == Word::InBags) && t.price >= 0);
            high += sale && t.price >= 0 ? 128.0f : foot ? 72.0f : 20.0f;
            if (measure)
            {
                return high;
            }
            sheetOf(x, y, w, high);
            figure(t, x + 16.0f, y + 36.0f, 152.0f, 132.0f);
            Draw::text(Words::of(where), at, y + 22.0f, Draw::fit(Words::of(where), kSmallHead, room));
            Draw::text(t.name, at, y + 52.0f, Draw::fit(t.name, kTitle.in(t.color), room));
            const std::wstring sub = subtitle(t, source);
            Draw::text(sub, at, y + 92.0f, Draw::fit(sub, kSmallPale, room));
            Draw::rule(at, y + 128.0f, room);
            float next = y + 138.0f;
            for (const Line* const l : values)
            {
                const float wide = std::min(Draw::wide(l->value, body), room * 0.5f);
                const std::wstring label = labelOf(source, l->label);
                Draw::text(label, at, next, Draw::fit(label, body.in(inkOfLabel(source, *l, Ink::Pale)), room - wide - 12.0f));
                Draw::textRight(l->value, at + room * 0.5f, next, room * 0.5f, Draw::fit(l->value, body.in(inkOfBonus(l->color, body.color)), room * 0.5f));
                next += 32.0f;
            }
            for (const Text& s : texts)
            {
                Draw::text(s.text, at, next, Draw::fit(s.text, small.in(s.color), room));
                next += 29.0f;
            }
            next = y + head;
            Draw::rule(x + 26.0f, next, w - 52.0f);
            Draw::text(Words::of(Word::InPlaceOf), x + 30.0f, next + 10.0f, kSmallHead);
            next += 44.0f;
            for (const Other& o : others)
            {
                figure(*o.thing, x + 26.0f, next, 64.0f, 64.0f);
                Draw::text(o.thing->name, from, next, Draw::fit(o.thing->name, kText.at(27.0f, 34.0f).in(o.thing->color), along));
                for (const Said& s : o.said)
                {
                    const float top = next + 36.0f + static_cast<float>(s.line) * 29.0f, change = Draw::wide(s.change, small);
                    Draw::text(s.label, from + s.x, top, Draw::fit(s.label, small.in(s.of), s.wide - (s.change.empty() ? 0.0f : change + 8.0f)));
                    Draw::textRight(s.change, from + s.x, top, s.wide, small.in(s.color));
                }
                next += o.high;
            }
            if (sale && t.price >= 0)
            {
                Draw::rule(x + 26.0f, y + foots, w - 52.0f);
                priceLines(source, t, true, x, y + foots, w);
            }
            else if (foot)
            {
                Draw::rule(x + 26.0f, y + foots, w - 52.0f);
                footLines(t, where, x, y + foots + 16.0f, w);
            }
            return high;
        }

        // A thing that is not worn, or one this hero can't use. Before the smith or the master the right button doesn't use it, and nobody buys it.
        float alone(Source& source, const Thing& t, Word where, const wchar_t* says, float x, float y, float w, bool measure)
        {
            const bool sale = where == Word::OnSale, laid = where == Word::AtSmith;
            const float at = x + 176.0f, room = w - 206.0f;
            const Style body = kText.at(26.0f, 32.0f);
            std::vector<std::wstring> skip = leftOut(source);
            if (sale || laid)
            {
                skip.push_back(source.word(Game::RightToUse));      // there it buys
            }
            if (laid)
            {
                skip.push_back(source.word(Game::RightToLearn));
            }
            std::vector<Text> texts = others(source, t, skip, {}, body, room);
            if (!t.usable)
            {
                // Only too high for him yet: from which level on it isn't, as the game says it. "Your hero can't use it" was read as never (a player's report, 2/1/2027).
                const std::wstring* const from = t.early ? t.value(source.word(Game::LowestLevel)) : nullptr;
                std::vector<Text> no;
                for (std::wstring& s : Draw::wrap(from ? source.word(Game::LowestLevel) + L": " + *from : std::wstring(Words::of(Word::NotYours)), body, room))
                {
                    no.push_back({std::move(s), Ink::Red});
                }
                texts.insert(texts.begin(), no.begin(), no.end());
            }
            const std::wstring sub = subtitle(t, source);
            const bool price = t.price >= 0 && !laid;
            const float head = sub.empty() ? 84.0f : 108.0f, textHigh = static_cast<float>(texts.size()) * 32.0f;
            Within in = within(source, t, w - 60.0f);
            // Below the picture as well.
            const float inAt = std::max(head + 12.0f + textHigh + 4.0f, in.high > 0.0f ? 172.0f : 0.0f);
            if (inAt + in.high > kTallest)
            {
                in = within(source, t, w - 60.0f, true);
            }
            // The line over the price goes below the picture too.
            const float foot = std::max(inAt + (in.high > 0.0f ? in.high + 14.0f : 0.0f), sale && price ? 172.0f : 0.0f);
            const float high = std::max(196.0f, foot + (sale ? price ? 122.0f : 26.0f : price ? 58.0f : 26.0f) + (says ? 32.0f : 0.0f));
            if (measure)
            {
                return high;
            }
            sheetOf(x, y, w, high);
            figure(t, x + 16.0f, y + 30.0f, 152.0f, 132.0f);
            Draw::text(t.name, at, y + 32.0f, Draw::fit(t.name, kTitle.in(t.color), room));
            Draw::text(sub, at, y + 72.0f, Draw::fit(sub, kSmallPale, room));
            Draw::rule(at, y + head, room);
            for (size_t i = 0; i < texts.size(); ++i)
            {
                Draw::text(texts[i].text, at, y + head + 12.0f + static_cast<float>(i) * 32.0f, Draw::fit(texts[i].text, body.in(texts[i].color), room));
            }
            if (in.high > 0.0f)
            {
                Draw::rule(x + 26.0f, y + inAt + 4.0f, w - 52.0f);
                drawWithin(in, Words::of(Word::InSlots), x + 30.0f, y + inAt + 12.0f, w - 60.0f);
            }
            if (sale && price)
            {
                Draw::rule(x + 26.0f, y + foot + 2.0f, w - 52.0f);
                priceLines(source, t, true, x, y + foot + 2.0f, w);
            }
            else if (price)
            {
                Draw::text(sellsFor(t), at, y + foot + 2.0f, Draw::fit(sellsFor(t), kSmall.in(Ink::Amber), room));
            }
            if (says)
            {
                Draw::text(says, at, y + foot + (price ? 34.0f : 2.0f), Draw::fit(says, kSmallHead, room));
            }
            return high;
        }

        void bookLink(Spot spot, int id, float x, float y)
        {
            const wchar_t* s = Words::of(Word::InBook);
            const float w = Draw::wide(s, kSmallPale);
            Draw::piece(Piece::Booklet, x - w - 34.0f, y + 3.0f);
            Draw::text(s, x - w, y, kSmallPale);
            Zones::add(spot, id, x - w - 42.0f, y - 6.0f, w + 50.0f, 40.0f);
        }
    }

    namespace
    {
        bool g_plain = false;

        // What the game itself writes of it, line by line in its colours, and its sockets below. `w`: comes out as wide as it is.
        float ofTheGame(const Thing& t, float x, float y, float& w, bool measure)
        {
            constexpr Style style = kText.at(29.0f, 37.0f);
            constexpr float kMost = 640.0f, kSocket = 58.0f;
            std::vector<std::vector<Run>> lines;
            for (std::vector<Run>& line : runs(t.label))
            {
                std::wstring all;
                for (const Run& r : line)
                {
                    all += r.text;
                }
                if (Draw::wide(all, style) <= kMost)
                {
                    lines.push_back(std::move(line));
                    continue;
                }
                const Color color = line.back().color;
                for (std::wstring& s : Draw::wrap(all, style, kMost))
                {
                    lines.push_back({{std::move(s), color}});
                }
            }
            const int sockets = t.socketCount();
            float wide = 200.0f;
            for (const std::vector<Run>& line : lines)
            {
                float along = 0.0f;
                for (const Run& r : line)
                {
                    along += Draw::wide(r.text, style);
                }
                wide = std::max(wide, along);
            }
            w = std::max(wide, static_cast<float>(sockets) * (kSocket + 8.0f)) + 60.0f;
            const float high = 48.0f + static_cast<float>(lines.size()) * style.line + (sockets ? kSocket + 12.0f : 0.0f);
            if (measure)
            {
                return high;
            }
            settle(x, y, w, high);
            Draw::layer();
            Zones::add(Spot::Card, 0, x, y, w, high);
            hideFigures(x, y, w, high);
            Draw::fill(x + 6.0f, y + 6.0f, w - 12.0f, high - 12.0f, 0xE60C0C0E);
            Draw::frame(Frame::Silver, x, y, w, high, true);
            float next = y + 24.0f;
            for (const std::vector<Run>& line : lines)
            {
                float pen = x + 30.0f;
                for (const Run& r : line)
                {
                    Draw::text(r.text, pen, next, style.in(isImage(r.text[0]) ? Ink::White : r.color));
                    pen += Draw::wide(r.text, style);
                }
                next += style.line;
            }
            for (int i = 0; i < sockets; ++i)
            {
                constexpr Color kMetal[] = {0xC0B8571C, 0xC0B4B8C4, 0xC0E2B83C};
                const float left = x + 30.0f + static_cast<float>(i) * (kSocket + 8.0f), top = next + 8.0f;
                Draw::fill(left, top, kSocket, kSocket, kMetal[std::clamp<int>(t.sockets[static_cast<size_t>(i)], 1, 3) - 1]);
                if (static_cast<size_t>(i) < t.inside.size())
                {
                    Thing shown;
                    shown.type = t.inside[static_cast<size_t>(i)].type;
                    shown.kind = t.inside[static_cast<size_t>(i)].kind;
                    shown.wide = t.inside[static_cast<size_t>(i)].wide;
                    shown.high = t.inside[static_cast<size_t>(i)].high;
                    figure(shown, left + 2.0f, top + 2.0f, kSocket - 4.0f, kSocket - 4.0f);
                }
            }
            return high;
        }
    }

    void plain(bool on) { g_plain = on; }
    void within(const Room& room) { g_room = room; }

    void thing(Source& source, const Thing& t, Word where, Place at, const wchar_t* says)
    {
        if (g_plain && !t.label.empty())
        {
            float w = 0.0f;
            const float high = ofTheGame(t, 0.0f, 0.0f, w, true);
            const bool over = at.up && high <= at.y - at.top;
            ofTheGame(t, over ? std::clamp(at.x, 8.0f, kPackRight - w) : kAside.x, over ? at.y - high : kAside.y, w, false);
            return;
        }
        const bool aside = !at.up;
        const bool pairs = Panels::worn(t.kind) && t.usable;
        const Thing* const other = pairs ? source.rival(t) : nullptr;
        const std::vector<const Thing*> all = pairs && other ? source.rivals(t) : std::vector<const Thing*>();
        const bool his = t.kind == Kind::HorseArmor;     // beside what his mount wears
        const Sides sides = {Words::of(where), Words::of(his ? Word::YourMount : Word::Worn),
            Words::of(his && !source.horse(0) ? Word::NoMount : Word::NothingWorn), true, {}, {}, true};
        const auto draw = [&](float x, float y, float w, bool measure) {
            return all.size() > 1 ? several(source, t, all, where, x, y, w, measure) : pairs ? pair(source, t, other, where, sides, x, y, w, measure) : alone(source, t, where, says, x, y, w, measure);
        };
        if (!aside)
        {
            const float w = all.size() > 1 ? 620.0f : pairs ? 716.0f : 560.0f, high = draw(0.0f, 0.0f, w, true);
            if (high <= at.y - at.top)
            {
                draw(std::clamp(at.x, 8.0f, kPackRight - w), at.y - high, w, false);
                return;
            }
        }
        draw(kAside.x, kAside.y, pairs ? 620.0f : 560.0f, false);
    }

    void worn(Source& source, const Thing& t, float x, float middle)
    {
        const float w = 600.0f;
        if (g_plain && !t.label.empty())
        {
            float its = 0.0f;
            const float high = ofTheGame(t, 0.0f, 0.0f, its, true);
            ofTheGame(t, x + w - its, std::clamp(middle - high * 0.5f, 60.0f, std::max(60.0f, 1190.0f - high)), its, false);
            return;
        }
        const std::vector<std::wstring> skip = leftOut(source);
        const Style body = kSmall.at(24.0f, 29.0f);
        std::vector<const Line*> values;
        std::vector<Text> texts;
        std::array<const Line*, 4> kinds = {};      // what an armour is made of, all four in a row
        size_t kindsAt = 0;
        for (const Line& l : t.lines)
        {
            if (std::find(skip.begin(), skip.end(), l.label) != skip.end())
            {
                continue;
            }
            if (ofKind(l.label))
            {
                kindsAt = std::any_of(kinds.begin(), kinds.end(), [](const Line* k) { return k != nullptr; }) ? kindsAt : values.size();
                kinds[static_cast<size_t>(l.label[0] - kResist)] = &l;
            }
            else if (!l.value.empty())
            {
                values.push_back(&l);
            }
            else
            {
                for (std::wstring& s : Draw::wrap(l.label, body, w - 64.0f))
                {
                    texts.push_back({std::move(s), inkOfBonus(l.color, Ink::Pale)});
                }
            }
        }
        const bool any = std::any_of(kinds.begin(), kinds.end(), [](const Line* k) { return k != nullptr; });
        const float rows = static_cast<float>(values.size() + (any ? 1 : 0) + (t.socketCount() ? 1 : 0));
        const float bare = 204.0f + rows * 36.0f + (texts.empty() ? 0.0f : 12.0f + static_cast<float>(texts.size()) * 29.0f);
        Within in = within(source, t, w - 64.0f);
        if (bare + in.high > 1118.0f)
        {
            in = within(source, t, w - 64.0f, true);
        }
        const float high = bare + (in.high > 0.0f ? in.high + 12.0f : 0.0f);
        const float y = std::clamp(middle - high * 0.5f, 60.0f, std::max(60.0f, 1190.0f - high));
        sheetOf(x, y, w, high);
        figure(t, x + 16.0f, y + 24.0f, 172.0f, 140.0f);
        Draw::text(t.name, x + 196.0f, y + 40.0f, Draw::fit(t.name, kTitle.at(32.0f, 40.0f).in(t.color), w - 226.0f));
        std::wstring sub = subtitle(t, source);
        sub = sub.empty() ? std::wstring(Words::of(Word::Worn)) : sub + L" \u00B7 " + Words::lower(Words::of(Word::Worn));
        Draw::text(sub, x + 196.0f, y + 80.0f, Draw::fit(sub, kSmallPale, w - 226.0f));
        if (t.price >= 0)
        {
            Draw::text(sellsFor(t), x + 196.0f, y + 112.0f, Draw::fit(sellsFor(t), kSmall.in(Ink::Amber), w - 226.0f));
        }
        Draw::rule(x + 26.0f, y + 170.0f, w - 52.0f);
        float at = y + 180.0f;
        const auto line = [&](const std::wstring& says, std::wstring_view value, Color color, Color of = Ink::Pale) {
            const float wide = std::min(Draw::wide(value, kText), 300.0f);
            const std::wstring label = labelOf(source, says);
            Draw::text(label, x + 32.0f, at, Draw::fit(label, kPale.in(inkOfLabel(source, says, of)), w - 84.0f - wide));
            Draw::textRight(value, x + w - 332.0f, at, 300.0f, Draw::fit(value, kText.in(color), 300.0f));
            at += 36.0f;
        };
        for (size_t i = 0; i <= values.size(); ++i)
        {
            if (any && i == kindsAt)
            {
                Draw::text(Words::of(Word::Base), x + 32.0f, at, Draw::fit(Words::of(Word::Base), kPale, 214.0f));
                for (size_t k = 0; k < 4; ++k)
                {
                    const std::wstring value = kinds[k] ? kinds[k]->value : std::wstring(L"0");
                    const float from = x + 262.0f + static_cast<float>(k) * 78.0f;
                    Draw::piece(static_cast<Piece>(static_cast<int>(Piece::ResistPhysical) + static_cast<int>(k)), from, at + 1.0f, 0.0f, 0.0f, kinds[k] ? Ink::None : 0x59FFFFFF);
                    Draw::text(value, from + 36.0f, at, Draw::fit(value, kinds[k] ? kText : kPale, 42.0f));
                }
                at += 36.0f;
            }
            if (i < values.size())
            {
                const Line& l = *values[i];
                line(l.label, l.value, kindOf(source, l.label) < 0 ? inkOfBonus(l.color, inkOf(l)) : Ink::White, inkOfBonus(l.color, Ink::Pale));
            }
        }
        if (t.socketCount())
        {
            line(Words::of(Word::FreeSlots), std::to_wstring(t.socketsFree()), Ink::White);
        }
        if (!texts.empty())
        {
            Draw::rule(x + 26.0f, at + 2.0f, w - 52.0f);
            at += 11.0f;
            for (const Text& s : texts)
            {
                Draw::text(s.text, x + 32.0f, at, body.in(s.color));
                at += 29.0f;
            }
        }
        if (in.high > 0.0f)
        {
            Draw::rule(x + 26.0f, at + 2.0f, w - 52.0f);
            drawWithin(in, Words::of(Word::InSlots), x + 32.0f, at + 11.0f, w - 64.0f);
        }
    }

    void skill(Source& source, const Hero& hero, int id, float x, float y)
    {
        const float w = 640.0f;
        const int level = std::max(hero.skill(id), 0);
        const Lore::Entry* lore = Lore::skill(source, id, hero.kind);
        const std::span<const Curves::Effect> effects = Curves::of(id);
        const Style lead = kText.at(30.0f, 35.0f), tip = kText.at(26.0f, 31.0f).in(Ink::Soft);
        const std::vector<std::wstring> says = Draw::wrap(lore ? lore->says : source.word(Game::SkillText + static_cast<uint32_t>(id)), lead, w - 64.0f);
        const std::vector<std::wstring> tips = lore && !lore->tip.empty() ? Draw::wrap(lore->tip, tip, w - 64.0f) : std::vector<std::wstring>();
        const bool forYou = id == 8 && level > 0 && hero.attackTimes > 0.0f && hero.defenseTimes > 0.0f && !effects.empty();
        std::vector<Draw::Label> labels;
        float saysHigh = static_cast<float>(says.size()) * 35.0f, tableHigh = effects.empty() ? 0.0f : 52.0f;
        for (const Curves::Effect& e : effects)
        {
            labels.push_back(Draw::label(Words::capital(Words::of(e.what == Word::WeaponDamage || e.what == Word::SpellDamage ? Word::Damage : e.what)), kText, 178.0f));
            tableHigh += 37.0f + labels.back().more;
        }
        const float high = 76.0f + saysHigh + 13.0f + tableHigh + (forYou ? 54.0f : 0.0f) + (tips.empty() ? 0.0f : 20.0f + static_cast<float>(tips.size()) * 31.0f) + 76.0f;
        y = std::clamp(y, 60.0f, std::max(60.0f, 1190.0f - high));
        sheetOf(x, y, w, high);

        const std::wstring now = Words::capital(Words::with(Word::Level, std::to_wstring(level)));
        const std::wstring& name = source.word(Game::SkillName + static_cast<uint32_t>(id));
        Draw::text(name, x + 32.0f, y + 26.0f, Draw::fit(name, kTitle.at(40.0f, 44.0f), 380.0f));
        if (level > 0)
        {
            const bool more = std::ranges::any_of(hero.skills, [id](const Hero::Skill& s) { return s.id == id && s.more > 0; });      // with what his things add
            Draw::textRight(now, x + 380.0f, y + 30.0f, 228.0f, more ? kPale.in(Ink::Blue) : kPale);
        }
        float at = y + 76.0f;
        for (const std::wstring& s : says)
        {
            Draw::text(s, x + 32.0f, at, lead);
            at += 35.0f;
        }
        at += 13.0f;
        if (!effects.empty())
        {
            Draw::rule(x + 26.0f, at, w - 52.0f);
            const int later = level < 10 ? 10 : level < 20 ? 20 : level < 30 ? 30 : level < 50 ? 50 : level < 100 ? 100 : 255;
            const int levels[3] = {std::max(level, 1), std::max(level, 1) + 1, later};
            const std::wstring heads[3] = {level > 0 ? std::wstring(Words::of(Word::Now)) : Words::with(Word::AtLevel, L"1"), Words::of(Word::OneMorePoint), Words::with(Word::AtLevel, std::to_wstring(later))};
            const float edges[3] = {x + 290.0f, x + 462.0f, x + w - 32.0f};
            for (int i = 0; i < 3; ++i)
            {
                Draw::textRight(heads[i], edges[i] - 168.0f, at + 10.0f, 168.0f, Draw::fit(heads[i], kSmall.in(i == 1 ? Ink::Yellow : Ink::Pale), 164.0f));
            }
            float next = at + 42.0f;
            for (size_t k = 0; k < effects.size(); ++k)
            {
                Draw::text(labels[k], x + 32.0f, next);
                const float row = next + labels[k].more * 0.5f;
                next += 37.0f + labels[k].more;
                for (int i = 0; i < 3; ++i)
                {
                    Draw::textRight(Curves::shown(effects[k], levels[i], hero.level), edges[i] - 190.0f, row, 190.0f, kText.in(i == 0 ? Ink::White : i == 1 ? Ink::Green : Ink::Pale));
                }
            }
            at += tableHigh;
        }
        if (forYou)
        {
            Draw::rule(x + 26.0f, at, w - 52.0f);
            const auto becomes = [&](uint32_t word, bool attack) {
                return Words::with(Word::FromTo, source.word(word), std::to_wstring(withAgility(hero, attack, level)), kInkGreen + std::to_wstring(withAgility(hero, attack, level + 1)) + kInkOwn);
            };
            const std::wstring s = becomes(Game::Attack, true) + L", " + becomes(Game::Defense, false);
            Draw::text(Words::of(Word::ForYou), x + 32.0f, at + 10.0f, kPale);
            const float from = Draw::wide(Words::of(Word::ForYou), kPale) + 56.0f;
            Draw::textRight(s, x + from, at + 10.0f, w - 32.0f - from, Draw::fit(s, kText, w - 32.0f - from));
            at += 54.0f;
        }
        if (!tips.empty())
        {
            Draw::rule(x + 26.0f, at, w - 52.0f);
            at += 12.0f;
            for (const std::wstring& s : tips)
            {
                Draw::text(s, x + 32.0f, at, tip);
                at += 31.0f;
            }
        }
        const float foot = y + high - 60.0f;
        // One that he doesn't have yet takes no points, and the book has no page of it: he may pick it.
        if (level < 1)
        {
            const std::wstring s = Words::capital(Words::of(Word::PickOne)) + L", " + Words::of(Word::ClickOn) + L" " + static_cast<wchar_t>(kImage + 110);
            Draw::text(s, x + 32.0f, foot, Draw::fit(s, kText.at(27.0f).in(Ink::Yellow), w - 64.0f));
            return;
        }
        if (hero.skillPoints > 0)
        {
            const std::wstring s = Words::capital(Words::of(Word::PointsToSpend)) + L": " + std::to_wstring(hero.skillPoints) + L", " + Words::of(Word::ClickOn) + L" " + static_cast<wchar_t>(kImage + 110);
            Draw::text(s, x + 32.0f, foot, Draw::fit(s, kText.at(27.0f).in(Ink::Yellow), w - 90.0f - Draw::wide(Words::of(Word::InBook), kSmall) - 34.0f));
        }
        else
        {
            Draw::text(Words::of(Word::AllSpent), x + 32.0f, foot, Draw::fit(Words::of(Word::AllSpent), kText.at(27.0f).in(Ink::Pale), 340.0f));
        }
        bookLink(Spot::BookSkill, id, x + w - 32.0f, foot + 4.0f);
    }

    void attribute(Source& source, const Hero& hero, int id, float x, float y)
    {
        if (id < 0 || id >= static_cast<int>(hero.attributes.size()))
        {
            return;
        }
        // UI_ATTRIB_STRENGTH, _RESISTANCE, _GESCHICK, _PHYREG, _MAGREG, _CHARISMA
        constexpr uint32_t kSays[6] = {430560712, 2062306513, 594737219, 236931057, 961996140, 1361844305};
        const float w = 600.0f;
        const Style lead = kText.at(30.0f, 35.0f);
        const size_t i = static_cast<size_t>(id);
        const std::vector<std::wstring> says = Draw::wrap(source.word(kSays[i]), lead, w - 64.0f);
        const bool points = hero.attributePoints > 0;
        const float high = 84.0f + static_cast<float>(says.size()) * lead.line + (points ? 78.0f : 28.0f);
        sheetOf(x, y, w, high);
        const std::wstring value = std::to_wstring(hero.attributes[i]);
        const std::wstring& name = source.word(Game::Strength + static_cast<uint32_t>(id));
        constexpr Style kValue = kText.at(38.0f, 44.0f);
        Draw::text(name, x + 32.0f, y + 26.0f, Draw::fit(name, kTitle.at(40.0f, 44.0f), w - 84.0f - Draw::wide(value, kValue)));
        Draw::textRight(value, x + 32.0f, y + 26.0f, w - 64.0f, kValue);
        float at = y + 80.0f;
        for (const std::wstring& s : says)
        {
            Draw::text(s, x + 32.0f, at, lead);
            at += lead.line;
        }
        if (points)
        {
            Draw::rule(x + 26.0f, at + 10.0f, w - 52.0f);
            const std::wstring s = Words::capital(Words::of(Word::PointsToSpend)) + L": " + std::to_wstring(hero.attributePoints) + L", " + Words::of(Word::ClickOn) + L" " + static_cast<wchar_t>(kImage + 110);
            Draw::text(s, x + 32.0f, at + 20.0f, Draw::fit(s, kText.at(27.0f).in(Ink::Yellow), w - 64.0f));
        }
    }

    void gold(Source& source, const Hero& hero, float right, float y)
    {
        const float w = 440.0f, x = right - w;
        const std::vector<std::wstring> says = Draw::wrap(Words::of(Word::GoldDrop), kPale, w - 64.0f);
        const float high = 118.0f + static_cast<float>(says.size()) * 36.0f;
        y = std::clamp(y - high * 0.5f, 60.0f, std::max(60.0f, 1300.0f - high));
        sheetOf(x, y, w, high);
        constexpr Style kValue = kText.at(34.0f, 40.0f).in(Ink::Yellow);
        const std::wstring& head = source.word(Game::Gold);
        const std::wstring value = std::to_wstring(hero.gold);
        Draw::text(head, x + 32.0f, y + 26.0f, Draw::fit(head, kTitle.at(38.0f, 44.0f), w - 84.0f - Draw::wide(value, kValue)));
        Draw::textRight(value, x + 32.0f, y + 28.0f, w - 64.0f, kValue);
        Draw::rule(x + 26.0f, y + 82.0f, w - 52.0f);
        for (size_t i = 0; i < says.size(); ++i)
        {
            Draw::text(says[i], x + 32.0f, y + 94.0f + static_cast<float>(i) * 36.0f, kPale);
        }
    }

    void detail(Source& source, Detail of, float right, float y)
    {
        const std::vector<Line>* const all = source.detail(of);
        if (!all || all->empty())
        {
            return;
        }
        const float w = 520.0f, x = right - w;
        constexpr float kRow = 36.0f, kFace = 112.0f;
        const Picture face = of == Detail::Foe ? source.foe() : Picture();
        // The heading, with its own value; of a foe his name comes next. The value of the weapon and of the arts is another one than in the row that is pointed at,
        // which has it already: the game reckons them apart.
        const Line& head = all->front();
        const bool named = of == Detail::Foe && all->size() > 1 && (*all)[1].value.empty();
        const std::wstring value = of == Detail::Weapon || of == Detail::Arts ? std::wstring() : head.value;
        // Of the kinds of damage he doesn't do the game has "0-0".
        std::vector<Line> rows(all->begin() + (named ? 2 : 1), all->end());
        std::erase_if(rows, [](const Line& l) { return l.value == L"0-0"; });
        const float top = named ? std::max(118.0f, face.texture ? kFace + 34.0f : 0.0f) : 82.0f;
        const float high = top + 12.0f + static_cast<float>(rows.size()) * kRow + 22.0f;
        y = std::clamp(y - high * 0.5f, 60.0f, std::max(60.0f, 1190.0f - high));
        sheetOf(x, y, w, high);
        const float edge = x + w - 32.0f, from = face.texture ? x + 32.0f + kFace + 20.0f : x + 32.0f;
        if (face.texture)
        {
            Draw::picture(face.texture, x + 28.0f, y + 22.0f, kFace, kFace, face.u0, face.v0, face.u1, face.v1);
        }
        if (named)
        {
            Draw::text(head.label, from, y + 28.0f, Draw::fit(head.label, kText.in(Ink::Yellow), edge - from));
            const std::wstring& name = (*all)[1].label;
            Draw::text(name, from, y + 66.0f, Draw::fit(name, kTitle.at(36.0f, 42.0f), edge - from));
        }
        else
        {
            constexpr Style kValue = kText.at(34.0f, 40.0f);
            Draw::text(head.label, x + 32.0f, y + 26.0f, Draw::fit(head.label, kTitle.at(38.0f, 44.0f), w - 84.0f - Draw::wide(value, kValue)));
            Draw::textRight(value, x + 32.0f, y + 28.0f, w - 64.0f, kValue);
        }
        Draw::rule(x + 26.0f, y + top, w - 52.0f);
        float at = y + top + 12.0f;
        for (size_t i = 0; i < rows.size(); ++i, at += kRow)
        {
            const Line& l = rows[i];
            std::wstring label = l.label;
            for (uint32_t kind = 0; of == Detail::Resistances && kind < 4; ++kind)
            {
                if (l.label == source.word(Game::Physical + kind))
                {
                    label = std::wstring(1, static_cast<wchar_t>(kResist + kind)) + L" " + l.label;
                }
            }
            Draw::text(label, x + 32.0f, at, Draw::fit(label, kPale, w - 84.0f - Draw::wide(l.value, kText)));
            Draw::textRight(l.value, x + 32.0f, at, w - 64.0f, kText);
        }
    }

    void work(Source& source, int button, const Thing* thing, Place place)
    {
        const Thing* const known = source.work(button);
        if (!known)
        {
            return;
        }
        const Thing& art = *known;
        const float w = 600.0f, x = place.x, y = place.y;
        const Style body = kText.at(26.0f, 32.0f);
        const bool full = thing && !thing->socketsFree();
        // The four kinds in one line, unless the thing has one of them already.
        std::vector<Line> values = together(art.lines);
        if (thing && values.size() < art.lines.size() && std::any_of(art.lines.begin(), art.lines.end(), [&](const Line& l) {
            return thing->value(l.label) && std::none_of(values.begin(), values.end(), [&](const Line& v) { return v.label == l.label; });
        }))
        {
            values = art.lines;
        }
        const std::vector<std::wstring> foot = Draw::wrap(Words::of(!thing ? Word::PutHere : full ? Word::NoFreeSlot : Word::FillsSlot), body, w - 64.0f);
        const float table = 152.0f;
        const float rows = values.empty() ? 0.0f : 44.0f + static_cast<float>(values.size()) * 36.0f + 12.0f;
        const float high = table + rows + 14.0f + static_cast<float>(foot.size()) * 32.0f + 30.0f;
        sheetOf(x, y, w, high);
        if (const Picture disc = source.workDisc(button); disc.texture)
        {
            Draw::picture(disc.texture, x + 24.0f, y + 26.0f, 104.0f, 104.0f, disc.u0, disc.v0, disc.u1, disc.v1);
        }
        // "Livello 1 - livello minimo 1".
        std::wstring level = art.sort;
        if (const size_t second = level.find(L" \u00B7 "); second != std::wstring::npos)
        {
            level = level.substr(0, second + 3) + Words::within(level.substr(second + 3));
        }
        Draw::text(art.name, x + 146.0f, y + (thing ? 28.0f : 44.0f), Draw::fit(art.name, kTitle.at(40.0f, 44.0f), w - 176.0f));
        Draw::text(level, x + 146.0f, y + (thing ? 74.0f : 92.0f), Draw::fit(level, kSmallPale, w - 176.0f));
        if (thing)
        {
            Draw::text(thing->name, x + 146.0f, y + 102.0f, Draw::fit(thing->name, kText.in(thing->color), w - 176.0f));
        }
        float at = y + table;
        if (!values.empty())
        {
            const float now = x + 420.0f, more = x + w - 32.0f;
            Draw::rule(x + 26.0f, at - 4.0f, w - 52.0f);
            if (thing)
            {
                Draw::textRight(Words::of(Word::Now), now - 130.0f, at + 6.0f, 130.0f, Draw::fit(Words::of(Word::Now), kSmallPale, 130.0f));
            }
            Draw::textRight(Words::of(Word::Adds), more - 150.0f, at + 6.0f, 150.0f, Draw::fit(Words::of(Word::Adds), kSmall.in(Ink::Yellow), 150.0f));
            at += 40.0f;
            for (const Line& l : values)
            {
                const std::wstring* its = thing ? thing->value(l.label) : nullptr;
                const std::wstring label = labelOf(source, l.label), have = its ? *its : thing ? std::wstring(L"\u2014") : std::wstring();
                Draw::text(label, x + 32.0f, at, Draw::fit(label, kPale, (thing ? now - Draw::wide(have, kText) : more - Draw::wide(l.value, kText)) - 20.0f - (x + 32.0f)));
                Draw::textRight(have, now - 130.0f, at, 130.0f, Draw::fit(have, kText, 130.0f));
                Draw::textRight(l.value, more - 150.0f, at, 150.0f, Draw::fit(l.value, kText.in(full ? Ink::Pale : Ink::Green), 150.0f));
                at += 36.0f;
            }
            at += 12.0f;
        }
        Draw::rule(x + 26.0f, at, w - 52.0f);
        at += 14.0f;
        for (const std::wstring& s : foot)
        {
            Draw::text(s, x + 32.0f, at, body.in(full ? Ink::Red : thing ? Ink::Pale : Ink::Yellow));
            at += 32.0f;
        }
    }

    void make(Source& source, uint32_t says, int price, Place place)
    {
        const std::wstring& text = source.word(says);
        if (text.empty())
        {
            return;
        }
        const float w = 560.0f, x = place.x, y = place.y;
        constexpr Style lead = kText.at(30.0f, 35.0f);
        const std::vector<std::wstring> lines = Draw::wrap(text, lead, w - 64.0f);
        Thing asked;                    // only what it costs
        asked.price = price;
        const Hero* hero = source.hero();
        const bool less = hero && hero->gold >= 0 && hero->gold < price;
        const float foot = 28.0f + static_cast<float>(lines.size()) * lead.line + 12.0f;
        sheetOf(x, y, w, foot + (price < 0 ? 14.0f : less ? 110.0f : 70.0f));
        float at = y + 28.0f;
        for (const std::wstring& line : lines)
        {
            Draw::text(line, x + 32.0f, at, lead);
            at += lead.line;
        }
        if (price >= 0)
        {
            Draw::rule(x + 26.0f, y + foot, w - 52.0f);
            priceLines(source, asked, false, x, y + foot, w);
        }
    }

    namespace
    {
        // The box of the stable. The game's has 512 x 364 of its units from (256, 204) on; the face of who keeps the stable is 96 x 128 of them large, at (272, 268).
        namespace Dealer
        {
            constexpr float x = 468.0f, w = 984.0f, side = 238.0f, faceEnd = 742.0f, words = 1026.0f, end = 1096.0f, top = 466.0f;
        }

        void dealerGold(const Hero* hero)
        {
            using namespace Dealer;
            if (!hero || hero->gold < 0)
            {
                return;
            }
            const std::wstring_view has = Words::of(Word::YourGold);
            Draw::rule(x + 40.0f, faceEnd + 24.0f, side - 76.0f);
            Draw::textCenter(has, x + 12.0f, faceEnd + 36.0f, side - 20.0f, Draw::fit(has, kText.in(Ink::Pale), side - 44.0f));
            Draw::textCenter(std::to_wstring(hero->gold), x + 12.0f, faceEnd + 68.0f, side - 20.0f, kText.at(38.0f, 44.0f).in(Ink::Yellow));
        }

        void dealerWords(Source& source, const Scene& scene)
        {
            using namespace Dealer;
            const Scene::Stable& s = scene.stable;
            Draw::rule(x + 26.0f, words - 14.0f, w - 52.0f);
            constexpr std::array<std::array<uint32_t, 2>, 3> kSays = {{{Game::Heal, Game::Heal}, {Game::Buy, Game::Sell}, {Game::Leave, Game::Leave}}};
            for (size_t i = 0; i < s.words.size(); ++i)
            {
                const auto [from, to] = s.words[i];
                if (to <= from)
                {
                    continue;
                }
                const float middle = static_cast<float>(from + to) * 0.9375f;
                const float wide = std::min({std::max(static_cast<float>(to - from) * 1.875f + 60.0f, 190.0f), (middle - x - 16.0f) * 2.0f, (x + w - 16.0f - middle) * 2.0f}), at = middle - wide * 0.5f;
                Draw::tab(at, words, wide, false);
                if (scene.over == Spot::Horse && scene.overId == static_cast<int>(i))
                {
                    Draw::fill(at + 14.0f, words + 5.0f, wide - 28.0f, 36.0f, 0x26FFFFFF);
                }
                if (scene.alone)
                {
                    Draw::textCenter(source.word(kSays[i][s.his ? 1 : 0]), at, words, wide, kText.at(40.0f, 47.0f));
                }
                Zones::add(Spot::Horse, static_cast<int>(i), at, words - 6.0f, wide, 53.0f);
            }
        }

        // It is of no horse: what he says.
        void dealerSays(Source& source, const Scene& scene)
        {
            using namespace Dealer;
            constexpr Style lead = kText.at(36.0f, 45.0f);
            constexpr float left = x + side, room = w - side - 66.0f, foot = words - 14.0f;
            sheetOf(x, top, w, end - top);
            Draw::ruleDown(left + 2.0f, top + 26.0f, foot - top - 40.0f);
            const std::vector<std::wstring> lines = Draw::wrap(scene.stable.told, lead, room);
            float y = std::max(top + 30.0f, (top + foot - lead.line * static_cast<float>(lines.size())) * 0.5f);
            for (const std::wstring& line : lines)
            {
                Draw::text(line, left + 36.0f, y, lead);
                y += lead.line;
            }
            dealerGold(source.hero());
            dealerWords(source, scene);
        }
    }

    void stable(Source& source, const Scene& scene)
    {
        using namespace Dealer;
        const Scene::Stable& s = scene.stable;
        const Thing* const shown = s.told.empty() ? source.horse(s.horse) : nullptr;
        if (!shown)
        {
            if (!s.told.empty())
            {
                dealerSays(source, scene);
            }
            return;
        }
        const std::wstring& rides = source.word(Game::Riding);
        const auto named = [&](const Thing& of, const std::wstring& called) {
            Thing t = of;
            if (!called.empty())
            {
                t.sort = std::exchange(t.name, called);
            }
            t.price = -1;           // what he asks or gives for it stands below, and is not always what the game writes among the numbers
            std::erase_if(t.lines, [&](const Line& l) { return l.label == rides || l.label == source.word(Game::Price); });
            for (Line& l : t.lines)
            {
                // "Hitpoint Bonus", the rider's: in Italian and in Spanish the game calls it a bonus to the damage.
                if (l.label == source.word(Game::HorseHealth))
                {
                    l.label = Words::capital(Words::of(Word::Health));
                    l.value = l.value.empty() || l.value[0] == L'+' ? l.value : L"+" + l.value;
                }
            }
            return t;
        };
        const Thing* const his = s.beside ? source.horse(s.beside) : nullptr;
        Thing mine = named(*shown, s.called), own = his ? named(*his, s.besideCalled) : Thing();
        if (!s.riding.empty())
        {
            Line l;
            l.label = rides;
            l.value = s.riding;
            mine.lines.push_back(std::move(l));
        }
        const Thing* const other = his ? &own : nullptr;
        const Sides sides = {Words::of(s.his ? Word::YourMount : Word::OnSale), Words::of(Word::YourMount), L"", false, source.word(Game::ChargeRecharge),
            {source.word(Game::HorseResistance), rides}, false, !his, false};
        const Hero* const hero = source.hero();
        const bool gold = hero && hero->gold >= 0, heals = s.his && s.healing >= 0;
        const float left = x + side, room = w - side - 4.0f, line = words - 14.0f - (heals || (gold && !s.his && hero->gold < s.price) ? 98.0f : 62.0f);
        const float from = std::min(line - pair(source, mine, other, Word::AtSmith, sides, left, 0.0f, room, true), top);
        sheetOf(x, from, w, end - from);
        pair(source, mine, other, Word::AtSmith, sides, left, from, room, false);
        Draw::ruleDown(left + 2.0f, from + 26.0f, line - from - 40.0f);
        dealerGold(hero);
        Draw::rule(x + 26.0f, line, w - 52.0f);
        if (s.his)
        {
            float at = line + 12.0f;
            if (heals)
            {
                const std::wstring& costs = source.word(Game::HealingCosts), value = std::to_wstring(s.healing);
                Draw::text(costs, x + 30.0f, at, Draw::fit(costs, kPale, w - 240.0f));
                Draw::textRight(value, x + w - 230.0f, at, 200.0f, kText.in(!s.healing ? Ink::Pale : gold && hero->gold < s.healing ? Ink::Red : Ink::White));
                at += 38.0f;
            }
            const std::wstring brings = Words::with(Word::SellsFor, std::to_wstring(s.price));
            const Style large = Draw::fit(brings, kText.at(33.0f, 38.0f).in(Ink::Amber), w - 60.0f);
            Draw::text(brings, x + 30.0f, at, large);
            // What goes with it and what doesn't.
            const std::wstring also = (s.gear ? std::wstring(Words::of(Word::SoldGear)) : std::wstring()) + (s.gear && s.bags ? L" \u00B7 " : L"") +
                (s.bags ? std::wstring(Words::of(Word::SoldBags)) : std::wstring());
            const float from_ = 90.0f + Draw::wide(brings, large);
            Draw::textRight(also, x + from_, at + 6.0f, w - from_ - 30.0f, Draw::fit(also, kPale, w - from_ - 30.0f));
        }
        else
        {
            mine.price = s.price;
            priceLines(source, mine, false, x, line, w);
        }
        dealerWords(source, scene);
    }

    void art(Source& source, const Hero& hero, int id, Place place, bool keys)
    {
        // Beside a window that stands over the page there is less room.
        const bool narrow = !place.up;
        const float w = narrow ? 624.0f : 760.0f, labels = narrow ? 158.0f : 194.0f, cw = narrow ? 138.0f : 166.0f;
        const Hero::Known* known = hero.art(id);
        const int level = known ? known->whole() : 0;
        const uint32_t rune = source.runeOf(id);
        const Lore::Entry* lore = Lore::art(source.language(), id);
        const Style lead = kText, tipStyle = kText.at(26.0f, 31.0f).in(Ink::Soft);
        std::vector<std::wstring> says = Draw::wrap(lore ? lore->says : source.artSays(id), lore ? lead : lead.at(26.0f, 31.0f), w - 204.0f);
        std::vector<std::wstring> tips = lore && !lore->tip.empty() ? Draw::wrap(lore->tip, tipStyle, w - 64.0f) : std::vector<std::wstring>();
        if (Arts::on() && Arts::inCombos(source.artNow(id)))
        {
            tips.push_back(Words::of(Word::FitsCombo));
        }
        if (known && keys)
        {
            for (std::wstring& s : Draw::wrap(Words::of(Word::KeyHere), tipStyle, w - 64.0f))
            {
                tips.push_back(std::move(s));
            }
        }
        // The game's own texts run on: the first lines will do, the rest is in the book.
        if (says.size() > 5)
        {
            says.resize(5);
            says.back() += L" ...";
        }
        const float line = lore ? 34.0f : 31.0f;
        std::vector<std::wstring> helps;
        if (lore && !lore->helped.empty())
        {
            std::wstring names;
            for (const int s : lore->helped)
            {
                names += (names.empty() ? L"" : L", ") + source.word(Game::SkillName + static_cast<uint32_t>(s));
            }
            helps = Draw::wrap(Words::with(Word::ImprovedBy, kInkWhite + names + kInkOwn), tipStyle, w - 246.0f);
        }

        const int levels[3] = {known ? level : 1, known ? level + 1 : 2, known ? level + 1 : 3};
        // The rows: the game's words and numbers, then what the art always has.
        struct Numbers
        {
            std::wstring label, at[3];
            Color ink = Ink::Green;
            float more = 0.0f;
        };
        std::vector<Numbers> rows;
        for (size_t i = 0; i < 3; ++i)
        {
            for (Line& l : source.artNumbers(id, levels[i]))
            {
                auto row = std::find_if(rows.begin(), rows.end(), [&](const Numbers& n) { return n.label == l.label && n.at[i].empty(); });
                row = row == rows.end() ? rows.insert(row, Numbers{l.label}) : row;
                row->at[i] = std::move(l.value);
            }
        }
        rows.resize(std::min<size_t>(rows.size(), 5));
        const std::wstring recharges[3] = {recharge(source, hero, id, levels[0]), recharge(source, hero, id, levels[1]), known ? recharge(source, hero, id, level, true) : recharge(source, hero, id, 3)};
        if (!recharges[0].empty() && !recharges[1].empty())
        {
            rows.push_back({Words::of(Word::Recharge), {recharges[0], recharges[1], recharges[2]}, Ink::Red});
        }
        if (known && !rows.empty())
        {
            rows.push_back({Words::of(Word::Also), {{}, {}, L"+10% " + std::wstring(Words::of(isSpell(id) ? Word::AllResistances : Word::AttackDefense))}});
        }
        std::vector<Draw::Label> names;
        float high = 0.0f;
        for (const Numbers& n : rows)
        {
            names.push_back(Draw::label(n.label, kText, labels - 12.0f));
            high += 36.0f + names.back().more;
        }

        const float table = std::max(158.0f, 74.0f + static_cast<float>(says.size()) * line + 14.0f);
        const float foot = rows.empty() ? table : table + 78.0f + high + 8.0f;
        high = foot + 50.0f + static_cast<float>(tips.size() + helps.size()) * 31.0f + (helps.empty() ? 50.0f : 22.0f);
        const float x = narrow ? place.x : std::clamp(place.x, 8.0f, 1240.0f - w), y = narrow ? place.y : std::max(place.top, place.y - high);
        sheetOf(x, y, w, high);
        Draw::art(hero.kind, source.artNow(id), true, x + 28.0f, y + 26.0f);
        Draw::piece(Piece::DiscRing, x + 28.0f, y + 26.0f);
        const std::wstring name = source.artName(source.artNow(id));
        const std::wstring levelled = known ? Words::capital(Words::with(Word::Level, std::to_wstring(level))) : std::wstring();
        const float said = known ? Draw::wide(levelled, kPale) + 20.0f : 0.0f;
        Draw::text(name, x + 170.0f, y + 26.0f, Draw::fit(name, kTitle.at(40.0f, 44.0f), w - 200.0f - said));
        Draw::textRight(levelled, x + w - 160.0f, y + 32.0f, 132.0f, known && known->more ? kPale.in(Ink::Blue) : kPale);
        for (size_t i = 0; i < says.size(); ++i)
        {
            Draw::text(says[i], x + 170.0f, y + 74.0f + static_cast<float>(i) * line, lore ? lead : lead.at(26.0f, 31.0f));
        }
        if (!rows.empty())
        {
            Draw::rule(x + 26.0f, y + table, w - 52.0f);
            const float columns = x + 32.0f + labels;
            const Word heads[3] = {known ? Word::Now : Word::OneRune, known ? Word::IfRead : Word::TwoRunes, known ? Word::IfSocketed : Word::ThreeRunes};
            for (int k = 0; k < 3; ++k)
            {
                const float c = columns + static_cast<float>(k) * cw;
                const std::wstring l = Words::with(Word::Level, std::to_wstring(levels[k]));
                Draw::textCenter(Words::of(heads[k]), c, y + table + 12.0f, cw, Draw::fit(Words::of(heads[k]), kSmall.in(k || !known ? Ink::Yellow : Ink::Pale), cw - 10.0f));
                Draw::textCenter(l, c, y + table + 40.0f, cw, kSmallPale);
                Draw::ruleDown(c, y + table + 14.0f, foot - table - 26.0f, 0xFF4E3E28);
            }
            float next = y + table + 78.0f;
            for (size_t j = 0; j < rows.size(); ++j)
            {
                const float row = next + names[j].more * 0.5f;
                Draw::text(names[j], x + 32.0f, next);
                next += 36.0f + names[j].more;
                for (int k = 0; k < 3; ++k)
                {
                    const std::wstring& v = rows[j].at[k];
                    Draw::textCenter(v, columns + static_cast<float>(k) * cw, row, cw, Draw::fit(v, (v.size() > 9 ? kText.at(23.0f) : kText).in(k ? rows[j].ink : Ink::White), cw - 8.0f));
                }
            }
        }
        Draw::rule(x + 26.0f, y + foot, w - 52.0f);
        std::wstring fact = Words::of(known ? rune ? Word::RuneKnown : Word::NoRuneKnown : rune ? Word::RuneUnknown : Word::NoRuneUnknown);
        if (known && rune && source.freeSockets() > 0)
        {
            fact += L" " + Words::with(Word::FreeSockets, std::to_wstring(source.freeSockets()));
        }
        Draw::text(fact, x + 32.0f, y + foot + 12.0f, Draw::fit(fact, kText.at(27.0f).in(rune ? Ink::Yellow : Ink::Pale), w - 64.0f));
        float at = y + foot + 48.0f;
        for (const std::wstring& s : tips)
        {
            Draw::text(s, x + 32.0f, at, tipStyle);
            at += 31.0f;
        }
        for (const std::wstring& s : helps)
        {
            Draw::text(s, x + 32.0f, at, tipStyle.in(Ink::Pale));
            at += 31.0f;
        }
        bookLink(Spot::BookArt, id, x + w - 32.0f, helps.empty() ? y + high - 52.0f : at - 28.0f);
    }
}
