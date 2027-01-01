#pragma once
#include <cstdint>

namespace DDrawRhi::Luce { struct View; }

// [Render] Smoke, with the light: the towns' chimneys and the fires on the ground smoke, more when people cook or it is cold, and in the snow
// everyone who is alive has a breath to be seen. [Render] Dust: who runs throws up dust, snow or water. [Render] Leaves: a leaf falls from a tree in autumn now and then. Drawn by the light between the lit world and the interface (luce.hlsl's Fumo). Reads nothing of
// the game itself; render thread only. All places in the world's pixels.
namespace Smoke
{
    // A new frame.
    void begin();
    // Whether something of that drawing (mixed.pak) smokes: a chimney, the embers of a grill.
    bool burns(uint32_t number);
    // One of those: its top left corner and the row it stands on.
    void over(uint32_t number, double left, double top, double row);
    // Somebody's mouth as the model is drawn, the ground under it, where it looks (the ground's plane) and how long a foot is.
    struct Mouth
    {
        double x = 0.0, y = 0.0, row = 0.0;
        float dirX = 0.0f, dirY = 0.0f, size = 0.0f;
    };
    void breathes(uint32_t id, const Mouth& mouth);
    // Whether that kind of creature (Creature.pak) breathes: not the undead, the demons, what is made of fire or stone.
    bool alive(uint32_t type);

    // A foot that comes down in a run: where, in the ground's plane which way it goes, how long it is, how much it throws up (0..1) and of what.
    struct Kick
    {
        double x = 0.0, y = 0.0;
        float dirX = 0.0f, dirY = 0.0f, size = 0.0f, force = 0.0f;
        enum class Of { Dust, Snow, Water } of = Of::Dust;
    };
    void kicks(const Kick& kick);

    // A portal of ours (game/creatures.h), asked for anew for every frame: where it stands on the ground, how far it is open (0..1) and the flash of its opening and
    // closing. Not smoke, but drawn where that is; whatever [Render] Smoke says.
    struct Gate
    {
        double x = 0.0, row = 0.0;
        float open = 1.0f, flash = 0.0f, seed = 0.0f;
        float half = 62.0f;                             // half its width
    };
    void gate(const Gate& gate);

    // [Render] Leaves: whether that drawing is a tree that loses its leaves, one now and then.
    bool sheds(uint32_t number);
    // One of those: its top left corner, how large it is and the row it stands on.
    void tree(uint32_t number, double left, double top, double width, double height, double row);

    // The light's share of it: `view` with its hour, weather, lamps, corner and art known.
    void gather(DDrawRhi::Luce::View& view, float width, float height, double now);
}
