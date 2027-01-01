#include "render/slopes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <tuple>

namespace
{
    struct Line
    {
        uint16_t drawing;
        int16_t left, right;    // where it meets its foot, from the place of its static
    };
    struct Tree
    {
        int32_t x, y;
        uint16_t drawing;
        int8_t left, right;     // how far down, at both ends of that line
    };

#include "render/slopes.inc"

    const Line* lineOf(uint32_t drawing)
    {
        const Line* const at = std::lower_bound(std::begin(kLines), std::end(kLines), drawing, [](const Line& a, uint32_t b) { return a.drawing < b; });
        return at != std::end(kLines) && at->drawing == drawing ? at : nullptr;
    }
}

bool Slopes::of(uint32_t drawing, int32_t x, int32_t y, Shift& shift)
{
    const Line* const line = drawing <= std::prev(std::end(kLines))->drawing ? lineOf(drawing) : nullptr;
    if (!line)
    {
        return false;
    }
    const auto key = [](const Tree& t) { return std::tuple(t.x, t.y, static_cast<uint32_t>(t.drawing)); };
    const std::tuple wanted(x, y, drawing);
    const Tree* const at = std::lower_bound(std::begin(kTrees), std::end(kTrees), wanted, [&](const Tree& a, const auto& b) { return key(a) < b; });
    if (at == std::end(kTrees) || key(*at) != wanted)
    {
        return false;
    }
    // Down by whole pixels, for the drawing to stay as sharp as it is.
    shift.down = std::round(0.5f * static_cast<float>(at->left + at->right));
    shift.lean = static_cast<float>(at->right - at->left) / static_cast<float>(std::max(line->right - line->left, 1));
    shift.middle = 0.5f * static_cast<float>(line->left + line->right);
    return true;
}
