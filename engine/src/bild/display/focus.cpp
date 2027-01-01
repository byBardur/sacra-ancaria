#include "focus.h"
#include "bild_gear.h"
#include "controller/controller.h"
#include "controller/gear_nav.h"
#include "window_fit.h"
#include "window_mode.h"
#include "zoom.h"
#include "engine/sacred_addr.h"
#include "controller/inject.h"
#include "controller/input_mode.h"
#include "controller/keys.h"
#include "overlay/overlay.h"
#include "render/film_clock.h"
#include "render/frame_hooks.h"
#include "render/world_map.h"
#include "sacred/engine.h"
#include "settings/config/ddraw.h"
#include "settings/config/display.h"
#include "ui/pointer.h"
#include "ui/panels/arrange.h"
#include "ui/panels/codex.h"
#include "ui/panels/small_map.h"
#include "ui/panels/steed.h"
#include "ui/panels/panels.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace
{
    using GetAsyncKeyStateFn = SHORT(WINAPI*)(int);
    using GetKeyboardStateFn = BOOL(WINAPI*)(PBYTE);
    using SetCursorPosFn = BOOL(WINAPI*)(int, int);
    using SetWindowsHookExAFn = HHOOK(WINAPI*)(int, HOOKPROC, HINSTANCE, DWORD);

    GetAsyncKeyStateFn g_origGetAsyncKeyState = nullptr;
    GetKeyboardStateFn g_origGetKeyboardState = nullptr;
    SetCursorPosFn g_origSetCursorPos = nullptr;
    SetWindowsHookExAFn g_origSetWindowsHookExA = nullptr;
    HOOKPROC g_gameKeyboardHook = nullptr;

    HWND g_window = nullptr;
    std::atomic<WNDPROC> g_origWindowProc{nullptr};
    std::mutex g_clipMutex;
    bool g_clipped = false;
    std::atomic<bool> g_fetch{false};   // the window has come to the front: the pointer comes along, from another monitor too
    RECT g_target = {};     // the client area clipped to
    RECT g_clip = {};       // what Windows made of it

    // One of the game's windows (the main window, a dialog, a message box) is in the foreground.
    // Sacred Gear's automation (isolated input) keeps the game from ever taking the real foreground and exports the
    // window it shows as the foreground one; optional, looked up until found (the DLL may load after this one).
    HWND automationForeground()
    {
        using Fn = HWND(__cdecl*)();
        static std::atomic<Fn> fn{nullptr};
        static std::atomic<unsigned> misses{0};
        Fn f = fn.load();
        if (!f && (misses.fetch_add(1) & 0xFF) == 0)
        {
            if (HMODULE gear = GetModuleHandleW(L"SacredGear.dll"))
            {
                f = reinterpret_cast<decltype(&SacredGear_IsolatedForeground)>(GetProcAddress(gear, "SacredGear_IsolatedForeground"));
                fn = f;
            }
        }
        return f ? f() : nullptr;
    }

    bool active()
    {
        DWORD process = 0;
        if (automationForeground())
        {
            return true;
        }
        HWND foreground = GetForegroundWindow();
        return foreground && GetWindowThreadProcessId(foreground, &process) && process == GetCurrentProcessId();
    }

    // The game's start waits, twice, until its window is in the foreground and has the keyboard focus: without a limit, and without
    // reading the window's messages. Where another window keeps the foreground (a chat, a notice, a remote control), Windows takes the game
    // for hung after 5 s and puts a ghost in the window's place, which gets the foreground instead: the start then never ended, on a black
    // screen. Here the same wait, the window alive, two seconds at most: the game goes on behind and comes to the front with a click.
    using BringToFrontFn = bool(__fastcall*)(void* self, void* edx, HWND window, DWORD timeout);
    BringToFrontFn g_origBringToFront = nullptr;
    uintptr_t g_bringToFront = 0;               // 00811440
    const Sig::Entry kFrontSigs[] = {
        {"bringToFront", "51 53 55 8B 2D ?? ?? ?? ?? 56 FF D5 8B 74 24 14 89 44 24 0C 56 B3 01 FF 15", 0, Sig::Take::Match, &g_bringToFront},
    };

    void askForeground(HWND window)
    {
        // Allowed at once with the input of the thread that has it now.
        HWND front = GetForegroundWindow();
        const DWORD own = GetCurrentThreadId(), other = front && !IsHungAppWindow(front) ? GetWindowThreadProcessId(front, nullptr) : 0;
        const bool joined = other && other != own && AttachThreadInput(own, other, TRUE);
        SetForegroundWindow(window);
        if (joined)
        {
            AttachThreadInput(own, other, FALSE);
        }
    }

    bool __fastcall hookBringToFront(void* self, void* edx, HWND window, DWORD timeout)
    {
        if (automationForeground())
        {
            return g_origBringToFront(self, edx, window, timeout);
        }
        if (IsIconic(window))
        {
            return false;
        }
        ShowWindow(window, SW_SHOW);
        const DWORD start = GetTickCount(), limit = std::min<DWORD>(timeout, 2000);
        DWORD asked = 0;
        while (GetForegroundWindow() != window && GetTickCount() - start < limit)
        {
            if (!asked || GetTickCount() - asked > 200)
            {
                asked = GetTickCount();
                askForeground(window);
            }
            MSG message;
            PeekMessageA(&message, nullptr, 0, 0, PM_NOREMOVE);
            Sleep(5);
        }
        const bool front = GetForegroundWindow() == window;
        if (front)
        {
            SetFocus(window);
        }
        UpdateWindow(window);
        if (asked)
        {
            LOG("Focus: the start {} after {} ms", front ? "got the foreground" : "goes on in the background", GetTickCount() - start);
        }
        return front;
    }

    // ---- Another program in front of the game, and back ----
    //
    // Over the whole screen the game's window procedures (one for the menus, one for the world) took their leave as a full screen does:
    // they stopped the game, gave the display mode back and put the window away; on the return they let go of every texture, though none
    // was lost, and all of them were read and handed to the card anew: a quarter of a second of frames that stick. Here a jump leads past
    // that, and the world only stands still, its picture where it is. In a window with a frame it goes on as before ([Display]
    // FpsLimitInactive), and so do the menus and a network game: the others play on.
    uintptr_t g_leaveMenu = 0, g_leaveWorld = 0;        // 00812E19, 00811BC6: "jne" past it, taken when the game is not in full screen
    const Sig::Entry kLeaveSigs[] = {
        {"activateAppScreenMenu", "83 B8 90 00 00 00 01 0F 85 ?? ?? ?? ?? 3B F3 0F 84", 7, Sig::Take::Match, &g_leaveMenu},
        {"activateAppScreenWorld", "83 B8 90 00 00 00 01 0F 85 ?? ?? ?? ?? 3B EB 0F 84", 7, Sig::Take::Match, &g_leaveWorld},
    };
    constexpr LONG kStill = 0x20000;                    // of the engine's flags: its loop does nothing but sleep and serve the network
    volatile LONG* g_engineFlags = nullptr;             // 0182EE38
    std::mutex g_awayMutex;
    std::atomic<bool> g_away{false};                    // what the window heard last
    std::atomic<bool> g_still{false};                   // the world stands still for it

    // The world's clock reads the performance counter (its timer, 00641520), and the first frame after the return took all of the time away
    // for its own: hours of the world's day, and whoever walked was there at once. It stands still as well.
    using CounterFn = BOOL(WINAPI*)(LARGE_INTEGER*);
    CounterFn g_origCounter = nullptr;
    int64_t g_since = 0, g_lost = 0;                    // since when it stands still, and how long it did before (g_awayMutex)

    int64_t counter()
    {
        LARGE_INTEGER now = {};
        (g_origCounter ? g_origCounter : &QueryPerformanceCounter)(&now);
        return FilmClock::counter(now.QuadPart);
    }

    BOOL WINAPI hookCounter(LARGE_INTEGER* now)
    {
        const BOOL ok = g_origCounter(now);
        if (ok && now)
        {
            const int64_t at = FilmClock::counter(now->QuadPart);
            std::scoped_lock lock(g_awayMutex);
            now->QuadPart = (g_still ? std::min(at, g_since) : at) - g_lost;
        }
        return ok;
    }

    void went(bool away)
    {
        std::scoped_lock lock(g_awayMutex);
        g_away = away;
        if (!away && g_still)
        {
            g_lost += counter() - g_since;
            g_still = false;
            InterlockedAnd(g_engineFlags, ~kStill);
        }
    }

    // Once a frame, after it was shown.
    void standStill()
    {
        if (!g_away || g_still || !g_engineFlags || !Config::display.pauseInactive || WindowMode::framed() || active())
        {
            return;
        }
        // Saving, loading, a picture on its way to black and back: to its end first.
        constexpr uint32_t kBusy = Sacred::cEngine::loading | Sacred::cEngine::fadeOut | Sacred::cEngine::fadeIn | Sacred::cEngine::black | 0x2C0;
        const Sacred::cEngine* engine = FrameHooks::engine();
        if (!engine || (engine->flags & kBusy) || (Sacred::Addr::g_hasAddon.address && *Sacred::Addr::g_hasAddon))      // the latter: a network game
        {
            return;
        }
        std::scoped_lock lock(g_awayMutex);
        if (g_away)
        {
            g_since = counter();
            g_still = true;
            InterlockedOr(g_engineFlags, kStill);
        }
    }

    // With a frame around the picture: a mouse button is the game's only if it went down in the picture, not on the caption
    // or an edge that is being pulled.
    std::atomic<unsigned> g_pressed{0};     // 1 left, 2 right, 4 middle: those that did
    std::atomic<unsigned> g_eaten{0};       // ... and those whose click only fetched the game back

    unsigned buttonOf(int key)
    {
        const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;      // the messages are, the keys are not
        return key == VK_LBUTTON ? (swapped ? 2u : 1u) : key == VK_RBUTTON ? (swapped ? 1u : 2u) : key == VK_MBUTTON ? 4u : 0u;
    }

    bool pressedOutside(int key, SHORT state)
    {
        if (key > VK_MBUTTON || (!WindowMode::framed() && !g_eaten))
        {
            return false;
        }
        const unsigned button = buttonOf(key);
        if (button && state >= 0)
        {
            g_pressed &= ~button;
            g_eaten &= ~button;
        }
        return button && state < 0 && ((g_eaten & button) || (WindowMode::framed() && !(g_pressed & button)));
    }

    // Keys and buttons the controller holds (Inject) count as pressed; while SacredBild's own screen is open the game
    // sees nothing pressed.
    SHORT WINAPI hookGetAsyncKeyState(int key)
    {
        const SHORT state = g_origGetAsyncKeyState(Keys::polled(key));   // also consumes the "pressed since last call" bit
        if (!active() || Overlay::isOpen() || (key > VK_XBUTTON2 && Panels::typing(key)))
        {
            return 0;
        }
        if (pressedOutside(key, state))
        {
            return Inject::held(key) ? static_cast<SHORT>(0x8000) : 0;
        }
        return Inject::held(key) ? static_cast<SHORT>(state | 0x8000) : state;
    }

    // The window procedure reads it for each key message (ToAscii).
    BOOL WINAPI hookGetKeyboardState(PBYTE keys)
    {
        const BOOL ok = g_origGetKeyboardState(keys);
        if (ok && keys)
        {
            Inject::merge(keys);
        }
        return ok;
    }

    // Not while the controller has the cursor: the game warps it to keep it on its world spot as the view scrolls.
    BOOL WINAPI hookSetCursorPos(int x, int y)
    {
        if (!active() || Controller::ownsCursor() || !WindowMode::cursorInside())
        {
            return TRUE;
        }
        // The game's screen coordinates (WindowFit): the real cursor goes to that spot of the scaled frame.
        const POINT target = WindowFit::gameToScreen({x, y});
        InputMode::mousePlaced(target.x, target.y);
        return g_origSetCursorPos(target.x, target.y);
    }

    // The player's own input (never the controller's injected messages): who is in charge, the controller or the
    // keyboard and mouse.
    void noteInput(UINT message, WPARAM wParam)
    {
        switch (message)
        {
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            // Windows can turn an Xbox pad's input into gamepad keys (VK_GAMEPAD_A 0xC3 .. 0xDA) for the focused
            // window: that is the controller, not the keyboard.
            if (wParam < 0xC3 || wParam > 0xDA)
            {
                InputMode::keyboardUsed(message, wParam);
            }
            break;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: case WM_MOUSEWHEEL:
            InputMode::keyboardUsed(message, wParam);
            break;
        case WM_MOUSEMOVE:
            InputMode::mouseMoved();
            break;
        default:
            break;
        }
    }

    // The game's hook swallows the Windows keys, Ctrl+Esc, Alt+Tab and Alt+Esc. Only in the foreground, and Alt+Tab /
    // Alt+Esc not at all: with the cursor confined to the window they are the way out, and the windowed Direct3D 9
    // device doesn't mind losing the foreground the way the original fullscreen mode did.
    LRESULT CALLBACK keyboardHook(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code == HC_ACTION)
        {
            const auto* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
            const bool altSwitch = (key->vkCode == VK_TAB || key->vkCode == VK_ESCAPE) && (key->flags & LLKHF_ALTDOWN);
            if (altSwitch || !active())
            {
                return CallNextHookEx(nullptr, code, wParam, lParam);
            }
        }
        return g_gameKeyboardHook(code, wParam, lParam);
    }

    HHOOK WINAPI hookSetWindowsHookExA(int id, HOOKPROC proc, HINSTANCE module, DWORD thread)
    {
        if (id == WH_KEYBOARD_LL && proc)
        {
            g_gameKeyboardHook = proc;
            proc = &keyboardHook;
        }
        return g_origSetWindowsHookExA(id, proc, module, thread);
    }

    void releaseLocked()
    {
        if (g_clipped)
        {
            ClipCursor(nullptr);
            g_clipped = false;
        }
    }

    void release()
    {
        std::scoped_lock lock(g_clipMutex);
        releaseLocked();
    }

    // Releases the cursor right away when the window loses the foreground, is moved, or a menu opens; onFrame
    // confines it again. The close button and the system menu's Close don't quit (too easy to hit by accident);
    // Alt+F4 still does.
    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        LRESULT injected = 0;
        if (Inject::unwrap(window, message, wParam, lParam, g_origWindowProc.load(), injected))
        {
            return injected;
        }
        if (Keys::message(window, message, wParam, lParam))
        {
            return 0;
        }
        LRESULT fitted = 0;
        if (WindowMode::message(window, message, wParam, lParam, fitted) || WindowFit::message(window, message, wParam, lParam, fitted))
        {
            return fitted;
        }
        if (message == WM_ACTIVATEAPP || (message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE))
        {
            went(!wParam);
            g_fetch = wParam != 0;
        }
        if (message == WM_MOUSEACTIVATE && g_still && LOWORD(lParam) == HTCLIENT)
        {
            const UINT click = HIWORD(lParam);
            g_eaten |= click == WM_LBUTTONDOWN ? 1u : click == WM_RBUTTONDOWN ? 2u : click == WM_MBUTTONDOWN ? 4u : 0u;
            return MA_ACTIVATEANDEAT;       // the click that fetches the game back sends nobody anywhere
        }
        noteInput(message, wParam);
        g_pressed |= message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK ? 1u : message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK ? 2u
            : message == WM_MBUTTONDOWN || message == WM_MBUTTONDBLCLK ? 4u : 0u;
        if (message == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT && reinterpret_cast<HWND>(wParam) == window && Pointer::setCursor())
        {
            return TRUE;
        }
        // Over a mod's widget the wheel scrolls it (Sacred Gear), not the game.
        if (message == WM_MOUSEWHEEL && GearNav::wheel(GET_WHEEL_DELTA_WPARAM(wParam)))
        {
            return 0;
        }
        if (message == WM_MOUSEWHEEL && (Panels::Arrange::wheel(GET_WHEEL_DELTA_WPARAM(wParam)) || Panels::Codex::wheel(GET_WHEEL_DELTA_WPARAM(wParam)) || Panels::Steed::wheel(GET_WHEEL_DELTA_WPARAM(wParam)) || Panels::SmallMap::wheel(GET_WHEEL_DELTA_WPARAM(wParam)) || WorldMap::wheel(GET_WHEEL_DELTA_WPARAM(wParam)) || Zoom::wheel(GET_WHEEL_DELTA_WPARAM(wParam))))
        {
            return 0;   // on the world map and over the world the wheel zooms
        }
        if ((message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) || (message == WM_ACTIVATEAPP && !wParam) ||
            message == WM_ENTERSIZEMOVE || message == WM_ENTERMENULOOP || message == WM_DESTROY)
        {
            release();
        }
        if (message == WM_SYSKEYDOWN && wParam == VK_F4)
        {
            PostMessageA(window, WM_CLOSE, 0, 0);   // what DefWindowProc would do, but Close is disabled
            return 0;
        }
        if (message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_CLOSE && HIWORD(lParam) != 0xFFFF)
        {
            return 0;   // by mouse (HIWORD -1 = by accelerator)
        }
        if (message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_KEYMENU && lParam == 0)
        {
            return 0;   // Alt alone (the game shows item names with it) doesn't enter the menu; Alt+Space still opens it
        }
        if (message == WM_SYSCOMMAND)
        {
            switch (wParam & 0xFFF0)
            {
            case SC_MINIMIZE:       // the game swallows it: the caption's button and a click on the taskbar did nothing
            case SC_MAXIMIZE:
            case SC_RESTORE:
            case SC_MOVE:
            case SC_SIZE:
                return DefWindowProcA(window, message, wParam, lParam);
            default:
                break;
            }
        }
        if (Overlay::message(window, message, wParam, lParam))
        {
            return 0;   // SacredBild's own screen has the keyboard and mouse
        }
        if (Panels::Arrange::message(message, wParam, lParam) || Panels::message(message, wParam, lParam) || Panels::Codex::message(message, wParam, lParam) || Panels::Steed::message(message, wParam, lParam))
        {
            return 0;   // the search in the backpack has the keys
        }
        return CallWindowProcA(g_origWindowProc.load(), window, message, wParam, lParam);
    }

    // A window procedure of the game itself (read through GetWindowLongPtrA, which gives the game's ANSI procedures
    // as addresses; one set through SetWindowLongPtrW reads as a handle outside any module).
    bool gameProc(WNDPROC proc)
    {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto addr = reinterpret_cast<uintptr_t>(proc);
        return addr >= base && addr < base + nt->OptionalHeader.SizeOfImage;
    }

    // Subclasses the main window. `onlyOverGame`: only if the game replaced its window procedure (it does when a game
    // starts), not over a subclass another module put over this one (opengl32's with DXVK under RenderDoc, overlays):
    // that one calls windowProc in turn, and windowProc calling it back recursed until the stack overflowed.
    void subclass(HWND window, bool onlyOverGame)
    {
        const auto current = reinterpret_cast<WNDPROC>(GetWindowLongPtrA(window, GWLP_WNDPROC));
        if (current && current != &windowProc && (!onlyOverGame || gameProc(current)))
        {
            g_origWindowProc = current;
            SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&windowProc));
        }
    }

    // The picture on the screen, if the cursor should be confined to it now.
    bool clipRect(RECT& rect)
    {
        HWND window = g_window;
        if (!window || GetForegroundWindow() != window || IsIconic(window))
        {
            return false;
        }
        // Holding Alt lets the cursor go (as in many newer games); once released, the cursor is taken again when it
        // is back over the window.
        if (GetAsyncKeyState(VK_MENU) < 0)
        {
            return false;
        }
        // Not while the window is moved or sized, or its system menu is open.
        GUITHREADINFO gui = {};
        gui.cbSize = sizeof(gui);
        if (GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &gui) &&
            (gui.flags & (GUI_INMOVESIZE | GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE)))
        {
            return false;
        }
        return WindowFit::onScreen(rect) && !IsRectEmpty(&rect);
    }
}

