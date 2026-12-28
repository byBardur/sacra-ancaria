#include "rhi/backend.h"
#include "background.h"
#include "rhi/nvidia.h"

#include "log.h"

#include <directx/d3d12.h>
#include <dxgi1_6.h>
#include <dxgidebug.h>
#include <nvrhi/d3d12.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Direct3D 12 for Rhi: a DXGI factory and adapter, the device and its direct queue, and a flip-model swap chain on the
// game window with a frame-latency waitable object. d3d12.dll and dxgi.dll are delay-loaded (ddraw.dll must load where
// they are missing), so they are loaded by hand first: a delay-load failure would be an exception.
namespace Rhi::Detail
{
    namespace
    {
        template <class T>
        struct Com
        {
            T* p = nullptr;
            Com() = default;
            Com(const Com&) = delete;
            Com& operator=(const Com&) = delete;
            ~Com() { reset(); }
            void reset()
            {
                if (p)
                {
                    p->Release();
                    p = nullptr;
                }
            }
            T** put()
            {
                reset();
                return &p;
            }
            T* operator->() const { return p; }
            explicit operator bool() const { return p != nullptr; }
        };

        std::string narrow(const wchar_t* text)
        {
            std::string out;
            for (; *text; ++text)
            {
                out += *text < 0x80 ? static_cast<char>(*text) : '?';
            }
            return out;
        }

        constexpr UINT kImages = 3;

        // The driver's version as Windows counts it, and as NVIDIA does (32.0.15.9186 is 591.86).
        std::string driverName(uint32_t vendor, uint64_t version)
        {
            const auto part = [&](int i) { return static_cast<uint32_t>(version >> (48 - 16 * i) & 0xFFFF); };
            const uint32_t own = part(2) % 10 * 10000 + part(3);
            return std::format("{}.{}.{}.{}", part(0), part(1), part(2), part(3)) + (vendor == 0x10DE ? std::format(" ({}.{:02})", own / 100, own % 100) : "");
        }

        const char* removedName(HRESULT reason)
        {
            switch (reason)
            {
            case DXGI_ERROR_DEVICE_HUNG: return "hung: a piece of work never came to an end";
            case DXGI_ERROR_DEVICE_REMOVED: return "removed: its driver crashed or was replaced";
            case DXGI_ERROR_DEVICE_RESET: return "reset by another program's work";
            case DXGI_ERROR_DRIVER_INTERNAL_ERROR: return "an error in the driver";
            case DXGI_ERROR_INVALID_CALL: return "an invalid call";
            default: return "?";
            }
        }

        std::string operationName(D3D12_AUTO_BREADCRUMB_OP op)
        {
            static constexpr const char* kNames[] = {"marker", "begin", "end", "draw", "draw indexed", "indirect", "dispatch", "copy buffer", "copy texture",
                "copy resource", "copy tiles", "resolve", "clear target", "clear unordered", "clear depth", "barrier", "bundle", "present",
                "resolve queries", "begin submission", "end submission"};
            const auto i = static_cast<size_t>(op);
            return i < std::size(kNames) ? kNames[i] : i == 45 ? "barrier" : i == 46 ? "start of the list" : "operation " + std::to_string(i);
        }

        // What Windows says of the monitor under the window. Asked on a thread of its own: DXGI and the display configuration take their time.
        // Never destroyed: the thread may outlive the game's last frame.
        struct MonitorLook
        {
            std::mutex lock;
            Com<IDXGIFactory1> factory;     // no longer current: the monitors changed, or HDR was switched
            Hdr found;
            bool known = false, busy = false;
        };

