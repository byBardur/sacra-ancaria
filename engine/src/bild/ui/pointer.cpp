#include "pointer.h"
#include "controller/controller.h"
#include "ddrawrhi/ancaria_pack.h"
#include "display/focus.h"
#include "display/window_fit.h"
#include "overlay/overlay.h"
#include "perf/texture_loader.h"
#include "sacred/mouse.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"
#include "ui_canvas.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
    using namespace Sacred;

    // What cMouse::cursorImage points to (made by ENG 006546E0, drawn by 006548A0): a picture of 64x64 whose corner goes to the mouse's
    // position plus the offset.
    struct CursorImage
    {
        enum : uint16_t { Item = 2 };   // an item, drawn as a model
        uint16_t flags;
        int16_t x, y;
        int16_t width, height;          // 0: 64
        uint16_t _0A;
        uint32_t texture;
        float u0, v0, u1, v1;
    };
    static_assert(offsetof(CursorImage, texture) == 0x0C && offsetof(CursorImage, u0) == 0x10);

    struct Made
    {
        uint32_t texture;
        int16_t x, y;
        HCURSOR cursor;                 // null: the packs do not have it, or Windows would not make it
        bool ready;                     // false: being made on a thread of its own
    };

    std::mutex g_mutex;                 // the menus draw on one thread, the world on another
    std::vector<Made> g_made;           // for g_scale
    float g_scale = 0.0f;
    HCURSOR g_next = nullptr;           // of the frame being drawn
    HCURSOR g_last = nullptr;           // the last one a frame was given
    bool g_used = false;                // Windows has shown one: from then on the window's cursor is ours
    std::atomic<HCURSOR> g_shown{nullptr};
    std::atomic<bool> g_ours{false};

    const std::array<float, 256> g_linear = []
    {
        std::array<float, 256> table;
        for (int v = 0; v < 256; ++v)
        {
            const float c = v / 255.0f;
            table[v] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return table;
    }();

    uint8_t encoded(float v)
    {
        v = std::clamp(v, 0.0f, 1.0f);
        return static_cast<uint8_t>((v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f) * 255.0f + 0.5f);
    }

    // One axis of the picture from `from` to `to` samples (four floats each, `lines` rows): Lanczos, as wide as the reduction wants.
    std::vector<float> resampled(const std::vector<float>& in, int from, int to, int lines, bool rows)
    {
        std::vector<float> out(size_t(to) * lines * 4);
        const float ratio = float(from) / to, wide = std::max(ratio, 1.0f), reach = 3.0f * wide;
        const auto lanczos = [](float x)
        {
            x = std::abs(x) * 3.14159265f;
            return x < 1e-4f ? 1.0f : x >= 3.0f * 3.14159265f ? 0.0f : 3.0f * std::sin(x) * std::sin(x / 3.0f) / (x * x);
        };
        for (int i = 0; i < to; ++i)
        {
            const float center = (i + 0.5f) * ratio;
            const int first = std::max(0, int(std::floor(center - reach))), last = std::min(from - 1, int(std::ceil(center + reach)));
            float sum = 0.0f;
            for (int s = first; s <= last; ++s)
            {
                sum += lanczos((s + 0.5f - center) / wide);
            }
            for (int s = first; s <= last; ++s)
            {
                const float w = lanczos((s + 0.5f - center) / wide) / sum;
                for (int l = 0; l < lines; ++l)
                {
                    const float* a = &in[(rows ? size_t(l) * from + s : size_t(s) * lines + l) * 4];
                    float* b = &out[(rows ? size_t(l) * to + i : size_t(i) * lines + l) * 4];
                    for (int c = 0; c < 4; ++c)
                    {
                        b[c] += a[c] * w;
                    }
                }
            }
        }
        return out;
    }

    // The picture at the size the interface has on the screen, cut to what is painted and to the point.
    HCURSOR make(const DDrawRhi::AncariaPack::Picture& picture, const CursorImage& image, float scale, SIZE& size)
    {
        std::vector<uint8_t> color;
        if (!DDrawRhi::AncariaPack::read(picture, color, nullptr) || color.size() < size_t(picture.width) * picture.height * 4)
        {
            return nullptr;
        }
        const int w = picture.width, h = picture.height;
        const int tw = std::max(1, int(std::lround((image.width ? image.width : 64) * scale)));
        const int th = std::max(1, int(std::lround((image.height ? image.height : 64) * scale)));
        std::vector<float> f(size_t(w) * h * 4);
        for (size_t i = 0; i < size_t(w) * h; ++i)
        {
            const float a = color[i * 4 + 3] / 255.0f;
            for (int c = 0; c < 3; ++c)
            {
                f[i * 4 + c] = g_linear[color[i * 4 + c]] * a;
            }
            f[i * 4 + 3] = a;
        }
        f = resampled(resampled(f, w, tw, h, true), h, th, tw, false);
        // The point, from the picture's corner.
        const int px = std::clamp(int(std::lround(-image.x * scale)), 0, tw - 1), py = std::clamp(int(std::lround(-image.y * scale)), 0, th - 1);
        RECT cut = {px, py, px + 1, py + 1};
        for (int y = 0; y < th; ++y)
        {
            for (int x = 0; x < tw; ++x)
            {
                if (f[(size_t(y) * tw + x) * 4 + 3] > 0.004f)
                {
                    cut = {std::min<LONG>(cut.left, x), std::min<LONG>(cut.top, y), std::max<LONG>(cut.right, x + 1), std::max<LONG>(cut.bottom, y + 1)};
                }
            }
        }
        size = {cut.right - cut.left, cut.bottom - cut.top};
        BITMAPV5HEADER bmi = {};
        bmi.bV5Size = sizeof(bmi);
        bmi.bV5Width = size.cx;
        bmi.bV5Height = -size.cy;
        bmi.bV5Planes = 1;
        bmi.bV5BitCount = 32;
        bmi.bV5Compression = BI_BITFIELDS;
        bmi.bV5RedMask = 0x00FF0000;
        bmi.bV5GreenMask = 0x0000FF00;
        bmi.bV5BlueMask = 0x000000FF;
        bmi.bV5AlphaMask = 0xFF000000;
        void* bits = nullptr;
        HDC dc = GetDC(nullptr);
        HBITMAP sheet = CreateDIBSection(dc, reinterpret_cast<const BITMAPINFO*>(&bmi), DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, dc);
        HBITMAP mask = CreateBitmap(size.cx, size.cy, 1, 1, nullptr);
        HCURSOR cursor = nullptr;
        if (sheet && mask && bits)
        {
            uint8_t* out = static_cast<uint8_t*>(bits);
            for (LONG y = cut.top; y < cut.bottom; ++y)
            {
                for (LONG x = cut.left; x < cut.right; ++x, out += 4)
                {
                    const float* a = &f[(size_t(y) * tw + x) * 4];
                    const float alpha = std::clamp(a[3], 0.0f, 1.0f);
                    for (int c = 0; c < 3; ++c)
                    {
                        out[c] = alpha > 0.002f ? encoded(a[c] / alpha) : 0;
                    }
                    out[3] = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
                }
            }
            ICONINFO info = {FALSE, DWORD(px - cut.left), DWORD(py - cut.top), mask, sheet};
            cursor = static_cast<HCURSOR>(CreateIconIndirect(&info));
        }
        DeleteObject(sheet);
        DeleteObject(mask);
        return cursor;
    }

    void report(const std::string& name, const CursorImage& image, HCURSOR cursor, const SIZE& size)
    {
        LOG("Pointer: {} ({}) {}, its point at {},{} of the picture", name, image.texture,
            cursor ? "shown by Windows, " + std::to_string(size.cx) + "x" + std::to_string(size.cy) : std::string("drawn by the game"), -image.x, -image.y);
    }

    // Several milliseconds of work, a late frame at 120 a second: on a thread of its own, while the pointer before stays for the frame or two it takes.
    // False: no thread to be had.
    bool makeAside(const DDrawRhi::AncariaPack::Picture& picture, const CursorImage& image, float scale, std::string name)
    {
        try
        {
            std::thread([&picture, image, scale, name = std::move(name)]
            {
                SIZE size = {};
                HCURSOR cursor = make(picture, image, scale, size);
                report(name, image, cursor, size);
                std::scoped_lock lock(g_mutex);
                const auto waits = std::ranges::find_if(g_made, [&](const Made& m)
                { return !m.ready && m.texture == image.texture && m.x == image.x && m.y == image.y; });
                if (scale != g_scale || waits == g_made.end())      // the interface has another size by now
                {
                    if (cursor)
                    {
                        DestroyCursor(cursor);
                    }
                    return;
                }
                waits->cursor = cursor;
                waits->ready = true;
            }).detach();
        }
        catch (const std::system_error&)
        {
            return false;
        }
        return true;
    }

    // The window's thread sets it: at the next move of the mouse by itself, here also while the mouse stands still.
    void tellWindow()
    {
        if (HWND window = Focus::window())
        {
            PostMessageA(window, WM_SETCURSOR, reinterpret_cast<WPARAM>(window), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        }
    }
}

bool Pointer::show(const cMouse& mouse)
{
    const auto* image = static_cast<const CursorImage*>(mouse.cursorImage);
    POINT controller;
    if (!Config::ui.hardwareCursor || !Config::ddraw.nvrhi || !image || image->flags & CursorImage::Item || mouse.heldItem || Controller::cursor(controller) ||
        (Overlay::isOpen() && !Overlay::gamePointer()))
    {
        return false;
    }
    // As large as the interface is on the screen; while a window is pulled larger or smaller, in steps.
    const float shown = WindowFit::scale();
    const float scale = UiCanvas::gameScale() * (shown == 1.0f ? 1.0f : std::max(std::round(shown * 16.0f), 4.0f) / 16.0f);
    std::scoped_lock lock(g_mutex);
    if (scale != g_scale)
    {
        for (const Made& m : g_made)
        {
            if (m.cursor && m.cursor != g_shown && m.cursor != g_next && m.cursor != g_last)
            {
                DestroyCursor(m.cursor);
            }
        }
        g_made.clear();
        g_scale = scale;
    }
    const auto known = std::ranges::find_if(g_made, [&](const Made& m) { return m.texture == image->texture && m.x == image->x && m.y == image->y; });
    HCURSOR cursor = nullptr;
    if (known != g_made.end())
    {
        cursor = known->ready ? known->cursor : g_last;
    }
    else
    {
        const std::string name(TextureLoader::name(image->texture));
        const DDrawRhi::AncariaPack::Picture* picture = TextureLoader::picture(image->texture);
        if (picture && g_last && makeAside(*picture, *image, scale, name))
        {
            cursor = g_last;
            g_made.push_back({image->texture, image->x, image->y, nullptr, false});     // the thread waits for the lock this holds
        }
        else
        {
            SIZE size = {};
            cursor = picture ? make(*picture, *image, scale, size) : nullptr;
            g_made.push_back({image->texture, image->x, image->y, cursor, true});
            report(name, *image, cursor, size);
        }
    }
    if (!cursor)
    {
        return false;
    }
    g_next = g_last = cursor;
    return true;
}

bool Pointer::shown()
{
    return g_ours && g_shown.load() != nullptr;
}

void Pointer::endFrame()
{
    std::scoped_lock lock(g_mutex);
    if (!g_next && !g_used)
    {
        return;
    }
    g_used = true;
    g_ours = true;
    if (g_shown.exchange(g_next) != g_next)
    {
        tellWindow();
    }
    g_next = nullptr;
}

bool Pointer::setCursor()
{
    if (!g_ours)
    {
        return false;
    }
    HCURSOR cursor = g_shown;
    if (cursor)
    {
        // The game keeps the Windows cursor from showing; the count is this thread's.
        CURSORINFO info = {};
        info.cbSize = sizeof(info);
        if (GetCursorInfo(&info) && !(info.flags & CURSOR_SHOWING))
        {
            for (int i = 0; i < 64 && ShowCursor(TRUE) < 0; ++i)
            {
            }
        }
    }
    SetCursor(cursor);
    return true;
}
