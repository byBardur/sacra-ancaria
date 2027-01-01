#include "perf/sector_list.h"
#include "sacred/world.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <cstdint>
#include <iterator>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr size_t kFirst = 0xB730, kEnd = 0xB734;        // of the list, in the map data: a std::vector of numbers

    using Load = Sector*(__fastcall*)(cMapData* map, void* edx, uint32_t number);
    Load g_origLoad = nullptr;
    uintptr_t g_load = 0;
    const Sig::Entry kSigs[] = {
        {"a sector of the map is read", "83 EC 08 53 8B 5C 24 10 56 8B F1 3B 9E 84 82 00 00 0F 83 ?? ?? ?? ?? 8B 86 40 02 00 00 8B 04 98 85 C0 0F 84 ?? ?? ?? ?? 8B 48 30 55 BD 00 00 01 00 57 "
            "?? ?? 0F 85 ?? ?? ?? ?? 8B 8E 34 B7 00 00 8B BE 30 B7 00 00 2B CF C1 F9 02 83 F9 60", 0, Sig::Take::Match, &g_load},
    };

    void tidy(cMapData* map)
    {
        uint32_t*& first = *reinterpret_cast<uint32_t**>(reinterpret_cast<uint8_t*>(map) + kFirst);
        uint32_t*& end = *reinterpret_cast<uint32_t**>(reinterpret_cast<uint8_t*>(map) + kEnd);
        if (!first || end <= first)
        {
            return;
        }
        thread_local std::vector<uint8_t> s_seen;
        s_seen.assign(map->sectorCount, 0);
        uint32_t* to = first;
        for (const uint32_t* from = first; from != end; ++from)
        {
            const uint32_t n = *from;
            const Sector* const s = n < map->sectorCount ? map->sectors[n] : nullptr;
            if (s && s->flags & Sector::kLoaded && !s_seen[n])
            {
                s_seen[n] = 1;
                *to++ = n;
            }
        }
        static ptrdiff_t s_most = 0;
        if (end - to > s_most)
        {
            s_most = end - to;
            LOG("Sectors: {} of the {} in the list were there twice or not in memory", s_most, end - first);
        }
        end = to;
    }

    Sector* __fastcall hookLoad(cMapData* map, void* edx, uint32_t number)
    {
        const Sector* const s = map->sectors && number < map->sectorCount ? map->sectors[number] : nullptr;
        if (s && !(s->flags & Sector::kLoaded))
        {
            tidy(map);
        }
        return g_origLoad(map, edx, number);
    }
}

void SectorList::install()
{
    if (Sig::resolve(kSigs) || !g_load)
    {
        LOG("Sectors: where the game reads them was not found, its list stays as it is");
        return;
    }
    Patch::hook(g_origLoad, g_load, &hookLoad, "a sector is read");
}
