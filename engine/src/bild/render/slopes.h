#pragma once
#include <cstdint>

// Trees on a slope. A tree of the game's is in two parts: what stands, an object cut off flat at the bottom, and its foot, painted into the ground. Where
// the ground falls the foot goes down with it and the tree does not, and a slice of ground is left between them: at 1,160 trees and rocks of Ancaria four
// pixels and more, at some thirty, and so since 2004. Here is how far down each of them has to go, at the left and at the right end of the line where it
// meets its foot (motore/luce/pendii.py). Where the ground rises the tree covers its foot, and nothing is wrong.
namespace Slopes
{
    struct Shift
    {
        float down = 0.0f;      // the game's pixels, at `middle`
        float lean = 0.0f;      // and how much more with every pixel to the right
        float middle = 0.0f;    // from the place of its static
    };
    // The drawing of mixed.pak, and where its static stands. False: it stands well, as nearly all of them do.
    bool of(uint32_t drawing, int32_t x, int32_t y, Shift& shift);
}
