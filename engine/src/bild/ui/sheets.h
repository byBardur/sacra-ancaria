#pragma once
#include "ui/letters.h"
#include "ui/ui_canvas.h"

#include <cstdint>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The drawings of game/treasures.h, on the world map (key M): torn sheets that lie at its edge. With the pointer on one it is held up, as large as the screen
// lets it be, and a ring in the ink of its cross goes round the part of the land where the place is; the map moves there by itself. Only with
// [DDraw] Backend=nvrhi and with the parchment ([UI] WorldMap).
//
// They are ancaria\tesori.dat (motore\tesori\fogli.py): the ink of each and one paper for all, put together here for the size they are shown in.
namespace Sheets
{
    struct Place
    {
        int16_t column, row;            // the tile the cross is on
    };
    // Empty: the file isn't there.
    const std::vector<Place>& places();

    // Ink and cross of one of them without its paper, `side` pixels large: straight alpha, a transparent margin of none. -1: all of them, `across` in a row.
    // Any thread.
    Letters::Picture ink(int number, int side, int across);

    // The game's thread: which of them the hero has, a bit for each ...
    void hold(uint32_t those);
    // ... and WorldMap, each time it has drawn the map: the map's point in the screen's corner, the screen's pixels for one of its, and the pointer.
    void onMap(float mapX, float mapY, float scale, float pointerX, float pointerY);
    bool over(float x, float y);        // the screen's: that is one of them, not the map
    // One is held up: this point of the map belongs into that part of the screen. False: none is.
    bool leads(float& mapX, float& mapY, UiCanvas::Bounds& into);

    // The overlay, into the frame about to be shown (DDrawRhi::Context lock held).
    bool pending();
    void drawRhi(nvrhi::ITexture* target);
}
