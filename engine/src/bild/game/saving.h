#pragma once
#include <cstdint>
#include <string>

// The game's own way to write a savegame, asked for from here as its savegame window asks for it. On the game's thread.
namespace Saving
{
    constexpr uint32_t kFirstFree = 0xFFFF;     // instead of a number: the first there is no savegame of

    // Why the world cannot be saved now; null: it can.
    const char* refusal();
    // The game writes in its next frame or the one after. `name`: at most 60 characters, Windows-1252. `picture`: takes one of the frame, which the
    // savegame window shows. Null: it was asked; else why not.
    // `anyWindow`: also while a window is open, as from the savegame window, which has the picture already.
    const char* ask(uint32_t number, const char* name, bool picture, bool anyWindow = false);
    // The game loads that savegame instead of going on, as its quick loading does. Null: it was asked; else why not.
    const char* load(uint32_t number);
    bool busy();                    // asked for or being written, whoever asked
    void forget();                  // what was asked for is not wanted any more
    uint32_t number();              // that of the savegame asked for last
    // Where the savegame of that number is: each of the launcher's ways to play has a folder of its own for them (26/12/2026: looked for in the one of
    // Vanilla, what the game had saved well was told as lost).
    std::string file(uint32_t number);
}