bool Focus::keyDown(int vk)
{
    // The game's own import, as every hook in front of it (SacredBild's, Sacred Gear's isolation) leaves it.
    using Fn = SHORT(WINAPI*)(int);
    const auto fn = static_cast<Fn>(Patch::importTarget("USER32.dll", "GetAsyncKeyState"));
    return ((fn ? fn : &GetAsyncKeyState)(vk) & 0x8000) != 0;
}

void Focus::install()
{
    g_origGetAsyncKeyState = static_cast<GetAsyncKeyStateFn>(
        Patch::iat("USER32.dll", "GetAsyncKeyState", reinterpret_cast<void*>(&hookGetAsyncKeyState)));
    g_origSetCursorPos = static_cast<SetCursorPosFn>(
        Patch::iat("USER32.dll", "SetCursorPos", reinterpret_cast<void*>(&hookSetCursorPos)));
    g_origSetWindowsHookExA = static_cast<SetWindowsHookExAFn>(
        Patch::iat("USER32.dll", "SetWindowsHookExA", reinterpret_cast<void*>(&hookSetWindowsHookExA)));
    g_origGetKeyboardState = static_cast<GetKeyboardStateFn>(
        Patch::iat("USER32.dll", "GetKeyboardState", reinterpret_cast<void*>(&hookGetKeyboardState)));
    if (!g_origGetKeyboardState)
    {
        g_origGetKeyboardState = &GetKeyboardState;
    }
    LOG("Focus: input only in the foreground, ClipCursor={}", Config::display.clipCursor);
    if (Sig::resolve(kFrontSigs) == 0)
    {
        Patch::hook(g_origBringToFront, g_bringToFront, &hookBringToFront, "bringToFront");
    }

    // The window procedure no longer pauses rendering when the game loses the foreground: the menu loop's last
    // frame was often cleared without its UI (a black screen), and switching back during an intro movie resumed the
    // menu under it. [Display] FpsLimitInactive paces the frames in the background.
    // and eax, 0xFFFDFFFF -> and eax, 0xFFFFFFFF; or eax, edi -> mov eax, eax
    constexpr uint8_t kKeep[] = {0x8B, 0xC0};
    if (Patch::verify(Sacred::Addr::activateAppResumeAnd, {0x25, 0xFF, 0xFF, 0xFD, 0xFF}) &&
        Patch::verify(Sacred::Addr::activateAppPauseOr, {0x0B, 0xC7}) &&
        Patch::imm32(Sacred::Addr::activateAppResumeAnd + 1, 0xFFFDFFFF, 0xFFFFFFFF) &&
        Patch::write(Sacred::Addr::activateAppPauseOr, kKeep, sizeof(kKeep)))
    {
        LOG("Focus: rendering continues in the background");
    }
    // jne rel32 -> nop, jmp rel32. With the system's own DirectDraw the surfaces are lost indeed: there the game does as it always did.
    constexpr uint8_t kPast[] = {0x90, 0xE9};
    if (Config::ddraw.own() && Sig::resolve(kLeaveSigs) == 0 && Patch::write(g_leaveMenu, kPast, sizeof(kPast)) &&
        Patch::write(g_leaveWorld, kPast, sizeof(kPast)) && Patch::verify(Sacred::Addr::activateAppResumeAnd + 5, {0x52, 0xA3}))
    {
        g_engineFlags = *reinterpret_cast<LONG* const*>(Sacred::Addr::activateAppResumeAnd + 7);
        g_origCounter = static_cast<CounterFn>(Patch::iat("KERNEL32.dll", "QueryPerformanceCounter", reinterpret_cast<void*>(&hookCounter)));
        LOG("Focus: over the whole screen the world {} behind another program", Config::display.pauseInactive ? "stands still" : "goes on");
    }
}

