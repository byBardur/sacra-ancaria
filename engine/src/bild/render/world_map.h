#pragma once
#include "ui/ui_canvas.h"

#include <windows.h>
#include <d3d.h>

namespace Sacred { struct cUI_Window2; struct cUI_Control2; struct cEvent; }

// The world map (key M) over the whole screen: Ancaria's painting (ddrawrhi/mappa.h) in the place of the game's eight by eleven tiles, of which
// its window shows 1024x768 pixels, with the game's names, symbols and buttons on it.
//
// The game's window draws what lies on the map only within its own 1024x768, less a black border. So it draws several times a frame, each time
// scrolled to another part of what the screen shows and clipped to that part (UiCanvas's frames and region): together they fill the screen,
// and the cursor read in such a frame is where the game expects it. Its picture, its border and its frame of metal are left out; what it draws
// after the border (the buttons) is drawn once, in the canvas in the middle of the screen, as always. Dragging and scrolling at the edges are done here, against
// the screen's edges, whenever the window itself would. The mouse wheel shows more or less of the map, from the painting's own points to the
// whole sheet: the parts are then drawn smaller or larger, the symbols on them less so. Its lens (the button held on the map), the marker being carried and the name of what the
// pointer is on are drawn once, over all parts.
namespace WorldMap
{
    // Call inside a Patch transaction after UiWindows::install.
    void install();
    // Once per frame.
    void onFrame();

    // The canvas the map's window is drawn in and the cursor read in while the map is alone on the screen. False: the menus' one.
    struct Canvas
    {
        float scale, left, top;
    };
    bool canvas(Canvas& out);
    // The map's point in the screen's corner and the screen's pixels for one of the map's, and for one of a symbol's: for tests.
    struct View
    {
        float x, y, scale, symbol;
    };
    void view(View& out);
    // For tests, before install(): what the game's window would be asked and patched for. Returns what it is to call for its lens and its frame.
    struct TestCalls
    {
        void* lens;
        void* frame;
    };
    TestCalls testParts(void* isDragged, int* pointerWas, void* lensOfTheGame, void* frameOfTheGame);

    // UiWindows, for the map's window: false, the original runs as it is.
    bool owns(const Sacred::cUI_Control2* object);
    using RenderFn = uint32_t(__fastcall*)(Sacred::cUI_Control2* self, void* edx, IDirect3DDevice7* device);
    using EventFn = uint32_t(__fastcall*)(Sacred::cUI_Control2* self, void* edx, Sacred::cEvent* event);
    uint32_t render(Sacred::cUI_Control2* self, void* edx, IDirect3DDevice7* device, RenderFn original);
    uint32_t receiveEvent(Sacred::cUI_Control2* self, void* edx, Sacred::cEvent* event, EventFn original);
    void shown(Sacred::cUI_Window2* self, bool show);

    // The mouse wheel (WM_MOUSEWHEEL), before anyone else: true, the map takes it.
    bool wheel(int delta);

    // The device proxy: the game's window draws this now, in the canvas' units. True: it is left out.
    bool drawing();
    // While it draws, the cursor it reads is off its edges, where it scrolls by itself, unless it is at the screen's.
    int cursorInside(int at, int size);
    bool leavesOut(DWORD fvf, const void* verts, DWORD count, UINT stride, bool textured);
    // Where what is drawn now goes: `at` is its frame's, changed for a symbol.
    void place(const void* verts, DWORD count, UINT stride, UiCanvas::Placement& at);
}
