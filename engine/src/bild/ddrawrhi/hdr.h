#pragma once
#include "rhi/rhi.h"

struct IDirect3DDevice7;

// The game on a monitor that Windows drives in HDR ([Display] Hdr). The frame stays the eight bits it always is and is shown as bright as on any
// other monitor; the light of the world that is brighter than white (a flame, the sun on the water: luce.hlsl's Finale) goes on top of it, as far as
// the monitor can. Only where the world is still seen: where the interface lies over it the frame is no longer what the light left.
namespace DDrawRhi::Hdr
{
    // How many times brighter than plain white the monitor goes; 0: it is not in HDR.
    float most();

    // The world is done (lit, smoothed) and the interface goes over it next.
    void world(IDirect3DDevice7* device);

    // What belongs to the frame that is shown now: the light beyond white, and the world as `world` found it. Context lock held.
    struct Light
    {
        nvrhi::TextureHandle beyond, world;
    };
    Light take();

    // The render thread: `source`, or the part `uv` of it (u0, v0, u1, v1), into the back buffer at `place`; `texels`: how many of it a pixel covers.
    void paint(nvrhi::ICommandList* cmd, nvrhi::IFramebuffer* to, const nvrhi::Viewport& place, nvrhi::ITexture* source, const float uv[4],
        const float texels[2], const Light& light, const Rhi::Hdr& monitor);

    // For tests: gets every back buffer once it is drawn, on the render thread.
    using PaintedFn = void (*)(nvrhi::ICommandList* cmd, nvrhi::ITexture* back);
    void onPainted(PaintedFn fn);
    void painted(nvrhi::ICommandList* cmd, nvrhi::ITexture* back);
}
