#pragma once

#include <nvrhi/nvrhi.h>

struct IDirect3DDevice7;

// A look for the world ([Render] Filter, render/filter.h) over what the device has drawn into its render target so far, on the NVRHI backend: from
// FrameHooks after the world view and its antialiasing, before the names over it and the interface. The frame is copied and one full-screen pass
// (shaders/filtri.hlsl) writes it back; without a look nothing at all is done. Direct3D 12 only.
namespace DDrawRhi::Filtri
{
    // shaders/filtri.hlsl says what they are.
    struct Look
    {
        float gamma[3] = {1.0f, 1.0f, 1.0f}, colour = 1.0f;
        float black[3] = {}, curve = 0.0f;
        float white[3] = {1.0f, 1.0f, 1.0f}, pivot = 0.4f;
        float corners = 0.0f, glow = 0.0f;
        bool dots = false;      // as many pixels each as the screen needs for some 720 rows
        double atX = 0.0, atY = 0.0;    // how far the picture has moved over the world since any moment, pixels: the dots stay where they are in it
        float tube = 0.0f;
        float share = 1.0f;
    };

    // False if nothing was done (not this backend's device, a resource failed).
    bool apply(IDirect3DDevice7* device, const Look& look);
    // Its pipeline for a render target of that format, to be made ahead (pipelines.h).
    void expect(nvrhi::Format target);
}
