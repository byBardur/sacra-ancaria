#pragma once
#include <windows.h>

#include <cstdint>
#include <vector>

struct IDirect3DDevice7;
struct IDirectDrawSurface7;

namespace Sacred
{
    struct cEvent;
    struct cEventMouse;
}
namespace UiCanvas
{
    struct Frame;
}
namespace UiWindows
{
    struct Owner;
}

// Ancaria's windows in the game ([UI] Panels). The game's own stay open below and go on doing everything: they take the clicks, move the things, count and
// pay. What they draw is left out, but for the things themselves, and ours are drawn in its place, out of what the game knows (facts_game.h). Where a
// place of ours isn't where the game has it, the click is handed on to where it is. Nothing is written into the game's memory.
//
// A window whose state can't be read stays the game's, and so do all of them after the first thing that goes wrong. Closed, they cost a few comparisons.
//
// Two threads come by here: the one that draws (begin to end, and what is said to be its) and the window's, which has the mouse and the keys.
namespace Panels
{
    struct Thing;

    // Call inside a Patch transaction after UiCanvas::install and UiAnchor::install.
    void install();

    // The one that draws. Around cUI_Manager::render, within its UI scope:
    void begin(IDirect3DDevice7* device);
    void end();
    // ... around the drawing of each of the manager's objects, in its frame:
    void before(const UiWindows::Owner& owner);
    void after(const UiWindows::Owner& owner);
    // ... around the call that draws a container's cells with what lies there, and what the hand holds: that lies over ours.
    void held(bool begins);
    // ... for each flat draw of the interface. drawing(): what is drawn now is one of those of which something is left out.
    bool drawing();
    // While one of these lives, what is drawn is none of them, however much it looks it: a thing of ours (game/things.h) that fills a cell of the backpack is as large as
    // the cell itself.
    struct Ours
    {
        Ours();
        ~Ours();
        Ours(const Ours&) = delete;
        Ours& operator=(const Ours&) = delete;
    };
    bool leavesOut(DWORD fvf, const void* verts, DWORD count, UINT stride, IDirectDrawSurface7* texture);
    // ... for each thing it draws, which is a figure and no flat draw: it lies in a label that isn't drawn, as what is in the sockets of the thing that is about.
    bool leavesThingOut();
    // ... when a window sets the text of a label (null: by its number): the frame it goes to.
    void label(const void* popup, const void* text);

    // Either of them. The mouse as the window at hand is to see it, in its own units: where a place of ours stands for one of the game's.
    bool pointing();
    int point(int at, bool vertical);
    // How much higher what he wears stands, in its units: the hero's sheet is shortened over the bar.
    float lifted();

    // The window's. A click on its way to one of the manager's objects: true, it was ours, and `result` is what to answer.
    bool event(const UiWindows::Owner& owner, Sacred::cEvent* event, uint32_t& result);
    // For the controller, which goes from place to place instead of pointing: those of ours, in the screen's pixels.
    struct Stop
    {
        float left, top, right, bottom;
    };
    std::vector<Stop> stops();
    // ... the label of a page of the backpack (0 backpack, 1 arts, 2 combos). False: it isn't ours, or isn't there.
    bool packTab(int page, float& x, float& y);
    // ... in our pages of the book: the entry `step` places from the one it is open at; its leaf to turn; the plus beside that entry.
    enum class InBook : uint8_t { NotOurs, Nothing, There };
    InBook bookEntry(int step, float& x, float& y);
    InBook bookLeaf(float& x, float& y);
    InBook bookPlus(float& x, float& y);

    // A place on the screen, in its pixels, that belongs to one of ours: the world below isn't pointed at.
    bool covers(int x, int y);
    // ... to one of the windows, and not to what is there all the time (the quests, the discs, the small map).
    bool windowAt(int x, int y);
    // A click on its way to the world that is none of its business.
    bool blocks(const Sacred::cEventMouse* mouse, bool down, int x, int y);
    // The figure of a thing there, in the screen's pixels, over what was drawn before. For who has drawn a window of its own (steed.h).
    void figureAt(const Thing& thing, float x, float y, float w, float h);

    // The search has the keys.
    bool message(UINT message, WPARAM wParam, LPARAM lParam);
    bool typing(int key = 0);       // the search has the keys; `key`: or this one went down for it and is still held
}
