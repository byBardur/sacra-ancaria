#pragma once
#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// The window of the hero's mount ([Render] Steeds, game/steeds.h): the mount itself on a small stage, with what it wears, to be turned with the mouse; the name he
// gives it, its level and how far it is to the next, its pace, its health, its barding and its saddlebags; below them all the others that are his. The game never
// had one. A disc at the left of the screen opens it, beside that of the book of beasts, or the key U; Esc, its cross or one of the game's windows closes it. The
// world goes on, and all beside it is still the game's: one can ride and watch it learn.
namespace Panels::Steed
{
    // The game's, on the thread that draws: the disc, once the small map is there; the open window, over all others.
    void mark();
    void frame();
    bool open();
    bool shown();                                       // its disc
    void leave();
    // Either thread; in the screen's pixels.
    bool covers(int x, int y);
    // A button of the mouse (a bit for each, 1: the left one) went down or up there. True: it is the window's, and the game doesn't get it.
    bool button(uint32_t bit, bool down, int x, int y);
    bool wheel(int delta);
    // Where the gamepad's cursor goes from one place to the next: left, top, right, bottom.
    std::vector<std::array<float, 4>> stops();
    bool typing(int key = 0);                           // a name is written; `key`: or this one went down for it and is still held
    bool message(UINT message, WPARAM wParam, LPARAM lParam);
}
