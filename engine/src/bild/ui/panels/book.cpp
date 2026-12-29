#include "ui/panels/windows.h"
#include "ui/panels/curves.h"
#include "ui/panels/lore.h"

// The book: two pages of the hero's chapter, his skills and his arts, each with one of them in full on the right-hand page.
namespace Panels
{
    namespace
    {
        // The three inks of the game's book; no shadow on parchment.
        constexpr Color kInk = 0xFF14145C, kSepia = 0xFF43331A, kRed = 0xFFA00E0E, kLine = 0xFF8A6B43;
        constexpr Style on(Style s, Color c)
        {
            s.color = c;
            s.shadow = false;
            return s;
        }
        constexpr float kLeft = 616.0f, kRight = 1346.0f, kColumn = 580.0f;

        void heading(std::wstring_view s, float x)
        {
            Draw::textCenter(s, x, 306.0f, kColumn, Draw::fit(s, on(kTitle.at(42.0f, 46.0f), kRed), kColumn));
            Draw::piece(Piece::BookFlourish, x + 7.0f, 370.0f);
        }

        // Smaller letters where it would be more than `most` lines.
        std::vector<std::wstring> wrapped(std::wstring_view s, float w, Style& style, size_t most)
        {
            std::vector<std::wstring> lines = Draw::wrap(s, style, w);
            for (int turn = 0; turn < 6 && lines.size() > most; ++turn)
            {
                style = style.at(style.size - 1.0f, style.line - 1.0f);
                lines = Draw::wrap(s, style, w);
            }
            return lines;
        }

        // Up to `most` lines, and only what doesn't even fit in small letters cut off.
        float paragraph(std::wstring_view s, float x, float y, float w, Style style, size_t most = 99)
        {
            const std::vector<std::wstring> lines = wrapped(s, w, style, most);
            for (size_t i = 0; i < lines.size() && i < most; ++i)
            {
                Draw::text(i + 1 == most && lines.size() > most ? lines[i] + L" ..." : lines[i], x, y, style);
                y += style.line;
            }
            return y;
        }

        float tall(std::wstring_view s, float w, Style style, size_t most)
        {
            const size_t lines = std::min(wrapped(s, w, style, most).size(), most);
            return static_cast<float>(lines) * style.line;
        }

        // The two pages, over the game's own binding with its tabs and its bookmarks: each hero has his face on those, and only the marks of what he knows.
        void pages(const Scene& scene)
        {
            const bool arts = scene.book == Scene::Book::Arts;
            if (scene.alone)
            {
                // The Wood Elf's, for the pictures of the tests.
                Draw::piece(Piece::BookTabLeft, 628.0f, 180.0f);
                Draw::piece(Piece::BookTabHero, 763.0f, 135.0f);
                Draw::piece(Piece::BookTabMiddle, 898.0f, 180.0f);
                Draw::piece(Piece::BookTabRight, 1033.0f, 180.0f);
                Draw::piece(Piece::MarkHero, 480.0f, 347.0f);
                Draw::piece(arts ? Piece::MarkSkills : Piece::MarkSkillsUp, 480.0f, 497.0f);
                Draw::piece(arts ? Piece::MarkArtsUp : Piece::MarkArts, 480.0f, 647.0f);
            }
            for (int i = 0; i < 8; ++i)
            {
                if (scene.bookMarks >> i & 1)
                {
                    Zones::add(Spot::BookMark, i, 480.0f, 347.0f + static_cast<float>(i) * 150.0f, 108.0f, 120.0f);
                }
            }
            Draw::piece(arts ? Piece::Page2 : Piece::Page3, 560.0f, 240.0f);
            Draw::piece(arts ? Piece::Page4 : Piece::Page2, 1280.0f, 240.0f);
        }

        void foot(int now, int of)
        {
            Draw::textCenter(std::to_wstring(now) + L"/" + std::to_wstring(of), kRight, 1084.0f, kColumn, on(kText.at(32.0f), kInk));
            Draw::piece(Piece::BookNext, 1868.0f, 1090.0f);
            Zones::add(Spot::BookNext, 0, 1858.0f, 1080.0f, 80.0f, 80.0f);
        }

