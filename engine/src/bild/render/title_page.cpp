// Ancaria's start page under the game's start menu (title_page.h). In the English exe: cUI_MainMenu::render 007128D0 moves and draws
// the pond (0075EF40, 0075ED40), its children (007277B0, called at 0071323E: the twelve tiles of the picture), then the entries of
// the screen shown.
#include "title_page.h"
#include "device_proxy.h"
#include "display/resolution.h"
#include "ddrawrhi/titolo.h"
#include "render/menu_pages.h"
#include "engine/build.h"
#include "engine/sacred_addr.h"
#include "sacred/mouse.h"
#include "sacred/ui.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui/ui_canvas.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <vector>

namespace
{
    using namespace Sacred;

    uintptr_t g_render = 0, g_childrenCall = 0, g_versionDraw = 0, g_entryRender = 0;
    const Sig::Entry kSigs[] = {
        {"cUI_MainMenu::render", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC 94 01 00 00 53 55 56 8B F1 57 F6 46 10 01 0F 84",
            0, Sig::Take::Match, &g_render},
        {"cUI_MainMenu::render's children", "89 50 58 E8 ?? ?? ?? ?? 8B 86 54 01 00 00 3B C3 75", 3, Sig::Take::Match, &g_childrenCall},
    };
    const Sig::Entry kEntrySigs[] = {
        {"cUI_StaticText64FX::render", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 8B 44 24 10 64 89 25 00 00 00 00 83 EC 44 56 57 8B F9 50 E8 ?? ?? ?? ?? F6 47 10 01 0F 84 ?? ?? ?? ?? 66 8B 4F 7C",
            0, Sig::Take::Match, &g_entryRender},
    };
    // cUI_Manager::render, 00759606: "2.28 ASE" at 969, 752, the last thing before the open dialog.
    const Sig::Entry kVersionSigs[] = {
        {"cUI_Manager::render's version", "8D 4C 24 4C C7 44 24 4C C9 03 00 00 C7 44 24 50 F0 02 00 00 57 6A FF 50 51 53 8B CE 66 C7 44 24 68 20 00 66 C7 44 24 6A 10 00 FF 52 18",
            35, Sig::Take::Match, &g_versionDraw},
    };

    using DrawFn = void(__fastcall*)(cUI_Window2* self, void* edx, IDirect3DDevice7* device);
    DrawFn g_origRender = nullptr, g_children = nullptr;
    using EntryFn = void(__fastcall*)(cUI_StaticText64FX* self, void* edx, IDirect3DDevice7* device);
    EntryFn g_origEntry = nullptr;
    std::vector<DDrawRhi::Titolo::Entry> g_entries;     // of the page being drawn
    IDirect3DDevice7* g_muted = nullptr;
    bool g_drawn = false, g_drawing = false;     // this frame; its entries are being drawn now
    bool g_hooked = false, g_shown = false;

    void unmute()
    {
        if (g_muted)
        {
            DDrawRhi::Titolo::mute(g_muted, false);
            g_muted = nullptr;
        }
    }

    DDrawRhi::Titolo::Place pagePlace()
    {
        return DDrawRhi::Titolo::place(static_cast<uint32_t>(Resolution::width()), static_cast<uint32_t>(Resolution::height()));
    }

    double sinceLast()
    {
        static LARGE_INTEGER s_frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
        static LARGE_INTEGER s_last = {};
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const double seconds = s_last.QuadPart ? double(now.QuadPart - s_last.QuadPart) / double(s_frequency.QuadPart) : 0.0;
        s_last = now;
        return seconds;
    }

    // An entry. The one under the mouse the game draws 36 times more, two units of the canvas apart, for a glow: at a large screen's scale the
    // copies come apart into little squares. On this page Titolo makes the glow, from the letters themselves.
    constexpr uint32_t kGlows = 0x400;      // in flags: the text answers to the mouse
    void __fastcall hookEntry(cUI_StaticText64FX* self, void* edx, IDirect3DDevice7* device)
    {
        const uint32_t glows = self->flags & kGlows;
        if (!g_drawing || !glows)
        {
            g_origEntry(self, edx, device);
            return;
        }
        self->flags &= ~kGlows;
        g_origEntry(self, edx, device);
        self->flags |= glows;
        const cMouse* mouse = cMouse::instance();
        if (self->visible() && mouse)
        {
            using namespace DDrawRhi;
            const UiRect r = self->absoluteRect();
            const bool under = mouse->x >= r.x && mouse->x <= r.x + self->width && mouse->y >= r.y && mouse->y <= r.y + self->height;
            g_entries.push_back({r.x + Titolo::kSealX - Titolo::kEntriesX, r.y + Titolo::kSealY - Titolo::kEntriesY,
                static_cast<float>(self->width), static_cast<float>(self->height), under});
        }
    }

    // The picture and the pond are drawn: from here on the menu's own things show.
    void __fastcall hookChildren(cUI_Window2* self, void* edx, IDirect3DDevice7* device)
    {
        g_children(self, edx, device);
        unmute();
    }

