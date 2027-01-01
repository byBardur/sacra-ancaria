#include "ui/panels/windows.h"

// The page of the combat arts and spells: two rows (three for the Vampiress), every art with its name, what the hero has first in colours.
namespace Panels
{
    namespace
    {
        constexpr float kLeft = 10.0f, kWide = 1184.0f, kTop = 744.0f, kHigh = 464.0f;

        // The spells of the Battle Mage stand by what they are made of, two above two: fire, water, earth, air, the mind. That far from each other.
        constexpr size_t kBlock = 2;
        constexpr float kApart = 9.0f;
        bool inBlocks(int hero) { return hero == 3; }

        struct Layout
        {
            float cell, row, disc;
            size_t rows;
        };

        Layout layoutOf(const std::vector<std::vector<int>>& rows)
        {
            size_t longest = 8;
            for (const auto& r : rows)
            {
                longest = std::max(longest, r.size());
            }
            Layout l;
            l.rows = std::max<size_t>(rows.size(), 1);
            l.cell = kWide / static_cast<float>(longest);
            l.row = kHigh / static_cast<float>(l.rows);
            l.disc = std::min({120.0f, l.cell - 14.0f, l.row - 78.0f});
            return l;
        }

    }

    const std::vector<std::vector<int>>& artRows(int hero)
    {
        // Hits and shots above, spells below; a kick is no art of the page. What belongs together stands together, the usual ones first. Each of them has a rune:
        // the Vampiress' above are for both of her forms, those below for the night; below, the Dwarf has what his people have built; a Daemon's above are her
        // shapes, each with its blow.
        static const std::vector<std::vector<int>> kRows[10] = {
            {},
            {{1070, 1071, 1069, 1017, 1020, 1054, 1018, 1019}, {22, 21, 18, 19, 20, 15, 13, 17}},
            {{1058, 1059, 1057, 1010, 1003}, {1012, 1013, 1014, 1015, 1016}},
            {{5, 11, 34, 35, 26, 2, 28, 29, 7, 32}, {24, 23, 27, 4, 25, 16, 33, 1, 30, 31}},
            {{1065, 1066, 1067, 1042, 1043, 1044, 1047, 1048}, {1045, 1046, 1049, 1050, 1051, 1052, 1053}},
            {{1062, 1061, 1063, 1006, 1007, 1008, 1004, 1005}, {42, 36, 37, 38, 39, 40, 41, 3}},
            {{1074, 1075, 1073, 1024, 1026, 1028, 1022}, {1032, 1030, 1031, 1033, 1034, 1035, 1036, 1037}},
            {},
            {{1079, 1078, 1080, 1083, 1084, 1082, 1089}, {1087, 1086, 1085, 56, 57, 58, 59, 55}},
            {{1097, 1094, 1098, 1099, 1100}, {63, 62, 67, 66, 60, 64, 65}},
        };
        return kRows[hero >= 0 && hero < 10 ? (hero == 7 ? 6 : hero) : 0];
    }

    std::vector<int> artPages(const Hero& hero, Scene::Shown shown)
    {
        std::vector<int> all;
        const auto& rows = artRows(hero.kind);
        size_t longest = 0;
        for (const auto& r : rows)
        {
            longest = std::max(longest, r.size());
        }
        // Row by row, or block by block.
        const size_t wide = inBlocks(hero.kind) ? kBlock : longest;
        for (size_t from = 0; from < longest; from += wide)
        {
            for (const auto& r : rows)
            {
                for (size_t i = from; i < std::min(from + wide, r.size()); ++i)
                {
                    if (shown == Scene::Shown::All || isSpell(r[i]) == (shown == Scene::Shown::Spells))
                    {
                        all.push_back(r[i]);
                    }
                }
            }
        }
        return all;
    }

    int artPage(const Hero& hero, int wanted, Scene::Shown shown)
    {
        const std::vector<int> all = artPages(hero, shown);
        const auto there = [&](int art) { return std::find(all.begin(), all.end(), art) != all.end(); };
        if (there(pageArt(wanted)))
        {
            return pageArt(wanted);
        }
        // The first that he knows; a kick has no page.
        const auto known = std::find_if(hero.known.begin(), hero.known.end(), [&](const Hero::Known& k) { return there(pageArt(k.id)); });
        return known != hero.known.end() ? pageArt(known->id) : all.empty() ? 0 : all[0];
    }

