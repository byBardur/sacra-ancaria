// The monitor the game goes to. Sacred knows the primary one only: its window is born there, as large as it. Ancaria's picture takes the
// size of the monitor it is shown on, whatever its shape, so the monitor is picked first: by default the fastest one plugged in and on.
//
// The remaster's older version.dll (remaster\sacred_motore.ini, [motore] monitor) makes the same choice and moves the window itself: its
// setting wins where it is, so that the two always agree.

#include "monitor.h"
#include "log.h"
#include "settings/config/display.h"

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <deque>
#include <iterator>
#include <mutex>
#include <optional>
#include <tuple>
#include <utility>

namespace
{
    BOOL CALLBACK add(HMONITOR monitor, HDC, LPRECT, LPARAM out)
    {
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info))
        {
            return TRUE;
        }
        Monitor::Info m;
        m.device = info.szDevice;
        m.area = info.rcMonitor;
        m.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
        m.width = m.area.right - m.area.left;
        m.height = m.area.bottom - m.area.top;
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
        {
            m.hz = static_cast<int>(mode.dmDisplayFrequency);
            if (mode.dmPelsWidth && mode.dmPelsHeight)      // its pixels, whatever Windows' scaling
            {
                m.width = static_cast<int>(mode.dmPelsWidth);
                m.height = static_cast<int>(mode.dmPelsHeight);
            }
        }
        reinterpret_cast<std::vector<Monitor::Info>*>(out)->push_back(std::move(m));
        return TRUE;
    }

    void addNames(std::vector<Monitor::Info>& monitors)
    {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        {
            return;
        }
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
        {
            return;
        }
        for (UINT32 i = 0; i < pathCount; ++i)
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
            source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME target = {};
            target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS)
            {
                continue;
            }
            for (Monitor::Info& m : monitors)
            {
                if (m.name.empty() && _wcsicmp(m.device.c_str(), source.viewGdiDeviceName) == 0)
                {
                    m.name = target.monitorFriendlyDeviceName;
                }
            }
        }
    }

    std::string utf8(const std::wstring& s)
    {
        std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr);
        return out;
    }

    std::wstring lower(std::wstring s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return s;
    }

    // The setting's value: no comment after it, no spaces around.
    std::wstring trimmed(std::wstring s)
    {
        s = s.substr(0, s.find(L';'));
        const size_t first = s.find_first_not_of(L" \t"), last = s.find_last_not_of(L" \t\r");
        return first == std::wstring::npos ? std::wstring() : s.substr(first, last - first + 1);
    }

    std::wstring olderIni()
    {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring path = exe;
        return path.substr(0, path.find_last_of(L"\\/")) + L"\\remaster\\sacred_motore.ini";
    }

    struct Mode
    {
        int width, height, hz;
    };

    // What it can show, from the size of the game's own picture on, each at its fastest.
    std::vector<Mode> modes(const std::wstring& device)
    {
        std::vector<Mode> found;
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        for (DWORD i = 0; EnumDisplaySettingsW(device.c_str(), i, &mode); ++i)
        {
            const Mode m = {static_cast<int>(mode.dmPelsWidth), static_cast<int>(mode.dmPelsHeight), static_cast<int>(mode.dmDisplayFrequency)};
            if (mode.dmBitsPerPel < 32 || (mode.dmDisplayFlags & DM_INTERLACED) || m.width < 1024 || m.height < 768)
            {
                continue;
            }
            const auto same = std::find_if(found.begin(), found.end(), [&](const Mode& f) { return f.width == m.width && f.height == m.height; });
            if (same == found.end())
            {
                found.push_back(m);
            }
            else
            {
                same->hz = std::max(same->hz, m.hz);
            }
        }
        return found;
    }

    constexpr SIZE kUsual[] = {{5120, 2880}, {5120, 2160}, {3840, 2160}, {5120, 1440}, {3840, 1600}, {3440, 1440}, {2560, 1600}, {3840, 1080}, {2560, 1440}, {2560, 1080},
        {1920, 1200}, {1920, 1080}, {1600, 1200}, {1680, 1050}, {1600, 900}, {1280, 1024}, {1440, 900}, {1280, 960}, {1280, 800}, {1360, 768}, {1024, 768}};

    // The largest picture a window with a frame has room for on it, beside the taskbar.
    SIZE room(const Monitor::Info& monitor)
    {
        MONITORINFO info = {};
        info.cbSize = sizeof(info);
        const RECT area = monitor.area;
        if (!GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &info))
        {
            return {monitor.width, monitor.height};
        }
        RECT frame = {};
        using GetDpiForSystemFn = UINT(WINAPI*)();
        using AdjustForDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static const auto adjust = reinterpret_cast<AdjustForDpiFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi"));
        static const HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const auto dpiOf = shcore ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor")) : nullptr;
        UINT x = 96, y = 96;
        if (adjust && dpiOf && SUCCEEDED(dpiOf(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), 0, &x, &y)))
        {
            adjust(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, y);
        }
        else
        {
            AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
        }
        return {info.rcWork.right - info.rcWork.left - (frame.right - frame.left), info.rcWork.bottom - info.rcWork.top - (frame.bottom - frame.top)};
    }

    // The one of now. What it was before stays where it is: other threads may still be reading it.
    std::atomic<const Monitor::Info*> g_now{nullptr};
    std::optional<Monitor::Info> g_own;         // as it was before Monitor::change

    void now(Monitor::Info monitor)
    {
        static std::mutex s_mutex;
        static std::deque<Monitor::Info> s_all;
        const std::scoped_lock lock(s_mutex);
        s_all.push_back(std::move(monitor));
        g_now = &s_all.back();
    }

    int hertz(const std::wstring& device)
    {
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        return EnumDisplaySettingsW(device.c_str(), ENUM_CURRENT_SETTINGS, &mode) ? static_cast<int>(mode.dmDisplayFrequency) : 0;
    }

    std::wstring older()
    {
        wchar_t value[128] = {};
        GetPrivateProfileStringW(L"motore", L"monitor", L"", value, 128, olderIni().c_str());
        return trimmed(value);
    }
}

