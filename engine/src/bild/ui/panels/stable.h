#pragma once
#include <array>
#include <cstdint>
#include <vector>

// The window of a stable (game/stables.h), to the right of the one the game opens for whoever talks to a dealer in horses: what it costs and what it is good for, or
// its two stalls with what stands in them. It comes and goes with that window.
namespace Panels::Stall
{
    void frame();                                       // the game's, on the thread that draws; over all others
    // Either thread; in the screen's pixels.
    bool covers(int x, int y);
    // A button of the mouse (a bit for each, 1: the left one) went down or up there. True: it is the window's, and the game doesn't get it.
    bool button(uint32_t bit, bool down, int x, int y);
    std::vector<std::array<float, 4>> stops();          // where the gamepad's cursor goes: left, top, right, bottom
}
