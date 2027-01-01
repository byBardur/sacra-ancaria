#include "diag/layout_check.h"
#include "resolution.h"
#include "monitor.h"
#include "engine/build.h"
#include "focus.h"
#include "render/far_tiles.h"
#include "render/menu_pages.h"
#include "render/title_page.h"
#include "render/world_light.h"
#include "ui/ui_canvas.h"
#include "window_mode.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/display.h"
#include "settings/config/render.h"
#include "log.h"
#include "patch.h"
#include "sacred/world.h"
#include "sig.h"

#include <windows.h>
#include <ddraw.h>
#include <intrin.h>
#include <algorithm>
#include <bit>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;

    enum class Kind
    {
        MemW, MemH,                                 // operand -> &screen width/height (float)
        ProjNegW, ProjPosW, ProjNegH, ProjPosH,     // operand -> scaled ortho extent (double)
        ImmPosW, ImmNegW, ImmPosH, ImmNegH,         // float immediate: unzoomed ortho extent
        ImmFW, ImmFH,                               // float immediate: screen width/height
        ImmIW, ImmIH,                               // int immediate: screen width/height
        ImmHalfW, ImmHalfH,                         // int immediate: screen center (was 512/384)
        ImmNegHalfW, ImmNegHalfH,                   // int immediate: minus screen center (was -512/-384)
        MemHalfW, MemHalfH,                         // operand -> &screen center (float, was 512.0/384.0)
        MemCullH, MemCullH2,                        // operand -> &ground-tile cull bottom (float, was 818.0 / 888.0)
        ImmCullW, ImmCullH,                         // int immediate: object cull bounds (was 1024 + 200 / 768 + 200)
        ImmPickLimit,                               // int immediate: max objects in the pick list (was 1000)
        ImmLayerCache,                              // int immediate: tile layer record cache size (was 0x1000)
        MemUnzX, MemUnzY,                           // operand -> &g_unzoomedProjection._11 * 1024/W (._22 * 768/H)
        ImmNear, ImmFar,                            // float immediate: world projection near/far plane (was -600 / 2500)
        MemDepthHalfH, MemDepthNear,                // operand -> &sprite depth constants (was 200.0 = 384 px, 600.0 = -near)
        MemDepthScale, MemDepthBias,                // (was 1/3100 = 1/(far - near), 0.002)
    };

    struct Site
    {
        Kind kind;
        const char* pattern;    // signature of the instruction (tools/sigs/gen_res_sites.py)
        uint16_t offset;        // of the patched operand in the match
        // What the operand holds before patching: immediates the value; memory operands the float bits of the
        // constant they point to (a double for Proj*); MemUnzX/Y the offset into g_unzoomedProjection.
        uint32_t expected;
    };
