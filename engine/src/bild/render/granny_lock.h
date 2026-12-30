#pragma once
#include <cstdint>

// granny.dll lets one thread in at a time: each of its 101 functions counts itself in, waits until it is the only one, and counts itself out at its end. Two that
// come in the same moment both count two and wait for each other for ever: the game stands still. While a frame is drawn, a click that loads the figure of a thing
// is enough for it. The processors of 2004 ran one thread at a time, which made it all but impossible. Here a function takes the count from 0 to 1 or waits.
namespace GrannyLock
{
    // Once, before a thread of ours calls Granny and not inside a Detours transaction.
    void install();

    // How often a thread found another one inside.
    uint32_t meetings();
}
