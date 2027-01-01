// The doors of the houses (houses.h).
#include "game/houses.h"
#include "game/creatures.h"
#include "sacred/engine.h"
#include "sig.h"

#include <windows.h>

using namespace Sacred;

namespace
{
    // By value, as the game passes it: the sixteen bytes at +0x18 of an object.
    struct Spot
    {
        uint32_t sector;
        int32_t x, y;
        uint32_t floor;
    };
    static_assert(sizeof(Spot) == 0x10);

    Cdecl<uint32_t(Spot from, uint32_t but)> g_near{};
    Thiscall<uint8_t(void* types, uint32_t type, int32_t* x, int32_t* y, uint32_t outside)> g_beside{};
    Global<uint8_t> g_event{};
    Global<uint8_t*> g_types{};

    const Sig::Entry kSigs[] = {
        {"the nearest door", "83 EC 10 A1 ?? ?? ?? ?? 53 55 56 8B 08 57 8B 7C 24 24 C7 44 24 10 00 00 00 00 81 E7 FF FF 00 00", 0, Sig::Take::Match, &g_near},   // 004EE300
        {"a door's two sides", "55 8B 6C 24 08 85 ED 0F 8E ?? ?? ?? ?? 81 FD 60 7E 00 00", 0, Sig::Take::Match, &g_beside},                                      // 0043B290
        {"g_pTypeManager", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_types},                                                  // 00AAB5E4
        {"an object's event", "8B 4C 24 44 C7 00 ?? ?? ?? ?? 89 50 40 89 48 44 C2 44 00", 6, Sig::Take::Abs32, &g_event},                                        // 008908AC
    };

    cObject* object(uint32_t id)
    {
        cObjectManager* const objects = cObjectManager::instance();
        cObject* const o = id && objects ? objects->object(id) : nullptr;
        return o && o->id == id && !(Creatures::at<uint32_t>(o, Creatures::kFlags) & Creatures::kGone) ? o : nullptr;
    }

    // What the map keeps of a thing that stands still: 16 bytes, of which the word at +0xA says whether a door is open (1) or locked (0x8000).
    constexpr size_t kRecord = 0x34, kRecords = 0x268, kState = 0xA;
    const uint8_t* record(const cObject* o)
    {
        const uint8_t* const map = Creatures::at<const uint8_t*>(cObjectManager::instance(), 0);
        const uint32_t which = Creatures::at<uint32_t>(o, kRecord);
        const uint8_t* const first = map ? Creatures::at<const uint8_t*>(map, kRecords) : nullptr;
        const uint8_t* const last = map ? Creatures::at<const uint8_t*>(map, kRecords + 4) : nullptr;
        return which && first && which < static_cast<uint32_t>(last - first) / 16u ? first + 16u * which : nullptr;
    }

    bool deliver(cObject* o, const uint32_t (&event)[18])
    {
        __try
        {
            using Handler = uint32_t(__fastcall*)(cObject* self, void* edx, const void* event);
            (*reinterpret_cast<Handler* const*>(o))[6](o, nullptr, event);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }
}

bool Houses::install()
{
    static const bool s_found = Sig::resolve(kSigs) == 0;
    return s_found;
}

uint32_t Houses::doorNear(const cObject* who)
{
    const Spot from = Creatures::at<Spot>(who, 0x18);
    return g_near(from, 0);
}

bool Houses::door(uint32_t id)
{
    const cObject* const o = object(id);
    return o && record(o);
}

bool Houses::open(uint32_t id)
{
    const cObject* const o = object(id);
    const uint8_t* const r = o ? record(o) : nullptr;
    return r && (r[kState] & 1);
}

void Houses::set(uint32_t id, bool open, uint32_t who)
{
    cObject* const o = object(id);
    const uint8_t* const r = o ? record(o) : nullptr;
    if (!r || (r[kState + 1] & 0x80) || ((r[kState] & 1) != 0) == open)
    {
        return;
    }
    uint32_t event[18] = {static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&*g_event)), open ? 1u : 2u, who, id};
    deliver(o, event);
}

bool Houses::beside(uint32_t id, bool inside, int32_t& x, int32_t& y)
{
    const cObject* const o = object(id);
    void* const types = *g_types;
    int32_t right = 0, down = 0;
    if (!o || !types || !(g_beside(types, o->type, &right, &down, inside ? 0 : 1) & 0xFF))
    {
        return false;
    }
    x = o->x + right;
    y = o->y + down;
    return true;
}
