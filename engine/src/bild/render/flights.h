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
}
