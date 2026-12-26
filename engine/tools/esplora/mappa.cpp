// The world map over the whole screen (src/bild/render/world_map.h) without the game: a window that draws as the game's does, 1024x768 of the
// map scrolled, with symbols at known places, goes through the DLL's own code; the symbols must come out at their places of the painting, once
// each, and a click on each must find it.
#include "mappa.h"
#include "ddrawrhi/mappa.h"
#include "engine/sacred_addr.h"
#include "render/device_proxy.h"
#include "render/world_map.h"
#include "sacred/mouse.h"
#include "sacred/ui.h"
#include "ui/ui_canvas.h"
#include "patch.h"

#include <windows.h>
#include <d3d.h>

#include <cmath>
#include <cstdio>
#include <tuple>
#include <vector>

namespace
{
    using namespace Sacred;

    alignas(16) uint8_t g_managerBytes[0x4000];
    alignas(16) uint8_t g_mapBytes[0xC1000];
    cUI_Manager* g_managerAt = reinterpret_cast<cUI_Manager*>(g_managerBytes);
    cMouse g_mouse{};
    POINT g_cursor = {};
    uint32_t g_down[4] = {};
    IDirectDrawSurface7* g_tile = nullptr;
    int g_hit = -1, g_renders = 0;
    bool g_pressed = false;
    constexpr int kButton[4] = {480, 710, 64, 40};      // drawn and hit-tested by the window, as a member

    cUI_Window2* map() { return reinterpret_cast<cUI_Window2*>(g_mapBytes); }
    int32_t& scroll(int axis) { return *reinterpret_cast<int32_t*>(g_mapBytes + 0xC016C + axis * 4); }
    int16_t& size(int axis) { return *reinterpret_cast<int16_t*>(g_mapBytes + 0xC0160 + axis * 2); }

    cMouse* __cdecl mouse() { return &g_mouse; }
    __declspec(noinline) void __cdecl cursorPos(HWND, POINT* pt) { *pt = g_cursor; }
    void __fastcall rectOf(cUI_Control2* self, void*, UiRect* out) { *out = {self->x, self->y, self->width, self->height}; }

    struct Symbol { int x, y; };
    std::vector<Symbol> g_symbols;
    constexpr int kHalf = 4;

