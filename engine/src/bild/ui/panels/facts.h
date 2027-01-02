#pragma once
#include "ui/panels/brush.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// What Ancaria's windows (panels.h) know of the hero and of the things he carries. All of it is the game's own: numbers out of its memory, names
// and lines out of its texts. What can't be read stays empty, and what is empty is not drawn: no number is ever made up.
namespace Panels
{
    // Where a hero wears things: the game's 19 words at creature +0x1A4.
    enum class Place : int8_t
    {
        None = -1,
        Head, Body, Belt, Feet, Gloves, Arms, Amulet1, Amulet2, Ring1, Ring2, Ring3, Ring4, Weapon, Shield, Cannon, Shoulders, Legs, Wings, Mount,
        count
    };

    // What an item is: the byte +0x2E of its type (Items.pak).
    enum class Kind : uint8_t
    {
        None = 0, Weapon = 5, Armor = 6, Ring = 8, Potion = 9, Shield = 13, Scroll = 16, Helmet = 17, Boots = 18, Belt = 19, Amulet = 20, Shoulders = 21, Arms = 22,
        Legs = 23, Gloves = 24, Wings = 25, Upgrade = 26, Arrow = 27, Rune = 28, HorseArmor = 29, Cannon = 33
    };

    // The five sorts the shelf under the backpack picks from.
    enum class Sort : uint8_t { All, Weapons, Armor, Jewels, Potions, Runes };
    Sort sortOf(Kind kind);
    bool worn(Kind kind);       // something to put on or to wield

    // A line of the game's label. The images in it (a kind of damage, a socket) are the letters U+E000 + the image's number.
    struct Line
    {
        std::wstring label, value;      // "Danno", "23-27"; without a value the label is a sentence; one of the four shields for what an armour is made of
        Color color = Ink::White;       // what the game writes the value in
    };
    constexpr wchar_t kImage = 0xE000;
    constexpr int kImages = 1886;
    constexpr bool isImage(wchar_t c) { return c >= kImage && c < kImage + kImages; }
    constexpr wchar_t kResist = kImage + 209;       // the four shields: physical, fire, magic, poison

    // A text of the game's without its codes, in one line.
    std::wstring plain(std::wstring_view text);
    // The first line of a label, a name, as it is: it may have a colon of its own ("Bats: Guard").
    std::wstring title(std::wstring_view label);
    // Its first letters as the game wrote them, codes and all, for the log.
    std::string readable(std::wstring_view label, size_t most);
    // A label of the game's as its lines, the colours and images out of its codes: \cAARRGGBB, \lAARRGGBB (for the line), \wAARRGGBB (for the word), \r (white
    // again), \gAARRGGBBnnnnnnnn (an image), \n.
    std::vector<Line> lines(std::wstring_view label);
    // The same as the game shows it, each line in as many colours as it has there; an image with the colour the game gives it.
    struct Run
    {
        std::wstring text;
        Color color = Ink::White;
    };
    std::vector<std::vector<Run>> runs(std::wstring_view label);

    // What lies in one of the sockets of a thing: only its kind is left of it, and what it adds.
    struct Inside
    {
        uint32_t type = 0;
        Kind kind = Kind::None;
        int wide = 1, high = 1;                 // cells
        std::wstring name;
        std::vector<Line> lines;                // what it adds
    };

    struct Thing
    {
        uint32_t id = 0, type = 0;
        Kind kind = Kind::None;
        std::wstring name;                      // the label's first line, without the count of its sockets
        Color color = Ink::White;               // of the name: how rare it is
        std::wstring sort;                      // the line below it: the lore a weapon belongs to, whom an armour is made for
        std::vector<Line> lines;                // the others
        std::wstring label;                     // all of it as the game has it, codes and all
        std::array<uint8_t, 8> sockets = {};    // 1 bronze, 2 silver, 3 gold; 0: none
        int socketsTaken = 0;
        std::vector<Inside> inside;             // of the first of them, one after the other
        int art = 0;                            // the art a rune teaches
        int price = -1;                         // what the label says
        int worth = -1;                         // beside it for a hero who has learned to trade: what it is worth, whoever buys it
        int wide = 1, high = 1;                 // cells
        bool usable = true;                     // by this hero
        bool early = false;                     // not by him yet: only his level is too low for it

