#include "names_toggle.h"
#include "display/focus.h"
#include "overlay/overlay.h"
#include "settings/config.h"
#include "settings/config/game.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <windows.h>

#include <cstdint>
#include <cstring>

namespace
{
    // Each is a push 12h; call [GetAsyncKeyState].
    uintptr_t g_drawn = 0;          // ENG 006271B7: the names, once a frame
    uintptr_t g_clicked = 0;        // ENG 0061764A: the mouse in the world
    uintptr_t g_signs = 0;          // ENG 00599F4D: the signs over heads
    uintptr_t g_heads = 0;          // ENG 0060F185: the flag 0x30 of 0182EE40, read where a creature is drawn
    uintptr_t g_pointer = 0;        // ENG 00611F73: the name the pointer is on
    const Sig::Entry kSigs[] = {
        {"Alt, the names", "6A 12 FF 15 ?? ?? ?? ?? F6 C4 80 8B 47 10 B9 00 40 00 00", 0, Sig::Take::Match, &g_drawn},
        {"Alt, a click", "6A 12 FF 15 ?? ?? ?? ?? C1 E8 0F 24 01 88 44 24 13 74 26", 0, Sig::Take::Match, &g_clicked},
        {"Alt, the signs", "6A 12 FF 15 ?? ?? ?? ?? F6 C4 80 74 74 F7 85 F4 01 00 00", 0, Sig::Take::Match, &g_signs},
        {"Alt, over heads", "6A 12 FF 15 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? C1 E8 0F 24 01 F6 D8 1B C0 83 E1 CF", 0, Sig::Take::Match, &g_heads},
        {"Alt, the pointer", "6A 12 FF 15 ?? ?? ?? ?? F6 C4 80 74 38 E8", 0, Sig::Take::Match, &g_pointer},
    };

    constexpr ULONGLONG kTap = 500;     // ms; longer is held

    // What GetAsyncKeyState(VK_MENU) is for those who show names.
    SHORT WINAPI shown(int key)
    {
        return Config::game.namesOn || Focus::keyDown(key) ? static_cast<SHORT>(0x8000) : 0;
    }

    // Where the names are drawn, once a frame: the taps are told from here.
    SHORT WINAPI drawn(int key)
    {
        static bool s_down = false, s_other = false;
        static ULONGLONG s_since = 0;
        const bool down = Focus::keyDown(key);
        const ULONGLONG now = GetTickCount64();
        if (!Focus::foreground() || Overlay::isOpen())
        {
            s_down = false;             // Alt+Tab is no tap
        }
        else if (down)
        {
            if (!s_down)
            {
                s_since = now;
                s_other = false;
            }
            s_down = true;
            for (const int other : {VK_TAB, VK_RETURN, VK_SPACE, VK_F4})
            {
                s_other |= Focus::keyDown(other);
            }
        }
        else if (s_down)
        {
            s_down = false;
            if (!s_other && now - s_since < kTap)
            {
                Config::game.namesOn = !Config::game.namesOn;
                WritePrivateProfileStringW(L"Game", L"NamesOn", Config::game.namesOn ? L"1" : L"0", ConfigFile::path().c_str());
                LOG("Names: {}", Config::game.namesOn ? "stay" : "only while Alt is held");
            }
        }
        return shown(key);
    }

    // A click: the low byte says whether Alt itself is down, the next one whether names are to be seen.
    int WINAPI clicked(int key)
    {
        return (Focus::keyDown(key) ? 1 : 0) | (shown(key) ? 0x100 : 0);
    }

    bool asks(uintptr_t site, const void* whom)
    {
        uint8_t code[6] = {0xE8, 0, 0, 0, 0, 0x90};
        const uint32_t away = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(whom) - (site + 7));
        std::memcpy(code + 1, &away, sizeof(away));
        return Patch::write(site + 2, code, sizeof(code));
    }
}

void NamesToggle::install()
{
    if (!Config::game.namesToggle)
    {
        return;
    }
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Names: not every place that asks for Alt was found, it stays as it was");
        return;
    }
    for (const uintptr_t site : {g_drawn, g_clicked, g_signs, g_heads, g_pointer})
    {
        if (!Patch::verify(site, {0x6A, 0x12, 0xFF, 0x15}))
        {
            LOG("Names: {:08X} was changed by somebody else, Alt stays as it was", site);
            return;
        }
    }
    // shr eax, 0Fh; and al, 1; mov [esp+13h], al; je -> mov [esp+13h], al; test eax, eax; nop * 3; je
    constexpr uint8_t kClick[] = {0x88, 0x44, 0x24, 0x13, 0x85, 0xC0, 0x90, 0x90, 0x90};
    bool ok = Patch::write(g_clicked + 8, kClick, sizeof(kClick)) && asks(g_clicked, &clicked);
    ok &= asks(g_drawn, &drawn);
    for (const uintptr_t site : {g_signs, g_heads, g_pointer})
    {
        ok &= asks(site, &shown);
    }
    LOG("Names: a tap of Alt switches them, now {}{}", Config::game.namesOn ? "on" : "off", ok ? "" : "; not every place could be changed");
}
