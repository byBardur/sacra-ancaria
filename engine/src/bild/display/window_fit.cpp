#include "window_fit.h"
#include "resolution.h"
#include "settings/config/display.h"
#include "patch.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace
{
    using GetCursorPosFn = BOOL(WINAPI*)(LPPOINT);

    GetCursorPosFn g_origGetCursorPos = nullptr;
    HWND g_window = nullptr;
    bool g_fixedSize = false;       // the window's size is not the user's to change

    int roundDiv(int64_t value, int64_t divisor)
    {
        return static_cast<int>((value * 2 + divisor) / (divisor * 2));
    }

    // The picture in the client area; the cursor over it maps to the frame's pixels.
    struct Fit
    {
        POINT origin;       // the client area's on the screen
        SIZE client;
        RECT picture;       // in it
        int gameWidth, gameHeight;

        int width() const { return picture.right - picture.left; }
        int height() const { return picture.bottom - picture.top; }
    };

    bool where(Fit& f)
    {
        HWND window = g_window;
        RECT client = {};
        f.origin = {0, 0};
        if (!window || IsIconic(window) || !GetClientRect(window, &client) || !ClientToScreen(window, &f.origin) || client.right <= 0 || client.bottom <= 0)
        {
            return false;
        }
        f.client = {client.right, client.bottom};
        f.gameWidth = Resolution::width();
        f.gameHeight = Resolution::height();
        f.picture = WindowFit::picture(client.right, client.bottom, f.gameWidth, f.gameHeight);
        return f.width() > 0 && f.height() > 0;
    }

    bool fit(Fit& f)
    {
        return where(f) && (f.picture.left != 0 || f.picture.top != 0 || f.width() != f.gameWidth || f.height() != f.gameHeight);
    }

    // Inside the client area, the black around the picture included, the position stays inside the frame.
    POINT toGame(const Fit& f, POINT client)
    {
        POINT game = {roundDiv(int64_t(client.x - f.picture.left) * f.gameWidth, f.width()), roundDiv(int64_t(client.y - f.picture.top) * f.gameHeight, f.height())};
        if (client.x >= 0 && client.y >= 0 && client.x < f.client.cx && client.y < f.client.cy)
        {
            game.x = std::clamp<LONG>(game.x, 0, f.gameWidth - 1);
            game.y = std::clamp<LONG>(game.y, 0, f.gameHeight - 1);
        }
        return game;
    }

    POINT toClient(const Fit& f, POINT game)
    {
        return {f.picture.left + roundDiv(int64_t(game.x) * f.width(), f.gameWidth), f.picture.top + roundDiv(int64_t(game.y) * f.height(), f.gameHeight)};
    }

    BOOL WINAPI hookGetCursorPos(LPPOINT point)
    {
        const BOOL ok = g_origGetCursorPos(point);
        if (ok && point)
        {
            *point = WindowFit::screenToGame(*point);
        }
        return ok;
    }

    // What the window's frame and caption add to the client area, from its style (its rectangles are the minimized
    // window's while it is restored from there).
    bool overhead(HWND window, int& width, int& height)
    {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        using AdjustForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        static const HMODULE user32 = GetModuleHandleW(L"user32.dll");
        static const auto getDpi = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
        static const auto adjustForDpi = reinterpret_cast<AdjustForDpiFn>(GetProcAddress(user32, "AdjustWindowRectExForDpi"));
        RECT rect = {};
        const DWORD style = static_cast<DWORD>(GetWindowLongA(window, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongA(window, GWL_EXSTYLE));
        if (getDpi && adjustForDpi)
        {
            adjustForDpi(&rect, style, FALSE, exStyle, getDpi(window));
        }
        else
        {
            AdjustWindowRectEx(&rect, style, FALSE, exStyle);
        }
        width = rect.right - rect.left;
        height = rect.bottom - rect.top;
        return true;
    }

    // Client width for a client height of the frame's aspect ratio, and back.
    int widthFor(int height) { return roundDiv(int64_t(height) * Resolution::width(), Resolution::height()); }
    int heightFor(int width) { return roundDiv(int64_t(width) * Resolution::height(), Resolution::width()); }

    // Within a pixel of the frame's aspect ratio.
    bool aspectOk(int clientWidth, int clientHeight)
    {
        return std::abs(heightFor(clientWidth) - clientHeight) <= 1 || std::abs(widthFor(clientHeight) - clientWidth) <= 1;
    }

    void sizing(HWND window, WPARAM edge, RECT& rect)
    {
        int ow = 0, oh = 0;
        if (!overhead(window, ow, oh))
        {
            return;
        }
        const int width = (rect.right - rect.left) - ow;
        const int height = (rect.bottom - rect.top) - oh;
        if (width <= 0 || height <= 0 || aspectOk(width, height))
        {
            return;
        }
        switch (edge)
        {
        case WMSZ_LEFT:
        case WMSZ_RIGHT:
            rect.bottom = rect.top + heightFor(width) + oh;
            break;
        case WMSZ_TOP:
        case WMSZ_BOTTOM:
            rect.right = rect.left + widthFor(height) + ow;
            break;
        case WMSZ_TOPLEFT:
        case WMSZ_TOPRIGHT:
            rect.top = rect.bottom - (heightFor(width) + oh);
            break;
        default:    // the bottom corners
            rect.bottom = rect.top + heightFor(width) + oh;
            break;
        }
    }
}

void WindowFit::install()
{
    g_origGetCursorPos = static_cast<GetCursorPosFn>(
        Patch::iat("USER32.dll", "GetCursorPos", reinterpret_cast<void*>(&hookGetCursorPos)));
    if (!g_origGetCursorPos)
    {
        g_origGetCursorPos = &GetCursorPos;
    }
}

void WindowFit::windowCreated(HWND window, bool fixedSize)
{
    g_window = window;
    g_fixedSize = fixedSize;
}

RECT WindowFit::picture(int clientWidth, int clientHeight, int width, int height)
{
    RECT whole = {0, 0, clientWidth, clientHeight};
    if (width <= 0 || height <= 0 || Config::display.fullscreen == Config::Display::Fullscreen::Stretch)
    {
        return whole;
    }
    const int w = roundDiv(int64_t(clientHeight) * width, height), h = roundDiv(int64_t(clientWidth) * height, width);
    if (std::abs(w - clientWidth) <= 1 || std::abs(h - clientHeight) <= 1)
    {
        return whole;       // the same proportions within a pixel
    }
    if (w < clientWidth)
    {
        whole.left = (clientWidth - w) / 2;
        whole.right = whole.left + w;
    }
    else
    {
        whole.top = (clientHeight - h) / 2;
        whole.bottom = whole.top + h;
    }
    return whole;
}

bool WindowFit::onScreen(RECT& rect)
{
    Fit f;
    if (!where(f))
    {
        return false;
    }
    rect = f.picture;
    OffsetRect(&rect, f.origin.x, f.origin.y);
    return true;
}

bool WindowFit::scaled()
{
    Fit f;
    return fit(f);
}

float WindowFit::scale()
{
    Fit f;
    return fit(f) ? static_cast<float>(f.height()) / static_cast<float>(f.gameHeight) : 1.0f;
}

POINT WindowFit::clientToGame(POINT client)
{
    Fit f;
    return fit(f) ? toGame(f, client) : client;
}

POINT WindowFit::screenToGame(POINT screen)
{
    Fit f;
    if (!fit(f))
    {
        return screen;
    }
    const POINT game = toGame(f, {screen.x - f.origin.x, screen.y - f.origin.y});
    return {f.origin.x + game.x, f.origin.y + game.y};
}

POINT WindowFit::gameToScreen(POINT game)
{
    Fit f;
    if (!fit(f))
    {
        return game;
    }
    const POINT client = toClient(f, {game.x - f.origin.x, game.y - f.origin.y});
    return {f.origin.x + client.x, f.origin.y + client.y};
}

bool WindowFit::message(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    if (window != g_window)
    {
        return false;
    }
    if (g_fixedSize)
    {
        if (message != WM_ERASEBKGND)
        {
            return false;
        }
        result = 1;
        return true;
    }
    switch (message)
    {
    case WM_GETMINMAXINFO:
    {
        // Not smaller than a quarter of the frame (plus the window's frame and caption on top of the client area).
        int ow = 0, oh = 0;
        if (!overhead(window, ow, oh))
        {
            return false;
        }
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = std::max(320, Resolution::width() / 4) + ow;
        info->ptMinTrackSize.y = std::max(240, Resolution::height() / 4) + oh;
        result = 0;
        return true;
    }
    case WM_SIZING:
        sizing(window, wParam, *reinterpret_cast<RECT*>(lParam));
        result = TRUE;
        return true;
    case WM_ERASEBKGND:
        result = 1;     // the picture and the black around it cover the whole client area
        return true;
    default:
        return false;
    }
}