        // Five of the heroes have a piece of their own on where they wear nothing: hair, a hood, goggles, a belt. To the game that place is empty: the piece comes
        // and goes by itself, and it never shows it.
        bool ofHisOwn() const;
        int socketCount() const;
        int socketsFree() const;                // what can still go in
        const std::wstring* value(std::wstring_view label) const;   // of a line; null: there is none
    };
    // The price out of its line of the label: "72084", and for a hero who has learned to trade "72084 (61884)", where the second is what the thing is worth.
    // Whatever else may stand there, the first number is the price. False: there is no number.
    bool readPrice(std::wstring_view value, int& price, int& worth);
    // The name, the sort, the price and the lines out of the game's label; `price`: the game's word for it.
    void describe(Thing& thing, std::wstring_view label, const std::wstring& price);
    // The same for an art of the smith's. Its label has no name, which is the text of its kind ("Improve Weapon: Level 1"), and has what it adds in two ways,
    // "Attack: 6" and "+12% to Attack"; `to`: the game's word in there. `levels`: labels of what it doesn't add; they are its sort.
    void describeWork(Thing& art, std::wstring_view label, const std::wstring& name, const std::wstring& to, const std::vector<std::wstring>& levels);
    // The same for a horse: its label begins with "Horse Class: Light War Horse", and that is its name.
    void describeHorse(Thing& horse, std::wstring_view label, const std::wstring& price);

    // Of the four kinds of damage or resistance those that go on alike, "Spell damage [shield] fire", in one line where each of them is worth as much: "Spell
    // damage [four shields]".
    std::vector<Line> together(const std::vector<Line>& lines);

    // Two things side by side: a line that at least one of them has.
    struct Row
    {
        std::wstring label, mine, other, change;    // change: "+3", "-4%", "0 / +1", "=": empty if the two can't be told apart by a number
        int better = 0;                             // 1 green, -1 red
        Color color = 0;                            // the line's own, in the game's label
    };
    // `thing` beside `worn` (null: nothing is worn there), the numbers that count first; not the price, nor the level.
    // `skip`: labels to leave out. `less`: the one of which less is better.
    std::vector<Row> compare(const Thing& thing, const Thing* worn, const std::vector<std::wstring>& skip, std::wstring_view less = {});
    // What of `value` is a number: "+36%", "23-27", "10s", "6"; false for words. unit: 0, '%' or 's'.
    bool number(std::wstring_view value, float& low, float& high, wchar_t& unit);

    struct Hero
    {
        struct Skill
        {
            int id = 0, level = 0;              // what it does goes by: with what his things add to it
            int more = 0;                       // ... and that alone
            bool operator==(const Skill&) const = default;
        };
        struct Known
        {
            int id = 0, level = 0, more = 0;    // more: levels out of what he wears
            float recharge = 0.0f;              // in seconds, before his pace divides it: as the game has it, with what he has learned
            int key = 0;                        // the function key that picks it, F1 to F6; 0: none
            int whole() const { return level + more; }          // what the numbers go by; of the recharge `more` counts half
            bool operator==(const Known&) const = default;
        };
        // One of the four symbols of the combo master: up to four arts one after the other.
        struct Combo
        {
            struct Step
            {
                int art = 0, level = 0;
                bool operator==(const Step&) const = default;
            };
            std::vector<Step> steps;            // none: the symbol is free
            float recharge = 0.0f, left = 0.0f; // in seconds: of all of it, and what of that is still to come; 0: not known, ready
            bool operator==(const Combo&) const = default;
        };

        uint32_t id = 0;
        int kind = 0;                           // 1 Seraphim, 2 Gladiator, 3 Battle Mage, 4 Dark Elf, 5 Wood Elf, 6 Vampiress, 7 by night, 8 Dwarf, 9 Daemon
        std::wstring name;
        int level = 0;
        std::array<int, 6> attributes = {};     // strength, endurance, dexterity, physical and mental regeneration, charisma
        int attributePoints = 0, skillPoints = 0, newSkills = 0;
        std::vector<Skill> skills;
        std::vector<Known> known;
        std::array<Combo, 4> combos;
        int health = 0, healthMost = 0, gold = -1;
        std::array<int, 4> resistances = {-1, -1, -1, -1};      // physical, fire, magic, poison
        float attack = 0.0f, attackTimes = 0.0f;                // the game shows their product
        float defense = 0.0f, defenseTimes = 0.0f;
        float artPace = 0.0f, spellPace = 0.0f;                 // what a recharge is divided by
        // As the game's own window writes them; empty: not heard yet.
        std::wstring experience, hit, weapon, arts;

