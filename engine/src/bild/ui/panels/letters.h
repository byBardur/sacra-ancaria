#pragma once
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The letters of Ancaria's windows (panels.h): the game's own two fonts, drawn at the very size they have on the screen, so that none is ever
// stretched, and kept on sheets of 512x512. An accented letter they lack (CAROLING has no i, o or u with one) is put together from the bare letter and
// the accent; what remains (Russian, Japanese) comes from Windows'.
// One thread at a time: the one that draws.
namespace Panels::Letters
{
    enum class Face : uint8_t
    {
        Plain,      // font\ANTQS__.TTF
        Fancy,      // font\CAROLING.TTF
        count
    };

    struct Glyph
    {
        int16_t left = 0, top = 0;      // from the pen on the base line to the picture's corner, in pixels
        uint16_t w = 0, h = 0;          // 0: nothing to draw (a space)
        uint16_t u = 0, v = 0;          // on its sheet
        uint16_t sheet = 0;
        float advance = 0.0f;
    };

    constexpr int kSheet = 512;

    // The letters of a font at one size. A window asks for some thousand of them every frame: those of the Latin alphabets are found by their number.
    struct Set
    {
        static constexpr uint32_t kClose = 0x180;

        Face face = Face::Plain;
        uint32_t eighths = 0;                                       // the em in eighths of a pixel
        mutable uint16_t close[2][kClose] = {};                       // 1 + where it lies in `glyphs`
        mutable std::unordered_map<uint32_t, uint16_t> others;
        mutable std::vector<Glyph> glyphs;

        // `half`: 1 with the pen in the middle of its pixel, 0 at its edge. Good until the next letter is asked for.
        const Glyph& glyph(wchar_t letter, uint32_t half) const
        {
            if (letter < kClose)
            {
                const uint16_t at = close[half][letter];
                return at ? glyphs[at - 1u] : make(letter, half);
            }
            const auto found = others.find(static_cast<uint32_t>(letter) | half << 16);
            return found != others.end() ? glyphs[found->second - 1u] : make(letter, half);
        }

    private:
        const Glyph& make(wchar_t letter, uint32_t half) const;
    };

    // The game's fonts are there (reads them the first time).
    bool ready();
    // `size`: pixels of the em. Good until newFrame().
    const Set& set(Face face, float size);
    float width(Face face, float size, std::wstring_view text);
    // How far the font reaches above and below the base line at this size.
    void reach(Face face, float size, float& above, float& below);

    // The sheet's texture, with every letter drawn up to now (DDrawRhi::Context lock held).
    nvrhi::ITexture* sheet(int index);
    // Before a frame's first letter: starts over if there are too many sheets (the sizes of another screen).
    void newFrame();
    // Another number since it started over: where a letter lay before is no longer true.
    uint32_t generation();
    int sheets();
}
