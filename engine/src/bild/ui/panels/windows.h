#pragma once
#include "ui/panels/facts.h"
#include "ui/panels/words.h"

#include <string>
#include <vector>

// Ancaria's windows in the hands of who draws them: the game (panels.cpp), which keeps its own windows open below, and the explorer
// (tools/esplora/finestre.cpp), which shows them without the game. Both say what is open and what the mouse is on (Scene) and paint() the passes.
//
// All of it is laid out on a screen of 2560 x 1440 lines: the windows on the left from its left edge, the hero's sheet from its right one, the book in
// the middle. No screen has fewer than 1920 x 1440 of them: the interface is as large as fits. On one that isn't 16:9 the backpack stands at the
// bottom and what is over it at the top, further apart.
namespace Panels
{
    // What a place on the windows is for.
    enum class Spot : uint8_t
    {
        None,
        Wall,               // nothing, but the world below doesn't get the click; id kShut: nor does the game's window there
        Card,               // a card that is open: it stays while the mouse is on it
        Tab,                // 0 backpack, 1 arts, 2 combos
        Sort, Filter,       // Filter: Panels::Sort
        Search,
        Thing,              // the id of a thing in the backpack, the chest, on a stall
        Worn,               // a Place
        Attribute, AttributePoint, Skill, SkillPoint, NewSkill,
        Detail,             // a Panels::Detail: a row of the hero's sheet that tells more
        Art,
        BookSkill, BookArt, BookNext, BookMark,     // BookMark: 0 hero, 1 skills, 2 blows, 3 spells
        Bay, Work, Make,                            // the smith's and the combo master's: a place of Scene::bays, one of the smith's three buttons, the one that does it
        Combo,                                      // one of the four symbols, 0 to 3
        Horse,                                      // a word to click on in the stable's window: 0 heal it, 1 buy or sell it, 2 leave
        Pick,                                       // one of the skills to pick a new one from: its row in the game's list
        Gold,                                       // the row of it in the hero's sheet: a click drops all he has
        PickPoint, PickBack,                        // a Pick's plus, and the way back from them to his own
        Side,                                       // of the chest: 0 his own, 1 the one all heroes share
        count
    };

    constexpr int kShut = 1;

    struct Zone
    {
        Spot spot = Spot::None;
        int id = 0;
        uint8_t pass = 0;           // the Pass it belongs to
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;               // in the screen's pixels
        float left = 0.0f, top = 0.0f, wide = 0.0f, high = 0.0f;    // in lines of the drawing it belongs to
        bool holds(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    };

    struct Scene
    {
        enum class Left : uint8_t { None, Backpack, Arts, Combos };
        enum class Above : uint8_t { None, Merchant, Chest, Smith, Master };    // what stands over the backpack
        enum class Book : uint8_t { None, Skills, Arts };
        // Of the page of the arts. The game has one for the blows and one for the spells, each for who knows any of them: what has no page of its own stands with
        // the others.
        enum class Shown : uint8_t { All, Blows, Spells };

        // The corners of the four drawings on the screen, in pixels, and its pixels for a line: the backpack, what stands over it, the sheet, the book.
        float leftX = 0.0f, leftY = 0.0f, aboveX = 0.0f, aboveY = 0.0f, rightX = 0.0f, rightY = 0.0f, bookX = 0.0f, bookY = 0.0f, scale = 1.0f;
        float screenHigh = 1440.0f;         // of the screen, in pixels
        float screenWide = 0.0f;            // the same, if the player has moved the windows (arrange.h); 0: they stand where they belong, and so do their cards
        // The game's bar at the bottom has up to five places for weapons and five for arts, as many as the hero's level gives him.
        float shelfRoom = 794.0f;           // from the backpack's left edge to the first of them, in lines
        bool tight = false;                 // those for arts reach under the hero's sheet: it ends over them
        Left left = Left::None;
        Above above = Above::None;
        Book book = Book::None;
        bool sheet = false;
        // A new skill is picked: those to pick from stand where his own do.
        struct Pick
        {
            int row, skill;                 // in the game's list; 0: not known by its name
            std::wstring name;
            bool operator==(const Pick&) const = default;
        };
        std::vector<Pick> picks;
        int stall = 0;                      // the open tab of what stands above: weapons, armour, the rest; the master's: combine, exchange

        Spot over = Spot::None;             // what the mouse is on
        int overId = 0;
        Sort filter = Sort::All;
        std::wstring search;
        bool plain = false;                 // things have the game's own card
        bool typing = false;                // the search has the keys
        bool caret = false;                 // ... and its line shows, now and then
        int bookSkill = 0, bookArt = 0;     // the page
        Shown bookShown = Shown::All;
        uint8_t bookMarks = 0;              // the game's bookmarks that are there, a bit for each

