#include "ui/panels/cards.h"
#include "fmt.h"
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

        void sheetOf(float x, float y, float w, float h)
        {
            Draw::layer();
            Zones::add(Spot::Card, 0, x, y, w, h);
            hideFigures(x, y, w, h);
            Draw::leather(x + 6.0f, y + 6.0f, w - 12.0f, h - 12.0f);
            Draw::frame(Frame::Silver, x, y, w, h, true);
        }

        // "Dottrina della spada - livello 3", what of it is known.
        std::wstring subtitle(const Thing& t, Source& source)
        {
            std::wstring s = t.sort;
            if (const std::wstring* level = t.value(source.word(Game::Level)))
            {
                const std::wstring l = Words::with(Word::Level, *level);
                s += s.empty() ? Words::capital(l) : L" \u00B7 " + l;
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

        bool ofKind(const std::wstring& label)
        {
            return label.size() == 1 && label[0] >= kResist && label[0] < kResist + 4;
        }

        // A shield says its kind.
        std::wstring labelOf(Source& source, const std::wstring& label)
        {
            return ofKind(label) ? label + L" " + source.word(Game::Physical + static_cast<uint32_t>(label[0] - kResist)) : label;
        }

        std::vector<std::wstring> leftOut(Source& source, bool damage)
        {
            std::vector<std::wstring> skip = {source.word(Game::Price), source.word(Game::Level), source.word(Game::LowestLevel)};
            if (damage)
            {
                // What it is made of; what it does in this hero's hand is in the row above.
                for (uint32_t type = 1078; type <= 1081; ++type)
                {
                    skip.push_back(source.word(type));
                }
            }
            return skip;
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
                if (std::find(skip.begin(), skip.end(), l.label) != skip.end() ||
                    std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return !l.value.empty() && r.label == l.label && (r.mine == l.value || r.other == l.value); }))
                {
                    continue;
                }
                const Color color = l.value.empty() ? Ink::Pale : Ink::Soft;
                std::wstring all = l.value.empty() ? l.label : labelOf(source, l.label) + L": " + l.value;
                all.erase(std::unique(all.begin(), all.end(), [](wchar_t a, wchar_t b) { return a == L' ' && b == L' '; }), all.end());     // "+12%  a  Attacco"
                for (std::wstring& s : Draw::wide(all, style) <= room * 1.12f ? std::vector<std::wstring>{all} : Draw::wrap(all, style, room))
                {
                    out.push_back({std::move(s), color});
                }
            }
            return out;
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
                figure(t, x + 10.0f, y + 48.0f, w - 20.0f, 112.0f);
            }
            Draw::textCenter(t.name, x - 6.0f, at, w + 12.0f, Draw::fit(t.name, kTitle, w - 4.0f));
            const std::wstring sub = subtitle(t, source);
            Draw::textCenter(sub, x, at + 39.0f, w, Draw::fit(sub, kSmallPale, w - 14.0f));
        }

        const wchar_t* useWord(const Thing& t)
        {
            return Words::of(sortOf(t.kind) == Sort::Weapons ? Word::Wield : Word::PutOn);
        }

        // The price of a thing, and what stays of the hero's gold.
        void priceLines(Source& source, const Thing& t, bool buys, float x, float y, float w)
        {
            constexpr Style large = kText.at(33.0f, 38.0f).in(Ink::Amber);
            const std::wstring price = source.word(Game::Price) + L" " + std::to_wstring(t.price);
            Draw::text(price, x + 30.0f, y + 10.0f, large);
            if (const Hero* hero = source.hero(); hero && hero->gold >= 0)
            {
                const int left = hero->gold - t.price;
                const std::wstring s = Words::with(left >= 0 ? Word::GoldLeft : Word::GoldShort, std::to_wstring(hero->gold), std::to_wstring(std::abs(left)));
                const float from = 50.0f + Draw::wide(price, large);
                Draw::textRight(s, x + from, y + 12.0f, w - 32.0f - from, Draw::fit(s, kText.in(left >= 0 ? Ink::Green : Ink::Red), w - 32.0f - from));
                if (buys || left < 0)
                {
                    Draw::text(Words::of(left >= 0 ? Word::BuyNow : Word::NotEnough), x + 30.0f, y + 56.0f, kSmallPale);
                }
            }
        }

        // Two things side by side. `measure`: only says how tall it is.
        float pair(Source& source, const Thing& t, const Thing* other, Word where, const Sides& sides, float x, float y, float w, bool measure)
        {
            const bool sale = where == Word::OnSale;
            const float top = sides.figures ? 248.0f : 144.0f;      // of the table
            const float cw = sides.alone ? w - 60.0f : (w - 76.0f) * 0.5f, right = x + w * 0.5f + 8.0f;
            std::vector<std::wstring> skip = leftOut(source, t.value(source.word(Game::Damage)) != nullptr);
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
            if (const int mine = t.socketsFree(), its = other ? other->socketsFree() : 0; mine || its)
            {
                Row r;
                r.label = Words::of(Word::FreeSlots);
                r.mine = t.socketCount() ? std::to_wstring(mine) : std::wstring();
                r.other = other && other->socketCount() ? std::to_wstring(its) : std::wstring();
                r.change = mine == its ? std::wstring(L"=") : (mine > its ? L"+" : L"\u2212") + std::to_wstring(std::abs(mine - its));
                r.better = mine > its ? 1 : mine < its ? -1 : 0;
                rows.push_back(r);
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
                labels.push_back(Draw::label(labelOf(source, r.label), kPale, w - (sides.alone ? 30.0f : 276.0f) - 30.0f - 112.0f));
                rowsHigh += 36.0f + labels.back().more;
            }
            const Style small = kSmall.at(24.0f, 29.0f);
            const std::vector<Text> its = other ? others(source, *other, skip, table, small, cw) : std::vector<Text>();
            const float mineWide = its.empty() ? w - 60.0f : cw;
            const std::vector<Text> mine = others(source, t, skip, table, small, mineWide);
            const float textHigh = static_cast<float>(std::max(mine.size(), its.size())) * 29.0f;
            const float below = y + top + rowsHigh, foots = below + (textHigh > 0.0f ? textHigh + 14.0f : 0.0f);
            const Hero* hero = source.hero();
            const bool says = sides.buys || (hero && hero->gold >= 0 && hero->gold < t.price);      // below the price
            // What the smith has before him says another price than it brings.
            const bool foot = where == Word::InPack || (where == Word::InChest && t.price >= 0);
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
                    Draw::textRight(r.change, edge - 122.0f, at, 122.0f, Draw::fit(r.change, kText.in(inkOf(r.better)), 122.0f));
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
            if (sale && t.price >= 0)
            {
                if (textHigh > 0.0f)
                {
                    Draw::rule(x + 26.0f, foots + 8.0f, w - 52.0f);
                }
                priceLines(source, t, sides.buys, x, foots + 8.0f, w);
            }
            else if (foot)
            {
                // What the right button does to it in the backpack, and what a merchant gives.
                const std::wstring sells = t.price >= 0 ? Words::with(Word::SellsFor, std::to_wstring(t.price)) : std::wstring();
                const float room = w - 80.0f - Draw::wide(sells, kSmall);
                const std::wstring use = where == Word::InPack ? useWord(t) : L"";
                Draw::text(use, x + 30.0f, foots + 16.0f, Draw::fit(use, kSmallPale, room));
                Draw::textRight(sells, x + w * 0.5f, foots + 16.0f, w * 0.5f - 30.0f, kSmall.in(Ink::Amber));
            }
            return high;
        }

        // A thing that is not worn, or one this hero can't use. Before the smith or the master the right button doesn't use it, and nobody buys it.
        float alone(Source& source, const Thing& t, Word where, float x, float y, float w, bool measure)
        {
            const bool sale = where == Word::OnSale, laid = where == Word::AtSmith;
            const float at = x + 176.0f, room = w - 206.0f;
            const Style body = kText.at(26.0f, 32.0f);
            std::vector<std::wstring> skip = leftOut(source, false);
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
                std::vector<Text> no;
                for (std::wstring& s : Draw::wrap(Words::of(Word::NotYours), body, room))
                {
                    no.push_back({std::move(s), Ink::Red});
                }
                texts.insert(texts.begin(), no.begin(), no.end());
            }
            const std::wstring sub = subtitle(t, source);
            const bool price = t.price >= 0 && !laid;
            const float head = sub.empty() ? 84.0f : 108.0f, textHigh = static_cast<float>(texts.size()) * 32.0f;
            // The line over the price goes below the picture too.
            const float foot = std::max(head + 12.0f + textHigh + 4.0f, sale && price ? 172.0f : 0.0f);
            const float high = std::max(196.0f, foot + (sale ? price ? 122.0f : 26.0f : price ? 58.0f : 26.0f));
            if (measure)
            {
                return high;
            }
            sheetOf(x, y, w, high);
            figure(t, x + 16.0f, y + 30.0f, 152.0f, 132.0f);
            Draw::text(t.name, at, y + 32.0f, Draw::fit(t.name, kTitle, room));
            Draw::text(sub, at, y + 72.0f, Draw::fit(sub, kSmallPale, room));
            Draw::rule(at, y + head, room);
            for (size_t i = 0; i < texts.size(); ++i)
            {
                Draw::text(texts[i].text, at, y + head + 12.0f + static_cast<float>(i) * 32.0f, Draw::fit(texts[i].text, body.in(texts[i].color), room));
            }
            if (sale && price)
            {
                Draw::rule(x + 26.0f, y + foot + 2.0f, w - 52.0f);
                priceLines(source, t, true, x, y + foot + 2.0f, w);
            }
            else if (price)
            {
                Draw::text(Words::with(Word::SellsFor, std::to_wstring(t.price)), at, y + foot + 2.0f, kSmall.in(Ink::Amber));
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

    void thing(Source& source, const Thing& t, Word where, Place at)
    {
        const bool aside = !at.up;
        const bool pairs = Panels::worn(t.kind) && t.usable;
        const Thing* const other = pairs ? source.rival(t) : nullptr;
        const Sides sides = {Words::of(where), Words::of(Word::Worn), Words::of(Word::NothingWorn), true, {}, {}, true};
        const auto draw = [&](float x, float y, float w, bool measure) { return pairs ? pair(source, t, other, where, sides, x, y, w, measure) : alone(source, t, where, x, y, w, measure); };
        if (!aside)
        {
            const float w = pairs ? 716.0f : 560.0f, high = draw(0.0f, 0.0f, w, true);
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
        const std::vector<std::wstring> skip = leftOut(source, t.value(source.word(Game::Damage)) != nullptr);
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
                    texts.push_back({std::move(s), Ink::Pale});
                }
            }
        }
        const bool any = std::any_of(kinds.begin(), kinds.end(), [](const Line* k) { return k != nullptr; });
        const float rows = static_cast<float>(values.size() + (any ? 1 : 0) + (t.socketCount() ? 1 : 0));
        const float high = 204.0f + rows * 36.0f + (texts.empty() ? 0.0f : 12.0f + static_cast<float>(texts.size()) * 29.0f);
        const float y = std::clamp(middle - high * 0.5f, 60.0f, std::max(60.0f, 1190.0f - high));
        sheetOf(x, y, w, high);
        figure(t, x + 16.0f, y + 24.0f, 172.0f, 140.0f);
        Draw::text(t.name, x + 196.0f, y + 40.0f, Draw::fit(t.name, kTitle.at(32.0f, 40.0f), w - 226.0f));
        std::wstring sub = subtitle(t, source);
        sub = sub.empty() ? std::wstring(Words::of(Word::Worn)) : sub + L" \u00B7 " + Words::lower(Words::of(Word::Worn));
        Draw::text(sub, x + 196.0f, y + 80.0f, Draw::fit(sub, kSmallPale, w - 226.0f));
        if (t.price >= 0)
        {
            Draw::text(Words::with(Word::SellsFor, std::to_wstring(t.price)), x + 196.0f, y + 112.0f, kSmall.in(Ink::Amber));
        }
        Draw::rule(x + 26.0f, y + 170.0f, w - 52.0f);
        float at = y + 180.0f;
        const auto line = [&](std::wstring_view label, std::wstring_view value, Color color) {
            const float wide = std::min(Draw::wide(value, kText), 300.0f);
            Draw::text(label, x + 32.0f, at, Draw::fit(label, kPale, w - 84.0f - wide));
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
                line(values[i]->label, values[i]->value, inkOf(*values[i]));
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
    }

    void skill(Source& source, const Hero& hero, int id, float x, float y)
    {
        const float w = 640.0f;
        const int level = std::max(hero.skill(id), 0);
        const Lore::Entry* lore = Lore::skill(source.language(), id, hero.kind);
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
            Draw::textRight(now, x + 380.0f, y + 30.0f, 228.0f, kPale);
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
                    Draw::textRight(Curves::shown(effects[k], levels[i]), edges[i] - 190.0f, row, 190.0f, kText.in(i == 0 ? Ink::White : i == 1 ? Ink::Green : Ink::Pale));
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

    void stable(Source& source, const Scene& scene)
    {
        const Scene::Stable& s = scene.stable;
        const Thing* const shown = source.horse(s.horse);
        if (!shown)
        {
            return;
        }
        // The game's box has 512 x 364 of its units from (256, 204) on; the face of who keeps the stable is 96 x 128 of them large, at (272, 268).
        constexpr float x = 468.0f, w = 984.0f, side = 238.0f, faceEnd = 742.0f, words = 1026.0f, end = 1096.0f;
        const std::wstring& rides = source.word(Game::Riding);
        const auto named = [&](const Thing& of) {
            Thing t = of;
            t.price = -1;           // what he asks or gives for it stands below
            std::erase_if(t.lines, [&](const Line& l) { return l.label == rides; });
            for (Line& l : t.lines)
            {
                // "Hitpoint Bonus": in Italian and in Spanish the game calls it a bonus to the damage.
                l.label = l.label == source.word(Game::HorseHealth) ? Words::capital(Words::of(Word::Health)) : l.label;
            }
            return t;
        };
        const Thing* const his = s.beside ? source.horse(s.beside) : nullptr;
        Thing mine = named(*shown), own = his ? named(*his) : Thing();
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
        const float top = std::min(line - pair(source, mine, other, Word::AtSmith, sides, left, 0.0f, room, true), 466.0f);
        sheetOf(x, top, w, end - top);
        pair(source, mine, other, Word::AtSmith, sides, left, top, room, false);
        Draw::ruleDown(left + 2.0f, top + 26.0f, line - top - 40.0f);
        if (gold)
        {
            const std::wstring_view has = Words::of(Word::YourGold);
            Draw::rule(x + 40.0f, faceEnd + 24.0f, side - 76.0f);
            Draw::textCenter(has, x + 12.0f, faceEnd + 36.0f, side - 20.0f, Draw::fit(has, kText.in(Ink::Pale), side - 44.0f));
            Draw::textCenter(std::to_wstring(hero->gold), x + 12.0f, faceEnd + 68.0f, side - 20.0f, kText.at(38.0f, 44.0f).in(Ink::Yellow));
        }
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
            Draw::text(brings, x + 30.0f, at, Draw::fit(brings, kText.at(33.0f, 38.0f).in(Ink::Amber), w - 60.0f));
        }
        else
        {
            mine.price = s.price;
            priceLines(source, mine, false, x, line, w);
        }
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

    void art(Source& source, const Hero& hero, int id, Place place)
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
        const std::vector<std::wstring> tips = lore && !lore->tip.empty() ? Draw::wrap(lore->tip, tipStyle, w - 64.0f) : std::vector<std::wstring>();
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
        Draw::textRight(levelled, x + w - 160.0f, y + 32.0f, 132.0f, kPale);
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
