#pragma once
#include <cstddef>
#include <cstdint>

// The windows and open doors of the houses, one by one. At night they say what burns inside: the lamps the game has in its houses burn all night, and
// a pane is as bright as what gets to it of those near it. One far from all of them keeps a thread of light; a house without lamps is dark.
// How much of the light of its house's lamps gets to each pane stands in windows.inc (motore/luce/accese.py).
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

    // Once a frame: the day of the game and the hour the world is lit for; how strong the lamps are, 0 to 1. In a dungeon they are all lit.
    void at(int day, float hour, bool dungeon, float lamps);
    // Those of a drawing (an entry of mixed.pak) of the static object at `x`, `y`; how many.
    size_t of(uint32_t number, int32_t x, int32_t y, Pane (&panes)[kMost]);
    // That of a drawing, if it has one. Whether it is open now is not said: its leaf is a thing of the game.
    bool door(uint32_t number, Door& door);
    // The hero in a house: the game draws its rooms and leaves out its front, and with it went the light its open door throws before the house. Which
    // doors a piece of a room at `x`, `y` stands for: the drawing with the door, where its static stands, and its corner from there. How many.
    // `whole`: he is upstairs, and the door is still in view.
    struct Front
    {
        uint32_t number;
        int32_t x, y;
        float left, top;
        bool whole;
    };
    constexpr size_t kFronts = 4;
    size_t fronts(uint32_t number, int32_t x, int32_t y, Front (&fronts)[kFronts]);
}
