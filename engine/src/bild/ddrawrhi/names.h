#pragma once
#include <ddraw.h>
#include <d3d.h>

#include <cstdint>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The names over the world (Alt: render/world_labels.h) over the finished picture: a faint band behind each, and round its letters a soft dark edge,
// thin, that keeps them apart from snow, sand and night alike. Direct3D 12 only.
namespace DDrawRhi::Names
{
    // A quad as the game draws them, upright, in the frame's pixels.
    struct Quad
    {
        float x0, y0, x1, y1;
        float u0, v0, u1, v1;           // of the page
        uint32_t color;                 // a D3DCOLOR
        IDirectDrawSurface7* page;      // a letter's font page; null: the band of the next name, whose letters follow
        bool whole = false;             // no letter but a picture, in its own colours: on `page`, or if that is null on `sheet`, one of ours
        nvrhi::ITexture* sheet = nullptr;
    };

    struct Look
    {
        float unit;                     // the frame's pixels for one of the game's
        float band, edge;               // how strong: 1 the band as the game has it, the edge as dark as it gets; 0 none
    };

    // False: not to be had here.
    bool ready();
    void draw(IDirect3DDevice7* device, const std::vector<Quad>& quads, const Look& look);
}
