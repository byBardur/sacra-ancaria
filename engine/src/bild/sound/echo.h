#pragma once

// The echo of a place, with the reverb the game's sound library has had since 2002 and the game never asked for: caves and cellars ring, a room gives back a
// little, outside there is none. Clicks, jingles and music are no part of the world and stay as they are. [Sound] Echo. Render thread only.
namespace Echo
{
    // What of a place there is to hear: how long its echo lasts, after how long it starts, how much sooner its high notes are gone (1: they last as long), how
    // loud it is.
    struct Place
    {
        const char* name;
        float seconds, after, high, loud;
    };

    void now(bool dungeon);     // with the lit world, every frame: the game tells it while it draws, no later
    void onFrame();
}
