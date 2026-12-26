#pragma once

// [Render] RainSound: the rain Ancaria's light shows is heard. The game has a sound for it and plays it, but with a third of its drops for a volume a
// soft one is lost under the birds; and the rain a key asks for (render/weather.h) the game knows nothing of. The same sound once more, over and over,
// as loud as it rains, and in a heavy rain the rush of water under it: both the game's own, on two channels of its sound system. Heard only.
namespace RainSound
{
    // Every frame of the lit world: how hard it rains, 0..1.
    void now(float rain);
    // Every picture that is shown: where no lit world was for a moment (a load, the menus, the light turned off) it dies away.
    void onFrame();
}