#include "resolution_sites.inc"

    int g_width = 1024;
    int g_height = 768;

    // Redirect targets for patched memory operands; must live at fixed addresses.
    float g_widthF = 1024.0f;
    float g_heightF = 768.0f;
    float g_halfWF = 512.0f;
    float g_halfHF = 384.0f;
    float g_cullHF = 818.0f;
    float g_cullH2F = 888.0f;
    // g_unzoomedProjection (its _11 and _22) is built from +-267/+-200 and never patched.
    float g_unzXF = 2.0f / 534.0f;
    float g_unzYF = 2.0f / 400.0f;
    double g_projNegW = -267.0;
    double g_projPosW = 267.0;
    double g_projNegH = -200.0;
    double g_projPosH = 200.0;
    double g_near = -600.0;
    double g_far = 2500.0;
    float g_depthHalfHF = 200.0f;
    float g_depthNegNearF = 600.0f;
    float g_depthScaleF = 1.0f / 3100.0f;
    float g_depthBiasF = 0.002f;

    uint32_t floatBits(double v)
    {
        const float f = static_cast<float>(v);
        uint32_t u;
        std::memcpy(&u, &f, 4);
        return u;
    }

    bool inExe(uintptr_t addr, size_t size)
    {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        return addr >= base && addr + size <= base + nt->OptionalHeader.SizeOfImage;
    }

    // The site holds what the table expects: its address came from a signature, so check before patching.
    bool isDepthSite(Kind k)
    {
        return k == Kind::ImmNear || k == Kind::ImmFar || k == Kind::MemDepthHalfH || k == Kind::MemDepthNear ||
            k == Kind::MemDepthScale || k == Kind::MemDepthBias;
    }

    bool holdsExpected(const Site& s, uintptr_t addr)
    {
        uint32_t operand;
        std::memcpy(&operand, reinterpret_cast<const void*>(addr), 4);
        switch (s.kind)
        {
        case Kind::MemUnzX:
        case Kind::MemUnzY:
            return operand == Addr::g_unzoomedProjection + s.expected;
        case Kind::ProjNegW:
        case Kind::ProjPosW:
        case Kind::ProjNegH:
        case Kind::ProjPosH:
            return inExe(operand, 8) && floatBits(*reinterpret_cast<const double*>(operand)) == s.expected;
        case Kind::MemW:
        case Kind::MemH:
        case Kind::MemHalfW:
        case Kind::MemHalfH:
        case Kind::MemCullH:
        case Kind::MemCullH2:
        case Kind::MemDepthHalfH:
        case Kind::MemDepthNear:
        case Kind::MemDepthScale:
        case Kind::MemDepthBias:
            return inExe(operand, 4) && *reinterpret_cast<const uint32_t*>(operand) == s.expected;
        default:
            return operand == s.expected;
        }
    }

    uint32_t replacement(Kind kind)
    {
        switch (kind)
        {
        case Kind::MemW: return reinterpret_cast<uint32_t>(&g_widthF);
        case Kind::MemH: return reinterpret_cast<uint32_t>(&g_heightF);
        case Kind::ProjNegW: return reinterpret_cast<uint32_t>(&g_projNegW);
        case Kind::ProjPosW: return reinterpret_cast<uint32_t>(&g_projPosW);
        case Kind::ProjNegH: return reinterpret_cast<uint32_t>(&g_projNegH);
        case Kind::ProjPosH: return reinterpret_cast<uint32_t>(&g_projPosH);
        case Kind::ImmPosW: return floatBits(g_projPosW);
        case Kind::ImmNegW: return floatBits(g_projNegW);
        case Kind::ImmPosH: return floatBits(g_projPosH);
        case Kind::ImmNegH: return floatBits(g_projNegH);
        case Kind::ImmFW: return floatBits(g_widthF);
        case Kind::ImmFH: return floatBits(g_heightF);
        case Kind::ImmIW: return static_cast<uint32_t>(g_width);
        case Kind::ImmIH: return static_cast<uint32_t>(g_height);
        case Kind::ImmHalfW: return static_cast<uint32_t>(g_width / 2);
        case Kind::ImmHalfH: return static_cast<uint32_t>(g_height / 2);
        case Kind::ImmNegHalfW: return static_cast<uint32_t>(-(g_width / 2));
        case Kind::ImmNegHalfH: return static_cast<uint32_t>(-(g_height / 2));
        case Kind::MemHalfW: return reinterpret_cast<uint32_t>(&g_halfWF);
        case Kind::MemHalfH: return reinterpret_cast<uint32_t>(&g_halfHF);
        case Kind::MemCullH: return reinterpret_cast<uint32_t>(&g_cullHF);
        case Kind::MemCullH2: return reinterpret_cast<uint32_t>(&g_cullH2F);
        case Kind::ImmCullW: return static_cast<uint32_t>(g_width + 200);
        case Kind::ImmCullH: return static_cast<uint32_t>(g_height + 200);
        case Kind::ImmPickLimit: return 8000;
        case Kind::ImmLayerCache: return 0x8000;
        case Kind::MemUnzX: return reinterpret_cast<uint32_t>(&g_unzXF);
        case Kind::MemUnzY: return reinterpret_cast<uint32_t>(&g_unzYF);
        case Kind::ImmNear: return floatBits(g_near);
        case Kind::ImmFar: return floatBits(g_far);
        case Kind::MemDepthHalfH: return reinterpret_cast<uint32_t>(&g_depthHalfHF);
        case Kind::MemDepthNear: return reinterpret_cast<uint32_t>(&g_depthNegNearF);
        case Kind::MemDepthScale: return reinterpret_cast<uint32_t>(&g_depthScaleF);
        case Kind::MemDepthBias: return reinterpret_cast<uint32_t>(&g_depthBiasF);
        }
        return 0;
    }

    // cDxDevices::findMode(w, h, bpp, flags) returns a 0x84-byte mode record (DDSURFACEDESC2 + extras).
    decltype(Addr::cDxDevices_findMode)::Ptr g_origFindMode = nullptr;
    uint8_t g_syntheticMode[0x84];

    void* __fastcall hookFindMode(void* self, void* edx, int w, int h, int bpp, int flags)
    {
        // Always 32 bits per pixel: GFX32 : 0 asks for a 16-bit mode, which only a fullscreen game uses (windowed
        // takes the desktop's format, textures their own formats either way).
        bpp = 32;
        // The game asks for 1024x768 (ReBorn: for the size it read from its settings), the size it is patched to run at.
        const bool ownSize = Sacred::reBorn() && w == g_width && h == g_height;
        if (!ownSize && (static_cast<uint16_t>(w) != 1024 || static_cast<uint16_t>(h) != 768))
        {
            return g_origFindMode(self, edx, w, h, bpp, flags);
        }
        if (void* mode = g_origFindMode(self, edx, g_width, g_height, bpp, flags))
        {
            LOG("Display mode {}x{}x{}", g_width, g_height, bpp);
            return mode;
        }
        void* base = g_origFindMode(self, edx, w, h, bpp, flags);
        if (!base)
        {
            return nullptr;
        }
        std::memcpy(g_syntheticMode, base, sizeof(g_syntheticMode));
        auto* desc = reinterpret_cast<DDSURFACEDESC2*>(g_syntheticMode);
        desc->dwWidth = static_cast<DWORD>(g_width);
        desc->dwHeight = static_cast<DWORD>(g_height);
        LOG("Display mode {}x{}x{} is not enumerated, using a synthetic mode", g_width, g_height, bpp);
        return g_syntheticMode;
    }

    // The loading screen and splash are GDI blits into a 1024x768 frame; center them (ReBorn offsets them itself).
    using BitBltFn = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, DWORD);
    using DrawTextAFn = int(WINAPI*)(HDC, LPCSTR, int, LPRECT, UINT);
    using CreateWindowExAFn = HWND(WINAPI*)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
    BitBltFn g_origBitBlt;
    DrawTextAFn g_origDrawTextA;
    CreateWindowExAFn g_origCreateWindowExA;
    bool g_centerGdi = false;
    thread_local bool t_nativeGdi = false;      // drawing into the 1024x768 loading canvas: nothing to move

    BOOL WINAPI hookBitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop)
    {
        if (!t_nativeGdi && !Sacred::reBorn() && (g_centerGdi || (x == 0 && y == 0 && w == 1024 && h == 768)))
        {
            x += Resolution::centerX();
            y += Resolution::centerY();
        }
        return g_origBitBlt(dst, x, y, w, h, src, sx, sy, rop);
    }

    int WINAPI hookDrawTextA(HDC dc, LPCSTR text, int len, LPRECT rect, UINT format)
    {
        if (g_centerGdi && !Sacred::reBorn() && rect)
        {
            RECT r = *rect;
            OffsetRect(&r, Resolution::centerX(), Resolution::centerY());
            return g_origDrawTextA(dc, text, len, &r, format);
        }
        return g_origDrawTextA(dc, text, len, rect, format);
    }

    // The game's main window is a frameless popup; dxDriver7::init sizes it with SetWindowPos (the screen in
    // fullscreen mode, the mode's size centered on the screen when windowed). What becomes of it: window_mode.cpp.
    using SetWindowPosFn = BOOL(WINAPI*)(HWND, HWND, int, int, int, int, UINT);
    SetWindowPosFn g_origSetWindowPos;

    BOOL WINAPI hookSetWindowPos(HWND window, HWND after, int x, int y, int cx, int cy, UINT flags)
    {
        // dxDriver7::init's fullscreen branch sizes the window screen width x screen width (GetSystemMetrics(SM_CXSCREEN)
        // for both), which an exclusive mode never showed. The Direct3D 9 backend emulates fullscreen in the window and
        // presents into its client area: the mode's size centered on the screen, as when windowed.
        // Wherever that is: Ancaria's version.dll may have taken it over to another monitor before.
        const int screenW = GetSystemMetrics(SM_CXSCREEN);
        if (Config::ddraw.own() && cx == screenW && cy == screenW && flags == SWP_SHOWWINDOW)
        {
            if (window && Focus::window() != window)
            {
                LOG("Main window: not seen when it was made, taken now");
                Focus::windowCreated(window);
                WindowMode::created(window);
            }
            const RECT& screen = Monitor::chosen().area;
            cx = g_width;
            cy = g_height;
            x = screen.left + (screen.right - screen.left - cx) / 2;
            y = screen.top + (screen.bottom - screen.top - cy) / 2;
            LOG("Main window: fullscreen as a {}x{} window", cx, cy);
        }
        RECT rect = {x, y, x + cx, y + cy};
        if (WindowMode::place(window, rect, flags))
        {
            x = rect.left;
            y = rect.top;
            cx = rect.right - rect.left;
            cy = rect.bottom - rect.top;
        }
        return g_origSetWindowPos(window, after, x, y, cx, cy, flags);
    }

    // Whether the game is making its main window. The one that calls the hook may be another module that has hooked the same import after this one:
    // Ancaria's own version.dll does where the exe isn't wrapped (GOG's; under Steam this one comes last), Sacred Gear in an automation run. The
    // game's own call then stands a few slots up the stack.
    bool madeByTheGame(const uintptr_t* slot)
    {
        if (!Addr::mainWindowCreateReturn)
        {
            return false;
        }
        const auto* const top = static_cast<const uintptr_t*>(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase);
        for (int i = 0; i <= 192 && slot + i < top; ++i)
        {
            if (slot[i] == Addr::mainWindowCreateReturn)
            {
                return true;
            }
        }
        return false;
    }

    HWND WINAPI hookCreateWindowExA(DWORD exStyle, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h,
        HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
    {
        const bool mainWindow = reinterpret_cast<uintptr_t>(_ReturnAddress()) == Addr::mainWindowCreateReturn ||
            (!parent && !(style & WS_CHILD) && !Focus::window() && madeByTheGame(static_cast<const uintptr_t*>(_AddressOfReturnAddress())));
        if (mainWindow)
        {
            style = WindowMode::style(style);
        }
        HWND window = g_origCreateWindowExA(exStyle, cls, name, style, x, y, w, h, parent, menu, inst, param);
        if (mainWindow && window)
        {
            const RECT& screen = Monitor::chosen().area;
            const POINT middle = {(screen.left + screen.right) / 2, (screen.top + screen.bottom) / 2};
            if (Config::ddraw.own() && !Config::display.automationWindow &&
                MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != MonitorFromPoint(middle, MONITOR_DEFAULTTONEAREST))
            {
                // Born on the primary monitor: over to the one picked (WindowMode takes the monitor the window is on).
                g_origSetWindowPos(window, nullptr, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            Focus::windowCreated(window);
            WindowMode::created(window);
        }
        return window;
    }

    // The conversion helpers turn projection units into pixels with 1024/768. Callers pass either
    // g_unzoomedProjection (a 1024x768 view, kept original) or the device projection fetched with GetTransform
    // (widened to W x H): scale by the pixel size of whichever matrix they pass. Same math as the originals.
    using ConvertFn = float*(__cdecl*)(float* out, const float* p, const float* m, const float* proj);
    ConvertFn g_origPixelsToWorld = nullptr;
    ConvertFn g_origWorldToPixels = nullptr;

    // The unzoomed projection is built from +-267 x +-200 for 1024x768 pixels; ReBorn builds it from extents already
    // scaled to the screen size.
    bool isUnzoomed(const float* proj)
    {
        return !Sacred::reBorn() && proj == &(*Addr::g_unzoomedProjection)[0][0];
    }

    float* __cdecl hookPixelsToWorld(float* out, const float* p, const float* m, const float* proj)
    {
        const double sx = isUnzoomed(proj) ? 1024.0 : g_widthF;
        const double sy = isUnzoomed(proj) ? 768.0 : g_heightF;
        const double inv = 1.0 / (double(m[0]) * m[5] - double(m[4]) * m[1]);
        const double a = 2.0 / proj[0] * p[0] / sx;
        const double b = 2.0 / proj[5] * p[1] / sy;
        const float z = p[2];
        out[0] = static_cast<float>((m[5] * a - b * m[4]) * inv);
        out[1] = static_cast<float>((m[1] * a - m[0] * b) * inv);
        out[2] = z;
        return out;
    }

    float* __cdecl hookWorldToPixels(float* out, const float* p, const float* m, const float* proj)
    {
        const double sx = isUnzoomed(proj) ? 1024.0 : g_widthF;
        const double sy = isUnzoomed(proj) ? 768.0 : g_heightF;
        const double x = double(m[4]) * p[1] + double(m[8]) * p[2] + double(p[0]) * m[0];
        const double y = -(double(m[1]) * p[0]) - double(m[5]) * p[1] - double(m[9]) * p[2];
        const float z = p[2];
        out[0] = static_cast<float>(x * sx / (2.0 / proj[0]));
        out[1] = static_cast<float>(y * sy / (2.0 / proj[5]));
        out[2] = z;
        return out;
    }

    // The ground layer array holds 0x6D5 tiles and the water/lava tile array 1750: enough for the original view,
    // not for a large zoomed-out one (later rows lost their blend layers; too many water tiles overwrite the
    // water count and crash). Layers are drawn early, between rows, before their array fills up: ground, then
    // layers, the order they have at the end of the frame. Water tiles are moved out of their array into a longer
    // list between rows and drawn at the end of the frame as usual, in parts the array holds; the water ambience
    // each part sets is summed up into the one the whole list gives. (Drawing them early too drew the ground of
    // later rows over them and left the ambience to the last part.) A row adds at most one entry per tile column
    // (~92 at 3840 wide, zoomed out).
    using AmbienceFn = void(__fastcall*)(void* sound, void* edx, uint32_t count, int32_t x, int32_t y);
    decltype(Addr::cWorldView_renderTileRow)::Ptr g_origTileRow = nullptr;
    decltype(Addr::cWorldView_drawWaterTiles)::Ptr g_origDrawWaterTiles = nullptr;
    AmbienceFn g_origAmbience = nullptr;
    constexpr uint32_t kRowMargin = 256;

    struct WaterList
    {
        cWorldView* view = nullptr;     // the view whose row walk started last (cleared there)
        std::vector<WaterTile> entries; // moved out of its array, in walk order
        uint32_t most = 0;              // most tiles in one frame so far
        uint32_t logged = 0;            // the most logged last
        uint32_t logs = 0;
    };
    WaterList g_water;
    bool g_waterReady = false;          // both hooks in place
    // Where the game keeps its water tile array in the world view: the English and the German build at the offset of
    // cWorldView::waterTiles, ReBorn (it moved the array behind the end of the original object and made the object
    // larger) elsewhere. Read from drawWaterTiles at install.
    uintptr_t g_waterOffset = offsetof(cWorldView, waterTiles);

    WaterTile* waterArray(cWorldView* view)
    {
        return reinterpret_cast<WaterTile*>(reinterpret_cast<uint8_t*>(view) + g_waterOffset);
    }

    // The game leaves out the water and the lava that isn't in the view, twice: where a row lists it (renderTileRow) and where its quad is added to be
    // drawn (0x628D50). For Ancaria's light it lies beside the view too, or the glow of a lava lake went on at once when its first tile came in
    // (27/12/2026). What the two test against; without that light, the game's own numbers.
    struct Bounds
    {
        float left = 0.0f, right = 1024.0f, top = 0.0f, bottom = 768.0f;
    };
    Bounds g_rowBounds, g_waterBounds;
    bool g_waterBeside = false;         // the tests are pointed at these

    bool ownWaterBounds()
    {
        uintptr_t row = 0, add = 0;
        const Sig::Entry sigs[] = {
            // ENG 0062B2B0: right > 0, left < width, bottom > -100, top < height + 50
            {"water row bounds", "D8 1D ?? ?? ?? ?? DF E0 F6 C4 41 DD D8 0F 85 ?? ?? ?? ?? D9 84 24 A8 00 00 00 D8 1D ?? ?? ?? ?? DF E0 F6 C4 01 0F 84 "
                "?? ?? ?? ?? D9 44 24 44 D8 1D ?? ?? ?? ?? DF E0 F6 C4 41 0F 85 ?? ?? ?? ?? D9 44 24 20 D8 1D", 0, Sig::Take::Match, &row},
            // ENG 00628E70: right > 0, left < width, bottom > 0, top < height
            {"water quad bounds", "D8 1D ?? ?? ?? ?? DF E0 F6 C4 41 0F 85 ?? ?? ?? ?? D9 44 24 14 D8 1D ?? ?? ?? ?? DF E0 F6 C4 01 0F 84 ?? ?? ?? ?? "
                "D9 44 24 18 D8 1D ?? ?? ?? ?? DF E0 F6 C4 41 0F 85 ?? ?? ?? ?? D9 44 24 0C D8 1D", 0, Sig::Take::Match, &add},
        };
        Sig::resolve(sigs);
        if (!row || !add)
        {
            return false;
        }
        const struct
        {
            uintptr_t operand;
            float holds;
            const float* ours;
        } tests[] = {
            {row + 0x02, 0.0f, &g_rowBounds.left}, {row + 0x1C, g_widthF, &g_rowBounds.right}, {row + 0x31, -100.0f, &g_rowBounds.top},
            {row + 0x46, g_cullHF, &g_rowBounds.bottom}, {add + 0x02, 0.0f, &g_waterBounds.left}, {add + 0x17, g_widthF, &g_waterBounds.right},
            {add + 0x2C, 0.0f, &g_waterBounds.top}, {add + 0x41, g_heightF, &g_waterBounds.bottom},
        };
        for (const auto& t : tests)
        {
            const float* held;
            std::memcpy(&held, reinterpret_cast<const void*>(t.operand), sizeof(held));
            if (*held != t.holds)
            {
                LOG("Resolution: water bound at {:08x} holds {}, not {}", t.operand, *held, t.holds);
                return false;
            }
        }
        g_rowBounds = {0.0f, g_widthF, -100.0f, g_cullHF};
        g_waterBounds = {0.0f, g_widthF, 0.0f, g_heightF};
        bool all = true;
        for (const auto& t : tests)
        {
            all &= Patch::value(t.operand, reinterpret_cast<uint32_t>(t.ours));
        }
        return all;
    }

    void waterBoundsFor(bool worldView)
    {
        const WorldLight::Edges e = worldView && g_waterBeside ? WorldLight::edges() : WorldLight::Edges();
        g_rowBounds = {-e.left, g_widthF + e.right, -100.0f - e.top, g_cullHF + e.bottom};
        g_waterBounds = {-e.left, g_widthF + e.right, -e.top, g_heightF + e.bottom};
    }

    // Whether the game would have listed this one itself.
    bool listedByTheGame(const WaterTile& tile)
    {
        Bounds b = {FLT_MAX, -FLT_MAX, FLT_MAX, -FLT_MAX};
        for (int i = 0; i < 4; ++i)
        {
            float at[2];
            std::memcpy(at, tile._00 + 0x18 + i * 32, sizeof(at));
            b = {std::min(b.left, at[0]), std::max(b.right, at[0]), std::min(b.top, at[1]), std::max(b.bottom, at[1])};
        }
        return b.right > 0.0f && b.left < g_widthF && b.bottom > -100.0f && b.top < g_cullHF;
    }

    // The ambience calls of the parts while they are drawn.
    struct AmbienceSum
    {
        bool capturing = false;
        void* sound = nullptr;          // set once a part called
        uint32_t part = 0;              // tiles in the part being drawn
        uint32_t tiles = 0;             // tiles in the parts drawn so far
        bool drawn = false;             // a part had tiles drawn (a position)
        int64_t x = 0, y = 0;           // their positions, weighted by their parts' sizes
    };
    AmbienceSum g_ambience;

    void __fastcall hookAmbience(void* sound, void* edx, uint32_t count, int32_t x, int32_t y)
    {
        if (!g_ambience.capturing)
        {
            g_origAmbience(sound, edx, count, x, y);
            return;
        }
        g_ambience.sound = sound;
        if (static_cast<uint16_t>(count) != 0)
        {
            g_ambience.drawn = true;
            g_ambience.x += static_cast<int64_t>(x) * g_ambience.part;
            g_ambience.y += static_cast<int64_t>(y) * g_ambience.part;
        }
    }

    void __fastcall hookDrawWaterTiles(cWorldView* self, void* edx, IDirect3DDevice7* device)
    {
        const bool beside = self == g_water.view && g_waterBeside && WorldLight::active();
        waterBoundsFor(beside);
        if (self != g_water.view || (g_water.entries.empty() && !beside))
        {
            g_origDrawWaterTiles(self, edx, device);
            return;
        }
        uint32_t& count = self->waterTileCount;
        auto& entries = g_water.entries;
        entries.insert(entries.end(), waterArray(self), waterArray(self) + count);
        const auto total = static_cast<uint32_t>(entries.size());
        if (total > g_water.most)
        {
            // Logged when the most grows by a quarter: walking along a coast it grows a few tiles at a time.
            const bool log = total >= g_water.logged + g_water.logged / 4;
            g_water.most = total;
            if (log && g_water.logs < 10)
            {
                ++g_water.logs;
                LOG("Water tiles: {} in one frame (the game's list holds {})", total, cWorldView::waterTileCapacity);
                g_water.logged = total;
            }
        }

        const auto draw = [&](bool listed) {
            uint32_t n = 0;
            const auto part = [&] {
                count = n;
                g_ambience.part = n;
                g_ambience.tiles += n;
                g_origDrawWaterTiles(self, edx, device);
                n = 0;
            };
            for (const WaterTile& tile : entries)
            {
                if (beside && listedByTheGame(tile) != listed)
                {
                    continue;
                }
                waterArray(self)[n++] = tile;
                if (n == cWorldView::waterTileCapacity)
                {
                    part();
                }
            }
            if (n)
            {
                part();
            }
        };
        g_ambience = {};
        g_ambience.capturing = true;
        if (beside)
        {
            draw(false);
            g_ambience = {};        // only what the game would show sounds
            g_ambience.capturing = true;
        }
        draw(true);
        g_ambience.capturing = false;
        entries.clear();
        if (!g_ambience.tiles)
        {
            count = 0;              // the game's call for no water at all
            g_origDrawWaterTiles(self, edx, device);
        }
        if (g_ambience.sound)
        {
            const AmbienceSum& a = g_ambience;
            if (a.drawn)
            {
                g_origAmbience(a.sound, nullptr, std::min<uint32_t>(a.tiles, 0xFFFF),
                    static_cast<int32_t>(a.x / a.tiles), static_cast<int32_t>(a.y / a.tiles));
            }
            else
            {
                g_origAmbience(a.sound, nullptr, 0, 0, 0);
            }
        }
    }

    uintptr_t callTarget(uintptr_t site)
    {
        if (*reinterpret_cast<const uint8_t*>(site) != 0xE8)
        {
            return 0;
        }
        int32_t rel;
        std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), sizeof(rel));
        return site + 5 + static_cast<uintptr_t>(static_cast<intptr_t>(rel));
    }

    // The array's offset: drawWaterTiles starts its loop with lea esi, [edi + array + 0x18] (the tile's sector word
    // at -4 is read next). 0 if the code does not look like that.
    uintptr_t findWaterArrayOffset()
    {
        if (!Addr::cWorldView_drawWaterTiles)
        {
            return 0;
        }
        const auto* code = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(Addr::cWorldView_drawWaterTiles));
        uintptr_t found = 0;
        for (size_t i = 0; i + 10 <= 0x400; ++i)
        {
            if (code[i] == 0x8D && code[i + 1] == 0xB7 && code[i + 6] == 0x0F && code[i + 7] == 0xBF && code[i + 8] == 0x46 && code[i + 9] == 0xFC)
            {
                uint32_t disp;
                std::memcpy(&disp, code + i + 2, sizeof(disp));
                if (found || disp < 0x18 + 0x1000 || disp > 0x400000)
                {
                    return 0;
                }
                found = disp - 0x18;
            }
        }
        return found;
    }

    // The sound system's water ambience setter, from its calls in drawWaterTiles (0 if they do not agree).
    uintptr_t findAmbience()
    {
        if (!Addr::cWorldView_drawWaterTiles)
        {
            return 0;
        }
        uintptr_t target = 0;
        for (uintptr_t offset : cWorldView::drawWaterTilesAmbienceCalls)
        {
            const uintptr_t t = callTarget(Addr::cWorldView_drawWaterTiles + offset);
            if (!t || (target && t != target))
            {
                return 0;
            }
            target = t;
        }
        return target;
    }

    // Row walk. Only the 3x3 sectors around the camera (64x64 tiles each) are loaded. cWorldView0_render walks the
    // rows by tile and sector index from the top-left corner of the view (initRowWalk) and steps over sector edges
    // with fixed index changes. The original view plus its margins (6 tiles left, 5 rows up, 19 rows down) always
    // lies inside the loaded sectors; a large zoomed-out one does not near a sector edge. The corner then lies in no
    // sector (-1, its tile index computed from out-of-range tables), the steps turn that into a valid sector with a
    // negative tile index, and renderTileRow reads before the tile table (crash at 0x62B093). Rows that run out of
    // the loaded sectors on the other side step into wrong sectors. Instead, every row gets its position in the
    // 192x192 loaded tiles from one anchor per frame and is clipped to them.
    enum class Walk { Off, Clip, Skip };

    struct RowWalkState
    {
        cWorldView* view = nullptr;
        Walk mode = Walk::Off;
        bool cornerInside = false;
        int row = 0, col = 0;   // loaded-tile position of the even start: +1/+1 per row down, -1/+1 per tile right
        int rows[2] = {};       // even/odd rows drawn so far (cWorldView0_render rebases x/y after initRowWalk)
    };
    RowWalkState g_walk;
    Walk g_walkOutside = Walk::Off;     // mode of the last frame whose corner was outside (Off: inside)
    uint32_t g_walkStateLogs = 0;       // logged changes into an outside corner
    uint32_t g_walkMismatchLogs = 0;    // logged disagreements with the game's walk (would be bugs here)

    // The tiles beside the walk that reach into the picture all the same (render/far_tiles.h), each a row of its own, where the walk would have come
    // by them: those before tile j of half row n. Their ground is out of the picture: objects only.
    struct Beside
    {
        const std::vector<FarTiles::Place>* places = nullptr;
        size_t next = 0;
        int last = 0;               // the walk's last half row
        bool below = true;          // the game walks as many as it is taken to
    };
    Beside g_beside;

    decltype(Addr::cWorldView_initRowWalk)::Ptr g_origInitRowWalk = nullptr;

    bool loadedTile(const RowPos& p, int& row, int& col)
    {
        if (p.sector < 0 || p.sector > 8 || p.tile < 0 || p.tile > 0xFFF)
        {
            return false;
        }
        row = p.sector / 3 * 64 + p.tile / 64;
        col = p.sector % 3 * 64 + p.tile % 64;
        return true;
    }

    int floorDiv(int a, int b)
    {
        return a / b - ((a % b != 0) && ((a < 0) != (b < 0)) ? 1 : 0);
    }

    void __fastcall hookInitRowWalk(cWorldView* self, void* edx, const int32_t* pos, cMapData* map)
    {
        g_origInitRowWalk(self, edx, pos, map);
        RowPos* even = &self->rowEven;
        RowPos* odd = &self->rowOdd;
        if (g_beside.places && g_beside.below && g_walk.view == self && g_walk.rows[0] + g_walk.rows[1] != g_beside.last + 1)
        {
            g_beside.below = false;    // or the tiles below the walk would come twice
            LOG("Row walk: {} half rows, {} expected: nothing more is drawn below them", g_walk.rows[0] + g_walk.rows[1], g_beside.last + 1);
        }
        g_beside.places = nullptr;
        g_walk.view = self;
        g_walk.rows[0] = 0;
        g_walk.rows[1] = 0;
        if (g_waterReady)
        {
            g_water.view = self;
            g_water.entries.clear();
        }
        g_walk.cornerInside = loadedTile(*even, g_walk.row, g_walk.col);

        // Look up a point next to the camera (always in the middle sector) and step back to the corner in whole
        // tiles: (96, 0) on screen is one tile right (row - 1, column + 1), (0, 48) one row down (+1, +1); both keep
        // the tile snapping of initRowWalk. Done every frame so a disagreement with the game's own corner shows up.
        const int a = floorDiv(*Addr::g_viewCameraX - pos[1], 96);
        const int b = floorDiv(*Addr::g_viewCameraY - pos[2], 48);
        const RowPos saved[2] = {*even, *odd};
        const int32_t probe[3] = {pos[0], pos[1] + a * 96, pos[2] + b * 48};
        g_origInitRowWalk(self, edx, probe, map);
        int row = 0;
        int col = 0;
        const bool probed = loadedTile(*even, row, col);
        *even = saved[0];
        *odd = saved[1];
        row -= b - a;
        col -= a + b;

        const Walk previous = g_walkOutside;
        if (g_walk.cornerInside)
        {
            g_walk.mode = Walk::Clip;
            g_walkOutside = Walk::Off;
            if (probed && (row != g_walk.row || col != g_walk.col) && g_walkMismatchLogs < 10)
            {
                ++g_walkMismatchLogs;
                LOG("Row walk: probe gives tile ({}, {}), the game's corner ({}, {})", row, col, g_walk.row, g_walk.col);
            }
            return;
        }
        g_walk.mode = probed ? Walk::Clip : Walk::Skip;
        g_walk.row = row;
        g_walk.col = col;
        g_walkOutside = g_walk.mode;
        if (g_walk.mode != previous && g_walkStateLogs < 50)
        {
            ++g_walkStateLogs;
            LOG("Row walk: view corner outside the loaded sectors (sector {}, tile {}), {}", saved[0].sector,
                saved[0].tile, probed ? Fmt::format("clipping rows from tile ({}, {})", row, col)
                                      : std::string("no tile next to the camera either, skipping the ground"));
        }
    }

    // Draws the part of walk row k that lies in the loaded sectors.
    void renderRowClipped(cWorldView* self, void* edx, IDirect3DDevice7* device, RowPos* pos, int detail, int odd,
        int k)
    {
        const int row = g_walk.row + k;
        const int col = g_walk.col + k + odd;
        int32_t& length = self->rowLength;
        const int32_t n0 = length;
        // Tile j of the row is (row - j, col + j). Ancaria's light needs what stands to the left of the view, too (rowsAbove).
        const int first = std::max({-WorldLight::tilesLeft(), row - 191, -col});
        const int last = std::min({n0 - 1, row, 191 - col});
        if (first > last)
        {
            return;
        }
        RowPos clipped = *pos;
        clipped.x += static_cast<float>(first) * 96.0f;
        const int r = row - first;
        const int c = col + first;
        clipped.sector = static_cast<int16_t>(r / 64 * 3 + c / 64);
        clipped.tile = static_cast<int16_t>(r % 64 * 64 + c % 64);
        const int beside = WorldLight::liquidRight();
        if (first == 0 && last == n0 - 1 && beside == 0)
        {
            if (clipped.sector == pos->sector && clipped.tile == pos->tile)
            {
                g_origTileRow(self, edx, device, pos, detail);
                return;
            }
            if (g_walk.cornerInside)
            {
                // The game's walk is right whenever its corner is: this would be a bug here, keep the game's row.
                if (g_walkMismatchLogs < 10)
                {
                    ++g_walkMismatchLogs;
                    LOG("Row walk: row at y {} is sector {} tile {}, computed {} / {}", pos->y, pos->sector, pos->tile,
                        clipped.sector, clipped.tile);
                }
                g_origTileRow(self, edx, device, pos, detail);
                return;
            }
        }
        // Ground is drawn for columns edgeLeft - 1 .. length - edgeRight + 1 (the rest are off-screen margins);
        // keep those columns where they were in the full row. For Ancaria's light it goes on beside the view: GroundMesh has the ground there
        // already, here its water and lava are listed.
        int32_t& edgeLeft = self->rowEdgeLeft;
        int32_t& edgeRight = self->rowEdgeRight;
        const int32_t left0 = edgeLeft;
        const int32_t right0 = edgeRight;
        const int32_t n = last - first + 1;
        length = n;
        edgeLeft = std::max(left0 - first - WorldLight::tilesLeft(), 1);
        edgeRight = std::max(right0 + n + first - n0 - beside, 1);
        g_origTileRow(self, edx, device, &clipped, detail);
        length = n0;
        edgeLeft = left0;
        edgeRight = right0;
    }

    // The lists of the tiles' layers and of the water hold a fixed number: room for one more row.
    void beforeTileRow(cWorldView* self, IDirect3DDevice7* device)
    {
        uint32_t& layers = self->layeredTileCount;
        uint32_t& water = self->waterTileCount;
        const bool waterList = self == g_water.view;
        if (waterList && water + kRowMargin > cWorldView::waterTileCapacity)
        {
            g_water.entries.insert(g_water.entries.end(), waterArray(self), waterArray(self) + water);
            water = 0;
        }
        if (layers + kRowMargin > cWorldView::layeredTileCapacity || water + kRowMargin > cWorldView::waterTileCapacity)
        {
            self->quadBatcher.flush(device);
            self->drawTileLayers(device);
            layers = 0;
            if (water && !waterList)
            {
                self->drawWaterTiles(device);
                water = 0;
            }
        }
    }

    void beginFar(cWorldView* self, const RowPos& first)
    {
        FarTiles::Walk walk;
        walk.row = g_walk.row;
        walk.column = g_walk.col;
        walk.x = first.x;
        walk.y = first.y;
        walk.width = static_cast<float>(Resolution::width()) * self->zoom;
        walk.height = static_cast<float>(Resolution::height()) * self->zoom;
        walk.first = -2 * WorldLight::rowsAbove();
        walk.last = 2 * (static_cast<int>(walk.height / 48.0f) + 24) - 1;     // cWorldView0_render's
        walk.left = WorldLight::tilesLeft();
        walk.length = self->rowLength;
        g_beside.places = &FarTiles::find(self, walk);
        g_beside.next = 0;
        g_beside.last = walk.last;
    }

    void farTiles(cWorldView* self, void* edx, IDirect3DDevice7* device, int n, int j)
    {
        if (!g_beside.places || g_beside.next >= g_beside.places->size())
        {
            return;
        }
        int32_t& length = self->rowLength;
        const int32_t whole = length;
        length = 1;
        for (; g_beside.next < g_beside.places->size(); ++g_beside.next)
        {
            const FarTiles::Place& p = (*g_beside.places)[g_beside.next];
            if (p.n > n || (p.n == n && p.j >= j))
            {
                break;
            }
            RowPos pos = {};
            pos.x = p.x;
            pos.y = p.y;
            pos.sector = p.sector;
            pos.tile = p.tile;
            beforeTileRow(self, device);
            g_origTileRow(self, edx, device, &pos, 0);
        }
        length = whole;
    }

    // Ancaria's light needs what stands above the view, farther than the game walks: it throws its shadow into it.
    void rowsAbove(cWorldView* self, void* edx, IDirect3DDevice7* device, const RowPos& first, int detail)
    {
        for (int k = -2 * WorldLight::rowsAbove(); k < 0; ++k)
        {
            const int down = (k + 2 * 64) / 2 - 64, odd = k & 1;
            RowPos pos = first;
            pos.x += 48.0f * odd;
            pos.y += 48.0f * down + 24.0f * odd;
            const int row = g_walk.row + down, col = g_walk.col + down + odd;
            const bool loaded = row >= 0 && row < 192 && col >= 0 && col < 192;
            pos.sector = static_cast<int16_t>(loaded ? row / 64 * 3 + col / 64 : -1);
            pos.tile = static_cast<int16_t>(loaded ? row % 64 * 64 + col % 64 : 0);
            farTiles(self, edx, device, k, -WorldLight::tilesLeft());
            beforeTileRow(self, device);
            renderRowClipped(self, edx, device, &pos, detail, odd, down);
        }
    }

    void __fastcall hookTileRow(cWorldView* self, void* edx, IDirect3DDevice7* device, RowPos* pos, int detail)
    {
        waterBoundsFor(self == g_walk.view);
        if (self == g_walk.view)
        {
            detail = WorldLight::detailed(pos->y, detail);
        }
        if (self == g_walk.view && g_walk.mode == Walk::Clip && pos == &self->rowEven && !g_walk.rows[0] && !g_walk.rows[1])
        {
            beginFar(self, *pos);
            rowsAbove(self, edx, device, *pos, detail);
        }
        beforeTileRow(self, device);
        if (self == g_walk.view && g_walk.mode != Walk::Off && (pos == &self->rowEven || pos == &self->rowOdd))
        {
            const int odd = pos == &self->rowOdd ? 1 : 0;
            const int k = g_walk.rows[odd]++;
            if (g_walk.mode == Walk::Clip)
            {
                farTiles(self, edx, device, 2 * k + odd, -WorldLight::tilesLeft());
                beforeTileRow(self, device);
                renderRowClipped(self, edx, device, pos, detail, odd, k);
                if (g_beside.below && 2 * k + odd == g_beside.last)
                {
                    farTiles(self, edx, device, INT_MAX, 0);
                }
            }
            return;
        }
        g_origTileRow(self, edx, device, pos, detail);
    }

    decltype(Addr::cTextureManager_init)::Ptr g_origTextureInit = nullptr;

    uint32_t __fastcall hookTextureInit(cTextureManager* self, void* edx, uint32_t budget)
    {
        const uint32_t wanted = Config::render.textureBudgetMB > 0 ? static_cast<uint32_t>(Config::render.textureBudgetMB) << 20
                                                             : std::max<uint32_t>(budget, 256u << 20);
        LOG("Texture budget: game {} MB, using {} MB", budget >> 20, wanted >> 20);
        return g_origTextureInit(self, edx, wanted);
    }

    decltype(Addr::dxDriver7_drawLoadingScreen)::Ptr g_origLoadingScreen = nullptr;

    // The loading screen draws with GDI into the back buffer and flips (only when its progress bar moved). With the
    // UI canvas the game draws it into a 1024x768 surface in place of the back buffer; Resolution::beforeFlip scales
    // that into the menus' canvas on the back buffer.
    IDirectDrawSurface7* g_loadingCanvas = nullptr;
    bool g_loadingCanvasFailed = false;
    thread_local IDirectDrawSurface7* t_loadingBack = nullptr;     // the back buffer while the canvas stands in

    IDirectDrawSurface7* loadingCanvas(dxDriver7* dxDriver)
    {
        if (g_loadingCanvas || g_loadingCanvasFailed)
        {
            return g_loadingCanvas;
        }
        IDirectDraw7* ddraw = dxDriver->ddraw;
        DDSURFACEDESC2 desc = {};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        desc.dwWidth = 1024;
        desc.dwHeight = 768;
        const HRESULT hr = ddraw ? ddraw->CreateSurface(&desc, &g_loadingCanvas, nullptr) : E_POINTER;
        if (FAILED(hr))
        {
            LOG("Loading screen: no 1024x768 surface ({:08x}), drawn centered", static_cast<uint32_t>(hr));
            g_loadingCanvas = nullptr;
            g_loadingCanvasFailed = true;
        }
        return g_loadingCanvas;
    }

    float g_loadingProgress = 0.0f;     // percent
    uint32_t g_loads = 0;

    // Between the opening films and Ancaria's start page (TitlePage::opening): instead of the loading picture the dark that page lights up
    // from. Where it takes longer than a moment, a thread of golden light says how far the game is.
    void drawOpeningDark(IDirectDrawSurface7* back)
    {
        static const DWORD s_since = GetTickCount();
        if (GetTickCount() - s_since < 900)
        {
            return;
        }
        constexpr int kParts = 25;      // to each side of the middle
        const float done = std::clamp(g_loadingProgress / 100.0f, 0.0f, 1.0f), part = g_height * 0.24f * done / kParts;
        const int row = std::max(g_height / 720, 1), y = g_height * 86 / 100;
        for (int side = -kParts; side < kParts && part > 0.5f; ++side)
        {
            const float x = (side + 0.5f) / kParts, light = (1 - x * x) * (1 - x * x);
            for (const auto& [from, strength] : {std::pair{0, 1.0f}, std::pair{-1, 0.22f}, std::pair{1, 0.22f}})
            {
                const auto part8 = [&](float c) { return static_cast<DWORD>(c * light * strength); };
                DDBLTFX fx = {};
                fx.dwSize = sizeof(fx);
                fx.dwFillColor = part8(255) << 16 | part8(190) << 8 | part8(96);
                RECT r = {std::lround(g_width * 0.5f + side * part), y + from * row, std::lround(g_width * 0.5f + (side + 1) * part), y + (from + 1) * row};
                back->Blt(&r, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
            }
        }
    }

    decltype(Addr::dxDriver7_setLoadingPicture)::Ptr g_origLoadingPicture = nullptr;
    bool __fastcall hookLoadingPicture(dxDriver7* self, void* edx, const char* path)
    {
        // The same screen shows that it saves, with a picture of its own.
        constexpr std::string_view kSaves = "savegame.bmp";
        const std::string_view name = path ? path : "";
        if (name.size() < kSaves.size() || _stricmp(name.data() + name.size() - kSaves.size(), kSaves.data()) != 0)
        {
            ++g_loads;
        }
        MenuPages::loadingPicture(path);
        return g_origLoadingPicture(self, edx, path);
    }

    void __fastcall hookLoadingScreen(dxDriver7* self, void* edx, uint32_t progress, const char* text)
    {
        g_loadingProgress = std::bit_cast<float>(progress);
        if (Config::debug.d3dStats)
        {
            static DWORD s_first = 0, s_last = 0;
            static int s_calls = 0, s_told = -1;
            const DWORD now = GetTickCount();
            if (now - s_last > 2000)
            {
                s_first = now;
                s_calls = 0;
                s_told = -1;
            }
            s_last = now;
            ++s_calls;
            if (const int step = static_cast<int>(g_loadingProgress / 10); step != s_told)
            {
                s_told = step;
                LOG("Loading screen: {:.0f}% '{}', call {} after {} ms", g_loadingProgress, text ? text : "", s_calls, now - s_first);
            }
        }
        if (!TitlePage::opening() && MenuPages::loading(self, g_loadingProgress))
        {
            return;
        }
        IDirectDrawSurface7*& back = self->back;
        if (IDirectDrawSurface7* canvas = back && UiCanvas::enabled() && !Sacred::reBorn() ? loadingCanvas(self) : nullptr)
        {
            t_loadingBack = back;
            back = canvas;
            t_nativeGdi = true;
            g_origLoadingScreen(self, edx, progress, text);
            t_nativeGdi = false;
            if (t_loadingBack)
            {
                back = t_loadingBack;   // nothing new to show: no flip
                t_loadingBack = nullptr;
            }
            return;
        }
        if (back)
        {
            DDBLTFX fx = {};
            fx.dwSize = sizeof(fx);
            back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
        }
        g_centerGdi = true;
        g_origLoadingScreen(self, edx, progress, text);
        g_centerGdi = false;
    }

    // The integer of `key` in Settings.cfg ("KEY : value" lines, next to the exe), 0 if it is not there.
    int settingsInt(const char* key)
    {
        std::ifstream file("Settings.cfg");
        std::string line;
        while (std::getline(file, line))
        {
            const size_t colon = line.find(':');
            if (colon == std::string::npos)
            {
                continue;
            }
            const size_t end = line.find_last_not_of(" 	", colon == 0 ? 0 : colon - 1);
            if (end != std::string::npos && line.compare(0, end + 1, key) == 0 && end + 1 == std::strlen(key))
            {
                return std::atoi(line.c_str() + colon + 1);
            }
        }
        return 0;
    }

    // ReBorn's code appended to the exe (in its .rsrc section, called from the game's startup) reads the size from
    // Settings.cfg and, when that has none, falls back to 1024 / 768. From the size it derives everything else the
    // game's patched code uses (the cull rectangle, the UI offsets, ...). Making our size that fallback sets all of it.
    void setReBornDefaults()
    {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        {
            if (std::memcmp(section->Name, ".rsrc", 6) != 0)
            {
                continue;
            }
            uintptr_t width = 0, height = 0;
            const Sig::Entry entries[] = {
                {"ReBorn default width", "66 85 C0 75 05 B8 00 04 00 00 A3", 6, Sig::Take::Match, &width},
                {"ReBorn default height", "66 85 C0 75 05 B8 00 03 00 00 A3", 6, Sig::Take::Match, &height},
            };
            const std::span<const uint8_t> data(reinterpret_cast<const uint8_t*>(base + section->VirtualAddress),
                section->Misc.VirtualSize);
            if (Sig::resolve(entries, data, reinterpret_cast<uintptr_t>(data.data())) == 0 &&
                Patch::imm32(width, 1024, g_width) && Patch::imm32(height, 768, g_height))
            {
                LOG("Resolution: ReBorn's default size is now {}x{}", g_width, g_height);
            }
            else
            {
                LOG("Resolution: ReBorn's size defaults not found; set SR_WIDTH / SR_HEIGHT in Settings.cfg");
            }
            return;
        }
    }

    void chooseSize()
    {
        int w = Config::display.width;
        int h = Config::display.height;
        if (w <= 0 || h <= 0)
        {
            const SIZE size = Monitor::automatic(Monitor::chosen(), Config::display.fullscreen == Config::Display::Fullscreen::Off && Config::display.frame == Config::Display::Frame::Always);
            w = size.cx;
            h = size.cy;
        }
        if (Sacred::reBorn())
        {
            // ReBorn's own setting (SacredReborn config.exe) wins: it patches the game to that size.
            // SR_HD_* (with SR_HD_ENABLE : 1) in the current ReBorn, SR_WIDTH / SR_HEIGHT in older ones.
            const bool hd = settingsInt("SR_HD_ENABLE") != 0;
            int cfgW = hd ? settingsInt("SR_HD_WIDTH") : 0, cfgH = hd ? settingsInt("SR_HD_HEIGHT") : 0;
            if (cfgW <= 0 || cfgH <= 0)
            {
                cfgW = settingsInt("SR_WIDTH");
                cfgH = settingsInt("SR_HEIGHT");
            }
            if (cfgW > 0 && cfgH > 0)
            {
                LOG("Resolution: {}x{} from SR_HD_* / SR_WIDTH in Settings.cfg", cfgW, cfgH);
                w = cfgW;
                h = cfgH;
            }
        }
        // The UI layout needs at least the original canvas.
        g_width = std::max(w, 1024);
        g_height = std::max(h, 768);
        g_widthF = static_cast<float>(g_width);
        g_heightF = static_cast<float>(g_height);
        g_halfWF = static_cast<float>(g_width / 2);
        g_halfHF = static_cast<float>(g_height / 2);
        g_cullHF = g_heightF + 50.0f;
        g_cullH2F = g_heightF + 120.0f;
        g_unzXF = 2.0f / 534.0f * 1024.0f / g_widthF;
        g_unzYF = 2.0f / 400.0f * 768.0f / g_heightF;
        // Keep the original world scale: 534x400 world units per 1024x768 pixels.
        g_projPosW = 267.0 * g_width / 1024.0;
        g_projNegW = -g_projPosW;
        g_projPosH = 200.0 * g_height / 768.0;
        g_projNegH = -g_projPosH;
        // Depth: the camera sits 1341.6 units from its target (eye (0, 1200, 600)), so ground v world units above
        // the screen center is at depth 1341.6 + 2v. Scale the original range around that center with the height,
        // or the top rows of a taller view lie past the far plane: 3D models there lose their lower parts or vanish.
        const double scale = g_height / 768.0;
        const double eye = std::sqrt(1200.0 * 1200.0 + 600.0 * 600.0);
        g_near = eye - (eye + 600.0) * scale;
        g_far = eye + (2500.0 - eye) * scale;
        // Z-tested sprites compute their depth by hand: same range, center at H/2, bias kept in world units.
        g_depthHalfHF = static_cast<float>(g_projPosH);
        g_depthNegNearF = static_cast<float>(-g_near);
        g_depthScaleF = static_cast<float>(1.0 / (g_far - g_near));
        g_depthBiasF = static_cast<float>(0.002 / scale);
    }
}

