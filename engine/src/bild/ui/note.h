#pragma once

namespace nvrhi
{
    class ITexture;
}

// A line over the picture for some two seconds: what a key has just done, where nothing else says it. Small, in the game's own letters with a soft
// shadow, and it takes neither the mouse nor the keyboard (Overlay::open does). Only with [DDraw] Backend=nvrhi.
namespace Note
{
    // UTF-8, any thread. `aside`: a second line in smaller letters. The next one takes the place of the last.
    void show(const char* text, const char* aside = "");
    bool pending();
    // The overlay, into the frame about to be shown (DDrawRhi::Context lock held).
    void drawRhi(nvrhi::ITexture* target);
    // For test pictures: as it is so many seconds after it came; less than 0: as the clock has it.
    void hold(double age);
}
