#pragma once
#include <cstdint>

// [Render] Storms: in some of the heaviest rains, every half a minute or so, lightning behind the clouds lights the land for a moment, with
// shadows of its own (ddrawrhi/luce.h's View::flash), and its thunder follows. The game was made for them: its weather tables know a rain
// with "thunder", and five thunders lie in its sound.pak (SOUND_FX_THUNDER01 to 05), but nothing in it ever reads the one or plays the
// others. Seen and heard only: nothing of the game's state is written.
namespace Storm
{
    struct Flash
    {
        float bright = 0.0f;                    // 0..1
        float azimuth = 0.0f, slope = 0.7f;     // where its light comes from, as the sun's (ddrawrhi/ore.h's azimut, pendenza)
    };

    // This frame's, `passed` seconds after the last one (less than 0 or many: a game was loaded), in a rain of `rain`, 0..1. `asked`: the player wants
    // a storm (render/weather.h): the first one strikes within seconds, close by, and they come more often.
    Flash now(float rain, float passed, bool asked);
    // How bright it is `age` seconds after it struck: two or three pulses in half a second, never more, then a glow that dies away.
    float pulse(float age, uint32_t seed);
    // For test pictures: every frame shows one that struck so long ago. `age` less than 0: none.
    void hold(float age, float azimuth, float slope);
}
