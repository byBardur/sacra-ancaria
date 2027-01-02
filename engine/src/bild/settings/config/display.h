#pragma once

#include <string>

// [Display] in SacredBild.ini (read by config.cpp).
namespace Config
{
    struct Display
    {
        // Render resolution; 0 = that of the monitor the game goes to. 1024x768 runs the game unpatched.
        int width = 0;
        int height = 0;
        // That monitor: "auto" the fastest one that is on, "primary", or its name as Windows shows it (display/monitor.h).
        std::wstring monitor = L"auto";
        // Main window frame ([Display] Borderless): Auto = a frame (caption, system menu) when the window is smaller
        // than the screen, Never (Borderless=1) = the game's frameless popup, Always (Borderless=0). The client area is
        // the render resolution either way.
        enum class Frame
        {
            Auto,
            Never,
            Always,
        };
        Frame frame = Frame::Auto;
        // [Display] Fullscreen: the window covers the whole screen at any resolution, the game keeps its own. Fit = the
        // picture is scaled to the screen at its proportions (black bars), Stretch = it fills the screen. Exclusive (3) =
        // the monitor itself goes over to the game's resolution while the game is in front, and the game makes way when
        // it isn't (display/window_mode.h); a resolution the monitor doesn't have is scaled as with Fit. Not in
        // automation runs.
        enum class Fullscreen
        {
            Off,
            Fit,
            Stretch,
            Exclusive,
        };
        Fullscreen fullscreen = Fullscreen::Off;
        // Automation runs (-gear-auto): a framed window of the size above, placed at the work area's bottom-right
        // corner unless -gear-window=WxH+X+Y gave a position (client area's top-left, in screen pixels).
        bool automationWindow = false;
        bool hasPosition = false;
        int x = 0;
        int y = 0;
        // A framed window can be resized and maximized; the game keeps its resolution and the frame is scaled to the
        // window (aspect ratio kept, black bars). Not in automation runs.
        bool resizable = true;
        bool clipCursor = true;       // mouse confined to the game window while it is in the foreground
        // The game's own in-game frame limit (it uses 60); 0 = off. -1 = as the monitor goes: every refresh up to 165 Hz, above that the
        // largest part of them (360 Hz: 120).
        int fpsLimit = 60;
        int fpsLimitMenu = 30;        // the same for the main menu and the films (no game running)
        int fpsLimitInactive = 20;    // frame limit (menus and game) while none of the game's windows is in the foreground; 0 = off
        bool pauseInactive = true;    // over the whole screen a single player's world stands still behind another program (display/focus.cpp)
        // Direct3D 9 backend: wait for the display's refresh when presenting, and how many frames the CPU may
        // queue ahead of the GPU (1 = lowest input latency).
        bool vsync = true;
        int maxFrameLatency = 1;
        // On a monitor that Windows drives in HDR what shines goes beyond white (ddrawrhi/hdr.h; Direct3D 12 only). How bright white and the
        // brightest are, in nits; 0: as Windows and the monitor say.
        bool hdr = true;
        int hdrWhite = 0;
        int hdrPeak = 0;
        int hdrPop = 0;         // how far the world is pushed beyond what it is, 0 to 100
    };
    inline Display display;
}
