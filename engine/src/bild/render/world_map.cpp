// The world map over the whole screen (world_map.h). In the English exe: cUI_Megamap, render 006C9F60 (docs/RE_NOTES.md, "World map").
#include "world_map.h"
#include "device_proxy.h"
#include "ddrawrhi/mappa.h"
#include "display/resolution.h"
#include "engine/build.h"
#include "render/frame_hooks.h"
#include "sacred/mouse.h"
#include "sacred/ui.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui/ui_state.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace
{
    using namespace Sacred;
    namespace Mappa = DDrawRhi::Mappa;

    // The parts of cUI_Megamap used here.
    constexpr size_t kSizeX = 0xC0160, kSizeY = 0xC0162;        // int16: the sheet's, 2048x2816
    constexpr size_t kScrollX = 0xC016C, kScrollY = 0xC0170;    // int32: the map's pixel in the window's corner
    constexpr size_t kMembers[4] = {0xC0440, 0xC04BC, 0xC0544, 0xC0600};    // its controls, drawn after the border: buttons, a marker's popup
    constexpr size_t kState = 0xC0154;                          // uint32: bit 8 while the pointer carries the player's own marker
    constexpr uint32_t kCarries = 0x100;
    constexpr size_t kPressed = 0xC06BC, kLens = 0xC06C8;       // uint8: the button is held on the map; float: how far the lens is open, 0 to 1
    constexpr size_t kLensX = 0xC0438, kLensY = 0xC043C;        // int32: what the lens shows, in the window
    constexpr size_t kTray = 0xC0538;                           // int32 x, y, int16 w, h: over it the window does not scroll by itself
    template <class T> T& at(cUI_Control2* map, size_t offset) { return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(map) + offset); }
    uint32_t& stateOf(cUI_Control2* map) { return at<uint32_t>(map, kState); }
    int16_t& sizeOf(cUI_Control2* map, size_t at) { return *reinterpret_cast<int16_t*>(reinterpret_cast<uint8_t*>(map) + at); }
    int32_t& scrollOf(cUI_Control2* map, size_t at) { return *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(map) + at); }

    constexpr int kWide = 1024, kHigh = 768;                    // the game's view
    // What the game shows of the map inside its black border.
    constexpr float kInLeft = 70.0f, kInTop = 70.0f, kInRight = 954.0f, kInBottom = 698.0f;
    constexpr int kEdgeStep = 4;                                // what the window scrolls by itself at its edges, each time it draws
    constexpr uint32_t kNameBox = 0x7F7F7F7F;                   // the colour behind the name of what the pointer is on

    // While the map is dragged the window moves its scroll by the way the pointer went since it last drew: the function that says whether it is
    // (6C9FBE), where it keeps the pointer (6C9FC7), its call that draws the lens (6CA84F), and the last one, that draws its metal frame,
    // the window's children (6CACB5).
    uintptr_t g_isDragged = 0, g_pointerWas = 0, g_lensCall = 0, g_frameCall = 0;
    const Sig::Entry kSigs[] = {
        {"cUI_Megamap::render's drag", "E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? A1 ?? ?? ?? ?? 3B F8 74 10 8B 8D 6C 01 0C 00", 8, Sig::Take::Rel32, &g_isDragged},
        {"cUI_Megamap's last pointer", "E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 84 C0 74 ?? A1 ?? ?? ?? ?? 3B F8 74 10 8B 8D 6C 01 0C 00", 17, Sig::Take::Abs32, &g_pointerWas},
        {"cUI_Megamap::render's lens", "8D B4 24 8C 00 00 00 8B FC F3 A5 53 E8 ?? ?? ?? ?? 83 C4 44", 12, Sig::Take::Match, &g_lensCall},
        {"cUI_Megamap::render's frame", "8B C8 E8 ?? ?? ?? ?? 53 8B CD E8 ?? ?? ?? ?? 8B 8C 24 B4 01 00 00 5F 5E 5D 64 89 0D", 10, Sig::Take::Match, &g_frameCall},
    };
    struct LensArgs { uint32_t values[17]; };       // passed on as they are
    uint32_t(__cdecl* g_lens)(LensArgs) = nullptr;
    uint32_t(__fastcall* g_frame)(cUI_Window2* map, void*, IDirect3DDevice7* device) = nullptr;
    constexpr float kEdgeSpeed = 480.0f;                        // units a second, at the screen's edges
    constexpr int kJump = 48;                                   // a scroll of the game's own beyond this is a place it wants shown

    bool g_installed = false;
    // The view: the map's point in the screen's corner. Lives while the map is open.
    float g_x = 0.0f, g_y = 0.0f;
    bool g_open = false;
    int g_left[2] = {};             // the scroll the window was left with
    bool g_dragging = false;
    float g_grabX = 0.0f, g_grabY = 0.0f;       // the cursor at the last frame
    int g_lensAt[2] = {};                       // what the lens shows, on the map
    LONGLONG g_tick = 0;

    // While the game's window draws.
    bool g_drawing = false, g_last = false, g_after = false, g_inLens = false, g_carrying = false;
    int g_edgeX = 0, g_edgeY = 0;       // -1, 1: the cursor it reads is at that edge
    std::optional<UiCanvas::FrameScope> g_buttons;
    std::vector<UiCanvas::Bounds> g_drawn, g_controls;      // what it draws on its border, now and in the last frame: buttons that are no children

    struct Pass
    {
        int scrollX, scrollY;
        UiCanvas::Frame frame;
        UiCanvas::Bounds region;        // of the screen
    };

    bool sizeKnown(cUI_Control2* map)
    {
        return sizeOf(map, kSizeX) == static_cast<int>(Mappa::kWide) && sizeOf(map, kSizeY) == static_cast<int>(Mappa::kHigh);
    }

    cUI_Control2* mapWindow()
    {
        return g_installed && UiState::exclusive() == cUI_Manager::Window::megamap ? UiState::exclusiveWindow() : nullptr;
    }

    float width() { return static_cast<float>(Resolution::width()); }
    float height() { return static_cast<float>(Resolution::height()); }
    float scale() { return Mappa::fit(0, 0, static_cast<uint32_t>(Resolution::width()), static_cast<uint32_t>(Resolution::height())).scale; }

    WorldMap::Canvas canvasNow()
    {
        const float s = scale();
        return {s, std::floor((width() - kWide * s) * 0.5f), std::floor((height() - kHigh * s) * 0.5f)};
    }

    void keepInside()
    {
        const float s = scale();
        const auto inside = [](float at, float shown, float map) { return shown >= map ? (map - shown) * 0.5f : std::clamp(at, 0.0f, map - shown); };
        g_x = inside(g_x, width() / s, Mappa::kWide);
        g_y = inside(g_y, height() / s, Mappa::kHigh);
        // Whole pixels of the screen, so that names and symbols stand still on the painting.
        g_x = std::round(g_x * s) / s;
        g_y = std::round(g_y * s) / s;
    }

    // The scroll the game's window would have for this view, in the canvas.
    float scrollX() { const auto c = canvasNow(); return g_x + c.left / c.scale; }
    float scrollY() { const auto c = canvasNow(); return g_y + c.top / c.scale; }

    // The game's window scrolled to a place of its own choice (opened, a quest chosen): the view follows.
    void follow(cUI_Control2* map)
    {
        const auto c = canvasNow();
        g_x = scrollOf(map, kScrollX) - c.left / c.scale;
        g_y = scrollOf(map, kScrollY) - c.top / c.scale;
        keepInside();
    }

    void leave(cUI_Control2* map)
    {
        g_left[0] = std::clamp(static_cast<int>(std::lround(scrollX())), 0, std::max(sizeOf(map, kSizeX) - kWide, 0));
        g_left[1] = std::clamp(static_cast<int>(std::lround(scrollY())), 0, std::max(sizeOf(map, kSizeY) - kHigh, 0));
        scrollOf(map, kScrollX) = g_left[0];
        scrollOf(map, kScrollY) = g_left[1];
    }

    // The pass that shows the part of the screen [x0, x1) x [y0, y1).
    Pass passFor(cUI_Control2* map, float x0, float y0, float x1, float y1)
    {
        const auto c = canvasNow();
        const float midX = g_x + (x0 + x1) * 0.5f / c.scale, midY = g_y + (y0 + y1) * 0.5f / c.scale;
        Pass p;
        // Not beyond the map's edges, where the game's window does not go either: its border's width there had no symbols before.
        p.scrollX = std::clamp(static_cast<int>(std::lround(midX)) - kWide / 2, 0, std::max(sizeOf(map, kSizeX) - kWide, 0));
        p.scrollY = std::clamp(static_cast<int>(std::lround(midY)) - kHigh / 2, 0, std::max(sizeOf(map, kSizeY) - kHigh, 0));
        p.frame = {p.scrollX - scrollX(), p.scrollY - scrollY(), true};
        p.region = {x0, y0, x1, y1};
        return p;
    }

    UiCanvas::Bounds extent(const void* verts, DWORD count, UINT stride)
    {
        UiCanvas::Bounds r{1e9f, 1e9f, -1e9f, -1e9f};
        for (DWORD i = 0; i < count; ++i)
        {
            const float* at = reinterpret_cast<const float*>(static_cast<const uint8_t*>(verts) + size_t(i) * stride);
            r.left = std::min(r.left, at[0]);
            r.right = std::max(r.right, at[0]);
            r.top = std::min(r.top, at[1]);
            r.bottom = std::max(r.bottom, at[1]);
        }
        return r;
    }

    struct Grid
    {
        int columns, rows;
        int count() const { return columns * rows; }
        void rect(int n, float& x0, float& y0, float& x1, float& y1) const
        {
            const int c = n % columns, r = n / columns;
            x0 = std::floor(width() * c / columns);
            x1 = std::floor(width() * (c + 1) / columns);
            y0 = std::floor(height() * r / rows);
            y1 = std::floor(height() * (r + 1) / rows);
        }
        int at(float x, float y) const
        {
            const int c = std::clamp(static_cast<int>(x * columns / width()), 0, columns - 1), r = std::clamp(static_cast<int>(y * rows / height()), 0, rows - 1);
            return r * columns + c;
        }
    };
    Grid grid()
    {
        const float s = scale();
        // A symbol's half within the border is still drawn whole: a little less than the inside.
        const auto parts = [](float shown, float inside) { return std::max(1, static_cast<int>(std::ceil(shown / (inside - 24.0f)))); };
        return {parts(width() / s, kInRight - kInLeft), parts(height() / s, kInBottom - kInTop)};
    }

    double sinceLast()
    {
        static const double s_rate = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return double(f.QuadPart); }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const double seconds = g_tick ? (now.QuadPart - g_tick) / s_rate : 0.0;
        g_tick = now.QuadPart;
        return std::clamp(seconds, 0.0, 0.1);
    }

    // On a screen wider than 8:3 the map fills the width and the canvas is higher than the screen. What the window has at its top and bottom
    // (the buttons, on the border) moves in by as much: by how far for something in the middle of which is `y`, in the canvas' units.
    float beyond()
    {
        const auto c = canvasNow();
        return std::max(0.0f, -c.top / c.scale);
    }
    float shiftAt(float y)
    {
        const float by = beyond();
        return by <= 0.0f ? 0.0f : y >= std::min(kInBottom, kHigh - by) ? -by : y <= std::max(kInTop, by) ? by : 0.0f;
    }

    // One of the window's own controls, if there is one at that place: it starts with a table of the exe's.
    cUI_Control2* member(cUI_Control2* map, size_t at)
    {
        static const auto s_exe = [] {
            const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
            return std::pair{base, base + nt->OptionalHeader.SizeOfImage};
        }();
        auto* control = reinterpret_cast<cUI_Control2*>(reinterpret_cast<uint8_t*>(map) + at);
        const auto table = reinterpret_cast<uintptr_t>(control->vtable);
        return table > s_exe.first && table < s_exe.second ? control : nullptr;
    }

    // A button or another control of the window at the canvas' point; `y` becomes the window's own.
    bool controlAt(cUI_Control2* map, int x, int& y)
    {
        for (const UiCanvas::Bounds& r : g_controls)
        {
            const int own = y - static_cast<int>(std::lround(shiftAt((r.top + r.bottom) * 0.5f)));
            if (x >= r.left && x < r.right && own >= r.top && own < r.bottom)
            {
                y = own;
                return true;
            }
        }
        const auto over = [&](cUI_Control2* control) {
            if (!control || !control->visible() || control->width >= kWide - 24 || control->height >= kHigh - 24)
            {
                return false;
            }
            const UiRect r = control->absoluteRect();
            const int own = y - static_cast<int>(std::lround(shiftAt(r.y + r.height * 0.5f)));
            if (x < r.x || x >= r.x + r.width || own < r.y || own >= r.y + r.height)
            {
                return false;
            }
            y = own;
            return true;
        };
        // Its children are the frame's pieces, not drawn: there is map in their place.
        for (size_t at : kMembers)
        {
            if (over(member(map, at)))
            {
                return true;
            }
        }
        return false;
    }

    // Whether the window would let the map follow the pointer, or scroll at its edges: neither while the pointer carries the marker.
    bool carries(cUI_Control2* map) { return (stateOf(map) & kCarries) != 0; }
    bool dragged(cUI_Control2* map)
    {
        return !carries(map) && (reinterpret_cast<uint32_t(__thiscall*)(cMouse*)>(g_isDragged)(cMouse::instance()) & 0xFF) != 0;
    }

    // Dragging and scrolling at the screen's edges.
    void move(cUI_Control2* map)
    {
        const float dt = static_cast<float>(sinceLast()), s = scale();
        float x, y;
        UiCanvas::cursor(x, y);
        const bool drags = dragged(map);
        if (drags && g_dragging)
        {
            g_x -= (x - g_grabX) / s;
            g_y -= (y - g_grabY) / s;
        }
        g_dragging = drags;
        g_grabX = x;
        g_grabY = y;
        g_edgeX = g_edgeY = 0;
        if (!drags && !carries(map))
        {
            g_edgeX = x < 1.0f ? -1 : x > width() - 2.0f ? 1 : 0;
            g_edgeY = y < 1.0f ? -1 : y > height() - 2.0f ? 1 : 0;
            g_x += kEdgeSpeed * dt * g_edgeX;
            g_y += kEdgeSpeed * dt * g_edgeY;
        }
    }

    // The window's lens on the map: once, in the middle of the screen, over all parts.
    uint32_t __cdecl lens(LensArgs args)
    {
        if (!g_drawing)
        {
            return g_lens(args);
        }
        if (!g_last)
        {
            return 0;
        }
        UiCanvas::clearRegion();
        UiCanvas::FrameScope frame{{0.0f, 0.0f, true}};
        g_inLens = true;
        const uint32_t result = g_lens(args);
        g_inLens = false;
        return result;
    }

    // The window's frame of metal is as large as the canvas: in the middle of a map that fills the screen there is none.
    uint32_t __fastcall frame(cUI_Window2* map, void* edx, IDirect3DDevice7* device) { return g_drawing ? 0 : g_frame(map, edx, device); }

    // Before the window draws a part: it is to draw at just this scroll, whatever it does by itself first. A pointer that did not move
    // drags nothing; at the screen's edge the window shows an arrow and takes a step, so it starts one before.
    void still(cUI_Control2* map, const Pass& pass)
    {
        int x, y;
        UiCanvas::frameCursor(x, y);
        const int left = at<int32_t>(map, kTray), top = at<int32_t>(map, kTray + 4);
        if (x >= left && x <= left + at<int16_t>(map, kTray + 8) && y >= top && y <= top + at<int16_t>(map, kTray + 10))
        {
            g_edgeX = g_edgeY = 0;
        }
        UiCanvas::frameCursor(x, y);
        reinterpret_cast<int*>(g_pointerWas)[0] = x;
        reinterpret_cast<int*>(g_pointerWas)[1] = y;
        scrollOf(map, kScrollX) = pass.scrollX - g_edgeX * kEdgeStep;
        scrollOf(map, kScrollY) = pass.scrollY - g_edgeY * kEdgeStep;
    }
}

