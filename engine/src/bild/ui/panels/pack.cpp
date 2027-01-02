#include "ui/panels/windows.h"
#include "game/caravan.h"

#include <climits>

// What stands on the left: the backpack with its tabs and its shelf, and over it the merchant's or the chest.
namespace Panels
{
    namespace
    {
        constexpr Color kTabDark = 0xFFDCC79A;
        constexpr float kPackWide = 1226.0f, kPackTop = 716.0f, kCell = 60.0f;

        // The veil: the leather itself, nearly whole, over what does not go with the filter.
        constexpr Color kVeil = 0xD1FFFFFF;

        // As the game tints them, only fainter: red what isn't for this hero, yellow what costs more than he has. Whatever else lies there has a little shade
        // of its own on the leather: a bow is as brown as that.
        void cellTints(Source& source, const Scene& scene, bool above)
        {
            const Hero* const hero = source.hero();
            const int gold = hero && hero->gold >= 0 ? hero->gold : INT_MAX;
            for (const Scene::Cell& c : scene.cells)
            {
                if ((c.where != Word::InPack) == above)
                {
                    const Thing* thing = source.thing(c.id);
                    const Color tint = thing && !thing->usable ? 0x57962218 : thing && c.where == Word::OnSale && thing->price > gold ? 0x34A08420 : 0x480E0A07;
                    Draw::fill(c.x + 1.0f, c.y + 1.0f, c.w - 2.0f, c.h - 2.0f, tint);
                }
            }
        }

        // What lies below the things of a window over the backpack.
        void upperGround(const Scene& scene, Color tint = Ink::None)
        {
            if (scene.above == Scene::Above::Chest)
            {
                // Saddlebags have fewer rows, and above those the line that says whose they are.
                const float top = scene.chestTop() - (scene.bags >= 0 ? kBagsHead : 0.0f);
                drawUpperLeather(top - 13.0f, kPackWide, 666.0f - (top - 13.0f), tint);
                drawStone(true, 0.0f, scene.chestTop(), 20, scene.chestRows);
            }
            else
            {
                drawUpperLeather(kStallCells - 13.0f, 980.0f, 566.0f, tint);
                drawStone(true, 0.0f, kStallCells, 16, 9);
            }
        }

        void drawTabRow(const std::vector<Scene::TabAt>& given, std::initializer_list<const std::wstring*> words, float y, int open)
        {
            constexpr Style style = kTitle.at(32.0f, 34.0f);
            float x = 4.0f;
            int index = 0;
            for (const std::wstring* word : words)
            {
                // The game's own are a left end, so many middles, a right end.
                const float needs = Draw::wide(*word, style) + 52.0f, own = 171.0f + 21.0f * std::max(3.0f, std::ceil((needs - 174.0f) / 21.0f));
                const Scene::TabAt at = static_cast<size_t>(index) < given.size() ? given[static_cast<size_t>(index)] : Scene::TabAt{x, y, own};
                Draw::tab(at.x, at.y, at.w);
                Draw::textCenter(*word, at.x, at.y + 6.0f, at.w, Draw::fit(*word, style.in(index == open ? 0xFFFFFFFF : kTabDark), at.w - 42.0f));
                Zones::add(Spot::Tab, index, at.x, at.y, at.w, 50.0f);
                x = at.x + at.w + 30.0f;
                ++index;
            }
        }
    }