        // Where the game's own tabs stand, in lines; none: as wide as their words, one beside the other.
        struct TabAt
        {
            float x, y, w;
            bool operator==(const TabAt&) const = default;
        };
        std::vector<TabAt> packTabs, stallTabs;

        // The things of the windows with their cells, in lines of the drawing.
        struct Cell
        {
            uint32_t id;
            Word where;                     // in the backpack, in the chest, for sale
            float x, y, w, h;
            bool operator==(const Cell&) const = default;
        };
        std::vector<Cell> cells;
        const Cell* cell(int id) const;
        // The window of the chest shows a mount's saddlebags too (game/saddlebags.h): their grade, the line over them, their rows, the last of them where the chest's is.
        int bags = -1, chestRows = 10;
        int side = -1;                      // of the chest (game/shared_chest.h): -1 it has but one, 0 his own is open, 1 the one all heroes share
        int sideWaits = 0;                  // so many things in that one wait for a free place
        std::wstring bagsOf;
        float chestTop() const;             // where its cells begin

        // The places of the smith's and of the master's window, where the game has them.
        struct Bay
        {
            // Socket: one of the thing that lies before the smith. Made: what comes of the runes. Button: what the master does it with.
            enum class For : uint8_t { Thing, Socket, Symbol, Art, Rune, Made, Button };
            For what;
            uint32_t id;                    // the thing in it, the art, the combo (1 to 4); 0: it is empty; of the button: it would do something
            float x, y, w, h;
            bool filled = false;            // something lies there, though it isn't known what
            int work = -1;                  // of a Socket: the art of the smith's that lies there, by its button
            bool full() const { return id || filled; }
            bool operator==(const Bay&) const = default;
        };
        std::vector<Bay> bays;
        bool writesBeside = false, writesBelow = false;     // the game writes there itself: to the right of the first of them, below the rings
        bool alone = false;                 // no game draws over these windows what is its own there (the pictures of the tests)
        int price = -1;                     // what the smith or the master asks for it, as the game has just written it; -1: nothing yet

        // The stable's window: a horse that is for sale, or his own and what it would bring.
        struct Stable
        {
            uint32_t horse = 0;             // by its object; 0: it isn't open, or the game's own stays
            uint32_t beside = 0;            // his own, to compare one for sale with; 0: he has none, or that isn't known
            bool his = false;
            int price = -1, healing = -1;   // as the game has just written them; -1: not at all
            std::wstring riding;            // "0/0"
            std::wstring called, besideCalled;      // the names he gave them; empty: none
            bool gear = false, bags = false;        // what the first of them has on it
            std::wstring told;              // of no horse: what whoever keeps the stable says instead
            // The words to click on (Spot::Horse): from where to where the game has written each, in its units. {0, 0}: it isn't there now.
            std::array<std::pair<int, int>, 3> words = {};
            float x = 0.0f, y = 0.0f, k = 1.0f;     // the corner of the game's layout on the screen, in pixels, and its pixels for a line
            bool there() const { return horse || !told.empty(); }
            bool operator==(const Stable&) const = default;
        };
        Stable stable;
        bool operator==(const Scene&) const = default;
    };

    // The line of those words, in the game's units; 22 high.
    constexpr float kStableWordsY = 544.0f;

    // Under the game's things: the leather, the frames, the texts. The book, which lies over the things he wears. Over all of them: the veil on what the filter
    // leaves out, the shelf, the discs of the arts, the cards.
    enum class Pass : uint8_t { Under, Book, Over, count };
    // Draws one of them (DDrawRhi::Context lock held). It is laid out anew when the scene or what the source knows changed, else drawn as it was.
    void paint(Pass pass, Source& source, const Scene& scene, nvrhi::ITexture* target);
    // How many quads and draws the last one had, and if it was laid out anew.
    struct Painted
    {
        uint32_t quads, draws;
        bool anew, whole;       // whole: none of its pictures was still on its way
    };
    Painted painted(Pass pass);
    // The scene is over: nothing to click on any more. Or that much of it.
    void leave();
    void leave(Pass pass);

    // The figures of things to be drawn over a pass.
    struct Figure
    {
        Thing thing;
        float x, y, w, h;       // on the screen, in pixels
    };
    const std::vector<Figure>& figures(Pass pass);
    void figure(const Thing& thing, float x, float y, float w, float h);        // in lines, where Draw::place stands

    // A card covers them: they are drawn last, and would lie on it.
    void hideFigures(float x, float y, float w, float h);

    // Of all passes, the topmost. `cards`: a card counts, else one looks through it.
    const Zone* at(float px, float py, bool cards);
    // All of them, the topmost first.
    void zones(std::vector<Zone>& to, bool cards);
    namespace Zones
    {
        void add(Spot spot, int id, float x, float y, float w, float h);        // in lines, where Draw::place stands
        const Zone* find(Spot spot, int id);
        std::vector<Zone> all(Spot spot, int id);
    }

