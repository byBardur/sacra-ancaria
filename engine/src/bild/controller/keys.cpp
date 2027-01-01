// The player's own keys (keys.h).
#include "controller/keys.h"
#include "controller/inject.h"
#include "controller/key_play.h"
#include "log.h"
#include "overlay/overlay.h"
#include "settings/config.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <format>
#include <iterator>
#include <mutex>

namespace
{
    struct Named
    {
        uint8_t key;
        const wchar_t* name;
    };
    constexpr Named kNamed[] = {{VK_BACK, L"Backspace"}, {VK_TAB, L"Tab"}, {VK_PAUSE, L"Pause"}, {VK_SPACE, L"Space"}, {VK_PRIOR, L"PageUp"}, {VK_NEXT, L"PageDown"},
        {VK_END, L"End"}, {VK_HOME, L"Home"}, {VK_LEFT, L"Left"}, {VK_UP, L"Up"}, {VK_RIGHT, L"Right"}, {VK_DOWN, L"Down"}, {VK_INSERT, L"Insert"}, {VK_DELETE, L"Delete"},
        {VK_MULTIPLY, L"NumMultiply"}, {VK_ADD, L"NumPlus"}, {VK_SUBTRACT, L"NumMinus"}, {VK_DECIMAL, L"NumPoint"}, {VK_DIVIDE, L"NumDivide"}};

    std::mutex g_lock;
    Keys::Map g_map = Keys::same();
    std::atomic<bool> g_changed = false;
    std::atomic<bool> g_listens = false;
    std::atomic<int> g_caught = 0;
    std::array<std::atomic<uint8_t>, 256> g_held{};     // what the game was told of a key that is down
    std::atomic<uint8_t> g_eaten = 0;                   // caught, and not up again yet
    // The game does most things on the character, which Windows makes of the key that was pressed: that one is dropped, and the character of the key the
    // game is told of sent instead, marked with one of the bits of `lParam` nothing uses.
    constexpr LPARAM kOurs = 1 << 25;
    std::atomic<bool> g_dropped = false;                // the characters of the last key that went down

    std::wstring nameOf(uint8_t key)
    {
        if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
        {
            return std::wstring(1, static_cast<wchar_t>(key));
        }
        if (key >= VK_F1 && key <= VK_F24)
        {
            return L"F" + std::to_wstring(key - VK_F1 + 1);
        }
        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
        {
            return L"Num" + std::to_wstring(key - VK_NUMPAD0);
        }
        for (const Named& n : kNamed)
        {
            if (n.key == key)
            {
                return n.name;
            }
        }
        wchar_t hex[8];
        swprintf_s(hex, L"0x%02X", key);
        return hex;
    }

    uint8_t keyOf(const std::wstring& name)
    {
        for (int key = 1; key < 255; ++key)
        {
            if (_wcsicmp(nameOf(static_cast<uint8_t>(key)).c_str(), name.c_str()) == 0)
            {
                return static_cast<uint8_t>(key);
            }
        }
        return 0;
    }

    bool permutation(const Keys::Map& map)
    {
        std::array<bool, 256> had{};
        for (uint8_t k : map)
        {
            if (had[k])
            {
                return false;
            }
            had[k] = true;
        }
        return true;
    }

    bool extended(uint8_t key)
    {
        return (key >= VK_PRIOR && key <= VK_DOWN) || key == VK_INSERT || key == VK_DELETE || key == VK_DIVIDE;
    }

    void take(const Keys::Map& map)
    {
        std::scoped_lock lock(g_lock);
        g_map = map;
        g_changed = map != Keys::same();
    }
}

Keys::Map Keys::same()
{
    Map map{};
    for (size_t i = 0; i < map.size(); ++i)
    {
        map[i] = static_cast<uint8_t>(i);
    }
    return map;
}

const Keys::Map& Keys::now()
{
    return g_map;
}

void Keys::read(const std::wstring& ini)
{
    wchar_t lines[4096] = {};
    GetPrivateProfileSectionW(L"Keys", lines, static_cast<DWORD>(std::size(lines)), ini.c_str());
    Map map = same();
    int count = 0;
    for (const wchar_t* line = lines; *line; line += std::wcslen(line) + 1)
    {
        const wchar_t* const equals = std::wcschr(line, L'=');
        if (!equals || *line == L';')
        {
            continue;
        }
        const uint8_t key = keyOf(std::wstring(line, equals)), game = keyOf(equals + 1);
        if (key && game && allowed(key))
        {
            map[key] = game;
            ++count;
        }
    }
    if (!permutation(map))
    {
        LOG("Keys: [Keys] gives a thing to two keys or a key two things: the game's own are kept");
        map = same();
        count = 0;
    }
    take(map);
    if (count)
    {
        LOG("Keys: {} keys do something else than in the game", count);
    }
}

