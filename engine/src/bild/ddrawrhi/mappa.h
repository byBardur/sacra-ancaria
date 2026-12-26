#pragma once
#include <cstdint>

struct IDirect3DDevice7;

// The world map (key M) as a painting that fills the screen: Ancaria's parchment painted again four times as fine as the game's
// (the tiles UI_WORLDMAPUW.., the sheet's first three rows, and UI_WORLDMAPX.., the eight below them). One sheet, 2048x2816 of the game's
// pixels, the units here. The pictures are in ancaria\mappa.anc, already in the formats the card reads;
// without it, or without Direct3D 12, the game's own map stays. All calls with the Context lock held, except draw.
namespace DDrawRhi::Mappa
{
    constexpr float kWide = 2048.0f, kHigh = 2816.0f;

    // What of the sheet the screen shows: the sheet's point in the screen's corner and screen pixels for one of its units.
    struct View
    {
        float x = 0.0f, y = 0.0f, scale = 1.0f;
    };

    // The game's view of 1024x768 pixels of the map, scrolled to (scrollX, scrollY), as large as the screen: it stays in the middle and what
    // the screen has more of the map is shown around it, at the map's edges as far as the map goes. 768 of the map's pixels are the screen's
    // height; on the widest screens the map's 2048 are its width.
    View fit(float scrollX, float scrollY, uint32_t width, uint32_t height);

    // Whether the file is there and this device can draw it.
    bool available();
    // Once per frame. In the world the small pictures are read ahead, the fine ones once the map is open; closed for a while it gives the
    // fine ones' video memory back.
    void onFrame(IDirect3DDevice7* device, bool world);
    // Over the whole render target of `device`; beyond the sheet's edges there is the table it lies on. False: not drawn, nothing is there yet.
    bool draw(IDirect3DDevice7* device, const View& view);
    // For tests: every fine picture the last view needs is there.
    bool complete();
    void measure(bool on);
    float milliseconds();
}
