#pragma once

// [Debug] MenuTour: shows the start menu's other screens one after the other without anybody at the mouse, each for that many seconds, and
// takes a screenshot of each: a check of MenuPages in the real game. Every screen is opened through its window's `show` and left through its
// own Esc, as the game does; nothing is started, saved or connected, unless [Debug] TourClicks clicks on it.
namespace MenuTour
{
    // After the flip, on the thread that draws the menus.
    void onFrame();
}
