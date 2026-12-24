// Ancaria's pages behind the game's other menu screens (menu_pages.h). In the English exe: cUI_Character::render2 0070F760 draws its
// children (007277B0), clears the depth, moves and draws the pond (0075EF40, 0075ED40 at 0070FA1B), the children again and then the
// heroes; cUI_Options, cUI_Savegame and cUI_Network draw their children and then what is not a child of theirs.
#include "menu_pages.h"
#include "device_proxy.h"
#include "ddrawrhi/pagine.h"
#include "display/resolution.h"
#include "render/frame_hooks.h"
#include "render/title_page.h"
#include "engine/sacred_addr.h"
#include "sacred/mouse.h"
#include "sacred/render.h"
#include "sacred/ui.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "ui/ui_canvas.h"
#include "ui/ui_windows.h"
#include "engine/build.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <string>

namespace
{
    using namespace Sacred;
    using DDrawRhi::Pagine::Page;

    uintptr_t g_pondCall = 0;
    const Sig::Entry kSigs[] = {
        {"cUI_Character::render2's pond", "55 E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 55 8B CE E8 ?? ?? ?? ?? 8B 8E AC 03 00 00", 8, Sig::Take::Match, &g_pondCall},
    };

    // The tiles by their numbers among the interface's textures: GUI_UW_CHAR_01 ..., GUI_OPTION_BACKGROUND00 ..., UW_OPTION_01 ...,
    // UW_OPTION_1_01 ...
    constexpr uint32_t kTiles = 12;
    struct Picture
    {
        uint32_t first;
        Page page;
    };
    constexpr uint32_t kNetwork = 0x176;
    constexpr Picture kPictures[] = {{0x13D, Page::Heroes}, {kNetwork, Page::Network}, {0x182, Page::Savegames}, {0x18E, Page::Options}};

    bool g_installed = false, g_drawn = false;      // this frame
    uint32_t g_hidden = 0;                          // the first of the tiles that are not drawn now
    uint32_t g_hiddenInside = 0;                    // ... and of the screen's inside the window
    bool g_noPond = false;

    // A cUI_Static2's texture.
    uint32_t textureOf(const cUI_Control2* control) { return *reinterpret_cast<const uint32_t*>(control + 1); }
    bool isTile(const cUI_Control2* control, uint32_t first)
    {
        return control->width == 256 && control->height == 256 && textureOf(control) - first < kTiles;
    }

    // The window's picture, if all of its tiles are there.
    const Picture* pictureOf(const cUI_Window2* window, const cUI_Control2*& tile)
    {
        uint32_t found[std::size(kPictures)] = {};
        for (const cUI_Control2* child : window->children)
        {
            for (size_t i = 0; child && i < std::size(kPictures); ++i)
            {
                if (isTile(child, kPictures[i].first))
                {
                    tile = child;
                    ++found[i];
                }
            }
        }
        for (size_t i = 0; i < std::size(kPictures); ++i)
        {
            if (found[i] == kTiles)
            {
                return &kPictures[i];
            }
        }
        return nullptr;
    }

    using RenderFn = uint32_t(__fastcall*)(cUI_Control2* self, void* edx, IDirect3DDevice7* device);
    RenderFn g_static = nullptr;
    uint32_t __fastcall hookStatic(cUI_Control2* self, void* edx, IDirect3DDevice7* device)
    {
        return g_hidden && isTile(self, g_hidden) || g_hiddenInside && isTile(self, g_hiddenInside) ? 0 : g_static(self, edx, device);
    }

    // The static pictures' class draws through hookStatic from the first page on.
    bool wrapStatic(const cUI_Control2* tile)
    {
        if (!g_static)
        {
            const RenderFn game = tile->vtable->render;
            g_static = game;
            if (!Patch::value(reinterpret_cast<uintptr_t>(&tile->vtable->render), &hookStatic))
            {
                g_static = nullptr;
            }
        }
        return g_static != nullptr;
    }

    using PondFn = void(__fastcall*)(void* pond, void* edx, IDirect3DDevice7* device);
    PondFn g_pond = nullptr;
    void __fastcall hookPond(void* pond, void* edx, IDirect3DDevice7* device)
    {
        if (!g_noPond)
        {
            g_pond(pond, edx, device);
        }
    }

