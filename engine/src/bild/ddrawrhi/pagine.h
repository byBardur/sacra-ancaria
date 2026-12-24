#pragma once
#include "ddrawrhi/context.h"
#include "ddrawrhi/titolo.h"

#include <cstdint>

struct IDirect3DDevice7;

// Ancaria's other menu pages: under the choice of the hero, the savegames, the options and the network pages, in place of the game's
// 1024x768 pictures (twelve tiles each) the same pictures painted again, as wide as the screen up to 32:9 and 2160 lines high, and alive
// like the start page (titolo.h): the mist flows, the light shafts drift, the water has real waves, the braziers burn. The page's things
// stay where they are. The pictures are in ancaria\pagine.anc (made by menu\pagine.py); without it, or without Direct3D 12,
// the game's own stay. All calls with the Context lock held.
namespace DDrawRhi::Pagine
{
    // Loading: the stone seal of the game's loading and saving picture, whose runes light up one after the other (progress()).
    enum class Page { Heroes, Savegames, Options, Network, Loading, Demon, count };

    // The painting around the game's page of 1024x768, whose corner is (0, 0).
    constexpr float kWide = 2736.0f, kHigh = 768.0f;
    // Where the page lies on a target: whole, in the middle.
    Titolo::Place place(uint32_t width, uint32_t height);

    // Whether the pictures' file is there and this device can draw them.
    bool available();
    // The page's pictures are still being read.
    bool coming(Page page);
    // Behind the start page: reads the pages' pictures one after the other, so that they are there when a page opens.
    void ahead(Context::Cmd* cmd, uint32_t height);
    // The page for a target of `width` x `height`; null while its pictures are being read. The loading comes out of what is on `screen`.
    nvrhi::ITexture* render(Context::Cmd* cmd, uint32_t width, uint32_t height, Page page, const Titolo::View& view, nvrhi::ITexture* screen = nullptr);
    // How far the loading is, 0 to 1, and how much of what was on the screen stays behind the seal. Page::Loading's picture is waited for:
    // nothing else happens meanwhile.
    void progress(float done, float behind = 0.0f);
    // After the loading: what the game draws now (`screen`) comes out of the last picture of it, `t` from 0 to 1. Null: nothing to do.
    nvrhi::ITexture* unveil(Context::Cmd* cmd, nvrhi::ITexture* screen, float t);
    bool unveil(IDirect3DDevice7* device, float t);
    // The same drawn over the whole render target of `device`. False: not drawn.
    bool draw(IDirect3DDevice7* device, Page page, const Titolo::View& view);
    // After every frame, `seconds` after the one before: the pages live on by it. When none has been drawn for a while they give back their
    // video memory.
    void onFrame(double seconds);

    // For tests: the pages as they are `seconds` after their opening, and always the same sequence.
    void restart(double seconds);
    void measure(bool on);
    float milliseconds();
}
