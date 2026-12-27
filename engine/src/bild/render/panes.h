#pragma once
#include <cstddef>
#include <cstdint>

// The windows and open doors of the houses, one by one. Not all of them are lit at night: who sleeps has put out the light, and the later it is
// the more of them do. Which ones, and how bright each is, is another matter of chance every night; the same night always has the same lights.
// But one stays, low, in a house where the game has a lamp burn: it is found burning by whoever steps in. A house without lamps is dark.
// The house and the room behind each pane stand in windows.inc (motore/luce/accese.py).
namespace Panes
{
    struct Pane
    {
        float x0, y0, x1, y1;       // from the drawing's corner, in the game's pixels; without a size: the light of a room seen through its door
        float dark;                 // 0: as bright as a window gets, 1: no light in it
    };
    constexpr size_t kMost = 16;

    // An open door: the foot of its wall on both sides of it, as a pane's corners, and how high it is; how high its sill stands over the ground
    // (some have stairs), and how far under that foot the drawing says its wall stands. Its light is that of one of the panes.
    struct Door
    {
        float x0, y0, x1, y1;
        float height, sill, wall;
        size_t pane;
    };

    // Once a frame: the day of the game and the hour the world is lit for. In a dungeon they are all lit.
    void at(int day, float hour, bool dungeon);
    // Those of a drawing (an entry of mixed.pak) of the static object at `x`, `y`; how many.
    size_t of(uint32_t number, int32_t x, int32_t y, Pane (&panes)[kMost]);
    // That of a drawing, if it has one. Whether it is open now is not said: its leaf is a thing of the game.
    bool door(uint32_t number, Door& door);
}
