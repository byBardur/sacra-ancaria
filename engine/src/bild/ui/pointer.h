#pragma once

namespace Sacred
{
    struct cMouse;
}

// [UI] HardwareCursor: the game's pointer (its MOUSE_* pictures) shown by Windows instead of being drawn with the frame, where Ancaria's packs
// have the picture. It then follows the mouse at the screen's rate and without the frames that lie between the mouse being read and the picture
// being shown, whatever the game's frame rate is. The game still says which picture and where its point is; it draws the pointer itself while
// an item hangs from it, while the controller drives, and for a picture the packs do not have. So it does where Windows turns out not to show
// one: a touch screen or a pen was used last, another program keeps it hidden.
namespace Pointer
{
    // The game draws the pointer now, at the mouse (any of its threads). True: Windows shows it, there is nothing to draw.
    bool show(const Sacred::cMouse& mouse);
    // Windows shows it now.
    bool shown();
    // Where Windows shows none a page of the overlay, which covers the game's own, gets one too (between ImGui's NewFrame and Render). False: there
    // is no picture of it.
    bool drawOver();
    // Before each flip. Without a pointer since the one before (a film, a loading screen) Windows shows none.
    void endFrame();
    // WM_SETCURSOR over the window's client area, on its thread. True: done.
    bool setCursor();
}
