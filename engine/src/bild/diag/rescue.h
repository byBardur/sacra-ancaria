#pragma once

// The game is about to be ended for a reason that is not its own (CardLost), and its world is whole: it saves first, by its own hand, as if the
// player had asked for it in the savegame window. Always to the first number that is free, never over one that is there.
namespace Rescue
{
    enum class State { None, Writing, Written, Failed };

    // On the game's thread. False: nothing was asked for, there is no world, it is a network game, the hero is dead or a trade is under way.
    bool ask();

    // The game writes in its next frame or the one after.
    State state();

    // It never came to the end, or fell on the way: the half file goes.
    void giveUp();
}
