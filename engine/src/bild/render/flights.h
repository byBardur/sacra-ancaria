#pragma once

// What flies leaves an even trail. A ball of fire is a chain of puffs: the game lets one go every fifteenth of a second, where the ball is right then, and
// there it stays, bright as ever, while the ball goes on and is not to be seen until the next one. Its head went in jumps of a third of a tile, on any screen.
// Here the last puff goes along with whoever let it go until there is a next one; then it stays, and comes up behind while the two part. The same for every
// effect of the game that leaves something behind: arrows, comets, stars, what surrounds somebody who runs.
//
// Only while it is drawn: the game's own particles are put back as they were. [Render] SmoothFlights.
namespace Flights
{
    void install();     // the game's function; in the caller's Patch transaction

    // The dust the mage's gust raises. The game has a color for each of its sixteen natures of ground (the high half of the byte), and some are nothing like the ground:
    // the stony desert's is a bright yellow, others are orange, green, blue. `dustOf` is what the ground of this mod looks like; `rises` is told each time the game asks
    // for one what it was given and what it is to be here.
    uint32_t dustOf(uint32_t nature);
    void rises(uint32_t theirs, uint32_t ours);
}
