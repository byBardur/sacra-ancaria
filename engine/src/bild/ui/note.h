#pragma once

namespace nvrhi
{
    class ITexture;
}

// A line over the picture for some two seconds: what a key has just done, where nothing else says it. Small, in the game's own letters with a soft
// shadow, and it takes neither the mouse nor the keyboard (Overlay::open does). Only with [DDraw] Backend=nvrhi.
namespace Note
{
    constexpr float kTop = 0.125f, kBelowTheGames = 0.264f;     // of the picture's height: below what stands at the top; below the game's own large line
    // UTF-8, any thread. `aside`: a second line in smaller letters; `stays`: seconds; `high`: where it begins. The next one takes the place of the last.
    void show(const char* text, const char* aside = "", float stays = 2.1f, float high = kTop);
    bool pending();
    // The overlay, into the frame about to be shown (DDrawRhi::Context lock held).
    void drawRhi(nvrhi::ITexture* target);
    // Black over the whole picture, 0..1, below the line of text: for the moment in which the world changes (game/doors.h). Any thread.
    void veil(float dark);
    // For test pictures: as it is so many seconds after it came; less than 0: as the clock has it.
    void hold(double age);
}
