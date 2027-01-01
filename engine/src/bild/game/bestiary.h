#pragma once
#include <cstdint>
#include <span>
#include <string>

// What the hero has beaten, creature by creature: the beasts of the book (ui/panels/codex.h) and how well he knows each of them ([UI] Bestiary, in Sacra
// Ancaria). The game itself counts for every type of creature how many of it a hero has slain, and has always kept that in the savegame; here it is only read.
// Whoever has beaten enough of a kind hits it harder, a little: the damage of the hero's own blows, arrows and spells, not in a network game.
namespace Bestiary
{
    enum class Kin : uint8_t { Animals, Beasts, Insects, Orcs, Undead, Ghosts, People, Soldiers, Elves, Demons, Dragons, count };

    struct Beast
    {
        Kin kin;
        bool boss;          // one of its own, with other marks
        bool placed;        // some of them live where the world map shows it
        uint16_t first;     // of its types, which count together: those that share a name
        uint8_t count;
    };
    std::span<const Beast> all();
    std::wstring name(int beast);           // the game's own, in its language
    int ofType(uint32_t type);              // -1: none of the book's

    struct Tally
    {
        uint32_t slain = 0;
        uint16_t level = 0;                 // of the strongest one
        bool operator==(const Tally&) const = default;
    };
    Tally tally(int beast);

    // How well he knows it: 0 not at all, then four ranks, each from so many on.
    constexpr int kRanks = 4;
    constexpr uint32_t kFrom[2][kRanks] = {{1, 101, 501, 1201}, {1, 4, 11, 26}}, kFull[2] = {2500, 50};        // of the others, of a boss
    constexpr float kHarder[kRanks + 1] = {0.0f, 1.5f, 2.0f, 3.5f, 5.0f};                                        // per cent
    constexpr int rank(bool boss, uint32_t slain)
    {
        int r = 0;
        while (r < kRanks && slain >= kFrom[boss][r])
        {
            ++r;
        }
        return r;
    }

    bool wanted();          // the setting, or without one: in Sacra Ancaria
    void install();         // in no Patch transaction
    void frame();           // once a frame of the world, on the game's thread

    // The first of a kind, or a rank he has come to; the oldest that wasn't asked for yet.
    struct News
    {
        int beast = -1, rank = 0;
    };
    bool news(News& out);
    // Whether its page has something he hasn't looked at yet: the first of a kind, or another rank. Kept in the savegame; what a hero from before that knows
    // already isn't new to him. Either thread: what he has looked at is written down with the next frame of the world.
    bool fresh(int beast);
    void looked(int beast);
    // Another number whenever one of the tallies has changed.
    uint32_t version();
}
