#pragma once

namespace nvrhi
{
    class ITexture;
}

// Screenshots (Print Screen). The game saves the top-left 1024x768 of the back buffer as Capture\shotNNNN.tga and
// converts that to a JPEG, both with a 1024x768 layout; at other resolutions the pictures come out sheared.
// SacredBild saves the whole screen instead, as PNG or JPEG ([Screenshot] Format), encoded on a worker thread.
namespace Screenshot
{
    // Hooks the game's capture function; call inside a Patch transaction.
    void install();

    // For tests: W x H of the next `frames` frames, as near around (x, y) as they lie in the picture (0..1; the middle), as fast as they come, one after the other in Capture\NAME.raw (BGRA),
    // and in NAME.txt where each looks: X Y (the middle, the world's pixels) ZOOM SECONDS, as tools/esplora's --serie reads it, then
    // WorldLight::stroll. Without `pictures` only that, and the frames keep their pace.
    void series(const char* name, int frames, bool pictures = true, double x = 0.5, double y = 0.5, int w = 1280, int h = 720);
    int seriesLeft();
    // Before each flip.
    void beforeFlip();

    // For tests ([Debug] Guide): what is written over the finished frame (ui/letters.h, prompts) is in none of those pictures. The frame with it, as
    // Capture\\overNNNN beside the last one; null: there is nothing over it. The presenting thread's, DDrawRhi::Context lock held.
    void over(nvrhi::ITexture* frame);
}
