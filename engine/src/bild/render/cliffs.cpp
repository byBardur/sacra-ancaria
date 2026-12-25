#include "render/cliffs.h"

#include <algorithm>
#include <span>
#include <vector>

namespace
{
    struct Run
    {
        uint32_t first;
        uint16_t count;
        uint8_t value;
    };
    constexpr Run kSteep[] = {
#include "render/cliffs.inc"
    };
    constexpr Run kGloss[] = {
#include "render/gloss.inc"
    };
    constexpr uint8_t kUsualGloss = 5;      // of the definitions gloss.inc does not list
    constexpr uint8_t kLightness[] = {
#include "render/lightness.inc"
    };

    // A value for every definition up to the last one listed; `usual` for those between the runs.
    std::vector<uint8_t> spread(std::span<const Run> runs, uint8_t usual)
    {
        std::vector<uint8_t> t;
        for (const Run& r : runs)
        {
            t.resize(r.first, usual);
            t.insert(t.end(), r.count, r.value);
        }
        return t;
    }
}

uint8_t Cliffs::steep(uint32_t def)
{
    static const std::vector<uint8_t> table = spread(kSteep, 0);
    return def < table.size() ? table[def] : uint8_t(0);
}

uint8_t Cliffs::gloss(uint32_t def)
{
    static const std::vector<uint8_t> table = spread(kGloss, kUsualGloss);
    return std::max(def < table.size() ? table[def] : kUsualGloss, uint8_t(1));
}

uint8_t Cliffs::lightness(uint32_t def) { return def < std::size(kLightness) ? kLightness[def] : uint8_t(0); }
