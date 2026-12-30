#pragma once
#include <string>

// The game's UI keeps running in its native 1024x768 space: it is drawn into a centered (optionally scaled)
// canvas and the cursor is mapped into that space. World code keeps physical screen coordinates.
// The canvas has an in-game placement ([UI] Scale) and one for the menus, full-screen windows in game and the
// loading screen ([UI] ScaleMode=InGame: as large as fits; Full: the in-game one). The UI manager's state picks it;
// a UI scope keeps the one it started with.
//
// Frames place a 1024x768 layout elsewhere on the screen: windows anchored to a screen edge (UiAnchor) draw, read
// the cursor and receive mouse events in a frame shifted against the canvas, so the game's own layout of each
// window, hard-coded coordinates included, stays intact. The canvas is the frame at offset 0.
namespace UiCanvas
{
    // Hooks the cursor and the world's mouse reads; call inside a Patch transaction after Resolution::install.
    void install();
    bool enabled();
    // [UI] Scale is another one now: from the next picture on everything has that size.
    void resize();
    // The UI manager is in game (not in the menus or leaving them).
    bool inGame();

    // Sacred Gear's cursor filter (export SacredBild_UiSetCursorFilter) says whether mod UI lies under the cursor.
    // While it does, the UI's own cursor reads see the cursor far off the screen (no hover or tooltip of a window
    // under a mod's panel) and the world picks nothing there. Asked once per UI frame (cUI_Manager::render).
    void updateCursorFilter();

    // Physical pixels of one of the canvas in game, whatever is shown now: the pointer's size is the same everywhere.
    float gameScale();

    // Canvas placement in physical pixels (in game or menus, see above).
    float left();
    float top();
    float right();
    float bottom();

    // Cursor in canvas coordinates (what cMouse holds) and back.
    int toVirtualX(int physical);
    int toVirtualY(int physical);
    int toPhysicalX(int virt);
    int toPhysicalY(int virt);
    // The cursor on the screen (physical pixels), as last read for the game: finer than the canvas' whole units.
    void cursor(float& x, float& y);
    // The cursor as the game's windows read it in the calling thread's frame.
    void frameCursor(int& x, int& y);

    // A frame: offset against the canvas in virtual units; confined frames clip their draws to their 1024x768
    // rect (windows the game hid by moving them off its screen stay hidden).
    struct Frame
    {
        float x = 0.0f;
        float y = 0.0f;
        bool confine = true;
        float scale = 1.0f;     // of its layout, against the canvas'

        bool operator==(const Frame&) const = default;
    };

    // Frame that puts the 1024x768 layout at x, y (0..1) of the room the screen leaves around it: 0 against the
    // left/top edge, 0.5 centered, 1 against the right/bottom edge.
    Frame placed(float x, float y);

    // The calling thread's frame and where it lies on the screen (physical pixels). `clip` is the frame's rect if it
    // is confined, else the screen.
    Frame frame();
    struct Bounds
    {
        float left, top, right, bottom;
    };
    struct Placement
    {
        float scale, originX, originY;
        float clipLeft, clipTop, clipRight, clipBottom;
    };
    Placement placement();
    // While one lives, the calling thread's confined frames draw within `region` too (physical pixels).
    class RegionScope
    {
    public:
        explicit RegionScope(const Bounds& region);
        ~RegionScope();
        RegionScope(const RegionScope&) = delete;
        RegionScope& operator=(const RegionScope&) = delete;
    };
    void clearRegion();

    // The screen in the current frame's coordinates.
    Bounds screenBounds();
    // The menus' canvas in physical pixels.
    Bounds menuCanvas();

    // [Debug] UiTrace: Scroll Lock logs the next UI frame's draws (UiTrace lines with the frame and the calling
    // sacred.exe code), and popup texts set during the next seconds.
    bool tracing();             // the calling thread draws a traced UI frame
    bool tracingPopups();
    void traceNext();           // the next frame of the UI is a traced one
    void trace(const std::string& line);

    // Draws and cursor reads of the calling thread go through `frame` while it lives (nests).
    class FrameScope
    {
    public:
        explicit FrameScope(const Frame& frame);
        ~FrameScope();
        FrameScope(const FrameScope&) = delete;
        FrameScope& operator=(const FrameScope&) = delete;

    private:
        Frame m_previous;
    };

    // UI drawing scope (nests, per thread). While active, the device proxy maps draws into the current frame.
    // Canvas: starts in the canvas frame, confined (windows parked off-screen stay hidden). Overlay: mapped the same
    // way but may cover the whole screen (the cursor, which also points at the world beside the canvas).
    enum class Mode { Canvas, Overlay };
    void enter(Mode mode = Mode::Canvas);
    void leave();

    struct Scope
    {
        explicit Scope(Mode mode = Mode::Canvas) { enter(mode); }
        ~Scope() { leave(); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
    };

    // Leaves UI mode for code reached from the UI that renders in physical space (savegame portrait).
    int suspend();
    void resume(int depth);

    struct Suspend
    {
        Suspend() : depth(suspend()) {}
        ~Suspend() { resume(depth); }
        Suspend(const Suspend&) = delete;
        Suspend& operator=(const Suspend&) = delete;
        int depth;
    };
}
