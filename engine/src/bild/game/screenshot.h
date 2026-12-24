#pragma once

// Screenshots (Print Screen). The game saves the top-left 1024x768 of the back buffer as Capture\shotNNNN.tga and
// converts that to a JPEG, both with a 1024x768 layout; at other resolutions the pictures come out sheared.
// SacredBild saves the whole screen instead, as PNG or JPEG ([Screenshot] Format), encoded on a worker thread.
namespace Screenshot
{
    // Hooks the game's capture function; call inside a Patch transaction.
    void install();

    // For tests: the middle (1280 x 720) of the next `frames` frames, as fast as they come, one after the other in Capture\NAME.raw (BGRA),
    // and in NAME.txt where each looks: X Y (the middle, the world's pixels) ZOOM SECONDS, as tools/esplora's --serie reads it, then
    // WorldLight::stroll. Without `pictures` only that, and the frames keep their pace.
    void series(const char* name, int frames, bool pictures = true);
    int seriesLeft();
    // Before each flip.
    void beforeFlip();
}
