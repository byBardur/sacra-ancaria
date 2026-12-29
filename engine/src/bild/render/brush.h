#pragma once
#include <cstdint>

// [Render] Brush, with the light: who walks past a bush or a flower brushes it aside; it springs back, to and fro, and is still again after a second
// or two. The shader bends it the way the wind does (ff.hlsl, bends). Only the picture; render thread only, all places in the world's pixels.
namespace Brush
{
    // A new frame, before its first drawing.
    void frame(double now);
    // Somebody's feet are there, on the picture: seen again and again in other places, they walk.
    void passes(uint32_t id, double x, double y);
    // How far to the right a plant is pushed now, -1..1; `x`, `y` its static's place (its name here), `middle` and `row` where it stands on the picture,
    // `half` its width.
    float pushed(int32_t x, int32_t y, double middle, double row, double half);
}
