#include "game/film.h"
#include "game/media_events.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "diag/silence.h"
#include "rhi/rhi.h"
#include "log.h"

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>

using Microsoft::WRL::ComPtr;

namespace
{
    // The largest picture the films have: what the card must be able to decode.
    constexpr UINT kWidth = 3840, kHeight = 2160;
    // H.264, the one every card has (d3d11.h's GUID, in no library this links against).
    constexpr GUID kH264 = {0x1b81be68, 0xa0c7, 0x11d3, {0xb9, 0x84, 0x00, 0xc0, 0x4f, 0x2e, 0x73, 0xc5}};
    // One is shown, one is being written, and what the card still reads is not written again.
    constexpr int kSlots = 4;

    struct Slot
    {
        nvrhi::TextureHandle texture;       // of the game's renderer
        ComPtr<ID3D11Texture2D> mirror;     // the same memory, for the decoder's device
        ComPtr<ID3D11Query> written;
    };

    struct State
    {
        bool started = false;               // Media Foundation
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        ComPtr<IMFDXGIDeviceManager> manager;
        ComPtr<MediaEvents> events;
        ComPtr<IMFMediaEngine> engine;
        Slot slots[kSlots];
        int next = 0, pending = -1, newest = -1;
        DWORD width = 0, height = 0;
        float aspect = 1.0f;
        bool failed = false;

        int pictures = 0, late = 0;         // late: more than two pictures' time after the one before
        double first = 0, last = 0, longest = 0;
    };
    State g;

