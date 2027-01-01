#pragma once

// What lies on the world map (key M) besides the game's own signs, in the same metal (signs.h): the bosses the hero has slain, each where it lives, with the time until it is
// there again (game/returns.h), and the town the orcs are in or on their way to (game/invasions.h). With the pointer on one, what it is. Only with the parchment
// ([UI] WorldMap) and [UI] Panels. As near as the map can be had they leave it to be looked at: only what the pointer is on still says what it is.
namespace Panels::MapMarks
{
    // The button held on the map opens a lens in the middle of the screen: the land as the Tab's map has it, much larger and from another side. In the screen's pixels.
    struct Lens
    {
        bool open = false;
        float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
        double worldX = 0.0, worldY = 0.0;      // what is in its middle: the world's pixels, 48 * (column - row), 24 * (column + row)
        double each = 1.0;                      // the screen's pixels for one of them
    };
    // WorldMap, each time it has drawn the map: the map's point in the screen's corner, the screen's pixels for one of its, how near that is (0: the map as the game
    // has it, or from farther; 1: as near as can be), and the pointer.
    void onMap(float mapX, float mapY, float scale, float close, float pointerX, float pointerY, const Lens& lens);
    void frame();       // once a frame, after everything
}
