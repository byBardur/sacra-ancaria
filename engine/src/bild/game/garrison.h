#pragma once
#include <cstdint>

// No town stays empty ([Render] Guards; in Sacra Ancaria, or wherever one wants it): in the game of 2004 whoever falls is gone for good, and a hero who comes back
// to a town after some hours finds its gates without a guard. Here somebody else has the place after ten minutes of play, never before the hero's eyes: soldiers,
// townspeople and farmers, merchants, smiths and masters, 1622 of them all over Ancaria.
//
// Who lives where is read from the scripts of the player's own game, and whoever comes is made by the very line that made the one before him. That somebody is
// missing is known without a note of it: the game marks which part of the world it has peopled, and there is nobody alive who has his home there. So the towns
// that were emptied long ago fill again too, and the savegame has nothing of it but the people.
namespace Garrison
{
    bool wanted();                                      // the setting, or without one: in Sacra Ancaria
    void install();
    void frame();                                       // once a frame of the world, on the game's thread
    bool knows(uint32_t type, int column, int row);     // it sees to that place now
}
