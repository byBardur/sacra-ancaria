#pragma once
#include <windows.h>

// The game's frame in a window of another size. The game keeps its resolution; whoever presents the frame (ddrawrhi/context.cpp) scales
// it into picture(), the largest rectangle of the client area with the frame's proportions, with black around it. This module
//   - says where that is,
//   - converts the cursor: the game reads and sets it in the screen pixels of a client area that is the size of its
//     frame, so its GetCursorPos / SetCursorPos (screen) and cursor positions (client) go through the scale, and
//   - keeps a window that is pulled at its edges in the frame's proportions, without black.
// The window's own coordinates stay the real ones for everything else.
namespace WindowFit
{
    // Hooks the game's GetCursorPos (SetCursorPos is Focus's, which calls gameToScreen).
    void install();

    // The main window (WindowMode): resizable, or of a size of its own (over the screen, a window of one size).
    void windowCreated(HWND window, bool fixedSize = false);

    // Where a frame of `width` x `height` goes in a client area. For any thread.
    RECT picture(int clientWidth, int clientHeight, int width, int height);

    // Where it is on the desktop now. False: there is no window, or it is minimized.
    bool onScreen(RECT& rect);

    // True while the picture is not the frame as it is: positions need converting.
    bool scaled();

    // How much larger the frame is shown than it is.
    float scale();

    // Cursor positions between the window's client coordinates and the game's (the frame's pixels).
    POINT clientToGame(POINT client);

    // The same in screen coordinates, as the game's GetCursorPos / SetCursorPos use them: unchanged while the
    // window is not scaled.
    POINT screenToGame(POINT screen);
    POINT gameToScreen(POINT game);

    // Window messages of the main window this needs (pulled at an edge, minimum size, background).
    // True if handled; `result` is the window procedure's result.
    bool message(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result);
}