void WorldMap::install()
{
    if (!Config::ui.worldMap || !Config::ddraw.nvrhi || Config::ddraw.vulkan || !UiCanvas::enabled() || reBorn() || !Mappa::available())
    {
        return;
    }
    if (!g_lens && Sig::resolve(kSigs) != 0)
    {
        LOG("World map: this game's window is another one, it stays as it is");
        return;
    }
    if (!g_lens)
    {
        const auto callee = [](uintptr_t call) { return call + 5 + *reinterpret_cast<const int32_t*>(call + 1); };
        g_lens = reinterpret_cast<decltype(g_lens)>(callee(g_lensCall));
        g_frame = reinterpret_cast<decltype(g_frame)>(callee(g_frameCall));
        if (!Patch::redirectCall(g_lensCall, reinterpret_cast<const void*>(&lens)) || !Patch::redirectCall(g_frameCall, reinterpret_cast<const void*>(&frame)))
        {
            return;
        }
    }
    Mappa::measure(Config::debug.d3dStats);
    g_installed = true;
    LOG("World map: on, over the whole screen");
}

WorldMap::TestCalls WorldMap::testParts(void* isDragged, int* pointerWas, void* lensOfTheGame, void* frameOfTheGame)
{
    g_isDragged = reinterpret_cast<uintptr_t>(isDragged);
    g_pointerWas = reinterpret_cast<uintptr_t>(pointerWas);
    g_lens = reinterpret_cast<decltype(g_lens)>(lensOfTheGame);
    g_frame = reinterpret_cast<decltype(g_frame)>(frameOfTheGame);
    return {reinterpret_cast<void*>(&lens), reinterpret_cast<void*>(&frame)};
}

