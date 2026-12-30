#include "granny_lock.h"
#include "render/granny_mesh.h"
#include "settings/config/debug.h"
#include "log.h"
#include "patch.h"

#include <windows.h>
#include <atomic>
#include <cstring>
#include <vector>

namespace
{
    constexpr size_t kFunctions = 101;

    volatile uint8_t* g_inside = nullptr;       // Granny's count: 0 or 1 from here on
    std::atomic<uint32_t> g_meetings{0};

    // Most of them are out again in less than a microsecond; one that reads a figure from the disk takes some milliseconds.
    void __cdecl waitForIt()
    {
        g_meetings.fetch_add(1, std::memory_order_relaxed);
        for (uint32_t tries = 0; *g_inside; ++tries)
        {
            if (tries < 2000)
            {
                YieldProcessor();
            }
            else if (tries < 2200)
            {
                SwitchToThread();
            }
            else
            {
                Sleep(1);
            }
        }
    }

    // Called in the middle of Granny's functions: every register stays as it is. What they do at their end, `lock dec byte ptr [count]`, opens it again.
    __declspec(naked) void enter()
    {
        __asm
        {
            push eax
            push ecx
            push edx
        again:
            mov ecx, g_inside
            mov dl, 1
            xor eax, eax
            lock cmpxchg byte ptr [ecx], dl
            jz done
            call waitForIt
            jmp again
        done:
            pop edx
            pop ecx
            pop eax
            ret
        }
    }

    struct Door
    {
        uint8_t* counts;    // lock inc byte ptr [eax]
        uint8_t* waits;     // cmp dword ptr [count], 1; jne back to it
        size_t size;        // ... of that
        uint32_t count;
    };

    // The three ways the compiler wrote it.
    bool door(uint8_t* p, Door& d)
    {
        if (p[0] != 0xF0 || p[1] != 0xFE || p[2] != 0x00)
        {
            return false;
        }
        const bool ebx = p[3] == 0xBB && p[9] == 0x1D, eax = p[3] == 0xB8 && p[9] == 0x05;      // mov reg, 1 and cmp dword ptr [count], reg
        const uint32_t one = 1;
        if ((ebx || eax) && std::memcmp(p + 4, &one, 4) == 0 && p[8] == 0x39 && p[14] == 0x75 && p[15] == 0xF8)
        {
            d = {p, p + 8, 8, 0};
            std::memcpy(&d.count, p + 10, 4);
            return true;
        }
        if (p[3] == 0x83 && p[4] == 0x3D && p[9] == 1 && p[10] == 0x75 && p[11] == 0xF7)
        {
            d = {p, p + 3, 9, 0};
            std::memcpy(&d.count, p + 5, 4);
            return true;
        }
        return false;
    }
}

void GrannyLock::install()
{
    if (!Config::debug.grannyLock)
    {
        LOG("Granny's door: as the game has it ([Debug] GrannyLock=0)");
        return;
    }
    const std::span<uint8_t> code = GrannyMesh::code();
    std::vector<Door> doors;
    bool same = true;
    for (size_t at = 0; at + 16 <= code.size(); ++at)
    {
        Door d;
        if (door(code.data() + at, d))
        {
            same = same && (doors.empty() || d.count == doors.front().count);
            doors.push_back(d);
        }
    }
    if (doors.size() != kFunctions || !same || *reinterpret_cast<const uint32_t*>(doors.front().count) != 0)
    {
        LOG("Granny's door: {} functions instead of {}, it stays as the game has it", doors.size(), kFunctions);
        return;
    }
    g_inside = reinterpret_cast<volatile uint8_t*>(doors.front().count);
    for (const Door& d : doors)
    {
        const uint8_t nothing[3] = {0x90, 0x90, 0x90};
        uint8_t call[9] = {0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90};
        const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&enter) - reinterpret_cast<uintptr_t>(d.waits + 5));
        std::memcpy(call + 1, &rel, sizeof(rel));
        Patch::write(reinterpret_cast<uintptr_t>(d.waits), call, d.size);
        Patch::write(reinterpret_cast<uintptr_t>(d.counts), nothing, sizeof(nothing));
    }
    LOG("Granny's door: its {} functions wait for each other as they should, two threads can't lock each other out", doors.size());
}

uint32_t GrannyLock::meetings()
{
    return g_meetings.load(std::memory_order_relaxed);
}
