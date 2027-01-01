#pragma once

// [Input] in SacredBild.ini (read by config.cpp).
namespace Config
{
    struct Input
    {
        int walk = 0;               // the hero walks: 0 after the mouse, as always; 1 on W A S D; 2 on the arrow keys. With the keys the buttons fight (controller/key_play.h)
        int ready = -1;             // the hero sees to an order at once, not at the game's next step (controller/ready.h); -1: in Sacra Ancaria
    };
    inline Input input;
}
