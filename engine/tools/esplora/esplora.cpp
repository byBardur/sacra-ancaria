// The world of Sacred drawn by the engine without the game: SacredBild's own world code (GroundMesh, WorldStatics, FrameHooks) with
// Ancaria's light (WorldLight) on the map files of the install, through a stand-in for the parts of the exe they hook (gioco.h).
// With --foto it draws a few frames, saves the last one and ends; without, it is a window to walk the world in.
//   esplora.exe [--gioco=FOLDER] [--a=GX,GY] [--zoom=0.5..2] [--ora=0..24] [--misura=2560x1440] [--foto=OUT.bmp] [--giri=N]
//               [--secondi=T] [--sotterraneo] [--spenta] [--originale] [--smaa=0..3] [--mip]
//   esplora.exe --elenco=LUOGHI.txt ...: one picture for each line of the list, see main()
//   esplora.exe --cammina=PIXELS A SECOND --tappe=GX,GY;GX,GY... [--installato] [--memoria=MB]: a walk in real time, and how smooth it was
// The sheets come from Ancaria's packs (environment ANCARIA_PACK, a list with ';'), else from the game's texture.pak.
#include "game/caravan.h"
#include "finestre.h"
#include "display/monitor.h"
#include "dati.h"
#include "gioco.h"
#include "mappa.h"
#include "regia.h"

#include "ddraw9/backend.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/backend.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/hdr.h"
#include "ddrawrhi/luce.h"
#include "ddrawrhi/apertura.h"
#include "ddrawrhi/pagine.h"
#include "ddrawrhi/titolo.h"
#include "ddrawrhi/device.h"
#include "game/film.h"
#include "render/menu_tour.h"
#include "game/language.h"
#include "overlay/overlay.h"
#include "ui/note.h"
#include "ui/heroes_page.h"
#include "ui/options_page.h"
#include "render/crowd.h"
#include "render/device_proxy.h"
#include "render/footprints.h"
#include "render/light_pace.h"
#include "render/smoke.h"
#include "render/snowfall.h"
#include "render/storm.h"
#include "render/filter.h"
#include "render/weather.h"
#include "render/far_tiles.h"
#include "render/world_light.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/display.h"
#include "settings/config/render.h"
#include "settings/config/ui.h"
#include "rhi/rhi.h"
#include "log.h"

#include <fstream>
#include <filesystem>
#include <windowsx.h>
#include <dbghelp.h>
#include <psapi.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "psapi.lib")

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <string>
#include <thread>
#include <tuple>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>
#include <vector>

namespace
{
    IDirectDraw7* g_ddraw = nullptr;
    IDirect3DDevice7* g_real = nullptr;
    IDirectDrawSurface7* g_primary = nullptr;
    IDirectDrawSurface7* g_target = nullptr;

    [[noreturn]] void fail(const std::string& what)
    {
        std::printf("errore: %s\n", what.c_str());
        std::fflush(stdout);
        ExitProcess(1);
    }

