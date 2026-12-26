#pragma once
#include <windows.h>
#include <ddraw.h>

// [UI] NativeFonts (Backend=d3d9 and nvrhi): the game's text at the UI's scale instead of stretched from 1024x768.
//
// The game makes its text from 256x256 font pages: for every character a font shows for the first time, the glyph
// rasterizer (cFontTTF2, ENG 0x651CB0) draws it with GDI into a small system memory surface and the glyph copy
// (0x64E860) puts it into a free cell of a page (16-bit, white, alpha from the gray level); text is drawn as quads
// with the cells' texture coordinates, in 1024x768 units, and the UI canvas stretches them. Here every glyph the game
// copies is drawn again with GDI in the same font at the UI's scale (the menus' canvas, in steps of 1/8) and put into
// the same cell, scaled, of a sharper copy of the page (BGRA8, 256 * scale; a Direct3D 9 texture or an NVRHI one). When a page is drawn from, the device
// samples the copy: the texture coordinates are relative, so they hit the same cells, and the layout, line breaks
// and hit boxes stay the game's. A change of scale (another window size) draws the page's glyphs again.
namespace FontShadow
{
    // Queues the hooks in the caller's Patch transaction (own backends only: not Backend=chain).
    void install();

    // The game leaves the last two rows of every letter's cell out (it shows y + 0.5 to y + h - 2 of a cell h rows high, over h pixels): the tails of g, p,
    // q and y were always cut. The sharper pages keep them. If a quad of `page` between the heights `top` and `bottom` of the screen, which show the page's
    // `v0` and `v1` (0..1) and were `high` pixels of the game, is such a letter, it goes on to the end of its cell, and begins below the blank first row,
    // where a tail of the row above may end. Returned: half a row of the sharper page in the game's rows, how far inside `v0` and `v1` to sample; 0: no letter.
    float showTail(IDirectDrawSurface7* page, float& top, float& bottom, float& v0, float& v1, float high);

    // Some of the translated texts end in the colon the game puts behind them itself ("Livello successivo::"). Asked for every quad of the interface in
    // turn, its upper left corner at (x, y) of the game's screen and (u, v) of `page`: true for a colon right behind another, which is not drawn then.
    bool secondColon(IDirectDrawSurface7* page, float x, float y, float u, float v);
}
