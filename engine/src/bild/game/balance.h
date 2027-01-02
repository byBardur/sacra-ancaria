#pragma once
#include <cstdint>

// How dangerous the enemies are. Both of these stand in the program's memory alone: a savegame has nothing of them, and a network game is as in 2004.
//
// [Game] Balance, in Sacra Ancaria and alone: what the numbers of 2004 got wrong. What a common foe's blow does to the hero was to rise with its level, and instead fell
// inside each of four stretches of levels to leap by a quarter from the last of one to the first of the next (5, 11, 21, 36): it rises evenly, from 0.62 of the blow at
// level 1 to all of it at 36. And five kinds of beasts that strike three to seven times as hard as all others of their level strike half as hard.
//
// [Game] Hard, for whoever wants it, in every mode that has what Ancaria adds: bronze, silver and gold, which one who knows the game walks through, are harder. The foes
// strike harder, there are more of them, and in bronze and silver they stand a little more; for that the hero learns faster, and finds more gold and more that is rare.
// Platinum and niobium stay as they are. It holds from the next savegame on that is loaded: those who are there already were made with other numbers.
namespace Balance
{
    bool wanted();                          // the setting, or without one: in Sacra Ancaria
    bool canBeHard();                       // the mode is one of those that have it
    bool hard();                            // it is, here and now
    float blow(const void* striker, const void* struck);        // times what a blow does; on any thread
    uint32_t luck();                        // more of what the game calls the chance to find something; what a slain foe leaves is drawn with it
    void install();                         // in the caller's Patch transaction
    void frame();                           // once a frame of the world, on the game's thread
}
