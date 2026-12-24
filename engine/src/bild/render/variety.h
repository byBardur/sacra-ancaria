#pragma once
#include <cstdint>

// [Render] Variety, with the light: no two beasts of a pack are quite the same. The game draws every wolf, every goblin and every skeleton
// with one size and one skin; here each has its own size and shade, always the same for the same creature, and now and then one leads the
// others, bigger and darker. People differ much less, heroes, mounts, riders, dragons and the princes of the demons not at all.
// Only the picture: what the game knows of a creature, its life, its blows and where it stands, stays what it was.
namespace Variety
{
    struct Look
    {
        float scale = 1.0f;             // about the spot it stands on
        float red = 1.0f, green = 1.0f, blue = 1.0f;
        float powder = 0.0f;            // how much of the falling snow stays on it, 0..1: none on what is hot or made of air
    };
    // The creature `id` of the kind `type` (Creature.pak).
    Look of(uint32_t type, uint32_t id);
}
