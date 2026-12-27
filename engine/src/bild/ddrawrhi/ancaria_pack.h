#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

// Ancaria's pictures: the packs in the folder ancaria of the game (ancaria\*.pak, made by motore\pacchetto\crea_ancaria.py; a
// later name goes over an earlier one) with the game's sheets in full color at two sizes and, for those with the world's
// objects, the relief the light needs. A texture of the game that has a picture here, by its name in Texture.TMP, gets it
// instead of its Texture*.pak entry when it is loaded (perf/texture_loader.cpp, texture_stream.h). Without a pack nothing
// changes.
namespace DDrawRhi::AncariaPack
{
#pragma pack(push, 1)
    struct Picture
    {
        char name[32];              // upper case, zeros after it
        uint16_t width, height;
        uint8_t levels;             // each half the size of the one before
        // 1: color, 2: color and relief, 3: the relief of a sheet of the ground (reliefOfGround), nothing else. 4: what an update changes of
        // an earlier pack's picture of this name, size and `blocks`, and nothing else of it (motore/pacchetto/cambi.py): the pack of a few
        // hundred MB instead of the world over again. Such a one is never handed out: it goes into the earlier one's `changes`.
        uint8_t kind;
        uint16_t none;              // in memory: which of the packs
        uint64_t offset;            // the color's levels zlib-packed, then the relief's
        uint32_t colorPacked, reliefPacked;
        uint32_t colorBytes;        // BGRA8, or `blocks`
        uint32_t reliefBytes;       // BC5, twice as wide: left the normal (x, y), right height and thickness (ff.hlsl's psLuce); kind 3: as wide
        // The color is in the graphics card's own blocks, BC7: a quarter of the memory there and here, a third of the download
        // (motore/pacchetto/comprimi.py; a sheet that would show it stays as it was). 0: BGRA8.
        uint8_t blocks;
        uint8_t pad[3];
        uint32_t changes;           // in memory: which of the changes go over it, one more than the place; 0: none
    };
    static_assert(sizeof(Picture) == 72);

    // A light a drawing gives by itself: a crystal, a brazier, a lantern.
    struct Light
    {
        uint16_t x, y;              // from the drawing's corner, in pixels of its relief
        uint32_t radius;            // in the game's pixels; 0: none
        uint8_t blue, green, red, none;
    };

    // What the light must know of a drawing (an entry of mixed.pak) besides its pixels.
    struct Drawing
    {
        // Shines: its relief tells where it gives light. Floor: a carpet, a deck, a floor of slabs: it lies on the ground, whatever
        // the game's own flag says. Shell: a building's piece that shows from outside too (a castle's walls, drawn again while the
        // hero walks on them): it is no wall of a room. Shaped: it lies on the ground (Floor) but shows something that doesn't, a gate in a
        // hill, a cave's mouth, a piece of a mountain drawn again over who walks behind: its relief is that shape, as the ground's is.
        // Doorway: a building through whose open door the ground of the room is seen: `light` hangs in that room, though nothing of the
        // drawing shines.
        enum : uint32_t { Trunk = 1, Lantern = 2, Building = 4, Shines = 8, Floor = 16, Shell = 32, Shaped = 64, Doorway = 128 };
        uint32_t number;
        uint32_t what;
        // Of a house, how deep it is behind the line it stands on, how high its walls are and how steep its roof (13 bits, ff.hlsl):
        // the shape of its shadow. 0: unknown. Of a tree cut straight off (Trunk), how wide the cut is, in the game's pixels: what is
        // missing below it, roots and low boughs, is painted on the ground.
        uint32_t volume() const { return what & Building ? what >> 8 & 0x1FFF : what & Trunk ? static_cast<uint32_t>(trunk[2]) >> 1 & 0x1FFF : 0; }
        union
        {
            float trunk[9];         // Trunk: Luce::root's
            Light light[3];         // Shines or Doorway without Trunk
        };
        // The game's pixels from its top to the row of tiles it usually stands on, or to its last row; 0: unknown. Where the
        // tile lies lower, its line on the ground does too.
        uint16_t bottom;
        uint16_t lower;             // how far that line lies below what the relief says: the top of a tower built of many drawings
    };
    static_assert(sizeof(Drawing) == 48);
#pragma pack(pop)

    bool present();
    // Any case; null: the pack has none of this name.
    const Picture* find(std::string_view name);
    const Drawing* drawing(uint32_t number);
    // The game paints cliffs, hills and caves on flat tiles. What shape a sheet of the ground shows (motore/luce/terra_rilievo.py), an
    // entry of its own beside the sheet's, ISO123.RIL: one level of the game's size, the normal's x (right) and y (away from the viewer)
    // over the ground, 0 flat. Null: all of the sheet is flat, or no pack knows.
    const Picture* reliefOfGround(const Picture& sheet);
    // The picture's levels one after the other; any thread. `relief` may be null.
    bool read(const Picture& picture, std::vector<uint8_t>& color, std::vector<uint8_t>* relief);
    // What read() gave as `color`, in BGRA8 for who looks at the pixels (Direct3D 9, the sprites' trimming): `blocks` are opened.
    void unblock(const Picture& picture, std::vector<uint8_t>& color);
}