    double now()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart) * s_tick;
    }

    bool no(const char* what, HRESULT hr)
    {
        LOG("Film: {} ({:08x})", what, static_cast<uint32_t>(hr));
        return false;
    }

    // A Direct3D 11 device on the card the game is drawn with, for the decoder.
    bool makeDevice()
    {
        LUID luid = {};
        if (!Rhi::adapter(luid))
        {
            return no("needs Direct3D 12", E_NOINTERFACE);
        }
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter1> adapter;
        HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr))
        {
            hr = factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter));
        }
        const HMODULE module = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto create = module ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(module, "D3D11CreateDevice")) : nullptr;
        if (FAILED(hr) || !create)
        {
            return no("no Direct3D 11 on this card", hr);
        }
        constexpr D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        hr = create(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            kLevels, static_cast<UINT>(std::size(kLevels)), D3D11_SDK_VERSION, &g.device, nullptr, &g.context);
        ComPtr<ID3D11Multithread> threads;
        if (SUCCEEDED(hr))
        {
            hr = g.context.As(&threads);
        }
        if (FAILED(hr))
        {
            return no("no Direct3D 11 device with video", hr);
        }
        threads->SetMultithreadProtected(TRUE);     // the Media Engine decodes on threads of its own
        ComPtr<ID3D11VideoDevice> video;
        hr = g.device.As(&video);
        UINT configurations = 0;
        if (SUCCEEDED(hr))
        {
            const D3D11_VIDEO_DECODER_DESC desc = {kH264, kWidth, kHeight, DXGI_FORMAT_NV12};
            hr = video->GetVideoDecoderConfigCount(&desc, &configurations);
        }
        if (FAILED(hr) || !configurations)
        {
            return no("this card doesn't decode 3840x2160", hr);
        }
        UINT token = 0;
        hr = MFCreateDXGIDeviceManager(&token, &g.manager);
        if (SUCCEEDED(hr))
        {
            hr = g.manager->ResetDevice(g.device.Get(), token);
        }
        return SUCCEEDED(hr) || no("no device manager", hr);
    }

    bool start(const std::wstring& file)
    {
        ComPtr<IMFMediaEngineClassFactory> factory;
        ComPtr<IMFAttributes> attributes;
        HRESULT hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr))
        {
            hr = MFCreateAttributes(&attributes, 3);
        }
        if (SUCCEEDED(hr))
        {
            g.events.Attach(new MediaEvents());
            attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, g.events.Get());
            attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, g.manager.Get());
            attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
            hr = factory->CreateInstance(0, attributes.Get(), &g.engine);
        }
        if (SUCCEEDED(hr))
        {
            BSTR url = SysAllocString(file.c_str());
            hr = g.engine->SetSource(url);
            SysFreeString(url);
        }
        if (SUCCEEDED(hr) && Silence::on())
        {
            hr = g.engine->SetMuted(TRUE);
        }
        if (SUCCEEDED(hr))
        {
            hr = g.engine->Play();
        }
        return SUCCEEDED(hr) || no("Media Foundation can't play it", hr);
    }

    // The textures, once the film's size is known.
    bool makeSlots()
    {
        DWORD ax = 0, ay = 0;
        if (FAILED(g.engine->GetNativeVideoSize(&g.width, &g.height)) || !g.width || !g.height)
        {
            return false;
        }
        g.aspect = static_cast<float>(g.width) / static_cast<float>(g.height);
        if (SUCCEEDED(g.engine->GetVideoAspectRatio(&ax, &ay)) && ax && ay)
        {
            // Of the whole picture for this engine; of a pixel, by its documentation.
            const float told = static_cast<float>(ax) / static_cast<float>(ay);
            g.aspect = std::abs(told - 1.0f) < 0.01f ? g.aspect : told;
        }
        ComPtr<ID3D11Device1> device;
        HRESULT hr = g.device.As(&device);
        std::scoped_lock lock(DDrawRhi::Context::lock());
        for (Slot& s : g.slots)
        {
            s.texture = Rhi::device()->createTexture(nvrhi::TextureDesc().setWidth(g.width).setHeight(g.height).setFormat(nvrhi::Format::BGRA8_UNORM)
                .setIsRenderTarget(true).setSharedResourceFlags(nvrhi::SharedResourceFlags::Shared).setDebugName("film")
                .setInitialState(nvrhi::ResourceStates::Common).setKeepInitialState(true));
            const HANDLE shared = s.texture ? static_cast<HANDLE>(s.texture->getNativeObject(nvrhi::ObjectTypes::SharedHandle).pointer) : nullptr;
            if (SUCCEEDED(hr))
            {
                hr = shared ? device->OpenSharedResource1(shared, IID_PPV_ARGS(&s.mirror)) : E_HANDLE;
            }
            if (shared)
            {
                CloseHandle(shared);        // the renderer keeps none open
            }
            if (SUCCEEDED(hr))
            {
                const D3D11_QUERY_DESC query = {D3D11_QUERY_EVENT, 0};
                hr = device->CreateQuery(&query, &s.written);
            }
        }
        if (FAILED(hr))
        {
            g.failed = true;
            return no("the two devices share no textures", hr);
        }
        return true;
    }

    // The picture being written becomes the newest once the card is done with it, waited for `patience` seconds.
    void settle(double patience)
    {
        const double until = now() + patience;
        while (g.pending >= 0)
        {
            const HRESULT hr = g.context->GetData(g.slots[g.pending].written.Get(), nullptr, 0, 0);
            if (hr == S_OK)
            {
                g.newest = g.pending;
                g.pending = -1;
                const double t = now();
                if (g.pictures++)
                {
                    g.longest = std::max(g.longest, t - g.last);
                    g.late += t - g.last > 0.0375 ? 1 : 0;
                }
                else
                {
                    g.first = t;
                }
                g.last = t;
            }
            else if (FAILED(hr))
            {
                g.failed = true;
                g.pending = -1;
                no("the card lost the film", hr);
            }
            else if (now() > until)
            {
                return;
            }
            else
            {
                SwitchToThread();
            }
        }
    }

    void takePicture()
    {
        settle(0);
        LONGLONG time = 0;
        if (g.pending >= 0 || g.engine->OnVideoStreamTick(&time) != S_OK || (!g.slots[0].texture && !makeSlots()))
        {
            return;
        }
        Slot& s = g.slots[g.next];
        const RECT all = {0, 0, static_cast<LONG>(g.width), static_cast<LONG>(g.height)};
        const MFARGB border = {0, 0, 0, 255};
        const HRESULT hr = g.engine->TransferVideoFrame(s.mirror.Get(), nullptr, &all, &border);
        if (FAILED(hr))
        {
            g.failed = true;
            no("a picture didn't come over", hr);
            return;
        }
        g.context->End(s.written.Get());
        g.context->Flush();
        g.pending = g.next;
        g.next = (g.next + 1) % kSlots;
        settle(0.006);
    }

    // Whether so many megabytes of addresses are free as a film takes, and some more for all the rest: without them it stutters, fails, or takes the last
    // that the game needs. Measured with 3840x2160 (tools/esplora --pellicola --mangia): 250 where the card has memory of its own, 640 where its pictures
    // lie in the computer's, 880 there if all goes well.
    bool roomFor()
    {
        MEMORYSTATUSEX m = {sizeof(m)};
        const size_t needs = Rhi::unifiedMemory() ? 760 : 380;
        const size_t free = GlobalMemoryStatusEx(&m) ? static_cast<size_t>(m.ullAvailVirtual >> 20) : needs;
        if (free < needs)
        {
            LOG("Film: {} MB of addresses are free and it needs {}: the game's own instead", free, needs);
        }
        return free >= needs;
    }

    // Beside the game; elsewhere for the benches.
    std::wstring folder()
    {
        wchar_t exe[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"ANCARIA_FILMATI", exe, MAX_PATH - 1))
        {
            return std::wstring(exe) + L"\\";
        }
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring path = exe;
        return path.substr(0, path.find_last_of(L"\\/")) + L"\\ancaria\\film\\";
    }
}

