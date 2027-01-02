#pragma once
#include "ui/panels/letters.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// What Ancaria's windows (panels.h) are drawn with: the interface's own frames, leather and discs out of ancaria\finestre.anc and the game's letters
// (letters.h). Everything is said in lines of a screen of 1440, from a corner that place() sets, and lands on whole pixels of the real one.
//
// Between start() and finish() the calls only gather quads, in a Recording; play() hands them to the card in a few draws, and again the next frame if
// nothing changed. Within a layer the texts lie over the pictures, whatever the order they were asked in. One thread at a time: the one that draws.
namespace Panels
{
#include "ui/panels/pieces.inc"

    using Color = uint32_t;     // 0xAARRGGBB
    namespace Ink
    {
        constexpr Color White = 0xFFECEFE4, Yellow = 0xFFF0E45A, Amber = 0xFFD9A35E, Pale = 0xFFB9B79C, Green = 0xFF8FD07A, Red = 0xFFE8785E, Blue = 0xFF8FC7E8, Gold = 0xFFE3BE5C,
            Head = 0xFFDCE292, Soft = 0xFFD8D3BC, Line = 0xFF6E5637, StrongLine = 0xFF8A6B43, None = 0xFFFFFFFF;
    }

    // Letters that draw nothing: from there on a text goes on in that ink. kInkOwn: in its style's again.
    constexpr wchar_t kInkOwn = 0xE800, kInkWhite = 0xE801, kInkGreen = 0xE802, kInkRed = 0xE803, kInkYellow = 0xE804, kInkPale = 0xE805, kInkBlue = 0xE806, kInkGold = 0xE807, kInkLast = kInkGold;

    struct Style
    {
        float size = 29.0f, line = 34.0f;       // the em and the height of a line
        Color color = Ink::White;
        Letters::Face face = Letters::Face::Plain;
        bool shadow = true;

        constexpr Style in(Color c) const { Style s = *this; s.color = c; return s; }
        constexpr Style at(float newSize) const { Style s = *this; s.size = newSize; return s; }
        constexpr Style at(float newSize, float newLine) const { Style s = *this; s.size = newSize; s.line = newLine; return s; }
    };
    constexpr Style kText;
    constexpr Style kSmall{23.0f, 27.0f};
    constexpr Style kTitle{33.0f, 40.0f, Ink::White, Letters::Face::Fancy};

    enum class Frame : uint8_t { Silver, Steel };

    // What was gathered once.
    struct Recording
    {
        struct Vertex       // DDrawRhi::Context::UiVertex::ImGui
        {
            float x, y, u, v;
            uint32_t color;     // 0xAABBGGRR
        };
        struct Run
        {
            nvrhi::ITexture* texture;       // null: letters of `sheet`
            int sheet;
            uint32_t first, count;          // quads
            int32_t left, top, right, bottom;
        };
        std::vector<Vertex> quads;          // four each
        std::vector<Run> runs;
        std::vector<std::shared_ptr<void>> held;    // the pictures of others, for as long as this may be drawn
        uint32_t letters = 0;               // Letters::generation
        bool whole = false;                 // no picture was still on its way
    };

    namespace Draw
    {
        // The pictures and the letters are there. The first call starts to read them, on a thread of its own.
        bool ready();
        // They can't be had.
        bool failed();

        // Once a frame, before all else.
        void frame();
        // Gathers from here on; what `to` had is gone.
        void start(Recording& to);
        // Where (0, 0) lies on the screen, in pixels, and how many of them one line of the 1440 has.
        void place(float left, float top, float scale);
        // The corner goes on by so many pixels.
        void move(float across, float down);
        float scale();
        // Everything after it lies over everything before.
        void layer();
        // Only within this box from here on (none: the whole screen).
        void clip(float x, float y, float w, float h);
        void clip();

