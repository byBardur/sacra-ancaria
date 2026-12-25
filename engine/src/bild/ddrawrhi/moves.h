#pragma once
#include <cstddef>
#include <cstdint>

// Drawings between two of their pictures. The game has a waterfall, a banner, a flame or the water painted a few times over and shows one after the
// other, three to twenty-five a second: they jump. In Ancaria's light the drawing's shader (ff.hlsl's MOVES) shows what lies between two of
// them: each moved along the way things take from one to the other, as far as the time between them has gone, and one fading into the other.
// That way is measured beforehand (motore/pacchetto/crea_moti.py), a small map for every two pictures, in a sheet of ours: MOTI.
// Without it, or where nothing moves but the light does, they only fade.
struct IDirectDrawSurface7;

namespace DDrawRhi::Moves
{
    // A render state of ours, which the batcher keeps like the game's own: what the next draws show (add()'s number); 0: their texture as it is.
    // The draws' first texture coordinates are then places on the drawing, in the game's pixels.
    constexpr uint32_t kState = 255;

    // A piece of a picture: where on the drawing (the game's pixels, the last ones not in it), and its corner on the sheet (likewise).
    struct Piece
    {
        IDirectDrawSurface7* sheet = nullptr;
        int16_t left = 0, top = 0, right = 0, bottom = 0;
        uint8_t u = 0, v = 0;
    };

    // The pixels of both are there; those of the ones after them are asked for in time by looking them up.
    bool ready(const Piece* pieces, size_t count);

    // Between `a` and `b`, `part` of the way (0..1); `first`: the number of the drawing's first picture (mixed.pak), `picture`: which one of its
    // `a` is, for the way things take. Good for this frame; 0: they cannot be shown so.
    uint32_t add(const Piece* a, size_t countA, const Piece* b, size_t countB, float part, uint32_t first = 0, uint32_t picture = 0);
    // Sheets that fill what they are drawn on, the water's: `b` is the picture after the texture the draw has. The coordinates are the sheet's.
    uint32_t add(IDirectDrawSurface7* b, float part);

    // Asks for the ways things take, ahead of the first drawing; `wait`: until they are read.
    void prepare(bool wait = false);

    // Once a frame: lets go of what the graphics card is done with. And which one it is.
    void newFrame();
    uint32_t frame();

    // The device's: where in the upload ring it is for the draws recorded now (16-byte elements), with its textures ready to be read. 0: nowhere.
    uint32_t place(uint32_t number);
}
