// The renderer with Ancaria's light, without the game: draws a scene of the world exported by motore\luce\
// esporta_motore.py (the composed ground, every drawing with its pieces of the game's sheets, the lamps) through the Direct3D 7
// calls the game makes, and saves the picture. The sheets come from Ancaria's pack (environment ANCARIA_PACK), loaded by
// the texture streaming as in the game. Compared with luce.exe, whose inputs are made on the CPU.
//   banco.exe SCENE.scn OUT.bmp [--ora=0..24] [--spenta] [--giri=N] [--secondi=T]
#include "ddraw9/backend.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/backend.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/world.h"
#include "ddrawrhi/device.h"
#include "settings/config/ddraw.h"
#include "settings/config/render.h"
#include "settings/config/debug.h"
#include "display/window_fit.h"
#include "log.h"

#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// The window's own files are not linked here: the picture has all of it.
RECT WindowFit::picture(int clientWidth, int clientHeight, int, int)
{
    return {0, 0, clientWidth, clientHeight};
}

namespace
{
    IDirectDraw7* g_ddraw = nullptr;
    IDirect3DDevice7* g_device = nullptr;
    IDirectDrawSurface7* g_primary = nullptr;
    IDirectDrawSurface7* g_target = nullptr;

    [[noreturn]] void fail(const char* what)
    {
        std::printf("errore: %s\n", what);
        std::exit(1);
    }

    struct Piece
    {
        int32_t page, x, y, u0, v0, u1, v1;     // pixels of the game's art
    };
    struct Picture
    {
        uint32_t number = 0;                    // in mixed.pak
        std::vector<Piece> pieces;
    };
    struct Sprite
    {
        int32_t picture, x, y, w, h, kind, row;
    };

    // A sheet of the game as its loader makes it (perf/texture_loader.cpp), its pixels from the pack.
    IDirectDrawSurface7* makeSheet(const char* name)
    {
        const DDrawRhi::AncariaPack::Picture* picture = DDrawRhi::AncariaPack::find(name);
        if (!picture)
        {
            std::printf("manca la pagina %s\n", name);
            std::exit(1);
        }
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        desc.dwWidth = picture->width;
        desc.dwHeight = picture->height;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        IDirectDrawSurface7* s = nullptr;
        DDrawRhi::TextureStream::Source source;
        source.type = 6;
        source.width = picture->width;
        source.height = picture->height;
        source.picture = picture;
        if (FAILED(g_ddraw->CreateSurface(&desc, &s, nullptr)) || !DDrawRhi::Surface::from(s)->stream(source))
        {
            fail("una pagina");
        }
        return s;
    }