        void fill(float x, float y, float w, float h, Color color);
        // The four corners each in a colour of their own, from the top left on clockwise.
        void shade(float x, float y, float w, float h, Color topLeft, Color topRight, Color bottomRight, Color bottomLeft);
        // What lies between these corners, with smooth edges: an arrow, a disc, a mark. Its lines may cross back into it.
        struct Point
        {
            float x, y;
        };
        void shape(std::initializer_list<Point> corners, Color color);
        void shape(const std::vector<Point>& corners, Color color);
        void disc(float x, float y, float radius, Color color);     // around x, y
        // A thin line, never less than a pixel.
        void rule(float x, float y, float w, Color color = Ink::Line, float thick = 1.0f);
        void ruleDown(float x, float y, float h, Color color = Ink::Line);
        // At its own size, or w x h; `tint` multiplies its colours.
        void piece(Piece piece, float x, float y, float w = 0.0f, float h = 0.0f, Color tint = Ink::None);
        // A part of it, from (px, py) in its own lines, pw x ph large.
        void part(Piece piece, float px, float py, float pw, float ph, float x, float y, float w, float h, Color tint = Ink::None);
        // Over and over within w x h, the last ones cut.
        void along(Piece piece, float x, float y, float w, Color tint = Ink::None);
        void down(Piece piece, float x, float y, float h, Color tint = Ink::None);
        // The disc of a hero's art, 120 lines large or `size`; false: that hero has none for it.
        bool art(int hero, int art, bool lit, float x, float y, float size = 120.0f, Color tint = Ink::None);
        // Any picture; u, v: 0..1. The recording keeps it.
        void picture(nvrhi::ITexture* texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Color tint = Ink::None);
        // What of it lies in the disc around (cx, cy), nothing on whole pixels; its rim is a line of many corners and not smooth: a frame has to lie on it. Without a
        // texture the colour alone.
        void inDisc(nvrhi::ITexture* texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float cx, float cy, float radius, Color tint = Ink::None);
        // A square picture around (x, y), `half` to each side, turned: its right points to (toX, toY), of the length 1.
        void turned(nvrhi::ITexture* texture, float x, float y, float half, float toX, float toY, float u0, float v0, float u1, float v1, Color tint = Ink::None);
        // A tab of the game's, `w` wide; `laced`: with the straps it hangs on the frame by.
        void tab(float x, float y, float w, bool laced = true);
        // The leather of a card within w x h, never repeated.
        void leather(float x, float y, float w, float h);
        // A frame of the game's around w x h, over what lies there.
        void frame(Frame frame, float x, float y, float w, float h, bool crown = false);

        // In a text the letters U+E000 + n are the game's image n (a kind of damage, a socket), as large as the style's letters ask for.
        void text(std::wstring_view text, float x, float y, const Style& style = kText);
        void textRight(std::wstring_view text, float x, float y, float w, const Style& style = kText);
        void textCenter(std::wstring_view text, float x, float y, float w, const Style& style = kText);
        float wide(std::wstring_view text, const Style& style = kText);
        // The style, smaller if the text is wider than `room`.
        Style fit(std::wstring_view text, const Style& style, float room);
        // The text in lines no wider than `room` (Japanese may break after any letter).
        std::vector<std::wstring> wrap(std::wstring_view text, const Style& style, float room);

        // A word in front of its numbers: on one line as long as its letters stay readable, else on two.
        struct Label
        {
            std::vector<std::wstring> lines;
            Style style;
            float more = 0.0f;          // how much taller its row gets; the numbers stand half of it lower
        };
        Label label(std::wstring_view text, const Style& style, float room);
        void text(const Label& label, float x, float y);

        // For tools\esplora, which looks whether a text leaves its place: what is said and the cards laid, in the order it comes. Null: nobody asks.
        struct Said
        {
            bool card;                  // the leather of one; else a text
            float x, y, w, h, size;     // in lines; of a text the box from its small letters' top to below its tails
            std::wstring text;
        };
        void listen(std::vector<Said>* to);

        // A box of the drawing in the screen's pixels: x, y, w, h.
        std::array<float, 4> onScreen(float x, float y, float w, float h);

        void finish();
        // It can be drawn as it is.
        bool good(const Recording& what);
        // DDrawRhi::Context lock held.
        void play(const Recording& what, nvrhi::ITexture* target);
    }
}