std::wstring Monitor::wanted()
{
    const std::wstring first = older();
    return !first.empty() ? first : trimmed(Config::display.monitor);
}

void Monitor::want(const std::wstring& monitor)
{
    Config::display.monitor = monitor;
    if (!older().empty())
    {
        WritePrivateProfileStringW(L"motore", L"monitor", _wcsicmp(monitor.c_str(), L"primary") == 0 ? L"principale" : monitor.c_str(), olderIni().c_str());
    }
}

std::vector<Monitor::Info> Monitor::list()
{
    std::vector<Info> monitors;
    EnumDisplayMonitors(nullptr, nullptr, add, reinterpret_cast<LPARAM>(&monitors));
    addNames(monitors);
    return monitors;
}

int Monitor::pick(const std::vector<Info>& monitors, const std::wstring& wanted)
{
    int primary = monitors.empty() ? -1 : 0;
    for (size_t i = 0; i < monitors.size(); ++i)
    {
        if (monitors[i].primary)
        {
            primary = static_cast<int>(i);
        }
    }
    const std::wstring w = lower(wanted);
    if (w == L"primary" || w == L"principale")
    {
        return primary;
    }
    if (w.empty() || w == L"auto")
    {
        const auto rank = [&](int i) {
            const Info& m = monitors[i];
            return std::make_tuple(m.hz, static_cast<int64_t>(m.width) * m.height, m.primary);
        };
        int best = primary;
        for (int i = 0; i < static_cast<int>(monitors.size()); ++i)
        {
            if (rank(i) > rank(best))
            {
                best = i;
            }
        }
        return best;
    }
    for (size_t i = 0; i < monitors.size(); ++i)
    {
        if (lower(monitors[i].device) == w || (w.rfind(L"\\\\.\\", 0) != 0 && lower(monitors[i].name).find(w) != std::wstring::npos))
        {
            return static_cast<int>(i);
        }
    }
    return primary;
}

std::vector<SIZE> Monitor::sizes(const Info& monitor, bool framed)
{
    std::vector<SIZE> found;
    if (framed)
    {
        const SIZE most = room(monitor);
        std::copy_if(std::begin(kUsual), std::end(kUsual), std::back_inserter(found), [&](const SIZE& s) { return s.cx <= most.cx && s.cy <= most.cy; });
        return found;
    }
    for (const Mode& m : modes(monitor.device))
    {
        found.push_back({m.width, m.height});
    }
    if (std::none_of(found.begin(), found.end(), [&](const SIZE& s) { return s.cx == monitor.width && s.cy == monitor.height; }))
    {
        found.push_back({monitor.width, monitor.height});
    }
    std::sort(found.begin(), found.end(), [](const SIZE& a, const SIZE& b) { return std::make_pair(a.cx * a.cy, a.cx) > std::make_pair(b.cx * b.cy, b.cx); });
    return found;
}

SIZE Monitor::automatic(const Info& monitor, bool framed)
{
    if (!framed)
    {
        return {monitor.width, monitor.height};
    }
    const double shape = static_cast<double>(monitor.width) / std::max(monitor.height, 1);
    for (const SIZE& s : sizes(monitor, true))
    {
        const double ratio = static_cast<double>(s.cx) / s.cy / shape;
        if (ratio > 0.98 && ratio < 1.02)
        {
            return s;
        }
    }
    return {std::max((monitor.width * 3 / 4) & ~7, 1024), std::max((monitor.height * 3 / 4) & ~7, 768)};
}

