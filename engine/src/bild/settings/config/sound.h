#pragma once

// [Sound] in SacredBild.ini (read by config.cpp).
namespace Config
{
    struct Sound
    {
        // Caves and cellars ring, a room gives back a little (sound/echo.h).
        bool echo = true;
        // Where a sound comes from is heard, with DSOAL and OpenAL Soft in ancaria\suono (sound/space.h). 0: left and right only, as the game does;
        // 1: for speakers; 2: for headphones. From the next start on.
        int space = 0;
    };
    inline Sound sound;
}
