#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// The numbers of the combat arts at any level. The game writes them for two levels only, the hero's and the next, and only while it shows the label of an art. It
// makes them out of the record that the art has in its tables, bases and what a level adds to them: which of these becomes which row, and how, is in growth.inc.
namespace Panels
{
    struct Hero;
}

namespace Panels::Growth
{
    enum class Kind : uint8_t
    {
        Percent,            // a factor: "+80%" for 1.8
        Attack,             // every blow has the same, it is in no record
        Over,               // percent, of which the first hundred doesn't count
        Part,               // a factor: "+70%" for 0.7
        Cut, Half,          // the same, not rounded; half of it
        Straight,           // as it is
        Ratio,              // the one by the other
        Falls,              // a hundred percent by it
        Tenfold,
        Hundredth,
        Less,               // percent, by a hundred and back: the game loses one on the way
        Spell,              // the damage of a spell, all four kinds: with what the hero adds to each of them
        Arms,               // the same, with what he adds to the damage of his weapons
        Trap,               // a spell's, and all of it by how well he throws
        Shot,               // physical and fire, a field each: as his weapons', and by how well he throws
        Stare,              // by how hard he strikes, and rounded
        Heal                // by what he knows of magic
    };

    // What the hero adds, 0.35 for 35%, and the factors that his skills and attributes make.
    struct Adds
    {
        std::array<float, 4> arms = {}, magic = {};     // to the physical, fire, magic and poison damage of his weapons and of his spells
        float throws = 1.0f, strikes = 1.0f, heals = 1.0f;
    };
    // The factors of a hero as he is now. Not a number: the curves of his skills can't be read, and what hangs on them has no number either.
    void reckon(Adds& adds, const Hero& hero);

    struct Row
    {
        int16_t art, from;      // `from`: the one whose record has it
        Kind kind;
        uint8_t at, other;      // where the base is; what a level adds stands behind it
        uint8_t types;          // physical, fire, magic, poison, a bit each: for its name
        uint8_t until;          // the level up to which it is certain
        uint16_t most;          // 0: what the record says
        const wchar_t* shape;   // how it is written: "+0%"
        uint32_t word, tail;    // the game's words for it; 0: only the label has them
    };
    std::span<const Row> of(int art);
    // The art whose numbers are in this record: five of the Dark Elf's have theirs in that of a spell. The record's own art where there is no other.
    int whose(int record);

    constexpr size_t kRecord = 0x94;
    // False: there is none. `record`: a copy of the one of Row::from.
    bool number(const Row& row, const std::array<uint8_t, kRecord>& record, const Adds& adds, int level, int& n);
    uint8_t types(const Row& row, const std::array<uint8_t, kRecord>& record);

    // The number in "+42%" or "15 s". False: there is none, or more than one.
    bool numberIn(std::wstring_view text, int& n);
    // The same with another number.
    std::wstring with(std::wstring_view text, int n);
}
