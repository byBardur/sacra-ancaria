#pragma once

// [Debug] Silent=1: a run without a sound, for tests at night. Nothing of Windows' or the game's own settings changes: what goes through the
// game's sound library (Miles, mss32.dll) plays at volume 0, and the films are muted (film.cpp, movie.cpp ask on()).
namespace Silence
{
    // Within a Patch transaction.
    void install();
    bool on();
}
