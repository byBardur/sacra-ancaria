#pragma once

namespace DDrawRhi::Luce { struct View; }

// Where the ground lies under a roof: a barn's floor seen through its gate, an open shed, the planks along a town's wall, a cloister. No snow
// falls there, no rain, whatever the picture shows above it. The game marks the tiles of a building (it opens the roof over whoever steps on
// one); motore/luce/coperti.py takes of them what is behind the foot of its front, and every place was looked at by eye. A tent has that ground
// for its floor: its lamp lights no other (Luce::Lamp::Tent).
namespace Roofs
{
    // Those of a frame `width` by `height` target pixels large, `view` with its corner, art, weather and lamps known. For the frame only; render thread.
    void gather(DDrawRhi::Luce::View& view, float width, float height);
}
