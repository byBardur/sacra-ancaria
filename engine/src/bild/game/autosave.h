#pragma once
#include <cstdint>
#include <string>

// [Game] AutoSave: every so many minutes of play the game is saved by itself, when it is quiet: no enemy on the screen, the hero stands still, no window
// is open. Numbers of its own (GAME901 to GAME930), far above those the game gives out: each hero keeps his last three, another's are never touched, and
// never one the player made. In the list they stand with the others and are loaded like them.
namespace AutoSave
{
    int minutes();      // 0: off. The setting, or without one ten in Sacra Ancaria, none in Vanilla
    void frame();       // once a frame of the world, on its thread
    // The player saves, from the savegames' page: into a number of its own, as soon as the game can, and he is told what came of it. `name`: in the game's
    // letters, `shown`: the same in UTF-8. `instead`: the savegame it takes the place of, which goes into the recycle bin once the new one is there to its
    // end; 0: none. On the same thread.
    void own(const std::string& name, const std::string& shown, uint32_t instead);
}
