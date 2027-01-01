#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The quests of the hero's log book, as the game's scripts keep them (docs/RE_NOTES.md, "The log book's quests"). Only read, but for the one that is
// followed, which is set with the function the book itself calls when an entry is clicked. On the game's thread, with a world there.
namespace QuestLog
{
    enum class Kind : uint8_t
    {
        Story,      // of the campaign: the game chooses the one that is followed
        Side,
    };

    struct Quest
    {
        int32_t index = 0, number = 0;      // the place in the book, and what the scripts call it
        Kind kind = Kind::Side;
        bool followed = false;              // the arrow at the small map points to it
        bool placed = false;                // it has a place to go to:
        double column = 0.0, row = 0.0;     // tiles of the world
        std::wstring title, goal, now;      // `goal`: in a few words; `now`: what was written down last
    };

    void install();                         // finds what is needed; in no Patch transaction, nothing is changed
    bool there();
    std::vector<Quest> open();              // those not done, in the order they came
    enum class End : uint8_t { Not, Solved, Failed };
    End ended(int32_t index, int32_t number);
    bool follow(int32_t index);             // a side quest that isn't done; false: it can't be
}