    IDirectDrawSurface7* makeTexture(int w, int h, const uint8_t* bgra, int pitch)
    {
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        desc.dwWidth = w;
        desc.dwHeight = h;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        IDirectDrawSurface7* s = nullptr;
        if (FAILED(g_ddraw->CreateSurface(&desc, &s, nullptr)))
        {
            fail("una texture");
        }
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(s->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr)))
        {
            fail("scrivere una texture");
        }
        for (int y = 0; y < h; ++y)
        {
            std::memcpy(static_cast<uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch, bgra + size_t(y) * pitch, size_t(w) * 4);
        }
        s->Unlock(nullptr);
        return s;
    }

    void openDevice(HWND window, int w, int h)
    {
        using CreateEx = HRESULT(WINAPI*)(GUID*, LPVOID*, REFIID, IUnknown*);
        CreateEx create = nullptr;
        for (const DDraw9::Export& e : DDrawRhi::exports())
        {
            if (std::strcmp(e.name, "DirectDrawCreateEx") == 0)
            {
                create = reinterpret_cast<CreateEx>(e.proc);
            }
        }
        IDirect3D7* d3d = nullptr;
        if (!create || FAILED(create(nullptr, reinterpret_cast<LPVOID*>(&g_ddraw), IID_IDirectDraw7, nullptr)))
        {
            fail("il motore grafico non parte");
        }
        g_ddraw->SetCooperativeLevel(window, DDSCL_NORMAL | DDSCL_FPUPRESERVE);
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS;
        desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
        if (FAILED(g_ddraw->QueryInterface(IID_IDirect3D7, reinterpret_cast<void**>(&d3d))) ||
            FAILED(g_ddraw->CreateSurface(&desc, &g_primary, nullptr)))
        {
            fail("la superficie dello schermo");
        }
        desc = {};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
        desc.dwWidth = w;
        desc.dwHeight = h;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0}};
        if (FAILED(g_ddraw->CreateSurface(&desc, &g_target, nullptr)) || FAILED(d3d->CreateDevice(IID_IDirect3DHALDevice, g_target, &g_device)))
        {
            fail("il dispositivo Direct3D 7");
        }
        D3DVIEWPORT7 vp{0, 0, DWORD(w), DWORD(h), 0.0f, 1.0f};
        g_device->SetViewport(&vp);
    }

    struct Vertex
    {
        float x, y, z, rhw;
        DWORD color, specular;
        float u, v;
    };
    constexpr DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

    void quad(IDirectDrawSurface7* texture, float x, float y, float w, float h, DWORD specular, DWORD color = 0xFFFFFFFF,
        float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1)
    {
        g_device->SetTexture(0, texture);
        const Vertex v[4] = {{x, y, 0, 1, color, specular, u0, v0}, {x + w, y, 0, 1, color, specular, u1, v0},
            {x, y + h, 0, 1, color, specular, u0, v1}, {x + w, y + h, 0, 1, color, specular, u1, v1}};
        g_device->DrawPrimitive(D3DPT_TRIANGLESTRIP, kFvf, const_cast<Vertex*>(v), 4, 0);
    }

    void saveBmp(const char* path, int w, int h)
    {
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(g_target->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            fail("rileggere l'immagine");
        }
        BITMAPFILEHEADER f = {0x4D42, DWORD(54 + w * h * 4), 0, 0, 54};
        BITMAPINFOHEADER i = {40, w, -h, 1, 32, BI_RGB, DWORD(w * h * 4), 0, 0, 0, 0};
        FILE* o = nullptr;
        if (fopen_s(&o, path, "wb") || !o)
        {
            fail("scrivere l'immagine");
        }
        std::fwrite(&f, 1, sizeof(f), o);
        std::fwrite(&i, 1, sizeof(i), o);
        for (int y = 0; y < h; ++y)
        {
            std::fwrite(static_cast<uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch, 4, w, o);
        }
        std::fclose(o);
        g_target->Unlock(nullptr);
    }
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::printf("banco.exe SCENA.scn USCITA.bmp [--ora=0..24] [--spenta] [--giri=N] [--secondi=T]\n");
        return 2;
    }
    float hour = 12.5f, seconds = 0.0f;
    bool light = true;
    int turns = 1;
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a.rfind("--ora=", 0) == 0) hour = float(std::atof(a.c_str() + 6));
        else if (a.rfind("--secondi=", 0) == 0) seconds = float(std::atof(a.c_str() + 10));
        else if (a.rfind("--giri=", 0) == 0) turns = std::max(1, std::atoi(a.c_str() + 7));
        else if (a == "--spenta") light = false;
    }

    // The scene.
    FILE* f = nullptr;
    if (fopen_s(&f, argv[1], "rb") || !f)
    {
        fail("la scena non c'è");
    }
    char magic[4];
    uint32_t head[6];
    float art = 2.0f;
    std::fread(magic, 1, 4, f);
    std::fread(head, 4, 6, f);
    std::fread(&art, 4, 1, f);
    if (std::memcmp(magic, "SCN2", 4) != 0)
    {
        fail("non è una scena");
    }
    const int w = head[0], h = head[1];
    std::vector<uint8_t> ground(size_t(w) * h * 4), water(size_t(w) * h);
    std::fread(ground.data(), 1, ground.size(), f);
    std::fread(water.data(), 1, water.size(), f);
    struct Page { char name[33] = {}; IDirectDrawSurface7* surface = nullptr; };
    std::vector<Page> pages(head[5]);
    for (Page& p : pages)
    {
        std::fread(p.name, 1, 32, f);
    }
    std::vector<Picture> pictures(head[2]);
    for (Picture& p : pictures)
    {
        uint32_t what[2] = {};
        std::fread(what, 4, 2, f);
        p.number = what[0];
        p.pieces.resize(what[1]);
        std::fread(p.pieces.data(), sizeof(Piece), p.pieces.size(), f);
    }
    std::vector<Sprite> sprites(head[3]);
    std::fread(sprites.data(), sizeof(Sprite), sprites.size(), f);
    auto view = std::make_unique<DDrawRhi::Luce::View>();
    view->lamps = std::min(head[4], DDrawRhi::Luce::kLamps);
    for (uint32_t i = 0; i < view->lamps; ++i)
    {
        std::fread(&view->lamp[i], sizeof(float), 4, f);
        view->lamp[i].phase = i * 7.31f;
    }
    std::fclose(f);

    Log::init(L"banco.log");
    Config::ddraw.nvrhi = true;
    Config::ddraw.vulkan = false;
    const HWND window = CreateWindowW(L"STATIC", L"banco", WS_OVERLAPPEDWINDOW, 0, 0, 640, 360, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    openDevice(window, w, h);

    // The ground in tiles of 512 pixels, and the water again over it with its coverage.
    struct Tile { IDirectDrawSurface7* ground; IDirectDrawSurface7* water; int x, y, w, h; };
    std::vector<Tile> tiles;
    for (int y = 0; y < h; y += 512)
    {
        for (int x = 0; x < w; x += 512)
        {
            Tile t = {nullptr, nullptr, x, y, std::min(512, w - x), std::min(512, h - y)};
            t.ground = makeTexture(t.w, t.h, &ground[(size_t(y) * w + x) * 4], w * 4);
            std::vector<uint8_t> wet(size_t(t.w) * t.h * 4);
            bool any = false;
            for (int j = 0; j < t.h; ++j)
            {
                for (int i = 0; i < t.w; ++i)
                {
                    const size_t from = size_t(y + j) * w + x + i, to = (size_t(j) * t.w + i) * 4;
                    std::memcpy(&wet[to], &ground[from * 4], 3);
                    wet[to + 3] = water[from];
                    any = any || water[from];
                }
            }
            t.water = any ? makeTexture(t.w, t.h, wet.data(), t.w * 4) : nullptr;
            tiles.push_back(t);
        }
    }
    const auto loading = std::chrono::steady_clock::now();
    for (Page& p : pages)
    {
        p.surface = makeSheet(p.name);
    }
    for (Page& p : pages)
    {
        DDrawRhi::Surface::from(p.surface)->finishLoading();
    }
    const double loaded = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loading).count();
    const float unit = art * 0.5f;
    for (const Sprite& s : sprites)
    {
        const Picture& p = pictures[s.picture];
        const DDrawRhi::AncariaPack::Drawing* d = DDrawRhi::AncariaPack::drawing(p.number);
        if (d && (d->what & DDrawRhi::AncariaPack::Drawing::Trunk) && view->roots < DDrawRhi::Luce::kRoots &&
            DDrawRhi::Luce::root(view->root[view->roots], d->trunk, float(s.x), float(s.y), unit, float(s.row)))
        {
            ++view->roots;
        }
    }
    view->hour = hour;
    view->art = art;
    DDrawRhi::Luce::measure(true);

    D3DVIEWPORT7 vp{0, 0, DWORD(w), DWORD(h), 0.0f, 1.0f};
    double slowest = 0, total = 0;
    float ms = 0;
    for (int turn = 0; turn < turns; ++turn)
    {
        const auto start = std::chrono::steady_clock::now();
        view->seconds = seconds + turn / 60.0f;
        g_device->SetViewport(&vp);
        g_device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF000000, 1.0f, 0);
        g_device->BeginScene();
        g_device->SetRenderState(D3DRENDERSTATE_ZENABLE, FALSE);
        g_device->SetRenderState(D3DRENDERSTATE_LIGHTING, FALSE);
        g_device->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
        g_device->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
        g_device->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
        g_device->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
        g_device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        g_device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        g_device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        g_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        g_device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        g_device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        g_device->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTFG_POINT);
        g_device->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTFN_POINT);
        g_device->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        g_device->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        DDrawRhi::World::begin(g_device, 1.0f, light ? art : 0.0f);
        for (const Tile& t : tiles)
        {
            quad(t.ground, float(t.x), float(t.y), float(t.w), float(t.h), 0);
        }
        for (const Tile& t : tiles)
        {
            if (t.water)
            {
                quad(t.water, float(t.x), float(t.y), float(t.w), float(t.h), 3u << 24);
            }
        }
        for (const Sprite& s : sprites)
        {
            // As the engine marks them (WorldStatics, WorldLight::mark).
            using Drawing = DDrawRhi::AncariaPack::Drawing;
            const Drawing* d = DDrawRhi::AncariaPack::drawing(pictures[s.picture].number);
            const bool house = d ? (d->what & Drawing::Building) != 0 : s.kind == 2;
            DWORD kind = d && (d->what & Drawing::Floor) ? 4 : house ? d && (d->what & Drawing::Shines) ? 6 : 2 : 1;
            view->shines = view->shines || (d && (d->what & Drawing::Shines));
            DWORD mark = kind << 24 | DWORD(std::clamp(s.row * 2 + 0x4000, 0, 0xFFFF));
            if (d && d->bottom && kind != 4)
            {
                const float below = std::max(s.row - (s.y + d->bottom * art), 0.0f) + d->lower * art;
                const uint32_t volume = d->volume();
                mark = (kind | 0x40) << 24 | (volume & 0x3FF) << 14 | (volume >> 10 & 3) << 28 | (volume >> 12 & 1) << 31 |
                    DWORD(std::min(std::lround(below), 0x3FFFL));
            }
            for (const Piece& p : pictures[s.picture].pieces)
            {
                quad(pages[p.page].surface, s.x + p.x * art, s.y + p.y * art, (p.u1 - p.u0) * art, (p.v1 - p.v0) * art,
                    mark,
                    0xFF000000u | DWORD(p.u0) << 16 | DWORD(p.v0) << 8 | (DWORD(std::bit_width(unsigned(p.u1 - p.u0))) - 1) << 4 | (DWORD(std::bit_width(unsigned(p.v1 - p.v0))) - 1),
                    p.u0 / 256.0f, p.v0 / 256.0f, p.u1 / 256.0f, p.v1 / 256.0f);
            }
        }
        DDrawRhi::World::end(g_device, light ? view.get() : nullptr);
        g_device->EndScene();
        RECT to = {0, 0, 640, 360};
        g_primary->Blt(&to, g_target, nullptr, DDBLT_WAIT, nullptr);
        const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (turn > 10)
        {
            slowest = std::max(slowest, t);
            total += t;
        }
        ms = DDrawRhi::Luce::milliseconds();
    }
    saveBmp(argv[2], w, h);
    std::printf("%s: %dx%d, %zu disegni, %zu pagine (lette in %.0f ms), %u radici, %u lampade; luce %.3f ms sulla scheda", argv[2], w, h,
        sprites.size(), pages.size(), loaded, view->roots, view->lamps, ms);
    if (turns > 12)
    {
        std::printf("; fotogramma medio %.2f ms, il peggiore %.2f", total / (turns - 11), slowest);
    }
    std::printf("\n");
    std::fflush(stdout);
    ExitProcess(0);
}