    // Where it went wrong, by the program's own symbols.
    LONG WINAPI crashed(EXCEPTION_POINTERS* e)
    {
        const HANDLE process = GetCurrentProcess();
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        char where[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, where, MAX_PATH);
        if (char* slash = std::strrchr(where, '\\'))
        {
            *slash = 0;
        }
        if (!SymInitialize(process, where, TRUE))
        {
            SymSetSearchPath(process, where);       // the engine did it already
        }
        SymRefreshModuleList(process);
        const EXCEPTION_RECORD& r = *e->ExceptionRecord;
        std::printf("caduto (programma a %p): codice %08lX a %p, %s %p\n", static_cast<void*>(GetModuleHandleW(nullptr)), r.ExceptionCode, r.ExceptionAddress,
            r.NumberParameters > 1 && r.ExceptionInformation[0] ? "scrivendo" : "leggendo",
            r.NumberParameters > 1 ? reinterpret_cast<void*>(r.ExceptionInformation[1]) : nullptr);
        CONTEXT c = *e->ContextRecord;
        STACKFRAME64 f = {};
        f.AddrPC = {c.Eip, 0, AddrModeFlat};
        f.AddrFrame = {c.Ebp, 0, AddrModeFlat};
        f.AddrStack = {c.Esp, 0, AddrModeFlat};
        for (int i = 0; i < 24 && StackWalk64(IMAGE_FILE_MACHINE_I386, process, GetCurrentThread(), &f, &c, nullptr, SymFunctionTableAccess64,
                                    SymGetModuleBase64, nullptr) && f.AddrPC.Offset; ++i)
        {
            alignas(SYMBOL_INFO) char room[sizeof(SYMBOL_INFO) + 256] = {};
            auto* symbol = reinterpret_cast<SYMBOL_INFO*>(room);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = 255;
            IMAGEHLP_LINE64 line = {sizeof(line)};
            DWORD64 into = 0;
            DWORD column = 0;
            const bool named = SymFromAddr(process, f.AddrPC.Offset, &into, symbol) != FALSE;
            const bool lined = SymGetLineFromAddr64(process, f.AddrPC.Offset - (i ? 1 : 0), &column, &line) != FALSE;
            std::printf("  %08llX %s +%llX  %s:%lu\n", f.AddrPC.Offset, named ? symbol->Name : "?", into, lined ? line.FileName : "", lined ? line.LineNumber : 0);
        }
        std::fflush(stdout);
        ExitProcess(3);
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
        if (FAILED(g_ddraw->CreateSurface(&desc, &g_target, nullptr)))
        {
            fail("la superficie da disegnare");
        }
        // The depth buffer, as the game attaches one.
        IDirectDrawSurface7* depth = nullptr;
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_ZBUFFER | DDPF_STENCILBUFFER, 0, {32}, {8}, {0x00FFFFFF}, {0xFF000000}, {0}};
        if (FAILED(g_ddraw->CreateSurface(&desc, &depth, nullptr)) || FAILED(g_target->AddAttachedSurface(depth)))
        {
            fail("la profondità");
        }
        if (FAILED(d3d->CreateDevice(IID_IDirect3DTnLHalDevice, g_target, &g_real)) &&
            FAILED(d3d->CreateDevice(IID_IDirect3DHALDevice, g_target, &g_real)))
        {
            fail("il dispositivo Direct3D 7");
        }
        D3DVIEWPORT7 vp{0, 0, DWORD(w), DWORD(h), 0.0f, 1.0f};
        g_real->SetViewport(&vp);
    }

    bool saveBmp(const std::string& path, int w, int h)
    {
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(g_target->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            return false;
        }
        BITMAPFILEHEADER f = {0x4D42, DWORD(54 + w * h * 4), 0, 0, 54};
        BITMAPINFOHEADER i = {40, w, -h, 1, 32, BI_RGB, DWORD(w * h * 4), 0, 0, 0, 0};
        FILE* o = nullptr;
        const bool open = fopen_s(&o, path.c_str(), "wb") == 0 && o;
        if (open)
        {
            std::fwrite(&f, 1, sizeof(f), o);
            std::fwrite(&i, 1, sizeof(i), o);
            for (int y = 0; y < h; ++y)
            {
                std::fwrite(static_cast<uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch, 4, w, o);
            }
            std::fclose(o);
        }
        g_target->Unlock(nullptr);
        return open;
    }

    // A part of the picture, as it is, after what the file holds already.
    bool g_grey = false;        // --grigio: of every pixel only how bright it is, a byte
    float g_gate[4] = {};       // --portale

    bool appendRaw(FILE* out, const RECT& part)
    {
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(g_target->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            return false;
        }
        static std::vector<uint8_t> grey;
        const size_t wide = size_t(part.right - part.left);
        grey.resize(g_grey ? wide * size_t(part.bottom - part.top) : 0);
        bool written = true;
        for (LONG y = part.top; y < part.bottom; ++y)
        {
            const uint8_t* from = static_cast<uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch + size_t(part.left) * 4;
            if (!g_grey)
            {
                written = std::fwrite(from, 4, wide, out) == wide && written;
                continue;
            }
            uint8_t* to = grey.data() + size_t(y - part.top) * wide;
            for (size_t x = 0; x < wide; ++x)
            {
                to[x] = static_cast<uint8_t>((from[x * 4] * 29u + from[x * 4 + 1] * 150u + from[x * 4 + 2] * 77u + 128u) >> 8);
            }
        }
        g_target->Unlock(nullptr);
        if (g_grey)
        {
            written = std::fwrite(grey.data(), 1, grey.size(), out) == grey.size();
        }
        return written;     // nobody reads them any more: it ends by itself
    }

    void present(HWND window)
    {
        RECT client;
        GetClientRect(window, &client);
        POINT at = {0, 0};
        ClientToScreen(window, &at);
        OffsetRect(&client, at.x, at.y);
        g_primary->Blt(&client, g_target, nullptr, DDBLT_WAIT, nullptr);
    }

    // --hdr=WHITE,PEAK[,OUT.bin]: shown as on a monitor in HDR whose white and brightest are so many nits, whatever the monitor is. OUT: the last
    // picture as that monitor gets it: width, height, then for every pixel its ten bits of red, green and blue (HDR10).
    nvrhi::StagingTextureHandle g_backCopy;
    uint32_t g_backWidth = 0, g_backHeight = 0;

    void keepBack(nvrhi::ICommandList* cmd, nvrhi::ITexture* back)
    {
        const nvrhi::TextureDesc& t = back->getDesc();
        if (!g_backCopy || g_backWidth != t.width || g_backHeight != t.height)
        {
            g_backWidth = t.width;
            g_backHeight = t.height;
            g_backCopy = DDrawRhi::Context::device()->createStagingTexture(nvrhi::TextureDesc().setWidth(t.width).setHeight(t.height).setFormat(t.format)
                .setDebugName("back buffer copy").setInitialState(nvrhi::ResourceStates::CopyDest).setKeepInitialState(true), nvrhi::CpuAccessMode::Read);
        }
        if (g_backCopy)
        {
            cmd->copyTexture(g_backCopy, nvrhi::TextureSlice(), back, nvrhi::TextureSlice());
        }
    }

    bool saveBack(const std::string& path)
    {
        std::scoped_lock lock(DDrawRhi::Context::lock());
        DDrawRhi::Context::flush(true);
        size_t pitch = 0;
        const auto* bits = g_backCopy ? static_cast<const uint8_t*>(DDrawRhi::Context::device()->mapStagingTexture(g_backCopy, nvrhi::TextureSlice(),
            nvrhi::CpuAccessMode::Read, &pitch)) : nullptr;
        FILE* o = nullptr;
        if (!bits || fopen_s(&o, path.c_str(), "wb") != 0 || !o)
        {
            return false;
        }
        std::fwrite(&g_backWidth, 4, 1, o);
        std::fwrite(&g_backHeight, 4, 1, o);
        for (uint32_t y = 0; y < g_backHeight; ++y)
        {
            std::fwrite(bits + size_t(y) * pitch, 4, g_backWidth, o);
        }
        std::fclose(o);
        DDrawRhi::Context::device()->unmapStagingTexture(g_backCopy);
        return true;
    }

    std::string g_home;     // the folder the program was started in: pictures go there, the working folder is the game's

    std::string absolute(const std::string& path)
    {
        char full[MAX_PATH * 2] = {};
        return GetFullPathNameA(path.c_str(), sizeof(full), full, nullptr) ? full : path;
    }

    // ---- The window ----
    struct Place { const char* name; double gx, gy; };
    constexpr Place kPlaces[] = {{"città", 3440, 2560}, {"fiume", 3165, 2964}, {"quercia", 537, 3087}};
    struct Hand
    {
        bool dragging = false, quit = false, days = false, photo = false;
        POINT last = {};
        double zoom = 0.5;
        bool light = true;
        int look = 0;
    } g_hand;

    void go(double gx, double gy) { Gioco::toWorld(gx, gy, Gioco::settings.x, Gioco::settings.y); }

    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wide, LPARAM low)
    {
        Gioco::Settings& s = Gioco::settings;
        RECT client;
        GetClientRect(window, &client);
        const double scale = double(s.width) / std::max<LONG>(1, client.right);
        switch (message)
        {
        case WM_CLOSE:
        case WM_DESTROY: g_hand.quit = true; return 0;
        case WM_LBUTTONDOWN:
            g_hand.dragging = true;
            g_hand.last = {GET_X_LPARAM(low), GET_Y_LPARAM(low)};
            SetCapture(window);
            return 0;
        case WM_LBUTTONUP: g_hand.dragging = false; ReleaseCapture(); return 0;
        case WM_MOUSEMOVE:
            if (g_hand.dragging)
            {
                s.x -= (GET_X_LPARAM(low) - g_hand.last.x) * scale * s.zoom;
                s.y -= (GET_Y_LPARAM(low) - g_hand.last.y) * scale * s.zoom;
                g_hand.last = {GET_X_LPARAM(low), GET_Y_LPARAM(low)};
            }
            return 0;
        case WM_MOUSEWHEEL: g_hand.zoom = std::clamp(g_hand.zoom * std::pow(0.88, GET_WHEEL_DELTA_WPARAM(wide) / 120.0), 0.5, 2.0); return 0;
        case WM_KEYDOWN:
            if (wide >= '1' && wide < '1' + std::size(kPlaces))
            {
                go(kPlaces[wide - '1'].gx, kPlaces[wide - '1'].gy);
            }
            switch (wide)
            {
            case VK_ESCAPE: g_hand.quit = true; break;
            case 'L': g_hand.light = !g_hand.light; break;
            case 'O': s.original = !s.original; Gioco::dropTextures(); break;
            case 'T': g_hand.days = !g_hand.days; break;
            case 'S': s.dungeon = !s.dungeon; break;
            case 'H': s.floor = (s.floor + 1) % 4; break;
            case 'F': g_hand.photo = true; break;
            case 'V': DDrawRhi::Luce::look(g_hand.look = (g_hand.look + 1) % 7); break;
            default: break;
            }
            return 0;
        default: break;
        }
        return DefWindowProcW(window, message, wide, low);
    }

    double now()
    {
        static LARGE_INTEGER s_frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return double(t.QuadPart) / double(s_frequency.QuadPart);
    }

    // The process's address space (32 bit: 2 GB in the game) and the largest piece still free of it.
    struct Space { size_t used = 0, largest = 0, code = 0, files = 0; };
    Space space()
    {
        Space s;
        MEMORY_BASIC_INFORMATION m;
        SYSTEM_INFO system;
        GetSystemInfo(&system);     // up to four gigabytes, in a copy with the large address aware bit
        const uint64_t end = reinterpret_cast<uintptr_t>(system.lpMaximumApplicationAddress);
        for (uint64_t p = 0; p < end && VirtualQuery(reinterpret_cast<void*>(uintptr_t(p)), &m, sizeof(m)); p = reinterpret_cast<uintptr_t>(m.BaseAddress) + uint64_t(m.RegionSize))
        {
            if (m.State == MEM_FREE)
            {
                s.largest = std::max(s.largest, size_t(m.RegionSize));
            }
            else
            {
                s.used += m.RegionSize;
                (m.Type == MEM_IMAGE ? s.code : m.Type == MEM_MAPPED ? s.files : s.largest) += m.Type == MEM_PRIVATE ? 0 : m.RegionSize;
            }
        }
        return s;
    }

    // What the engine and the driver hold beside code and files: how much in pieces of which size.
    std::string pieces()
    {
        struct Kind { size_t bytes[6] = {}; int count[6] = {}; } mine, shared;
        MEMORY_BASIC_INFORMATION m;
        const auto put = [&](DWORD type, size_t bytes) {
            if (type == MEM_IMAGE || !bytes)
            {
                return;
            }
            Kind& k = type == MEM_MAPPED ? shared : mine;
            const int c = bytes >= 64u << 20 ? 0 : bytes >= 16u << 20 ? 1 : bytes >= 4u << 20 ? 2 : bytes >= 1u << 20 ? 3 : bytes >= 256u << 10 ? 4 : 5;
            k.bytes[c] += bytes;
            ++k.count[c];
        };
        void* base = nullptr;
        DWORD type = 0;
        size_t bytes = 0;
        for (uint8_t* p = nullptr; p < reinterpret_cast<uint8_t*>(0x7FFF0000) && VirtualQuery(p, &m, sizeof(m)); p = static_cast<uint8_t*>(m.BaseAddress) + m.RegionSize)
        {
            if (m.State != MEM_FREE && m.AllocationBase == base)
            {
                bytes += m.RegionSize;
                continue;
            }
            put(type, bytes);
            base = m.State == MEM_FREE ? nullptr : m.AllocationBase;
            bytes = m.State == MEM_FREE ? 0 : m.RegionSize;
            type = m.Type;
        }
        put(type, bytes);
        std::string out;
        const char* const names[] = {"da 64 MB in su", "16-64", "4-16", "1-4", "256K-1M", "piu' piccoli"};
        for (const auto& [name, k] : {std::pair{"privata", &mine}, std::pair{"condivisa", &shared}})
        {
            out += std::string(out.empty() ? "" : "; ") + name + ":";
            for (int i = 0; i < 6; ++i)
            {
                char part[96];
                sprintf_s(part, " %zu MB in %d (%s)", k->bytes[i] >> 20, k->count[i], names[i]);
                out += k->count[i] ? part : "";
            }
        }
        return out;
    }

    // --pezzi: the large ones, one by one: megabytes, protection (400: written by the CPU, read by the card), what it is.
    bool g_tell = false;
    void large(const char* when)
    {
        if (!g_tell)
        {
            return;
        }
        std::map<std::string, std::pair<int, size_t>> groups;
        MEMORY_BASIC_INFORMATION m;
        uint8_t* p = nullptr;
        while (p < reinterpret_cast<uint8_t*>(0x7FFF0000) && VirtualQuery(p, &m, sizeof(m)))
        {
            void* const base = m.State == MEM_FREE ? nullptr : m.AllocationBase;
            const DWORD protect = m.AllocationProtect, type = m.Type;
            size_t bytes = 0, committed = 0;
            DWORD now = 0;
            do
            {
                bytes += m.RegionSize;
                committed += m.State == MEM_COMMIT ? m.RegionSize : 0;
                now |= m.State == MEM_COMMIT ? m.Protect : 0;
                p = static_cast<uint8_t*>(m.BaseAddress) + m.RegionSize;
            } while (base && p < reinterpret_cast<uint8_t*>(0x7FFF0000) && VirtualQuery(p, &m, sizeof(m)) && m.State != MEM_FREE && m.AllocationBase == base);
            if (base && type == MEM_PRIVATE && bytes >= 2u << 20)
            {
                char key[96];
                sprintf_s(key, "%5.1f MB (usati %5.1f) prot %lx/%lx", bytes / 1048576.0, committed / 1048576.0, protect, now);
                auto& g = groups[key];
                ++g.first;
                g.second += bytes;
            }
        }
        std::printf("-- %s\n", when);
        for (const auto& [key, g] : groups)
        {
            std::printf("   %3d x %s = %zu MB\n", g.first, key.c_str(), g.second >> 20);
        }
    }

    size_t g_mapOpen = 0;       // the address space in use before the engine started: this program and the map's files
    double g_steps = 0;         // --gradini: that many seconds of the walk with each of LightPace's steps, one after the other

    // --pezzi-del-fotogramma
    void tellParts()
    {
        std::string all;
        for (const auto& [name, time] : DDrawRhi::Context::parts())
        {
            all += std::format(" {} {:.2f}", name, time);
        }
        if (!all.empty())
        {
            std::printf("pezzi del fotogramma, ms:%s\n", all.c_str());
        }
    }

    // --cammina: the camera goes along the places at that many of the game's pixels a second, as a hero would, in real time; how
    // smooth it was is told at the end.
    void stroll(HWND window, const std::vector<std::pair<double, double>>& places, double speed, bool light)
    {
        Gioco::Settings& s = Gioco::settings;
        std::vector<std::pair<double, double>> way;
        for (const auto& [gx, gy] : places)
        {
            double x, y;
            Gioco::toWorld(gx, gy, x, y);
            way.push_back({x, y});
        }
        s.x = way[0].first;
        s.y = way[0].second;
        std::vector<double> times;
        std::vector<float> card;
        Space most = space();
        std::string mostPieces;
        size_t leastFree = most.largest;
        uint64_t waited = 0;
        uint32_t mostWaiting = 0, blank = 0;
        size_t next = 1;
        const double start = now();
        double before = start, looked = start;
        int step = 0;
        size_t changed = 0;
        while (next < way.size())
        {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
            {
                DispatchMessageW(&m);
            }
            const double t = now(), passed = std::min(0.1, t - before);
            if (times.size() || t != before)
            {
                times.push_back((t - before) * 1000.0);
            }
            before = t;
            s.seconds += passed;
            double go = speed * passed;
            while (go > 0 && next < way.size())
            {
                const double dx = way[next].first - s.x, dy = way[next].second - s.y, d = std::hypot(dx, dy);
                if (d <= go)
                {
                    s.x = way[next].first;
                    s.y = way[next].second;
                    go -= d;
                    ++next;
                    continue;
                }
                s.x += dx / d * go;
                s.y += dy / d * go;
                go = 0;
            }
            Config::render.luce = light;
            if (g_steps > 0 && t - start > g_steps * (step + 1))
            {
                const auto& to = LightPace::kSteps[static_cast<size_t>(++step) % LightPace::kSteps.size()];
                Config::render.luceSize = to.size;
                DDrawRhi::Luce::lighter(to.lighter);
                std::printf("gradino %d%s: ", to.size, to.lighter ? "L" : "");
                changed = times.size();
            }
            if (changed && times.size() == changed + 8)
            {
                std::printf("i fotogrammi dopo");
                for (size_t i = changed; i < times.size(); ++i)
                {
                    std::printf(" %.1f", times[i]);
                }
                std::printf(" ms\n");
                changed = 0;
            }
            DDrawRhi::Context::part("mondo");
            Gioco::frame();
            DDrawRhi::Context::part(nullptr);
            present(window);
            DDrawRhi::Context::parts();
            const Gioco::Sheets sheets = Gioco::sheets();
            waited += sheets.waiting;
            blank += sheets.waiting > 0;
            mostWaiting = std::max(mostWaiting, sheets.waiting);
            if (times.size() > 60)
            {
                card.push_back(DDrawRhi::Luce::milliseconds());
            }
            if (t - looked > 0.25)
            {
                looked = t;
                const Space here = space();
                if (here.used > most.used)
                {
                    const size_t largest = most.largest;
                    most = here;
                    most.largest = largest;
                    mostPieces = pieces();
                    large("piu' di prima");
                }
                leastFree = std::min(leastFree, here.largest);
            }
        }
        if (times.size() > 40)
        {
            times.erase(times.begin(), times.begin() + 20);     // the first ones make everything
        }
        std::vector<double> sorted = times;
        std::sort(sorted.begin(), sorted.end());
        const auto part = [&](double p) { return sorted[std::min(sorted.size() - 1, size_t(p * sorted.size()))]; };
        const auto over = [&](double ms) { return std::count_if(times.begin(), times.end(), [ms](double v) { return v > ms; }); };
        std::sort(card.begin(), card.end());
        const Gioco::Sheets sheets = Gioco::sheets();
        double sum = 0;
        for (const double v : times)
        {
            sum += v;
        }
        std::printf("camminata di %.0f s a %.0f pixel al secondo: %zu fotogrammi, media %.2f ms, meta' sotto %.2f, 99%% sotto %.2f, 99,9%% sotto %.2f, il "
            "peggiore %.1f; sopra 8,3 ms %td, sopra 16,7 ms %td, sopra 33 ms %td\n", now() - start, speed, times.size(), sum / times.size(), part(0.5),
            part(0.99), part(0.999), sorted.back(), over(8.34), over(16.7), over(33.4));
        std::printf("luce sulla scheda: meta' sotto %.3f ms, 99%% sotto %.3f\n", card.empty() ? 0.0 : double(card[card.size() / 2]),
            card.empty() ? 0.0 : double(card[card.size() * 99 / 100]));
        tellParts();
        std::printf("spazio di indirizzi: al massimo %zu MB (%zu di programmi e driver, %zu di file aperti e memoria condivisa), di cui %zu prima di accendere "
            "il motore; il pezzo libero piu' grande mai sotto %zu MB; pagine tenute %u (%llu MB per il gioco), fatte %u, "
            "lasciate %u; fotogrammi con pagine ancora in arrivo %u, al massimo %u insieme\n", most.used >> 20, most.code >> 20, most.files >> 20, g_mapOpen >> 20, leastFree >> 20, sheets.alive,
            sheets.bytes >> 20, sheets.made, sheets.dropped, blank, mostWaiting);
        PROCESS_MEMORY_COUNTERS_EX c = {sizeof(c)};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c));
        std::printf("memoria privata al massimo %zu MB; nel momento peggiore, %s\n", c.PeakPagefileUsage >> 20, mostPieces.c_str());
        large("alla fine");
        std::printf("alla fine %zu MB, il pezzo libero piu' grande %zu; %s\n", space().used >> 20, space().largest >> 20, pieces().c_str());
        std::fflush(stdout);
    }

    void walk(HWND window)
    {
        Gioco::Settings& s = Gioco::settings;
        double before = now(), told = before;
        int frames = 0, photos = 0;
        while (!g_hand.quit)
        {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            const double t = now(), passed = std::min(0.1, t - before);
            before = t;
            s.seconds += passed;
            const auto held = [&](int key) { return GetForegroundWindow() == window && (GetAsyncKeyState(key) & 0x8000) != 0; };
            const double step = passed * (held(VK_SHIFT) ? 6000 : 1200) * s.zoom;
            s.x += step * (held(VK_RIGHT) - held(VK_LEFT));
            s.y += step * (held(VK_DOWN) - held(VK_UP));
            s.zoom = float(s.zoom + (g_hand.zoom - s.zoom) * std::min(1.0, passed * 12));
            s.hour = float(std::fmod(s.hour + 24 + passed * ((held(VK_NEXT) - held(VK_PRIOR)) * 2.0 + (g_hand.days ? 0.4 : 0.0)), 24.0));
            Config::render.luce = g_hand.light;
            Gioco::frame();
            present(window);
            ++frames;
            if (g_hand.photo)
            {
                g_hand.photo = false;
                char name[64];
                std::snprintf(name, sizeof(name), "\\esplora_%02d.bmp", ++photos);
                saveBmp(g_home + name, s.width, s.height);
            }
            if (t - told >= 0.5)
            {
                double gx, gy;
                Gioco::toTile(s.x, s.y, gx, gy);
                wchar_t title[320];
                swprintf_s(title, L"Sacra Ancaria · %.0f,%.0f · ore %02d:%02d · zoom %.2f · %.0f fps, luce %.2f ms%s%s  |  frecce/mouse muovi, rotella zoom, "
                    L"Pag↑↓ ora, T giornata, L luce, O originale, S sotterraneo, 1-3 luoghi, F foto", gx, gy, int(s.hour), int(s.hour * 60) % 60,
                    s.zoom, frames / (t - told), double(DDrawRhi::Luce::milliseconds()), g_hand.light ? L"" : L" (spenta)", s.original ? L" · originale" : L"");
                SetWindowTextW(window, title);
                told = t;
                frames = 0;
            }
        }
    }
}

// --monitor=auto[|WxH@HZ[p][:NAME];...]: which monitor the game would go to, among those plugged in or those given (p the primary one).
int monitors(const char* v)
{
    const std::string all = v;
    const size_t bar = all.find('|');
    const std::string wanted = all.substr(0, bar);
    std::vector<Monitor::Info> list;
    if (bar == std::string::npos)
    {
        list = Monitor::list();
    }
    for (size_t at = bar; at != std::string::npos && at + 1 < all.size(); at = all.find(';', at + 1))
    {
        Monitor::Info m;
        const std::string one = all.substr(at + 1, all.find(';', at + 1) - at - 1);
        sscanf_s(one.c_str(), "%dx%d@%d", &m.width, &m.height, &m.hz);
        const size_t name = one.find(':');
        m.primary = one.substr(0, name).find('p') != std::string::npos;
        m.device = L"\\\\.\\DISPLAY" + std::to_wstring(list.size() + 1);
        m.name = name == std::string::npos ? std::wstring() : std::wstring(one.begin() + static_cast<ptrdiff_t>(name) + 1, one.end());
        list.push_back(m);
    }
    const int i = Monitor::pick(list, std::wstring(wanted.begin(), wanted.end()));
    for (size_t k = 0; k < list.size(); ++k)
    {
        printf("%s %ls %ls %dx%d %d Hz%s\n", static_cast<int>(k) == i ? "->" : "  ", list[k].device.c_str(), list[k].name.c_str(), list[k].width,
            list[k].height, list[k].hz, list[k].primary ? ", principale" : "");
    }
    return i < 0;
}

