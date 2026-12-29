#pragma once
#include <cstdint>

struct IDirect3DDevice7;

// Draw-list take-over, static objects (docs/NvrhiRenderer.md stage 7): the world view's object pass (objects2,
// 0x62FF60) walks five draw lists; for an entry of a static object (kind 1: buildings, trees, props) the game picks the
// sprite's animation frame, places, culls, lights and fades its quads and feeds them to its sprite batcher. With the
// NVRHI backend SacredBild does that itself from the same data (the static object, its sprite descriptor, the frame's
// quads) and hands the quads to its batcher, in the list's order. The game's code for that entry is jumped over; every
// other entry kind is still the game's. Off, or on another backend, or where the code there isn't the expected one
// (another build), the game's own code runs.
namespace WorldStatics
{
    void install();
    // The static objects and the water are SacredBild's to draw.
    bool ready();
    // The water pass (a detour of its own, in a transaction before Resolution's hook of the same function).
    void installWater();

    // For who is drawn between the objects (crowd.h): an object's record of 0x37 bytes or null, and what the game's own batcher holds, drawn.
    const uint8_t* record(const void* view, uint32_t id);
    // How far the objects of a tile reach, `first` and those after it: their pictures and the light of their lamps in `box`, the shadows of the trees
    // wherever sun and moon stand in `shade`; left, top, right, bottom from the world's pixel (x, y). Nothing: right before left (far_tiles.h).
    void reach(const void* view, uint32_t first, int32_t x, int32_t y, int32_t (&box)[4], int32_t (&shade)[4]);
    // The number of the piece of the world (64 x 64 tiles) that object belongs to.
    uint16_t pieceOf(const void* view, uint32_t id);
    void flush(const void* view, IDirect3DDevice7* device);

    // A world drawn without Ancaria's light has the game's own, and it falls on those of ours who are there too. What it is at a place (0x00RRGGBB;
    // where that is as the entries of the draw lists have it), and the glow around a lamp whose middle is there in the frame, that far to each side, as
    // the game has it at night; by day there is none. `strong`: how much of it there is.
    uint32_t lightAt(float x, float y);
    void glow(IDirect3DDevice7* device, float x, float y, float size, float strong);
}
