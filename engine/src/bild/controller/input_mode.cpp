#include "input_mode.h"
#include "gamepad.h"
#include "log.h"

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace
{
    std::atomic<bool> g_controller{false};
    std::atomic<int64_t> g_anchor{0};   // screen cursor (x << 32 | y) when the controller took over

    std::atomic<DWORD> g_mouseAt{0};    // when the mouse was moved or clicked last
    std::atomic<int64_t> g_place{0};    // where it was then, or where the game put it

    constexpr int kMoveThreshold = 10;  // pixels
    constexpr DWORD kInHandMs = 1000;

    int64_t pack(POINT p)
    {
        return (static_cast<int64_t>(p.x) << 32) | static_cast<uint32_t>(p.y);
    }

    // Switches; `why` says what for the log (the first switches only: the player may switch all the time).
    void set(bool controller, const char* why)
    {
        static std::atomic<int> logged{0};
        if (g_controller.exchange(controller) == controller)
        {
            return;
        }
        if (logged.fetch_add(1) < 50)
        {
            LOG("Controller: input from the {} ({})", controller ? "controller" : "keyboard and mouse", why);
        }
    }
}

bool InputMode::controller()
{
    return g_controller.load(std::memory_order_relaxed);
}

bool InputMode::mouseInHand()
{
    return GetTickCount() - g_mouseAt.load(std::memory_order_relaxed) < kInHandMs;
}

void InputMode::controllerUsed()
{
    if (!g_controller.load(std::memory_order_relaxed))
    {
        POINT p = {};
        GetCursorPos(&p);
        g_anchor = pack(p);
        set(true, "pad");
    }
}

void InputMode::keyboardUsed(unsigned message, uintptr_t wParam)
{
    if (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST)
    {
        g_mouseAt.store(GetTickCount(), std::memory_order_relaxed);
    }
    if (g_controller.load(std::memory_order_relaxed))
    {
        char why[48];
        std::snprintf(why, sizeof(why), "message %04x, %x", message, static_cast<unsigned>(wParam));
        set(false, why);
        if (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST)
        {
            Gamepad::letGo();
        }
    }
}

void InputMode::mousePlaced(int x, int y)
{
    g_place = pack({x, y});
}

void InputMode::mouseMoved()
{
    POINT p = {};
    if (!GetCursorPos(&p))
    {
        return;
    }
    if (g_place.exchange(pack(p)) != pack(p))      // Windows sends the message without a move too
    {
        g_mouseAt.store(GetTickCount(), std::memory_order_relaxed);
    }
    if (!g_controller.load(std::memory_order_relaxed))
    {
        return;
    }
    const int64_t anchor = g_anchor.load();
    const int ax = static_cast<int>(anchor >> 32), ay = static_cast<int>(static_cast<int32_t>(anchor & 0xFFFFFFFF));
    if (std::abs(p.x - ax) > kMoveThreshold || std::abs(p.y - ay) > kMoveThreshold)
    {
        char why[64];
        std::snprintf(why, sizeof(why), "mouse moved from %d,%d to %ld,%ld", ax, ay, p.x, p.y);
        set(false, why);
        // A mouse that is only knocked while a stick is held gives way again in the next frame. One that goes on is what the player has in
        // hand, whatever the pad says.
        static DWORD s_since = 0;
        static int s_times = 0;
        const DWORD now = GetTickCount();
        if (now - s_since > 2000)
        {
            s_since = now;
            s_times = 0;
        }
        if (++s_times >= 3)
        {
            Gamepad::letGo();
        }
    }
}
