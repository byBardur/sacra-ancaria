#pragma once

namespace Sacred { struct dxDriver7; }

// Ancaria's pictures (ddrawrhi/pagine.h) behind the game's other menu screens: the choice of the hero with the saved heroes, the
// savegames, the options and the network screens; the savegames and the options in the world too, where the game shows them alone on the
// screen. The game's own picture is twelve tiles of 256x256, children of the window: those are not drawn, everything else of the window
// is, where it was. And the stone seal the game shows while it loads and saves, whose runes light up as the loading goes on.
namespace MenuPages
{
    // After TitlePage::install.
    void install();
    // One of the pages was drawn in this frame.
    bool drawn();
    void onFrame();
    // The game's picture for the loading screens to come: a file's path.
    void loadingPicture(const char* path);
    // The game draws its loading screen, `percent` done: the seal instead, with a flip as the game's own. False: not done.
    bool loading(Sacred::dxDriver7* driver, float percent);
    // Before every flip: the first pictures after the loading come out of the last one of it.
    void beforeFlip(Sacred::dxDriver7* driver);
}