    std::vector<std::wstring> named(const std::wstring& name, Style& style, float wide, size_t most)
    {
        const Style asked = style;
        std::vector<std::wstring> lines = Draw::wrap(name, style, wide);
        for (int turn = 0; turn < 6 && (lines.size() > most || std::any_of(lines.begin(), lines.end(), [&](const std::wstring& s) { return Draw::wide(s, style) > wide + 2.0f; })); ++turn)
        {
            style = style.at(style.size - 1.0f, style.line);
            lines = Draw::wrap(name, style, wide);
        }
        // What stands in brackets says what the art is like. Where it would cost much of the letters' size it is left to the card, which has the whole name.
        const size_t bracket = name.find_first_of(L"(\uFF08");
        if (style.size < asked.size - 2.0f && bracket != std::wstring::npos && bracket > 1)
        {
            style = asked;
            return named(name.substr(0, name[bracket - 1] == L' ' ? bracket - 1 : bracket), style, wide, most);
        }
        // Two single words are too long for the ten in a row of the Battle Mage: they are parted where their languages part them.
        struct Long
        {
            std::wstring_view word;
            size_t at;
        };
        for (const Long& l : {Long{L"Phasenverschiebung", 6}, Long{L"Teletransportaci\u00F3n", 9}})
        {
            if (style.size < asked.size - 2.0f && name == l.word)
            {
                style = asked;
                return named(name.substr(0, l.at) + L"- " + name.substr(l.at), style, wide, most);
            }
        }
        // As narrow as that many lines allow: neighbours stand further apart, and no line is left with a single letter.
        while (lines.size() > 1 && lines.size() <= most)
        {
            float widest = 0.0f;
            for (const std::wstring& s : lines)
            {
                widest = std::max(widest, Draw::wide(s, style));
            }
            std::vector<std::wstring> closer = Draw::wrap(name, style, widest - 1.0f);
            if (closer.size() != lines.size() || std::any_of(closer.begin(), closer.end(), [&](const std::wstring& s) { return Draw::wide(s, style) >= widest; }))
            {
                break;
            }
            lines = std::move(closer);
        }
        return lines;
    }

    std::vector<Named> artNames(const std::function<std::wstring(int art)>& nameOf, int hero, size_t row, float& cell)
    {
        const std::vector<int>& arts = artRows(hero)[row];
        const Layout l = layoutOf(artRows(hero));
        const float small = std::min(1.0f, l.cell / 148.0f);
        const Style names = kSmall.at(std::max(19.0f, 23.0f * small), 25.0f * std::max(small, 0.84f));
        // Where there are fewer of them their names have more room.
        cell = inBlocks(hero) ? (kWide - kApart * static_cast<float>(arts.size() / kBlock - 1)) / static_cast<float>(arts.size()) :
            std::min(kWide / static_cast<float>(arts.size()), l.cell * 1.25f);
        std::vector<Named> said(arts.size());
        const auto between = [&](const Named& a, const Named& b)
        {
            float least = cell;
            for (size_t k = 0; k < std::min(a.lines.size(), b.lines.size()); ++k)
            {
                least = std::min(least, cell - (Draw::wide(a.lines[k], a.style) + Draw::wide(b.lines[k], b.style)) * 0.5f);
            }
            return least;
        };
        for (size_t i = 0; i < said.size(); ++i)
        {
            const std::wstring name = nameOf(arts[i]);
            Named& n = said[i];
            n.style = names;
            n.lines = named(name, n.style, cell, 2);
            if (i == 0 || said[i - 1].lines.empty() || n.lines.empty())
            {
                continue;
            }
            // Where two would touch, the wider one takes a second line.
            Named& before = said[i - 1];
            const float here = Draw::wide(n.lines[0], n.style), there = Draw::wide(before.lines[0], before.style);
            if (between(before, n) >= 8.0f)
            {
                continue;
            }
            const bool mine = n.lines.size() == 1 && n.lines[0].find(L' ') != std::wstring::npos, other = before.lines.size() == 1 && before.lines[0].find(L' ') != std::wstring::npos;
            if (mine && (here >= there || !other))
            {
                n.lines = Draw::wrap(name, n.style, here - 1.0f);
            }
            else if (other)
            {
                before.lines = Draw::wrap(nameOf(arts[i - 1]), before.style, there - 1.0f);
            }
        }
        // And where that isn't enough, smaller letters for both of them.
        for (size_t i = 1; i < said.size(); ++i)
        {
            for (int turn = 0; turn < 4 && between(said[i - 1], said[i]) < 8.0f; ++turn)
            {
                for (Named* const n : {&said[i - 1], &said[i]})
                {
                    n->style = n->style.at(n->style.size - 1.0f, n->style.line);
                }
            }
        }
        return said;
    }