        // His level and the next, then the round ones that follow; what he can't do yet from the first.
        std::array<int, 5> stages(int level)
        {
            constexpr int kRound[] = {3, 5, 10, 20, 50, 75, 100, 125, 150, 175, 200, 225, 250, 300, 400, 500};
            const int first = std::clamp(level, 1, 250);
            std::array<int, 5> all = {first, first + 1};
            std::copy_n(std::upper_bound(std::begin(kRound), std::end(kRound), first + 1), 3, all.begin() + 2);
            return all;
        }

        // A row of numbers at five levels, the first of them in red. How much taller than one line it got.
        Draw::Label rowLabel(std::wstring_view word, const std::array<std::wstring, 5>& values, float from, float step, bool head = false)
        {
            const Style style = on(kText, head ? kSepia : kInk);
            return Draw::label(word, style, from + step - Draw::wide(values[0], head ? style : style.at(27.0f)) - kRight - 8.0f);
        }
        float row(std::wstring_view word, const std::array<std::wstring, 5>& values, float y, float from, float step, bool head = false)
        {
            const Style style = on(kText, head ? kSepia : kInk), number = head ? style : style.at(27.0f);
            const Draw::Label label = rowLabel(word, values, from, step, head);
            Draw::text(label, kRight, y);
            y += label.more * 0.5f;
            for (size_t i = 0; i < 5; ++i)
            {
                Draw::textRight(values[i], from + static_cast<float>(i) * step, y, step, Draw::fit(values[i], on(number, i == 0 ? kRed : head ? kSepia : kInk), step - 2.0f));
            }
            return label.more;
        }

