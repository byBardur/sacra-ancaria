#pragma once

struct IDirect3DDevice7;
struct IDirectDrawSurface7;

// How the things of fishing look (game/things.h): painted ones, in ancaria\pesca.anc (agenti/pesca/disegni.py). In the backpack, on a merchant's table and on
// the ground they stand for the bar the thing is made from. Render thread only.
namespace ThingPictures
{
    constexpr int kLevels = 3;                  // 0: as large as they are painted, 128 across a cell; each of the next half as large

    // The texture of one of Things::Kind; null: it isn't there, or not yet. `wide`, `high`: how many cells of the backpack it covers.
    IDirectDrawSurface7* of(IDirect3DDevice7* device, int kind, int level, int* wide = nullptr, int* high = nullptr);
    // A texture of these pixels (BGRA, a line after the other). The caller's.
    IDirectDrawSurface7* make(IDirect3DDevice7* device, const unsigned char* pixels, int width, int height);
}
