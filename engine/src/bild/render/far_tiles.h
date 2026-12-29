#pragma once
#include <cstdint>
#include <vector>

namespace Sacred
{
    struct cWorldView;
}

// The tiles beside the walk of the rows (display/resolution.cpp) that still have something in the picture. An object hangs on one tile and may reach
// far from it: a cliff over a thousand of the game's pixels below its own, a hall or a ship as far beside it, the light of a big lamp 1260. The walk
// covers 6 tiles to the left, 5 to the right, 5 rows above and 19 below the view (and what the light adds: WorldLight::rowsAbove, tilesLeft): whoever
// hung farther out went with its last part still in view, or its shadow, or its light, and came back as suddenly. 13,000 of the world's 538,000
// objects did at the upper edge alone. Those tiles are drawn too, one by one, and no others.
namespace FarTiles
{
    // The walk, in half rows (24 of the game's pixels) and tiles (96) from its first one: tile j of half row n lies at column + row = its own + n,
    // column - row = its own + 2j + (n odd).
    struct Walk
    {
        int row = 0, column = 0;            // its first tile in the 3x3 loaded sectors (192 x 192)
        float x = 0.0f, y = 0.0f;           // ... and in the view
        int first = 0, last = 0;            // half rows walked, both included
        int left = 0, length = 0;           // tiles walked in each: from -left to length - 1
        float width = 0.0f, height = 0.0f;  // the view's, in the game's pixels
    };
    struct Place
    {
        int n = 0, j = 0;
        float x = 0.0f, y = 0.0f;           // in the view
        int16_t sector = 0, tile = 0;       // as RowPos has them
    };
    // In the order of the walk: by n, then by j. Good until the next call.
    const std::vector<Place>& find(const Sacred::cWorldView* view, const Walk& walk);

    // The game has nine pieces of the world, three by three, and swaps three or five of them when the hero steps out of the middle one. What is tall
    // and stands in those reaches into a corner of the farthest view, and came there at once, or went. It comes and goes softly: how much of an object
    // is there, 0..1, by the number of its piece (WorldStatics::pieceOf).
    float there(uint16_t piece);
    // For test pictures (tools/esplora): the next view is another place, nothing to soften.
    void jumped();
}