void WorldMap::onFrame()
{
    if (!g_installed)
    {
        return;
    }
    DeviceProxy* proxy = DeviceProxy::instance();
    if (!mapWindow())
    {
        g_open = false;
        g_tick = 0;
        g_dragging = false;
    }
    if (proxy)
    {
        Mappa::onFrame(proxy->real(), FrameHooks::engine() != nullptr);
    }
    if (Config::debug.d3dStats && g_open)
    {
        static ULONGLONG s_next = 0;
        if (GetTickCount64() >= s_next)
        {
            s_next = GetTickCount64() + 5000;
            LOG("World map: {:.2f} ms, view {:.0f},{:.0f}", Mappa::milliseconds(), g_x, g_y);
        }
    }
}

bool WorldMap::canvas(Canvas& out)
{
    cUI_Control2* map = mapWindow();
    if (!map || !Mappa::available() || !sizeKnown(map))
    {
        return false;
    }
    out = canvasNow();
    return true;
}

void WorldMap::view(View& out)
{
    out = {g_x, g_y, scale()};
}

bool WorldMap::owns(const cUI_Control2* object)
{
    cUI_Control2* map = mapWindow();
    return map && map == object && Mappa::available() && sizeKnown(map);
}

void WorldMap::shown(cUI_Window2*, bool)
{
    g_open = false;
    g_controls.clear();
}

