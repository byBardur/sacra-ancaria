#pragma once
#include <cstdint>

// The weather by a key ([Render] LuceKey with Shift): round from what the game has to snow, rain, a thunderstorm, a blizzard, fog, a clear sky, and
// back. Each is there within seconds, and goes as softly. Seen and heard only (render/world_light.h): the game's own weather goes on underneath, and
// nothing of its state is written. What was asked for holds until the next press, through loaded games too; the game starts with its own.
namespace Weather
{
    enum Kind : int { Natural, Snow, Rain, Thunder, Blizzard, Fog, Clear, kinds };

    // What there is of each, 0..1, as in ddrawrhi/luce.h's View; `wind`: how far a drop goes to the right for every pixel it falls.
    struct Sky
    {
        float rain = 0.0f, fog = 0.0f, snow = 0.0f, wind = 0.0f;
    };
    // Where the player is: how much snow the land takes, how much of its ground the game has painted as snow, how much it rains there (render/snowfall.h); or
    // under the ground.
    struct Place
    {
        float takes = 1.0f, painted = 0.0f, rains = 1.0f;
        bool dungeon = false;
    };

    // The next one on the round, and a line on the screen that says which (ui/note.h). Without [Render] Storms there is no thunderstorm on it.
    // `lit`: the new light is on; without it nothing of this is to be seen, and the line says so. `language`: Language::ofOurs.
    void next(bool lit, int language);
    Kind asked();
    // For test pictures: this one, without a word.
    void ask(Kind kind);

    // [Render] Weather: rains and fogs that last. The game has a table of the weather for every sector of its map (64 tiles), and each time the hero walks into the
    // next one whatever comes down is called off: a rain is over after the seconds it takes to cross a sector, and for the ten minutes it was to last there is no
    // other. And only one in four of the sectors with any weather knows rain, in strips one sector wide. Here they come over all of those lands at once and go on
    // for five to eight minutes wherever he walks: two in an hour of play, one in four of them a thunderstorm, and now and then a fog. The calendar says when, so
    // that a savegame finds its weather again. Up north all of it is snow. `day` counts from the first of a new game, `minutes` from its midnight.
    Sky at(int day, float minutes);

    // The sky of this frame, `passed` seconds after the last one, at `minute` of the calendar (0: the midnight before a new game), where the game has `game`.
    // `anew`: a game was loaded, everything is there at once. `ours`: Ancaria's calendar; else the game's own weather as it is.
    Sky now(const Sky& game, const Place& place, double minute, float passed, bool anew, bool ours);
}
