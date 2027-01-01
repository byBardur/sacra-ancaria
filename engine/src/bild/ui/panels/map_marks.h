#pragma once

// What lies on the world map (key M) besides the game's own signs: the bosses the hero has slain, each in a round frame where it lives, with the time until it is
// there again (game/returns.h), and the town the orcs are in or on their way to (game/invasions.h). With the pointer on one, what it is. Only with the parchment
// ([UI] WorldMap) and [UI] Panels. As near as the map can be had they leave it to be looked at: only what the pointer is on still says what it is.
namespace Panels::MapMarks
{
    // WorldMap, each time it has drawn the map: the map's point in the screen's corner, the screen's pixels for one of its, how near that is (0: the map as the game
    // has it, or from farther; 1: as near as can be), and the pointer.
    void onMap(float mapX, float mapY, float scale, float close, float pointerX, float pointerY);
    void frame();       // once a frame, after everything
}
