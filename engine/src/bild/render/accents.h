#pragma once
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

// Letters a face of the game lacks, put together from those it has. The face of its titles (Carolingia) is whole in German only: ò ù, í ó ú ¿ ¡, î ï û œ and
// others are there without a stroke in them, so an Italian log book reads "Avversari pi  recenti", and its small e's sit one place too far: é draws è, ê
// draws é, ë draws ê. French and Spanish titles have such holes in every other line. The accent comes from another letter of the same face that wears it.
// Plain GDI, for any font selected into a DC.
namespace Accents
{
    struct Made
    {
        wchar_t letters[3] = {};        // what stands in its place: the letter under the accent (both of them for œ)
        int count = 0;                  // 0: nothing to put together, the face has the letter or cannot help
        wchar_t wearer = 0, bare = 0;   // whose accent it takes, and that letter without it
        bool turned = false;            // ¿ ¡: upside down

        explicit operator bool() const { return count > 0; }
    };

    // It is in the face, with strokes in it.
    inline bool has(HDC dc, wchar_t ch)
    {
        WORD index = 0xFFFF;
        GLYPHMETRICS metrics = {};
        static constexpr MAT2 kAsItIs = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
        if (GetGlyphIndicesW(dc, &ch, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) != 1 || index == 0xFFFF)
        {
            return false;
        }
        const DWORD outline = GetGlyphOutlineW(dc, ch, GGO_NATIVE, &metrics, 0, nullptr, &kAsItIs);
        return outline != 0 && outline != GDI_ERROR;
    }

    // The face of the titles, with its small e's one place too far.
    inline bool shifted(HDC dc)
    {
        wchar_t face[LF_FACESIZE] = {};
        return GetTextFaceW(dc, LF_FACESIZE, face) && lstrcmpiW(face, L"Carolingia") == 0 && !has(dc, 0xE8) && has(dc, 0xE9) && has(dc, 0xEC);
    }

    // What to put `ch` together from in the font selected into `dc`.
    inline Made of(HDC dc, wchar_t ch)
    {
        // Letters outside Windows' western set are not looked at: for those it asks another face itself.
        if (ch < 0xA1 || (ch > 0xFF && ch != 0x152 && ch != 0x153))
        {
            return {};
        }
        if (ch >= 0xE8 && ch <= 0xEC && shifted(dc))
        {
            if (ch < 0xEC)
            {
                return {{static_cast<wchar_t>(ch + 1)}, 1};
            }
        }
        else if (has(dc, ch))
        {
            return {};
        }
        if (ch == 0xBF || ch == 0xA1)
        {
            const wchar_t upright = ch == 0xBF ? L'?' : L'!';
            return has(dc, upright) && has(dc, L'n') ? Made{{upright}, 1, 0, 0, true} : Made{};
        }
        if (ch == 0x152 || ch == 0x153 || ch == 0xC6 || ch == 0xE6)
        {
            const bool large = ch == 0x152 || ch == 0xC6, a = ch == 0xC6 || ch == 0xE6;
            const wchar_t first = a ? (large ? L'A' : L'a') : (large ? L'O' : L'o'), second = large ? L'E' : L'e';
            return has(dc, first) && has(dc, second) ? Made{{first, second}, 2} : Made{};
        }
        wchar_t split[4] = {};
        if (FoldStringW(MAP_COMPOSITE, &ch, 1, split, 4) != 2 || !has(dc, split[0]))
        {
            return {};
        }
        // Small letters and capitals that wear it (none with an i: its dot would come along).
        static constexpr std::pair<wchar_t, const wchar_t*> kWearers[] = {{0x300, L"\xE0\xE8\xF2\xF9"}, {0x301, L"\xE1\xE9\xF3\xFA"}, {0x302, L"\xE2\xEA\xF4\xFB"},
            {0x303, L"\xF1\xE3\xF5"}, {0x308, L"\xE4\xF6\xFC\xEB"}};
        const bool capital = ch < 0xE0;
        for (const auto& [mark, wearers] : kWearers)
        {
            for (const wchar_t* w = wearers; mark == split[1] && *w; ++w)
            {
                const wchar_t wearer = capital ? static_cast<wchar_t>(*w - 0x20) : *w;
                wchar_t parts[4] = {};
                if (has(dc, wearer) && FoldStringW(MAP_COMPOSITE, &wearer, 1, parts, 4) == 2 && has(dc, parts[0]))
                {
                    return {{split[0]}, 1, wearer, parts[0]};
                }
            }
        }
        return {};
    }

