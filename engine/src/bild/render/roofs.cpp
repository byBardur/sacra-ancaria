#include "roofs.h"

#include "ddrawrhi/luce.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

namespace
{
    constexpr int kSquare = 8;              // of the world's pixels

    struct Roof
    {
        int32_t left, top, wide, high;      // squares
        uint32_t first;                     // its rows in kBits, every one from a new word
    };
    constexpr Roof kRoofs[] = {
#define ROOFS
#include "roofs.inc"
#undef ROOFS
    };
    constexpr uint32_t kBits[] = {
#include "roofs.inc"
    };
}

void Roofs::gather(DDrawRhi::Luce::View& view, float width, float height)
{
    view.roof = nullptr;
    view.roofWords = view.roofRows = 0;
    if (!view.placed || view.dungeon || !(view.art > 0.0f) || !(view.cover > 0.0f || view.wet > 0.0f || view.rain > 0.0f))
    {
        return;
    }
    constexpr int kAround = 6;              // the edge of the snow strays, and what stands in the picture has its foot below it
    const int left = static_cast<int>(std::floor(view.cornerX / kSquare)) - kAround, top = static_cast<int>(std::floor(view.cornerY / kSquare)) - kAround;
    const int words = (static_cast<int>(width / view.art) / kSquare + 2 * kAround + 2 + 31) / 32, rows = static_cast<int>(height / view.art) / kSquare + 10 * kAround;
    static std::vector<uint32_t> s_rows;
    bool any = false;
    for (const Roof& r : kRoofs)
    {
        if (r.top >= top + rows || r.top + r.high <= top || r.left >= left + words * 32 || r.left + r.wide <= left)
        {
            continue;
        }
        if (!any)
        {
            any = true;
            s_rows.assign(size_t(words) * rows, 0);
        }
        const int own = (r.wide + 31) / 32;
        for (int y = std::max(r.top, top); y < std::min(r.top + r.high, top + rows); ++y)
        {
            const uint32_t* from = kBits + r.first + size_t(y - r.top) * own;
            uint32_t* to = s_rows.data() + size_t(y - top) * words;
            for (int i = 0; i < own; ++i)
            {
                const int at = r.left - left + 32 * i, word = at >> 5, over = at & 31;      // the shift of a negative number rounds down
                if (word >= 0 && word < words)
                {
                    to[word] |= from[i] << over;
                }
                if (over && word + 1 >= 0 && word + 1 < words)
                {
                    to[word + 1] |= from[i] >> (32 - over);
                }
            }
        }
    }
    if (!any)
    {
        return;
    }
    view.roof = s_rows.data();
    view.roofWords = static_cast<uint32_t>(words);
    view.roofRows = static_cast<uint32_t>(rows);
    view.roofX = static_cast<float>((static_cast<double>(left) * kSquare - view.cornerX) * view.art);
    view.roofY = static_cast<float>((static_cast<double>(top) * kSquare - view.cornerY) * view.art);
    view.roofSquare = kSquare * view.art;
}