    struct V { float x, y, z, rhw; uint32_t color; float u, v; };
    void quad(IDirect3DDevice7* d, float x, float y, float w, float h, uint32_t color)
    {
        V v[4] = {{x, y, 0, 1, color, 0, 0}, {x + w, y, 0, 1, color, 1, 0}, {x, y + h, 0, 1, color, 0, 1}, {x + w, y + h, 0, 1, color, 1, 1}};
        d->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, v, 4, 0);
    }

    uint32_t& state() { return *reinterpret_cast<uint32_t*>(g_mapBytes + 0xC0154); }

    template <class T> T& part(size_t at) { return *reinterpret_cast<T*>(g_mapBytes + at); }
    bool g_dragged = false;
    int g_was[2] = {};
    uint32_t __fastcall isDragged(cMouse*) { return g_dragged; }

    struct LensArgs { uint32_t values[17]; };
    uint32_t(__cdecl* g_lens)(LensArgs) = nullptr;
    int g_lenses = 0, g_lensPoint[2] = {}, g_arrows = 0;
    bool g_name = false;
    uint32_t __cdecl gameLens(LensArgs a)
    {
        ++g_lenses;
        g_lensPoint[0] = static_cast<int>(a.values[1]);
        g_lensPoint[1] = static_cast<int>(a.values[2]);
        quad(reinterpret_cast<IDirect3DDevice7*>(a.values[0]), 512 - 350, 384 - 262, 700, 524, 0xFF00FFFF);
        return 1;
    }

    // Its frame of metal, the window's children, drawn last (6CACB5).
    uint32_t(__fastcall* g_frame)(cUI_Window2*, void*, IDirect3DDevice7*) = nullptr;
    uint32_t __fastcall gameFrame(cUI_Window2*, void*, IDirect3DDevice7* d)
    {
        quad(d, 7, 4, 1008, 44, 0xFFFF0000);
        quad(d, 7, 732, 1008, 30, 0xFFFF0000);
        quad(d, 7, 48, 41, 684, 0xFFFF0000);
        quad(d, 991, 48, 24, 684, 0xFFFF0000);
        return 0;
    }

    // The game's window scrolls before it draws (6C9F92): not while the marker is carried; by the way the pointer went since it last looked
    // while the map is dragged; else at its edges, where it changes the pointer to an arrow.
    void scrollItself(int& x, int& y)
    {
        UiCanvas::frameCursor(x, y);
        if (!(state() & 0x100))
        {
            if (g_dragged)
            {
                scroll(0) += g_was[0] - x;
                scroll(1) += g_was[1] - y;
            }
            else
            {
                scroll(0) += x <= 0 ? -4 : x >= 0x3FF ? 4 : 0;
                scroll(1) += y <= 0 ? -4 : y >= 0x2FF ? 4 : 0;
                g_arrows += x <= 0 || y <= 0 || x >= 0x3FF || y >= 0x2FF;
            }
        }
        g_was[0] = x;
        g_was[1] = y;
        scroll(0) = std::clamp(scroll(0), 0, size(0) - 1024);
        scroll(1) = std::clamp(scroll(1), 0, size(1) - 768);
    }

    // As cUI_Megamap's: tiles, symbols, the black border of ten vertices, buttons.
    uint32_t __fastcall render(cUI_Control2*, void*, IDirect3DDevice7* d)
    {
        ++g_renders;
        int cx, cy;
        scrollItself(cx, cy);
        d->SetTexture(0, g_tile);
        d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        for (int y = 0; y < size(1); y += 256)
        {
            for (int x = 0; x < size(0); x += 256)
            {
                quad(d, float(x - scroll(0)), float(y - scroll(1)), 256, 256, 0xFFFF0000);
            }
        }
        for (const Symbol& s : g_symbols)
        {
            const int x = s.x - scroll(0), y = s.y - scroll(1);
            if (x > 0 && x < 1024 && y > 0 && y < 768)
            {
                // Half seen through: what is drawn twice comes out darker than the rest.
                quad(d, float(x - kHalf), float(y - kHalf), kHalf * 2, kHalf * 2, 0x80FF00FF);
            }
        }
        if (g_name)
        {
            quad(d, float(cx + 32), float(cy), 150, 20, 0x7F7F7F7F);
            quad(d, float(cx + 34), float(cy + 2), 146, 16, 0xFFFFFF00);
        }
        // The lens (6CA628): opens while the button is held on the map, five times a second.
        float& open = part<float>(0xC06C8);
        const bool held = part<uint8_t>(0xC06BC) != 0;
        open = std::clamp(open + (held ? 0.1f : -0.1f), 0.0f, 1.0f);
        if (held)
        {
            part<int32_t>(0xC0438) = cx;
            part<int32_t>(0xC043C) = cy;
        }
        if (open > 0)
        {
            LensArgs a{};
            a.values[0] = reinterpret_cast<uint32_t>(d);
            a.values[1] = part<int32_t>(0xC0438) + scroll(0);
            a.values[2] = part<int32_t>(0xC043C) + scroll(1);
            g_lens(a);
        }
        if (state() & 0x100)
        {
            quad(d, 512 - 24, 384 - 32, 48, 64, 0xFF0000FF);
        }
        d->SetTexture(0, nullptr);
        struct B { float x, y, z, rhw; uint32_t color, specular; };
        B b[10];
        const float in[5][2] = {{70, 70}, {954, 70}, {954, 698}, {70, 698}, {70, 70}}, out[5][2] = {{0, 0}, {1024, 0}, {1024, 768}, {0, 768}, {0, 0}};
        for (int i = 0; i < 5; ++i)
        {
            b[i * 2] = {in[i][0], in[i][1], 0, 1, 0xFF000000, 0};
            b[i * 2 + 1] = {out[i][0], out[i][1], 0, 1, 0xFF000000, 0};
        }
        d->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0x1C4, b, 10, 0);
        d->SetTexture(0, g_tile);
        quad(d, float(kButton[0]), float(kButton[1]), float(kButton[2]), float(kButton[3]), 0xFF00FF00);
        g_frame(map(), nullptr, d);
        return 0;
    }

    uint32_t __fastcall event(cUI_Control2*, void*, cEvent* e)
    {
        const auto* m = static_cast<cEventMouse*>(e);
        g_hit = -1;
        g_pressed = m->x >= kButton[0] && m->x < kButton[0] + kButton[2] && m->y >= kButton[1] && m->y < kButton[1] + kButton[3];
        for (size_t i = 0; i < g_symbols.size(); ++i)
        {
            const int x = g_symbols[i].x - scroll(0), y = g_symbols[i].y - scroll(1);
            if (std::abs(m->x - x) <= kHalf && std::abs(m->y - y) <= kHalf && x > 0 && x < 1024 && y > 0 && y < 768)
            {
                g_hit = static_cast<int>(i);
            }
        }
        return 1;
    }

    void draw(DeviceProxy* proxy)
    {
        proxy->BeginScene();
        proxy->SetRenderState(D3DRENDERSTATE_ZENABLE, 0);
        proxy->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, 0);
        proxy->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, 1);
        proxy->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
        proxy->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
        proxy->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        proxy->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        proxy->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        {
            UiCanvas::Scope ui;
            WorldMap::render(map(), nullptr, proxy, &render);
        }
        proxy->EndScene();
        WorldMap::onFrame();
    }

    void pointer(int x, int y, bool held)
    {
        g_cursor = {x, y};
        POINT p;
        Addr::getClientCursorPos(nullptr, &p);
        g_mouse.x = p.x;
        g_mouse.y = p.y;
        g_mouse.flags = held ? cMouse::leftHeld : 0;
        g_dragged = held;
    }
}