// --titolo: the start page (ddrawrhi/titolo.h; ANCARIA_HOME: its pictures) without the game. In a window, or --foto=OUT.bmp: the page
// after each of the --secondi=T[,T...] (OUT_1.bmp ...), run at 60 a second from the opening; --topo=X,Y the mouse, --film=N,PASSO:
// N pictures, one every PASSO frames.
struct Pagina
{
    std::vector<double> times;
    double x = 512, y = 384;
    int film = 0, every = 1;
    bool circle = false;                // the mouse goes round over the water
    bool entries = false;               // bars where the game writes its entries
    bool options = false;               // --nostre[=IT]: Ancaria's options page (ui/options_page.h) over it, in that language
    std::string language;
    int hero = 0;
    int clicks = 0, wheel = 0;          // --clic=N, --rotella=N: with the mouse where it is, one every quarter of a second
    std::string then;                   // --poi=X,Y[;X,Y...]: one more click there each, after those
    double toX = 0, toY = 0;            // --trascina=X,Y: pressed where it is, let go there
    bool drag = false;
    int other = -1;                     // --pagina=eroi|carica|opzioni|rete|sigillo|demone: one of the other menu pages (ddrawrhi/pagine.h, ANCARIA_PAGINE) instead
};

DDrawRhi::Titolo::View pageView(int w, int h, double x, double y, bool other)
{
    DDrawRhi::Titolo::View v;
    const DDrawRhi::Titolo::Place place = other ? DDrawRhi::Pagine::place(uint32_t(w), uint32_t(h)) : DDrawRhi::Titolo::place(uint32_t(w), uint32_t(h));
    v.scale = place.scale;
    v.left = place.left;
    v.top = place.top;
    v.mouseX = float(x);
    v.mouseY = float(y);
    return v;
}

// The options page as a new player has it, without the game's window behind it.
HWND g_pageWindow = nullptr;
// The choice of the hero, likewise (--pagina=eroi --nostre=IT); --quale=100 and on: that place of the heroes saved, of which these here are made up.
int g_savedOne = -1;
bool ownHeroes()
{
    if (g_savedOne >= 0)
    {
        HeroesPage::SavedOnes ones;
        ones[0] = {1, 47, true, L"Bardur"};
        ones[1] = {0, 12, true, L"Althea"};
        ones[2] = {5, 131, true, L"\u00DDrsa Stra\u00DFenfee von und zu Drachenbruch"};
        ones[4] = {2, 25, true, L"\u041C\u0438\u0440\u043E\u0441\u043B\u0430\u0432"};
        ones[5] = {6, 9, false, L"Grom"};
        ones[7] = {7, 80, true, L""};
        HeroesPage::saved(ones, g_savedOne, g_savedOne == 0 ? 5 : g_savedOne == 1 ? 1 : g_savedOne == 2 ? 2 : 4);
    }
    const HeroesPage::Answer answer = HeroesPage::draw();
    if (answer.what != HeroesPage::Answer::None)
    {
        std::printf("eroi: %s, %d, difficolta' %d, nome %ls\n", answer.what == HeroesPage::Answer::Start ? "comincia" : answer.what == HeroesPage::Answer::Import ? "importa" : answer.what == HeroesPage::Answer::Pick ? "sceglie" :
            answer.what == HeroesPage::Answer::Erase ? "elimina" : "indietro",
            answer.hero, answer.difficulty, answer.name.c_str());
    }
    return true;
}

bool ownOptions()
{
    static OptionsPage::Game game = {{17, 20}, {14, 20}, {14, 20}, {9, 20}, 2, 2, 1, false, true, true, true, true, true, false, false, true, {true, true, false}};
    static const OptionsPage::Labels labels = {"Sound Volume", "SFX", "SPEECH", "MUSIC", "Sound Options", "Sound", "Sound Quality", "2D - Low effects", "2D - All effects",
        "3D - All effects", "Graphic Settings", "Graphic Details", "Low", "Medium", "High", "Map Transparency", "Auto-collect", "Atmospheric Animation", "Collect", "Gold",
        "Gold / Uniques", "Everything", "Other Options", "Mouse: Follow opponents", "Autosave", "Mini-Map Fog of War", "FSAA Filter", "Display of violence", "Multiplayer Options",
        "Data flow", "For DSL / Cable / LAN", "For MODEM / ISDN", "OK", "Cancel"};
    const OptionsPage::Answer answer = OptionsPage::draw(game, labels);
    if (answer != OptionsPage::Answer::None)
    {
        std::printf("opzioni: %s\n", answer == OptionsPage::Answer::Accept ? "OK" : "Cancel");
        if (answer == OptionsPage::Answer::Accept && !ConfigFile::path().empty())
        {
            OptionsPage::apply();
        }
    }
    return true;
}

void titlePage(HWND window, int w, int h, const Pagina& page, const std::string& photo)
{
    g_pageWindow = window;
    if (page.options && page.other == 0)
    {
        Config::ui.heroesPage = 1;      // no launcher here that would say which way the game is played
        if (!HeroesPage::available())
        {
            fail("la pagina degli eroi non c'e' (ANCARIA_EROI?)");
        }
        HeroesPage::Given given;
        given.language = page.language;
        given.hero = page.hero >= 100 ? 0 : page.hero;
        given.import = true;
        g_savedOne = page.hero - 100;
        HeroesPage::open(given);
        Overlay::open(&ownHeroes, false);
    }
    else if (page.options)
    {
        if (!OptionsPage::available())
        {
            fail("le opzioni nostre non ci sono (ANCARIA_PAGINE?)");
        }
        OptionsPage::open(page.language);
        Overlay::open(&ownOptions, false);
    }
    const bool other = page.other >= 0;
    DDrawRhi::Titolo::measure(true);
    DDrawRhi::Pagine::measure(true);
    const auto restart = [&] { other ? DDrawRhi::Pagine::restart(0) : DDrawRhi::Titolo::restart(-1); };
    const auto name = [&](int i) { return page.times.size() + page.film > 1 ? photo.substr(0, photo.rfind('.')) + "_" + std::to_string(i) + ".bmp" : photo; };
    const auto frame = [&](double x, double y, double dt, bool pressed = false) {
        DDrawRhi::Titolo::View v = pageView(w, h, x, y, other);
        v.pressed = pressed;
        g_real->BeginScene();
        if (other)
        {
            DDrawRhi::Pagine::onFrame(dt);
            const bool there = DDrawRhi::Pagine::draw(g_real, static_cast<DDrawRhi::Pagine::Page>(page.other), v);
            if (page.options)
            {
                // The window's own pixels, as its messages carry them.
                RECT c;
                GetClientRect(window, &c);
                static int s_frame = 0;
                const int n = dt > 0 ? ++s_frame : 0, turn = n / 15 - 1;
                const double part = page.drag ? std::clamp((n - 30) / 30.0, 0.0, 1.0) : 0.0;
                static std::vector<std::pair<double, double>> s_then = [&] {
                    std::vector<std::pair<double, double>> list;
                    for (const char* p = page.then.c_str(); *p; p = std::strchr(p, ';') ? std::strchr(p, ';') + 1 : p + std::strlen(p))
                    {
                        double tx = 0, ty = 0;
                        if (sscanf_s(p, "%lf,%lf", &tx, &ty) == 2) list.emplace_back(tx, ty);
                    }
                    return list;
                }();
                const int clicks = page.clicks + int(s_then.size());
                if (!s_then.empty() && turn >= page.clicks)
                {
                    std::tie(x, y) = s_then[size_t(std::min(turn, clicks - 1) - page.clicks)];
                }
                const double px = v.left + (x + (page.toX - x) * part) * v.scale, py = v.top + (y + (page.toY - y) * part) * v.scale;
                const LPARAM where = MAKELPARAM(int(px * std::max<LONG>(c.right, 1) / w), int(py * std::max<LONG>(c.bottom, 1) / h));
                Overlay::message(window, WM_MOUSEMOVE, 0, where);
                if (page.drag ? n == 25 : n % 15 == 0 && turn >= 0 && turn < clicks)
                {
                    Overlay::message(window, WM_LBUTTONDOWN, MK_LBUTTON, where);
                }
                if (page.drag ? n == 65 : n % 15 == 4 && turn >= 0 && turn < clicks)
                {
                    Overlay::message(window, WM_LBUTTONUP, 0, where);
                }
                if (n % 15 == 0 && turn >= 0 && turn < std::abs(page.wheel))
                {
                    Overlay::message(window, WM_MOUSEWHEEL, MAKEWPARAM(0, page.wheel > 0 ? WHEEL_DELTA : -WHEEL_DELTA), where);
                }
                DDrawRhi::over(g_real, [](nvrhi::ITexture* target) { Overlay::drawInto(target, g_pageWindow); });
            }
            g_real->EndScene();
            return there;
        }
        const bool drawn = DDrawRhi::Titolo::draw(g_real, v, dt);
        if (page.entries)
        {
            // where the game writes its entries: bars of their size
            struct V { float x, y, z, rhw; uint32_t color; };
            g_real->SetTexture(0, nullptr);
            std::vector<DDrawRhi::Titolo::Entry> entries;
            for (const auto& [y0, half] : {std::pair{288, 118}, {320, 140}, {352, 60}, {384, 44}, {416, 64}, {448, 42}, {512, 28}})
            {
                const float y1 = y0 + DDrawRhi::Titolo::kSealY - DDrawRhi::Titolo::kEntriesY;
                const float l = v.left + (512 - half) * v.scale, r = v.left + (512 + half) * v.scale, t = v.top + (y1 - 8) * v.scale, b = v.top + (y1 + 8) * v.scale;
                V q[4] = {{l, t, 0, 1, 0xFFD8A848}, {r, t, 0, 1, 0xFFD8A848}, {l, b, 0, 1, 0xFF8A5A18}, {r, b, 0, 1, 0xFF8A5A18}};
                g_real->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, q, 4, 0);
                entries.push_back({384, y1 - 15, 256, 30, x >= 384 && x <= 640 && y >= y1 - 15 && y <= y1 + 15});
            }
            DDrawRhi::Titolo::entries(entries.data(), int(entries.size()));
        }
        DDrawRhi::Titolo::veil(g_real);
        g_real->EndScene();
        return drawn;
    };
    for (int i = 0; i < 400 && !frame(page.x, page.y, 0); ++i)
    {
        present(window);
        Sleep(10);
    }
    if (!frame(page.x, page.y, 0))
    {
        fail("la pagina non si disegna (ANCARIA_HOME?)");
    }
    if (photo.empty())
    {
        ShowWindow(window, SW_SHOW);
        double last = now();
        restart();
        while (!g_hand.quit)
        {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            POINT p;
            RECT c;
            GetCursorPos(&p);
            ScreenToClient(window, &p);
            GetClientRect(window, &c);
            const DDrawRhi::Titolo::View v = pageView(w, h, 0, 0, other);
            const double t = now();
            frame((p.x * double(w) / std::max<LONG>(c.right, 1) - v.left) / v.scale, (p.y * double(h) / std::max<LONG>(c.bottom, 1) - v.top) / v.scale, t - last,
                (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
            last = t;
            present(window);
        }
        return;
    }
    restart();
    std::vector<float> card;
    double t = 0;
    int made = 0;
    const auto step = [&](double seconds) {
        for (; t < seconds - 1e-6; t += 1 / 60.0)
        {
            const double a = t * 1.7;
            frame(page.circle ? 512 + 330 * std::cos(a) : page.x, page.circle ? (other ? 640 : 790) + 34 * std::sin(a) : page.y, 1 / 60.0);
            present(window);
            card.push_back(other ? DDrawRhi::Pagine::milliseconds() : DDrawRhi::Titolo::milliseconds());
        }
    };
    for (double s : page.times)
    {
        step(s);
        if (!saveBmp(name(++made), w, h))
        {
            fail("scrivere " + name(made));
        }
    }
    for (int i = 0; i < page.film; ++i)
    {
        step(t + page.every / 60.0);
        if (!saveBmp(name(++made), w, h))
        {
            fail("scrivere " + name(made));
        }
    }
    std::sort(card.begin(), card.end());
    std::printf("home %dx%d: %d foto, %zu fotogrammi; sulla scheda meta' sotto %.3f ms, 95%% sotto %.3f\n", w, h, made, card.size(),
        card.empty() ? 0.0 : double(card[card.size() / 2]), card.empty() ? 0.0 : double(card[card.size() * 95 / 100]));
    std::fflush(stdout);
}

// --marchio=ascaron|nvidia: an opening logo (ddrawrhi/apertura.h; ANCARIA_FILM: its pictures). In a window, over and over, or --foto=OUT.bmp:
// the picture at each of the --secondi=T[,T...], and the card's time for it.
void logoPage(HWND window, int w, int h, DDrawRhi::Apertura::Logo logo, const std::vector<double>& times, const std::string& photo)
{
    namespace A = DDrawRhi::Apertura;
    A::measure(true);
    const auto frame = [&](double t) {
        g_real->BeginScene();
        const bool drawn = A::draw(g_real, logo, t);
        g_real->EndScene();
        return drawn;
    };
    for (int i = 0; i < 400 && !frame(0); ++i)
    {
        present(window);
        Sleep(10);
    }
    if (!frame(0))
    {
        fail("il marchio non si disegna (ANCARIA_FILM?)");
    }
    if (photo.empty())
    {
        ShowWindow(window, SW_SHOW);
        const double start = now();
        while (!g_hand.quit)
        {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            frame(std::fmod(now() - start, A::length(logo) + 0.5));
            present(window);
        }
        return;
    }
    int made = 0;
    for (double t : times)
    {
        std::vector<float> card;
        for (int i = 0; i < 14; ++i)
        {
            frame(t);
            present(window);
            card.push_back(A::milliseconds());
        }
        const std::string to = times.size() > 1 ? photo.substr(0, photo.rfind('.')) + "_" + std::to_string(++made) + ".bmp" : photo;
        frame(t);
        if (!saveBmp(to, w, h))
        {
            fail("scrivere " + to);
        }
        std::printf("%.2f s: %.2f ms\n", t, double(*std::max_element(card.begin() + 6, card.end())));
    }
    std::fflush(stdout);
}

// The game's entries as it draws them: recorded once in the game, their letters drawn again four times as large (menu\\film:
// nastro_voci.py). Every picture's draws, made over the page at any size.
struct Voci
{
    struct Vertex { float x, y, z, rhw; uint32_t diffuse; float uv[4]; };
    struct Draw { uint32_t state = 0, texture0 = 0, texture1 = 0, count = 0; const uint8_t* vertices = nullptr; };
    struct Frame { double t = 0; std::vector<Draw> draws; };
    static_assert(sizeof(Vertex) == 36);

    std::vector<uint8_t> data;
    std::vector<IDirectDrawSurface7*> textures;
    std::vector<const uint32_t*> states;        // 256 render states, then 32 of each of the two stages
    std::vector<Frame> frames;
    float left = 0, top = 0, scale = 1;

    static IDirectDrawSurface7* texture(uint32_t w, uint32_t h, const uint8_t* bgra)
    {
        DDSURFACEDESC2 d{};
        d.dwSize = sizeof(d);
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        d.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        d.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        d.dwWidth = w;
        d.dwHeight = h;
        d.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        IDirectDrawSurface7* s = nullptr;
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(g_ddraw->CreateSurface(&d, &s, nullptr)) || FAILED(s->Lock(nullptr, &lock, DDLOCK_WAIT, nullptr)))
        {
            fail("le lettere delle voci");
        }
        for (uint32_t y = 0; y < h; ++y)
        {
            std::memcpy(static_cast<uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch, bgra + size_t(y) * w * 4, size_t(w) * 4);
        }
        s->Unlock(nullptr);
        return s;
    }

    void load(const std::string& path)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, path.c_str(), "rb") || !f)
        {
            fail("leggere " + path);
        }
        std::fseek(f, 0, SEEK_END);
        data.resize(size_t(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        const bool read = std::fread(data.data(), 1, data.size(), f) == data.size();
        std::fclose(f);
        const uint8_t* p = data.data();
        const auto u32 = [&] { uint32_t v; std::memcpy(&v, p, 4); p += 4; return v; };
        const auto f32 = [&] { float v; std::memcpy(&v, p, 4); p += 4; return v; };
        if (!read || data.size() < 64 || u32() != 0x5453414E)
        {
            fail("le voci: non è un nastro");
        }
        for (uint32_t n = u32(); n; --n)
        {
            const uint32_t w = u32(), h = u32();
            textures.push_back(texture(w, h, p));
            p += size_t(w) * h * 4;
        }
        for (uint32_t n = u32(); n; --n, p += 320 * 4)
        {
            states.push_back(reinterpret_cast<const uint32_t*>(p));
        }
        frames.resize(u32());
        left = f32();
        top = f32();
        scale = f32();
        for (Frame& frame : frames)
        {
            std::memcpy(&frame.t, p, 8);
            p += 8;
            frame.draws.resize(u32());
            for (Draw& d : frame.draws)
            {
                d.state = u32();
                d.texture0 = u32();
                d.texture1 = u32();
                d.count = u32();
                d.vertices = p;
                p += size_t(d.count) * sizeof(Vertex);
            }
        }
    }

    void draw(double t, const DDrawRhi::Titolo::View& v) const
    {
        const Frame* best = &frames.front();
        for (const Frame& f : frames)
        {
            best = std::abs(f.t - t) < std::abs(best->t - t) ? &f : best;
        }
        std::vector<Vertex> moved;
        for (const Draw& d : best->draws)
        {
            const uint32_t* state = states[d.state];
            for (DWORD i = 1; i < 256; ++i)
            {
                g_real->SetRenderState(static_cast<D3DRENDERSTATETYPE>(i), state[i]);
            }
            for (DWORD stage = 0; stage < 2; ++stage)
            {
                for (DWORD i = 1; i <= 24; ++i)
                {
                    if (i != D3DTSS_ADDRESS)        // sets both of the ones after it
                    {
                        g_real->SetTextureStageState(stage, static_cast<D3DTEXTURESTAGESTATETYPE>(i), state[256 + stage * 32 + i]);
                    }
                }
            }
            g_real->SetTexture(0, d.texture0 ? textures[d.texture0 - 1] : nullptr);
            g_real->SetTexture(1, d.texture1 ? textures[d.texture1 - 1] : nullptr);
            moved.resize(d.count);
            std::memcpy(moved.data(), d.vertices, moved.size() * sizeof(Vertex));
            for (Vertex& q : moved)
            {
                q.x = (q.x - left) / scale * v.scale + v.left;
                q.y = (q.y - top) / scale * v.scale + v.top;
            }
            g_real->DrawPrimitive(D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX2, moved.data(), d.count, 0);
        }
        g_real->SetTexture(0, nullptr);
        g_real->SetTexture(1, nullptr);
    }
};

