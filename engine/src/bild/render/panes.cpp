#include "render/panes.h"

#include <algorithm>
#include <iterator>

namespace
{
    struct Glass
    {
        uint16_t x0, y0, x1, y1;
    };
    struct Glazed
    {
        uint16_t number, first, count;
    };
    struct Placed
    {
        int32_t x, y;
        uint16_t number, first;
    };
#include "render/windows.inc"

    // How many are lit, hour by hour: most in the evening, few deep in the night, some before the sun is up.
    struct Share
    {
        float hour, share;
    };
    constexpr Share kShares[] = {{0.0f, 0.80f}, {3.3f, 0.58f}, {5.0f, 0.60f}, {7.0f, 0.70f}, {17.0f, 0.70f}, {19.5f, 0.92f}, {20.5f, 1.0f}, {22.0f, 0.95f}, {24.0f, 0.80f}};
    float g_share = 1.0f;

    // Of a house that isn't in the table (someone else's map): by its place.
    uint32_t chance(uint32_t x, uint32_t y, uint32_t n)
    {
        uint32_t h = x * 1664525u + y * 1013904223u + n * 2654435761u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return h ^ (h >> 16);
    }
}

void Panes::at(float hour, bool dungeon)
{
    size_t i = 1;
    while (i + 1 < std::size(kShares) && kShares[i].hour <= hour)
    {
        ++i;
    }
    const Share &a = kShares[i - 1], &b = kShares[i];
    g_share = dungeon ? 2.0f : a.share + (b.share - a.share) * std::clamp((hour - a.hour) / (b.hour - a.hour), 0.0f, 1.0f);
}

size_t Panes::of(uint32_t number, int32_t x, int32_t y, Pane (&panes)[kMost])
{
    const Glazed* g = std::lower_bound(std::begin(kGlazed), std::end(kGlazed), number, [](const Glazed& a, uint32_t n) { return a.number < n; });
    if (g == std::end(kGlazed) || g->number != number)
    {
        return 0;
    }
    const Placed* p = std::lower_bound(std::begin(kPlaced), std::end(kPlaced), 0, [&](const Placed& a, int) {
        return a.x != x ? a.x < x : a.y != y ? a.y < y : a.number < number; });
    const bool known = p != std::end(kPlaced) && p->x == x && p->y == y && p->number == number;
    const uint32_t house = known ? 0 : chance(static_cast<uint32_t>((x + 0x100000) / 700), static_cast<uint32_t>((y + 0x100000) / 600), 0);
    const size_t count = std::min<size_t>(g->count, kMost);
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t own = known ? 0 : chance(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(i) + 1);
        const float rank = known ? static_cast<float>(kLights[(p->first + i) * 2]) : static_cast<float>(std::max(house & 0xFF, own & 0xFF));
        const float bright = known ? static_cast<float>(kLights[(p->first + i) * 2 + 1]) : 110.0f + static_cast<float>(own >> 8 & 0x7F);
        const float lit = std::clamp((g_share * 255.0f - rank) * 0.25f + 0.5f, 0.0f, 1.0f);     // it goes out within some minutes of the game
        const Glass& glass = kGlass[g->first + i];
        const float rim = glass.x1 > glass.x0 ? 1.0f : 0.0f;                                    // its soft edge
        panes[i] = {0.5f * glass.x0 - rim, 0.5f * glass.y0 - rim, 0.5f * glass.x1 + rim, 0.5f * glass.y1 + rim, 1.0f - lit * bright / 255.0f};
    }
    return count;
}