void Focus::windowCreated(HWND window)
{
    g_window = window;
    Inject::setWindow(window);
    subclass(window, false);
    EnableMenuItem(GetSystemMenu(window, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);   // greys the close button
}

bool Focus::foreground()
{
    return active();
}

HWND Focus::window()
{
    return g_window;
}

void Focus::onFrame()
{
    HWND window = g_window;
    if (!window)
    {
        return;
    }
    subclass(window, true);
    standStill();
    if (!Config::display.clipCursor || WindowMode::framed())
    {
        release();      // a window's mouse is free: to its frame, to the desktop
        return;
    }
    RECT rect;
    const bool clip = clipRect(rect);
    std::scoped_lock lock(g_clipMutex);
    if (!clip)
    {
        releaseLocked();
        return;
    }
    if (!g_clipped)
    {
        // The window came to the front while the pointer was on another monitor, where the launcher was: there it would not be seen, and a
        // click would only send the game away again. Else only once it is over the picture: whoever led it out with Alt has it outside.
        POINT cursor;
        const bool inside = GetCursorPos(&cursor) && PtInRect(&rect, cursor);
        if (g_fetch.exchange(false) && !inside && g_origSetCursorPos && !Controller::ownsCursor())
        {
            LOG("Focus: the pointer was at {},{}, outside the game's window: fetched", cursor.x, cursor.y);
            g_origSetCursorPos((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
        }
        else if (!inside)
        {
            return;
        }
    }
    else
    {
        RECT current;
        if (EqualRect(&rect, &g_target) && GetClipCursor(&current) && EqualRect(&current, &g_clip))
        {
            return;     // still in place
        }
    }
    // New, moved or resized, or reset by Windows (e.g. a UAC prompt).
    if (ClipCursor(&rect) && GetClipCursor(&g_clip))   // Windows clamps it to the screen
    {
        g_target = rect;
        g_clipped = true;
    }
}

// Sacred Gear's key block puts its window procedure in front of whatever it finds, and when the game has just replaced
// its own (a game starts), that is the game's: SacredBild's subclass, which unwraps the controller's messages, would then
// never come back (Focus::onFrame only subclasses over the game's procedure). Gear calls this first, so SacredBild is in
// the chain before Gear's.
extern "C" void __cdecl SacredBild_SubclassWindow()
{
    if (HWND window = g_window)
    {
        subclass(window, true);
    }
}