        int skill(int id) const;                // its level, 0: not his
        // An art's recharge out of the table, in seconds -> with what he has learned, as the game has it (0x565DC0): every skill that touches it divides it, and leaves
        // a second at least. His pace divides what is left of it.
        float learned(int art, float recharge) const;
        const Known* art(int id) const;         // of two arts with one disc (pageArt) either will do: as he has it now
        bool operator==(const Hero&) const = default;
    };

    // A picture out of the game's own: which of its texture's (u, v).
    struct Picture
    {
        nvrhi::ITexture* texture = nullptr;
        float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
        bool operator==(const Picture&) const = default;
    };

    // The lower rows of the game's own sheet, which tell more with the mouse on them: the last foe he hit, his weapon, his arts, his resistances.
    enum class Detail : uint8_t { Foe, Weapon, Arts, Resistances, count };

    // Where it all comes from: the game (facts_game.cpp), or a file of a saved hero for looking at the windows without it (tools/esplora/finestre.cpp).
    class Source
    {
    public:
        virtual ~Source() = default;
        // Another number whenever something it says may have changed.
        virtual uint32_t version() = 0;
        // Of our own words: 0 English, 1 Italian, 2 German, 3 French, 4 Spanish, 5 Polish, 6 Hungarian, 7 Russian, 8 Czech, 9 Portuguese, 10 Japanese.
        virtual int language() = 0;
        // A text of the game's, by its number.
        virtual const std::wstring& word(uint32_t text) = 0;
        // Null: there is none, or he can't be read.
        virtual const Hero* hero() = 0;
        virtual const Thing* thing(uint32_t id) = 0;
        virtual uint32_t wornAt(Place place) = 0;
        // Where the hero puts such a thing; for rings and amulets the first free place, else the first of them.
        virtual Place placeOf(const Thing& thing) = 0;
        // The weapon in his hands, 0: none. Not all are in the same: where a dagger goes there may be nothing while he holds a bow.
        uint32_t wielded();
        // In what the game says of a bonus it puts two of its words one behind the other, "Physical Spell", which few languages do: ours, with the shield of its kind.
        void setRight(std::vector<Line>& lines);
        // What his mount wears, 0: nothing, or he has none. The game puts it where the hero has his armour (ENG 0054ACC0).
        virtual uint32_t barding() { return 0; }
        // What such a thing is held against: what he has on in its place, for a weapon the one he wields, for barding his mount's. Null: nothing.
        const Thing* rival(const Thing& thing);
        // The rings, or the amulets, he wears: such a thing takes the place of any of them. None for other things.
        std::vector<const Thing*> rivals(const Thing& thing);
        // Free sockets in what he wears.
        virtual int freeSockets() = 0;
        // A rune of this art in his backpack, 0: none.
        virtual uint32_t runeOf(int art) = 0;
        // The numbers of an art at a level, each with the game's word for it; the recharge is not among them.
        virtual std::vector<Line> artNumbers(int art, int level) = 0;
        // Its recharge at a level in seconds, before what divides it; 0: not known. `more`: what a rune in a socket adds to it.
        virtual float artRecharge(int art, int level, float* more = nullptr) = 0;
        // Of two arts with one disc the one that he has there now; the art itself where there aren't two.
        virtual int artNow(int art);
        // The game's own words: its name, what it says about it.
        virtual std::wstring artName(int art) = 0;
        virtual std::wstring artSays(int art) = 0;
        // The portrait of the last foe he hit; without a texture: none.
        virtual Picture foe() = 0;
        // What the game's sheet says of one of its lower rows, line by line: a word and its value, or a line alone. Null: it wasn't heard yet.
        virtual const std::vector<Line>* detail(Detail of) = 0;
        // What the smith's button does, 0 to 2: the game's own label of it. Null: it wasn't heard yet.
        virtual const Thing* work(int button) = 0;
        // ... and the disc it is; without a texture: none.
        virtual Picture workDisc(int button) = 0;
        // A horse, by its object; 0: the hero's own. Null: there is none.
        virtual const Thing* horse(uint32_t id) = 0;
    };

    // The arts below 1000 are spells: Magic Regeneration recharges them and Meditation helps; the others are combat arts.
    constexpr bool isSpell(int art) { return art < 1000; }

    // Some arts go two by two, with one rune and one disc of the page: what the Vampiress does by day and by night, a Daemon's shape and the blow that comes with it.
    int pageArt(int art);               // the one that stands on the page; the art itself where there aren't two
    int otherArt(int art);              // the other one of the two, 0: there is none
}