        void skillsPage(Source& source, const Scene& scene, const Hero& hero)
        {
            heading(Words::of(Word::YourSkills), kLeft);
            const size_t count = hero.skills.size() + (hero.newSkills > 0 ? 1 : 0);
            // Up to three as large as they please; eight of them share the room down to the attributes.
            const float step = std::min(78.0f, 262.0f / static_cast<float>(std::max<size_t>(count, 1)) * 1.0f), k = step < 60.0f ? step / 78.0f : 1.0f;
            const bool one = step < 46.0f;
            const Style big = on(kText.at(std::max(24.0f, 34.0f * k), std::max(26.0f, 34.0f * k)), kInk), small = on(kSmall.at(std::max(19.0f, 23.0f * k), 27.0f * std::max(k, 0.8f)), kSepia);
            const int shown = hero.skill(scene.bookSkill) ? scene.bookSkill : hero.skills.empty() ? 0 : hero.skills[0].id;
            float y = 440.0f;
            for (const Hero::Skill& s : hero.skills)
            {
                Zones::add(Spot::Skill, s.id, 624.0f, y - 6.0f, 566.0f, step - 10.0f * k);
                if (s.id == shown)
                {
                    drawChosen(624.0f, y - 6.0f, 566.0f, step - 10.0f * k, true);
                }
                const float icon = std::min(30.0f, step - 8.0f);
                Draw::piece(Piece::BookSkill, 632.0f, y + 3.0f * k, icon, icon);
                const std::wstring& name = source.word(Game::SkillName + static_cast<uint32_t>(s.id));
                Draw::text(name, 676.0f, y, Draw::fit(name, big, one ? 250.0f : 400.0f));
                Draw::textRight(std::to_wstring(s.level), 1080.0f, y, 60.0f, big);
                const bool spend = hero.skillPoints > 0;
                Draw::piece(spend ? Piece::PlusLit : Piece::PlusDark, 1152.0f, y + 2.0f, icon, icon);
                if (spend)
                {
                    Zones::add(Spot::SkillPoint, s.id, 1146.0f, y - 2.0f, 44.0f, step - 14.0f * k);
                }
                if (const std::wstring what = gives(source, hero, s.id, s.level, L", "); !one)
                {
                    Draw::text(what, 676.0f, y + 32.0f * k, Draw::fit(what, small, 460.0f));
                }
                y += step;
            }
            if (hero.newSkills > 0)
            {
                const float icon = std::min(30.0f, step - 8.0f);
                Zones::add(Spot::NewSkill, 0, 624.0f, y - 6.0f, 566.0f, step - 10.0f * k);
                Draw::piece(Piece::BookNewSkill, 632.0f, y + 3.0f * k, icon, icon);
                Draw::text(source.word(Game::NewSkill), 676.0f, y, on(big, kRed));
                Draw::piece(Piece::PlusLit, 1152.0f, y + 2.0f, icon, icon);
                if (!one)
                {
                    Draw::text(Words::of(Word::PickOne), 676.0f, y + 32.0f * k, small);
                }
            }

            const auto pair = [&](std::wstring_view word, std::wstring_view value, int column, float top) {
                const float x = column ? 902.0f : 632.0f, w = column ? 288.0f : 236.0f;
                Draw::text(word, x, top, Draw::fit(word, on(kText, kInk), w - Draw::wide(value, kText) - 10.0f));
                Draw::textRight(value, x, top, w, on(kText, kInk));
            };
            Draw::text(Words::capital(source.word(Game::Attributes)), 632.0f, 716.0f, on(kTitle.at(34.0f), kRed));
            const std::wstring names[6] = {source.word(Game::Strength), source.word(Game::Endurance), source.word(Game::Dexterity), Words::of(Word::PhysicalRegen), Words::of(Word::MentalRegen), source.word(Game::Charisma)};
            for (int i = 0; i < 6; ++i)
            {
                pair(names[i], std::to_wstring(hero.attributes[static_cast<size_t>(i)]), i / 3, 762.0f + static_cast<float>(i % 3) * 38.0f);
            }
            Draw::text(Words::of(Word::InBattle), 632.0f, 898.0f, on(kTitle.at(34.0f), kRed));
            // Some the game says only in its own sheet: before the backpack was ever open they aren't known, and the next one takes the place.
            int place = 0;
            const auto next = [&](std::wstring_view word, const std::wstring& value) {
                if (!value.empty())
                {
                    pair(word, value, place % 2, 944.0f + static_cast<float>(place / 2) * 38.0f);
                    ++place;
                }
            };
            next(source.word(Game::Attack), std::to_wstring(withAgility(hero, true, hero.skill(8))));
            next(source.word(Game::Defense), std::to_wstring(withAgility(hero, false, hero.skill(8))));
            next(source.word(Game::Weapon), hero.weapon);
            next(Words::of(Word::Arts), hero.arts);
            next(source.word(Game::Hit), hero.hit);
            next(source.word(Game::Health), hero.healthMost > 0 ? std::to_wstring(hero.healthMost) : std::wstring());
            Draw::textCenter(std::wstring(Words::of(Word::PointsToSpend)) + L": " + std::to_wstring(hero.skillPoints), kLeft, 1084.0f, kColumn, on(kText.at(32.0f), kRed));

            if (!shown)
            {
                return;
            }
            const int level = hero.skill(shown);
            const std::wstring& name = source.word(Game::SkillName + static_cast<uint32_t>(shown));
            heading(name, kRight);
            const Lore::Entry* lore = Lore::skill(source, shown, hero.kind);
            const Style says = on(kText.at(33.0f, 38.0f), kInk), tip = on(kText.at(28.0f, 33.0f), kSepia);
            float at = paragraph(lore ? lore->says : source.word(Game::SkillText + static_cast<uint32_t>(shown)), kRight, 432.0f, kColumn, lore ? says : on(kText.at(28.0f, 33.0f), kInk), lore ? 4 : 8);
            if (lore && !lore->tip.empty())
            {
                at = paragraph(lore->tip, kRight, std::max(at + 6.0f, 520.0f), kColumn, tip, 4);
            }
            const std::span<const Curves::Effect> effects = Curves::of(shown);
            at = std::max(at + 12.0f, 640.0f);
            if (!effects.empty())
            {
                const int early[5] = {level, level + 1, 10, 20, 50}, first[5] = {1, 2, 5, 10, 25}, round = ((level + 1) / 25 + 1) * 25,
                    late[5] = {level, level + 1, std::min(round, 253), std::min(round + 25, 254), 255};
                const int* levels = level <= 1 ? first : level < 9 ? early : late;
                std::array<std::wstring, 5> values;
                for (size_t i = 0; i < 5; ++i)
                {
                    values[i] = std::to_wstring(levels[i]);
                }
                row(source.word(Game::Level), values, at, 1490.0f, 87.0f, true);
                Draw::rule(kRight, at + 38.0f, kColumn, kLine, 2.0f);
                at += 46.0f;
                for (const Curves::Effect& e : effects)
                {
                    for (size_t i = 0; i < 5; ++i)
                    {
                        values[i] = Curves::shown(e, levels[i], hero.level);
                    }
                    at += 40.0f + row(Words::capital(Words::of(e.what == Word::WeaponDamage || e.what == Word::SpellDamage ? Word::Damage : e.what)), values, at, 1490.0f, 87.0f);
                }
                at += 34.0f;
            }
            if (shown == 8 && !effects.empty() && hero.attackTimes > 0.0f && hero.defenseTimes > 0.0f)
            {
                Draw::text(Words::of(Word::NextPoint), kRight, at, on(kTitle, kRed));
                Draw::text(Words::with(Word::FromTo, source.word(Game::Attack), std::to_wstring(withAgility(hero, true, level)), std::to_wstring(withAgility(hero, true, level + 1))), kRight, at + 48.0f, on(kText, kInk));
                Draw::text(Words::with(Word::FromTo, source.word(Game::Defense), std::to_wstring(withAgility(hero, false, level)), std::to_wstring(withAgility(hero, false, level + 1))), kRight, at + 86.0f, on(kText, kInk));
                at += 148.0f;
            }
            if (!effects.empty() && Curves::bends(shown))
            {
                paragraph(Words::of(Word::CurveBends), kRight, at, kColumn, tip, static_cast<size_t>(std::clamp((1084.0f - at) / tip.line, 0.0f, 3.0f)));
            }
            const auto found = std::find_if(hero.skills.begin(), hero.skills.end(), [&](const Hero::Skill& s) { return s.id == shown; });
            foot(static_cast<int>(found - hero.skills.begin()) + 1, static_cast<int>(hero.skills.size()));
        }