// The film's last words (menu/film/finale.py): golden letters and their glow, drawn for 3840x2160. A light runs over them from left to right
// and leaves them lit.
struct Finale
{
    static constexpr double kSeconds = 6.2;
    struct Block        // the title, then the signature: each lights up from left to right
    {
        IDirectDrawSurface7* letters = nullptr;
        IDirectDrawSurface7* glow = nullptr;
        int32_t width = 0, height = 0, left = 0, top = 0;
        double from = 0.35, takes = 2.0;
    };
    std::vector<Block> blocks;

    void load(const std::string& path)
    {
        FILE* f = nullptr;
        int32_t head[6] = {};
        if (fopen_s(&f, path.c_str(), "rb") || !f)
        {
            fail("leggere " + path);
        }
        while (std::fread(head, 4, 6, f) == 6)
        {
            Block b;
            b.width = head[1];
            b.height = head[2];
            b.left = head[3];
            b.top = head[4];
            if (!blocks.empty())
            {
                b.from = head[5] / 1000.0;
                b.takes = 1.4;
            }
            std::vector<uint8_t> d(head[0] == 0x4E494654 ? size_t(b.width) * b.height * 4 : 0);
            for (IDirectDrawSurface7** s : {&b.letters, &b.glow})
            {
                if (d.empty() || std::fread(d.data(), 1, d.size(), f) != d.size())
                {
                    fail("leggere " + path);
                }
                *s = Voci::texture(uint32_t(b.width), uint32_t(b.height), d.data());
            }
            blocks.push_back(b);
        }
        std::fclose(f);
        if (blocks.empty())
        {
            fail("leggere " + path);
        }
    }

    void draw(double t, int w, int h) const
    {
        const auto smooth = [](double a, double b, double x) { const double k = std::clamp((x - a) / (b - a), 0.0, 1.0); return k * k * (3 - 2 * k); };
        g_real->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
        for (const auto& [state, value] : {std::pair<DWORD, DWORD>{D3DRENDERSTATE_ZENABLE, 0}, {D3DRENDERSTATE_LIGHTING, 0}, {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE},
            {D3DRENDERSTATE_FOGENABLE, 0}, {D3DRENDERSTATE_ALPHATESTENABLE, 0}, {D3DRENDERSTATE_ALPHABLENDENABLE, 1}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA},
            {D3DRENDERSTATE_SPECULARENABLE, 0}})
        {
            g_real->SetRenderState(static_cast<D3DRENDERSTATETYPE>(state), value);
        }
        for (const auto& [state, value] : {std::pair<DWORD, DWORD>{D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE}, {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
            {D3DTSS_ALPHAOP, D3DTOP_MODULATE}, {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE}, {D3DTSS_TEXCOORDINDEX, 0},
            {D3DTSS_MAGFILTER, D3DTFG_LINEAR}, {D3DTSS_MINFILTER, D3DTFN_LINEAR}, {D3DTSS_MIPFILTER, D3DTFP_NONE}, {D3DTSS_ADDRESS, D3DTADDRESS_CLAMP}})
        {
            g_real->SetTextureStageState(0, static_cast<D3DTEXTURESTAGESTATETYPE>(state), value);
        }
        g_real->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        g_real->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        const double k = h / 2160.0;
        for (const Block& b : blocks)
        {
        const double front = -0.20 + 1.55 * smooth(b.from, b.from + b.takes, t);
        const double x0 = (w - 3840 * k) / 2 + b.left * k, y0 = b.top * k;
        struct V { float x, y, z, rhw; uint32_t color; float u, v; };
        const auto pass = [&](IDirect3DDevice7*, IDirectDrawSurface7* what, D3DBLEND to, const auto& strength) {
            constexpr int n = 160;
            std::vector<V> q;
            for (int i = 0; i <= n; ++i)
            {
                const float u = float(i) / n;
                const uint32_t c = uint32_t(std::lround(std::clamp(strength(u), 0.0, 1.0) * 255)) << 24 | 0xFFFFFF;
                for (float v : {0.0f, 1.0f})
                {
                    q.push_back({float(x0 + u * b.width * k), float(y0 + v * b.height * k), 0, 1, c, u, v});
                }
            }
            g_real->SetRenderState(D3DRENDERSTATE_DESTBLEND, to);
            g_real->SetTexture(0, what);
            g_real->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, q.data(), DWORD(q.size()), 0);
        };
        const auto lit = [&](double u) { return smooth(0.0, 0.26, front - u); };
        const auto edge = [&](double u) { return std::exp(-std::pow((front - 0.10 - u) / 0.075, 2)); };
        pass(g_real, b.glow, D3DBLEND_ONE, [&](double u) { return 0.15 * lit(u) + 0.26 * edge(u); });
        pass(g_real, b.letters, D3DBLEND_INVSRCALPHA, lit);
        pass(g_real, b.letters, D3DBLEND_ONE, [&](double u) { return 0.55 * edge(u); });
        }
        g_real->SetTexture(0, nullptr);
    }
};

// --nastro=PICTURES A SECOND[,SECONDS OF THE PAGE] --voci-vere=FILE [--finale=FILE]: the game's opening as a film: its two logos, the dark between them and
// the page, the page lighting up with the game's entries, the end into black. To the standard output, one picture after the other, NV12
// (BT.709, 16..235): film.exe makes the video. With --foto=NAME.bmp instead: the pictures at --secondi=T[,T...] of it.
void tapePage(HWND window, int w, int h, double rate, double page, const std::string& vociFile, const std::string& endFile, const std::vector<double>& times, const std::string& photo, int out)
{
    namespace A = DDrawRhi::Apertura;
    namespace T = DDrawRhi::Titolo;
    Voci voci;
    voci.load(vociFile);
    const int first = int(std::lround(A::length(A::Logo::Ascaron) * rate)), second = int(std::lround(A::length(A::Logo::Nvidia) * rate));
    Finale finale;
    if (!endFile.empty())
    {
        finale.load(endFile);
    }
    const int dark = int(std::lround(0.5 * rate)), home = int(std::lround(page * rate)), words = endFile.empty() ? 0 : int(std::lround(Finale::kSeconds * rate));
    const int all = first + second + dark + home + words;
    const T::View view = pageView(w, h, -4000, -4000, false);      // the mouse is away
    std::vector<T::Entry> entries;
    for (int y0 : {288, 320, 352, 384, 416, 448, 512})
    {
        entries.push_back({384, y0 + T::kSealY - T::kEntriesY - 15, 256, 30, false});
    }
    double t = 0;
    const auto drawPage = [&](double dt) {
        const bool drawn = T::draw(g_real, view, dt);
        if (drawn)
        {
            voci.draw(t, view);
            T::entries(entries.data(), int(entries.size()));
            T::veil(g_real);
        }
        return drawn;
    };
    const auto picture = [&](const auto& what) {
        g_real->BeginScene();
        const bool drawn = what();
        g_real->EndScene();
        return drawn;
    };
    bool ready = false;
    for (int i = 0; i < 900 && !ready; ++i)
    {
        ready = picture([] { return A::draw(g_real, A::Logo::Ascaron, 0); }) && picture([] { return A::draw(g_real, A::Logo::Nvidia, 0); }) && picture([&] { return drawPage(0); });
        present(window);
        Sleep(10);
    }
    if (!ready)
    {
        fail("l'apertura non si disegna (ANCARIA_FILM? ANCARIA_HOME?)");
    }
    std::vector<uint8_t> nv12(size_t(w) * h * 3 / 2);
    const auto convert = [&](float light) {
        DDSURFACEDESC2 lock{};
        lock.dwSize = sizeof(lock);
        if (FAILED(g_target->Lock(nullptr, &lock, DDLOCK_WAIT | DDLOCK_READONLY, nullptr)))
        {
            fail("leggere il fotogramma");
        }
        const int kLight = int(std::lround(light * 256));
        const auto rows = [&](int from, int to) {
            for (int y = from; y < to; y += 2)
            {
                const uint8_t* a = static_cast<const uint8_t*>(lock.lpSurface) + size_t(y) * lock.lPitch;
                const uint8_t* b = a + lock.lPitch;
                uint8_t* l0 = nv12.data() + size_t(y) * w;
                uint8_t* l1 = l0 + w;
                uint8_t* c = nv12.data() + size_t(w) * h + size_t(y / 2) * w;
                for (int x = 0; x < w; x += 2, a += 8, b += 8)
                {
                    // 16 bits after the point; the light (the end into black) scales the picture before it is rounded
                    const auto luma = [&](const uint8_t* q) { return uint8_t((16 * 65536 + 32768 + ((q[2] * 11966 + q[1] * 40254 + q[0] * 4064) >> 8) * kLight) >> 16); };
                    l0[x] = luma(a);
                    l0[x + 1] = luma(a + 4);
                    l1[x] = luma(b);
                    l1[x + 1] = luma(b + 4);
                    const int blue = a[0] + a[4] + b[0] + b[4], green = a[1] + a[5] + b[1] + b[5], red = a[2] + a[6] + b[2] + b[6];
                    c[x] = uint8_t((128 * 65536 + 32768 + ((-red * 1649 - green * 5547 + blue * 7196) >> 8) * kLight) >> 16);
                    c[x + 1] = uint8_t((128 * 65536 + 32768 + ((red * 7196 - green * 6536 - blue * 660) >> 8) * kLight) >> 16);
                }
            }
        };
        std::vector<std::thread> hands;
        const int n = 4, part = h / 2 / n * 2;
        for (int i = 0; i < n; ++i)
        {
            hands.emplace_back(rows, i * part, i + 1 < n ? (i + 1) * part : h);
        }
        for (std::thread& hand : hands)
        {
            hand.join();
        }
        g_target->Unlock(nullptr);
    };
    const auto wanted = [&](int i) {
        for (double s : times)
        {
            if (i == int(std::lround(s * rate))) return true;
        }
        return false;
    };
    T::restart(-1);
    const double start = now();
    int made = 0;
    for (int i = 0; i < all; ++i)
    {
        const int onPage = i - first - second - dark;
        const bool shot = !photo.empty() && wanted(i);
        if (photo.empty() || shot || onPage >= 0)       // for pictures the logos are drawn only where they are wanted
        {
            if (i < first) picture([&] { return A::draw(g_real, A::Logo::Ascaron, i / rate); });
            else if (i < first + second) picture([&] { return A::draw(g_real, A::Logo::Nvidia, (i - first) / rate); });
            else if (onPage < 0) picture([] { return SUCCEEDED(g_real->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0)); });
            else if (onPage >= home) picture([&] { finale.draw((onPage - home) / rate, w, h); return true; });
            else
            {
                t = onPage / rate;
                picture([&] { return drawPage(onPage ? 1 / rate : 0); });
            }
            present(window);
        }
        if (shot)
        {
            const std::string name = times.size() > 1 ? photo.substr(0, photo.rfind('.')) + "_" + std::to_string(++made) + ".bmp" : photo;
            if (!saveBmp(name, w, h)) fail("scrivere " + name);
        }
        if (photo.empty())
        {
            const double pageLeft = onPage < home ? (home - 1 - onPage) / rate : 9.0, left = (all - 1 - i) / rate - (words ? 0.2 : 0.0);
            convert(float(std::clamp(std::min(pageLeft, left) / 1.2, 0.0, 1.0)));       // the page goes into black, and so do the last words
            for (size_t at = 0; at < nv12.size();)
            {
                const int n = _write(out, nv12.data() + at, unsigned(std::min<size_t>(nv12.size() - at, 1 << 20)));
                if (n <= 0) fail("il video non prende più fotogrammi");
                at += size_t(n);
            }
            if (i % 120 == 0)
            {
                std::printf("fotogramma %d di %d, %.0f s\n", i, all, now() - start);
                std::fflush(stdout);
            }
        }
    }
    std::printf("apertura %dx%d a %.0f: %d + %d + %d + %d + %d fotogrammi, %.2f s; fatta in %.0f s\n", w, h, rate, first, second, dark, home, words, all / rate, now() - start);
    std::fflush(stdout);
}