    namespace
    {
        // His own chest, and the one all heroes of the player share: two small tabs on the bar over the cells, for there are 37 lines and no more above those.
        void drawSides(const Scene& scene)
        {
            constexpr float kLittle = 0.76f, kHigh = 47.0f, kLeftEnd = 92.0f, kRightEnd = 79.0f, y = -1.0f;
            constexpr Style style = kTitle.at(25.0f, 27.0f);
            float x = 210.0f;
            for (const int side : {0, 1})
            {
                const std::wstring word = Words::of(side ? Word::ChestShared : Word::ChestMine);
                const bool lit = side == scene.side || (scene.over == Spot::Side && scene.overId == side);
                const float w = std::max(Draw::wide(word, style) + 58.0f, 230.0f), ends = (kLeftEnd + kRightEnd) * kLittle;
                Draw::part(Piece::TabLeft, 0.0f, 0.0f, kLeftEnd, kHigh, x, y, kLeftEnd * kLittle, kHigh * kLittle);
                Draw::part(Piece::TabMiddle, 1.0f, 0.0f, 2.0f, kHigh, x + kLeftEnd * kLittle, y, w - ends, kHigh * kLittle);
                Draw::part(Piece::TabRight, 0.0f, 0.0f, kRightEnd, kHigh, x + w - kRightEnd * kLittle, y, kRightEnd * kLittle, kHigh * kLittle);
                Draw::textCenter(word, x, y + 4.0f, w, Draw::fit(word, style.in(lit ? 0xFFFFFFFF : kTabDark), w - 40.0f));
                Zones::add(Spot::Side, side, x, 0.0f, w, 36.0f);
                x += w + 22.0f;
            }
            if (scene.sideWaits)
            {
                const std::wstring waits = Words::with(Word::ChestWaits, std::to_wstring(scene.sideWaits));
                constexpr Style small = kText.at(25.0f, 27.0f).in(Ink::Yellow);
                Draw::text(waits, x + 6.0f, y + 3.0f, Draw::fit(waits, small, kPackWide - 150.0f - x));
            }
            else if (scene.side == 1 && std::ranges::none_of(scene.cells, [](const Scene::Cell& c) { return c.where == Word::InChest; }))
            {
                constexpr Style large = kText.at(33.0f, 42.0f).in(Ink::Pale);
                const std::vector<std::wstring> lines = Draw::wrap(Words::of(Word::ChestSays), large, 700.0f);
                float at = scene.chestTop() + 300.0f - large.line * 0.5f * static_cast<float>(lines.size());
                for (const std::wstring& line : lines)
                {
                    Draw::textCenter(line, 0.0f, at, 1200.0f, large);
                    at += large.line;
                }
            }
        }
    }

    void drawStone(bool lines, float x, float y, int columns, int rows)
    {
        // The pictures have 20 x 8 cells, the first of them 29 and 27 lines in. Between their corners they go on alike, every two cells across and every one down:
        // one cut makes fewer or more of them. It lies on a whole pixel of a screen of 1080 lines too.
        const Piece piece = lines ? Piece::Grid : Piece::GridFrame;
        const PieceAt& all = kPieces[static_cast<size_t>(piece)];
        const float left = x - 29.0f, top = y - 27.0f, wide = all.w + static_cast<float>(columns - 20) * kCell, high = all.h + static_cast<float>(rows - 8) * kCell;
        const auto cut = [](float from, float about) { return about - std::fmod(from + about, 4.0f); };
        const float w = columns == 20 ? wide : cut(left, 509.0f), h = rows == 8 ? high : cut(top, 27.0f + kCell * static_cast<float>(std::min(rows / 2, 4)));
        const float ws[2] = {w, wide - w}, hs[2] = {h, high - h};
        for (int i = 0; i < 2; ++i)
        {
            for (int j = 0; j < 2; ++j)
            {
                if (ws[i] > 0.0f && hs[j] > 0.0f)
                {
                    Draw::part(piece, i ? all.w - ws[1] : 0.0f, j ? all.h - hs[1] : 0.0f, ws[i], hs[j], left + (i ? w : 0.0f), top + (j ? h : 0.0f), ws[i], hs[j]);
                }
            }
        }
    }

    void drawUpperLeather(float y, float w, float h, Color tint)
    {
        // As large as it takes, no more one way than the other.
        const float k = std::max(w / kPackWide, h / 520.0f);
        Draw::part(Piece::Pack, 0.0f, 0.0f, w / k, h / k, 0.0f, y, w, h, tint);
    }

    void drawTopBar(float y, float w)
    {
        Draw::along(Piece::Bar, 186.0f, y, w - 326.0f);
        Draw::piece(Piece::BarLeft, 0.0f, y - 11.0f);
        Draw::piece(Piece::BarRight, w - 146.0f, y - 11.0f);
    }

    void drawTabs(Source& source, const Scene& scene, int open)
    {
        drawTabRow(scene.packTabs, {&source.word(Game::Backpack), &source.word(Game::CombatArts), &source.word(Game::Combo)}, 654.0f, open);
    }

