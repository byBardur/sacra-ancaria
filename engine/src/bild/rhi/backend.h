#pragma once
#include "rhi/rhi.h"
#include "rhi/pipeline_cache.h"

#include <memory>
#include <vector>

// What rhi.cpp needs from each API: the device and the swap chain. rhi_d3d12.cpp and rhi_vulkan.cpp implement it.
namespace Rhi::Detail
{
    class Backend
    {
    public:
        virtual ~Backend() = default;

        // Device and queue; false with the reason logged. `messages` receives NVRHI's messages.
        virtual bool createDevice(const Settings& settings, nvrhi::IMessageCallback* messages) = 0;
        // The swap chain on `window` (once).
        virtual bool attachWindow(HWND window, uint32_t width, uint32_t height) = 0;
        virtual nvrhi::IDevice* device() = 0;
        virtual const std::string& adapterName() const = 0;
        virtual uint64_t videoMemory() const { return 0; }
        // What this process takes of the adapter's memory and what Windows lets it have, now; false: not known.
        virtual bool memoryNow(uint64_t& used, uint64_t& budget) const
        {
            (void)used;
            (void)budget;
            return false;
        }
        // Whether the adapter gave the device up; true once the log says why.
        virtual bool lost() const { return false; }
        // Direct3D 12: the adapter, for another device on the same one.
        virtual bool adapter(LUID& luid) const
        {
            (void)luid;
            return false;
        }
        // Whether the adapter has unified memory (see Rhi::unifiedMemory); known once the device exists.
        virtual bool unifiedMemory() const { return false; }
        // The most textures a bindless table may hold (see Rhi::bindlessTextures); 0: no bindless textures.
        virtual uint32_t bindlessTextureLimit() const { return 0; }

        // The swap chain's images, wrapped for NVRHI; recreated by resize.
        virtual uint32_t imageCount() const = 0;
        virtual nvrhi::ITexture* image(uint32_t index) = 0;
        virtual nvrhi::Format format() const = 0;

        // Before the frame's first draw: waits for the frame latency and acquires the next image (its index in `index`).
        virtual bool acquire(uint32_t& index) = 0;
        // After the frame's last command list.
        virtual bool present() = 0;
        virtual void settle() {}
        virtual void note(nvrhi::ICommandList* list, const char* what)
        {
            (void)list;
            (void)what;
        }
        // From the next present on, each frame stays for that many refreshes (0: presenting doesn't wait); false: only as it was created.
        virtual bool setVsync(int refreshes)
        {
            (void)refreshes;
            return false;
        }
        // On top of it each frame stays for that many refreshes of a monitor of `hz`, by the clock: for a number that changes while the game runs.
        virtual void hold(int refreshes, int hz)
        {
            (void)refreshes;
            (void)hz;
        }
        // Whether the monitor goes along with the frames (G-Sync, FreeSync) instead of the frames with it.
        virtual bool variable() const { return false; }
        // How long the last acquire waited for the monitor, in seconds.
        virtual double waited() const { return 0.0; }
        // [Debug] D3DStats: how many of the frames shown since the last call stayed for 0, 1, ... 7 refreshes; false: not known.
        virtual bool shownFor(uint32_t (&frames)[8])
        {
            (void)frames;
            return false;
        }
        // Whether the monitor under the window is in HDR, and how bright it goes; false: not known (yet).
        virtual bool monitorHdr(HWND window, Hdr& state)
        {
            (void)window;
            (void)state;
            return false;
        }
        // The swap chain in HDR10 or back in eight bits, its images made anew as by resize; false: it stays or is again in eight bits.
        virtual bool setHdr(bool on, uint32_t width, uint32_t height)
        {
            (void)on;
            (void)width;
            (void)height;
            return false;
        }
        // Resizes the swap chain; the caller made sure the GPU is idle and released its framebuffers.
        virtual bool resize(uint32_t width, uint32_t height) = 0;

        // [Debug] D3DStats: API-specific counters (Vulkan: render passes begun, barrier batches, image barriers); false: none.
        virtual bool stats(uint64_t& a, uint64_t& b, uint64_t& c)
        {
            (void)a; (void)b; (void)c;
            return false;
        }

        // The pipeline cache (pipeline_cache.h): who it is for, and its contents now (size only with `out` null).
        // False: the backend keeps none.
        virtual bool pipelineCache(PipelineCache::Identity& id, std::vector<uint8_t>* out, size_t& size)
        {
            (void)id; (void)out; (void)size;
            return false;
        }
    };

    std::unique_ptr<Backend> makeD3D12();
    std::unique_ptr<Backend> makeVulkan();
}