    // The version's text stands in the corner of the 1024x768 picture; on this page, which fills the screen, that would be somewhere on the
    // pond: here it goes to the corner of the screen.
    using DrawTextFn = uint32_t(__fastcall*)(void* font, void* edx, IDirect3DDevice7* device, const void* place, const wchar_t* text, int count, int what);
    uint32_t __fastcall drawVersion(void* font, void* table, IDirect3DDevice7* device, const void* place, const wchar_t* text, int count, int what)
    {
        const auto draw = reinterpret_cast<DrawTextFn>(static_cast<void**>(table)[6]);
        if (!g_drawn && !MenuPages::drawn())
        {
            return draw(font, nullptr, device, place, text, count, what);
        }
        const UiCanvas::Frame now = UiCanvas::frame();
        const UiCanvas::Placement at = UiCanvas::placement();
        const float left = std::floor(Resolution::width() - 1024.0f * at.scale), top = std::floor(Resolution::height() - 768.0f * at.scale);
        UiCanvas::FrameScope corner{{now.x + (left - at.originX) / at.scale, now.y + (top - at.originY) / at.scale, false}};
        return draw(font, nullptr, device, place, text, count, what);
    }

    // In place of `mov word ptr [esp+6Ah], 10h; call [edx+18h]`.
    __declspec(naked) void versionThunk()
    {
        __asm
        {
            mov word ptr [esp + 6Eh], 10h
            jmp drawVersion
        }
    }

    void __fastcall hookRender(cUI_Window2* self, void* edx, IDirect3DDevice7* device)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        bool drawn = false;
        if (self->visible() && proxy && device == proxy && DDrawRhi::Titolo::available())
        {
            const DDrawRhi::Titolo::Place place = pagePlace();
            const cMouse* mouse = cMouse::instance();
            DDrawRhi::Titolo::View view;
            view.left = place.left;
            view.top = place.top;
            view.scale = place.scale;
            view.mouseX = (UiCanvas::toPhysicalX(mouse->x) - place.left) / place.scale;
            view.mouseY = (UiCanvas::toPhysicalY(mouse->y) - place.top) / place.scale;
            view.pressed = (mouse->flags & cMouse::leftHeld) != 0;
            drawn = DDrawRhi::Titolo::draw(proxy->real(), view, sinceLast());
            const bool black = !drawn && DDrawRhi::Titolo::coming();
            if (black)
            {
                proxy->real()->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
            }
            if (drawn || black)
            {
                g_drawn = g_shown = true;
                g_muted = proxy->real();
                DDrawRhi::Titolo::mute(g_muted, true);
            }
        }
        g_entries.clear();
        g_drawing = drawn;
        g_origRender(self, edx, device);
        g_drawing = false;
        unmute();
        if (drawn)
        {
            DDrawRhi::Titolo::entries(g_entries.data(), static_cast<int>(g_entries.size()));
            DDrawRhi::Titolo::veil(proxy->real());
        }
    }
}

void TitlePage::install()
{
    if (!Config::ui.startPage || !Config::ddraw.nvrhi || Config::ddraw.vulkan || !UiCanvas::enabled() || reBorn() || !DDrawRhi::Titolo::available())
    {
        return;
    }
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Start page: the game's start menu was not found, its own picture stays");
        return;
    }
    g_children = reinterpret_cast<DrawFn>(g_childrenCall + 5 + *reinterpret_cast<const int32_t*>(g_childrenCall + 1));
    const bool entries = Sig::resolve(kEntrySigs) == 0;
    Patch::begin();
    const bool hooked = Patch::hook(g_origRender, g_render, &hookRender, "cUI_MainMenu::render");
    if (entries)
    {
        Patch::hook(g_origEntry, g_entryRender, &hookEntry, "cUI_StaticText64FX::render");
    }
    if (Patch::commit() && hooked && Patch::redirectCall(g_childrenCall, reinterpret_cast<const void*>(&hookChildren)))
    {
        DDrawRhi::Titolo::measure(Config::debug.d3dStats);
        DDrawRhi::Titolo::prepare(static_cast<uint32_t>(Resolution::height()));     // ready when the films end
        g_hooked = true;
        if (Sig::resolve(kVersionSigs) == 0)
        {
            uint8_t call[10] = {0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90};
            const int32_t to = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&versionThunk) - (g_versionDraw + 5));
            std::memcpy(call + 1, &to, sizeof(to));
            Patch::write(g_versionDraw, call, sizeof(call));
        }
        LOG("Start page: on");
    }
}

bool TitlePage::opening()
{
    return g_hooked && !g_shown && DDrawRhi::Titolo::available();
}

bool TitlePage::canvas(Canvas& out)
{
    if (!g_hooked || !DDrawRhi::Titolo::available())
    {
        return false;
    }
    using namespace DDrawRhi;
    const Titolo::Place page = pagePlace();
    out = {page.scale, std::floor(page.left + (Titolo::kSealX - Titolo::kEntriesX) * page.scale),
        std::floor(page.top + (Titolo::kSealY - Titolo::kEntriesY) * page.scale)};
    return true;
}

void TitlePage::onFrame()
{
    if (!g_drawn)
    {
        DDrawRhi::Titolo::rest();
    }
    g_drawn = false;
}
