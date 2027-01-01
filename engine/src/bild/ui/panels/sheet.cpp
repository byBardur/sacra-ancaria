#include "ui/panels/windows.h"
#include "ui/panels/curves.h"
#include <span>

// The hero's sheet: attributes and skills together, what he wears, the numbers of the battle.
namespace Panels
{
    namespace
    {
        constexpr float kX = 1863.0f, kY = 19.0f, kWide = 497.0f;

        // Where its parts begin, in lines from the top of the screen.
        struct Heights
        {
            float name, attributes, values, line, skills, first, room, worn, numbers, foot;
            bool points;        // a line of their own for the points to spend, else they stand in the title
        };
        constexpr Heights kTall = {50.0f, 94.0f, 140.0f, 33.0f, 250.0f, 297.0f, 379.0f, 713.0f, 1219.0f, 1425.0f, true};
        constexpr Heights kTight = {38.0f, 77.0f, 119.0f, 29.0f, 210.0f, 254.0f, 352.0f, 713.0f - kTightUp, 1101.0f, 1287.0f, false};
        constexpr Style kPale = kText.in(Ink::Pale);

        // Where the game's own window has the places of each hero: what he wears it draws there itself.
        struct Slot
        {
            Place place;
            float x, y;
        };
        constexpr Slot kSeraphim[] = {
            {Place::Head, 2050, 740}, {Place::Shoulders, 2200, 740}, {Place::Body, 1900, 878}, {Place::Wings, 2050, 878}, {Place::Amulet1, 2260, 867}, {Place::Ring1, 2260, 938},
            {Place::Ring2, 2260, 1006}, {Place::Arms, 1900, 1077}, {Place::Feet, 2050, 1077}, {Place::Belt, 2200, 1077},
        };
        constexpr Slot kGladiator[] = {
            {Place::Head, 2050, 740}, {Place::Shoulders, 2200, 740}, {Place::Arms, 1900, 870}, {Place::Body, 2050, 878}, {Place::Amulet1, 2230, 882}, {Place::Ring1, 2200, 953},
            {Place::Ring2, 2260, 953}, {Place::Gloves, 1900, 1001}, {Place::Feet, 1900, 1077}, {Place::Legs, 2050, 1077}, {Place::Belt, 2200, 1077},
        };
        // The Battle Mage and the Wood Elf.
        constexpr Slot kMage[] = {
            {Place::Head, 2050, 740}, {Place::Arms, 1900, 870}, {Place::Body, 2050, 878}, {Place::Amulet1, 2200, 882}, {Place::Amulet2, 2260, 882}, {Place::Ring1, 2200, 953},
            {Place::Ring2, 2260, 953}, {Place::Ring3, 2200, 1024}, {Place::Ring4, 2260, 1024}, {Place::Gloves, 1900, 1001}, {Place::Feet, 1900, 1077}, {Place::Legs, 2050, 1077},
            {Place::Belt, 2200, 1137},
        };
        // The Dark Elf, the Vampiress and the Daemon.
        constexpr Slot kDarkElf[] = {
            {Place::Head, 2050, 740}, {Place::Shoulders, 2200, 740}, {Place::Arms, 1900, 870}, {Place::Body, 2050, 878}, {Place::Amulet1, 2230, 882}, {Place::Ring1, 2200, 953},
            {Place::Ring2, 2260, 953}, {Place::Ring3, 2200, 1024}, {Place::Ring4, 2260, 1024}, {Place::Gloves, 1900, 1001}, {Place::Feet, 1900, 1077}, {Place::Legs, 2050, 1077},
            {Place::Belt, 2200, 1137},
        };
        constexpr Slot kDwarf[] = {
            {Place::Head, 2050, 740}, {Place::Cannon, 2200, 740}, {Place::Shoulders, 1900, 870}, {Place::Body, 2050, 878}, {Place::Amulet1, 2200, 987}, {Place::Amulet2, 2260, 987},
            {Place::Ring1, 2200, 1051}, {Place::Ring2, 2260, 1051}, {Place::Ring3, 2200, 1115}, {Place::Ring4, 2260, 1115}, {Place::Gloves, 1900, 1001}, {Place::Feet, 1900, 1077},
            {Place::Belt, 2050, 1077},
        };

