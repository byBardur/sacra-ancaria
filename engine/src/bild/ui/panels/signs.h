#pragma once
#include "ui/panels/brush.h"

#include <cstdint>

namespace nvrhi
{
    class ITexture;
}

// The signs of our maps, in the metal the game's own are of: on its two maps whoever sells, forges, teaches or keeps horses has the picture of the pointer that shows over
// him, and the small map at the top right has the same four. What the game has no sign for is made like them: a mount left somewhere, a boss that is back, the arena, the
// merchant with the wagon, the orcs (agenti\minimappa\segni_bronzo.py, ancaria\segni.anc).
namespace Panels::Signs
{
    enum class Of : uint8_t         // in the order of segni_bronzo.py
    {
        Smith, Merchant, Master, Groom, Mount, Boss, Arena, Caravan, Orcs,
        Mug, Broom, Jug, Bread, Fish, Axe, Crook, Anvil, Ball, Lantern, Fire, Hourglass, Stool, Candle, Basket        // what the people of the towns are at (Crowd::named), where the game has none for it
    };
    // DDrawRhi::Context lock held, both. The first call starts to read the pictures: false until they are there.
    bool ready();
    // Around x, y; grey, as the game's own are for who has nothing at the moment, if it isn't `awake`.
    void draw(Of of, bool awake, float x, float y, float half, Color tint = Ink::None);
    // The sheet and where on it that one is, if it is ready(); for whoever draws it in some other way.
    nvrhi::ITexture* sheet(Of of, bool awake, float (&uv)[4]);
}
