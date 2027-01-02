#pragma once
#include <windows.h>

#include <nvrhi/nvrhi.h>

#include <cstdint>
#include <string>

// The NVRHI device behind [DDraw] Backend=nvrhi (docs/NvrhiRenderer.md): Direct3D 12 or Vulkan, the swap chain on the game
// window and the frame's pacing. One per process. Everything that draws for the new renderer gets its device here and
// records into command lists of its own; the frame is the span between beginFrame and present.
namespace Rhi
{
    enum class Api
    {
        D3D12,
        Vulkan,
    };
    const char* apiName(Api api);

    struct Settings
    {
        Api api = Api::D3D12;
        // The API's own validation (D3D12 debug layer, VK_LAYER_KHRONOS_validation) and NVRHI's validation layer; slow. 2: D3D12 on the card too.
        int validation = 0;
        // D3D12: Device Removed Extended Data (breadcrumbs, page faults), logged when the device is removed.
        bool dred = false;
        // D3D12, for a card that has given up once: the barriers all drivers have known for ten years instead of the enhanced ones, every
        // texture in memory of its own (no placedResources) that is there before anything is asked of it, an NVIDIA card kept awake, targets
        // painted instead of cleared (Context::paint) and one piece of work on the card at a time (settle). 2, where it gave up again: 60
        // frames a second at most, and small things to do between them, so that it never rests for long (nudge).
        int careful = 0;
        int falls = 0;      // for tests: the driver falls where `careful` is less than this
        // D3D12: what is written for the card (the upload ring, uploads, constants) goes straight into its own memory, so that it never reads
        // the PC's in the middle of its work: 0 never, 1 always, -1 only when `careful`. For a card of its own whose memory Windows, driver and
        // mainboard show the CPU whole (Resizable BAR); elsewhere nothing changes.
        int uploadsOnCard = -1;
        bool vsync = true;
        // Frames the CPU may queue ahead of the GPU (1 = lowest input latency).
        int maxFrameLatency = 1;
        // Pipelines kept between runs (pipeline_cache.h).
        bool pipelineCache = true;
        // Textures that allow it (nvrhi::TextureDesc::sharesMemory) placed in shared memory blocks (D3D12 Memory
        // Allocator, Vulkan Memory Allocator) instead of each getting memory of its own.
        bool placedResources = true;
        // Buffers the CPU fills and the GPU only reads (ground quads, skinned meshes) are written straight into
        // CPU-visible memory the GPU reads, without a staging copy: 0 never, 1 only on unified memory (integrated
        // GPUs: Direct3D 12 UMA, Vulkan without device-local-only memory), 2 always (for testing; a discrete GPU then
        // reads them over PCIe).
        int directUpload = 1;
        // Vulkan: CPU-writable buffers (the upload ring) in device-local, host-visible memory where there is some:
        // 0 never, 1 on unified memory only, 2 always.
        int vulkanUploadLocal = 0;
        // Vulkan, each optional and probed per device (an unsupported one is skipped, the log says which are on):
        // wait for the display of an earlier frame before the next one starts (VK_KHR_present_id + present_wait, or the
        // id2/wait2 versions); the driver's latency reduction (VK_AMD_anti_lag, VK_NV_low_latency2); the present mode
        // (0 automatic, 1 mailbox, 2 FIFO relaxed, 3 FIFO latest ready); present fences (VK_KHR/EXT_swapchain_maintenance1).
        struct VulkanOptions
        {
            bool presentPacing = false;
            bool lowLatency = false;
            int presentMode = 0;
            bool swapchainMaintenance = false;
            bool fullScreenExclusive = false;       // VK_EXT_full_screen_exclusive: exclusive full screen when the window covers its monitor
        } vk;
    };

    // Creates the device; false (and the reason in the log) if the API or a suitable GPU is not there. Nothing is left
    // behind on failure, so another API (or backend) can be tried. Needs no window: DirectDraw is created before the
    // game has one.
    bool initDevice(const Settings& settings);
    // The swap chain of width x height on `window` (once, after initDevice).
    bool attachWindow(HWND window, uint32_t width, uint32_t height);
    // Both of the above.
    bool init(HWND window, uint32_t width, uint32_t height, const Settings& settings);
    void shutdown();
    bool ready();
    HWND window();          // null until attachWindow