std::wstring Film::remade(const std::string& path)
{
    const size_t from = path.find_last_of("\\/") + 1;       // npos + 1: the whole of it
    const std::string name = path.substr(from, path.find_last_of('.') - from);
    wchar_t wide[MAX_PATH] = {};
    MultiByteToWideChar(CP_ACP, 0, name.c_str(), -1, wide, MAX_PATH);
    const std::wstring file = folder() + wide + L".mp4";
    return !name.empty() && GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES ? file : std::wstring();
}

bool Film::any()
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW((folder() + L"*.mp4").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    FindClose(search);
    return true;
}

bool Film::open(const std::wstring& file)
{
    close();
    if (!roomFor())
    {
        return false;
    }
    const HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr))
    {
        return no("Media Foundation doesn't start", hr);
    }
    g.started = true;
    if (!makeDevice() || !start(file))
    {
        close();
        return false;
    }
    return true;
}

bool Film::draw(IDirect3DDevice7* device)
{
    if (!g.engine || g.failed || g.events->error.load() != S_OK)
    {
        return false;
    }
    takePicture();
    return g.newest >= 0 && DDrawRhi::show(device, g.slots[g.newest].texture, g.aspect);
}

bool Film::finished()
{
    return !g.engine || g.failed || g.events->error.load() != S_OK || g.events->ended.load();
}

bool Film::broken()
{
    return g.failed || (g.events && g.events->error.load() != S_OK);
}

int Film::pictures()
{
    return g.pictures;
}

double Film::position()
{
    return g.engine ? g.engine->GetCurrentTime() : 0.0;
}

void Film::close()
{
    if (g.engine)
    {
        if (const HRESULT error = g.events->error.load(); error != S_OK)
        {
            no("playback error", error);
        }
        PROPVARIANT dropped = {};
        ComPtr<IMFMediaEngineEx> more;
        if (SUCCEEDED(g.engine.As(&more)))
        {
            more->GetStatistics(MF_MEDIA_ENGINE_STATISTIC_FRAMES_DROPPED, &dropped);
        }
        LOG("Film: {}x{}, {} pictures in {:.1f} s, {} dropped, {} late (the longest wait {:.0f} ms)", g.width, g.height, g.pictures, g.last - g.first,
            dropped.vt == VT_UI4 ? dropped.ulVal : 0ul, g.late, g.longest * 1000.0);
        g.engine->Shutdown();
    }
    const bool started = g.started;
    if (g.context)
    {
        g.context->ClearState();
        g.context->Flush();
    }
    {
        std::scoped_lock lock(DDrawRhi::Context::lock());
        for (Slot& s : g.slots)
        {
            if (s.texture)
            {
                DDrawRhi::Context::forget(s.texture);
            }
            s = {};
        }
    }
    g = {};
    if (started)
    {
        MFShutdown();
    }
}
