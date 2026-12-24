#pragma once

#include <cstdint>

// The game paints its cliffs on the ground: the tiles are flat, only the picture stands upright. The light has to know, or snow covers
// a wall of rock like a meadow and puddles hang on it.
namespace Cliffs
{
    // How steep what tile definition `def` shows is: 0 ground .. 15 a wall.
    uint8_t steep(uint32_t def);
}
