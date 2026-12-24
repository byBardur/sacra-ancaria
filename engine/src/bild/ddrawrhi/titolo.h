#pragma once
#include "ddrawrhi/context.h"

#include <cstdint>

struct IDirect3DDevice7;

// Ancaria's start menu: in place of the game's picture of the stone gate (1024x768, twelve tiles and a small pond) a painting
// as wide as the screen, up to 32:9 and 2160 lines, and alive: the moon goes behind the clouds, its beams move through the
// mist, the seal glows like embers, the pond has real waves (drops, leaves, the mouse) over the golden letters on its bed.
// The pictures are in ancaria\home.anc (made by menu\impacchetta.py); without it, or without Direct3D 12, the
// game's own page stays. The entries, the windows and the cursor are the game's, drawn over it. All calls with the Context
// lock held.
namespace DDrawRhi::Titolo
{
    // The page is measured in the pixels of the game's 1024x768 page, whose gate it kept; it goes on around it: 1024 of them high
    // (from -128 to 896), up to 3641 wide. The seal is where the menu's entries go.
    constexpr float kTop = -128.0f, kHigh = 1024.0f, kWide = 3640.9f;
    constexpr float kSealX = 512.0f, kSealY = 366.8f;
    constexpr float kEntriesX = 512.0f, kEntriesY = 392.0f;     // the middle of the seal in the game's own page

    // Where the page's corner (0, 0) lies on a target, and the target pixels for one of its units.
    struct Place
    {
        float left, top, scale;
    };
    // The whole height of the page; on a small screen less of it, so that the game's texts are never drawn smaller than they are.
    Place place(uint32_t width, uint32_t height);

    struct View
    {
        float left = 0.0f, top = 0.0f, scale = 1.0f;    // Place
        float mouseX = 512.0f, mouseY = 384.0f;         // on the page
        bool pressed = false;                       // a mouse button is down
    };

    // Whether the page's file is there and this device can draw it.
    bool available();
    // Starts to read the pictures for a screen of `height` lines, ahead of the first page; any thread.
    void prepare(uint32_t height);
    // The pictures are still being read: until then the screen is better black than the game's page.
    bool coming();
    // The page for a target of `width` x `height`, `seconds` after the one before; null while its pictures are being read.
    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, const View& view, double seconds);
    // The entries the game drew over the page, where they stand (the page's units), and which one the mouse is on.
    struct Entry
    {
        float left, top, width, height;
        bool under;
    };
    void entries(const Entry* list, int count);

    // They come up out of the page while it opens, a soft shadow sets them off, and the one under the mouse glows: `screen` with
    // that, in the part of it given back. Null: nothing to do.
    struct Part { long left, top, right, bottom; };
    nvrhi::ITexture* veil(Context::Cmd* cmd, nvrhi::ITexture* screen, Part& part);

    // The same drawn over the whole render target of `device` (one of this backend's). False: not drawn.
    bool draw(IDirect3DDevice7* device, const View& view, double seconds);
    void veil(IDirect3DDevice7* device);
    // While muted the device takes the game's draws and draws nothing: its own page, under this one.
    void mute(IDirect3DDevice7* device, bool on);
    // Every frame without the page: after a while it gives back its video memory.
    void rest();

    // For tests: the page as it is `seconds` after its opening (< 0: it opens now), and always the same sequence.
    void restart(double seconds);
    // [Debug]: the GPU milliseconds of the last page known, when `on`.
    void measure(bool on);
    float milliseconds();
}