    bool mayHavePage(const UiWindows::Owner& owner)
    {
        using W = cUI_Manager::Window;
        return owner.kind == UiWindows::Kind::Menu ? owner.index > 0 : owner.is(W::savegame) || owner.is(W::options) || owner.is(W::character);
    }

    // Before one of the manager's windows draws. True: end() after it.
    bool begin(const UiWindows::Owner& owner, IDirect3DDevice7* device)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!mayHavePage(owner) || !owner.object->visible() || !proxy || device != proxy || !DDrawRhi::Pagine::available())
        {
            return false;
        }
        const cUI_Control2* tile = nullptr;
        const Picture* picture = pictureOf(static_cast<const cUI_Window2*>(owner.object), tile);
        if (!picture || !wrapStatic(tile))
        {
            return false;
        }
        // The network window draws the choice of the hero inside itself, over its own picture: that one's page instead of the two.
        uint32_t inside = 0;
        if (picture->page == Page::Network)
        {
            const cUI_Network* net = static_cast<const cUI_Network*>(owner.object);
            const Picture* own = net->screen == cUI_Network::character && net->characterScreen ? pictureOf(net->characterScreen, tile) : nullptr;
            if (own && own->page == Page::Heroes)
            {
                inside = own->first;
                picture = own;
            }
        }
        const UiCanvas::Placement place = UiCanvas::placement();
        const cMouse* mouse = cMouse::instance();
        DDrawRhi::Titolo::View view;
        view.left = place.originX;
        view.top = place.originY;
        view.scale = place.scale;
        view.mouseX = static_cast<float>(mouse->x);
        view.mouseY = static_cast<float>(mouse->y);
        view.pressed = (mouse->flags & cMouse::leftHeld) != 0;
        if (!DDrawRhi::Pagine::draw(proxy->real(), picture->page, view))
        {
            if (!DDrawRhi::Pagine::coming(picture->page))
            {
                return false;
            }
            proxy->real()->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
        }
        g_drawn = true;
        g_hidden = inside ? kNetwork : picture->first;
        g_hiddenInside = inside;
        g_noPond = true;
        return true;
    }

    void end()
    {
        g_hidden = g_hiddenInside = 0;
        g_noPond = false;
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
}

void MenuPages::install()
{
    if (!Config::ui.menuPages || !Config::ddraw.nvrhi || Config::ddraw.vulkan || !UiCanvas::enabled() || reBorn() || !DDrawRhi::Pagine::available())
    {
        return;
    }
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Menu pages: the game's screens were not found, their own pictures stay");
        return;
    }
    g_pond = reinterpret_cast<PondFn>(g_pondCall + 5 + *reinterpret_cast<const int32_t*>(g_pondCall + 1));
    if (!Patch::redirectCall(g_pondCall, reinterpret_cast<const void*>(&hookPond)))
    {
        return;
    }
    DDrawRhi::Pagine::measure(Config::debug.d3dStats);
    UiWindows::setBackdrop({&begin, &end});
    g_installed = true;
    LOG("Menu pages: on");
}

bool MenuPages::drawn()
{
    return g_drawn;
}

namespace
{
    // The loading: its own frame is being flipped; how far what follows has come out of it (below 0: nothing to come out of); in the world,
    // not from the menus.
    bool g_loadingFlip = false, g_loadingWorld = false;
    Page g_loadingPage = Page::Loading;     // the picture the game chose, made anew; Page::count: its own
    float g_unveil = -1.0f;
    LONGLONG g_unveilTick = 0;

    // The device, if it draws into the back buffer now.
    IDirect3DDevice7* onBack(dxDriver7* driver)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        IDirect3DDevice7* device = proxy ? proxy->real() : nullptr;
        if (!g_installed || !device || !driver || !driver->back || !DDrawRhi::Pagine::available())
        {
            return nullptr;
        }
        IDirectDrawSurface7* target = nullptr;
        if (FAILED(device->GetRenderTarget(&target)) || !target)
        {
            return nullptr;
        }
        target->Release();
        return target == driver->back ? device : nullptr;
    }
}