        std::span<const Slot> slotsOf(int hero)
        {
            switch (hero)
            {
            case 1: return kSeraphim;
            case 2: return kGladiator;
            case 3: case 5: return kMage;
            case 8: return kDwarf;
            default: return kDarkElf;
            }
        }

        Piece pieceOf(Place place, int hero)
        {
            switch (place)
            {
            case Place::Head: return Piece::SlotHelmet;
            case Place::Body: return Piece::SlotArmor;
            case Place::Belt: return hero <= 2 ? Piece::SlotBeltWide : Piece::SlotBelt;
            case Place::Cannon: return Piece::SlotBelt;         // the game has no picture of its own for that, and takes this one
            case Place::Feet: return Piece::SlotBoots;
            case Place::Gloves: return Piece::SlotGloves;
            case Place::Arms: return Piece::SlotArms;
            case Place::Amulet1: case Place::Amulet2: return Piece::SlotAmulet;
            case Place::Shoulders: return Piece::SlotShoulders;
            case Place::Legs: return Piece::SlotLegs;
            case Place::Wings: return Piece::SlotWings;
            default: return Piece::SlotRing;
            }
        }

        void title(const std::wstring& word, float y)
        {
            Draw::piece(Piece::TitleBar, 1887.0f, y, 449.0f, 39.0f);
            Draw::textCenter(word, 1887.0f, y + 1.0f, 449.0f, Draw::fit(word, kText.at(31.0f, 36.0f).in(Ink::Yellow), 380.0f));
        }

        // A word and its value over `w` lines, the word smaller if both don't fit.
        void pair(std::wstring_view word, std::wstring_view value, float x, float y, float w, Color color = Ink::White)
        {
            const float room = w - Draw::wide(value, kText) - 10.0f;
            Draw::text(word, x, y, Draw::fit(word, kText, room));
            Draw::textRight(value, x, y, w, kText.in(color));
        }

        // Of the kinds of damage of what he wields the greatest.
        Piece damageKind(Source& source)
        {
            Piece piece = Piece::DamagePhysical;
            const uint32_t id = source.wielded();
            const Thing* weapon = id ? source.thing(id) : nullptr;
            float most = 0.0f;
            for (int kind = 0; weapon && kind < 4; ++kind)
            {
                const std::wstring* value = weapon->value(source.word(Game::Physical + static_cast<uint32_t>(kind)));
                float low = 0.0f, high = 0.0f;
                wchar_t unit = 0;
                if (value && number(*value, low, high, unit) && !unit && high > most)
                {
                    most = high;
                    piece = static_cast<Piece>(static_cast<int>(Piece::DamagePhysical) + kind);
                }
            }
            return piece;
        }
    }