uint32_t WorldMap::render(cUI_Control2* self, void* edx, IDirect3DDevice7* device, RenderFn original)
{
    DeviceProxy* proxy = DeviceProxy::instance();
    if (!proxy || device != proxy || !self->visible())
    {
        return original(self, edx, device);
    }
    if (!g_open || std::abs(scrollOf(self, kScrollX) - g_left[0]) > kJump || std::abs(scrollOf(self, kScrollY) - g_left[1]) > kJump)
    {
        if (!g_open && Config::debug.uiTrace)
        {
            for (size_t at : kMembers)
            {
                if (cUI_Control2* c = member(self, at))
                {
                    const UiRect r = c->absoluteRect();
                    LOG("World map: control +{:X} table {:x} flags {:x} at {},{} {}x{}", at, reinterpret_cast<uintptr_t>(c->vtable), c->flags, r.x, r.y, r.width, r.height);
                }
                else
                {
                    LOG("World map: no control at +{:X}", at);
                }
            }
        }
        follow(self);
        g_open = true;
    }
    move(self);
    keepInside();
    Mappa::View view;
    view.x = g_x;
    view.y = g_y;
    view.scale = scale();
    if (!Mappa::draw(proxy->real(), view))
    {
        // Its small pictures are still being read: the game's own until then, in the canvas.
        leave(self);
        return original(self, edx, device);
    }

    // The part with the cursor last: what it points at is what the window remembers.
    const Grid parts = grid();
    float x, y;
    UiCanvas::cursor(x, y);
    const int under = parts.at(x, y);
    uint32_t result = 0;
    bool jumped = false;
    g_carrying = carries(self);
    const int edgeX = g_edgeX, edgeY = g_edgeY;
    for (int n = 0; n < parts.count() && !jumped; ++n)
    {
        const int part = n == parts.count() - 1 ? under : n < under ? n : n + 1;
        float x0, y0, x1, y1;
        parts.rect(part, x0, y0, x1, y1);
        const Pass pass = passFor(self, x0, y0, x1, y1);
        g_last = part == under;
        g_after = false;
        g_drawing = true;
        // The lens opens and closes a little with each drawing: only the last one counts.
        const float open = at<float>(self, kLens);
        const int32_t lensX = at<int32_t>(self, kLensX), lensY = at<int32_t>(self, kLensY);
        {
            UiCanvas::RegionScope region{pass.region};
            UiCanvas::FrameScope frame{pass.frame};
            g_edgeX = g_last ? edgeX : 0;
            g_edgeY = g_last ? edgeY : 0;
            still(self, pass);
            if (g_last)
            {
                at<int32_t>(self, kLensX) = g_lensAt[0] - pass.scrollX;
                at<int32_t>(self, kLensY) = g_lensAt[1] - pass.scrollY;
            }
            result = original(self, edx, device);
            g_buttons.reset();
        }
        g_drawing = false;
        if (g_last)
        {
            g_lensAt[0] = at<int32_t>(self, kLensX) + pass.scrollX;
            g_lensAt[1] = at<int32_t>(self, kLensY) + pass.scrollY;
        }
        else
        {
            at<float>(self, kLens) = open;
            at<int32_t>(self, kLensX) = lensX;
            at<int32_t>(self, kLensY) = lensY;
        }
        if (Config::debug.uiTrace && UiCanvas::tracing() && (scrollOf(self, kScrollX) != pass.scrollX || scrollOf(self, kScrollY) != pass.scrollY))
        {
            LOG("World map: part {} scrolled by itself, {},{} to {},{}", part, pass.scrollX, pass.scrollY, scrollOf(self, kScrollX), scrollOf(self, kScrollY));
        }
        jumped = std::abs(scrollOf(self, kScrollX) - pass.scrollX) > kJump || std::abs(scrollOf(self, kScrollY) - pass.scrollY) > kJump;
    }
    if (jumped)
    {
        follow(self);
    }
    g_controls.swap(g_drawn);
    g_drawn.clear();
    leave(self);
    return result;
}

