#pragma once

// [Render] Snow: snowfalls of Ancaria's light where the game has none (its weather snows in 46 of the world's sectors, all of the far
// north). Now and then one comes over all the lands but the hot ones, stays for a night and melts: the game's calendar says when,
// so that a saved game finds its weather again. Drawn only (render/world_light.h): nothing of the game's state is written.
namespace Snowfall
{
    enum Mode { Never = 0, NowAndThen = 1, Always = 2 };

    struct Sky
    {
        float falls = 0.0f;     // how thick it snows, 0..1
        float cover = 0.0f;     // how much of it lies, 0..1
    };

    // What the calendar has for that minute; `day` counts the days since the first one of a new game.
    Sky at(Mode mode, int day, float minutes);

    // The sky of this frame, `passed` seconds after the last one (less than 0 or many: a game was loaded, it jumps there). `flip`:
    // the player asked for snow, or for it to stop (Config::render.luceKey with Shift): that holds until asked again.
    const Sky& now(Mode mode, int day, float minutes, float passed, bool flip);
    // For test pictures: this sky, whatever the calendar says. Less than 0: the calendar's.
    void hold(float falls, float cover);

    // How much of the snow a place takes, 0..1 (the world's pixels at zoom 1): none in deserts, on volcanoes and in jungles.
    float takes(float x, float y);
    // How much of the ground there the game has painted as snow, 0..1.
    float painted(float x, float y);
}
