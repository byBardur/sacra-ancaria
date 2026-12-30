#pragma once
#include <imgui.h>

#include <array>
#include <string>
#include <utility>
#include <vector>

// What Ancaria's own pages are made of (options_page.h, saves_page.h): the interface's frames, buttons and font at the screen's resolution, over the living
// page (menu_pages.h). In the page's units, the game's 1024x768 in the middle of the screen. The presenting thread's, inside Overlay's frame.
namespace PageKit
{
#include "ui/options_pieces.inc"

    constexpr float kLeft = 28.0f, kRight = 528.0f, kBox = 468.0f, kTop = 42.0f, kGap = 23.0f;
    constexpr float kRow = 29.4f, kHead = 25.0f, kFoot = 17.0f, kIn = 27.0f;
    constexpr float kButtons = 706.0f, kThird = kBox / 3.0f;
    constexpr float kOrb = 36.0f, kOrbRim = 14.2f;
    constexpr float kLabel = 22.0f, kValue = 19.0f, kTitle = 16.5f, kTip = 18.0f;

    struct State
    {
        ImDrawList* list = nullptr;
        ImFont* font = nullptr;
        bool japanese = false;          // asks for the letters of it, too
        float scale = 1.0f, x = 0.0f, y = 0.0f, alpha = 0.0f, step = 0.0f;
        ImVec2 mouse;                   // in the page's units
        bool click = false, down = false;
        int clicks = 0, hits = 0;       // since the page was opened, for the log: does the mouse get here at all?
        int wheel = 0;
        std::array<float, 160> warm{};  // how much of the mouse's glow every row and button has
        int drag = -1;                  // the row whose knob is held
        bool first = true;
    };
    extern State kit;

    // The pictures are there, or still on their way.
    bool available();
    void open(bool japanese);
    // Before the first piece of a frame: 1 it can be drawn, 0 the pictures are still read, -1 there are none.
    int begin();

    ImVec2 at(float x, float y);
    // ... times how much of the page is there already.
    ImU32 color(float r, float g, float b, float a = 1.0f);
    float wide(Piece p);
    float high(Piece p);
    // `partX`, `partY`: only so much of the piece, from its left or top end.
    void piece(Piece p, float x, float y, float w, float h, float light = 1.0f, bool flipX = false, bool flipY = false, float partX = 1.0f, float partY = 1.0f, float alpha = 1.0f);
    void piece(Piece p, float x, float y, float light = 1.0f, bool flipX = false, bool flipY = false);
    // The piece over and over from x to `to`, the last one cut.
    void along(Piece p, float x, float to, float y, float light = 1.0f, bool flipY = false);
    void glow(float x, float y, float radius, float r, float g, float b, float a);
    float textWide(const std::string& s, float size);
    // `side`: 0 from x, 1 up to x, 0.5 around it; no wider than `room`.
    void write(const std::string& s, float x, float middle, float size, float warm = 0.0f, float side = 0.0f, float room = 1000.0f, float alpha = 1.0f);
    // The mouse is there.
    bool over(float x, float y, float w, float h);
    // How warm the mouse has made that row by now.
    float warmth(int id, bool hot);
    // The game's frame around a dark field, `title` on top; the first row's top comes back.
    float frame(float x, float y, float w, float h, const std::string& title);
    float box(float x, float y, int rows, const std::string& title);
    void orb(Piece p, float cx, float cy, float warm, float alpha = 1.0f);
    // Clicked. `lit`: the one Enter takes.
    bool button(int id, float cx, float cy, float w, const std::string& name, bool can = true, bool lit = false);
    // `s` word by word into `room`, from the middle of its first line down; the last line's middle comes back.
    float paragraph(const std::string& s, float x, float y, float room, float warm, float alpha);
}
