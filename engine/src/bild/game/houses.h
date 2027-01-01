#pragma once
#include "sacred/object.h"

#include <cstdint>

// The doors of the houses. The game's own townspeople go home by night, in the rain and from a monster near the hero, and shut the door behind them (004EF150, the
// states 0, 7 and 2 of +0xFE): these are the functions they do it with (docs/RE_NOTES.md, "Doors"). On the game's thread.
namespace Houses
{
    bool install();                                                         // false: not in this build
    uint32_t doorNear(const Sacred::cObject* who);                          // the nearest one that is not locked, in his part of the world and those around it; 0: none
    bool door(uint32_t id);                                                 // it is there, and one that opens
    bool open(uint32_t id);
    void set(uint32_t id, bool open, uint32_t who);                         // as if he had done it
    bool beside(uint32_t id, bool inside, int32_t& x, int32_t& y);          // where one stands before it, or behind it; units of the world
}
