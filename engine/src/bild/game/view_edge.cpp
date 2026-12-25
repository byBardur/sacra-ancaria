#include "log.h"
#include "game/view_edge.h"
#include "sacred/world.h"
#include "patch.h"
#include "sig.h"

#include <cstdint>
#include <cstdlib>
#include <iterator>

namespace
{
    using namespace Sacred;

    // Where the view looks for the sector under its middle: `mov ecx, [esi+4]; call` ... `mov [esi+8], eax` (ENG 0062ABEC).
    uintptr_t g_look = 0;
    const Sig::Entry kSigs[] = {
        {"the view's sector", "8B 4E 04 E8 ?? ?? ?? ?? 89 46 08 EB 15 8B 56 14 8B 46 18 89 56 1C 89 46 20 6A 01", 0, Sig::Take::Match, &g_look},
    };

    // A place of the map as the game asks for it: which sector (0: not known), tile column and row.
    struct Place
    {
        uint16_t sector, _02;
        int32_t column, row;
        uint8_t _0c[8];
    };
    using Look = void*(__fastcall*)(cMapData* map, void* edx, Place* place);
    Look g_origLook = nullptr;

    cWorldView* g_view = nullptr;
    int32_t g_x = 0, g_y = 0;       // where whom it follows stands (and the scroll), before the marks

    int32_t& field(cWorldView* view, size_t offset) { return *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(view) + offset); }

    void* __fastcall hookLook(cMapData* map, void* edx, Place* place)
    {
        void* sector = g_origLook(map, edx, place);
        cWorldView* view = g_view;
        if (!view || view->mapData != map)
        {
            return sector;
        }
        // Seen: the feet inside the picture, and the head too (whoever stands there is a hundred pixels high).
        const int32_t right = g_x - view->cameraX, down = g_y - view->cameraY, halfWidth = field(view, 0x96AB0) / 2, halfHeight = field(view, 0x96AB4) / 2;
        const bool lost = !sector, unseen = std::abs(right) > halfWidth - 24 || down > halfHeight - 24 || down < 100 - halfHeight;
        if (lost || unseen)
        {
            Place there = {0, 0, static_cast<int32_t>((g_y / 24.0 + g_x / 48.0) / 2.0), static_cast<int32_t>((g_y / 24.0 - g_x / 48.0) / 2.0), {}};
            if (void* own = g_origLook(map, edx, &there))
            {
                static int s_said = 0;
                if (s_said < 8)
                {
                    ++s_said;
                    LOG("View: the map's marks took it {} to {}, {}; back to {}, {}", lost ? "out of the world," : "out of the hero's sight,", view->cameraX, view->cameraY, g_x, g_y);
                }
                view->cameraX = view->targetX = g_x;
                view->cameraY = view->targetY = g_y;
                *place = there;
                return own;
            }
            if (lost)
            {
                static int s_lost = 0;
                if (s_lost < 8)
                {
                    ++s_lost;
                    LOG("View: no sector at {}, {} (tile {}, {}), nor where whom it follows stands: {}, {} (tile {}, {})", view->cameraX, view->cameraY, place->column, place->row,
                        g_x, g_y, there.column, there.row);
                }
                return *reinterpret_cast<void**>(&view->_08);       // the sector it had
            }
        }
        return sector;
    }
}

void ViewEdge::install()
{
    if (Sig::resolve(kSigs) || !g_look)
    {
        LOG("View: the game's look for its sector was not found, left alone");
        return;
    }
    const uintptr_t call = g_look + 3;
    g_origLook = reinterpret_cast<Look>(call + 5 + *reinterpret_cast<const int32_t*>(call + 1));
    if (!Patch::redirectCall(call, reinterpret_cast<const void*>(&hookLook)))
    {
        LOG("View: the game's look for its sector is not as expected, left alone");
    }
}

void ViewEdge::beginFrame(cWorldView* view)
{
    // Whole pixels, even ones beyond a zoom of 1: as the game does.
    const int32_t odd = view->zoom > 1.0f ? 1 : 0;
    g_view = view;
    g_x = view->targetX + (view->targetX & odd);
    g_y = view->targetY + (view->targetY & odd);
}