    void drawArts(Source& source, const Scene& scene)
    {
        // The game's picture of the page stays, so faint that the names can be read. It reaches under the frame: that goes over it again.
        drawPageLeather();
        drawPageFrame(source, scene, 1);
        const Hero* hero = source.hero();
        if (!hero)
        {
            return;
        }
        const std::vector<std::vector<int>>& rows = artRows(hero->kind);
        const Layout l = layoutOf(rows);
        const float under = l.disc + 1.0f;
        // The rings after all of the discs: two pictures, two draws.
        struct Ring
        {
            float x, y;
            Color tint;
        };
        std::vector<Ring> rings;
        struct Key
        {
            float x, y;
            std::wstring name;
        };
        std::vector<Key> keys;
        for (size_t r = 0; r < rows.size(); ++r)
        {
            const float top = kTop + 8.0f + static_cast<float>(r) * l.row;
            float cell = 0.0f;
            const std::vector<Named> said = artNames([&](int art) { return source.artName(source.artNow(art)); }, hero->kind, r, cell);
            const bool blocks = inBlocks(hero->kind);
            const float from = blocks ? kLeft : kLeft + (kWide - static_cast<float>(rows[r].size()) * cell) * 0.5f;
            if (r && !blocks)
            {
                Draw::rule(22.0f, top - 12.0f, 1156.0f);
            }
            else if (blocks && !r)
            {
                for (size_t i = kBlock; i < rows[r].size(); i += kBlock)
                {
                    Draw::ruleDown(std::round(from + static_cast<float>(i) * cell + (static_cast<float>(i / kBlock) - 0.5f) * kApart), kTop + 2.0f, kHigh - 18.0f);
                }
            }
            for (size_t i = 0; i < rows[r].size(); ++i)
            {
                const int id = rows[r][i];
                const float x = from + static_cast<float>(i) * cell + (blocks ? static_cast<float>(i / kBlock) * kApart : 0.0f), disc = x + (cell - l.disc) * 0.5f;
                const Hero::Known* known = hero->art(id);
                const uint32_t rune = source.runeOf(id);
                const Color tint = known ? Ink::None : rune ? 0xF2FFFFFF : 0xB8FFFFFF, ring = known ? Ink::None : rune ? 0xE6FFFFFF : 0x99FFFFFF;
                Draw::art(hero->kind, source.artNow(id), known != nullptr, disc, top, l.disc, tint);
                rings.push_back({disc, top, ring});
                if (known && known->key)
                {
                    keys.push_back({disc, top, L"F" + std::to_wstring(known->key)});
                }
                const std::vector<std::wstring>& lines = said[i].lines;
                const Style& style = said[i].style;
                for (size_t k = 0; k < lines.size() && k < 2; ++k)
                {
                    Draw::textCenter(lines[k], x, top + under + static_cast<float>(k) * style.line, cell, style.in(known ? 0xFFFFFFFF : rune ? Ink::Yellow : Ink::Pale));
                }
                const float state = top + under + 2.0f * style.line + 3.0f;
                if (known)
                {
                    std::wstring s = Words::with(Word::Level, std::to_wstring(known->whole()));
                    const std::wstring time = recharge(source, *hero, id, known->whole());
                    // Ten in a row: the two would touch those beside them, so one stands below the other.
                    if (cell < 130.0f)
                    {
                        Draw::textCenter(time, x, state + 21.0f, cell, kSmall.in(Ink::Green));
                    }
                    else
                    {
                        s += time.empty() ? L"" : L" \u00B7 " + time;
                    }
                    Draw::textCenter(s, x, state, cell, Draw::fit(s, kSmall.in(known->more ? Ink::Blue : Ink::Green), cell - 8.0f));    // blue: with what his things add, as on his sheet
                }
                else if (rune)
                {
                    const std::wstring s = Words::of(Word::HaveRune);
                    Draw::textCenter(s, x, state, cell, Draw::fit(s, kSmall.in(Ink::Yellow), cell - 4.0f));
                }
                if (const Thing* thing = rune ? source.thing(rune) : nullptr)
                {
                    figure(*thing, disc + l.disc - 36.0f, top - 2.0f, 46.0f, 46.0f);
                }
                Zones::add(Spot::Art, id, x - 2.0f, top - 8.0f, cell + 4.0f, l.row - 8.0f);
            }
        }
        for (const Ring& ring : rings)
        {
            Draw::piece(Piece::DiscRing, ring.x, ring.y, l.disc, l.disc, ring.tint);
        }
        // Where the game's own page has them: at the lower right.
        for (const Key& key : keys)
        {
            Draw::textRight(key.name, key.x, key.y + l.disc - 36.0f, l.disc + 3.0f, kSmall.at(26.0f).in(Ink::White));
        }
    }
}