        // Nits of plain white on that monitor: Windows' brightness slider for ordinary programs in HDR.
        float whiteOn(const wchar_t* gdiName)
        {
            UINT32 pathCount = 0, modeCount = 0;
            if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            {
                return 0.0f;
            }
            std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
            if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
            {
                return 0.0f;
            }
            for (UINT32 i = 0; i < pathCount; ++i)
            {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
                source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id};
                DISPLAYCONFIG_SDR_WHITE_LEVEL level = {};
                level.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(level), paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
                if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS && std::wcscmp(source.viewGdiDeviceName, gdiName) == 0 &&
                    DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS)
                {
                    return static_cast<float>(level.SDRWhiteLevel) * 80.0f / 1000.0f;
                }
            }
            return 0.0f;
        }

        void lookAt(MonitorLook& look, HMONITOR monitor)
        {
            Com<IDXGIFactory1> factory;
            Hdr found;
            CreateDXGIFactory1(IID_PPV_ARGS(factory.put()));
            for (UINT a = 0; factory; ++a)
            {
                Com<IDXGIAdapter1> adapter;
                if (FAILED(factory->EnumAdapters1(a, adapter.put())))
                {
                    break;
                }
                for (UINT o = 0;; ++o)
                {
                    Com<IDXGIOutput> output;
                    if (FAILED(adapter->EnumOutputs(o, output.put())))
                    {
                        break;
                    }
                    Com<IDXGIOutput6> newer;
                    DXGI_OUTPUT_DESC1 desc = {};
                    if (SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(newer.put()))) && SUCCEEDED(newer->GetDesc1(&desc)) && desc.Monitor == monitor)
                    {
                        found.on = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                        found.peak = desc.MaxLuminance >= 200.0f ? desc.MaxLuminance : found.peak;
                        const float white = found.on ? whiteOn(desc.DeviceName) : 0.0f;
                        found.white = white > 0.0f ? white : found.white;
                    }
                }
            }
            std::scoped_lock lock(look.lock);
            std::swap(look.factory.p, factory.p);
            look.found = found;
            look.known = true;
            look.busy = false;
        }

        class D3D12Backend final : public Backend
        {
        public:
            ~D3D12Backend() override
            {
                if (m_queue && m_d3d)
                {
                    flushQueue();
                }
                releaseImages();
                m_device = nullptr;
                if (m_waitable)
                {
                    CloseHandle(m_waitable);
                    if (m_timer)
                    {
                        CloseHandle(m_timer);
                    }
                }
            }

            // NVRHI's messages; when it says the device is gone, why, at once: the next call into the device can be the last.
            struct Messages final : nvrhi::IMessageCallback
            {
                explicit Messages(D3D12Backend& owner) : owner(owner) {}
                void message(nvrhi::MessageSeverity severity, const char* text) override
                {
                    next->message(severity, text);
                    if (text && std::strstr(text, "Device Removed") && !told)
                    {
                        told = true;
                        owner.logDebugMessages();
                        owner.logRemoved();
                    }
                }
                D3D12Backend& owner;
                nvrhi::IMessageCallback* next = nullptr;
                bool told = false;
            } m_messages{*this};

            bool createDevice(const Settings& settings, nvrhi::IMessageCallback* messages) override
            {
                if (!LoadLibraryW(L"d3d12.dll") || !LoadLibraryW(L"dxgi.dll"))
                {
                    LOG("RHI: Direct3D 12: d3d12.dll or dxgi.dll missing (needs Windows 10 or later)");
                    return false;
                }
                m_vsync = settings.vsync ? 1 : 0;
                m_dred = settings.dred;
                if (settings.dred)
                {
                    Com<ID3D12DeviceRemovedExtendedDataSettings1> dred;
                    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(dred.put()))))
                    {
                        dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                        dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                        dred->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
                        LOG("RHI: Direct3D 12: DRED on (breadcrumbs, page faults)");
                    }
                    else
                    {
                        LOG("RHI: Direct3D 12: DRED not available");
                    }
                }
                UINT factoryFlags = 0;
                if (settings.validation)
                {
                    Com<ID3D12Debug> debug;
                    if (ownRuntime(debug) || SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.put()))))
                    {
                        debug->EnableDebugLayer();
                        // 2: every descriptor and every state is looked at while the card draws, many times slower.
                        if (Com<ID3D12Debug1> more; settings.validation > 1 && SUCCEEDED(debug->QueryInterface(IID_PPV_ARGS(more.put()))))
                        {
                            more->SetEnableGPUBasedValidation(TRUE);
                            more->SetEnableSynchronizedCommandQueueValidation(TRUE);
                        }
                        LOG("RHI: Direct3D 12: debug layer on{}{}", m_runtime ? ", of the runtime in ANCARIA_D3D12" : "", settings.validation > 1 ? ", on the card as well" : "");
                        if (!m_runtime)
                        {
                            factoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
                        }
                    }
                    else
                    {
                        LOG("RHI: Direct3D 12: debug layer not installed (Graphics Tools optional feature)");
                    }
                }
                HRESULT hr = CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(m_factory.put()));
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: CreateDXGIFactory2 failed ({:08x})", static_cast<uint32_t>(hr));
                    return false;
                }
                if (!pickAdapter())
                {
                    return false;
                }

                D3D12_COMMAND_QUEUE_DESC queueDesc = {};
                queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
                hr = m_d3d->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(m_queue.put()));
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: CreateCommandQueue failed ({:08x})", static_cast<uint32_t>(hr));
                    return false;
                }

                D3D12_FEATURE_DATA_ARCHITECTURE architecture = {};
                if (SUCCEEDED(m_d3d->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &architecture, sizeof(architecture))))
                {
                    m_unified = architecture.UMA != FALSE;
                    LOG("RHI: Direct3D 12: memory is {}", architecture.UMA ? (architecture.CacheCoherentUMA ? "unified, cache coherent" : "unified")
                        : "split between the CPU and the GPU");
                }

                // Tier 1 hardware has 128 textures a stage; from tier 2 a table spans the heap and may be partly filled.
                D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
                if (SUCCEEDED(m_d3d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))))
                {
                    m_bindless = options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2 ? 1000000u : 0u;
                }
                LOG("RHI: Direct3D 12: resource binding tier {}", static_cast<int>(options.ResourceBindingTier));

                if (settings.falls > settings.careful)      // as Intel's older drivers do over a right one
                {
                    D3D12_COMMAND_SIGNATURE_DESC wrong = {};
                    wrong.ByteStride = 16;
                    wrong.NumArgumentDescs = 1;
                    wrong.pArgumentDescs = reinterpret_cast<const D3D12_INDIRECT_ARGUMENT_DESC*>(16);
                    Com<ID3D12CommandSignature> none;
                    m_d3d->CreateCommandSignature(&wrong, nullptr, IID_PPV_ARGS(none.put()));
                }

                m_latency = static_cast<UINT>(settings.maxFrameLatency < 1 ? 1 : settings.maxFrameLatency);
                if (settings.pipelineCache)
                {
                    createLibrary();
                }
                nvrhi::d3d12::DeviceDesc deviceDesc;
                m_messages.next = messages;
                deviceDesc.errorCB = &m_messages;
                deviceDesc.pDevice = m_d3d.p;
                deviceDesc.pipelineLibrary = m_library.p;
                deviceDesc.pipelineLibraryLock = &m_libraryLock;
                deviceDesc.pAdapter = m_adapter.p;
                deviceDesc.placedResources = settings.placedResources;
                deviceDesc.enableEnhancedBarriers = deviceDesc.queuedResidency = !settings.careful;
                if (settings.careful)
                {
                    LOG("RHI: Direct3D 12: carefully, step {} ([DDraw] Careful): plain barriers, no memory shared or waited for by the card, targets painted "
                        "instead of cleared, one piece of work at a time{}", settings.careful, settings.careful > 1 ? ", 60 frames a second at most and no long rests" : "");
                }
                if (!m_unified && (settings.uploadsOnCard > 0 || (settings.uploadsOnCard < 0 && settings.careful)))
                {
                    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options16 = {};
                    deviceDesc.uploadsInVideoMemory = SUCCEEDED(m_d3d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options16, sizeof(options16))) &&
                        options16.GPUUploadHeapSupported;
                    LOG("RHI: Direct3D 12: {}", deviceDesc.uploadsInVideoMemory ? "what is written for the card goes straight into its own memory"
                        : "the card reads what is written for it from the PC's memory (no Resizable BAR here)");
                }
                deviceDesc.pGraphicsCommandQueue = m_queue.p;
                // Room enough from the start: a heap that has to grow does it while the render thread records (NVRHI's 1024 samplers
                // and 1024 targets were full after a few minutes). 2048 samplers are all Direct3D 12 allows.
                deviceDesc.samplerHeapSize = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
                deviceDesc.renderTargetViewHeapSize = 8192;
                deviceDesc.shaderResourceViewHeapSize = 32768;
                if (settings.validation)
                {
                    m_d3d->QueryInterface(IID_PPV_ARGS(m_infoQueue.put()));
                }
                m_device = nvrhi::d3d12::createDevice(deviceDesc);
                if (!m_device)
                {
                    LOG("RHI: Direct3D 12: NVRHI device creation failed");
                    return false;
                }
                if (settings.dred)
                {
                    createNotes();
                }
                if (m_identity.vendor == 0x10DE)
                {
                    if (settings.careful)
                    {
                        Nvidia::stayAwake(m_d3d.p);
                    }
                    if (settings.dred)
                    {
                        Nvidia::watchPower();
                    }
                }
                return true;
            }

            bool attachWindow(HWND window, uint32_t width, uint32_t height) override
            {
                Com<IDXGIFactory5> factory5;
                BOOL tearing = FALSE;
                if (SUCCEEDED(m_factory->QueryInterface(IID_PPV_ARGS(factory5.put()))))
                {
                    factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing));
                }
                m_tearing = tearing != FALSE;

                DXGI_SWAP_CHAIN_DESC1 desc = {};
                desc.Width = width;
                desc.Height = height;
                desc.Format = m_format;
                desc.SampleDesc.Count = 1;
                desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                desc.BufferCount = kImages;
                desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
                m_swapFlags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT | (m_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);
                desc.Flags = m_swapFlags;
                Com<IDXGISwapChain1> swap1;
                HRESULT hr = m_factory->CreateSwapChainForHwnd(m_queue.p, window, &desc, nullptr, nullptr, swap1.put());
                if (FAILED(hr) || FAILED(swap1->QueryInterface(IID_PPV_ARGS(m_swap.put()))))
                {
                    LOG("RHI: Direct3D 12: CreateSwapChainForHwnd failed ({:08x})", static_cast<uint32_t>(hr));
                    return false;
                }
                // The game handles Alt+Enter and its window itself.
                m_factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
                m_swap->SetMaximumFrameLatency(m_latency);
                m_waitable = m_swap->GetFrameLatencyWaitableObject();
                return wrapImages(width, height);
            }

            nvrhi::IDevice* device() override { return m_device; }
            const std::string& adapterName() const override { return m_adapterName; }
            uint64_t videoMemory() const override { return m_videoMemory; }
            bool memoryNow(uint64_t& used, uint64_t& budget) const override
            {
                Com<IDXGIAdapter3> adapter;
                DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
                if (!m_adapter || FAILED(m_adapter->QueryInterface(IID_PPV_ARGS(adapter.put()))) ||
                    FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
                {
                    return false;
                }
                used = info.CurrentUsage;
                budget = info.Budget;
                return true;
            }
            bool lost() const override { return m_lost; }
            bool adapter(LUID& luid) const override
            {
                auto* device = m_device ? static_cast<ID3D12Device*>(m_device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device).pointer) : nullptr;
                luid = device ? device->GetAdapterLuid() : LUID{};
                return device != nullptr;
            }
            bool unifiedMemory() const override { return m_unified; }
            uint32_t bindlessTextureLimit() const override { return m_bindless; }
            uint32_t imageCount() const override { return kImages; }
            nvrhi::ITexture* image(uint32_t index) override { return index < kImages ? m_images[index].Get() : nullptr; }
            nvrhi::Format format() const override
            {
                return m_format == DXGI_FORMAT_R10G10B10A2_UNORM ? nvrhi::Format::R10G10B10A2_UNORM : nvrhi::Format::RGBA8_UNORM;
            }

            // Asked again when the window is on another monitor, comes to the front (Windows' slider is somewhere else), or DXGI says that
            // something about the monitors is no longer as it was.
            bool monitorHdr(HWND window, Hdr& state) override
            {
                // Tests: ANCARIA_HDR = white,peak, whatever the monitor is.
                static const Hdr s_forced = [] {
                    char text[64] = {};
                    Hdr hdr;
                    if (GetEnvironmentVariableA("ANCARIA_HDR", text, sizeof(text)))
                    {
                        char* rest = nullptr;
                        hdr.white = std::strtof(text, &rest);
                        hdr.peak = *rest ? std::strtof(rest + 1, nullptr) : hdr.peak;
                        hdr.on = hdr.white > 0.0f;
                    }
                    return hdr;
                }();
                if (s_forced.on)
                {
                    state = s_forced;
                    return true;
                }
                static MonitorLook& s_look = *new MonitorLook();
                std::scoped_lock lock(s_look.lock);
                if (const ULONGLONG now = GetTickCount64(); now >= m_nextLook && !s_look.busy)
                {
                    m_nextLook = now + 500;
                    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
                    const bool front = GetForegroundWindow() == window;
                    if (monitor != m_lookedAt || (front && !m_wasFront) || !s_look.factory || !s_look.factory->IsCurrent())
                    {
                        s_look.busy = true;
                        if (!background(&lookAt, std::ref(s_look), monitor))
                        {
                            s_look.busy = false;
                        }
                    }
                    m_lookedAt = monitor;
                    m_wasFront = front;
                }
                state = s_look.found;
                return s_look.known;
            }

            bool setHdr(bool on, uint32_t width, uint32_t height) override
            {
                flushQueue();
                releaseImages();
                m_format = on ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
                HRESULT hr = m_swap->ResizeBuffers(kImages, width, height, m_format, m_swapFlags);
                hr = SUCCEEDED(hr) ? m_swap->SetColorSpace1(on ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709) : hr;
                logDebugMessages();
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: the swap chain for HDR {} failed ({:08x})", on ? "on" : "off", static_cast<uint32_t>(hr));
                    if (on)
                    {
                        setHdr(false, width, height);
                        return false;
                    }
                }
                return wrapImages(width, height) && SUCCEEDED(hr);
            }

            bool acquire(uint32_t& index) override
            {
                if (!m_swap)
                {
                    return false;
                }
                if (m_waitable)
                {
                    LARGE_INTEGER from, to, second;
                    QueryPerformanceCounter(&from);
                    QueryPerformanceFrequency(&second);
                    const bool holding = m_vsync && m_hold > m_vsync && m_hz > 1 && m_presented && signal();    // the card draws the frame's pictures now
                    if (WaitForSingleObjectEx(m_waitable, 1000, TRUE) == WAIT_TIMEOUT && m_late < 5)
                    {
                        ++m_late;    // the last line before a card that stops: Windows gives up on it a second later
                        LOG("RHI: Direct3D 12: the card has not taken a picture for a second");
                    }
                    const bool ready = !holding || holdOn(static_cast<double>(from.QuadPart), static_cast<double>(second.QuadPart));
                    QueryPerformanceCounter(&to);
                    // A wait while the card still draws is no time to spare.
                    m_waited = ready ? static_cast<float>(static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(second.QuadPart)) : 0.0f;
                }
                index = m_swap->GetCurrentBackBufferIndex();
                return true;
            }

            bool setVsync(int refreshes) override
            {
                m_vsync = std::clamp(refreshes, 0, 4);
                return true;
            }

            void hold(int refreshes, int hz) override
            {
                m_hz = hz;
                m_hold = refreshes;
            }

            bool variable() const override { return m_follows; }

            double waited() const override { return m_waited; }

            bool shownFor(uint32_t (&frames)[8]) override
            {
                for (int i = 0; i < 8; ++i)
                {
                    frames[i] = m_shownFor[i].exchange(0);
                }
                return true;
            }

            bool present() override
            {
                logDebugMessages();
                const int refreshes = m_vsync;
                const UINT flags = !refreshes && m_tearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
                LARGE_INTEGER at;
                QueryPerformanceCounter(&at);
                m_presented = at.QuadPart;
                const HRESULT hr = m_swap->Present(static_cast<UINT>(refreshes), flags);
                DXGI_FRAME_STATISTICS now = {};
                if (refreshes && SUCCEEDED(hr) && SUCCEEDED(m_swap->GetFrameStatistics(&now)))
                {
                    if (now.PresentCount == m_shown.PresentCount + 1)
                    {
                        ++m_shownFor[std::min<UINT>(now.PresentRefreshCount - m_shown.PresentRefreshCount, 7u)];
                    }
                    measure(now);
                    m_shown = now;
                }
                if (FAILED(hr) && !m_presentFailed)
                {
                    m_presentFailed = true;
                    LOG("RHI: Direct3D 12: Present failed ({:08x}){}", static_cast<uint32_t>(hr),
                        hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ? ": the GPU device was removed" : "");
                    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
                    {
                        logRemoved();
                    }
                }
                return SUCCEEDED(hr);
            }

            void settle() override { flushQueue(); }

            void note(nvrhi::ICommandList* list, const char* what) override
            {
                auto* native = m_notes ? static_cast<ID3D12GraphicsCommandList*>(list->getNativeObject(nvrhi::ObjectTypes::D3D12_GraphicsCommandList).pointer) : nullptr;
                Com<ID3D12GraphicsCommandList2> list2;
                if (!native || FAILED(native->QueryInterface(IID_PPV_ARGS(list2.put()))))
                {
                    return;
                }
                if (what)
                {
                    Noted& n = m_noted[++m_noteNumber % std::size(m_noted)];
                    n.number = m_noteNumber;
                    strncpy_s(n.what, what, _TRUNCATE);
                }
                const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER number = {m_noteBuffer->GetGPUVirtualAddress() + (what ? 0 : 4), m_noteNumber};
                const D3D12_WRITEBUFFERIMMEDIATE_MODE mode = what ? D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN : D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
                list2->WriteBufferImmediate(1, &number, &mode);
            }

            bool resize(uint32_t width, uint32_t height) override
            {
                // NVRHI's waitForIdle waits for its own command lists, not for the presents queued after them, which
                // still reference the images.
                flushQueue();
                releaseImages();
                const HRESULT hr = m_swap->ResizeBuffers(kImages, width, height, m_format, m_swapFlags);
                logDebugMessages();
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: ResizeBuffers failed ({:08x})", static_cast<uint32_t>(hr));
                    return false;
                }
                return wrapImages(width, height);
            }

        private:
            // Whether the monitor goes along with the frames: one that keeps its own time shows them whole refreshes apart, one that waits for
            // them any time apart. The refreshes counted for a frame are no help: with a frame around the window Windows leaves some out.
            void measure(const DXGI_FRAME_STATISTICS& now)
            {
                if (m_hz <= 1 || now.PresentCount != m_shown.PresentCount + 1)
                {
                    return;
                }
                LARGE_INTEGER second;
                QueryPerformanceFrequency(&second);
                const double took = static_cast<double>(now.SyncQPCTime.QuadPart - m_shown.SyncQPCTime.QuadPart) * m_hz / static_cast<double>(second.QuadPart);
                const double off = std::abs(took - std::round(took));
                if (took > 0.5 && took < 6.0 && (off > 0.09 || off < 0.045))
                {
                    m_variable = m_variable + ((off > 0.09 ? 1.0f : 0.0f) - m_variable) * 0.08f;
                    m_follows = m_variable > (m_follows ? 0.2f : 0.6f);
                }
            }

            // The frame before stays for m_hold refreshes though presenting waits for fewer (m_vsync): this one is presented in the middle of
            // its last one. Another sync interval in the middle of the game costs 30 to 60 ms each time, the driver leaves one way of showing
            // the pictures and enters another; a wait by the clock costs nothing. `begun`: when the card got this frame. Returns whether
            // it had it ready in time for a refresh less.
            bool holdOn(double begun, double second)
            {
                const int hold = m_hold;
                const double refresh = second / m_hz;
                double shown = static_cast<double>(m_presented) + 0.5 * refresh;
                DXGI_FRAME_STATISTICS last = {};
                UINT count = 0;
                if (SUCCEEDED(m_swap->GetLastPresentCount(&count)) && SUCCEEDED(m_swap->GetFrameStatistics(&last)) && last.PresentCount == count &&
                    last.SyncQPCTime.QuadPart > m_presented)
                {
                    shown = static_cast<double>(last.SyncQPCTime.QuadPart);
                }
                const double until = shown + (hold - 0.5) * refresh, due = begun + 0.85 * (hold - 1) * refresh;
                bool ready = false;
                if (due < until)
                {
                    waitUntil(due, refresh, second);
                    ready = m_fence->GetCompletedValue() >= m_fenceValue;
                }
                waitUntil(until, refresh, second);
                return ready;
            }

            void waitUntil(double when, double refresh, double second)
            {
                LARGE_INTEGER now;
                QueryPerformanceCounter(&now);
                const double wait = when - static_cast<double>(now.QuadPart);
                if (wait <= 0.0 || wait > 5.0 * refresh)
                {
                    return;
                }
                if (!m_timer)
                {
                    m_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
                }
                LARGE_INTEGER relative;
                relative.QuadPart = -static_cast<LONGLONG>(wait * 10000000.0 / second);
                if (m_timer && SetWaitableTimer(m_timer, &relative, 0, nullptr, nullptr, FALSE))
                {
                    WaitForSingleObject(m_timer, 100);
                }
            }

            // m_fence reaches m_fenceValue once the card is through with what it was given up to now.
            bool signal()
            {
                if (!m_fence)
                {
                    m_d3d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(m_fence.put()));
                }
                return m_fence && SUCCEEDED(m_queue->Signal(m_fence.p, ++m_fenceValue));
            }

            void flushQueue()
            {
                if (signal() && m_fence->GetCompletedValue() < m_fenceValue)
                {
                    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                    if (event && SUCCEEDED(m_fence->SetEventOnCompletion(m_fenceValue, event)))
                    {
                        WaitForSingleObject(event, 5000);
                    }
                    if (event)
                    {
                        CloseHandle(event);
                    }
                }
            }

            // With the debug layer: its messages (warnings and errors) into the log, at most a few hundred.
            void logDebugMessages()
            {
                if (!m_infoQueue)
                {
                    return;
                }
                const UINT64 count = m_infoQueue->GetNumStoredMessages();
                for (UINT64 i = 0; i < count && m_debugLogged < 300; ++i)
                {
                    SIZE_T size = 0;
                    m_infoQueue->GetMessage(i, nullptr, &size);
                    std::string buffer(size, char(0));
                    auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
                    // Clears of targets created without (or with another) clear value are only slower: not worth a line.
                    if (SUCCEEDED(m_infoQueue->GetMessage(i, msg, &size)) && msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING &&
                        msg->ID != D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE &&
                        msg->ID != D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE)
                    {
                        ++m_debugLogged;
                        LOG("RHI: Direct3D 12 debug layer: {}", std::string_view(msg->pDescription, msg->DescriptionByteLength ? msg->DescriptionByteLength - 1 : 0));
                    }
                }
                m_infoQueue->ClearStoredMessages();
            }

            // The pipeline library, from the saved data if it is this driver's (the runtime refuses it otherwise:
            // D3D12_ERROR_DRIVER_VERSION_MISMATCH, D3D12_ERROR_ADAPTER_NOT_FOUND, E_INVALIDARG), else empty.
            void createLibrary()
            {
                Com<ID3D12Device1> device1;
                if (FAILED(m_d3d->QueryInterface(IID_PPV_ARGS(device1.put()))))
                {
                    return;
                }
                m_libraryData = PipelineCache::load(m_identity);
                if (!m_libraryData.empty())
                {
                    const HRESULT hr = device1->CreatePipelineLibrary(m_libraryData.data(), m_libraryData.size(), IID_PPV_ARGS(m_library.put()));
                    if (SUCCEEDED(hr))
                    {
                        return;
                    }
                    LOG("RHI: Direct3D 12: the saved pipeline library was refused ({:08x}), starting an empty one", static_cast<uint32_t>(hr));
                    m_libraryData.clear();
                }
                const HRESULT hr = device1->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(m_library.put()));
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: no pipeline library ({:08x}): pipelines are not kept between runs", static_cast<uint32_t>(hr));
                }
            }

        public:
            bool pipelineCache(PipelineCache::Identity& id, std::vector<uint8_t>* out, size_t& size) override
            {
                if (!m_library)
                {
                    return false;
                }
                id = m_identity;
                AcquireSRWLockExclusive(&m_libraryLock);
                size = m_library->GetSerializedSize();
                bool ok = true;
                if (out)
                {
                    out->resize(size);
                    ok = SUCCEEDED(m_library->Serialize(out->data(), size));
                }
                ReleaseSRWLockExclusive(&m_libraryLock);
                return ok;
            }

        private:
            static std::string narrow(const wchar_t* w)
            {
                std::string out;
                for (; w && *w; ++w)
                {
                    out += *w < 128 ? static_cast<char>(*w) : '?';
                }
                return out;
            }

            // Why the device went, and with DRED (Debug.RhiDred) what the GPU was doing and where it faulted.
            void logRemoved()
            {
                if (m_lost)
                {
                    return;
                }
                const HRESULT reason = m_d3d->GetDeviceRemovedReason();
                uint64_t used = 0, budget = 0;
                memoryNow(used, budget);
                LOG("RHI: Direct3D 12: removed reason {:08x} ({}); driver {}, {} of {} MB of video memory taken", static_cast<uint32_t>(reason),
                    removedName(reason), driverName(m_identity.vendor, m_identity.driver), used >> 20, budget >> 20);
                logDoings();
                m_lost = true;
            }

            // Memory of this process, which stays when the device goes, that the card writes two numbers to: the last thing it began and the last
            // it ended (note). DRED's own record only has the last one it is through with.
            void createNotes()
            {
                constexpr size_t kBytes = 64 * 1024;
                Com<ID3D12Device3> device3;
                void* memory = VirtualAlloc(nullptr, kBytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
                D3D12_RESOURCE_DESC desc = {};
                desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                desc.Width = kBytes;
                desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
                desc.SampleDesc.Count = 1;
                desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER;
                if (memory && SUCCEEDED(m_d3d->QueryInterface(IID_PPV_ARGS(device3.put()))) &&
                    SUCCEEDED(device3->OpenExistingHeapFromAddress(memory, IID_PPV_ARGS(m_noteHeap.put()))) &&
                    SUCCEEDED(m_d3d->CreatePlacedResource(m_noteHeap.p, 0, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(m_noteBuffer.put()))))
                {
                    m_notes = static_cast<const volatile uint32_t*>(memory);
                    return;
                }
                LOG("RHI: Direct3D 12: the card cannot note what it begins and ends");
                m_noteHeap.reset();
                if (memory)
                {
                    VirtualFree(memory, 0, MEM_RELEASE);
                }
            }

            void logNotes()
            {
                if (!m_notes)
                {
                    return;
                }
                const auto name = [this](uint32_t number) {
                    const Noted& n = m_noted[number % std::size(m_noted)];
                    return n.number == number && number ? n.what : "?";
                };
                const uint32_t begun = m_notes[0], ended = m_notes[1];
                LOG("RHI: the last thing the card began: {} ({}); the last it ended: {} ({}); {} were asked of it", begun, name(begun), ended, name(ended), m_noteNumber);
                for (uint32_t i = ended + 1; i <= begun && i < ended + 9; ++i)
                {
                    LOG("RHI:   begun, not ended: {} ({})", i, name(i));
                }
            }

            void logDoings()
            {
                if (!m_dred)
                {
                    LOG("RHI: Direct3D 12: [Debug] RhiDred=1 logs what the GPU was doing");
                    return;
                }
                logNotes();
                Com<ID3D12DeviceRemovedExtendedData1> dred;
                if (FAILED(m_d3d->QueryInterface(IID_PPV_ARGS(dred.put()))))
                {
                    return;
                }
                D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 crumbs = {};
                if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput1(&crumbs)))
                {
                    int lists = 0;
                    const auto reached = [](const D3D12_AUTO_BREADCRUMB_NODE1* n) { return n->pLastBreadcrumbValue ? *n->pLastBreadcrumbValue : 0u; };
                    bool all = true;        // nothing was left to do: the lists it had finished, how they begin
                    for (const D3D12_AUTO_BREADCRUMB_NODE1* n = crumbs.pHeadAutoBreadcrumbNode; n; n = n->pNext)
                    {
                        all = all && reached(n) >= n->BreadcrumbCount;
                    }
                    for (const D3D12_AUTO_BREADCRUMB_NODE1* n = crumbs.pHeadAutoBreadcrumbNode; n && lists < (all ? 3 : 16); n = n->pNext)
                    {
                        const UINT done = reached(n);
                        if (all ? n->BreadcrumbCount < 100 : done >= n->BreadcrumbCount)
                        {
                            continue;
                        }
                        ++lists;
                        constexpr UINT kKept = 65536;       // the last operations of a list, round and round
                        const auto operation = [&](UINT i) { return n->pCommandHistory[i % kKept]; };
                        const auto context = [&](UINT i) -> std::string {
                            for (UINT c = 0; c < n->BreadcrumbContextsCount; ++c)
                            {
                                if (n->pBreadcrumbContexts[c].BreadcrumbIndex == i)
                                {
                                    return narrow(n->pBreadcrumbContexts[c].pContextString);
                                }
                            }
                            return {};
                        };
                        // The named stretch (Cmd::mark) the card was in.
                        std::vector<std::string> in;
                        for (UINT i = n->BreadcrumbCount > kKept ? n->BreadcrumbCount - kKept : 0; i <= done; ++i)
                        {
                            if (operation(i) == D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT)
                            {
                                in.push_back(context(i));
                            }
                            else if (operation(i) == D3D12_AUTO_BREADCRUMB_OP_ENDEVENT && !in.empty())
                            {
                                in.pop_back();
                            }
                        }
                        LOG("RHI: DRED: command list '{}' queue '{}': {} of {} operations done, in '{}'", narrow(n->pCommandListDebugNameW),
                            narrow(n->pCommandQueueDebugNameW), done, n->BreadcrumbCount, in.empty() ? "" : in.back());
                        // How the list begins, on one line: where in the frame the card was.
                        std::string begin;
                        for (UINT i = 0, many = 0; i < std::min(n->BreadcrumbCount, 80u) && n->BreadcrumbCount <= kKept; i += many)
                        {
                            for (many = 1; i + many < n->BreadcrumbCount && operation(i + many) == operation(i); ++many)
                            {
                            }
                            const std::string name = operation(i) == D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT ? context(i) : operationName(operation(i));
                            begin += std::format("{}{}{}", i ? ", " : "", name, many > 1 ? std::format(" x{}", many) : "");
                        }
                        LOG("RHI: DRED:   it begins: {}", begin);
                        const UINT from = done > 14 ? done - 14 : 0, to = std::min(n->BreadcrumbCount, done + 10);
                        for (UINT i = from; i < to; ++i)
                        {
                            LOG("RHI: DRED:   {} {} {} {}", i == done ? ">>" : "  ", i, operationName(operation(i)), context(i));
                        }
                    }
                }
                D3D12_DRED_PAGE_FAULT_OUTPUT1 fault = {};
                if (SUCCEEDED(dred->GetPageFaultAllocationOutput1(&fault)))
                {
                    LOG("RHI: DRED: page fault at GPU address {:x}", fault.PageFaultVA);
                    int count = 0;
                    for (const D3D12_DRED_ALLOCATION_NODE1* a = fault.pHeadExistingAllocationNode; a && count < 8; a = a->pNext, ++count)
                    {
                        LOG("RHI: DRED:   existing allocation '{}' type {}", narrow(a->ObjectNameW), static_cast<int>(a->AllocationType));
                    }
                    count = 0;
                    for (const D3D12_DRED_ALLOCATION_NODE1* a = fault.pHeadRecentFreedAllocationNode; a && count < 8; a = a->pNext, ++count)
                    {
                        LOG("RHI: DRED:   recently freed '{}' type {}", narrow(a->ObjectNameW), static_cast<int>(a->AllocationType));
                    }
                }
            }

            // Tests: ANCARIA_D3D12 = a folder with Microsoft's D3D12Core.dll and d3d12SDKLayers.dll (the package Microsoft.Direct3D.D3D12): the
            // debug layer without Windows' optional feature, and that runtime for this device alone.
            bool ownRuntime(Com<ID3D12Debug>& debug)
            {
                char folder[MAX_PATH] = {}, version[16] = {};
                if (!GetEnvironmentVariableA("ANCARIA_D3D12", folder, MAX_PATH))
                {
                    return false;
                }
                const UINT number = GetEnvironmentVariableA("ANCARIA_D3D12_VERSION", version, 16) ? static_cast<UINT>(std::atoi(version)) : 621u;
                Com<ID3D12SDKConfiguration1> configuration;
                const char* what = "Windows' part for it";
                HRESULT hr = D3D12GetInterface(CLSID_D3D12SDKConfiguration, IID_PPV_ARGS(configuration.put()));
                if (SUCCEEDED(hr))
                {
                    what = "it";
                    hr = configuration->CreateDeviceFactory(number, folder, IID_PPV_ARGS(m_runtime.put()));
                }
                if (SUCCEEDED(hr))
                {
                    what = "its debug layer";
                    hr = m_runtime->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(debug.put()));
                }
                if (FAILED(hr))
                {
                    LOG("RHI: Direct3D 12: the runtime {} in {}: {} could not be had ({:08x})", number, folder, what, static_cast<uint32_t>(hr));
                    m_runtime.reset();
                }
                return SUCCEEDED(hr);
            }

            bool pickAdapter()
            {
                Com<IDXGIFactory6> factory6;
                const bool byPreference = SUCCEEDED(m_factory->QueryInterface(IID_PPV_ARGS(factory6.put())));
                for (UINT i = 0;; ++i)
                {
                    Com<IDXGIAdapter1> adapter;
                    const HRESULT hr = byPreference
                        ? factory6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.put()))
                        : m_factory->EnumAdapters1(i, adapter.put());
                    if (hr == DXGI_ERROR_NOT_FOUND)
                    {
                        break;
                    }
                    if (FAILED(hr))
                    {
                        continue;
                    }
                    DXGI_ADAPTER_DESC1 desc = {};
                    adapter->GetDesc1(&desc);
                    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
                    {
                        continue;
                    }
                    // Tests: ANCARIA_ADAPTER = part of the name of the one to use.
                    wchar_t wanted[64] = {};
                    if (GetEnvironmentVariableW(L"ANCARIA_ADAPTER", wanted, 64) && !std::wcsstr(desc.Description, wanted))
                    {
                        continue;
                    }
                    if (SUCCEEDED(m_runtime ? m_runtime->CreateDevice(adapter.p, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(m_d3d.put()))
                        : D3D12CreateDevice(adapter.p, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(m_d3d.put()))))
                    {
                        adapter->QueryInterface(IID_PPV_ARGS(m_adapter.put()));
                        m_identity.api = static_cast<uint32_t>(Api::D3D12);
                        m_identity.vendor = desc.VendorId;
                        m_identity.device = desc.DeviceId;
                        m_identity.extra = desc.SubSysId;
                        LARGE_INTEGER umd = {};
                        if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd)))
                        {
                            m_identity.driver = static_cast<uint64_t>(umd.QuadPart);
                        }
                        m_adapterName = narrow(desc.Description);
                        // To a 32-bit program the description says three gigabytes at most, whatever the card has. What Windows lets it have
                        // of them is the whole figure.
                        uint64_t used = 0, budget = 0;
                        m_videoMemory = memoryNow(used, budget) && budget ? budget : desc.DedicatedVideoMemory;
                        LOG("RHI: Direct3D 12: adapter {} ({} MB video memory), driver {}", m_adapterName, m_videoMemory >> 20,
                            driverName(m_identity.vendor, m_identity.driver));
                        return true;
                    }
                }
                LOG("RHI: Direct3D 12: no adapter with feature level 11_0");
                return false;
            }

            bool wrapImages(uint32_t width, uint32_t height)
            {
                for (UINT i = 0; i < kImages; ++i)
                {
                    if (FAILED(m_swap->GetBuffer(i, IID_PPV_ARGS(m_buffers[i].put()))))
                    {
                        LOG("RHI: Direct3D 12: GetBuffer({}) failed", i);
                        return false;
                    }
                    nvrhi::TextureDesc desc;
                    desc.width = width;
                    desc.height = height;
                    desc.format = format();
                    desc.debugName = "swap chain image";
                    desc.isRenderTarget = true;
                    desc.initialState = nvrhi::ResourceStates::Present;
                    desc.keepInitialState = true;
                    m_images[i] = m_device->createHandleForNativeTexture(nvrhi::ObjectTypes::D3D12_Resource,
                        nvrhi::Object(m_buffers[i].p), desc);
                }
                return true;
            }

            void releaseImages()
            {
                for (UINT i = 0; i < kImages; ++i)
                {
                    m_images[i] = nullptr;
                    m_buffers[i].reset();
                }
            }

            Com<IDXGIFactory2> m_factory;
            Com<IDXGIAdapter> m_adapter;        // the device's: D3D12 Memory Allocator asks it for the memory budget
            Com<ID3D12DeviceFactory> m_runtime;     // ownRuntime
            Com<ID3D12Device> m_d3d;
            bool m_dred = false;
            // note(): what it noted, the newest numbers.
            struct Noted
            {
                uint32_t number = 0;
                char what[92] = {};
            };
            Noted m_noted[256];
            uint32_t m_noteNumber = 0;
            const volatile uint32_t* m_notes = nullptr;     // begun, ended; never freed: the card may still write
            Com<ID3D12Heap> m_noteHeap;
            Com<ID3D12Resource> m_noteBuffer;
            // Before m_device: NVRHI's device uses the library until it is gone.
            bool m_unified = false;
            uint32_t m_bindless = 0;      // bindlessTextureLimit()
            PipelineCache::Identity m_identity;
            std::vector<uint8_t> m_libraryData;     // the library reads it for as long as it lives
            Com<ID3D12PipelineLibrary> m_library;
            SRWLOCK m_libraryLock = SRWLOCK_INIT;
            Com<ID3D12CommandQueue> m_queue;
            Com<ID3D12InfoQueue> m_infoQueue;
            Com<ID3D12Fence> m_fence;
            UINT64 m_fenceValue = 0;
            int m_debugLogged = 0;
            Com<IDXGISwapChain3> m_swap;
            DXGI_FORMAT m_format = DXGI_FORMAT_R8G8B8A8_UNORM;
            HMONITOR m_lookedAt = nullptr;      // monitorHdr
            bool m_wasFront = false;
            ULONGLONG m_nextLook = 0;
            UINT m_latency = 1;
            Com<ID3D12Resource> m_buffers[kImages];
            nvrhi::TextureHandle m_images[kImages];
            nvrhi::DeviceHandle m_device;
            std::string m_adapterName;
            uint64_t m_videoMemory = 0;
            HANDLE m_waitable = nullptr;
            int m_late = 0;
            UINT m_swapFlags = 0;
            bool m_tearing = false;
            std::atomic<int> m_vsync{1};            // refreshes a frame stays for; 0: presenting doesn't wait
            std::atomic<int> m_hold{0}, m_hz{0};    // ... and by the clock (holdOn)
            std::atomic<bool> m_follows{false};     // the monitor goes along with the frames (measure)
            float m_variable = 0.0f;                // ... the part of the latest ones that came between two refreshes
            int64_t m_presented = 0;
            HANDLE m_timer = nullptr;
            std::atomic<float> m_waited{0.0f};
            std::atomic<uint32_t> m_shownFor[8] = {};
            DXGI_FRAME_STATISTICS m_shown = {};
            bool m_presentFailed = false;
            std::atomic<bool> m_lost{false};        // and the log says why
        };
    }

    std::unique_ptr<Backend> makeD3D12()
    {
        return std::make_unique<D3D12Backend>();
    }
}
