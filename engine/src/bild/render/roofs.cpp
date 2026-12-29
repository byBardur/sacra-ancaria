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

    bool covers(const Roof& r, int x, int y)
    {
        x -= r.left;
        y -= r.top;
        return x >= 0 && y >= 0 && x < r.wide && y < r.high && (kBits[r.first + size_t(y) * ((r.wide + 31) / 32) + (x >> 5)] >> (x & 31) & 1);
    }

    // The tent one of its lamps burns in: that floor is where it stands, or a little below or above, for it may hang on the cloth.
    const Roof* tentOf(const std::vector<const Roof*>& roofs, int x, int y)
    {
        for (int away = 0; away < 40; ++away)
        {
            for (const Roof* r : roofs)
            {
                if (covers(*r, x, y + away) || covers(*r, x, y - away))
                {
                    return r;
                }
            }
        }
        return nullptr;
    }
}

void Roofs::gather(DDrawRhi::Luce::View& view, float width, float height)
{
    view.roof = nullptr;
    view.roofWords = view.roofRows = 0;
    view.tents = false;
    if (!view.placed || view.dungeon || !(view.art > 0.0f))
    {
        return;
    }
    const auto inTent = [](const DDrawRhi::Luce::Lamp& l) { return l.room == DDrawRhi::Luce::Lamp::Tent; };
    if (!(view.cover > 0.0f || view.wet > 0.0f || view.rain > 0.0f || view.inTent) && std::none_of(view.lamp, view.lamp + view.lamps, inTent))
    {
        return;
    }
    const double cornerX = view.cornerX, cornerY = view.cornerY + view.kHalfTile;      // the table's places are the objects'
    constexpr int kAround = 6;              // the edge of the snow strays, and what stands in the picture has its foot below it
    const int left = static_cast<int>(std::floor(cornerX / kSquare)) - kAround, top = static_cast<int>(std::floor(cornerY / kSquare)) - kAround;
    const int words = (static_cast<int>(width / view.art) / kSquare + 2 * kAround + 2 + 31) / 32, rows = static_cast<int>(height / view.art) / kSquare + 10 * kAround;
    static std::vector<uint32_t> s_rows;
    static std::vector<const Roof*> s_near;
    s_near.clear();
    for (const Roof& r : kRoofs)
    {
        if (r.top < top + rows && r.top + r.high > top && r.left < left + words * 32 && r.left + r.wide > left)
        {
            s_near.push_back(&r);
        }
    }
    if (s_near.empty())
    {
        return;
    }
    s_rows.assign(size_t(words) * rows * 2, 0);
    const auto put = [&](const Roof& r, uint32_t* rowsOf) {
        const int own = (r.wide + 31) / 32;
        for (int y = std::max(r.top, top); y < std::min(r.top + r.high, top + rows); ++y)
        {
            const uint32_t* from = kBits + r.first + size_t(y - r.top) * own;
            uint32_t* to = rowsOf + size_t(y - top) * words;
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
    };
    for (const Roof* r : s_near)
    {
        put(*r, s_rows.data());
    }
    const auto alone = [&](double x, double y) {
        if (const Roof* const tent = tentOf(s_near, static_cast<int>(std::floor(x / kSquare)), static_cast<int>(std::floor(y / kSquare))))
        {
            view.tents = true;
            put(*tent, s_rows.data() + size_t(words) * rows);
        }
    };
    for (const DDrawRhi::Luce::Lamp* l = view.lamp; l < view.lamp + view.lamps; ++l)
    {
        if (inTent(*l))
        {
            alone(l->x / view.art + cornerX, l->row / view.art + cornerY);
        }
    }
    if (view.inTent)
    {
        alone(view.tentX, view.tentY);
    }
    view.roof = s_rows.data();
    view.roofWords = static_cast<uint32_t>(words);
    view.roofRows = static_cast<uint32_t>(rows);
    view.roofX = static_cast<float>((static_cast<double>(left) * kSquare - cornerX) * view.art);
    view.roofY = static_cast<float>((static_cast<double>(top) * kSquare - cornerY) * view.art);
    view.roofSquare = kSquare * view.art;
}
