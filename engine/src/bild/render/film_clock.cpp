#include "render/film_clock.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace
{
    std::mutex g_mutex;
    std::atomic<bool> g_any{false};     // there has been a film
    bool g_on = false;
    int64_t g_second = 1, g_step = 0;   // ticks of the counter: a second, a frame of the film
    int64_t g_at = 0, g_since = 0;      // the time of this frame, and the real one when it began
    int64_t g_told = 0;                 // the last one told: it never goes back
    int64_t g_kept = 0;                 // how far the real time is ahead

    int64_t real()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return now.QuadPart;
    }
}

void FilmClock::begin(double rate)
{
    std::scoped_lock lock(g_mutex);
    if (g_on)
    {
        return;
    }
    LARGE_INTEGER second;
    QueryPerformanceFrequency(&second);
    g_second = second.QuadPart;
    g_step = std::llround(static_cast<double>(g_second) / std::max(rate, 1.0));
    g_since = real();
    g_at = g_told = g_since - g_kept;
    g_on = true;
    g_any = true;
}

void FilmClock::frame()
{
    if (!g_any)
    {
        return;
    }
    std::scoped_lock lock(g_mutex);
    if (g_on)
    {
        g_at = std::max(g_at + g_step, g_told);
        g_since = real();
    }
}

void FilmClock::end()
{
    std::scoped_lock lock(g_mutex);
    if (g_on)
    {
        g_kept = real() - std::max(g_at, g_told);
        g_on = false;
    }
}

int64_t FilmClock::counter(int64_t now)
{
    if (!g_any)
    {
        return now;
    }
    std::scoped_lock lock(g_mutex);
    if (!g_on)
    {
        return now - g_kept;
    }
    // Whoever waits in a loop for the time to pass gets out of it after a quarter of a second.
    g_told = std::max(g_told, g_at + std::max<int64_t>(now - g_since - g_second / 4, 0));
    return g_told;
}
