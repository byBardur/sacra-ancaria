#pragma once
#include <cstdint>

namespace DDrawRhi::Luce { struct View; }

// [Render] Wildlife, with the light: a few fish in the rivers and the lakes, dark shapes under the surface. They keep to the deep water, turn
// before its banks, dart off from whoever walks past, and now and then one comes up and leaves a ring. Drawn by the light's water pass
// (luce.hlsl's faiAcqua), below what the water mirrors. Reads nothing of the game itself; render thread only.
namespace Shoal
{
    // Whether this frame wants to know of that tile of water (the tiles are asked for by turns), and how deep it is there, 0..255.
    bool asks(int column, int row);
    void cell(int column, int row, uint32_t depth);
    // Someone is there: the world's pixels.
    void walker(double x, double y);
    // A ring goes out from there on the water: something fell in, or moves in it. `strong`: 0..1, as large as a fish's own.
    void ring(double x, double y, float strong);
    // The light's share of it: `view` with its hour, weather, corner and art known.
    void gather(DDrawRhi::Luce::View& view, float width, float height, double now);
}
