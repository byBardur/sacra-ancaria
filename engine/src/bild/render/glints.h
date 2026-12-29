// Of what color shines what hangs in the air: the sparks, flames and rays of the spells. The game gives the light of a spell a place and a width
// but no color, and Ancaria's light took every one for a fire: frost and poison lit the land orange. The pictures the game draws there know
// better ([Render] SpellColors).
#pragma once
#include <cstdint>
#include <string_view>

namespace Glints
{
    // The mean color of what one of the game's pictures of effects shows (0xRRGGBB, its strongest part 255); 0: it isn't one.
    uint32_t of(std::string_view name);

    bool on();

    // A frame of the lit world begins: what was drawn in the last one is what around() tells of from now on.
    void newFrame();

    // Something that is added to the picture was drawn, with a picture of that color (of()) and in that color itself (0xAARRGGBB, `faded`: its
    // alpha counts), over that part of the frame, in its pixels.
    void add(uint32_t picture, uint32_t color, bool faded, float left, float top, float right, float bottom);

    // The color of what shone around a light at that place of the frame, its strongest part 1. `unit`: how many of the frame's pixels one of the
    // game's is. False: nothing did.
    bool around(float x, float y, float unit, float (&color)[3]);
}
