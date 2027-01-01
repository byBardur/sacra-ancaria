#include "engine/thread_flags.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"

#include <cstdint>
#include <cstring>

namespace
{
    using namespace Sacred;

    // The menus' thread (cUI_Manager +0x28) and the world's (cEngine +0x4A, its clock's +0x4B) share a byte with whoever stops them: bit 0 "run", bit 1
    // "I am over". The one that waits clears bit 0 again on every turn of its wait: it reads the byte, changes it and writes it back. When the other's
    // "I am over" falls between the read and the write, it is written over, and the wait never ends: the loading screen stays at 100%. One
    // processor took turns and hardly ever stopped there; with several the two are at it at the same time.
    //
    // `mov r8, [object + field]; and|or r8, mask; mov [object + field], r8` becomes one locked instruction. The game uses r8 for nothing else after any
    // of them. Returns how many bytes it is long, 0 if there is something else at `at`.
    size_t inOnePiece(uintptr_t at, uint8_t field)
    {
        const auto* const p = reinterpret_cast<const uint8_t*>(at);
        if (p[0] != 0x8A || (p[1] & 0xC0) != 0x40 || (p[1] & 0x20) || (p[1] & 7) == 4 || p[2] != field)
        {
            return 0;
        }
        const uint8_t low = p[1] >> 3 & 3, object = p[1] & 7;
        size_t size = 0;
        bool clears = false;
        if (low == 0 && (p[3] == 0x24 || p[3] == 0x0C))
        {
            clears = p[3] == 0x24;
            size = 5;
        }
        else if (p[3] == 0x80 && (p[4] == (0xE0 | low) || p[4] == (0xC8 | low)))
        {
            clears = p[4] == (0xE0 | low);
            size = 6;
        }
        else
        {
            return 0;
        }
        if (p[size] != 0x88 || p[size + 1] != p[1] || p[size + 2] != field)
        {
            return 0;
        }
        const uint8_t mask = p[size - 1];
        size += 3;
        uint8_t code[9];
        std::memset(code, 0x90, sizeof(code));
        code[0] = 0xF0;
        code[1] = 0x80;
        code[2] = static_cast<uint8_t>(0x40 | (clears ? 4 : 1) << 3 | object);
        code[3] = field;
        code[4] = mask;
        return Patch::write(at, code, size) ? size : 0;
    }

    int between(uintptr_t from, uintptr_t to, uint8_t field)
    {
        int count = 0;
        while (from < to)
        {
            const size_t size = inOnePiece(from, field);
            count += size != 0;
            from += size ? size : 1;
        }
        return count;
    }
}

void ThreadFlags::install()
{
    int menus = 0, world = 0;
    if (const uintptr_t loop = Addr::menuLoopSleepJump)     // in cUI_Manager::runThread, in the middle of the class
    {
        menus = between(loop - 0x700, loop + 0x2D00, 0x28);
    }
    if (const uintptr_t run = Addr::cEngine_renderThreadRun.address)
    {
        world = between(run - 0x1000, run + 0x1000, 0x4A) + between(run - 0x1000, run + 0x1000, 0x4B);
    }
    LOG("Thread flags: {} of the menus' and {} of the world's written in one piece", menus, world);
}
