#pragma once
#include <cstdint>

namespace DDrawRhi::Luce { struct View; }
namespace Smoke { struct Mouth; }

// [Render] Footprints: whoever walks through the snow of Ancaria's light, or the sand of its deserts, leaves a trail that new snow or the wind fills again. Every creature of the
// game stands on the same bones (3D Studio's biped: "Bip01 L Foot", "Bip01 L Toe0"; what goes on four legs walks on its "Hand" and
// "Finger0" too), so a print lies where the foot really comes down, as long and as wide as that foot, and who rides leaves none. Reads the
// models' bones while they are drawn, nothing else of the game; render thread only.
namespace Footprints
{
    // WorldLight, before the first model of a frame: whether there is snow for it, whether breath shows, whether feet throw something up and
    // how wet the ground is, the seconds gone, and how fast the prints fill (1 / s). `anew`: another game was loaded, its snow is untrodden.
    // `sand`: under the sky, where a foot leaves its print in the desert too.
    void frame(bool snow, bool cold, bool dust, bool sand, float wet, float passed, float fills, bool anew);

    // Where the model that comes next is drawn: a point of the models' space to the world's pixels.
    struct Place
    {
        // x' = x * across + left, y' = y * down - z * up + top (the ground's plane lies flat, z stands up)
        double left = 0.0, top = 0.0;
        float across = 0.0f, down = 0.0f, up = 0.0f;
        float ground = 0.0f;            // the models' height of the ground there
        double x = 0.0, y = 0.0;        // where the game says the object is, the world's pixels
        bool roofed = false;            // in a house (WorldLight::underRoof): nothing there to tread into, nothing to throw up
        float sand = 0.0f;              // how soft the sand is there (WorldLight::sandy)
    };
    // Around the draw of an object's model; `type`: what it is (Creature.pak), for the mounts of ours whose bones mean something else.
    void begin(uint32_t id, uint32_t type);
    void posed(const void* skeleton);   // GpuSkin's deform hook: its bones as they are drawn (the first with feet counts)
    // ... or a body of ours, on two legs (crowd.h): its left foot and the tip of it, its right one, its head, in the models' space.
    void posed(const float (&marks)[5][3]);
    bool found();                       // ... it has feet: end() is to be called
    // `takes`: how much of its snow lies there; `painted`: how white the game has painted the ground.
    void end(const Place& place, float takes, float painted);
    // ... before that: where it breathes. False: it lies there, or shows no head.
    bool mouth(const Place& place, Smoke::Mouth& out);

    // For test pictures: one print, in the world's pixels; the direction in the ground's plane.
    void add(float x, float y, float dirX, float dirY, float halfLength, float halfWidth, float deep, float round);

    // The prints in sight, for the light: `view` with its corner and art known.
    void gather(DDrawRhi::Luce::View& view, float width, float height);
}
