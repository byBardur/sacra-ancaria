#pragma once
#include <cstdint>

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

    // What the player has asked for (render/weather.h) goes before the calendar. Lies: none falls, and what is on the ground stays there: a fog doesn't
    // melt it.
    enum class Wish { Calendar, None, Snow, Blizzard, Lies };
    // The sky of this frame, `passed` seconds after the last one, at `minute` of the calendar (0: the midnight before a new game). `anew`: a game was
    // loaded, it is at once as if it had been so for long. `others`: how thick the game's own flakes fall here. Where any fall the snow on the ground
    // grows, and none of it melts before the last one is down.
    const Sky& now(Mode mode, double minute, float passed, bool anew, Wish wish, float others);
    // For test pictures: this sky, whatever the calendar says. Less than 0: the calendar's.
    void hold(float falls, float cover);

    // How much of the snow a place takes, 0..1 (the world's pixels at zoom 1): none in deserts, on volcanoes and in jungles.
    float takes(float x, float y);
    // How much of the ground there the game has painted as snow, 0..1.
    float painted(float x, float y);
    // How much it rains there, 0..1: nothing in the deserts, on the volcanoes and on the sea, where the game itself has no weather.
    float rains(float x, float y);
    // The first at the corners of the game's picture of one of the world's hundred by hundred sectors (MINIMAP, its column and its row: the map in the
    // corner is put together from them, like bricks), 0..255 each: top left, top right, bottom left, bottom right, from the lowest byte on.
    uint32_t takesPicture(int column, int row);
}