const Monitor::Info& Monitor::chosen()
{
    static const bool s_picked = [] {
        const std::vector<Info> monitors = list();
        const std::wstring w = wanted();
        const int i = pick(monitors, w);
        for (size_t k = 0; k < monitors.size(); ++k)
        {
            const Info& m = monitors[k];
            LOG("Monitor: {} '{}' {}x{} {} Hz at {},{}{}{}", utf8(m.device), utf8(m.name), m.width, m.height, m.hz, static_cast<int>(m.area.left), static_cast<int>(m.area.top),
                m.primary ? ", primary" : "", static_cast<int>(k) == i ? " <- the game goes here" : "");
        }
        Info none;
        none.primary = true;
        none.width = GetSystemMetrics(SM_CXSCREEN);
        none.height = GetSystemMetrics(SM_CYSCREEN);
        none.area = {0, 0, none.width, none.height};
        now(i < 0 ? none : monitors[i]);
        return true;
    }();
    (void)s_picked;
    return *g_now.load();
}

RECT Monitor::area()
{
    struct Search
    {
        const std::wstring& device;
        RECT area;
    } search = {chosen().device, chosen().area};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM p) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(p);
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info) || s.device != info.szDevice)
        {
            return TRUE;
        }
        s.area = info.rcMonitor;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.area;
}

void Monitor::follow(HWND window)
{
    RECT at = {};
    if (IsIconic(window) || !GetWindowRect(window, &at) || (at.left < -30000 && at.top < -30000))
    {
        return;     // minimized, or about to come back from there: it says nothing about the monitor
    }
    std::vector<Info> there;
    if (HMONITOR on = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST))
    {
        add(on, nullptr, nullptr, reinterpret_cast<LPARAM>(&there));
    }
    if (there.empty())
    {
        return;
    }
    const Info& before = chosen();
    const bool same = there[0].device == before.device;
    if (g_own && same)
    {
        return;     // its resolution is the game's for now
    }
    if (same && there[0].width == before.width && there[0].height == before.height && there[0].hz == before.hz && EqualRect(&there[0].area, &before.area))
    {
        return;
    }
    restore();
    addNames(there);
    const Info& m = there[0];
    LOG("Monitor: the game is on {} '{}' now, {}x{} {} Hz at {},{}", utf8(m.device), utf8(m.name), m.width, m.height, m.hz, static_cast<int>(m.area.left), static_cast<int>(m.area.top));
    now(m);
}

bool Monitor::change(int width, int height)
{
    const Info monitor = chosen();
    DEVMODEW current = {};
    current.dmSize = sizeof(current);
    if (!EnumDisplaySettingsW(monitor.device.c_str(), ENUM_CURRENT_SETTINGS, &current))
    {
        return false;
    }
    if (static_cast<int>(current.dmPelsWidth) == width && static_cast<int>(current.dmPelsHeight) == height)
    {
        return true;
    }
    static Info s_refused;
    const std::vector<Mode> known = modes(monitor.device);
    const auto mode = std::find_if(known.begin(), known.end(), [&](const Mode& m) { return m.width == width && m.height == height; });
    if (mode == known.end() || (s_refused.device == monitor.device && s_refused.width == width && s_refused.height == height))
    {
        return false;
    }
    DEVMODEW wanted = {};
    wanted.dmSize = sizeof(wanted);
    wanted.dmPelsWidth = static_cast<DWORD>(width);
    wanted.dmPelsHeight = static_cast<DWORD>(height);
    wanted.dmBitsPerPel = 32;
    wanted.dmDisplayFrequency = static_cast<DWORD>(mode->hz);
    wanted.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    const bool first = !g_own;
    if (first)
    {
        g_own = monitor;        // before the change: WM_DISPLAYCHANGE comes while it is made
    }
    const LONG result = ChangeDisplaySettingsExW(monitor.device.c_str(), &wanted, nullptr, CDS_FULLSCREEN, nullptr);
    LOG("Monitor: {} to {}x{} at {} Hz{}", utf8(monitor.device), width, height, mode->hz, result == DISP_CHANGE_SUCCESSFUL ? "" : ": refused");
    if (result != DISP_CHANGE_SUCCESSFUL)
    {
        if (first)
        {
            g_own.reset();
        }
        s_refused = monitor;
        s_refused.width = width;
        s_refused.height = height;
        return false;
    }
    Info changed = *g_own;      // the size stays its own: what "automatic" goes by
    changed.hz = mode->hz;
    now(changed);
    return true;
}

bool Monitor::restore()
{
    if (!g_own)
    {
        return false;
    }
    Info own = *g_own;
    g_own.reset();
    ChangeDisplaySettingsExW(own.device.c_str(), nullptr, nullptr, 0, nullptr);
    own.hz = std::max(hertz(own.device), 1);
    LOG("Monitor: {} back to {}x{} at {} Hz", utf8(own.device), own.width, own.height, own.hz);
    now(own);
    return true;
}
