#pragma once

#include <windows.h>

// The game's main window: over the whole screen with the monitor at the game's resolution, over the whole screen with the monitor as it is,
// a window, or a window of any size ([Display] Fullscreen, Borderless, Resizable). The game's frame keeps its resolution in all of them and
// is scaled to the window (WindowFit), so one goes over into another while the game runs: from the options page or with Alt+Enter.
namespace WindowMode
{
    enum class Kind
    {
        Full,           // Alt+Tab puts the game away, and the monitor's own resolution comes back
        Borderless,     // the others open over it
        Window,
        Resizable,
        count,
    };

    // What the settings say.
    Kind kind();
    // Saying it anew: in SacredBild.ini, and for the open window as soon as its thread gets to it, or `later` (ms).
    void want(Kind kind, unsigned later = 0);
    // The settings mean a window with a frame, before there is one.
    bool wantsFrame();

    // The main window's making (resolution.cpp's hooks of the game's calls): its style, then itself, and where it goes instead of `rect`.
    DWORD style(DWORD original);
    void created(HWND window);
    // False: where the game says. `flags`: SetWindowPos'.
    bool place(HWND window, RECT& rect, UINT& flags);

    // The window has a frame, with the desktop around it.
    bool framed();
    // The cursor is over the picture (always, where the window has no frame).
    bool cursorInside();

    // Its messages, on its thread, before the game gets them. True: handled, with `result`.
    bool message(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result);
}
