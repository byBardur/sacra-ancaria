#pragma once
#include <cstdint>
#include <vector>

namespace DDrawRhi::Luce { struct View; struct Puff; }

// [Render] Sunbeams, with the light: when a house opens for the hero, the sun (at night the moon) comes in through the windows painted on the back wall of
// its room, lies on the floor in their shape and shows the dust that floats in it. The light always stands at the left (ddrawrhi/ore.h), so that is the
// back wall on the left; where its windows are is known from the map (motore/luce/finestre_dentro.py, fasci.py). Drawn with the smoke (luce.hlsl's
// fascio), nothing at all while no house is open; render thread only. All places in the world's pixels.
namespace Sunbeams
{
    // A piece of an open house's room is drawn: which drawing (mixed.pak), its static's place.
    void room(uint32_t number, int32_t x, int32_t y);
    // Adds this frame's to `puffs`: `width` and `height` are the picture's, target pixels.
    void gather(const DDrawRhi::Luce::View& view, float width, float height, double now, std::vector<DDrawRhi::Luce::Puff>& puffs);
}
