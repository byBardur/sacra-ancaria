// The main window in its four ways. The game makes it once, frameless and as large as the screen, and sizes it once (dxDriver7::init); from
// then on it is moved here, on its own thread, by messages posted to it.
//
// "Full" is what an exclusive full screen is to who plays: the monitor goes over to the game's resolution (Windows' own mode change, which
// it takes back by itself should the game die), the window covers it, and losing the foreground puts both away. The frames take the direct
// way to the monitor all the same: a swap chain that covers a monitor needs no exclusive mode of Direct3D's for that any more.

#include "window_mode.h"
#include "monitor.h"
#include "resolution.h"
#include "window_fit.h"
#include "settings/config.h"
#include "settings/config/display.h"
#include "log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <string>

namespace
{
    using Fullscreen = Config::Display::Fullscreen;
    using Frame = Config::Display::Frame;
    using WindowMode::Kind;

    constexpr DWORD kFramedStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    constexpr DWORD kResizableStyle = WS_THICKFRAME | WS_MAXIMIZEBOX;
    // Posted to the window itself, next to WindowFit's (WM_APP + 0x5B3).
    constexpr UINT kChange = WM_APP + 0x5B4;        // the settings say something else
    constexpr UINT kAgain = WM_APP + 0x5B5;         // it is in front again, or the desktop changed under it
    constexpr UINT kAway = WM_APP + 0x5B6;          // another program is in front
    constexpr UINT_PTR kLater = 0x5B4;              // the timer of a change that waits
    constexpr UINT_PTR kSettled = 0x5B5;            // ... and of the desktop's coming to rest after the monitor is back at its resolution

    constexpr UINT kMoved = WM_APP + 0x5B7;         // it is on another monitor

    HWND g_window = nullptr;
    std::atomic<bool> g_framed{false};
    DWORD g_plain = WS_POPUP;                       // the style the game gives it

    bool inFront()
    {
        DWORD process = 0;
        const HWND front = GetForegroundWindow();
        return front && GetWindowThreadProcessId(front, &process) && process == GetCurrentProcessId();
    }

