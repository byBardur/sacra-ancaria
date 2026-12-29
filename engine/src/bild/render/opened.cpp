#include "render/opened.h"

#include "ddrawrhi/luce.h"

#include <algorithm>
#include <compare>
#include <cstdlib>
#include <iterator>

namespace
{
    using Opened::From;
    using Opened::Part;
    struct Piece
    {
        uint16_t number, width, height, sources;
        uint32_t part, from;
    };
#include "render/opened.inc"

    struct Spot
    {
        uint32_t number;
        int32_t x, y;
        auto operator<=>(const Spot&) const = default;
    };
#include "render/indoors.inc"

    struct Level
    {
        uint16_t number;
        int16_t height;
    };
    using Opened::Foot;
    using Opened::kShaped;
#include "render/floors.inc"
#include "render/partitions.inc"
}

bool Opened::of(uint32_t number, Cut& cut)
{
    // Its rows end with one that only says where the parts and the sources before it end.
    const Piece* const end = std::end(kPieces) - 1;
    const Piece* p = std::lower_bound(std::begin(kPieces), end, number, [](const Piece& a, uint32_t n) { return a.number < n; });
    if (p == end || p->number != number)
    {
        return false;
    }
    cut = {kParts + p->part, kFroms + p->from, p[1].part - p->part, p->sources, p->width, p->height};
    return true;
}

bool Opened::staysInView(uint32_t number, int32_t x, int32_t y)
{
    return !std::binary_search(std::begin(kCommon), std::end(kCommon), number) || std::binary_search(std::begin(kBeside), std::end(kBeside), Spot{number, x, y});
}

bool Opened::guest(uint32_t number, int32_t x, int32_t y)
{
    return std::binary_search(std::begin(kGuests), std::end(kGuests), Spot{number, x, y});
}

bool Opened::roofless(uint32_t number, int32_t x, int32_t y)
{
    return std::binary_search(std::begin(kRoofless), std::end(kRoofless), Spot{number, x, y});
}

uint8_t Opened::staysIn(int32_t x, int32_t y)
{
    using DDrawRhi::Luce::Lamp;
    // The table has the lamps; the embers under a kettle are near one.
    const auto* const at = std::find_if(std::begin(kOnGround), std::end(kOnGround), [&](const Spot& s) { return std::abs(s.x - x) <= 300 && std::abs(s.y - y) <= 200; });
    return at == std::end(kOnGround) ? Lamp::Room : at->number ? Lamp::Tent : Lamp::Free;
}

namespace
{
    template<class T, size_t N>
    const T* entry(const T (&table)[N], uint32_t number)
    {
        const T* const p = std::lower_bound(std::begin(table), std::end(table), number, [](const T& a, uint32_t n) { return a.number < n; });
        return p != std::end(table) && p->number == number ? p : nullptr;
    }
}

bool Opened::floor(uint32_t number, float& height)
{
    const Level* const l = entry(kFloors, number);
    height = l ? l->height : height;
    return l != nullptr;
}

const Opened::Foot* Opened::wall(uint32_t number)
{
    return entry(kWalls, number);
}

bool Opened::partition(uint32_t number)
{
    return std::binary_search(std::begin(kPartitions), std::end(kPartitions), number);
}
