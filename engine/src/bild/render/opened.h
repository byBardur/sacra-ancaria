#pragma once
#include <cstddef>
#include <cstdint>

// What is seen of a house from outside too while the hero is in it. The game draws an opened house with other pieces: its rooms, and with them the
// roofs and walls that stay in view, the same pixels as before under other numbers. Every such piece was laid over the closed house
// (motore/luce/case_aperte.py): where both show the same, the light is told of the piece that stood there, and its snow, its rain and its
// shadows stay as they were (its relief is that one's too, in the pack). Nothing else of the piece changes.
namespace Opened
{
    struct Part
    {
        uint16_t x0, y0, x1, y1;    // from the drawing's corner, in the game's pixels; the parts of a drawing cover it once
        uint16_t from;              // 0: of a room; else which of `froms`, counted from 1
    };
    struct From
    {
        uint16_t number;            // the closed house's piece (an entry of mixed.pak)
        uint16_t lower;             // how much lower than its relief says that one's foot stands, the game's pixels
        uint8_t flat;               // it lies on the ground
    };
    struct Cut
    {
        const Part* parts = nullptr;
        const From* froms = nullptr;
        size_t count = 0, sources = 0;
        uint16_t width = 0, height = 0;
    };
    constexpr size_t kMost = 60;    // of `froms`

    // That of a drawing which only shows while its house is open; false: all of it is of a room.
    bool of(uint32_t number, Cut& cut);

    // Crates, barrels, an armourer's wares: they stand beside some houses, drawn again as they were when the house opens, and in the rooms of many
    // others. The pack's sign for what stays in view (Drawing::Shell) is one for all of them, so each is asked where it stands
    // (motore/luce/ospiti.py). x, y: its static's place in the world.
    bool staysInView(uint32_t number, int32_t x, int32_t y);
    // Something put into a room that is no piece of the house: the game doesn't say that it is in there.
    bool guest(uint32_t number, int32_t x, int32_t y);
    // Of a burnt farm, which has no roof: it snows and rains on its floor with the hero in it as before.
    bool roofless(uint32_t number, int32_t x, int32_t y);
}
