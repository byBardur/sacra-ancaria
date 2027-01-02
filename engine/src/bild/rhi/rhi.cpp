#include "rhi/rhi.h"
#include "rhi/backend.h"

#include "log.h"

#include <nvrhi/validation.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace Rhi
{
    namespace
    {
        // NVRHI's messages into SacredBild.log; repeated texts once (a broken state reports every frame).
        class MessageLog final : public nvrhi::IMessageCallback
        {
        public:
            void message(nvrhi::MessageSeverity severity, const char* text) override
            {
                std::scoped_lock lock(m_mutex);
                if (m_seen.size() < 512 && !m_seen.insert(text).second)
                {
                    return;
                }
                static constexpr const char* kNames[] = {"info", "warning", "error", "fatal"};
                LOG("RHI {}: {}", kNames[std::clamp(static_cast<int>(severity), 0, 3)], text);
            }

        private:
            std::mutex m_mutex;
            std::set<std::string> m_seen;
        };

        MessageLog g_messages;
        // Not destroyed when the process ends (only by shutdown()): static destructors of other files still release
        // textures and binding sets then, which need their device, and the driver cleans up behind a process anyway.
        std::unique_ptr<Detail::Backend>& g_backend = *new std::unique_ptr<Detail::Backend>();
        nvrhi::DeviceHandle g_device;           // the backend's, or NVRHI's validation layer over it
        Settings g_settings;
        uint32_t g_width = 0, g_height = 0;
        uint32_t g_image = 0;
        bool g_inFrame = false;
        uint64_t g_frames = 0;
        std::vector<nvrhi::FramebufferHandle> g_framebuffers;
        // One query per frame in flight, signalled after its last command list: beginFrame waits on the oldest.
        struct InFlight
        {
            uint64_t frame;
            nvrhi::EventQueryHandle query;
        };
        std::deque<InFlight> g_inFlight;
        uint64_t g_finished = 0;        // frames below this are known to be finished
        HWND g_window = nullptr;
        std::vector<nvrhi::EventQueryHandle> g_freeQueries;
        std::atomic<float> g_white{0.0f}, g_peak{0.0f};     // of the monitor in HDR; 0: it is not
        bool g_hdrRefused = false;

        uint32_t framesInFlight()
        {
            return static_cast<uint32_t>(std::clamp(g_settings.maxFrameLatency, 1, 3)) + 1;
        }

        void makeFramebuffers()
        {
            g_framebuffers.clear();
            for (uint32_t i = 0; i < g_backend->imageCount(); ++i)
            {
                g_framebuffers.push_back(g_device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(g_backend->image(i))));
            }
        }

        void waitIdle()
        {
            if (g_device)
            {
                g_device->waitForIdle();
                g_finished = std::max(g_finished, g_frames);
                for (InFlight& f : g_inFlight)
                {
                    g_freeQueries.push_back(std::move(f.query));
                }
                g_inFlight.clear();
                g_device->runGarbageCollection();
            }
        }
    }

    const char* apiName(Api api)
    {
        return api == Api::Vulkan ? "Vulkan" : "Direct3D 12";
    }

    bool initDevice(const Settings& settings)
    {
        shutdown();
        g_settings = settings;
        g_backend = settings.api == Api::Vulkan ? Detail::makeVulkan() : Detail::makeD3D12();
        if (!g_backend || !g_backend->createDevice(settings, &g_messages))
        {
            g_backend.reset();
            LOG("RHI: {} not available", apiName(settings.api));
            return false;
        }
        g_device = g_backend->device();
        if (settings.validation)
        {
            g_device = nvrhi::validation::createValidationLayer(g_device);
        }
        LOG("RHI: {} on {}, vsync {}, frame latency {}{}", apiName(settings.api), g_backend->adapterName(),
            settings.vsync ? "on" : "off", settings.maxFrameLatency, settings.validation ? ", validation" : "");
        LOG("RHI: unified memory {}, direct uploads {}", g_backend->unifiedMemory() ? "yes" : "no", directUpload() ? "on" : "off");
        return true;
    }

    bool attachWindow(HWND window, uint32_t width, uint32_t height)
    {
        if (!g_backend || g_window)
        {
            return g_backend && g_window == window;
        }
        width = std::max(width, 1u);
        height = std::max(height, 1u);
        if (!g_backend->attachWindow(window, width, height))
        {
            LOG("RHI: no swap chain on the window");
            return false;
        }
        g_window = window;
        g_width = width;
        g_height = height;
        makeFramebuffers();
        LOG("RHI: swap chain {}x{} ({} images)", width, height, g_backend->imageCount());
        return true;
    }

    bool init(HWND window, uint32_t width, uint32_t height, const Settings& settings)
    {
        if (!initDevice(settings))
        {
            return false;
        }
        if (!attachWindow(window, width, height))
        {
            shutdown();
            return false;
        }
        return true;
    }

    HWND window()
    {
        return g_window;
    }

    void shutdown()
    {
        if (!g_backend)
        {
            return;
        }
        waitIdle();
        g_freeQueries.clear();
        g_framebuffers.clear();
        g_device = nullptr;
        g_backend.reset();
        g_inFrame = false;
        g_frames = 0;
        g_finished = 0;
        g_window = nullptr;
        g_width = g_height = 0;
        g_white = g_peak = 0.0f;
        g_hdrRefused = false;
    }

    bool ready()
    {
        return g_backend != nullptr;
    }

    Api api()
    {
        return g_settings.api;
    }

    nvrhi::IDevice* device()
    {
        return g_device;
    }

    bool bindlessTextures(uint32_t textures)
    {
        return g_backend && g_backend->bindlessTextureLimit() >= textures;
    }

    bool backendStats(uint64_t& a, uint64_t& b, uint64_t& c)
    {
        return g_backend && g_backend->stats(a, b, c);
    }

    bool directUpload()
    {
        return g_backend && (g_settings.directUpload >= 2 || (g_settings.directUpload == 1 && g_backend->unifiedMemory()));
    }

    uint64_t videoMemory()
    {
        return g_backend ? g_backend->videoMemory() : 0;
    }

    std::string memoryNow()
    {
        uint64_t used = 0, budget = 0;
        return g_backend && g_backend->memoryNow(used, budget) ? std::to_string(used >> 20) + " of " + std::to_string(budget >> 20) + " MB" : "?";
    }

    bool lost()
    {
        return g_backend && g_backend->lost();
    }

    bool unifiedMemory()
    {
        return g_backend && g_backend->unifiedMemory();
    }

    const std::string& adapterName()
    {
        static const std::string none;
        return g_backend ? g_backend->adapterName() : none;
    }

    bool adapter(LUID& luid)
    {
        return g_backend && g_backend->adapter(luid);
    }

    bool beginFrame()
    {
        if (!g_backend || g_width == 0 || g_height == 0)
        {
            return false;
        }
        while (g_inFlight.size() >= framesInFlight())
        {
            waitForFrame(g_inFlight.front().frame);
        }
        if (!g_backend->acquire(g_image))
        {
            return false;
        }
        g_inFrame = true;
        return true;
    }

    nvrhi::ITexture* backBuffer()
    {
        return g_backend && g_inFrame ? g_backend->image(g_image) : nullptr;
    }

    nvrhi::IFramebuffer* backBufferFramebuffer()
    {
        return g_backend && g_inFrame && g_image < g_framebuffers.size() ? g_framebuffers[g_image].Get() : nullptr;
    }

    uint32_t width()
    {
        return g_width;
    }

    uint32_t height()
    {
        return g_height;
    }

    nvrhi::Format backBufferFormat()
    {
        return g_backend ? g_backend->format() : nvrhi::Format::UNKNOWN;
    }

    namespace
    {
        // The pipeline cache is saved once it stopped growing: its size is checked every two seconds and saved when
        // it is the same as two seconds before but not what was saved last.
        void savePipelineCache()
        {
            static DWORD next = 0;
            static size_t lastSize = 0, savedSize = 0;
            static bool first = true;
            const DWORD now = GetTickCount();
            if (next && static_cast<int32_t>(now - next) < 0)
            {
                return;
            }
            next = now + 2000;
            PipelineCache::Identity id;
            size_t size = 0;
            if (!g_backend->pipelineCache(id, nullptr, size))
            {
                return;
            }
            if (first)
            {
                first = false;
                savedSize = size;   // what was loaded (or the empty cache): written again only once it grew
            }
            const bool settled = size == lastSize && size != savedSize;
            lastSize = size;
            if (!settled)
            {
                return;
            }
            std::vector<uint8_t> data;
            if (g_backend->pipelineCache(id, &data, size) && !data.empty())
            {
                savedSize = size;
                PipelineCache::save(id, std::move(data));
            }
        }
    }

    void present()
    {
        if (!g_backend || !g_inFrame)
        {
            return;
        }
        g_inFrame = false;
        g_backend->present();
        if (g_settings.pipelineCache)
        {
            savePipelineCache();
        }
        nvrhi::EventQueryHandle query;
        if (!g_freeQueries.empty())
        {
            query = std::move(g_freeQueries.back());
            g_freeQueries.pop_back();
            g_device->resetEventQuery(query);
        }
        else
        {
            query = g_device->createEventQuery();
        }
        g_device->setEventQuery(query, nvrhi::CommandQueue::Graphics);
        g_inFlight.push_back({g_frames, std::move(query)});
        g_device->runGarbageCollection();
        ++g_frames;
    }

    void settle()
    {
        if (g_backend)
        {
            g_backend->settle();
        }
    }

    void note(nvrhi::ICommandList* list, const char* what)
    {
        if (g_backend && g_settings.dred)
        {
            g_backend->note(list, what);
        }
    }

    bool setVsync(int refreshes)
    {
        return g_backend && g_backend->setVsync(refreshes);
    }

    void hold(int refreshes, int hz)
    {
        if (g_backend)
        {
            g_backend->hold(refreshes, hz);
        }
    }

    bool variable()
    {
        return g_backend && g_backend->variable();
    }

    double waited()
    {
        return g_backend ? g_backend->waited() : 0.0;
    }

    bool shownFor(uint32_t (&frames)[8])
    {
        return g_backend && g_backend->shownFor(frames);
    }

    Hdr hdr()
    {
        const float white = g_white.load(), peak = g_peak.load();
        return white > 0.0f ? Hdr{true, white, peak} : Hdr{};
    }

    bool followHdr(bool allowed, float white, float peak, void (*letGo)(void*), void* holder)
    {
        Hdr now;
        if (!g_backend || !g_window || !g_width || !g_height || !g_backend->monitorHdr(g_window, now))
        {
            return false;
        }
        const bool was = g_white > 0.0f, on = now.on && allowed && !g_hdrRefused;
        now.white = std::clamp(white > 0.0f ? white : now.white, 40.0f, 1000.0f);
        now.peak = std::clamp(peak > 0.0f ? peak : now.peak, now.white, 10000.0f);
        bool changed = false;
        if (on != was)
        {
            if (letGo)
            {
                letGo(holder);
            }
            g_framebuffers.clear();
            waitIdle();
            g_hdrRefused = !g_backend->setHdr(on, g_width, g_height) && on;
            makeFramebuffers();
            changed = true;
        }
        const Hdr before = hdr();
        now.on = on && !g_hdrRefused;
        g_peak = now.on ? now.peak : 0.0f;
        g_white = now.on ? now.white : 0.0f;
        if (now.on && (changed || std::abs(before.white - now.white) > 1.0f || std::abs(before.peak - now.peak) > 1.0f))
        {
            LOG("RHI: HDR: white at {:.0f} nits, the brightest at {:.0f}", now.white, now.peak);
        }
        else if (changed)
        {
            LOG("RHI: HDR: {}", g_hdrRefused ? "refused, eight bits a color as before" : "off");
        }
        return changed;
    }

    void resize(uint32_t width, uint32_t height)
    {
        if (!g_backend || (width == g_width && height == g_height))
        {
            return;
        }
        waitIdle();
        g_framebuffers.clear();
        const bool done = width && height && g_backend->resize(width, height);
        if (done)
        {
            makeFramebuffers();
        }
        if (done || g_width)
        {
            LOG("RHI: swap chain {}x{} -> {}x{}{}", g_width, g_height, width, height, done ? "" : " failed");
        }
        if (!done)
        {
            width = height = 0;     // it has no images: nothing is shown (beginFrame), and the next frame asks again
        }
        g_width = width;
        g_height = height;
    }

    uint64_t frameIndex()
    {
        return g_frames;
    }

    bool frameFinished(uint64_t frame)
    {
        while (!g_inFlight.empty() && g_device->pollEventQuery(g_inFlight.front().query))
        {
            g_finished = g_inFlight.front().frame + 1;
            g_freeQueries.push_back(std::move(g_inFlight.front().query));
            g_inFlight.pop_front();
        }
        return frame < g_finished;
    }

    void waitForFrame(uint64_t frame)
    {
        if (!g_device || frameFinished(frame))
        {
            return;
        }
        if (frame >= g_frames)
        {
            waitIdle();     // not presented yet: only an idle GPU is done with it
            g_finished = std::max(g_finished, frame + 1);
            return;
        }
        while (!g_inFlight.empty() && g_inFlight.front().frame <= frame)
        {
            g_device->waitEventQuery(g_inFlight.front().query);
            g_finished = g_inFlight.front().frame + 1;
            g_freeQueries.push_back(std::move(g_inFlight.front().query));
            g_inFlight.pop_front();
        }
    }

    namespace
    {
        std::wstring g_shaders;
    }

    void shadersFrom(const std::wstring& folder) { g_shaders = folder; }

    nvrhi::ShaderHandle createShader(nvrhi::ShaderType type, const char* entry, const void* dxil, size_t dxilSize,
        const void* spirv, size_t spirvSize)
    {
        if (!g_device)
        {
            return nullptr;
        }
        const bool vulkan = g_settings.api == Api::Vulkan;
        std::vector<char> tried;
        if (!g_shaders.empty() && !vulkan)
        {
            std::ifstream file(g_shaders + L"\\" + std::wstring(entry, entry + std::strlen(entry)) + L".dxil", std::ios::binary);
            tried.assign(std::istreambuf_iterator<char>(file), {});
            if (!tried.empty())
            {
                LOG("RHI: shader {} from its file, {} bytes", entry, tried.size());
                dxil = tried.data();
                dxilSize = tried.size();
            }
        }
        nvrhi::ShaderDesc desc;
        desc.shaderType = type;
        desc.entryName = entry;
        desc.debugName = entry;
        nvrhi::ShaderHandle shader = g_device->createShader(desc, vulkan ? spirv : dxil, vulkan ? spirvSize : dxilSize);
        if (!shader)
        {
            LOG("RHI: shader {} could not be created", entry);
        }
        return shader;
    }
}