    void drawSheet(Source& source, const Scene& scene)
    {
        const Hero* hero = source.hero();
        if (!hero)
        {
            return;
        }
        const Heights& at = scene.tight ? kTight : kTall;
        const float high = at.foot - kY, last = at.foot - 10.0f - 1211.0f;
        Zones::add(Spot::Wall, kShut, kX, 0.0f, kWide, at.foot);
        Draw::part(Piece::Sheet1, 0.0f, 0.0f, 479.0f, 700.0f, kX + 9.0f, kY + 12.0f, 479.0f, 700.0f);
        Draw::part(Piece::Sheet2, 0.0f, 0.0f, 479.0f, 480.0f, kX + 9.0f, 731.0f, 479.0f, 480.0f);
        Draw::part(Piece::Sheet3, 0.0f, 0.0f, 479.0f, last, kX + 9.0f, 1211.0f, 479.0f, last);

        const std::wstring level = source.word(Game::Level) + L" " + std::to_wstring(hero->level);
        const Style levelStyle = kText.at(34.0f, 38.0f);
        Draw::textRight(level, 2110.0f, at.name, 200.0f, levelStyle);
        Draw::text(hero->name, 1890.0f, at.name, Draw::fit(hero->name, kText.at(36.0f, 38.0f).in(0xFF35D835), 410.0f - Draw::wide(level, levelStyle)));

        // The attributes in two columns.
        title(source.word(Game::Attributes), at.attributes);
        // How many points are left, in the title as the game has them.
        const auto left = [](int points, float y) { Draw::textRight(std::to_wstring(points), 2238.0f, y + 2.0f, 60.0f, kText.at(33.0f, 36.0f).in(Ink::Yellow)); };
        const std::wstring names[6] = {source.word(Game::Strength), source.word(Game::Endurance), source.word(Game::Dexterity), Words::of(Word::PhysicalRegen), Words::of(Word::MentalRegen), source.word(Game::Charisma)};
        const bool more = hero->attributePoints > 0;
        if (more)
        {
            left(hero->attributePoints, at.attributes);
        }
        for (int i = 0; i < 6; ++i)
        {
            const float x = i < 3 ? 1892.0f : 2112.0f, y = at.values + static_cast<float>(i % 3) * at.line, w = i < 3 ? 196.0f : 220.0f;
            pair(names[i], std::to_wstring(hero->attributes[static_cast<size_t>(i)]), x, y, more ? w - 32.0f : w);
            Zones::add(Spot::Attribute, i, x - 4.0f, y, w + 8.0f, at.line);
            if (more)
            {
                Draw::piece(Piece::PlusLit, x + w - 27.0f, y + 3.0f, at.line - 5.0f, at.line - 5.0f);
                Zones::add(Spot::AttributePoint, i, x + w - 29.0f, y, 34.0f, at.line);
            }
        }
        Draw::ruleDown(2099.0f, at.values + 4.0f, 3.0f * at.line - 7.0f);

        // The skills with what they give at once; or those he may pick a new one from, with what they would.
        const bool picking = !scene.picks.empty();
        title(source.word(picking ? Game::NewSkill : Game::Skills), at.skills);
        if (!at.points && !picking && hero->skillPoints > 0)
        {
            left(hero->skillPoints, at.skills);
        }
        const bool fresh = !picking && hero->newSkills > 0;
        const size_t rows = picking ? scene.picks.size() + (at.points ? 0 : 1) : hero->skills.size() + (fresh ? 1 : 0);
        const float row = std::min(66.0f, std::floor(at.room / static_cast<float>(std::max<size_t>(rows, 1))));
        const bool tight = row < 60.0f;
        const Style large = tight ? kText.at(27.0f, 28.0f) : kText, small = tight ? kSmall.at(20.0f, 20.0f).in(Ink::Pale) : kSmall.in(Ink::Pale);
        const float below = tight ? std::min(25.0f, row - 21.0f) : 31.0f, plus = tight ? std::min(30.0f, row - 12.0f) : 30.0f;
        float y = at.first;
        const bool brief = row < 44.0f;             // no room for two lines: what it would give is on its card
        for (const Scene::Pick& p : scene.picks)
        {
            Zones::add(Spot::Pick, p.row, 1883.0f, y - 3.0f, 458.0f, tight ? row : row - 6.0f);
            Draw::text(p.name, 1892.0f, y + (brief ? std::floor((row - 34.0f) * 0.5f) : 0.0f), Draw::fit(p.name, large, 400.0f));
            Draw::piece(Piece::PlusLit, 2305.0f, y + (tight ? 0.0f : 1.0f), plus, plus);
            Zones::add(Spot::PickPoint, p.row, 2302.0f, y - 2.0f, 38.0f, tight ? row - 4.0f : 36.0f);
            const std::wstring gives = p.skill && !brief ? Panels::gives(source, *hero, p.skill, 1, L" \u00B7 ") : std::wstring();
            Draw::text(gives, 1892.0f, y + below, Draw::fit(gives, small, 440.0f));
            y += row;
        }
        for (const Hero::Skill& s : picking ? std::span<const Hero::Skill>() : std::span<const Hero::Skill>(hero->skills))
        {
            Zones::add(Spot::Skill, s.id, 1883.0f, y - 3.0f, 458.0f, tight ? row : row - 6.0f);
            const std::wstring& name = source.word(Game::SkillName + static_cast<uint32_t>(s.id));
            Draw::text(name, 1892.0f, y, Draw::fit(name, large, 340.0f));
            Draw::textRight(std::to_wstring(s.level), 2200.0f, y, 94.0f, s.more ? large.in(Ink::Blue) : large);
            Draw::piece(hero->skillPoints > 0 ? Piece::PlusLit : Piece::PlusDark, 2305.0f, y + (tight ? 0.0f : 1.0f), plus, plus);
            if (hero->skillPoints > 0)
            {
                Zones::add(Spot::SkillPoint, s.id, 2302.0f, y - 2.0f, 38.0f, tight ? row - 4.0f : 36.0f);
            }
            const std::wstring gives = Panels::gives(source, *hero, s.id, s.level, L" \u00B7 ");
            Draw::text(gives, 1892.0f, y + below, Draw::fit(gives, small, 440.0f));
            y += row;
        }
        if (fresh)
        {
            Zones::add(Spot::NewSkill, 0, 1883.0f, y - 3.0f, 458.0f, tight ? row : row - 6.0f);
            Draw::text(source.word(Game::NewSkill), 1892.0f, y, Draw::fit(source.word(Game::NewSkill), large.in(Ink::Yellow), 400.0f));
            Draw::piece(Piece::PlusLit, 2305.0f, y + 1.0f, plus, plus);
            Draw::text(Words::of(Word::PickOne), 1892.0f, y + below, Draw::fit(Words::of(Word::PickOne), small, 440.0f));
        }
        if (picking)
        {
            // The way back to his own.
            const float top = at.points ? 682.0f : y;
            if (at.points)
            {
                Draw::rule(1880.0f, 676.0f, 462.0f);
            }
            Zones::add(Spot::PickBack, 0, 1883.0f, top - 3.0f, 458.0f, 34.0f);
            Draw::shape({{1892.0f, top + 14.0f}, {1904.0f, top + 5.0f}, {1904.0f, top + 23.0f}}, Ink::Yellow);
            const Style word = kText.at(28.0f, 30.0f).in(Ink::Yellow), hint = kPale.at(24.0f, 30.0f);
            const std::wstring_view back = Words::of(Word::Back), one = Words::of(Word::PickOne);
            const float room = 424.0f - Draw::wide(back, word) - 20.0f;
            Draw::text(back, 1912.0f, top, word);
            Draw::textRight(one, 2336.0f - room, top + 2.0f, room, Draw::fit(one, hint, room));
        }
        else if (at.points)
        {
            Draw::rule(1880.0f, 676.0f, 462.0f);
            const std::wstring n = std::to_wstring(hero->skillPoints);
            constexpr Style count = kText.at(33.0f, 34.0f).in(Ink::Yellow);
            Draw::textRight(n, 1892.0f, 682.0f, 442.0f, count);
            Draw::textRight(Words::of(Word::PointsToSpend), 1892.0f, 683.0f, 432.0f - Draw::wide(n, count), kPale.at(27.0f));
        }

        // What he wears: the chains, as the game has them.
        Draw::along(Piece::SteelTop, kX + 60.0f, at.worn, kWide - 120.0f);
        Draw::piece(Piece::ChainRight, 2098.0f, at.worn + 4.0f);
        Draw::piece(Piece::ChainLeft, 1922.0f, at.worn + 6.0f);
        Draw::piece(Piece::SteelTopLeft, kX, at.worn);
        Draw::piece(Piece::SteelTopRight, kX + kWide - 75.0f, at.worn);
        for (const Slot& s : slotsOf(hero->kind))
        {
            const uint32_t id = source.wornAt(s.place);
            const Thing* const lies = id ? source.thing(id) : nullptr;
            const Piece piece = pieceOf(s.place, hero->kind);
            const PieceAt& size = kPieces[static_cast<size_t>(piece)];
            const float top = s.y + at.worn - kTall.worn;
            Draw::piece(piece, s.x, top, 0.0f, 0.0f, id && !(lies && lies->ofHisOwn()) ? 0x4DFFFFFF : 0xD9FFFFFF);
            Zones::add(Spot::Worn, static_cast<int>(s.place), s.x, top, static_cast<float>(size.w), static_cast<float>(size.h));
        }

        // The numbers of the battle.
        y = at.numbers;
        const auto rowAt = [&](int n) { return y + static_cast<float>(n) * at.line; };
        Draw::rule(1880.0f, y - 5.0f, 462.0f);
        const auto line = [&](std::wstring_view word, std::wstring_view value, int column, int n) {
            if (!value.empty())
            {
                pair(word, value, column ? 2124.0f : 1892.0f, rowAt(n), column ? 212.0f : 216.0f);
            }
        };
        line(source.word(Game::Health), hero->healthMost > 0 ? std::to_wstring(hero->health) + L"/" + std::to_wstring(hero->healthMost) : std::wstring(), 0, 0);
        line(Words::of(Word::NextLevel), hero->experience, 1, 0);
        line(source.word(Game::Attack), std::to_wstring(withAgility(*hero, true, hero->skill(8))), 0, 1);
        line(source.word(Game::Defense), std::to_wstring(withAgility(*hero, false, hero->skill(8))), 1, 1);
        line(source.word(Game::Weapon), hero->weapon, 0, 2);
        line(source.word(Game::Hit), hero->hit, 1, 2);
        line(Words::of(Word::Arts), hero->arts, 0, 3);
        line(source.word(Game::Gold), hero->gold >= 0 ? std::to_wstring(hero->gold) : std::wstring(), 1, 3);
        if (hero->gold > 0)
        {
            Zones::add(Spot::Gold, 0, 2118.0f, rowAt(3) - 1.0f, 224.0f, at.line);
        }
        const Piece kind = damageKind(source);
        const auto mark = [&](std::wstring_view word, std::wstring_view value, int n) {
            // Where word and value leave the room for it.
            const float from = 1892.0f + Draw::wide(word, kText) + 6.0f, to = 1892.0f + 216.0f - Draw::wide(value, kText) - 6.0f;
            if (!value.empty() && to - from >= 32.0f)
            {
                Draw::piece(kind, std::min(to - 32.0f, std::max(from, 2008.0f)), rowAt(n) + 4.0f);
            }
        };
        mark(source.word(Game::Weapon), hero->weapon, 2);
        mark(Words::of(Word::Arts), hero->arts, 3);
        if (const Picture foe = source.foe(); foe.texture)
        {
            const float from = 2124.0f + Draw::wide(source.word(Game::Hit), kText) + 8.0f, to = 2124.0f + 212.0f - Draw::wide(hero->hit, kText) - 8.0f, size = std::min(38.0f, to - from);
            if (size >= 20.0f)
            {
                Draw::picture(foe.texture, std::min(to - size, std::max(from, 2216.0f)), rowAt(2) + 18.0f - size * 0.5f, size, size, foe.u0, foe.v0, foe.u1, foe.v1);
            }
        }
        // The rows of which the game says more.
        const auto tells = [&](Detail of, float x, float top, float w, float h) { Zones::add(Spot::Detail, static_cast<int>(of), x, top, w, h); };
        tells(Detail::Foe, 2116.0f, rowAt(1), 228.0f, 2.0f * at.line);
        tells(Detail::Foe, 1884.0f, rowAt(1), 230.0f, at.line);
        tells(Detail::Weapon, 1884.0f, rowAt(2), 230.0f, at.line);
        tells(Detail::Arts, 1884.0f, rowAt(3), 230.0f, at.line);
        Draw::rule(1880.0f, rowAt(4) + 4.0f, 462.0f);
        const float shields = at.foot - 61.0f;
        tells(Detail::Resistances, 1884.0f, shields - 2.0f, 460.0f, 40.0f);
        const std::wstring resistances = Words::of(Word::Resistances);
        Draw::text(resistances, 1892.0f, shields, Draw::fit(resistances, kText, 164.0f));
        for (int i = 0; i < 4; ++i)
        {
            const float x = 2062.0f + static_cast<float>(i) * 71.0f;
            const int value = hero->resistances[static_cast<size_t>(i)];
            Draw::piece(static_cast<Piece>(static_cast<int>(Piece::ResistPhysical) + i), x, shields + 1.0f);
            if (value >= 0)
            {
                const std::wstring s = std::to_wstring(value);
                Draw::text(s, x + 35.0f, shields, Draw::fit(s, kText, 36.0f));
            }
        }
        Draw::layer();
        Draw::frame(Frame::Steel, kX, kY, kWide, high);
        Draw::piece(Piece::CloseCorner, 2324.0f, 19.0f);
        Zones::add(Spot::Wall, 0, 2322.0f, 16.0f, 66.0f, 66.0f);       // the game's own button there closes it
    }
}
