// What no savegame keeps (left_out.h).
#include "game/left_out.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <initializer_list>

using namespace Sacred;

namespace
{
    uintptr_t g_saves = 0;
    LeftOut::Asked g_who[4] = {};
    Thiscall<void(void* objects, uint32_t id)> g_lift{};
    Thiscall<void(void* objects, uint32_t id, int a, int b, int c)> g_destroy{};

    const Sig::Entry kSigs[] = {
        {"cObjectManager::save's objects", "C7 44 24 38 00 00 00 00 8B 3C AA 85 FF", 8, Sig::Take::Match, &g_saves},                           // 0060236E
        {"cObjectManager takes off a tile", "83 EC 1C 53 55 8B 6C 24 28 56 33 F6 57 3B EE 8B F9 0F 86 E6", 0, Sig::Take::Match, &g_lift},                   // 005FC8B0
        {"cObjectManager::destroy", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 A0 ?? ?? ?? ?? 64 89 25 00 00 00 00 81 EC 88 00 00 00 53 33 DB 55",
            0, Sig::Take::Match, &g_destroy},                                                                                                   // 005FBDB0
    };

    int __stdcall leftOut(uint32_t id)
    {
        for (const LeftOut::Asked who : g_who)
        {
            if (id && who && who(id))
            {
                return 1;
            }
        }
        return 0;
    }

    bool change()
    {
        constexpr uint8_t kBlock[] = {0x8B, 0x3C, 0xAA, 0x85, 0xFF};        // mov edi, [edx+ebp*4]; test edi, edi
        if (Sig::resolve(kSigs) != 0 || !Patch::verify(g_saves, {0x8B, 0x3C, 0xAA, 0x85, 0xFF}))
        {
            return false;
        }
        auto* const code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!code)
        {
            return false;
        }
        uint8_t* to = code;
        const auto emit = [&to](std::initializer_list<uint8_t> bytes) { to = std::copy(bytes.begin(), bytes.end(), to); };
        const auto away = [&to](uintptr_t target) {
            const uint32_t rel = static_cast<uint32_t>(target - (reinterpret_cast<uintptr_t>(to) + 4));
            std::memcpy(to, &rel, 4);
            to += 4;
        };
        emit({0x8B, 0x3C, 0xAA});               // mov edi, [edx+ebp*4]
        emit({0x60, 0x55, 0xE8});               // pushad; push ebp; call leftOut
        away(reinterpret_cast<uintptr_t>(&leftOut));
        emit({0x85, 0xC0, 0x61});               // test eax, eax; popad, which keeps the flags
        emit({0x74, 0x02, 0x33, 0xFF});         // jz +2; xor edi, edi
        emit({0x85, 0xFF, 0xE9});               // test edi, edi; jmp back
        away(g_saves + sizeof(kBlock));
        FlushInstructionCache(GetCurrentProcess(), code, 64);
        uint8_t jump[sizeof(kBlock)] = {0xE9};
        const uint32_t rel = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(code) - (g_saves + sizeof(kBlock)));
        std::memcpy(jump + 1, &rel, 4);
        return Patch::write(g_saves, jump, sizeof(jump));
    }
}

void LeftOut::ask(Asked who)
{
    for (Asked& a : g_who)
    {
        if (!a || a == who)
        {
            a = who;
            return;
        }
    }
    LOG("LeftOut: one more than there is room for");
}

bool LeftOut::install()
{
    static const bool s_done = change();
    return s_done;
}

void LeftOut::take(const cObject* object)
{
    // Off its tile first, as the game does itself: only near the hero would it leave that by itself later, elsewhere it would go on standing there like a statue.
    cObjectManager* const objects = cObjectManager::instance();
    const uint32_t id = object->id;
    g_lift(objects, id);
    g_destroy(objects, id, 1, 0, 0);
}
