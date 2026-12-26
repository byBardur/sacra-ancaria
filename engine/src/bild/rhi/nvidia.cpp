#include "rhi/nvidia.h"

#include "background.h"
#include "log.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <thread>

// The library has one export, which gives its functions by number: those of nvapi_interface.h, the types as in nvapi.h (github.com/NVIDIA/nvapi, MIT).
namespace
{
    enum : uint32_t
    {
        kInitialize = 0x0150E828,
        kSetSleepMode = 0xAC1CA9E0,
        kEnumPhysicalGpus = 0xE5AC921F,
        kGetCurrentPstate = 0x927DA4F6,
        kGetPerfDecreaseInfo = 0x7F7F4600,
    };

    // NvAPI_D3D_SetSleepMode's.
    struct SleepMode
    {
        uint32_t version = sizeof(SleepMode) | 1u << 16;
        bool lowLatency = false;
        bool boost = false;             // the highest clocks, whatever there is to do
        uint32_t leastInterval = 0;     // microseconds a frame takes at least
        bool useMarkers = false;
        bool leastQueue = false;
        uint8_t reserved[30] = {};
    };
    static_assert(sizeof(SleepMode) == 44);

    template <class F>
    F function(uint32_t number)
    {
        using Query = void*(__cdecl*)(uint32_t);
        static const Query s_query = []() -> Query {
            const HMODULE library = LoadLibraryExW(L"nvapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            const auto query = library ? reinterpret_cast<Query>(GetProcAddress(library, "nvapi_QueryInterface")) : nullptr;
            const auto initialize = query ? reinterpret_cast<int(__cdecl*)()>(query(kInitialize)) : nullptr;
            return initialize && initialize() == 0 ? query : nullptr;
        }();
        return s_query ? reinterpret_cast<F>(s_query(number)) : nullptr;
    }

    // NVAPI_GPU_PERF_DECREASE: what holds the card back.
    std::string heldBack(uint32_t why)
    {
        struct Reason
        {
            uint32_t bit;
            const char* name;
        };
        static constexpr Reason kReasons[] = {{1, "heat"}, {2, "its power limit"}, {4, "the change to the battery"}, {8, "a program"},
            {16, "too little power"}, {0x80000000, "something not named"}};
        std::string all;
        for (const Reason& r : kReasons)
        {
            if (why & r.bit)
            {
                all += (all.empty() ? ", held back by " : " and ") + std::string(r.name);
            }
        }
        return all;
    }
}

void Rhi::Nvidia::stayAwake(IUnknown* device)
{
    const auto set = function<int(__cdecl*)(IUnknown*, SleepMode*)>(kSetSleepMode);
    SleepMode mode;
    mode.boost = true;
    const int status = set ? set(device, &mode) : -1;
    LOG("RHI: NVIDIA: {} ({})", status == 0 ? "the card keeps its full clocks while the game is open" : "the card can't be asked to keep its full clocks", status);
}

void Rhi::Nvidia::watchPower()
{
    using Gpu = void*;
    const auto list = function<int(__cdecl*)(Gpu*, uint32_t*)>(kEnumPhysicalGpus);
    const auto state = function<int(__cdecl*)(Gpu, int*)>(kGetCurrentPstate);
    const auto reason = function<int(__cdecl*)(Gpu, uint32_t*)>(kGetPerfDecreaseInfo);
    Gpu gpus[64] = {};
    uint32_t count = 0;
    if (!list || !state || list(gpus, &count) != 0 || !count)
    {
        LOG("RHI: NVIDIA: the card's power state can't be read");
        return;
    }
    background([state, reason, gpu = gpus[0]] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        int before = -1;
        uint32_t told = 0;      // the reasons already told of this state
        for (int changes = 0; changes < 400;)
        {
            int now = -1;
            if (state(gpu, &now) != 0)
            {
                LOG("RHI: NVIDIA: the card no longer tells its power state");
                return;
            }
            uint32_t why = 0;
            if (!reason || reason(gpu, &why) != 0)
            {
                why = 0;
            }
            if (now != before || (why & ~told))
            {
                LOG("RHI: NVIDIA: power state P{}{}", now, heldBack(why));
                told = now != before ? why : told | why;
                before = now;
                ++changes;
            }
            Sleep(40);
        }
    });
}
