#pragma once
#include <cstdint>

namespace Sacred
{
    struct dxDriver7;
}

// Runs the game at an arbitrary resolution instead of its hard-coded 1024x768.
namespace Resolution
{
    // Picks the target size and patches the game; hooks are queued in the caller's Patch transaction.
    void install();

    int width();
    int height();
    bool active();      // false when running at the native 1024x768, unpatched

    // How often the game has read a savegame, or begun anew. Whoever keeps something of the world forgets it once this is another number: the world is another one
    // then, whatever the hero and the variables in it look like.
    uint32_t loads();

    // What lies between these is drawn of the world's models, in their units along the camera's view; it stands kCamera of them from the middle of the screen.
    constexpr float kCamera = 1341.6408f;
    float nearest();
    float farthest();

    // Re-reads g_unzoomedProjection for the camera conversion fix (call once per frame on the render thread).
    void refresh();

    // Call in dxDriver7::flip before the original: shows the loading screen, drawn into a 1024x768 surface on this
    // thread, scaled to the menus' canvas.
    void beforeFlip(Sacred::dxDriver7* dxDriver);

    // Offset that centers a 1024x768 layout on the screen.
    int centerX();
    int centerY();
}