    void drawPageLeather()
    {
        constexpr Color kThrough = 0xB4FFFFFF;
        Draw::part(Piece::Pack, 0.0f, 0.0f, kPackWide, 520.0f, 0.0f, kPackTop, kPackWide, 520.0f, kThrough);
    }

    void drawPageFrame(Source& source, const Scene& scene, int open)
    {
        Draw::piece(Piece::GridFrame, -29.0f, 708.0f);
        drawTopBar(722.0f, kPackWide);
        drawTabs(source, scene, open);
    }

    void drawPage(bool shut)
    {
        Zones::add(Spot::Wall, shut ? kShut : 0, 0.0f, 700.0f, kPackWide, 536.0f);
        // Its frame goes over the game's picture: drawPageFrame, in the other pass.
        Draw::part(Piece::Pack, 0.0f, 0.0f, kPackWide, 520.0f, 0.0f, kPackTop, kPackWide, 520.0f);
    }

    void drawBackpack(Source& source, const Scene& scene)
    {
        Zones::add(Spot::Wall, 0, 0.0f, 700.0f, kPackWide, 536.0f);
        Draw::part(Piece::Pack, 0.0f, 0.0f, kPackWide, 520.0f, 0.0f, kPackTop, kPackWide, 520.0f);
        cellTints(source, scene, false);
        Draw::piece(Piece::Grid, -29.0f, 708.0f);
        drawTopBar(722.0f, kPackWide);
        drawTabs(source, scene, 0);
    }

    void drawVeil(Source& source, const Scene& scene, bool above)
    {
        if (scene.filter == Sort::All && scene.search.empty())
        {
            return;
        }
        for (const Scene::Cell& c : scene.cells)
        {
            const Thing* thing = source.thing(c.id);
            if (!thing || (c.where != Word::InPack) != above || chosen(*thing, scene))
            {
                continue;
            }
            Draw::clip(c.x + 1.0f, c.y + 1.0f, c.w - 1.0f, c.h - 1.0f);
            if (c.where == Word::InPack)
            {
                Draw::part(Piece::Pack, 0.0f, 0.0f, kPackWide, 520.0f, 0.0f, kPackTop, kPackWide, 520.0f, kVeil);
                Draw::piece(Piece::Grid, -29.0f, 708.0f);
            }
            else
            {
                upperGround(scene, kVeil);
            }
            Draw::clip();
        }
    }

    void drawFitting(Source& source, const Scene& scene)
    {
        const Place place = static_cast<Place>(scene.overId);
        if (scene.over != Spot::Worn || source.wornAt(place))
        {
            return;
        }
        // For a ring any of the four will do, for an amulet either.
        const auto group = [](Place p) {
            return p >= Place::Ring1 && p <= Place::Ring4 ? Place::Ring1 : p == Place::Amulet2 ? Place::Amulet1 : p;
        };
        for (const Scene::Cell& c : scene.cells)
        {
            const Thing* const thing = c.where == Word::InPack ? source.thing(c.id) : nullptr;
            if (thing && thing->usable && worn(thing->kind) && group(source.placeOf(*thing)) == group(place))
            {
                drawChosen(c.x, c.y, c.w, c.h);
            }
        }
    }

