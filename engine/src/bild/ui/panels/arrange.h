#pragma once
#include "ui/ui_canvas.h"

#include <array>
#include <cstdint>
#include <vector>

// The player's own layout of the interface ([UI] Arrange): K opens a page over the game on which every piece of it is dragged to where he wants it, made larger or
// smaller with the wheel and put away with the right button. What stands there always goes one by one; the windows too, but they have one size among them, as
// Ancaria's windows (panels.h) lie on each other, and none of them is put away.
//
// Of a piece it is kept from which corner, edge or middle of the screen it is reckoned, how far from there it stands, how large it is and whether it is there at
// all ([UI.Arrange]): so another resolution changes nothing. Where a piece stands if nobody touched it is written in one place, arrange.cpp's natural(); whoever
// draws one goes on in his own coordinates and asks of() where those lie now.
namespace Panels::Arrange
{
    enum class Piece : uint8_t
    {
        Bar, Portraits, Map, Quests, Discs, Lasting, Fight, Notes,      // what stands there always, or comes by itself
        Pack, Stall, Sheet,                                             // the windows
        Middle,                                                         // those that open in the middle: they only have the size
        count
    };
    constexpr size_t kPieces = static_cast<size_t>(Piece::count);

    // What stood at X, Y of the screen (its pixels) stands at `x` + X * `by`, `y` + Y * `by` now.
    struct Place
    {
        float x = 0.0f, y = 0.0f, by = 1.0f;
        float left = 0.0f, wide = 0.0f; // its box, there where nobody touched it
        float side = 0.0f;              // it is reckoned from the left (0), the middle (0.5) or the right (1): what gets wider with its contents does so from there
        bool shown = true;
        bool own = false;               // the player had a hand in it
        bool operator==(const Place&) const = default;
    };

    bool wanted();
    // Any thread.
    Place of(Piece piece);
    // One of the game's windows: the frame it runs in (UiAnchor), from the one it would run in.
    UiCanvas::Frame of(Piece piece, const UiCanvas::Frame& frame);
    // Pixels for a line of the 1440, of the interface as large as [UI] Scale has it: the size of what nobody touched.
    float line();
    // How far the game's bar goes to either side of its middle (512 of the 1024): it gets longer with the places the hero wins.
    float barHalf();
    int changes();                      // another number whenever something was changed

    // The page, on the thread that draws.
    void frame();
    bool open();
    // Either thread; in the screen's pixels.
    bool button(uint32_t bit, bool down, int x, int y);
    bool wheel(int delta);
    bool typing(int key);
    bool message(unsigned message, uintptr_t wParam, intptr_t lParam);
    std::vector<std::array<float, 4>> stops();
}