uint32_t Resolution::loads()
{
    return g_loads;
}

int Resolution::width() { return g_width; }
int Resolution::height() { return g_height; }
// (ReBorn keeps the game's: see `install`.)
float Resolution::nearest() { return Sacred::reBorn() ? -600.0f : static_cast<float>(g_near); }
float Resolution::farthest() { return Sacred::reBorn() ? 2500.0f : static_cast<float>(g_far); }
// The light is made for a view that is SacredBild's: at the game's own size too.
bool Resolution::active() { return g_width != 1024 || g_height != 768 || (Config::ddraw.nvrhi && Config::render.luce); }

void Resolution::refresh()
{
    const float m11 = (*Addr::g_unzoomedProjection)[0][0];
    const float m22 = (*Addr::g_unzoomedProjection)[1][1];
    if (m11 != 0.0f && m22 != 0.0f)
    {
        g_unzXF = Sacred::reBorn() ? m11 : m11 * 1024.0f / g_widthF;
        g_unzYF = Sacred::reBorn() ? m22 : m22 * 768.0f / g_heightF;
    }
}
void Resolution::beforeFlip(dxDriver7* dxDriver)
{
    IDirectDrawSurface7* back = t_loadingBack;
    if (!back)
    {
        return;
    }
    t_loadingBack = nullptr;
    IDirectDrawSurface7*& current = dxDriver->back;
    IDirectDrawSurface7* canvas = current;
    current = back;
    DDBLTFX fx = {};
    fx.dwSize = sizeof(fx);
    back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    if (TitlePage::opening())
    {
        drawOpeningDark(back);
        return;
    }
    const UiCanvas::Bounds r = UiCanvas::menuCanvas();
    RECT dst = {std::lround(r.left), std::lround(r.top), std::lround(r.right), std::lround(r.bottom)};
    back->Blt(&dst, canvas, nullptr, DDBLT_WAIT, nullptr);
}