bool Keys::write(const Map& map)
{
    if (!permutation(map))
    {
        return false;
    }
    std::wstring lines;
    for (size_t key = 0; key < map.size(); ++key)
    {
        if (map[key] != key)
        {
            lines += nameOf(static_cast<uint8_t>(key)) + L"=" + nameOf(map[key]) + L'\0';
        }
    }
    take(map);
    lines += L'\0';
    return WritePrivateProfileSectionW(L"Keys", lines.size() > 1 ? lines.c_str() : nullptr, ConfigFile::path().c_str()) != 0;
}

uint8_t Keys::keyFor(const Map& map, uint8_t game)
{
    const auto at = std::find(map.begin(), map.end(), game);
    return at == map.end() ? game : static_cast<uint8_t>(at - map.begin());
}

void Keys::assign(Map& map, uint8_t game, uint8_t key)
{
    std::swap(map[keyFor(map, game)], map[key]);
}

bool Keys::allowed(uint8_t key)
{
    switch (key)
    {
    case 0: case VK_ESCAPE: case VK_RETURN: case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_CAPITAL: case VK_NUMLOCK: case VK_SCROLL: case VK_SNAPSHOT:
    case VK_LWIN: case VK_RWIN: case VK_APPS: case VK_PROCESSKEY: case VK_PACKET: case VK_F10: case VK_F11: case VK_F12: case 0xFF:
        return false;
    default:
        return key > VK_XBUTTON2 && !(key >= VK_LSHIFT && key <= VK_RMENU) && !(key >= 0xC3 && key <= 0xDA);     // those are a gamepad's
    }
}

std::string Keys::label(uint8_t key)
{
    wchar_t name[64] = {};
    const UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
    if (!scan || GetKeyNameTextW(static_cast<LONG>(scan << 16 | (extended(key) ? 1u << 24 : 0u)), name, static_cast<int>(std::size(name))) <= 0)
    {
        wcscpy_s(name, nameOf(key).c_str());
    }
    char out[256] = {};
    WideCharToMultiByte(CP_UTF8, 0, name, -1, out, static_cast<int>(std::size(out)) - 1, nullptr, nullptr);
    return out;
}

void Keys::listen(bool on)
{
    g_caught = 0;
    g_listens = on;
}

int Keys::caught()
{
    return g_caught.exchange(0);
}

bool Keys::message(HWND window, UINT message, WPARAM& wParam, LPARAM& lParam)
{
    if (message == WM_CHAR || message == WM_DEADCHAR || message == WM_UNICHAR)
    {
        const bool ours = message == WM_CHAR && lParam & kOurs;
        lParam &= ~(ours ? kOurs : 0);
        return !ours && g_dropped;
    }
    const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN, up = message == WM_KEYUP || message == WM_SYSKEYUP;
    if (!down && !up)
    {
        return false;
    }
    const uint8_t key = static_cast<uint8_t>(wParam);
    if (down)
    {
        g_dropped = false;
    }
    if (up && g_eaten == key)
    {
        g_eaten = 0;
        return true;
    }
    if (down && g_listens && key != VK_SHIFT && key != VK_CONTROL && key != VK_MENU)
    {
        g_listens = false;
        g_eaten = key;
        g_caught = key;
        g_dropped = true;
        return true;
    }
    if (down && g_eaten == key)
    {
        g_dropped = true;
        return true;        // held on
    }
    if (message == (down ? WM_KEYDOWN : WM_KEYUP) && KeyPlay::key(key, down))
    {
        g_dropped = down;
        return true;
    }
    uint8_t means = key;
    if (up)
    {
        const uint8_t told = g_held[key].exchange(0);
        means = told ? told : key;
    }
    else if (message == WM_KEYDOWN && g_changed)
    {
        const bool open = Overlay::isOpen(), types = !open && UiState::typing();
        std::scoped_lock lock(g_lock);
        if (!open && !types)
        {
            means = g_map[key];
            g_held[key] = means;
        }
        static int s_told = 0;
        if (g_map[key] != key && s_told < 6)
        {
            ++s_told;
            LOG("Keys: {:02X} went down, {}", key, open ? "with our window over the game" : types ? "while somebody types" : std::format("the game gets {:02X}", means));
        }
    }
    if (means != key)
    {
        wParam = means;
        lParam = (lParam & ~static_cast<LPARAM>(0x01FF0000)) | static_cast<LPARAM>(MapVirtualKeyW(means, MAPVK_VK_TO_VSC) & 0xFF) << 16 | (extended(means) ? 1 << 24 : 0);
        if (char c = 0; down)
        {
            g_dropped = true;
            if (Inject::translated(means, lParam, c))
            {
                PostMessageA(window, WM_CHAR, static_cast<BYTE>(c), lParam | kOurs);
            }
        }
    }
    return false;
}

int Keys::polled(int key)
{
    if (!g_changed || key <= VK_XBUTTON2 || key > 254)
    {
        return key;
    }
    std::scoped_lock lock(g_lock);
    return keyFor(g_map, static_cast<uint8_t>(key));
}
