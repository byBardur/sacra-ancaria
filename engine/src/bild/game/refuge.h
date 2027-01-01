#pragma once
#include "sacred/object.h"

#include <cstdint>

// Whoever of a town is no fighter runs home when danger comes, children and all, and shuts the door behind him: monsters open none. When it is over they come out
// again, as they do every morning. The game has its townspeople do so by themselves, but from a monster near the hero only, and only next to a door.
namespace Refuge
{
    bool install();                             // false: not in this build, everybody stays where he is
    void begin(int column, int row);            // the middle of the town
    void flee(Sacred::cCreature* c);            // he is to go home; said again it changes nothing
    void frame(double now);
    bool hides(uint32_t id);                    // behind a door, or on his last steps to it
    void over();                                // it is quiet again: they come out
    void forget();                              // the world is another one
    int running();                              // so many are still on the way
    int hidden();
}
