#pragma once
#include <string>

namespace nvrhi
{
    class ITexture;
}

// At the top of the picture, in the middle, while the orcs are in a town (game/invasions.h) or the hero fights in the arena (game/arena.h): where, how many have
// fallen and how many must, and the time that is left. It takes neither the mouse nor the keyboard. Only with [UI] Panels.
namespace Panels::EventBar
{
    struct Shown
    {
        std::wstring title;
        int done = 0, goal = 1, seconds = 0;
        int full = 0;                           // of a thousand: how far the bar has come on its way there
        int glow = 0;                           // of a hundred: one more has just fallen
        float scale = 1.0f, wide = 2560.0f;     // pixels to a line of the 1440, and how many such lines the screen is wide
        float x = 0.0f, y = 0.0f;               // where the lines begin, in pixels (arrange.h)
        bool operator==(const Shown&) const = default;
    };
    // DDrawRhi::Context lock held. For tools\esplora, too.
    void draw(const Shown& what, nvrhi::ITexture* target);
    void frame();                               // the game's, on the thread that draws, once the small map is there
}
