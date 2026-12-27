#include "pointer.h"
#include "controller/controller.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/context.h"
#include "display/focus.h"
#include "display/window_fit.h"
#include "overlay/overlay.h"
#include "perf/texture_loader.h"
#include "sacred/mouse.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui_canvas.h"
#include "log.h"

#include <imgui.h>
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
    CursorImage g_over{};               // the game's last one while a page of the overlay lies over its picture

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
    struct Cut
    {
        SIZE size;
        POINT point;
        std::vector<uint8_t> color;     // blue, green, red, alpha
    };

    bool cutOut(const DDrawRhi::AncariaPack::Picture& picture, const CursorImage& image, float scale, Cut& result)
    {
        std::vector<uint8_t> color;
        const bool there = DDrawRhi::AncariaPack::read(picture, color, nullptr);
        DDrawRhi::AncariaPack::unblock(picture, color);
        if (!there || color.size() < size_t(picture.width) * picture.height * 4)
        {
            return false;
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
        result.size = {cut.right - cut.left, cut.bottom - cut.top};
        result.point = {px - cut.left, py - cut.top};
        result.color.resize(size_t(result.size.cx) * result.size.cy * 4);
        uint8_t* out = result.color.data();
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
        return true;
    }

    HCURSOR make(const DDrawRhi::AncariaPack::Picture& picture, const CursorImage& image, float scale, SIZE& size)
    {
        Cut cut;
        if (!cutOut(picture, image, scale, cut))
        {
            return nullptr;
        }
        size = cut.size;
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
            std::ranges::copy(cut.color, static_cast<uint8_t*>(bits));
            ICONINFO info = {FALSE, DWORD(cut.point.x), DWORD(cut.point.y), mask, sheet};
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

    // ---- Is it there? ----
    //
    // What was handed to Windows is not always on the screen: after a touch or a pen Windows shows none, and other programs hide it or count
    // ShowCursor down. It is told again for a while; then the game draws the pointer, until its window comes to the front the next time.
    constexpr DWORD kLookMs = 50, kTellMs = 100, kGiveUpMs = 600;
    enum class Drawn : uint8_t { No, Touched, Hidden };     // by the game, and why
    std::atomic<Drawn> g_drawn{Drawn::No};

    std::string programOf(HWND window)
    {
        DWORD id = 0;
        GetWindowThreadProcessId(window, &id);
        char path[MAX_PATH] = {}, kind[64] = {};
        DWORD size = MAX_PATH;
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id))
        {
            if (!QueryFullProcessImageNameA(process, 0, path, &size))
            {
                path[0] = 0;
            }
            CloseHandle(process);
        }
        GetClassNameA(window, kind, sizeof(kind));
        const std::string whole = path;
        return (whole.empty() ? "process " + std::to_string(id) : whole.substr(whole.find_last_of('\\') + 1)) + " (" + kind + ")";
    }

    // Once a frame, with the lock.
    void look()
    {
        static DWORD s_looked = 0, s_since = 0, s_told = 0, s_other = 0;
        static bool s_front = false, s_said = false, s_otherSaid = false;
        const DWORD now = GetTickCount();
        if (now - s_looked < kLookMs)
        {
            return;
        }
        s_looked = now;
        HWND window = Focus::window();
        const bool front = window && GetForegroundWindow() == window;
        if (front && !s_front && g_drawn == Drawn::Hidden)
        {
            g_drawn = Drawn::No;
        }
        s_front = front;
        POINT at = {};
        CURSORINFO info = {};
        info.cbSize = sizeof(info);
        if (!front || !GetCursorPos(&at) || !GetCursorInfo(&info))
        {
            s_since = s_other = 0;
            return;
        }
        if (g_drawn == Drawn::Touched)
        {
            if (!(info.flags & CURSOR_SUPPRESSED))
            {
                g_drawn = Drawn::No;
            }
            return;
        }
        if (g_drawn != Drawn::No || !g_shown)
        {
            s_since = s_other = 0;
            return;
        }
        if (HWND over = WindowFromPoint(at); over != window)
        {
            // Another monitor, or something lies over the game and takes the mouse for itself.
            RECT rect = {};
            if (over && GetWindowRect(window, &rect) && PtInRect(&rect, at) && !s_otherSaid)
            {
                s_other = s_other ? s_other : now;
                if (now - s_other > 1000)
                {
                    s_otherSaid = true;
                    LOG("Pointer: a window of {} lies over the game's and has the mouse", programOf(GetAncestor(over, GA_ROOT)));
                }
            }
            s_since = 0;
            return;
        }
        s_other = 0;
        if ((info.flags & CURSOR_SHOWING) && info.hCursor)
        {
            s_since = 0;
            if (!s_said)
            {
                s_said = true;
                LOG("Pointer: Windows shows it, at {},{} of the desktop", at.x, at.y);
            }
            return;
        }
        if (!s_since)
        {
            s_since = now;
            s_told = 0;
        }
        const bool touched = info.flags & CURSOR_SUPPRESSED;
        if (now - s_since > kGiveUpMs || touched)
        {
            g_drawn = touched ? Drawn::Touched : Drawn::Hidden;
            s_since = 0;
            static int s_logged = 0;
            if (s_logged++ < 10)
            {
                LOG("Pointer: Windows shows none ({}): the game draws it", touched ? "a touch or a pen was the last to be used"
                    : "flags " + std::to_string(info.flags) + (info.hCursor ? ", one is set" : ", none is set"));
            }
        }
        else if (now - s_told > kTellMs)
        {
            s_told = now;
            tellWindow();
        }
    }
}

