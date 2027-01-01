#pragma once
#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The book of beasts ([UI] Bestiary, in Sacra Ancaria): every creature of Ancaria painted on a page of its own, once the hero has beaten one of them; until then
// there is a blot in its place. Beside the picture stand how many he has slain, how well he knows it (game/bestiary.h) and where on the map it lives. The last
// chapter keeps the drawings of buried chests (game/treasures.h) he has found. A disc at the left of the screen opens it, or the key J; Esc, a click beside it
// or one of the game's windows closes it. The world goes on meanwhile.
//
// The pictures are ancaria\bestiario.anc (agenti\libro_mostri\impacchetta_libro.py), read when the book is opened and given back some time after.
namespace Panels::Codex
{
    constexpr int kKins = 11, kChapters = kKins + 1, kDrawings = kKins;     // Bestiary::Kin, then the drawings
    enum : int { kNothing = -1, kDisc = -2, kPage = -3, kClose = -4, kNext = -5, kBefore = -6, kCross = -7, kChapter = 1000 };    // what a click is on; from 0 on a cell's id

    struct Cell                             // of the left-hand page
    {
        int id = kNothing;                  // a beast's or a drawing's number
        std::wstring name;                  // empty: he doesn't know it
        int rank = 0;                       // of a drawing: 1 he has it, 2 he has dug there
        bool boss = false;
        bool fresh = false;                 // something about it he hasn't looked at
        bool operator==(const Cell&) const = default;
    };
    struct Shown
    {
        int chapter = 0, leaf = 0, leaves = 1;
        std::vector<Cell> cells;
        int known = 0, of = 0;              // in this chapter
        uint32_t fresh = 0;                 // the chapters with something he hasn't looked at, a bit for each
        bool freshBefore = false, freshNext = false;    // on other leaves of this one
        // The right-hand page.
        Cell chosen;
        uint32_t slain = 0;
        int level = 0;
        bool placed = false;
        std::wstring town;                  // of a drawing: a town
        int over = kNothing;
        int ink = 16;                       // of 16: how far its picture has come out of the paper
        int width = 0, height = 0;          // the screen's
        float by = 1.0f;                    // its size, of the one that suits the screen (arrange.h)
        bool operator==(const Shown&) const = default;
    };
    constexpr int kAcross = 4, kDown = 5, kOnPage = kAcross * kDown, kDrawingsAcross = 4, kDrawingsDown = 6;

    // DDrawRhi::Context lock held. For tools\esplora, too.
    void draw(const Shown& what, nvrhi::ITexture* target);
    // Every picture the last draw asked for was there.
    bool complete();

    // The game's, on the thread that draws: the disc and what is new, once the small map is there; the open book, over all windows.
    void mark();
    void frame();
    bool open();
    void leave();
    // Either thread; in the screen's pixels.
    bool covers(int x, int y);
    // A button of the mouse (a bit for each, 1: the left one) went down or up there. True: it is the book's, and the game doesn't get it.
    bool button(uint32_t bit, bool down, int x, int y);
    bool wheel(int delta);
    // The gamepad's: a chapter on or back, and where its cursor goes from one place to the next: left, top, right, bottom.
    void chapter(int step);
    std::vector<std::array<float, 4>> stops();
    bool message(UINT message, WPARAM wParam, LPARAM lParam);
}