    // What the frame and the caption add around the picture, at the window's DPI.
    RECT frameOf(HWND window)
    {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        using AdjustForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        static const HMODULE user32 = GetModuleHandleW(L"user32.dll");
        static const auto getDpi = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
        static const auto adjustForDpi = reinterpret_cast<AdjustForDpiFn>(GetProcAddress(user32, "AdjustWindowRectExForDpi"));
        const DWORD style = static_cast<DWORD>(GetWindowLongA(window, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongA(window, GWL_EXSTYLE));
        RECT rect = {};
        if (getDpi && adjustForDpi)
        {
            adjustForDpi(&rect, style, FALSE, exStyle, getDpi(window));
        }
        else
        {
            AdjustWindowRectEx(&rect, style, FALSE, exStyle);
        }
        return rect;
    }

    // Windows' dark caption, and corners that cut nothing off the picture (Windows 10 2004, Windows 11; ignored elsewhere).
    void dress(HWND window)
    {
        using SetAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        static const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const auto set = dwm ? reinterpret_cast<SetAttributeFn>(GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
        if (set)
        {
            const BOOL dark = TRUE;
            const DWORD square = 1;
            set(window, 20, &dark, sizeof(dark));
            set(window, 33, &square, sizeof(square));
        }
    }

    // ---- Over the whole screen ----

    // All of it, also where the picture leaves bars at the sides (WindowFit::picture): a window that covers less has the taskbar over it.
    RECT overScreen(HWND window)
    {
        Monitor::follow(window);
        if (Config::display.fullscreen == Fullscreen::Exclusive && inFront())
        {
            Monitor::change(Resolution::width(), Resolution::height());
        }
        return Monitor::area();
    }

    // ---- With a frame ----

    // Where it was left the last time ([Display] Window: the picture's left, top, width and height on the desktop).
    bool leftAt(RECT& picture)
    {
        wchar_t value[64] = {};
        GetPrivateProfileStringW(L"Display", L"Window", L"", value, 64, ConfigFile::path().c_str());
        int x = 0, y = 0, w = 0, h = 0;
        if (swscanf_s(value, L"%d,%d,%d,%d", &x, &y, &w, &h) != 4 || w < 200 || h < 150)
        {
            return false;
        }
        picture = {x, y, x + w, y + h};
        return true;
    }

    void remember(HWND window)
    {
        RECT client = {};
        POINT at = {};
        if (IsIconic(window) || IsZoomed(window) || !GetClientRect(window, &client) || !ClientToScreen(window, &at) || client.right < 200)
        {
            return;
        }
        wchar_t value[64];
        swprintf_s(value, L"%d,%d,%d,%d", static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(client.right), static_cast<int>(client.bottom));
        WritePrivateProfileStringW(L"Display", L"Window", value, ConfigFile::path().c_str());
    }

    // As large as the game's resolution where the desktop has room for it, else as large as it can be; in the middle, or where it was left.
    RECT withFrame(HWND window)
    {
        const int width = Resolution::width(), height = Resolution::height();
        const RECT frame = frameOf(window);
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        const RECT screen = Monitor::chosen().area;
        HMONITOR on = MonitorFromRect(&screen, MONITOR_DEFAULTTONEAREST);
        RECT last = {};
        const bool known = leftAt(last);
        if (known)
        {
            // It may have been moved over to another one.
            const POINT middle = {(last.left + last.right) / 2, (last.top + last.bottom) / 2};
            if (HMONITOR there = MonitorFromPoint(middle, MONITOR_DEFAULTTONULL); there && Config::display.monitor == L"auto")
            {
                on = there;
            }
        }
        if (!GetMonitorInfoW(on, &monitor))
        {
            return {0, 0, width, height};
        }
        const RECT& work = monitor.rcWork;
        const int roomX = work.right - work.left - (frame.right - frame.left), roomY = work.bottom - work.top - (frame.bottom - frame.top);
        const auto fitted = [&](double most) {
            const double k = std::min({most, static_cast<double>(roomX) / width, static_cast<double>(roomY) / height});
            return SIZE{static_cast<LONG>(width * k + 0.5), static_cast<LONG>(height * k + 0.5)};
        };
        SIZE size = fitted(1.0);
        POINT at = {work.left - frame.left + (roomX - size.cx) / 2, work.top - frame.top + (roomY - size.cy) / 2};
        if (known)
        {
            const LONG wide = last.right - last.left;
            if (Config::display.resizable)
            {
                size = fitted(static_cast<double>(wide) / width);
            }
            const bool same = size.cx > wide - 3 && size.cx < wide + 3;     // of another size than it was: in the middle
            at = {work.left - frame.left + (roomX - size.cx) / 2, work.top - frame.top + (roomY - size.cy) / 2};
            if (same)
            {
                at = {std::clamp(last.left, work.left - frame.left, std::max(work.left - frame.left, work.right - frame.right - size.cx)),
                    std::clamp(last.top, work.top - frame.top, std::max(work.top - frame.top, work.bottom - frame.bottom - size.cy))};
            }
        }
        return {at.x + frame.left, at.y + frame.top, at.x + size.cx + frame.right, at.y + size.cy + frame.bottom};
    }

    // An automation run's: at the work area's bottom right, or where -gear-window=WxH+X+Y puts its picture.
    RECT forAutomation(HWND window)
    {
        const RECT frame = frameOf(window);
        MONITORINFO monitor = {};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor);
        const int width = Resolution::width() + frame.right - frame.left, height = Resolution::height() + frame.bottom - frame.top;
        const int left = Config::display.hasPosition ? Config::display.x + frame.left : monitor.rcWork.right - width;
        const int top = Config::display.hasPosition ? Config::display.y + frame.top : monitor.rcWork.bottom - height;
        RECT rect = {left, top, left + width, top + height};
        OffsetRect(&rect, std::max(0L, monitor.rcWork.left - rect.left), std::max(0L, monitor.rcWork.top - rect.top));
        return rect;
    }

    void put(HWND window, UINT flags)
    {
        RECT rect = {};
        if (WindowMode::place(window, rect, flags))
        {
            SetWindowPos(window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, flags | SWP_NOZORDER | SWP_NOOWNERZORDER);
        }
    }

    void change(HWND window)
    {
        const bool restored = Config::display.fullscreen != Fullscreen::Exclusive && Monitor::restore();
        g_framed = WindowMode::wantsFrame();
        const DWORD kept = static_cast<DWORD>(GetWindowLongA(window, GWL_STYLE)) & (WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
        SetWindowLongA(window, GWL_STYLE, static_cast<LONG>((WindowMode::style(g_plain) & ~WS_VISIBLE) | kept));
        WindowFit::windowCreated(window, !g_framed || !Config::display.resizable);
        put(window, SWP_FRAMECHANGED);
        if (restored && g_framed)
        {
            SetTimer(window, kSettled, 500, nullptr);       // Windows moves the windows about once more, after the desktop's size
        }
    }
}

Kind WindowMode::kind()
{
    switch (Config::display.fullscreen)
    {
    case Fullscreen::Exclusive: return Kind::Full;
    case Fullscreen::Fit:
    case Fullscreen::Stretch: return Kind::Borderless;
    case Fullscreen::Off: break;
    }
    return !wantsFrame() ? Kind::Borderless : Config::display.resizable ? Kind::Resizable : Kind::Window;
}

void WindowMode::want(Kind kind, unsigned later)
{
    const bool frame = kind == Kind::Window || kind == Kind::Resizable;
    Config::display.fullscreen = frame ? Fullscreen::Off : kind == Kind::Full ? Fullscreen::Exclusive
        : Config::display.fullscreen == Fullscreen::Stretch ? Fullscreen::Stretch : Fullscreen::Fit;
    Config::display.frame = frame ? Frame::Always : Frame::Auto;
    Config::display.resizable = kind != Kind::Window;
    const wchar_t* ini = ConfigFile::path().c_str();
    WritePrivateProfileStringW(L"Display", L"Fullscreen", std::to_wstring(static_cast<int>(Config::display.fullscreen)).c_str(), ini);
    WritePrivateProfileStringW(L"Display", L"Borderless", frame ? L"0" : L"auto", ini);
    WritePrivateProfileStringW(L"Display", L"Resizable", Config::display.resizable ? L"1" : L"0", ini);
    if (g_window)
    {
        PostMessageW(g_window, kChange, later, 0);
    }
}

bool WindowMode::wantsFrame()
{
    if (Config::display.fullscreen != Fullscreen::Off)
    {
        return false;
    }
    switch (Config::display.frame)
    {
    case Frame::Never: return false;
    case Frame::Always: return true;
    case Frame::Auto: break;
    }
    return Resolution::width() < Monitor::chosen().width || Resolution::height() < Monitor::chosen().height;
}

DWORD WindowMode::style(DWORD original)
{
    g_plain = original & ~WS_VISIBLE;
    if (!wantsFrame())
    {
        return original;
    }
    return (original & WS_VISIBLE) | kFramedStyle | (Config::display.resizable ? kResizableStyle : 0);
}

void WindowMode::created(HWND window)
{
    g_window = window;
    g_framed = wantsFrame();
    dress(window);
    const char* const names[] = {"full screen, the monitor at the game's resolution", "over the whole screen", "with a frame", "with a frame, resizable"};
    LOG("Main window: {}", Config::display.fullscreen == Fullscreen::Off && !g_framed ? "borderless" : names[static_cast<int>(kind())]);
    if (g_framed || Config::display.fullscreen != Fullscreen::Off)
    {
        WindowFit::windowCreated(window, !g_framed || !Config::display.resizable);
    }
}

bool WindowMode::place(HWND window, RECT& rect, UINT& flags)
{
    if (!window || window != g_window || (flags & SWP_NOSIZE))
    {
        return false;
    }
    if (Config::display.fullscreen != Fullscreen::Off)
    {
        rect = overScreen(window);
    }
    else if (g_framed)
    {
        rect = Config::display.automationWindow ? forAutomation(window) : withFrame(window);
        flags |= Config::display.automationWindow ? SWP_NOACTIVATE : 0;
    }
    else
    {
        return false;
    }
    flags &= ~static_cast<UINT>(SWP_NOMOVE);
    static RECT s_last = {};
    if (EqualRect(&rect, &s_last))
    {
        return true;
    }
    s_last = rect;
    LOG("Main window: {}x{} at {},{}{} for the {}x{} picture", rect.right - rect.left, rect.bottom - rect.top, rect.left, rect.top, g_framed ? " with its frame" : "",
        Resolution::width(), Resolution::height());
    return true;
}

bool WindowMode::framed()
{
    return g_framed;
}

bool WindowMode::cursorInside()
{
    if (!g_framed)
    {
        return true;
    }
    POINT p = {};
    RECT client = {};
    return GetCursorPos(&p) && ScreenToClient(g_window, &p) && GetClientRect(g_window, &client) && PtInRect(&client, p);
}

bool WindowMode::message(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    if (window != g_window || Config::display.automationWindow)
    {
        return false;
    }
    const bool over = Config::display.fullscreen != Fullscreen::Off, exclusive = Config::display.fullscreen == Fullscreen::Exclusive;
    switch (message)
    {
    case kChange:
        if (!wParam || !SetTimer(window, kLater, static_cast<UINT>(wParam), nullptr))
        {
            change(window);
        }
        result = 0;
        return true;
    case WM_TIMER:
        if (wParam != kLater && wParam != kSettled)
        {
            return false;
        }
        KillTimer(window, wParam);
        if (wParam == kLater)
        {
            change(window);
        }
        else if (g_framed && !IsIconic(window) && !IsZoomed(window))
        {
            put(window, SWP_NOACTIVATE);
        }
        result = 0;
        return true;
    case kAgain:
        if (over && !IsIconic(window))
        {
            put(window, SWP_NOACTIVATE);
        }
        result = 0;
        return true;
    case kAway:
        if (exclusive && !inFront())
        {
            Monitor::restore();
            ShowWindow(window, SW_MINIMIZE);
        }
        result = 0;
        return true;
    case WM_ACTIVATEAPP:
        if (exclusive)
        {
            PostMessageW(window, wParam ? kAgain : kAway, 0, 0);
        }
        return false;
    case WM_SIZE:
        if (exclusive && wParam == SIZE_RESTORED)
        {
            PostMessageW(window, kAgain, 0, 0);
        }
        return false;
    case WM_DISPLAYCHANGE:
        Monitor::follow(window);
        if (over)
        {
            PostMessageW(window, kAgain, 0, 0);     // the desktop has another size, or the monitor is gone
        }
        return false;
    case WM_WINDOWPOSCHANGED:
        {
            static HMONITOR s_on = nullptr;
            const HMONITOR on = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            if (on != s_on && !IsIconic(window) && reinterpret_cast<const WINDOWPOS*>(lParam)->x > -30000)
            {
                s_on = on;
                PostMessageW(window, kMoved, 0, 0);
            }
        }
        return false;
    case kMoved:
        Monitor::follow(window);        // pulled over to another one, or sent there with Windows' keys
        if (over && !IsIconic(window))
        {
            put(window, SWP_NOACTIVATE);
        }
        result = 0;
        return true;
    case WM_EXITSIZEMOVE:
        if (g_framed)
        {
            remember(window);
        }
        return false;
    case WM_DESTROY:
        Monitor::restore();
        return false;
    case WM_SYSKEYDOWN:
        if (wParam != VK_RETURN || (HIWORD(lParam) & KF_REPEAT))
        {
            return false;
        }
        {
            static Kind s_frame = Kind::Resizable, s_over = Kind::Borderless;
            const Kind now = kind();
            (g_framed ? s_frame : s_over) = now;
            want(g_framed ? s_over : s_frame);
        }
        result = 0;
        return true;
    case WM_SYSCHAR:
        result = 0;
        return wParam == VK_RETURN;
    default:
        return false;
    }
}