    // What the game says of the button that makes it, in the window over the backpack: the number of that text.
    uint32_t makes(const Scene& scene);

    // The thing goes with the filter and the search.
    bool chosen(const Thing& thing, const Scene& scene);
    // The mark of what the mouse is on.
    void drawChosen(float x, float y, float w, float h, bool onPaper = false);

    // Where the game's own cells begin, in lines: in the backpack, at the merchant's (97.5 there) and in the chest. The clicks are for those.
    constexpr float kPackCells = 735.0f, kStallCells = 97.0f, kChestCells = 37.0f, kBagsHead = 76.0f;
    inline float Scene::chestTop() const { return kChestCells + static_cast<float>(10 - chestRows) * 60.0f; }

    // The windows, each in its file.
    void drawBackpack(Source& source, const Scene& scene);          // pack.cpp
    void drawShelf(Source& source, const Scene& scene);
    void drawFitting(Source& source, const Scene& scene);           // the mouse is on an empty place on the hero: what of the backpack goes there
    void drawVeil(Source& source, const Scene& scene, bool above);  // above: of the window over the backpack
    void drawMerchant(Source& source, const Scene& scene);
    void drawChest(Source& source, const Scene& scene);
    void drawPage(bool shut);                                       // what the arts and the combos lie on; shut: kShut
    void drawPageLeather();                                         // over the game's picture of either, which is dark: it still shows a little
    void drawPageFrame(Source& source, const Scene& scene, int open);
    void drawTabs(Source& source, const Scene& scene, int open);
    void drawUpperTabs(const Scene& scene, std::initializer_list<const std::wstring*> words, float y);     // of a window over the backpack
    void drawTopBar(float y, float w);
    // The stone frame of the backpack around so many cells, the first of them at (x, y); `lines`: with theirs.
    void drawStone(bool lines, float x, float y, int columns, int rows);
    // What the game writes over a page, in its yellow.
    constexpr Color kGameHead = 0xFFF6F08A, kKeeperInk = 0xFF5B8CFF;      // ... and the names of who keeps a shop
    // The leather of a window over the backpack.
    void drawUpperLeather(float y, float w, float h, Color tint = Ink::None);
    // Beside it, from `x` to its right edge: a column of steel; who keeps the shop, and the hero's gold.
    void drawColumn(float x);
    void drawKeeper(Source& source, Piece face, const std::wstring& name);
    // Below the merchant's name and the hero's gold: what the thing under the pointer costs, red if that is more than he has.
    void drawCosts(Source& source, int price);
    void drawSmith(Source& source, const Scene& scene);             // trades.cpp
    void drawMaster(Source& source, const Scene& scene);
    void drawCombos(Source& source, const Scene& scene);
    void drawArts(Source& source, const Scene& scene);              // arts.cpp
    void drawSheet(Source& source, const Scene& scene);             // sheet.cpp
    void drawBook(Source& source, const Scene& scene);              // book.cpp

    // How much higher what the hero wears stands in a tight sheet: 56 of the game's own 768 lines, its window of them goes along.
    constexpr float kTightUp = 105.0f;

    // The arts of a hero as his page shows them, row by row.
    const std::vector<std::vector<int>>& artRows(int hero);
    // The same in one row, and which of them the book shows when it is asked for `wanted`.
    std::vector<int> artPages(const Hero& hero, Scene::Shown shown);
    int artPage(const Hero& hero, int wanted, Scene::Shown shown);
    // The name of an art in up to `most` lines of `wide`: smaller letters where that is too little.
    std::vector<std::wstring> named(const std::wstring& name, Style& style, float wide, size_t most);
    // Below the discs of a row of that page, `cell` apart: up to two lines each, clear of their neighbours'.
    struct Named
    {
        std::vector<std::wstring> lines;
        Style style;
    };
    std::vector<Named> artNames(const std::function<std::wstring(int art)>& nameOf, int hero, size_t row, float& cell);
    // A recharge as the game writes it: "6.3 s".
    std::wstring seconds(float value);
    // Of an art at a level, divided by the hero's pace as the game does; empty: not known. What his things add to his level counts, but only half: `level` has it.
    std::wstring recharge(Source& source, const Hero& hero, int art, int level, bool socketed = false);
    // The attack or the defense the hero would have with Agility at `level`; what the game shows, at his own level.
    int withAgility(const Hero& hero, bool attack, int level);
    // What a skill gives at a level, in a line: "attacco +13% · difesa +7%"; one without numbers, in a few words.
    std::wstring gives(Source& source, const Hero& hero, int skill, int level, std::wstring_view between);
}
