#pragma once
#include <cstdint>

struct IDirect3DDevice7;

// [Render] Trails, with the light: a weapon that is swung leaves a faint arc in the air for a seventh of a second, as the eye keeps it. Only a blow does: what counts is how
// fast the weapon turns, and who walks or runs with it turns it slowly. An enchanted one leaves its own color (WorldLight's blades).
namespace Trails
{
    void begin();       // another frame: each is drawn once in it
    // Where the edge of a weapon is now, from the hilt to the point, from where its bearer stands; `way`: the same edge as he sees it, who may turn himself. `who`: whose.
    void swing(uint64_t who, double seconds, const float (&hilt)[3], const float (&point)[3], const float (&way)[3], uint32_t color);
    // ... and what it has left behind, right after it is drawn: its matrices are set. `root`: where its bearer stands, in the models' space; `much`: how much of it, 0..1.
    void draw(IDirect3DDevice7* device, uint64_t who, double seconds, const float (&root)[3], float much);
}