    Api api();
    nvrhi::IDevice* device();
    // The adapter's name as the driver reports it.
    const std::string& adapterName();
    // Direct3D 12: which adapter it is, for a device of another kind on the same one. False: not known.
    bool adapter(LUID& luid);
    // How much memory of the adapter's own there was for us at the start, in bytes; 0: not known. Where the memory is unified it says nothing.
    uint64_t videoMemory();
    // For the log: "1432 of 5178 MB", what the process takes of it now and what Windows lets it have; "?": not known.
    std::string memoryNow();
    // Whether the adapter gave the device up (Direct3D 12: device removed): all it held is gone and nothing is drawn any more.
    bool lost();
    // Whether the adapter's memory is unified (one pool for the CPU and the GPU: Direct3D 12's UMA architecture, Vulkan
    // memory types that are device-local and host-visible with no device-local-only type beside them).
    bool unifiedMemory();
    // Whether the device takes one large, partly filled table of textures that draws index (Direct3D 12: resource binding
    // tier 2; Vulkan: descriptor indexing, core in 1.2, else VK_EXT_descriptor_indexing) of at least `textures` entries.
    bool bindlessTextures(uint32_t textures);
    // Whether buffers the CPU fills once should be written directly (Settings::directUpload against unifiedMemory()).
    bool directUpload();
    // API-specific counters for [Debug] D3DStats (Vulkan: render passes begun, barrier batches, image barriers).
    bool backendStats(uint64_t& a, uint64_t& b, uint64_t& c);

    // Waits until the CPU may start the next frame (frame latency, the GPU's frames in flight) and acquires the back
    // buffer; false if there is nothing to draw into (minimized window, lost device).
    bool beginFrame();
    // The back buffer of the frame begun, as a texture and as a framebuffer with that one color target.
    nvrhi::ITexture* backBuffer();
    nvrhi::IFramebuffer* backBufferFramebuffer();
    uint32_t width();
    uint32_t height();
    nvrhi::Format backBufferFormat();
    // Presents the back buffer; every command list of the frame must have been executed.
    void present();
    // Waits until the card is through with all it was given, presents included.
    void settle();
    // [Debug] RhiDred: the card notes in memory of ours when it begins the thing `what` and, with nullptr, that it has ended it; the log's report
    // about a lost card says which two they were. Nothing without it.
    void note(nvrhi::ICommandList* list, const char* what);

    // Whether presents wait for the display's refresh, from the next one on; false: not while it runs (Vulkan).
    bool setVsync(int refreshes);
    void hold(int refreshes, int hz);
    bool variable();
    double waited();
    bool shownFor(uint32_t (&frames)[8]);

    // What the monitor under the window can show. Where Windows drives it in HDR the back buffer is HDR10 (BT.2020 colors, ten bits of the PQ
    // curve), elsewhere the eight bits every monitor takes.
    struct Hdr
    {
        bool on = false;
        float white = 200.0f;   // nits of plain white: as bright as Windows shows ordinary programs there
        float peak = 800.0f;    // ... and of the brightest it can do
    };
    // How the back buffer is now; from any thread.
    Hdr hdr();
    // Goes along with the window's monitor: every frame before beginFrame (Windows is asked only when something may have changed, on a thread
    // of its own). Not `allowed`: never HDR. `white`, `peak`: instead of what Windows says, if > 0. True: the back buffers are new ones.
    // `letGo` is called right before the swap chain changes: whoever holds its images has to drop them there, or DXGI refuses.
    bool followHdr(bool allowed, float white, float peak, void (*letGo)(void*) = nullptr, void* holder = nullptr);

    // A new swap chain size (the window's client size); waits for the GPU.
    void resize(uint32_t width, uint32_t height);

    // Frames presented since init.
    uint64_t frameIndex();
    // Whether the GPU finished the frame with index `frame` (frameIndex() while it was recorded; present ends it), and
    // waiting for it. A frame not presented yet is finished only once the GPU is idle: waiting for it waits for that.
    bool frameFinished(uint64_t frame);
    void waitForFrame(uint64_t frame);

    // A shader from the bytecode tools/re/gen_rhi_shaders.py generates (the DXIL or the SPIR-V array, by the API in use).
    nvrhi::ShaderHandle createShader(nvrhi::ShaderType type, const char* entry, const void* dxil, size_t dxilSize,
        const void* spirv, size_t spirvSize);
    // The explorer's (tools/esplora): `folder`\<entry>.dxil, where there is one, instead of what is built in.
    void shadersFrom(const std::wstring& folder);
    template <size_t D, size_t S>
    nvrhi::ShaderHandle createShader(nvrhi::ShaderType type, const char* entry, const unsigned char (&dxil)[D],
        const unsigned char (&spirv)[S])
    {
        return createShader(type, entry, dxil, D, spirv, S);
    }
}
