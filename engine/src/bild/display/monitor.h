// The monitor the game goes to and the size of its picture ([Display] Monitor; Width = Height = 0): see monitor.cpp.
#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace Monitor
{
    struct Info
    {
        std::wstring device;        // \\.\DISPLAY1
        std::wstring name;          // as Windows shows it, "AW2725DF"
        RECT area = {};             // on the desktop
        int width = 0, height = 0;  // its mode, in pixels
        int hz = 0;
        bool primary = false;
    };

    std::vector<Info> list();

    // "auto": the fastest, among equals the largest, then the primary one. "primary" ("principale"). Else a device or a part of a name.
    // The index in `monitors`; the primary's when none is like that, -1 for an empty list.
    int pick(const std::vector<Info>& monitors, const std::wstring& wanted);

    // What the setting says now, and saying it anew (from the next start on).
    std::wstring wanted();
    void want(const std::wstring& monitor);

    // The one of this run: picked at the first call, from then on the one the window is on (follow). For any thread.
    const Info& chosen();
    // The window was moved to another one, or the desktop changed. For the window's thread.
    void follow(HWND window);
    // Where it is on the desktop at this moment, whatever its resolution (Info::area is its own resolution's).
    RECT area();

    // The resolutions the options page offers for a game on it, the largest first: over the whole screen those it can show itself, in a
    // window with a frame (`framed`) the usual ones that fit beside the taskbar.
    std::vector<SIZE> sizes(const Info& monitor, bool framed);
    // [Display] Width = Height = 0: its own; in a window the largest usual one of its shape that fits.
    SIZE automatic(const Info& monitor, bool framed);

    // [Display] Fullscreen=3: that monitor goes over to this resolution, at its fastest, until restore() (Windows does it too when the
    // game ends, however it ends). False: it has none like that. For the window's thread.
    bool change(int width, int height);
    bool restore();     // true: it was changed
}
