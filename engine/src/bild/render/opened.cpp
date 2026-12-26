#include "render/opened.h"

#include <algorithm>
#include <compare>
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