uint32_t WorldMap::receiveEvent(cUI_Control2* self, void* edx, cEvent* event, EventFn original)
{
    cEventMouse* mouse = cEventMouse::of(event);
    if (!mouse || !g_open)
    {
        return original(self, edx, event);
    }
    const int savedX = mouse->x, savedY = mouse->y;
    if (int own = savedY; controlAt(self, savedX, own))
    {
        mouse->y = own;
        UiCanvas::FrameScope frame{{0.0f, static_cast<float>(savedY - own), true}};
        const uint32_t result = original(self, edx, event);
        mouse->y = savedY;
        return result;
    }
    const auto c = canvasNow();
    const float x = savedX * c.scale + c.left, y = savedY * c.scale + c.top;
    const Grid parts = grid();
    float x0, y0, x1, y1;
    parts.rect(parts.at(x, y), x0, y0, x1, y1);
    const Pass pass = passFor(self, x0, y0, x1, y1);
    scrollOf(self, kScrollX) = pass.scrollX;
    scrollOf(self, kScrollY) = pass.scrollY;
    mouse->x = static_cast<int>(std::lround(savedX - pass.frame.x));
    mouse->y = static_cast<int>(std::lround(savedY - pass.frame.y));
    uint32_t result;
    {
        UiCanvas::FrameScope frame{pass.frame};
        result = original(self, edx, event);
    }
    mouse->x = savedX;
    mouse->y = savedY;
    if (std::abs(scrollOf(self, kScrollX) - pass.scrollX) > kJump || std::abs(scrollOf(self, kScrollY) - pass.scrollY) > kJump)
    {
        follow(self);
    }
    leave(self);
    return result;
}