int Resolution::centerX() { return (g_width - 1024) / 2; }
int Resolution::centerY() { return (g_height - 768) / 2; }

void Resolution::install()
{
    chooseSize();
    LOG("Resolution: {}x{}, world depth range {:.0f}..{:.0f}", g_width, g_height, g_near, g_far);
    Patch::hook(g_origFindMode, Addr::cDxDevices_findMode, &hookFindMode, "cDxDevices::findMode");
    if (active() || Config::ddraw.own())
    {
        g_origSetWindowPos = static_cast<SetWindowPosFn>(
            Patch::iat("USER32.dll", "SetWindowPos", reinterpret_cast<void*>(&hookSetWindowPos)));
    }
    if (Sacred::reBorn())
    {
        setReBornDefaults();
    }
    if (!active())
    {
        if (Config::ddraw.own() || Config::display.fullscreen != Config::Display::Fullscreen::Off)
        {
            // 1024x768 is unpatched, but the window still covers the screen.
            g_origCreateWindowExA = static_cast<CreateWindowExAFn>(
                Patch::iat("USER32.dll", "CreateWindowExA", reinterpret_cast<void*>(&hookCreateWindowExA)));
        }
        return;
    }

    std::vector<uintptr_t> addrs(std::size(kResolutionSites));
    std::vector<Sig::Entry> entries;
    for (size_t i = 0; i < std::size(kResolutionSites); ++i)
    {
        const Site& s = kResolutionSites[i];
        entries.push_back({"resolution site", s.pattern, s.offset, Sig::Take::Match, &addrs[i]});
    }
    Sig::resolve(entries);
    int patched = 0;
    for (size_t i = 0; i < std::size(kResolutionSites); ++i)
    {
        const Site& s = kResolutionSites[i];
        if (!addrs[i])
        {
            continue;
        }
        if (Sacred::reBorn() && isDepthSite(s.kind))
        {
            continue;   // ReBorn keeps the game's depth range; its models vanish with ours
        }
        if (!holdsExpected(s, addrs[i]))
        {
            LOG("Resolution: site {} ({:08x}) does not hold {:08x}", i, addrs[i], s.expected);
            continue;
        }
        patched += Patch::value(addrs[i], replacement(s.kind)) ? 1 : 0;
    }
    LOG("Resolution: patched {}/{} sites", patched, std::size(kResolutionSites));

    g_origBitBlt = static_cast<BitBltFn>(Patch::iat("GDI32.dll", "BitBlt", reinterpret_cast<void*>(&hookBitBlt)));
    g_origDrawTextA = static_cast<DrawTextAFn>(Patch::iat("USER32.dll", "DrawTextA", reinterpret_cast<void*>(&hookDrawTextA)));
    g_origCreateWindowExA = static_cast<CreateWindowExAFn>(
        Patch::iat("USER32.dll", "CreateWindowExA", reinterpret_cast<void*>(&hookCreateWindowExA)));

    Patch::hook(g_origLoadingScreen, Addr::dxDriver7_drawLoadingScreen, &hookLoadingScreen, "dxDriver7::drawLoadingScreen");
    if (Addr::dxDriver7_setLoadingPicture)
    {
        Patch::hook(g_origLoadingPicture, Addr::dxDriver7_setLoadingPicture, &hookLoadingPicture, "dxDriver7::setLoadingPicture");
    }
    Patch::hook(g_origTextureInit, Addr::cTextureManager_init, &hookTextureInit, "cTextureManager::init");
    const bool rows = Sacred::Layout::worldRows();
    if (!rows)
    {
        LOG("Resolution: the ground rows are laid out differently in this exe; the row walk and the water list are left alone");
    }
    if (rows)
    {
        Patch::hook(g_origTileRow, Addr::cWorldView_renderTileRow, &hookTileRow, "cWorldView::renderTileRow");
        Patch::hook(g_origInitRowWalk, Addr::cWorldView_initRowWalk, &hookInitRowWalk, "cWorldView::initRowWalk");
    }
    const uintptr_t ambience = rows ? findAmbience() : 0;
    const uintptr_t waterOffset = rows ? findWaterArrayOffset() : 0;
    if (waterOffset)
    {
        g_waterOffset = waterOffset;
        if (waterOffset != offsetof(cWorldView, waterTiles))
        {
            LOG("Water tiles: the game's list is at +{:x} in the world view", waterOffset);
        }
    }
    g_waterReady = ambience && waterOffset && Patch::hook(g_origAmbience, ambience, &hookAmbience, "water ambience") &&
        Patch::hook(g_origDrawWaterTiles, Addr::cWorldView_drawWaterTiles, &hookDrawWaterTiles, "cWorldView::drawWaterTiles");
    if (!g_waterReady)
    {
        LOG("Resolution: water ambience call or water list not found, water tiles drawn early when their list fills up");
    }
    g_waterBeside = g_waterReady && ownWaterBounds();
    if (!g_waterBeside)
    {
        LOG("Resolution: the game's own bounds for water and lava stay: none of it beside the view");
    }
    Patch::hook(g_origPixelsToWorld, Addr::pixelsToWorld, &hookPixelsToWorld, "pixelsToWorld");
    Patch::hook(g_origWorldToPixels, Addr::worldToPixels, &hookWorldToPixels, "worldToPixels");
}