// --mangia=MB: every address free under two gigabytes taken but as many MB, and the holes of the heaps, as [Debug] Eat under zero does in the game: what
// comes after lies above (with a copy of this program that has the large address aware bit). Before the light and the films; --mangia=MB,film: just before a film.
void eat(int keep)
{
    Config::debug.eat = -keep;
    MenuTour::eat();
    Config::debug.eat = 0;
    std::printf("mangiati gli indirizzi sotto i 2 GB, tranne %d MB: vedi esplora.log\n", keep);
}

// --pellicola=FILM.mp4: one of Ancaria's films as the game shows it (game/film.h), in the window, or --foto=OUT.bmp when it is at each of the
// --secondi=T[,T...] (OUT_1.bmp ...).
void film(HWND window, int w, int h, const std::string& file, const std::vector<double>& times, const std::string& photo)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    wchar_t wide[MAX_PATH] = {}, full[MAX_PATH] = {};
    MultiByteToWideChar(CP_ACP, 0, file.c_str(), -1, wide, MAX_PATH);
    GetFullPathNameW(wide, MAX_PATH, full, nullptr);
    const auto spaceBefore = space();
    const double start = now();
    if (!Film::open(full))
    {
        fail("il film non si apre qui: vedi esplora.log");
    }
    std::printf("aperto in %.0f ms\n", (now() - start) * 1000);
    if (photo.empty())
    {
        ShowWindow(window, SW_SHOW);
    }
    size_t made = 0;
    double first = 0, busy = 0;
    int turns = 0;
    size_t most = 0, room = SIZE_MAX;
    while (!Film::finished() && !g_hand.quit && (photo.empty() || made < times.size()))
    {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        const double before = now();
        g_real->BeginScene();
        const bool there = Film::draw(g_real);
        g_real->EndScene();
        if (turns % 16 == 0)
        {
            const auto here = space();
            most = std::max(most, here.used);
            room = std::min(room, here.largest);
        }
        busy += now() - before;
        ++turns;
        if (there && first == 0)
        {
            first = now();
        }
        if (there && !photo.empty() && Film::position() >= times[made])
        {
            const std::string name = times.size() > 1 ? photo.substr(0, photo.rfind('.')) + "_" + std::to_string(made + 1) + ".bmp" : photo;
            if (!saveBmp(name, w, h)) fail("scrivere " + name);
            ++made;
        }
        present(window);
    }
    PROCESS_MEMORY_COUNTERS_EX memory = {sizeof(memory)};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    std::printf("primo quadro dopo %.0f ms; %d quadri nuovi in %.1f s su %d disegnati; %.2f ms di processore l'uno; memoria %zu MB\n", (first - start) * 1000,
        Film::pictures(), now() - first, turns, busy / std::max(turns, 1) * 1000, memory.PrivateUsage >> 20);
    std::printf("indirizzi: %zu MB prima del film, fino a %zu mentre va (il buco piu' grande %zu)\n", spaceBefore.used >> 20, most >> 20, room >> 20);
    if (g_tell)
    {
        std::map<std::pair<DWORD, size_t>, int> sizes;      // --pezzi: how many pieces of each size, from a megabyte up
        MEMORY_BASIC_INFORMATION m;
        for (uint64_t p = 0; p < 0xFFFF0000 && VirtualQuery(reinterpret_cast<void*>(uintptr_t(p)), &m, sizeof(m)); )
        {
            size_t whole = 0;
            const void* const from = m.AllocationBase;
            const DWORD type = m.Type;
            do
            {
                whole += m.RegionSize;
                p = reinterpret_cast<uintptr_t>(m.BaseAddress) + uint64_t(m.RegionSize);
            } while (m.State != MEM_FREE && p < 0xFFFF0000 && VirtualQuery(reinterpret_cast<void*>(uintptr_t(p)), &m, sizeof(m)) && m.State != MEM_FREE && m.AllocationBase == from);
            if (type && whole >= 1 << 20)
            {
                ++sizes[{type, whole >> 10}];
            }
        }
        for (const auto& [k, n] : sizes)
        {
            std::printf("  %s %8zu KB x %d = %zu MB\n", k.first == MEM_PRIVATE ? "propria  " : k.first == MEM_MAPPED ? "condivisa" : "programmi", k.second, n, k.second * n >> 10);
        }
    }
    std::fflush(stdout);
    Film::close();
}

// Trails for --orme around a place of the world (its pixels): somebody on foot, a horse, a few who stood and talked, a hare.
void walkers(double x, double y)
{
    // `stride` apart, `beside` the way on either side, feet `length` x `width` (halves), along a way that winds.
    const auto trail = [&](double x0, double y0, double angle, double winds, int steps, double stride, double beside, float length, float width, bool four) {
        double px = x0, py = y0, way = angle;       // in the ground's plane
        for (int i = 0; i < steps; ++i)
        {
            way = angle + winds * std::sin(i * 0.13);
            px += std::cos(way) * stride;
            py += std::sin(way) * stride;
            const float dx = float(std::cos(way)), dy = float(std::sin(way));
            const double side = i % 2 ? beside : -beside;
            const auto put = [&](double ahead, double s) {
                Footprints::add(float(px + dx * ahead - dy * s), float((py + dy * ahead + dx * s) / 2.2), dx, dy, length, width, 1.0f - 0.8f * float(i < steps / 3 ? (steps / 3.0 - i) / steps * 3.0 : 0.0), four);
            };
            put(0, side);
            if (four)
            {
                put(stride * 0.72, side * 0.9);
            }
        }
    };
    const double gy = y * 2.2;
    trail(x - 520, gy + 260, -0.35, 0.5, 44, 27, 5.0, 7.4f, 3.3f, false);
    trail(x - 480, gy - 420, 0.42, 0.35, 26, 46, 8.0, 6.0f, 5.3f, true);
    trail(x + 420, gy - 500, 1.75, 0.6, 70, 15, 3.0, 2.4f, 2.0f, true);
    for (int i = 0; i < 46; ++i)
    {
        const double a = i * 2.39996, r = 9.0 * std::sqrt(double(i));
        Footprints::add(float(x + 90 + r * std::cos(a)), float((gy + 60 + r * std::sin(a)) / 2.2), float(std::cos(i * 1.7)), float(std::sin(i * 1.7)), 7.4f, 3.3f, 1.0f, false);
    }
}

// --campiona: where the thread that makes the frames is, looked at some 4,000 times a second; the functions it is in, and all that called them.
struct Sampler
{
    std::atomic<bool> on{false}, quit{false};
    std::vector<std::array<DWORD, 48>> seen;
    std::thread thread;
    // The thread's stack as it was: it is followed when the thread goes on again. While it stands still it may hold the lock of the memory,
    // and who asked for memory then would wait for it for ever.
    static inline uint8_t copy[256 * 1024];
    static inline DWORD copyFrom = 0, copyBytes = 0;

    static BOOL CALLBACK read(HANDLE, DWORD64 from, PVOID to, DWORD bytes, LPDWORD done)
    {
        const DWORD at = static_cast<DWORD>(from);
        SIZE_T got = 0;
        if (at >= copyFrom && at - copyFrom < copyBytes)
        {
            got = std::min<SIZE_T>(bytes, copyBytes - (at - copyFrom));
            std::memcpy(to, copy + (at - copyFrom), got);
        }
        else if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, bytes, &got))
        {
            got = 0;
        }
        *done = static_cast<DWORD>(got);
        return got == bytes;
    }

    void begin()
    {
        HANDLE target = nullptr;
        const DWORD stackEnd = reinterpret_cast<DWORD>(reinterpret_cast<NT_TIB*>(NtCurrentTeb())->StackBase);
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &target, 0, FALSE, DUPLICATE_SAME_ACCESS);
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        seen.reserve(200000);
        thread = std::thread([this, target, stackEnd] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
            LARGE_INTEGER frequency, next, t;
            QueryPerformanceFrequency(&frequency);
            QueryPerformanceCounter(&next);
            while (!quit)
            {
                next.QuadPart += frequency.QuadPart / 4000;
                do
                {
                    YieldProcessor();
                    QueryPerformanceCounter(&t);
                } while (t.QuadPart < next.QuadPart);
                if (!on || seen.size() == seen.capacity())
                {
                    continue;
                }
                if (SuspendThread(target) == DWORD(-1))
                {
                    continue;
                }
                CONTEXT c = {};
                c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                std::array<DWORD, 48> stack = {};
                const bool there = GetThreadContext(target, &c) && c.Esp < stackEnd;
                if (there)
                {
                    copyFrom = c.Esp;
                    copyBytes = std::min<DWORD>(stackEnd - c.Esp, sizeof(copy));
                    std::memcpy(copy, reinterpret_cast<const void*>(c.Esp), copyBytes);
                }
                ResumeThread(target);
                if (there)
                {
                    STACKFRAME64 f = {};
                    f.AddrPC = {c.Eip, 0, AddrModeFlat};
                    f.AddrFrame = {c.Ebp, 0, AddrModeFlat};
                    f.AddrStack = {c.Esp, 0, AddrModeFlat};
                    for (size_t i = 0; i < stack.size(); ++i)
                    {
                        if (!StackWalk64(IMAGE_FILE_MACHINE_I386, GetCurrentProcess(), target, &f, &c, &read, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
                            !f.AddrPC.Offset)
                        {
                            break;
                        }
                        stack[i] = static_cast<DWORD>(f.AddrPC.Offset);
                    }
                }
                if (stack[0])
                {
                    seen.push_back(stack);
                }
            }
        });
    }

    void end(double frames, double ms)
    {
        quit = true;
        thread.join();
        std::map<std::string, std::pair<int, int>> times;       // in it, and in it or below it
        const auto name = [](DWORD at) {
            alignas(SYMBOL_INFO) char room[sizeof(SYMBOL_INFO) + 512] = {};
            auto* s = reinterpret_cast<SYMBOL_INFO*>(room);
            s->SizeOfStruct = sizeof(SYMBOL_INFO);
            s->MaxNameLen = 500;
            DWORD64 past = 0;
            if (SymFromAddr(GetCurrentProcess(), at, &past, s)) return std::string(s->Name).substr(0, 110);
            IMAGEHLP_MODULE64 m = {sizeof(m)};
            return SymGetModuleInfo64(GetCurrentProcess(), at, &m) ? std::string(m.ModuleName) : std::string("?");
        };
        std::unordered_map<DWORD, std::string> names;
        for (const auto& stack : seen)
        {
            std::set<std::string> once;
            for (size_t i = 0; i < stack.size() && stack[i]; ++i)
            {
                auto it = names.find(stack[i]);
                if (it == names.end())
                {
                    it = names.emplace(stack[i], name(stack[i])).first;
                }
                if (i == 0)
                {
                    ++times[it->second].first;
                }
                if (once.insert(it->second).second)
                {
                    ++times[it->second].second;
                }
            }
        }
        const double all = std::max<double>(static_cast<double>(seen.size()), 1.0);
        std::printf("%zu campioni in %.0f fotogrammi, %.3f ms l'uno\n", seen.size(), frames, ms / frames);
        for (const bool below : {false, true})
        {
            std::vector<std::pair<std::string, int>> list;
            for (const auto& [n, t] : times) list.emplace_back(n, below ? t.second : t.first);
            std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            std::printf(below ? "--- con quello che chiamano\n" : "--- da sole\n");
            for (size_t i = 0; i < std::min<size_t>(list.size(), 45); ++i)
            {
                std::printf("%7.1f us %5.1f%%  %s\n", list[i].second / all * ms / frames * 1000.0, list[i].second / all * 100.0, list[i].first.c_str());
            }
        }
    }
};

