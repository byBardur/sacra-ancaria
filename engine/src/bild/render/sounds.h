#pragma once
#include <cstdint>

// The game's own sound system (Sacred::cMSS), played from here: a sound of sound.pak on one of its 28 channels, as fast and as loud as we want
// it. The game has one volume for all its effects, and so do ours: theirs is a part of it. Render thread only.
namespace Sounds
{
    struct Playing
    {
        uint32_t sound = 0;             // its slot in sound.pak
        int16_t channel = -1;           // none: the sound is off, no channel is free, there is no such sound
        float rate = 0.0f;              // samples a second, as it was recorded
    };

    // `speed`: 1 as it was recorded, less is slower and deeper; `volume`: 0..1 of the effects'; `pan`: 0 left, 1 right; `loop`: again and again, until `end`.
    Playing play(uint32_t sound, float speed, float volume, float pan = 0.5f, bool loop = false);
    bool on(const Playing& playing);    // it is still to be heard, and its channel hasn't gone to another sound
    void change(const Playing& playing, float speed, float volume, float pan = 0.5f);
    void end(Playing& playing);
}
