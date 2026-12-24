#pragma once

struct IDirect3DDevice7;
namespace DDrawRhi::Luce { struct View; }

// The world view's own target on the NVRHI backend ([Render] WorldScale): FrameHooks brackets cWorldView0::render with
// begin and end; between them the device draws into a target `scale` times the frame's size, which end scales down into
// the frame before the interface. Nothing happens for other devices or a scale of 1.
namespace DDrawRhi::World
{
    // `lightArt` > 0: drawn for Ancaria's light (luce.h), which end puts on it as `view` says; target pixels for one pixel
    // of the game's art.
    void begin(IDirect3DDevice7* device, float scale, float lightArt = 0.0f);
    void end(IDirect3DDevice7* device, const Luce::View* view = nullptr);
}