int main(int argc, char** argv)
{
    // The film goes to the standard output: what the program says then goes to the other one.
    int tapeOut = -1;
    double tapeRate = 0, tapeSeconds = 12;
    std::string vociFile, endFile;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strncmp(argv[i], "--nastro=", 9) == 0 || std::strcmp(argv[i], "--foto=-") == 0)
        {
            tapeOut = _dup(_fileno(stdout));
            _setmode(tapeOut, _O_BINARY);
            _dup2(_fileno(stderr), _fileno(stdout));
        }
    }
    bool titlePageOnly = false;
    std::string windows;                // --finestre=SCENE[;SCENE...]: finestre.h
    std::string stage;                  // --regia[=it|en|...]: regia.h
    double mapX = -1, mapY = 0;
    bool mapSymbols = false;
    std::string filmFile;
    int eaten = 0;
    bool eatLate = false;
    DDrawRhi::Apertura::Logo logo = DDrawRhi::Apertura::Logo::None;
    Pagina page;
    SetUnhandledExceptionFilter(&crashed);
    std::string people, meets;
    std::wstring game = L"D:\\Steam\\steamapps\\common\\Sacred Gold";
    if (const char* const elsewhere = std::getenv("ANCARIA_GIOCO"))         // a copy of its files: open here they would keep the game's own folder from being renamed
    {
        game.assign(elsewhere, elsewhere + std::strlen(elsewhere));
    }
    std::string photo, places, series, hdrFile, lampFile, skyFile;
    bool hdr = false;
    RECT part = {0, 0, 0, 0};
    bool ownIni = false;
    double gx = 3440, gy = 2560;
    double moveX = 0.0, moveY = 0.0;
    bool moved = false;
    int turns = 3, losing = 0;
    bool samples = false;
    double danceEnd = 0.0, danceSpeed = 0.0, drift[2] = {};
    bool light = true, mips = false, trails = false, white = false, rains = false;
    std::string prints;
    double gallops = 0;
    double stroll = 0;
    std::vector<std::pair<double, double>> way;
    int presses = 0, speaks = 0;
    std::vector<double> keys;
    const auto note = [] { DDrawRhi::over(g_real, [](nvrhi::ITexture* target) { Note::drawRhi(target); }); };
    Gioco::Settings& s = Gioco::settings;
    s.zoom = 0.5f;
    Config::render.smaa = 3;
    Config::render.snow = 0;            // --nevicate and --manto let it snow
    Config::render.weather = false;     // --pioggia and --nebbia say what comes down
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        const char* v = nullptr;
        const auto value = [&](const char* name) { const size_t n = std::strlen(name); return a.compare(0, n, name) == 0 && (v = a.c_str() + n) != nullptr; };
        bool known = true;
        if (a == "--muri-letti")        // for render/lamp_walls.inc: motore/luce/lampade_stanze.py
        {
            WorldLight::readWalls();
            continue;
        }
        if (value("--portale="))
        {
            sscanf_s(v, "%f,%f,%f,%f", &g_gate[0], &g_gate[1], &g_gate[2], &g_gate[3]);
            continue;
        }
        if (value("--quale="))              // with --pagina=eroi --nostre: who is chosen
        {
            page.hero = std::atoi(v);
            continue;
        }
        if (value("--gioco=")) game.assign(v, v + std::strlen(v));
        else if (value("--a=")) known = sscanf_s(v, "%lf,%lf", &gx, &gy) == 2;
        else if (value("--zoom=")) s.zoom = std::clamp(float(std::atof(v)), 0.25f, 4.0f);
        else if (value("--ora=")) s.hour = float(std::atof(v));
        else if (value("--pioggia=")) s.rain = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
        else if (value("--nebbia=")) s.fog = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
        else if (value("--neve=")) s.snow = std::clamp(float(std::atof(v)), 0.0f, 1.0f);
        else if (value("--galoppo=")) gallops = std::atof(v);     // a horse that runs past, so many of its pixels a second
        else if (a == "--orme") trails = true;               // who has walked there: a man, a horse, a crowd
        else if (value("--orme=")) prints = v;              // ... these: a file, a line each (Footprints::add), its place seen from the picture's middle
        else if (value("--bagnato=")) { WorldLight::holdWet(std::atof(v)); rains = std::atof(v) > 0.35; }
        else if (value("--vento=")) Config::render.wind = std::atoi(v) != 0;
        else if (value("--tempo="))                         // what the player asked for with the key (render/weather.h), there from the first frame on
        {
            static const char* const kKinds[] = {"naturale", "neve", "pioggia", "temporale", "bufera", "nebbia", "sereno"};
            static_assert(std::size(kKinds) == Weather::kinds);
            const auto at = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const char* n) { return std::strcmp(n, v) == 0; });
            known = at != std::end(kKinds);
            Weather::ask(static_cast<Weather::Kind>(known ? at - std::begin(kKinds) : 0));
        }
        else if (value("--scritta="))                       // the line the key writes (ui/note.h) after that many presses in the picture, in that language: --scritta=3,IT
        {
            presses = std::atoi(v);
            const char* comma = std::strchr(v, ',');
            speaks = comma ? Language::ofOurs(comma + 1) : 0;
            Note::hold(1.0);
        }
        else if (value("--nomi=")) s.names = std::atoi(v);          // so many names over the world, as with Alt
        else if (a == "--nomi-prima") s.namesLit = true;            // ... under its light, as they were
        else if (value("--ombra-nomi=")) known = sscanf_s(v, "%d,%d", &Config::ui.labelBand, &Config::ui.labelShadow) == 2;  // [UI] LabelBand, LabelShadow
        else if (value("--tasti="))                         // with --serie: the key pressed at those seconds of it, --tasti=1,6.5
        {
            for (const char* p = v; p && *p; p = std::strchr(p, ',') ? std::strchr(p, ',') + 1 : nullptr) keys.push_back(std::atof(p));
        }
        else if (value("--fumo=")) Config::render.smoke = std::atoi(v) != 0;
        else if (value("--occhi=")) Config::render.eyes = std::atoi(v) != 0;
        else if (value("--foglie=")) Config::render.leaves = std::atoi(v) != 0;
        else if (value("--temporale=")) Config::debug.storm = std::atoi(v);      // lightning every so many seconds
        else if (value("--lampo="))                         // lightning that struck so long ago, held; from where: --lampo=0.16,-30,0.6
        {
            float age = 0.16f, azimuth = -30.0f, slope = 0.6f;
            known = sscanf_s(v, "%f,%f,%f", &age, &azimuth, &slope) >= 1;
            Storm::hold(age, azimuth, slope);
        }
        else if (value("--farfalle=")) Config::render.wildlife = std::atoi(v) != 0;
        else if (value("--scarto=") && sscanf_s(v, "%lf,%lf", &moveX, &moveY) == 2) WorldLight::holdCamera(moveX, moveY);    // drawn that far beside the camera
        else if (value("--sposta=") && sscanf_s(v, "%lf,%lf", &moveX, &moveY) == 2) moved = true;                             // the camera itself moved (world's pixels)
        else if (value("--giorno=")) s.day = std::atoi(v);
        else if (value("--sveglie=")) Config::debug.awake = std::atoi(v);
        else if (value("--nevicate=")) Config::render.snow = std::clamp(std::atoi(v), 0, 2);
        else if (value("--manto="))                         // the snow that lies, and how thick it falls: --manto=1,0.7
        {
            const char* falls = std::strchr(v, ',');
            Snowfall::hold(falls ? float(std::atof(falls + 1)) : 0.0f, float(std::atof(v)));
            white = std::atof(v) > 0.25;
        }
        else if (a == "--titolo") titlePageOnly = true;
        else if (value("--finestre=")) windows = v;
        else if (a == "--regia") stage = "it";
        else if (value("--regia=")) stage = v;
        else if (value("--mappa=")) known = sscanf_s(v, "%lf,%lf", &mapX, &mapY) == 2;      // the world map around that point of it (mappa.h)
        else if (a == "--segnalini") mapSymbols = true;
        else if (value("--pellicola="))
        {
            filmFile = absolute(v);
        }
        else if (value("--pagina="))
        {
            static const char* const kPages[] = {"eroi", "carica", "opzioni", "rete", "sigillo", "demone"};
            page.other = static_cast<int>(std::find_if(std::begin(kPages), std::end(kPages), [&](const char* n) { return std::strcmp(n, v) == 0; }) - std::begin(kPages));
            titlePageOnly = known = page.other < static_cast<int>(std::size(kPages));
        }
        else if (value("--carico=")) DDrawRhi::Pagine::progress(float(std::atof(v)) / 100);      // --pagina=sigillo|demone: so much of the loading is done
        else if (value("--ini="))                           // the SacredBild.ini of that folder: what the options page shows, and where its OK saves
        {
            wchar_t folder[MAX_PATH] = {};
            MultiByteToWideChar(CP_ACP, 0, v, -1, folder, MAX_PATH);
            ConfigFile::load(folder);
            ownIni = true;
        }
        else if (a == "--nostre") page.options = true;
        else if (value("--nostre="))
        {
            page.options = true;
            page.language = v;
        }
        else if (value("--nastro=")) known = sscanf_s(v, "%lf,%lf", &tapeRate, &tapeSeconds) >= 1 && tapeRate > 0;
        else if (value("--voci-vere=")) vociFile = v;
        else if (value("--finale=")) endFile = v;
        else if (a == "--marchio=ascaron") logo = DDrawRhi::Apertura::Logo::Ascaron;
        else if (a == "--marchio=nvidia") logo = DDrawRhi::Apertura::Logo::Nvidia;
        else if (value("--topo=")) known = sscanf_s(v, "%lf,%lf", &page.x, &page.y) == 2;
        else if (a == "--topo-gira") page.circle = true;
        else if (value("--clic=")) page.clicks = std::atoi(v);
        else if (value("--poi=")) page.then = v;
        else if (value("--rotella=")) page.wheel = std::atoi(v);
        else if (value("--trascina=")) known = page.drag = sscanf_s(v, "%lf,%lf", &page.toX, &page.toY) == 2;
        else if (a == "--voci") page.entries = true;
        else if (value("--film=")) known = sscanf_s(v, "%d,%d", &page.film, &page.every) == 2;
        else if (value("--misura=")) known = sscanf_s(v, "%dx%d", &s.width, &s.height) == 2;
        else if (value("--monitor=")) return monitors(v);
        else if (value("--foto=")) photo = v;
        else if (value("--elenco=")) places = photo = v;
        else if (value("--lampade=")) lampFile = v;         // with --serie: every frame's lamps, a line each (Gioco::Light::tell)
        else if (value("--cielo=")) skyFile = v;            // with --serie: every frame's weather, a line each (Gioco::Light::sky)
        // The frames of a movement, a line each: X Y (the middle, the world's pixels) ZOOM SECONDS [HOUR SNOW-THAT-LIES SNOW-THAT-FALLS [THE GAME'S RAIN
        // AND FLAKES]]; hours from 24 on are of the next days, a snow that lies of less than 0 is the calendar's; --foto=-: to the standard output
        else if (value("--serie=")) series = v;
        else if (a == "--grigio") g_grey = true;
        else if (a == "--lume-fermo" || a == "--senza-lume") (a == "--senza-lume" ? s.heroDark : s.heroWaits) = true;
        else if (a == "--vicini") s.alone = true;
        else if (value("--ritaglio="))                      // ... and the part of them that goes to --foto, raw BGRA one after the other
        {
            known = sscanf_s(v, "%ld,%ld,%ld,%ld", &part.left, &part.top, &part.right, &part.bottom) == 4;
            part.right += part.left;
            part.bottom += part.top;
        }
        else if (value("--hdr="))
        {
            const std::string text = v;
            const size_t comma = text.find(',', text.find(',') + 1);
            SetEnvironmentVariableA("ANCARIA_HDR", text.substr(0, comma).c_str());
            hdrFile = comma != std::string::npos ? text.substr(comma + 1) : "";
            hdr = true;
        }
        else if (value("--giri=")) turns = std::max(1, std::atoi(v));
        else if (value("--perdi=")) losing = std::atoi(v);      // after so many frames the graphics card is taken away; it has to go on without
        else if (value("--mangia=")) { eaten = std::atoi(v); eatLate = std::strstr(v, "film") != nullptr; }
        else if (a == "--campiona") samples = true;
        else if (value("--secondi="))
        {
            s.seconds = std::atof(v);
            for (const char* p = v; p && *p; p = std::strchr(p, ',') ? std::strchr(p, ',') + 1 : nullptr) page.times.push_back(std::atof(p));
        }
        else if (value("--vista=")) DDrawRhi::Luce::look(std::atoi(v));
        else if (value("--smaa=")) Config::render.smaa = std::clamp(std::atoi(v), 0, 3);
        else if (value("--filtro="))                        // [Render] Filter: --filtro=Nostalgia, or how much of it: --filtro=Nostalgia,60
        {
            const char* const much = std::strchr(v, ',');
            Config::render.filter = Filter::of(std::wstring(v, much ? much : v + std::strlen(v)).c_str());
            Config::render.filterStrength = much ? std::clamp(std::atoi(much + 1), 0, 100) : 100;
            known = Config::render.filter != Filter::None;
        }
        else if (a == "--sotterraneo") s.dungeon = true;
        else if (a == "--spenta") light = false;
        else if (a == "--originale") s.original = true;
        else if (value("--piano="))                         // and the house that is open there, as in the lines of --elenco: --piano=1,COLUMN,ROW
        {
            int column = 0, row = 0;
            const int n = sscanf_s(v, "%d,%d,%d", &s.floor, &column, &row);
            known = n == 1 || n == 3;
            s.floor = std::clamp(s.floor, 0, 4);
            s.house = n == 3 ? column << 16 | row : s.house;
        }
        else if (const char* e = a.starts_with("--eroe=") ? a.c_str() + 7 : nullptr)
        {
            if (!Gioco::Hero::load(e)) fail(std::string("leggere ") + e);
        }
        else if (a == "--mip") mips = true;
        else if (a == "--leggera") DDrawRhi::Luce::lighter(Config::render.luceLighter = true);           // the light for weak cards
        else if (value("--gradini=")) g_steps = std::atof(v);
        else if (value("--grande=")) Config::render.luceSize = std::clamp(std::atoi(v), 50, 100);      // the world drawn so large, in percent, and brought back to size
        else if (a == "--senza-accumulo") DDrawRhi::Luce::steady(false);    // every frame by itself
        else if (value("--nitidezza=")) Config::render.sharpness = std::clamp(std::atoi(v), 0, 100);
        else if (value("--nitida-terra=")) Config::render.groundSharpness = std::clamp(std::atoi(v), 0, 100);
        else if (bool* const flag = value("--fluidi=") ? &Config::render.smoothPictures : value("--pendii=") ? &Config::render.treesOnSlopes
            : value("--passaggi=") ? &Config::render.groundHeights : value("--lustri=") ? &Config::render.groundGloss : nullptr)     // (one branch: the compiler has a limit)
        {
            *flag = std::atoi(v) != 0;
        }
        else if (value("--figure=")) Config::render.figures = std::clamp(std::atoi(v), 0, 200);
        else if (value("--colori=")) Config::render.dayColours = std::clamp(std::atoi(v), 0, 100);
        else if (value("--lame=")) s.trails = sscanf_s(v, "%d,%d,%d,%d,%d", &s.blades[0], &s.blades[1], &s.blades[2], &s.blades[3], &s.trails) == 5 && s.trails;
        else if (value("--figura="))                        // [Render] FigureLight, each part of it: --figura=0,0,0,0 is the light as it was
        {
            float* f = Config::render.figureParts;
            std::sscanf(v, "%f,%f,%f,%f", f, f + 1, f + 2, f + 3);
        }
        else if (value("--notte=")) Config::render.night = std::clamp(std::atoi(v), 0, 100);
        else if (value("--rimbalzo=")) Config::render.bounce = std::clamp(std::atoi(v), 0, 1000);
        else if (value("--volta=")) Config::render.skyShade = std::clamp(std::atoi(v), 0, 100);
        else if (const char* f = a.starts_with("--shader=") ? a.c_str() + 9 : nullptr) Rhi::shadersFrom(std::wstring(f, f + std::strlen(f)));     // <entry>.dxil, instead of those built in
        else if (a == "--passi" || a == "--pezzi-del-fotogramma")      // what every pass of the light takes, or every part of a frame
            a == "--passi" ? DDrawRhi::Luce::profile(true) : DDrawRhi::Context::timeParts(true);
        else if (value("--cammina=")) stroll = std::atof(v);
        else if (value("--tappe="))
        {
            for (const char* p = v; p && *p; p = std::strchr(p, ';') ? std::strchr(p, ';') + 1 : nullptr)
            {
                double x, y;
                if (sscanf_s(p, "%lf,%lf", &x, &y) == 2) way.push_back({x, y});
            }
            known = way.size() > 1;
            if (known) { gx = way[0].first; gy = way[0].second; }
        }
        else if (a == "--installato") s.installed = true;
        else if (const char* m = a.starts_with("--moto=") ? a.c_str() + 7 : nullptr)
        {
            if (!Gioco::Hero::moves(m)) fail(std::string("leggere ") + m);
        }
        else if (a == "--eroe-scheda") s.heroOnCard = true;
        else if (value("--segno=")) s.sign = v;
        else if (a == "--segno-spento") s.signDark = true;
        else if (value("--orlo-segni=")) Config::ui.labelShadow = std::atoi(v);
        // The hero's bones sway: SPEED times the clock, to the moment END at the last frame, so the same picture comes at every speed.
        else if (value("--eroe-balla="))
        {
            s.heroOnCard = s.heroDances = true;
            sscanf_s(v, "%lf,%lf", &danceEnd, &danceSpeed);
        }
        else if (a == "--eroe-ignoto") s.heroUnknown = true;
        else if (value("--eroe-tipo=")) s.heroType = static_cast<uint32_t>(std::atoi(v));    // 5207: a barrel, 5209: a chest
        // The view goes by so many of the world's pixels a frame, to its place at the last one.
        else if (value("--gente="))                         // [Render] Crowd: the people of that file (motore\\folla), whom the game's folder has not yet
        {
            people = v;
            if (const size_t bar = people.find('|'); bar != std::string::npos)
            {
                meets = people.substr(bar + 1);             // --gente=PEOPLE|FILE: how they get past each other, nobody drawn; the lines of that file: below
                people.resize(bar);
            }
        }
        else if (value("--carro="))                         // the travelling merchant's wagon: COLUMN,ROW,KIND
        {
            double column = 0.0, row = 0.0;
            int kind = 0;
            std::sscanf(v, "%lf,%lf,%d", &column, &row, &kind);
            Caravan::only(column, row, kind);
        }
        else if (value("--scorre=")) sscanf_s(v, "%lf,%lf", &drift[0], &drift[1]);
        else if (value("--luci="))
        {
            for (const char* p = v; p && *p; p = std::strchr(p, ';') ? std::strchr(p, ';') + 1 : nullptr)
            {
                std::array<int, 3> l = {};
                if (sscanf_s(p, "%d,%d,%d", &l[0], &l[1], &l[2]) >= 2) s.tableLights.push_back(l);
            }
        }
        else if (a == "--pezzi") g_tell = true;
        else if (a == "--solo-terra") s.groundOnly = true;
        else if (a == "--senza-gruppi") Config::render.batchSkinned = false;
        else if (value("--memoria=")) s.budgetMB = std::atoi(v);
        else if (a == "--senza-atlante") Config::render.atlas = false;
        else if (a == "--dred") Config::debug.rhiDred = true;
        else if (a == "--prudente") Config::ddraw.careful = 1;
        else if (value("--prudente=")) Config::ddraw.careful = std::atoi(v);
        else if (a == "--validazione") Config::debug.rhiValidation = 1;
        else if (value("--validazione=")) Config::debug.rhiValidation = std::atoi(v);
        else known = false;
        if (!known)
        {
            std::printf("non capisco «%s»\nesplora.exe [--a=GX,GY] [--zoom=0.5..2] [--ora=0..24] [--misura=2560x1440] [--foto=USCITA.bmp] [--giri=N] "
                "[--secondi=T] [--sotterraneo] [--spenta] [--originale] [--smaa=0..3] [--mip] [--eroe=FILE] [--piano=1..4]\n", argv[i]);
            return 2;
        }
    }
    // The engine reads the game's files by relative path, as in the game; nothing is written there.
    g_home = absolute(".");
    photo = photo.empty() ? photo : absolute(photo);
    series = series.empty() ? series : absolute(series);
    hdrFile = hdrFile.empty() ? hdrFile : absolute(hdrFile);
    vociFile = vociFile.empty() ? vociFile : absolute(vociFile);
    endFile = endFile.empty() ? endFile : absolute(endFile);
    Log::init(L"esplora.log");
    if (!SetCurrentDirectoryW(game.c_str()))
    {
        fail("la cartella del gioco non c'è");
    }
    std::string error;
    if (!Dati::open(game, error))
    {
        fail("i dati del gioco: " + error);
    }
    go(gx, gy);
    if (moved)
    {
        s.x += moveX;
        s.y += moveY;
    }
    if (trails)
    {
        walkers(s.x, s.y);
    }
    if (std::ifstream file(prints); file)
    {
        for (float p[8]; file >> p[0] >> p[1] >> p[2] >> p[3] >> p[4] >> p[5] >> p[6] >> p[7];)
        {
            Footprints::add(static_cast<float>(s.x) + p[0], static_cast<float>(s.y) + p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
        }
    }
    g_hand.zoom = s.zoom;
    g_hand.light = light;

    Config::ddraw.nvrhi = true;
    Config::ddraw.vulkan = false;
    Config::render.luce = true;         // installed; --spenta turns it off per frame
    Config::render.groundMips = mips;
    Config::render.groundCompression = false;
    Config::debug.d3dStats = true;      // measures the light
    if (!ownIni)                        // with --ini the options page shows that file's own choice
    {
        Config::display.vsync = (photo.empty() && !stroll && !tapeRate) || !filmFile.empty();
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW c = {};
    c.lpfnWndProc = &windowProc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    c.lpszClassName = L"SacraAncariaEsplora";
    RegisterClassW(&c);
    RECT area = {0, 0, photo.empty() ? s.width / 2 : 640, photo.empty() ? s.height / 2 : 360};
    DWORD style = WS_OVERLAPPEDWINDOW;
    if (hdr && !photo.empty())
    {
        area = {0, 0, s.width, s.height};       // pixel for pixel
        style = WS_POPUP;
        DDrawRhi::Hdr::onPainted(&keepBack);
    }
    AdjustWindowRect(&area, style, FALSE);
    const HWND window = CreateWindowW(c.lpszClassName, L"Sacra Ancaria", style, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left,
        area.bottom - area.top, nullptr, nullptr, c.hInstance, nullptr);

    if (eaten && !eatLate) eat(eaten);
    g_mapOpen = space().used;
    large("prima del motore");
    Gioco::connect();
    openDevice(window, s.width, s.height);
    if (tapeRate > 0)
    {
        tapePage(window, s.width, s.height, tapeRate, tapeSeconds, vociFile, endFile, page.times, photo, tapeOut);
        ExitProcess(0);
    }
    if (logo != DDrawRhi::Apertura::Logo::None)
    {
        logoPage(window, s.width, s.height, logo, page.times, photo);
        ExitProcess(0);
    }
    if (!filmFile.empty())
    {
        if (eaten && eatLate) eat(eaten);
        film(window, s.width, s.height, filmFile, page.times, photo);
        return 0;
    }
    if (!windows.empty())
    {
        const bool made = Finestre::photos(g_real, s.width, s.height, windows, photo, {[&] { present(window); }, [&](const std::string& file) { return saveBmp(file, s.width, s.height); }});
        std::fflush(stdout);
        ExitProcess(made ? 0 : 1);
    }
    if (titlePageOnly)
    {
        titlePage(window, s.width, s.height, page, photo);
        ExitProcess(0);
    }
    DeviceProxy* proxy = DeviceProxy::wrap(g_real, g_ddraw);
    Gioco::deviceReady(g_ddraw, proxy);
    Config::render.crowd = people.empty() ? 0 : 1;
    if (vociFile.empty())
    {
        Config::ui.voices = 0;      // they ask the game what is open
    }
    if (!people.empty())
    {
        Crowd::from(people.c_str(), (std::filesystem::path(game).string() + "\\PAK\\models.pak").c_str());
    }
    large("motore acceso");
    const auto keep = [&](const char* what) {
        if (photo.empty()) return;
        std::filesystem::path name = photo;
        name.replace_filename(name.stem().wstring() + L"_" + std::filesystem::path(what).wstring() + L".bmp");
        saveBmp(name.string(), s.width, s.height);
    };
    if (!stage.empty())
    {
        ExitProcess(Regia::test(g_ddraw, g_target, proxy, s.width, s.height, stage, keep));
    }
    if (mapX >= 0)
    {
        ExitProcess(Mappa::test(g_ddraw, g_target, proxy, s.width, s.height, mapX, mapY, mapSymbols,
            [&] { present(window); if (!photo.empty()) saveBmp(photo, s.width, s.height); }, keep));
    }
    if (stroll > 0 && way.size() > 1)
    {
        ::stroll(window, way, stroll, light);
        ExitProcess(0);
    }
    if (photo.empty())
    {
        ShowWindow(window, SW_SHOW);
        walk(window);
        ExitProcess(0);
    }

    // The first frame came without some of its textures: the next ones have them all, and nothing of that one in them.
    const auto allThere = [] {
        Gioco::finishTextures();
        if (DDrawRhi::Luce::steady())
        {
            DDrawRhi::Luce::steady(false);
            DDrawRhi::Luce::steady(true);
        }
    };

    if (!series.empty())
    {
        FILE *list = nullptr, *out = nullptr, *lamps = nullptr, *skies = nullptr;
        if (!skyFile.empty() && fopen_s(&skies, skyFile.c_str(), "w") != 0)
        {
            fail("scrivere " + skyFile);
        }
        const int firstDay = s.day;
        if (!lampFile.empty() && fopen_s(&lamps, lampFile.c_str(), "w") != 0)
        {
            fail("scrivere " + lampFile);
        }
        const bool tape = tapeOut >= 0;
        out = tape ? _fdopen(tapeOut, "wb") : nullptr;
        if (fopen_s(&list, series.c_str(), "r") != 0 || !list || (!tape && fopen_s(&out, photo.c_str(), "wb") != 0) || !out)
        {
            fail("leggere " + series + " o scrivere " + photo);
        }
        if (part.right <= part.left)
        {
            part = {0, 0, s.width, s.height};
        }
        char line[256];
        int made = 0;
        double pressed = -100.0;
        while (std::fgets(line, sizeof(line), list))
        {
            float lies = 0.0f, falls = 0.0f;
            const bool shown = line[0] != '~';      // ~: drawn, and not kept
            const int read = sscanf_s(line + !shown, "%lf %lf %f %lf %f %f %f %f %f", &s.x, &s.y, &s.zoom, &s.seconds, &s.hour, &lies, &falls, &s.rain, &s.snow);
            if (read < 4)
            {
                continue;
            }
            s.heroMoment = danceEnd + danceSpeed * s.seconds;
            if (read >= 7 && lies >= 0.0f)
            {
                Snowfall::hold(falls, lies);
            }
            if (read >= 5 && s.hour >= 24.0f)
            {
                s.day = firstDay + static_cast<int>(s.hour / 24.0f);
                s.hour = std::fmod(s.hour, 24.0f);
            }
            else if (read >= 5)
            {
                s.day = firstDay;
            }
            Gioco::Hero::step();
            while (made && !keys.empty() && s.seconds >= keys.front())
            {
                keys.erase(keys.begin());
                Weather::next(light, speaks);
                pressed = s.seconds;
            }
            // The first one stands still until every texture is there.
            for (int turn = 0; turn < (made ? 1 : turns + 2); ++turn)
            {
                Config::render.luce = light;
                WorldLight::holdClock(100.0 + s.seconds);
                Gioco::frame();
                if (pressed >= 0.0)
                {
                    Note::hold(s.seconds - pressed);
                    note();
                }
                present(window);
                Gioco::finishTextures();
            }
            if (shown && !appendRaw(out, part))
            {
                fail("leggere l'immagine");
            }
            if (lamps)
            {
                Gioco::Light::tell(lamps, made);
            }
            if (skies)
            {
                Gioco::Light::sky(skies, s.seconds);
            }
            ++made;
        }
        std::fclose(out);
        if (lamps)
        {
            std::fclose(lamps);
        }
        if (skies)
        {
            std::fclose(skies);
        }
        std::printf("serie: %d fotogrammi di %ldx%ld in %s\n", made, part.right - part.left, part.bottom - part.top, photo.c_str());
        std::fflush(stdout);
        ExitProcess(0);
    }

    if (!meets.empty())
    {
        // One place a line: X Y (the middle, the world's pixels) SECONDS STEP HOUR RAIN (it begins after a minute and lasts so long) ALL (1: not only what is
        // in the picture; 2 more: they don't look out for each other) FILE. Into that: of every step how many, and Crowd::There of each.
        FILE* list = nullptr;
        if (fopen_s(&list, meets.c_str(), "r") != 0 || !list)
        {
            fail("leggere " + meets);
        }
        char line[1024], file[900];
        double lasts = 0.0, step = 0.0;
        float hour = 0.0f, rain = 0.0f;
        int all = 0;
        std::vector<Crowd::There> there;
        while (std::fgets(line, sizeof(line), list))
        {
            if (sscanf_s(line, "%lf %lf %lf %lf %f %f %d %899[^\r\n]", &s.x, &s.y, &lasts, &step, &hour, &rain, &all, file, static_cast<unsigned>(sizeof(file))) != 8)
            {
                continue;
            }
            s.hour = hour;
            for (int turn = 0; turn < 3; ++turn)
            {
                Gioco::frame();
                present(window);
                if (turn == 0)
                {
                    allThere();
                }
            }
            FILE* out = nullptr;
            if (fopen_s(&out, file, "wb") != 0 || !out)
            {
                fail(std::string("scrivere ") + file);
            }
            const double began = now();
            size_t most = 0;
            for (double t = 0.0; t < lasts; t += step)
            {
                Crowd::rehearse(1000.0 + t, static_cast<float>(std::fmod(hour + t / 150.0, 24.0)), t > 60.0 && t < 60.0 + rain ? 1.0f : 0.0f, (all & 1) != 0, (all & 2) != 0, there);
                const uint32_t n = static_cast<uint32_t>(there.size());
                std::fwrite(&n, 4, 1, out);
                std::fwrite(there.data(), sizeof(Crowd::There), n, out);
                most = std::max(most, there.size());
            }
            std::fclose(out);
            Crowd::rehearse(-1.0, 0.0f, 0.0f, false, false, there);
            std::printf("%s: %zu persone al massimo, %.0f s in %.1f\n", file, most, lasts, now() - began);
            std::fflush(stdout);
        }
        std::fclose(list);
        ExitProcess(0);
    }
    if (!places.empty())
    {
        // One picture a line: X Y (the middle, the world's pixels) STOREY COLUMN ROW (the house it opens, 0 0 0: none) FILE.
        // With --ritaglio that part of each, raw, one after the other in the FILE of the first line; with --lampade its lamps too.
        FILE *list = nullptr, *parts = nullptr, *lamps = nullptr;
        if (!lampFile.empty() && fopen_s(&lamps, lampFile.c_str(), "w") != 0)
        {
            fail("scrivere " + lampFile);
        }
        if (fopen_s(&list, photo.c_str(), "r") != 0 || !list)
        {
            fail("leggere " + photo);
        }
        char line[1024], file[900];
        int column = 0, row = 0, made = 0;
        const double began = now();
        while (std::fgets(line, sizeof(line), list))
        {
            if (sscanf_s(line, "%lf %lf %d %d %d %899[^\r\n]", &s.x, &s.y, &s.floor, &column, &row, file, static_cast<unsigned>(sizeof(file))) != 6)
            {
                continue;
            }
            s.house = s.floor > 0 ? column << 16 | row : -1;
            s.heroMoment = danceEnd + danceSpeed * made;
            Config::render.luce = light;
            FarTiles::jumped();
            for (int turn = 0; turn < 10; ++turn)
            {
                WorldLight::holdClock(100.0);
                Gioco::frame();
                present(window);
                if (turn == 0)
                {
                    allThere();
                }
            }
            const bool some = part.right > part.left;
            if (some && !parts && fopen_s(&parts, file, "wb") != 0)
            {
                fail(std::string("scrivere ") + file);
            }
            if (some ? !appendRaw(parts, part) : !saveBmp(file, s.width, s.height))
            {
                fail(std::string("scrivere ") + file);
            }
            if (lamps)
            {
                Gioco::Light::tell(lamps, made);
            }
            if (++made % 50 == 0)
            {
                std::printf("%d foto in %.0f s\n", made, now() - began);
                std::fflush(stdout);
            }
        }
        for (FILE* f : {parts, lamps})
        {
            if (f)
            {
                std::fclose(f);
            }
        }
        std::printf("fatte %d foto in %.0f s\n", made, now() - began);
        std::fflush(stdout);
        ExitProcess(0);
    }

    const double start = now();
    double total = 0, slowest = 0, first = 0;
    std::vector<float> card;            // the light on the graphics card, frame by frame
    std::vector<double> mine;           // making the frame on this thread, waiting for nothing
    DDrawRhi::Context::Counters& told = DDrawRhi::Context::counters();
    uint64_t orders = 0, ordersBefore = 0, replayed = 0, replayedBefore = 0;
    Sampler sampler;
    if (samples)
    {
        sampler.begin();
    }
    const double seconds = s.seconds, place[2] = {s.x, s.y};
    for (int turn = 0; turn < turns + 2; ++turn)
    {
        const double t = now();
        if (losing && turn == losing)
        {
            MenuTour::lose();
        }
        if (losing && turn > losing + 40)
        {
            std::printf("scheda tolta dopo %d fotogrammi: altri 40 senza, e il programma e' vivo; persa: %s\n", losing, Rhi::lost() ? "si'" : "no");
            std::fflush(stdout);
            TerminateProcess(GetCurrentProcess(), 0);
        }
        Config::render.luce = light;
        s.seconds = seconds + turn / 60.0;
        s.heroMoment = danceEnd + danceSpeed * (turn - turns - 1) / 60.0;
        s.x = place[0] + drift[0] * (turn - turns - 1);
        s.y = place[1] + drift[1] * (turn - turns - 1);
        if (losing && turn > losing)
        {
            s.x += 400.0 * (turn - losing);     // on to places whose pictures it does not have yet
        }
        WorldLight::holdClock(100.0 + s.seconds);       // the same picture every time
        // --galoppo: its four hooves one after the other, some 2.6 times a second, to the middle of the picture at the end.
        const auto beats = [](int n) { return (n / 4 + 0.17 * (n % 4)) / 2.6; };
        for (static int step = 0; gallops > 0 && beats(step) < turn / 60.0; ++step)
        {
            const double left = (turns - turn) / 60.0;
            const float dx = 0.93f, dy = 0.37f;
            const double side = step % 2 ? 4.0 : -4.0;
            Smoke::kicks({s.x - dx * left * gallops - dy * side, s.y + (-dy * left * gallops + dx * side) / 2.2, dx, dy, 8.3f,
                float(std::clamp((gallops - 110.0) / 190.0, 0.0, 1.0)), white ? Smoke::Kick::Of::Snow : rains ? Smoke::Kick::Of::Water : Smoke::Kick::Of::Dust});
        }
        // --portale=RIGHT,DOWN,OPEN,FLASH: one of the orcs' portals, so many of the world's pixels from the middle of the picture.
        if (g_gate[2] > 0.0f)
        {
            Smoke::gate({s.x + g_gate[0], s.y + g_gate[1], g_gate[2], g_gate[3], 0.37f});
            const float red[3] = {1.0f * (0.9f + 1.6f * g_gate[3]), 0.36f * (0.9f + 1.6f * g_gate[3]), 0.10f * (0.9f + 1.6f * g_gate[3])};
            WorldLight::lantern(0x504F5254u, static_cast<float>(s.width * 0.5 + g_gate[0] / s.zoom), static_cast<float>(s.height * 0.5 + g_gate[1] / s.zoom),
                90.0f / s.zoom, 390.0f, red);
        }
        // The engine starts them anew every second.
        if (turn > 11)
        {
            const uint64_t was[2] = {ordersBefore, replayedBefore};
            const uint64_t is[2] = {told.draws, told.replayTicks};
            orders += is[0] >= was[0] ? is[0] - was[0] : is[0];
            replayed += is[1] >= was[1] ? is[1] - was[1] : is[1];
        }
        ordersBefore = told.draws;
        replayedBefore = told.replayTicks;
        // Its own time: not what it stood aside for other programs. The cycles of the clock are measured against the other clock.
        static const double clock = [] {
            const double from = now();
            const uint64_t cycles = __rdtsc();
            while (now() - from < 0.05) {}
            return static_cast<double>(__rdtsc() - cycles) / (now() - from);
        }();
        ULONG64 begun = 0, ended = 0;
        QueryThreadCycleTime(GetCurrentThread(), &begun);
        sampler.on = samples && turn > 11;
        DDrawRhi::Context::part("mondo");
        Gioco::frame();
        DDrawRhi::Context::part(nullptr);
        sampler.on = false;
        QueryThreadCycleTime(GetCurrentThread(), &ended);
        if (turn > 11)
        {
            mine.push_back(static_cast<double>(ended - begun) / clock * 1000.0);
        }
        present(window);
        const double ms = (now() - t) * 1000.0;
        if (turn == 0)
        {
            allThere();
            first = (now() - start) * 1000.0;
        }
        if (turn > 11)
        {
            total += ms;
            slowest = std::max(slowest, ms);
        }
        if (turn > 60)
        {
            card.push_back(DDrawRhi::Luce::milliseconds());
            DDrawRhi::Luce::profiled();     // --passi: every pass timed again, for the mean of them all
            DDrawRhi::Context::parts();
        }
    }
    if (presses)
    {
        Weather::ask(Weather::Natural);
        for (int i = 0; i < presses; ++i)
        {
            if (ownIni && Filter::chosen())     // with --filtro=, and --ini= for what is kept: the same key with Ctrl
            {
                Filter::next(speaks);
            }
            else
            {
                Weather::next(light, speaks);
            }
        }
        note();
    }
    if (!hdrFile.empty() && !saveBack(hdrFile))
    {
        fail("scrivere " + hdrFile);
    }
    if (!saveBmp(photo, s.width, s.height))
    {
        fail("scrivere " + photo);
    }
    const Gioco::Counts& n = Gioco::counts;
    std::printf("%s: %dx%d zoom %.2f ore %.2f; %u righe, %u tessere (%u lontane), %u disegni, %u miniature, %u ombre, %u celle liquide (%u svuotamenti), "
        "%u miniature sott'acqua, %u texture mancanti; primo fotogramma con le texture %.0f ms; luce %.3f ms", photo.c_str(), s.width, s.height, s.zoom,
        s.hour, n.rows, n.tiles, n.beside, n.sprites, n.miniatures, n.shadows, n.water, n.waterFlushes, n.liquid, n.missing, first,
        double(DDrawRhi::Luce::milliseconds()));
    if (turns > 11)
    {
        std::printf("; fotogramma medio %.2f ms, il peggiore %.2f", total / (turns - 10), slowest);
    }
    if (!card.empty())
    {
        std::sort(card.begin(), card.end());
        std::printf("; luce sulla scheda: meta' dei fotogrammi sotto %.3f ms, 95%% sotto %.3f (%zu)", card[card.size() / 2],
            card[card.size() * 95 / 100], card.size());
    }
    if (!mine.empty())
    {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        const double frames = static_cast<double>(mine.size());
        std::sort(mine.begin(), mine.end());
        std::printf("; processore: %.3f ms (il quarto piu' svelto sotto %.3f), chi disegna %.3f ms, %.0f ordini", mine[mine.size() / 2], mine[mine.size() / 4],
            static_cast<double>(replayed) * 1000.0 / static_cast<double>(frequency.QuadPart) / frames, static_cast<double>(orders) / frames);
    }
    std::printf("\n");
    if (samples)
    {
        sampler.end(static_cast<double>(mine.size()), std::accumulate(mine.begin(), mine.end(), 0.0));
    }
    tellParts();
    std::vector<std::pair<std::string, float>> passes = DDrawRhi::Luce::profiled();
    if (std::any_of(passes.begin(), passes.end(), [](const auto& p) { return p.second > 0.0f; }))
    {
        std::vector<std::pair<std::string, float>> sums;
        for (const auto& [name, time] : passes)
        {
            const auto at = std::find_if(sums.begin(), sums.end(), [&](const auto& s) { return s.first == name; });
            if (at == sums.end())
            {
                sums.emplace_back(name, time);
            }
            else
            {
                at->second += time;
            }
        }
        std::sort(sums.begin(), sums.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        for (const auto& [name, time] : sums)
        {
            std::printf("  %-14s %7.3f ms\n", name.empty() ? "copia" : name.c_str(), time);
        }
    }
    std::fflush(stdout);
    ExitProcess(0);
}