    void drawShelf(Source& source, const Scene& scene)
    {
        constexpr Style label = kText.at(27.0f);
        // Between the backpack and the first place of the game's bar: in one row, in two, or so low that it stays over the bar.
        const bool rows = scene.shelfRoom < 798.0f && scene.shelfRoom >= 434.0f, low = scene.shelfRoom < 434.0f;
        const float wide = rows ? 430.0f : low ? 706.0f : 794.0f, high = rows ? 148.0f : low ? 50.0f : 78.0f, foot = 1212.0f + high;
        const std::wstring sort = Words::of(Word::Sort);
        const Style sortStyle = Draw::fit(sort, label, 106.0f);
        // Room for a longer word than "ordina": the filters and the search stand that much further.
        const float aside = std::clamp(Draw::wide(sort, sortStyle) - 72.0f, 0.0f, 34.0f);
        Draw::layer();
        Zones::add(Spot::Wall, kShut, 0.0f, 1236.0f, wide, high + 21.0f);
        if (rows)
        {
            Draw::part(Piece::Pack, 330.0f, 210.0f, wide, high, 0.0f, 1240.0f, wide, high);
        }
        else
        {
            Draw::part(Piece::Shelf, 0.0f, 0.0f, wide, high, 0.0f, 1240.0f, wide, high);
        }
        Draw::along(Piece::SteelBottom, 60.0f, foot, wide - 128.0f);
        Draw::piece(Piece::SteelBottomRight, wide - 69.0f, foot);
        Draw::down(Piece::SteelRight, wide - 39.0f, 1240.0f, high - 26.0f);

        Draw::piece(Piece::SortButton, -2.0f, 1206.0f, 0.0f, 0.0f, scene.over == Spot::Sort ? Ink::None : 0xFFE6E6E6);
        Draw::text(sort, 70.0f, low ? 1246.0f : 1258.0f, scene.over == Spot::Sort ? sortStyle.in(0xFFFFFFFF) : sortStyle);
        Zones::add(Spot::Sort, 0, 0.0f, 1206.0f, 146.0f + aside, low ? 84.0f : 100.0f);
        constexpr std::pair<Sort, Piece> kFilters[] = {{Sort::Weapons, Piece::FilterWeapons}, {Sort::Armor, Piece::FilterArmor}, {Sort::Jewels, Piece::FilterJewels},
            {Sort::Potions, Piece::FilterPotions}, {Sort::Runes, Piece::FilterRunes}};
        float x = rows ? 32.0f : 150.0f + aside;
        const float line = rows ? 1307.0f : low ? 1236.0f : 1239.0f, size = low ? 54.0f : 76.0f, step = low ? 50.0f : 68.0f;
        for (const auto& [which, dark] : kFilters)
        {
            const bool lit = scene.filter == which || (scene.over == Spot::Filter && scene.overId == static_cast<int>(which));
            Draw::piece(static_cast<Piece>(static_cast<int>(dark) + (lit ? 1 : 0)), x, line, size, size);
            Zones::add(Spot::Filter, static_cast<int>(which), x + 4.0f, line + 4.0f, size - 10.0f, size - 10.0f);
            x += step;
        }

        const float left = (rows ? 150.0f : low ? 416.0f : 504.0f) + aside, top = low ? 1239.0f : 1246.0f, box = rows ? 200.0f : 216.0f;
        Draw::tab(left, top, box, false);
        Zones::add(Spot::Search, 0, left, top, box, 47.0f);
        const bool some = scene.filter != Sort::All || !scene.search.empty();
        const float room = box - (some ? 98.0f : 48.0f);
        if (scene.search.empty() && !scene.typing)
        {
            const std::wstring search = Words::of(Word::Search);
            Draw::text(search, left + 26.0f, top + 7.0f, Draw::fit(search, label.in(0xFFA3A685), room));
        }
        else
        {
            // What was written last is what one wants to see.
            const float written = Draw::wide(scene.search, label), shift = std::max(0.0f, written + 4.0f - room);
            Draw::clip(left + 24.0f, top, room + 6.0f, 47.0f);
            Draw::text(scene.search, left + 26.0f - shift, top + 7.0f, label);
            if (scene.typing && scene.caret)
            {
                Draw::fill(left + 28.0f + written - shift, top + 10.0f, 2.0f, 27.0f, Ink::White);
            }
            Draw::clip();
        }
        if (some)
        {
            const auto n = std::count_if(scene.cells.begin(), scene.cells.end(), [&](const Scene::Cell& c) {
                const Thing* thing = source.thing(c.id);
                return thing && chosen(*thing, scene);
            });
            Draw::textRight(std::to_wstring(n), left + box - 76.0f, top + 8.0f, 54.0f, kText.at(27.0f, 32.0f).in(Ink::Yellow));
        }
    }