bool WorldMap::drawing()
{
    return g_drawing;
}

int WorldMap::cursorInside(int at, int size)
{
    if (!g_drawing)
    {
        return at;
    }
    const int edge = size == kWide ? g_edgeX : g_edgeY;
    return edge < 0 ? 0 : edge > 0 ? size - 1 : std::clamp(at, 2, size - 3);
}

bool WorldMap::leavesOut(DWORD fvf, const void* verts, DWORD count, UINT stride, bool textured)
{
    if (g_inLens)
    {
        return false;
    }
    const auto moved = [](float y) { g_buttons.emplace(UiCanvas::Frame{0.0f, y, true}); };
    if (g_after)
    {
        if (g_last && verts && count && (fvf & D3DFVF_XYZRHW))
        {
            const UiCanvas::Bounds r = extent(verts, count, stride);
            const float x = (r.left + r.right) * 0.5f, y = (r.top + r.bottom) * 0.5f;
            if (beyond() > 0.0f)
            {
                moved(shiftAt(y));
            }
            if ((x < kInLeft || x > kInRight || y < kInTop || y > kInBottom) && r.right - r.left < kWide / 4 && r.bottom - r.top < kHigh / 4)
            {
                g_drawn.push_back(r);
            }
        }
        return !g_last;
    }
    if (!textured && count == 10)
    {
        // The border: what follows are the window's buttons, in the canvas.
        g_after = true;
        if (g_last)
        {
            UiCanvas::clearRegion();
            // The buttons read the cursor before they draw: in the frame of those on its half of the screen.
            float x, y;
            UiCanvas::cursor(x, y);
            moved(y < height() * 0.5f ? beyond() : -beyond());
        }
        return true;
    }
    if (count != 4 || !textured || !verts || !(fvf & D3DFVF_XYZRHW))
    {
        return false;
    }
    const UiCanvas::Bounds r = extent(verts, count, stride);
    if (g_carrying && std::abs(r.left + r.right - kWide) < 2.0f && std::abs(r.top + r.bottom - kHigh) < 2.0f)
    {
        // While the marker is carried the window has its picture in the middle: of the screen, once.
        if (g_last)
        {
            UiCanvas::clearRegion();
            moved(0.0f);
        }
        return !g_last;
    }
    if (!g_buttons && (fvf & D3DFVF_DIFFUSE) && *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(verts) + 16) == kNameBox)
    {
        if (!g_last)
        {
            // Only the part with the pointer names it: in the others the pointer stands at the window's edge, where there may be a symbol too
            // (the same one, seen from both parts, had its name twice). Nothing more of this part is drawn, it is the last thing on the map.
            g_after = true;
            return true;
        }
        // The name of what the pointer is on, the last thing drawn on the map: over the parts' borders, and all of it on the screen.
        const UiCanvas::Bounds screen = UiCanvas::screenBounds();
        const UiCanvas::Frame now = UiCanvas::frame();
        UiCanvas::clearRegion();
        g_buttons.emplace(UiCanvas::Frame{now.x + std::min(0.0f, screen.right - 2.0f - r.right), now.y + std::min(0.0f, screen.bottom - 2.0f - r.bottom), false});
        return false;
    }
    // One of the map's tiles, 256x256 each.
    return r.right - r.left > 250.0f && r.bottom - r.top > 250.0f;
}
