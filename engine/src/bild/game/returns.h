#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The bosses that come back, in Sacra Ancaria and alone ([Render] Returns): the game makes its dragons and the queens of its swarms once, and whoever has
// slain them has emptied the world of them for good. Here each is in its lair again when the hero has played on for an hour and a half: the clock of the
// game counts, not the PC's. As strong as the hero is by then, and with less of what is unique or of a set on him than the first time.
// Those of the story do not return; nor does anything that happened when they died, the first time, happen again.
//
// Which ones, where and since when stands among the variables of the game's scripts, which the savegame keeps (script.h); he who is back is one more of the
// scripts' creatures, and stays in the savegame without the DLL as well.
namespace Returns
{
    struct Lair
    {
        int beast = -1;                     // of the book (bestiary.h)
        uint16_t type = 0;
        int times = 0;                      // slain
        bool back = false;                  // he is there again
        int minutes = 0;                    // else: real ones, until he is
        int column = 0, row = 0, layer = 0;
        bool placed = false;                // the world map shows it, or the way in: here
        int mapColumn = 0, mapRow = 0;
        bool operator==(const Lair&) const = default;
    };
    // As it is now; the game's thread.
    const std::vector<Lair>& lairs();

    bool wanted();          // the setting, or without one: in Sacra Ancaria
    void install();         // in the caller's Patch transaction
    void frame();           // once a frame of the world, on the game's thread
}
