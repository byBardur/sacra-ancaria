#include "render/panes.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

#include "settings/config/debug.h"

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
    struct Stands
    {
        uint16_t number;
        int16_t x0, y0, x1, y1, height, sill, wall;
        uint8_t pane;
    };
    struct Fronted
    {
        uint16_t number;
        int32_t x, y;
        int16_t left, top;
    };
    struct Behind
    {
        uint16_t number;
        int32_t x, y;
        uint16_t front;
    };
#include "render/windows.inc"

    // How many are lit, hour by hour: most in the evening, few deep in the night, some before the sun is up.
    struct Share
    {
        float hour, share;
    };
    constexpr Share kShares[] = {{0.0f, 0.80f}, {3.3f, 0.58f}, {5.0f, 0.60f}, {7.0f, 0.70f}, {17.0f, 0.70f}, {19.5f, 0.92f}, {20.5f, 1.0f}, {22.0f, 0.95f}, {24.0f, 0.80f}};
    float g_share = 1.0f, g_hour = 0.0f, g_lamps = 1.0f;
    uint32_t g_day = 0;

    // When all are up who will be: so many houses, and so many rooms of each.
    constexpr float kAwake = 0.72f, kRooms = 0.88f;

    uint32_t mix(uint32_t a, uint32_t b, uint32_t c)
    {
        uint32_t h = a * 1664525u + b * 1013904223u + c * 2654435761u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return h ^ (h >> 16);
    }

    // 0 to 1, always the same for the same three.
    float chance(uint32_t a, uint32_t b, uint32_t c)
    {
        return static_cast<float>(mix(a, b, c) >> 8) / 16777216.0f;
    }

    struct Light
    {
        float below, bright;        // lit while the hour's share is above it
        float least = 0.0f;         // what stays when it is out
    };

    // A house of the game: the lamps it has in there burn all night, and its windows and its open door say so: as bright as what gets to them of those.
    Light lamps(uint8_t light, bool door)
    {
        if (!light)
        {
            return {1.5f, 0.6f};        // none in the house: only under the ground, where all of them are lit
        }
        return {0.0f, (door ? 0.56f : 0.80f) * static_cast<float>(light) / 255.0f};     // the room painted behind an open door is brighter than a pane, and much larger
    }

    // A house that isn't in the table: which of its windows are lit is drawn by lot. Who sleeps does so in the whole house, its open door as dark as its
    // windows; but for one window. `where`: tells rooms apart that have the same number; `rooms`: how many have a window (0: this is the open door).
    Light tonight(uint32_t house, uint32_t number, uint32_t rooms, uint32_t where)
    {
        const uint32_t room = where + house * 256u + number;
        // The night that begins on a day ends on the next one. It is another one from around noon on, for each house from a time of its own.
        const uint32_t night = g_day - (g_hour < 10.0f + 5.0f * chance(house, 0, 1) ? 1u : 0u);
        // Golden steps along the road: neighbours differ, and everywhere about as many are up. Every night the road begins somewhere else.
        float up = 0.6180340f * static_cast<float>(house) + chance(night, 0, 2) + 0.3f * chance(house, night, 3);
        up = (up - std::floor(up)) / (Config::debug.awake > 0 ? 0.01f * static_cast<float>(Config::debug.awake) : kAwake);
        const float bright = 0.68f + 0.32f * chance(house, night, 4);
        if (!rooms)
        {
            return {up, 0.62f * bright};
        }
        // The rooms of a house go out one by one, every night in another order.
        constexpr uint32_t kSteps[] = {1, 3, 5, 7, 11, 13, 17, 19};
        const uint32_t order = mix(house, night, 5);
        uint32_t step = 1;
        for (uint32_t i = 0; i < std::size(kSteps); ++i)
        {
            step = kSteps[(order + i) % std::size(kSteps)];
            if (step == 1 || rooms % step)
            {
                break;
            }
        }
        const uint32_t place = (number * step + (order >> 8) % rooms) % rooms;
        const float last = (static_cast<float>(place) + chance(room, night, 6)) / static_cast<float>(rooms) / kRooms;
        return {std::max(up, last), bright * (0.62f + 0.38f * chance(room, night, 7)), place ? 0.0f : 0.34f + 0.12f * chance(house, night, 8)};
    }
}

void Panes::at(int day, float hour, bool dungeon, float lamps)
{
    g_lamps = lamps;
    g_day = static_cast<uint32_t>(day);
    g_hour = hour;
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
    // A house that isn't in the table (someone else's map): by its place.
    const uint32_t house = known ? 0 : mix(static_cast<uint32_t>((x + 0x100000) / 700), static_cast<uint32_t>((y + 0x100000) / 600), 8);
    const uint32_t where = known ? 0 : mix(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 9);
    const size_t count = std::min<size_t>(g->count, kMost);
    for (size_t i = 0; i < count; ++i)
    {
        const Glass& glass = kGlass[g->first + i];
        const bool door = !(glass.x1 > glass.x0);
        const Light light = known ? lamps(kLamps[p->first + i], door)
            : tonight(house & 0xFFFFu, static_cast<uint32_t>(i), door ? 0u : static_cast<uint32_t>(count), where);
        const float lit = std::clamp((g_share - light.below) * 64.0f + 0.5f, 0.0f, 1.0f);       // it goes out within some minutes of the game
        const float rim = door ? 0.0f : 1.0f;                                                   // its soft edge
        panes[i] = {0.5f * glass.x0 - rim, 0.5f * glass.y0 - rim, 0.5f * glass.x1 + rim, 0.5f * glass.y1 + rim, 1.0f - g_lamps * std::max(lit * light.bright, light.least)};
    }
    return count;
}

bool Panes::door(uint32_t number, Door& door)
{
    const Stands* s = std::lower_bound(std::begin(kDoors), std::end(kDoors), number, [](const Stands& a, uint32_t n) { return a.number < n; });
    if (s == std::end(kDoors) || s->number != number)
    {
        return false;
    }
    door = {0.5f * s->x0, 0.5f * s->y0, 0.5f * s->x1, 0.5f * s->y1, 0.5f * s->height, static_cast<float>(s->sill),
        static_cast<float>(s->wall), s->pane};
    return true;
}

size_t Panes::fronts(uint32_t number, int32_t x, int32_t y, Front (&fronts)[kFronts])
{
    const auto key = [](const Behind& b) { return std::make_tuple(uint32_t(b.number), b.x, b.y); };
    const auto wanted = std::make_tuple(number, x, y);
    size_t count = 0;
    for (const Behind* b = std::lower_bound(std::begin(kBehind), std::end(kBehind), wanted, [&](const Behind& a, const auto& w) { return key(a) < w; });
        b != std::end(kBehind) && key(*b) == wanted && count < kFronts; ++b)
    {
        const Fronted& f = kFronted[b->front & 0x7FFF];
        fronts[count++] = {f.number, f.x, f.y, static_cast<float>(f.left), static_cast<float>(f.top), (b->front & 0x8000) != 0};
    }
    return count;
}