int Mappa::test(IDirectDraw7* ddraw, IDirectDrawSurface7* target, DeviceProxy* proxy, int w, int h, double x, double y, bool symbols,
    const std::function<void()>& picture, const std::function<void(const char*)>& more)
{
    DDSURFACEDESC2 desc{};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = desc.dwHeight = 8;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
    desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000};
    if (FAILED(ddraw->CreateSurface(&desc, &g_tile, nullptr)))
    {
        std::printf("mappa: la texture di prova\n");
        return 1;
    }
    DDSURFACEDESC2 lock{};
    lock.dwSize = sizeof(lock);
    if (SUCCEEDED(g_tile->Lock(nullptr, &lock, DDLOCK_WAIT, nullptr)))
    {
        for (int r = 0; r < 8; ++r) std::memset(static_cast<uint8_t*>(lock.lpSurface) + r * lock.lPitch, 0xFF, 32);
        g_tile->Unlock(nullptr);
    }

    const auto here = [](auto* f) { return reinterpret_cast<uintptr_t>(f); };
    Addr::g_pUiManager.address = here(&g_managerAt);
    Addr::cMouse_instance.address = here(&mouse);
    Addr::getClientCursorPos.address = here(&cursorPos);
    Addr::cUI_Control2_getAbsoluteRect.address = here(&rectOf);
    Addr::cEventMouseDown_vtable = here(&g_down);
    cUI_Manager& m = *g_managerAt;
    m.flags = cUI_Manager::inGame | cUI_Manager::windowsCreated | cUI_Manager::gameUiActive;
    m.window(cUI_Manager::Window::megamap) = map();
    map()->flags = cUI_Control2::visibleFlag;
    map()->width = 1024;
    map()->height = 768;
    size(0) = 2048;
    size(1) = 2816;
    if (symbols)
    {
        for (int sy = 90; sy < size(1) - 80; sy += 61)
        {
            for (int sx = 90; sx < size(0) - 80; sx += 83)
            {
                g_symbols.push_back({sx, sy});
            }
        }
    }
    const WorldMap::TestCalls calls = WorldMap::testParts(reinterpret_cast<void*>(&isDragged), g_was, reinterpret_cast<void*>(&gameLens),
        reinterpret_cast<void*>(&gameFrame));
    g_lens = reinterpret_cast<decltype(g_lens)>(calls.lens);
    g_frame = reinterpret_cast<decltype(g_frame)>(calls.frame);
    Patch::begin();
    UiCanvas::install();
    WorldMap::install();
    Patch::commit();

    pointer(w / 2, h / 2, false);
    scroll(0) = std::clamp(static_cast<int>(x) - 512, 0, 2048 - 1024);
    scroll(1) = std::clamp(static_cast<int>(y) - 384, 0, size(1) - 768);
    const ULONGLONG begin = GetTickCount64();
    int frames = 0;
    while (!(DDrawRhi::Mappa::complete() && frames > 8) && GetTickCount64() - begin < 60000)
    {
        draw(proxy);
        ++frames;
        Sleep(2);
    }
    std::printf("mappa: %s dopo %d fotogrammi, %.1f s\n", DDrawRhi::Mappa::complete() ? "intera" : "NON INTERA", frames, (GetTickCount64() - begin) / 1000.0);
    for (int i = 0; i < 12; ++i)
    {
        draw(proxy);
        DDrawRhi::Mappa::milliseconds();
        Sleep(4);
    }
    g_renders = 0;
    draw(proxy);
    std::printf("mappa: %.2f ms sulla scheda, la finestra del gioco disegna %d volte\n", DDrawRhi::Mappa::milliseconds(), g_renders);
    picture();

    int bad = 0;
    const auto view = [&] {
        // What the window was left with says where the canvas' corner is on the map; at the edges the view itself does.
        WorldMap::View v;
        WorldMap::view(v);
        return v;
    };
    const auto check = [&](const char* what) {
        const WorldMap::View v = view();
        DDSURFACEDESC2 l{};
        l.dwSize = sizeof(l);
        if (FAILED(target->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            std::printf("mappa: lo schermo non si legge\n");
            ++bad;
            return;
        }
        const auto at = [&](double px, double py) {
            const auto* p = static_cast<const uint8_t*>(l.lpSurface) + int(py) * l.lPitch + int(px) * 4;
            return std::array<int, 3>{p[2], p[1], p[0]};
        };
        int seen = 0, missing = 0, twice = 0, clicks = 0;
        WorldMap::Canvas c;
        WorldMap::canvas(c);
        // Where the button is to be: on the screen, also where the canvas goes beyond it.
        const double buttonX = c.left + (kButton[0] + kButton[2] / 2) * c.scale, buttonY = (c.top < 0 ? 2 : 1) * c.top + (kButton[1] + kButton[3] / 2) * c.scale;
        for (size_t i = 0; i < g_symbols.size(); ++i)
        {
            const double sx = (g_symbols[i].x - v.x) * v.scale, sy = (g_symbols[i].y - v.y) * v.scale;
            const double r = kHalf * v.symbol;
            if (sx < r + 6 || sy < r + 6 || sx > w - r - 7 || sy > h - r - 7)
            {
                continue;
            }
            if (std::abs(sx - buttonX) < kButton[2] * 0.5 * c.scale + r + 3 && std::abs(sy - buttonY) < kButton[3] * 0.5 * c.scale + r + 3)
            {
                continue;       // under the button
            }
            ++seen;
            const int before = missing;
            // Green goes to a half where the symbol is, against the painting just outside of it.
            const auto in = at(sx, sy);
            const bool there = in[0] > 120 && in[2] > 120;
            missing += !there;
            twice += there && in[0] > 215 && in[2] > 215 && in[1] < 40;
            // Its edges, to the pixel or so.
            int edges = 0;
            for (const auto& [dx, dy] : {std::pair{-1.0, 0.0}, {1.0, 0.0}, {0.0, -1.0}, {0.0, 1.0}})
            {
                const auto a = at(sx + dx * (r - 1.6), sy + dy * (r - 1.6)), b = at(sx + dx * (r + 1.6), sy + dy * (r + 1.6));
                edges += a[0] + a[2] - 2 * a[1] > b[0] + b[2] - 2 * b[1] + 60;
            }
            missing += there && edges < 4;
            if (missing != before) std::printf("  manca %d,%d sullo schermo a %.0f,%.0f\n", g_symbols[i].x, g_symbols[i].y, sx, sy);
            cEventMouse e{};
            e.vtable = Addr::cEventMouseDown_vtable;
            e.x = static_cast<int>(std::lround((sx - c.left) / c.scale));
            e.y = static_cast<int>(std::lround((sy - c.top) / c.scale));
            g_hit = -1;
            WorldMap::receiveEvent(map(), nullptr, &e, &event);
            clicks += g_hit != static_cast<int>(i);
            // Also on its edge, as large as it is on the screen.
            if (v.symbol > v.scale)
            {
                e.x = static_cast<int>(std::lround((sx + r * 0.7 - c.left) / c.scale));
                e.y = static_cast<int>(std::lround((sy - r * 0.7 - c.top) / c.scale));
                g_hit = -1;
                WorldMap::receiveEvent(map(), nullptr, &e, &event);
                clicks += g_hit != static_cast<int>(i);
            }
        }
        // The game's tiles are red, its button green.
        int red = 0;
        for (int py = 3; py < h; py += 16)
        {
            for (int px = 3; px < w; px += 16)
            {
                const auto p = at(px, py);
                red += p[0] > 240 && p[1] < 12 && p[2] < 12;
            }
        }
        const bool onScreen = buttonX > 0 && buttonY > 0 && buttonX < w && buttonY < h;
        const auto button = onScreen ? at(buttonX, buttonY) : std::array<int, 3>{};
        cEventMouse e{};
        e.vtable = Addr::cEventMouseDown_vtable;
        e.x = static_cast<int>(std::lround((buttonX - c.left) / c.scale));
        e.y = static_cast<int>(std::lround((buttonY - c.top) / c.scale));
        g_pressed = false;
        WorldMap::receiveEvent(map(), nullptr, &e, &event);
        const bool pressed = button[1] > 240 && button[0] < 12 && g_pressed;
        target->Unlock(nullptr);
        std::printf("mappa, %s: vista %.1f,%.1f x%.3f; %d segnalini, %d fuori posto o tagliati, %d doppi, %d clic sbagliati, %d punti della mappa del gioco, "
            "bottone %s\n", what, v.x, v.y, v.scale, seen, missing, twice, clicks, red, pressed ? "a posto" : "MANCA");
        bad += (symbols && !seen) + missing + twice + clicks + red + !pressed;
    };
    if (symbols)
    {
        check("ferma");
        const WorldMap::View c0 = view();
        // To every edge of the screen, then a drag.
        const auto stay = [&](int px, int py, int n) {
            pointer(px, py, false);
            for (int i = 0; i < n; ++i) { draw(proxy); Sleep(30); }
        };
        stay(0, 0, 220);
        check("angolo alto a sinistra");
        stay(w - 1, h - 1, 300);
        check("angolo basso a destra");
        pointer(w / 2, h / 2, true);
        draw(proxy);
        const WorldMap::View before = view();
        for (int i = 1; i <= 10; ++i)
        {
            pointer(w / 2 + i * 14, h / 2 + i * 9, true);
            draw(proxy);
        }
        const WorldMap::View after = view();
        check("mentre si trascina");
        pointer(w / 2 + 140, h / 2 + 90, false);
        draw(proxy);
        const double wentX = (before.x - after.x) * after.scale, wentY = (before.y - after.y) * after.scale;
        // The view stops at the map's edges.
        const bool wide = after.x > 0 && after.x + w / after.scale < 2048, high = after.y > 0 && after.y + h / after.scale < 2816;
        const bool wrong = (wide && std::abs(wentX - 140) > 2) || (high && std::abs(wentY - 90) > 2);
        if (wrong) std::printf("mappa: il trascinamento NON segue il puntatore\n");
        bad += wrong;
        std::printf("mappa: trascinata di 140,90 pixel, si muove di %.1f,%.1f\n", (before.x - after.x) * after.scale, (before.y - after.y) * after.scale);
        check("trascinata");

        // The wheel: the whole sheet, then as near as it goes with the pointer's place kept, then back to the game's own view.
        const auto wheel = [&](int notches, int px, int py) {
            pointer(px, py, false);
            const WorldMap::View from = view();
            for (int i = 0; i < std::abs(notches); ++i) WorldMap::wheel(notches < 0 ? -WHEEL_DELTA : WHEEL_DELTA);
            const ULONGLONG start = GetTickCount64();
            for (int i = 0; i < 70 || (!DDrawRhi::Mappa::complete() && GetTickCount64() - start < 30000); ++i) { draw(proxy); Sleep(8); }
            const WorldMap::View to = view();
            const double x0 = from.x + px / from.scale, y0 = from.y + py / from.scale, x1 = to.x + px / to.scale, y1 = to.y + py / to.scale;
            std::printf("mappa, rotella %d: da x%.3f a x%.3f, sotto il puntatore %.1f,%.1f poi %.1f,%.1f, %d disegni della finestra\n", notches, from.scale, to.scale,
                x0, y0, x1, y1, (g_renders = 0, draw(proxy), g_renders));
            return std::hypot(x1 - x0, y1 - y0) * to.scale;
        };
        wheel(-30, w / 2, h / 2);
        check("tutto il foglio");
        if (more) more("intera");
        // A place of the sheet pointed at from afar is under the pointer in the end, but where the sheet ends at the screen's edge. On its way it may
        // not be: at the game's own view a very wide screen shows nearly the whole breadth of the sheet.
        const int atX = w * 9 / 20, atY = h * 3 / 5;
        const auto pointed = [&](const WorldMap::View& v) { return std::pair(v.x + atX / v.scale, v.y + atY / v.scale); };
        const auto afar = pointed(view());
        wheel(30, atX, atY);
        wheel(30, atX, atY);
        const auto near_ = pointed(view());
        const WorldMap::View last = view();
        const bool sides = last.x < 0.5 || last.x + w / last.scale > 2047.5, ends = last.y < 0.5 || last.y + h / last.scale > 2815.5;
        const double slipped = std::hypot(sides ? 0.0 : near_.first - afar.first, ends ? 0.0 : near_.second - afar.second) * last.scale;
        check("da vicino");
        if (more) more("vicina");
        if (slipped > 3) std::printf("mappa: la rotella NON tiene il punto sotto il puntatore, %.1f pixel\n", slipped);
        bad += slipped > 3;
        wheel(-1, w * 2 / 5, h * 3 / 5);
        check("una tacca indietro");
        wheel(-30, w / 2, h / 2);
        wheel(1, w / 2, h / 2);
        check("una tacca avanti");
        wheel(30, w / 2, h / 2);
        wheel(-30, w / 2, h / 2);
        for (int i = 0; i < 30 && view().scale < c0.scale * 0.999f; ++i) wheel(1, w / 2, h / 2);
        std::printf("mappa: tacca dopo tacca torna a x%.4f (era x%.4f)\n", view().scale, c0.scale);
        bad += std::abs(view().scale - c0.scale) > 1e-4f;
        check("di nuovo come nel gioco");

        const auto colours = [&](const char* what, std::initializer_list<std::tuple<double, double, int, bool>> points) {
            DDSURFACEDESC2 l{};
            l.dwSize = sizeof(l);
            int wrongs = 0;
            if (FAILED(target->Lock(nullptr, &l, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
            {
                ++bad;
                return;
            }
            for (const auto& [px, py, colour, wanted] : points)
            {
                if (px < 0 || py < 0 || px >= w || py >= h) continue;
                const uint32_t p = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(l.lpSurface) + int(py) * l.lPitch + int(px) * 4) & 0xFFFFFF;
                if ((p == uint32_t(colour)) != wanted)
                {
                    ++wrongs;
                    std::printf("  %s: %06x a %.0f,%.0f\n", what, p, px, py);
                }
            }
            target->Unlock(nullptr);
            std::printf("mappa, %s: %s\n", what, wrongs ? "SBAGLIATA" : "a posto");
            bad += wrongs;
        };
        WorldMap::Canvas c;
        WorldMap::canvas(c);
        const auto cx = [&](double x) { return c.left + x * c.scale; };
        const auto cy = [&](double y) { return c.top + y * c.scale; };

        // The arrow at the screen's edge: once a frame.
        pointer(w - 1, h / 2, false);
        g_arrows = 0;
        draw(proxy);
        const int arrows = w / view().scale >= 2048 ? 0 : 1;       // the sheet ends there already
        std::printf("mappa: freccia al bordo %d volta\n", g_arrows);
        bad += g_arrows != arrows;

        // The lens: one, whole, in the middle, on the point under the pointer; and still on it while it closes and the pointer goes elsewhere.
        const int lx = w / 5, ly = h / 4;
        pointer(lx, ly, false);
        part<uint8_t>(0xC06BC) = 1;
        for (int i = 0; i < 10; ++i) { g_lenses = 0; draw(proxy); }
        const WorldMap::View v = view();
        const auto shows = [&](const char* what) {
            const double ex = v.x + lx / v.scale, ey = v.y + ly / v.scale;
            const bool right = g_lenses == 1 && std::abs(g_lensPoint[0] - ex) <= 2 && std::abs(g_lensPoint[1] - ey) <= 2;
            std::printf("mappa, lente %s: %d, sul punto %d,%d della mappa (il puntatore era a %.1f,%.1f), aperta %.1f%s\n", what, g_lenses, g_lensPoint[0], g_lensPoint[1], ex, ey,
                part<float>(0xC06C8), right ? "" : " SBAGLIATA");
            bad += !right;
        };
        shows("aperta");
        bad += part<float>(0xC06C8) < 0.95f || part<float>(0xC06C8) > 1.0f;
        colours("lente", {{cx(166), cy(126), 0x00FFFF, true}, {cx(858), cy(126), 0x00FFFF, true}, {cx(166), cy(642), 0x00FFFF, true}, {cx(858), cy(642), 0x00FFFF, true},
            {cx(512), cy(384), 0x00FFFF, true}, {cx(158), cy(384), 0x00FFFF, false}, {cx(866), cy(384), 0x00FFFF, false}});
        part<uint8_t>(0xC06BC) = 0;
        pointer(w * 4 / 5, h * 3 / 4, false);
        g_lenses = 0;
        draw(proxy);
        shows("che si chiude");
        for (int i = 0; i < 12; ++i) draw(proxy);

        // The marker carried: once, in the middle; the map does not move, also at an edge.
        state() |= 0x100;
        pointer(0, h / 2, false);
        const WorldMap::View still = view();
        for (int i = 0; i < 5; ++i) { draw(proxy); Sleep(10); }
        bad += std::abs(view().x - still.x) > 0.01f;
        colours("segno in mano", {{cx(492), cy(356), 0x0000FF, true}, {cx(532), cy(412), 0x0000FF, true}, {cx(484), cy(384), 0x0000FF, false}, {cx(540), cy(384), 0x0000FF, false}});
        state() &= ~0x100u;

        // The name of what the pointer is on: whole, wherever it is.
        g_name = true;
        for (const auto& [px, py] : {std::pair{w / 2 - 40, h / 2 - 30}, {w * 2 / 5, h * 2 / 3}, {w / 3, h / 3}, {w - 20, h / 2}, {w / 2, h - 12}, {w - 9, h - 9}})
        {
            pointer(px, py, false);
            draw(proxy);
            const double left = std::min<double>(px / c.scale + 34, w / c.scale - 2 - 148.0) * c.scale, top = std::min<double>(py / c.scale + 2, h / c.scale - 2 - 18.0) * c.scale;
            const double r = 3 * c.scale;
            colours("nome", {{left + r, top + r, 0xFFFF00, true}, {left + 73 * c.scale, top + 8 * c.scale, 0xFFFF00, true}, {left + 146 * c.scale - r, top + 16 * c.scale - r, 0xFFFF00, true}});
        }
        g_name = false;
    }
    std::printf(bad ? "mappa: %d SBAGLIATI\n" : "mappa: tutto a posto\n", bad);
    std::fflush(stdout);
    return bad ? 1 : 0;
}