    void drawMerchant(Source& source, const Scene& scene)
    {
        Zones::add(Spot::Wall, 0, 0.0f, 0.0f, kPackWide, 664.0f);
        upperGround(scene);
        cellTints(source, scene, true);
        drawTopBar(kStallCells - 13.0f, 1000.0f);
        drawUpperTabs(scene, {&source.word(Game::Weapons), &source.word(Game::Armor), &source.word(Game::Miscellaneous)}, 24.0f);
        const std::wstring* const caravan = Caravan::trades();
        drawKeeper(source, caravan ? Piece::WandererFace : Piece::Merchant, caravan ? *caravan : source.word(Game::Merchant));
    }

    namespace
    {
        constexpr float kKeeperX = 977.0f, kKeeperWide = kPackWide - kKeeperX;
        constexpr Style kKeeperName = kTitle.at(38.0f, 42.0f).in(kKeeperInk);

        std::vector<std::wstring> nameLines(const std::wstring& name) { return Draw::wrap(name, kKeeperName, kKeeperWide - 40.0f); }
    }

    void drawCosts(Source& source, int price)
    {
        const Hero* hero = source.hero();
        if (!hero || hero->gold < 0 || price < 0)
        {
            return;
        }
        const std::wstring* const caravan = Caravan::trades();
        const float at = 466.0f + 42.0f * static_cast<float>(nameLines(caravan ? *caravan : source.word(Game::Merchant)).size());
        const std::wstring& costs = source.word(Game::Price);
        Draw::rule(kKeeperX + 34.0f, at, kKeeperWide - 68.0f);
        Draw::textCenter(costs, kKeeperX, at + 9.0f, kKeeperWide, Draw::fit(costs, kText.in(Ink::Pale), kKeeperWide - 60.0f));
        Draw::textCenter(std::to_wstring(price), kKeeperX, at + 40.0f, kKeeperWide, kText.at(40.0f, 46.0f).in(price > hero->gold ? Ink::Red : Ink::Yellow));
    }

    void drawUpperTabs(const Scene& scene, std::initializer_list<const std::wstring*> words, float y)
    {
        drawTabRow(scene.stallTabs, words, y, scene.stall);
    }

    void drawColumn(float x)
    {
        constexpr float y = 14.0f, h = 650.0f;
        const float w = kPackWide - x;
        Draw::part(Piece::Sheet1, 0.0f, 0.0f, w - 18.0f, h - 24.0f, x + 9.0f, y + 12.0f, w - 18.0f, h - 24.0f);
        Draw::layer();
        Draw::frame(Frame::Steel, x, y, w, h);
    }

    void drawKeeper(Source& source, Piece face, const std::wstring& name)
    {
        constexpr float x = kKeeperX, y = 14.0f, w = kKeeperWide;
        drawColumn(x);
        Draw::piece(face, x + 35.0f, y + 74.0f);
        // "Maestro di combo" takes two lines.
        float at = y + 330.0f;
        for (const std::wstring& line : nameLines(name))
        {
            Draw::textCenter(line, x, at, w, Draw::fit(line, kKeeperName, w - 40.0f));
            at += 42.0f;
        }
        if (const Hero* hero = source.hero(); hero && hero->gold >= 0)
        {
            Draw::rule(x + 34.0f, at + 22.0f, w - 68.0f);
            const std::wstring gold = Words::of(Word::YourGold);
            Draw::textCenter(gold, x, at + 36.0f, w, Draw::fit(gold, kText.in(Ink::Pale), w - 60.0f));
            Draw::textCenter(std::to_wstring(hero->gold), x, at + 70.0f, w, kText.at(40.0f, 46.0f).in(Ink::Yellow));
        }
    }

    void drawChest(Source& source, const Scene& scene)
    {
        const bool bags = scene.bags >= 0;
        const float top = scene.chestTop() - (bags ? kBagsHead : 0.0f) - 13.0f;
        Zones::add(Spot::Wall, 0, 0.0f, bags ? top : 0.0f, kPackWide, 664.0f - (bags ? top : 0.0f));
        upperGround(scene);
        cellTints(source, scene, true);
        drawTopBar(top, kPackWide);
        if (scene.side >= 0)
        {
            drawSides(scene);
        }
        if (bags)
        {
            constexpr Style style = kTitle.at(32.0f, 34.0f);
            Draw::textCenter(scene.bagsOf, 0.0f, top + 21.0f, kPackWide, Draw::fit(scene.bagsOf, style, kPackWide - 420.0f));
        }
    }
}
