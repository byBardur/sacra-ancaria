#include "room.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <new>

namespace
{
    constexpr int64_t kGame = 320 << 20;        // what the streaming leaves to the game, its driver and the light

    std::atomic<void (*)()> g_giveBack{nullptr};
    std::atomic<uint32_t> g_full{0};

    void onFull()
    {
        thread_local uint64_t s_until = 0, s_again = 0;
        const uint64_t now = GetTickCount64();
        if (now >= s_again)     // if waiting was of no use it is not tried again at once: who asks may have another way
        {
            s_until = now + 1500;
            s_again = now + 6000;
            ++g_full;
        }
        if (now >= s_until)
        {
            throw std::bad_alloc();
        }
        if (void (*const giveBack)() = g_giveBack.load(std::memory_order_acquire))
        {
            giveBack();
        }
        Sleep(5);
    }
}

int64_t Room::left()
{
    MEMORYSTATUSEX m = {};
    m.dwLength = sizeof(m);
    return GlobalMemoryStatusEx(&m) ? static_cast<int64_t>(m.ullAvailVirtual) : INT64_MAX;
}

int64_t Room::share(int64_t least, int64_t most, int64_t parts)
{
    return std::clamp((left() - kGame) / parts, least, most);
}

void Room::install(void (*giveBack)())
{
    g_giveBack.store(giveBack, std::memory_order_release);
    std::set_new_handler(&onFull);
}

uint32_t Room::timesFull()
{
    return g_full.load(std::memory_order_relaxed);
}
