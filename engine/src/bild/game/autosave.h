#pragma once

// [Game] AutoSave: every so many minutes of play the game is saved by itself, when it is quiet: no enemy on the screen, the hero stands still, no window
// is open. Numbers of its own (GAME901 to GAME903), far above those the game gives out, one after the other and then the oldest again: never one the
// player made. In the list they stand with the others and are loaded like them.
namespace AutoSave
{
    int minutes();      // 0: off. The setting, or without one ten in Sacra Ancaria, none in Vanilla
    void frame();       // once a frame of the world, on its thread
    // The player has saved from the savegames' page (`asked`), or the game would not: it says nothing itself when the file could not be written. On the same thread.
    void own(bool asked);
}
