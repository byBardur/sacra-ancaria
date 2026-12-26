#include "diag/power.h"

#include "background.h"
#include "log.h"

#include <windows.h>

#include <format>
#include <string>
#include <thread>

namespace
{
    constexpr GUID kPciExpress = {0x501a4d13, 0x42af, 0x4429, {0x9f, 0xd1, 0xa8, 0x21, 0x8c, 0x26, 0x8e, 0x20}};
    constexpr GUID kLinkSaving = {0xee12f906, 0xd277, 0x404b, {0xb6, 0xda, 0xe5, 0xfa, 0x1a, 0x57, 0x6d, 0xf5}};

    struct Named
    {
        GUID id;
        const char* name;
    };
    constexpr Named kPlans[] = {
        {{0x381b4222, 0xf694, 0x41f0, {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e}}, "balanced"},
        {{0x8c5e7fda, 0xe8bf, 0x4a96, {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c}}, "high performance"},
        {{0xa1841308, 0x3541, 0x4fab, {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a}}, "power saver"},
        {{0xe9a42b02, 0xd5df, 0x448d, {0xaa, 0x00, 0x03, 0xf1, 0x47, 0x49, 0xeb, 0x61}}, "ultimate performance"},
    };
    // The slider of Windows' settings, on top of the plan.
    constexpr Named kModes[] = {
        {{}, "balanced"},
        {{0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}}, "best power efficiency"},
        {{0x3af9b8d9, 0x7c97, 0x431d, {0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f}}, "better performance"},
        {{0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}}, "best performance"},
    };

    template <size_t N>
    const char* name(const Named (&list)[N], const GUID& id)
    {
        for (const Named& n : list)
        {
            if (IsEqualGUID(n.id, id))
            {
                return n.name;
            }
        }
        return "another one";
    }

    template <class F>
    F function(const char* name)
    {
        static const HMODULE s_library = LoadLibraryExW(L"powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return s_library ? reinterpret_cast<F>(GetProcAddress(s_library, name)) : nullptr;
    }

    std::string supply(const SYSTEM_POWER_STATUS& s)
    {
        const bool battery = !(s.BatteryFlag & 128) && s.BatteryFlag != 255;
        std::string text = s.ACLineStatus == 0 ? "on battery" : s.ACLineStatus == 1 ? "on the mains" : "supply not known";
        text += !battery ? ", no battery" : s.BatteryLifePercent <= 100 ? std::format(", battery at {} %", s.BatteryLifePercent) : ", a battery";
        return s.SystemStatusFlag == 1 ? text + ", battery saver on" : text;
    }
}

void Power::note(const char* when)
{
    SYSTEM_POWER_STATUS status = {};
    std::string text = GetSystemPowerStatus(&status) ? supply(status) : "supply not known";
    const auto active = function<DWORD(WINAPI*)(HKEY, GUID**)>("PowerGetActiveScheme");
    if (GUID* plan = nullptr; active && active(nullptr, &plan) == ERROR_SUCCESS && plan)
    {
        text += std::format("; Windows' plan: {}", name(kPlans, *plan));
        const auto mode = function<DWORD(WINAPI*)(GUID*)>("PowerGetEffectiveOverlayScheme");
        if (GUID id = {}; mode && mode(&id) == ERROR_SUCCESS)
        {
            text += std::format(", its mode: {}", name(kModes, id));
        }
        using Read = DWORD(WINAPI*)(HKEY, const GUID*, const GUID*, const GUID*, DWORD*);
        const auto saving = [&](const char* which) {
            const auto read = function<Read>(which);
            DWORD value = 0;
            return !read || read(nullptr, plan, &kPciExpress, &kLinkSaving, &value) != ERROR_SUCCESS ? "not told"
                : value == 0 ? "never" : value == 1 ? "a little" : "much";
        };
        text += std::format("; the PCI Express link sleeps: {} on the mains, {} on battery", saving("PowerReadACValueIndex"), saving("PowerReadDCValueIndex"));
        LocalFree(plan);
    }
    LOG("Power {}: {}", when, text);
}

void Power::watch()
{
    background([] {
        SYSTEM_POWER_STATUS before = {};
        GetSystemPowerStatus(&before);
        for (int changes = 0; changes < 60;)
        {
            Sleep(3000);
            SYSTEM_POWER_STATUS now = {};
            if (GetSystemPowerStatus(&now) && (now.ACLineStatus != before.ACLineStatus || now.SystemStatusFlag != before.SystemStatusFlag))
            {
                note("has changed");
                before = now;
                ++changes;
            }
        }
    });
}