    // The picture a DC draws into: `size` x `size`, one 32-bit pixel each, rows from the top.
    struct Canvas
    {
        HDC dc;
        uint32_t* bits;
        int size;

        void clear() const { std::fill_n(bits, size_t(size) * size, 0u); }
        uint32_t& at(int x, int y) const { return bits[size_t(y) * size + x]; }
        void write(const wchar_t* text, int count, RECT r) const
        {
            clear();
            DrawTextW(dc, text, count, &r, DT_SINGLELINE | DT_CALCRECT);
            DrawTextW(dc, text, count, &r, DT_SINGLELINE);
            GdiFlush();
        }
        // Where there is ink between the rows `from` and `to`; empty: none.
        RECT ink(int from, int to) const
        {
            RECT r = {size, size, 0, 0};
            for (int y = std::max(from, 0); y < std::min(to, size); ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    if ((at(x, y) & 0xFF) > 24 || (at(x, y) >> 8 & 0xFF) > 24)
                    {
                        r = {std::min<LONG>(r.left, x), std::min<LONG>(r.top, y), std::max<LONG>(r.right, x + 1), std::max<LONG>(r.bottom, y + 1)};
                    }
                }
            }
            return r.right > r.left ? r : RECT{};
        }
    };

    // Draws `made` with its line in `r`, white on black, where DrawTextW would have drawn the letter.
    inline void draw(const Canvas& c, const Made& made, const RECT& r)
    {
        std::vector<uint32_t> piece;
        RECT box = {};
        const auto take = [&] {         // the ink in `box`, out of the picture
            piece.clear();
            for (int y = box.top; y < box.bottom; ++y)
            {
                piece.insert(piece.end(), &c.at(box.left, y), &c.at(box.left, y) + (box.right - box.left));
            }
        };
        const auto put = [&](int left, int top) {
            const int width = box.right - box.left;
            for (size_t i = 0; i < piece.size(); ++i)
            {
                const int x = left + static_cast<int>(i) % width, y = top + static_cast<int>(i) / width;
                if (x >= 0 && y >= 0 && x < c.size && y < c.size)
                {
                    uint32_t& at = c.at(x, y);
                    const uint32_t p = piece[i];
                    at = std::max(at & 0xFF0000, p & 0xFF0000) | std::max(at & 0xFF00, p & 0xFF00) | std::max(at & 0xFF, p & 0xFF);
                }
            }
        };
        if (made.turned)
        {
            c.write(L"n", 1, r);
            const int small = c.ink(0, c.size).top;     // it hangs from the height of the small letters
            c.write(made.letters, 1, r);
            box = c.ink(0, c.size);
            take();
            std::reverse(piece.begin(), piece.end());
            c.clear();
            put(box.left, small);
            return;
        }
        int gap = 0;                    // between the accent and its letter
        if (made.wearer)
        {
            c.write(&made.bare, 1, r);
            const int top = c.ink(0, c.size).top;
            c.write(&made.wearer, 1, r);
            box = c.ink(0, top);
            gap = top - box.bottom;
            take();
        }
        c.write(made.letters, made.count, r);
        if (piece.empty())
        {
            return;
        }
        RECT body = c.ink(0, c.size);
        if (made.letters[0] == L'i')
        {
            // Its dot goes: what there is above the height of the small letters.
            c.write(L"n", 1, r);
            const int small = c.ink(0, c.size).top;
            c.write(made.letters, made.count, r);
            std::fill_n(c.bits, size_t(small) * c.size, 0u);
            body = c.ink(0, c.size);
        }
        put((body.left + body.right - (box.right - box.left)) / 2, std::max<int>(body.top - gap - (box.bottom - box.top), 0));
    }
}
