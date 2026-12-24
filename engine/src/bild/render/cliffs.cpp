#include "render/cliffs.h"

#include <vector>

namespace
{
    struct Run
    {
        uint32_t first;
        uint16_t count;
        uint8_t steep;
    };
    constexpr Run kRuns[] = {
#include "render/cliffs.inc"
    };
}

uint8_t Cliffs::steep(uint32_t def)
{
    static const std::vector<uint8_t> table = [] {
        std::vector<uint8_t> t;
        for (const Run& r : kRuns)
        {
            t.resize(r.first, uint8_t(0));
            t.insert(t.end(), r.count, r.steep);
        }
        return t;
    }();
    return def < table.size() ? table[def] : uint8_t(0);
}