bool Pointer::show(const cMouse& mouse)
{
    const auto* image = static_cast<const CursorImage*>(mouse.cursorImage);
    if (image && !(image->flags & CursorImage::Item) && Overlay::isOpen())
    {
        std::scoped_lock lock(g_mutex);
        g_over = *image;
    }
    POINT controller;
    // Without the game's window nobody would tell Windows which one to show, nor notice that there is none.
    if (!Config::ui.hardwareCursor || !Config::ddraw.nvrhi || !Focus::window() || g_drawn != Drawn::No || !image || image->flags & CursorImage::Item || mouse.heldItem ||
        Controller::cursor(controller) || (Overlay::isOpen() && !Overlay::gamePointer()))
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

bool Pointer::drawOver()
{
    static nvrhi::TextureHandle s_picture;
    static uint32_t s_of = 0;
    static float s_scale = 0.0f;
    static ImVec2 s_size, s_point;
    CursorImage image;
    {
        std::scoped_lock lock(g_mutex);
        image = g_over;
    }
    if (!Config::ddraw.nvrhi || !image.texture)
    {
        return false;
    }
    if (const float scale = UiCanvas::gameScale(); image.texture != s_of || scale != s_scale)
    {
        s_of = image.texture;
        s_scale = scale;
        DDrawRhi::Context::forget(s_picture);
        s_picture = nullptr;
        const DDrawRhi::AncariaPack::Picture* picture = TextureLoader::picture(image.texture);
        if (Cut cut; picture && cutOut(*picture, image, scale, cut))
        {
            s_size = {float(cut.size.cx), float(cut.size.cy)};
            s_point = {float(cut.point.x), float(cut.point.y)};
            DDrawRhi::Anc::Picture plain;
            plain.format = nvrhi::Format::BGRA8_UNORM;
            plain.levels.push_back({uint32_t(cut.size.cx), uint32_t(cut.size.cy), size_t(cut.size.cx) * 4, 0});
            plain.data = std::move(cut.color);
            s_picture = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), plain, "pointer over a page");
        }
    }
    if (!s_picture)
    {
        return false;
    }
    if (ImGui::IsMousePosValid())
    {
        const ImVec2 at(ImGui::GetIO().MousePos.x - s_point.x, ImGui::GetIO().MousePos.y - s_point.y);
        ImGui::GetForegroundDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(s_picture.Get()))), at,
            ImVec2(at.x + s_size.x, at.y + s_size.y));
    }
    return true;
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
    look();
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
        if (!GetCursorInfo(&info) || !(info.flags & (CURSOR_SHOWING | CURSOR_SUPPRESSED)))
        {
            for (int i = 0; i < 256 && ShowCursor(TRUE) < 0; ++i)
            {
            }
        }
    }
    SetCursor(Config::debug.noPointer ? nullptr : cursor);
    return true;
}
