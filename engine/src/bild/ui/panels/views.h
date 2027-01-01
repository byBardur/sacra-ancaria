#pragma once
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The land of Ancaria as it looks from above, houses, woods and rivers, from one end to the other: ancaria\minimappa.anc, small square pictures of it in three sizes,
// drawn once from the world itself (agenti\minimappa). Only those that are looked at are read, on a thread of their own, and given back when nobody has for a while.
namespace Panels::Views
{
    // A place in the world's pixels: 48 * (column - row) across, 24 * (column + row) down.
    struct Piece
    {
        nvrhi::ITexture* picture;
        double x, y, w, h;
        float u0, v0, u1, v1;
    };

    // The file is there. The first call begins to look for it; `failed`: there is none.
    bool ready();
    bool failed();
    // What lies there is under the ground, in tiles of the world: the caves have a land of their own.
    bool below(double column, double row);
    // DDrawRhi::Context lock held: what is to be seen between these, for a screen one of whose pixels shows `sharp` of the world's. In the place of what is still on its
    // way comes a coarser one, if there is any. False: something is missing.
    bool within(bool below, double left, double top, double right, double bottom, double sharp, std::vector<Piece>& out);
    // The same lock; once a frame.
    void frame();
}
