#pragma once
#include <cstdint>
#include <string_view>

// What an art leaves in the world for as long as it lasts: a ring of fire, a wall of light, the flames about whoever called them (docs/RE_NOTES.md,
// "What an art leaves in the world").
namespace LastingArts
{
    // The particle system counts for itself, and the object goes when it is through. Where its seconds are is another matter for each class: out of the
    // code of these classes, which start the count with what the record says for the level.
    struct Clock
    {
        enum class Kind : uint8_t
        {
            Up,         // `now` goes up to `end`
            Down,       // `end` itself goes down to 0
            Share       // `now` goes from 1 to 0, and all of it are `end` seconds
        };
        std::string_view of;
        uint16_t now, end;
        Kind kind = Kind::Up;
        uint16_t art = 0;   // where the object has no record: whose it is

        float left(float itsNow, float itsEnd) const { return kind == Kind::Share ? itsEnd * itsNow : kind == Kind::Down ? itsEnd : itsEnd - itsNow; }
    };

    // By the name of the system's class ("cParticleSystem_fireskin"); nullptr: it is over in a moment, or it never is.
    const Clock* clockOf(std::string_view name);

    // The game of 2004 writes all of them into a savegame and reads them again, but throws them away with their first step: each looks for its particle
    // system under the number it had, and the new one has another. What the art does to the hero goes on, and nobody sees it any more. With this they
    // burn on for as long as they had left. The savegame keeps its form: the few numbers stand where the game writes zeros and never looks.
    void install();     // a Patch transaction of its own
}