        void artsPage(Source& source, const Scene& scene, const Hero& hero)
        {
            const std::vector<int> all = artPages(hero, scene.bookShown);
            heading(source.word(std::all_of(all.begin(), all.end(), &isSpell) && !all.empty() ? Game::BookSpells : Game::BookArts), kLeft);
            if (all.empty())
            {
                return;
            }
            const int shown = artPage(hero, scene.bookArt, scene.bookShown);
            const int columns = all.size() > 16 ? 5 : 4;
            const size_t rows = (all.size() + static_cast<size_t>(columns) - 1) / static_cast<size_t>(columns);
            const float cell = 576.0f / static_cast<float>(columns), step = std::min(rows < 4 ? 190.0f : 163.0f, 652.0f / static_cast<float>(rows)), disc = std::min(104.0f, step - 50.0f);
            const Style names = on(kSmall.at(columns == 4 ? 21.0f : 18.0f, columns == 4 ? 21.0f : 18.0f), kInk);
            for (size_t i = 0; i < all.size(); ++i)
            {
                const int id = all[i];
                const float x = 620.0f + static_cast<float>(i % static_cast<size_t>(columns)) * cell, y = 424.0f + static_cast<float>(i / static_cast<size_t>(columns)) * step, at = x + (cell - disc) * 0.5f;
                const bool known = hero.art(id) != nullptr;
                const uint32_t rune = source.runeOf(id);
                Zones::add(Spot::Art, id, x, y - 6.0f, cell, step - 1.0f);
                if (id == shown)
                {
                    drawChosen(x, y - 6.0f, cell, step - 1.0f, true);
                }
                Draw::art(hero.kind, id, known, at, y, disc, known ? Ink::None : 0xCCFFFFFF);
                if (const Thing* thing = rune ? source.thing(rune) : nullptr)
                {
                    figure(*thing, at + disc - 34.0f, y - 4.0f, 42.0f, 42.0f);
                }
                const std::wstring name = source.artName(id);
                const size_t most = std::max<size_t>(2, static_cast<size_t>((step - disc - 6.0f) / names.line));
                Style style = names;
                const std::vector<std::wstring> lines = named(name, style, cell - 6.0f, most);
                for (size_t k = 0; k < lines.size() && k < most; ++k)
                {
                    Draw::textCenter(lines[k], x, y + disc + 2.0f + static_cast<float>(k) * names.line, cell, Draw::fit(lines[k], known ? on(style, kRed) : style, cell));
                }
            }

            for (size_t i = 0; i < all.size(); ++i)
            {
                const float x = 620.0f + static_cast<float>(i % static_cast<size_t>(columns)) * cell, y = 424.0f + static_cast<float>(i / static_cast<size_t>(columns)) * step;
                Draw::piece(Piece::DiscRing, x + (cell - disc) * 0.5f, y, disc, disc);
            }

            const Hero::Known* known = hero.art(shown);
            const uint32_t rune = source.runeOf(shown);
            const Lore::Entry* lore = Lore::art(source.language(), shown);
            const std::wstring name = source.artName(shown);
            heading(name, kRight);
            Draw::art(hero.kind, shown, true, kRight, 432.0f);
            Draw::piece(Piece::DiscRing, kRight, 432.0f);
            const float said = paragraph(lore ? lore->says : source.artSays(shown), 1484.0f, 436.0f, 442.0f, lore ? on(kText.at(32.0f, 37.0f), kInk) : on(kText.at(27.0f, 31.0f), kInk), lore ? 4 : 9);

            // The numbers at five levels: the game's words for them.
            const int have = known ? known->whole() : 0;
            const std::array<int, 5> levels = stages(have);
            constexpr float kFirst = 1480.0f, kStep = 90.0f, kRow = 38.0f, kEnd = 1080.0f;
            struct Numbers
            {
                std::wstring label;
                std::array<std::wstring, 5> at;
            };
            std::vector<Numbers> table;
            Numbers head = {source.word(Game::Level)}, again = {Words::of(Word::Recharge)};
            for (size_t i = 0; i < 5; ++i)
            {
                head.at[i] = std::to_wstring(levels[i]);
                again.at[i] = recharge(source, hero, shown, levels[i]);
                for (Line& l : source.artNumbers(shown, levels[i]))
                {
                    auto at = std::find_if(table.begin(), table.end(), [&](const Numbers& n) { return n.label == l.label && n.at[i].empty(); });
                    at = at == table.end() ? table.insert(at, Numbers{l.label}) : at;
                    at->at[i] = std::move(l.value);
                }
            }
            const bool charges = !again.at[0].empty();
            if (charges)
            {
                table.push_back(std::move(again));
            }

            // What stands below them: his rune, the advice, the skills that help.
            const Style body = on(kText.at(28.0f, 33.0f), kInk), sepia = on(kText.at(28.0f, 33.0f), kSepia);
            constexpr float kBeside = 1450.0f, kNarrow = 476.0f;
            const Thing* const thing = rune ? source.thing(rune) : nullptr;
            std::wstring reads, socket, helps;
            float runeHigh = 0.0f, below = 0.0f;
            if (thing)
            {
                reads = Words::of(Word::ReadLearns);
                if (known)
                {
                    std::wstring list;
                    for (const Line& l : source.artNumbers(shown, have + 1))
                    {
                        list += (list.empty() ? L"" : L", ") + l.label + L" " + l.value;
                    }
                    const std::wstring next = recharge(source, hero, shown, have + 1);
                    list += next.empty() ? L"" : (list.empty() ? L"" : L", ") + std::wstring(Words::of(Word::Recharge)) + L" " + next;
                    reads = list.empty() ? std::wstring() : Words::with(Word::ReadIt, list);
                }
                const std::wstring socketed = known ? recharge(source, hero, shown, have, true) : std::wstring();
                socket = L"+10% " + std::wstring(Words::of(isSpell(shown) ? Word::AllResistances : Word::AttackDefense));
                socket = Words::with(Word::SocketIt, socketed.empty() ? socket : std::wstring(Words::of(Word::Recharge)) + L" " + socketed + L", " + socket);
                runeHigh = std::max(42.0f + (reads.empty() ? 0.0f : tall(reads, kNarrow, body, 3)) + tall(socket, kNarrow, body, 3), 140.0f) + 8.0f;
            }
            if (lore)
            {
                for (const int s : lore->helped)
                {
                    helps += (helps.empty() ? L"" : L", ") + source.word(Game::SkillName + static_cast<uint32_t>(s));
                }
                helps = helps.empty() ? helps : Words::with(Word::ImprovedBy, helps);
                below = tall(lore->tip, kColumn, sepia, 3) + (helps.empty() ? 0.0f : 4.0f + tall(helps, kColumn, sepia, 1));
            }

            // As many rows as there is room for; the recharge stays.
            float y = std::max(590.0f, said + 8.0f);
            const auto high = [&] {
                float sum = 0.0f;
                for (const Numbers& n : table)
                {
                    sum += kRow + rowLabel(n.label, n.at, kFirst, kStep).more;
                }
                return sum;
            };
            while (table.size() > 2 && y + 52.0f + high() + runeHigh + below > kEnd)
            {
                table.erase(table.end() - (charges ? 2 : 1));
            }
            row(head.label, head.at, y, kFirst, kStep, true);
            Draw::rule(kRight, y + 38.0f, kColumn, kLine, 2.0f);
            y += 46.0f;
            for (const Numbers& n : table)
            {
                y += kRow + row(n.label, n.at, y, kFirst, kStep);
            }
            y = std::max(y + 6.0f, 748.0f);
            if (thing)
            {
                Draw::text(Words::of(Word::YourRune), kRight, y, on(kTitle, kRed));
                figure(*thing, 1350.0f, y + 52.0f, 84.0f, 84.0f);
                const float at = reads.empty() ? y + 42.0f : paragraph(reads, kBeside, y + 42.0f, kNarrow, body, 3);
                paragraph(socket, kBeside, at, kNarrow, body, 3);
                y += runeHigh;
            }
            if (lore)
            {
                y = paragraph(lore->tip, kRight, std::clamp(926.0f, y, std::max(y, kEnd - below)), kColumn, sepia, 3);
                if (!helps.empty())
                {
                    paragraph(helps, kRight, y + 4.0f, kColumn, sepia, y > 1010.0f ? 1 : 2);
                }
            }
            foot(static_cast<int>(std::find(all.begin(), all.end(), shown) - all.begin()) + 1, static_cast<int>(all.size()));
        }
    }

    void drawBook(Source& source, const Scene& scene)
    {
        const Hero* hero = source.hero();
        if (!hero)
        {
            return;
        }
        // What stands above the pages and beside them is the game's own: its tabs and its bookmarks take their clicks themselves.
        Zones::add(Spot::Wall, 0, 480.0f, 130.0f, 1580.0f, 1080.0f);
        Zones::add(Spot::Wall, kShut, 588.0f, 300.0f, 1330.0f, 910.0f);
        pages(scene);
        scene.book == Scene::Book::Skills ? skillsPage(source, scene, *hero) : artsPage(source, scene, *hero);
    }
}
