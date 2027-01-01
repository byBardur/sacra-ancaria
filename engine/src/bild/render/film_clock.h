// The time while the guide makes a film (ddrawrhi/recorder.h): it goes on by the same for every frame, however long the game took for that one. What walks, and the view
// that goes along with it, move by the time the last frame took: one that came 7 ms late, and there is one whenever something is written to the disk, was seen in the film
// as a longer step. Where no film is made this is the real time, less what the films before it kept.
#pragma once
#include <cstdint>

namespace FilmClock
{
    void begin(double rate);            // with the first frame of a film of so many a second
    void frame();                       // after each frame the game has shown
    void end();
    int64_t counter(int64_t now);       // the performance counter, `now`, as whatever moves has to read it
}
