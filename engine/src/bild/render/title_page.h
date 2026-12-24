#pragma once

// Ancaria's start page ([UI] StartPage, ddrawrhi/titolo.h) under the game's start menu: the painting over the whole screen
// in place of the picture of the stone gate and its pond, which the game draws in the middle 1024x768. The game goes on with
// all it does there (its water, its states); only what it draws before the entries is dropped. Direct3D 12 only.
namespace TitlePage
{
    // Outside a Patch transaction, after the game's code is there.
    void install();
    // After every flip.
    void onFrame();
    // The game has started and is on its way to the page, which has not shown yet.
    bool opening();
    // Where the start menu's 1024x768 canvas lies so that its entries are within the page's seal; false: the page is off.
    struct Canvas
    {
        float scale, left, top;
    };
    bool canvas(Canvas& out);
}
