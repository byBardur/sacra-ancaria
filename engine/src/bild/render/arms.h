#pragma once
#include <cstdint>

struct IDirect3DDevice7;
namespace Sacred
{
    struct cObject;
}

// What the characters hold in their hands, with the light and [Render] FigureLight. [Render] Blades: a weapon that hurts by fire, magic or poison more than a little
// shines along its metal in that color, one of a kind in gold (ff.hlsl, bladeShines). [Render] Trails: who strikes with a blade, an axe, a mace or a spear leaves an
// arc in the air (trails.h). Only the picture.
// The game draws a weapon as an object of its own, hung on the hand of whoever holds it: its pieces pass between drawn(object) and drawn(nullptr).
namespace Arms
{
    enum Shine : int { Plain, Fire, Magic, Poison, Storm, Gold, Mint };     // ff.hlsl's kBlades, from 1 on
    uint32_t color(int shine);      // what it leaves in the air

    void install();
    void begin();                                   // another frame of the world
    int drawn(const Sacred::cObject* object);       // what it shines with (Shine)
    bool waits();
    // A mesh of it has the bones of this frame: its skeleton, its points at rest, of each the first of `each` bindings, and the bindings (12 floats each, GrannyMesh).
    void posed(const void* skeleton, const void* mesh, const float* positions, uint32_t vertices, const uint8_t* bindings, uint32_t each, const float* palette);
    void piece(IDirect3DDevice7* device);           // ... and it has been drawn, lit
}
