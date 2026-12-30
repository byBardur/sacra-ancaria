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
    // Where the player is: how much snow the land takes, how much of its ground the game has painted as snow (render/snowfall.h); or under the ground.
    struct Place
    {
        float takes = 1.0f, painted = 0.0f;
        bool dungeon = false;
    };

    // The next one on the round, and a line on the screen that says which (ui/note.h). Without [Render] Storms there is no thunderstorm on it.
    // `lit`: the new light is on; without it nothing of this is to be seen, and the line says so. `language`: Language::ofOurs.
    void next(bool lit, int language);
    Kind asked();
    // For test pictures: this one, without a word.
    void ask(Kind kind);

    // With [Render] Storms, in Sacra Ancaria: the game's own weather comes round sooner. Between two rains, fogs or snowfalls the game waits as long as the table of
    // the land says; of that wait three fifths are left. How long one lasts and how hard it comes down stay the game's. `state`: its WorldState; once a frame.
    void install();
    void hasten(const uint8_t* state);

    // The sky of this frame, `passed` seconds after the last one, where the game has `game`. `anew`: a game was loaded, everything is there at once.
    Sky now(const Sky& game, const Place& place, float passed, bool anew);
}