// The stone seal is loadgame.bmp, savegame.bmp and LoadingUW01.bmp; the start's pictures (loading0.bmp, loading1.bmp) are what the game falls
// back to where its settings name none.
void MenuPages::loadingPicture(const char* path)
{
    std::string name = path ? path : "";
    name = name.substr(name.find_last_of("\\/") + 1);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static constexpr const char* kSeal[] = {"loadgame.bmp", "savegame.bmp", "loadinguw01.bmp", "loading0.bmp", "loading1.bmp"};
    g_loadingPage = name == "loadinguw00.bmp" ? Page::Demon
        : std::any_of(std::begin(kSeal), std::end(kSeal), [&](const char* n) { return name == n; }) ? Page::Loading : Page::count;
    // On the way from the menus into the world the game picks one of a list. This edition's names the seal alone and leaves the demon to the
    // start, which the opening covers: here the two take turns.
    if (name.rfind("loadinguw", 0) == 0 && !TitlePage::opening() && !FrameHooks::engine())
    {
        static bool s_demon = (GetTickCount64() >> 5 & 1) != 0;
        s_demon = !s_demon;
        g_loadingPage = s_demon ? Page::Demon : Page::Loading;
    }
    if (Config::debug.d3dStats)
    {
        LOG("Loading screen: the picture is {}{}", name,
            g_loadingPage == Page::count ? " (the game's own stays)" : g_loadingPage == Page::Demon ? ", drawn as the demon" : ", drawn as the seal");
    }
}

void MenuPages::beforeFlip(dxDriver7* driver)
{
    if (g_loadingFlip || g_unveil < 0.0f)
    {
        return;
    }
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    const float dt = g_unveilTick ? static_cast<float>(now.QuadPart - g_unveilTick) / static_cast<float>(rate.QuadPart) : 0.0f;
    g_unveilTick = now.QuadPart;
    // The first pictures of the world take long: they do not count for more than a moment.
    g_unveil = std::min(g_unveil + std::clamp(dt, 0.004f, 0.034f) / (g_loadingWorld ? 0.45f : 0.90f), 1.0f);
    IDirect3DDevice7* device = onBack(driver);
    if (!device || !DDrawRhi::Pagine::unveil(device, g_unveil) || g_unveil >= 1.0f)
    {
        g_unveil = -1.0f;
        g_unveilTick = 0;
    }
}

bool MenuPages::loading(dxDriver7* driver, float percent)
{
    IDirect3DDevice7* device = g_loadingPage != Page::count ? onBack(driver) : nullptr;
    if (!device)
    {
        return false;
    }
    // From the menus their own thread calls, over and over while another one loads. In the world the thread that loads or saves does, at
    // every step of it: a frame now and then, so that it takes no longer for it.
    static ULONGLONG s_last = 0;
    const ULONGLONG now = GetTickCount64();
    g_loadingWorld = FrameHooks::engine() != nullptr;
    if (g_loadingWorld && percent < 100.0f && now - s_last < 30)
    {
        return true;
    }
    s_last = now;
    const DDrawRhi::Titolo::Place place = DDrawRhi::Pagine::place(Resolution::width(), Resolution::height());
    DDrawRhi::Titolo::View view;
    view.left = place.left;
    view.top = place.top;
    view.scale = place.scale;
    view.mouseX = view.mouseY = -4000.0f;
    // Over the world the seal stands before it, dimmed; the menus go dark.
    DDrawRhi::Pagine::progress(percent / 100.0f, g_loadingWorld ? 0.16f : 0.0f);
    if (!DDrawRhi::Pagine::draw(device, g_loadingPage, view))
    {
        return false;
    }
    g_loadingFlip = true;
    FrameHooks::flip();
    g_loadingFlip = false;
    g_unveil = 0.0f;
    g_unveilTick = 0;
    return true;
}

void MenuPages::onFrame()
{
    if (g_installed)
    {
        DDrawRhi::Pagine::onFrame(sinceLast());
    }
    g_drawn = false;
}
