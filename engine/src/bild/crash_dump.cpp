#include "crash_dump.h"
#include "settings/config/debug.h"
#include "log.h"
#include "patch.h"

#include <windows.h>
#include <dbghelp.h>

namespace
{
    using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
        PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    using SetFilterFn = LPTOP_LEVEL_EXCEPTION_FILTER(WINAPI*)(LPTOP_LEVEL_EXCEPTION_FILTER);

    MiniDumpWriteDumpFn g_writeDump = nullptr;
    SetFilterFn g_origSetFilter = nullptr;
    LPTOP_LEVEL_EXCEPTION_FILTER g_next = nullptr;     // the filter the game (its CRT) set, called after the dump
    std::wstring g_dir;
    std::wstring g_prefix;
    volatile LONG g_crashed = 0;
    volatile bool g_leaving = false;
    void (*volatile g_then)() = nullptr;        // CrashDump::then

    struct Crash
    {
        EXCEPTION_POINTERS* info;
        DWORD threadId;
        const uintptr_t* stackEnd;
    };

    // A dump wants memory, and a game that ends for want of it has none: this is given back first.
    constexpr size_t kReserve = 6 << 20;
    void* g_reserve = nullptr;

    std::string narrow(const std::wstring& s)
    {
        std::string out;
        for (wchar_t c : s)
        {
            out += c < 0x80 ? static_cast<char>(c) : '?';
        }
        return out;
    }

    // "module+offset" of a code address.
    std::string where(const void* address)
    {
        HMODULE module = nullptr;
        wchar_t path[MAX_PATH] = {};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCWSTR>(address), &module) && GetModuleFileNameW(module, path, MAX_PATH))
        {
            const wchar_t* name = wcsrchr(path, L'\\');
            return Fmt::format("{}+{:x}", narrow(name ? name + 1 : path),
                reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module));
        }
        return Fmt::format("{}", address);
    }

    // What a C++ exception is, as the compiler writes it: ".?AVbad_alloc@std@@".
    const char* thrown(const EXCEPTION_RECORD& record)
    {
        __try
        {
            if (record.ExceptionCode != 0xE06D7363 || record.NumberParameters < 3 || !record.ExceptionInformation[2])
            {
                return "";
            }
            // ThrowInfo: attributes, destructor, compatibility, the types it can be caught as; each of these: properties, type_info.
            const auto* info = reinterpret_cast<const uint32_t*>(record.ExceptionInformation[2]);
            const auto* types = reinterpret_cast<const uint32_t*>(info[3]);
            const char* name = reinterpret_cast<const char*>(reinterpret_cast<const uint32_t*>(types[1])[1]) + 8;
            return strnlen(name, 200) < 200 ? name : "";
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return "";
        }
    }

    // The addresses on the crashed thread's stack that come after a call, nearest first: how it got there. Some may be left
    // from calls that are over.
    size_t callers(const uintptr_t* sp, const uintptr_t* end, const void** out, size_t room)
    {
        size_t n = 0;
        __try
        {
            uintptr_t from = 0, to = 0;
            for (; sp < end && n < room; ++sp)
            {
                const uintptr_t at = *sp;
                if (at < 0x10000)
                {
                    continue;
                }
                if (at < from || at >= to)
                {
                    MEMORY_BASIC_INFORMATION m;
                    if (!VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof(m)) || m.Type != MEM_IMAGE ||
                        !(m.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
                    {
                        continue;
                    }
                    from = reinterpret_cast<uintptr_t>(m.BaseAddress);
                    to = from + m.RegionSize;
                }
                const uint8_t* c = reinterpret_cast<const uint8_t*>(at);
                const auto call = [c, at, from](size_t length, uint8_t modrmMask, uint8_t modrm) {
                    return at - from >= length && c[-static_cast<ptrdiff_t>(length)] == 0xFF &&
                        (c[1 - static_cast<ptrdiff_t>(length)] & modrmMask) == modrm;
                };
                // call rel32; call [address]; call reg or [reg]; call [reg+8 bits]; call [reg+32 bits]
                if ((at - from >= 5 && c[-5] == 0xE8) || call(6, 0xFF, 0x15) || call(2, 0x38, 0x10) || call(3, 0xF8, 0x50) ||
                    call(6, 0xF8, 0x90))
                {
                    out[n++] = c;
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return n;
    }

    // Runs on its own thread: MiniDumpWriteDump wants the crashed thread stopped, and a stack overflow leaves
    // that thread no stack to call it from.
    DWORD WINAPI writeDump(void* param)
    {
        const Crash& crash = *static_cast<Crash*>(param);
        SYSTEMTIME t;
        GetLocalTime(&t);
        const std::wstring path = Fmt::format(L"{}\\{}-{:04}{:02}{:02}-{:02}{:02}{:02}.dmp", g_dir, g_prefix, t.wYear,
            t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        const DWORD full = MiniDumpWithFullMemory | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
            MiniDumpWithUnloadedModules;
        const DWORD small = MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
            MiniDumpWithUnloadedModules;
        bool written = false;
        HANDLE file = g_leaving ? INVALID_HANDLE_VALUE
            : CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION exception = {crash.threadId, crash.info, FALSE};
            written = g_writeDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                static_cast<MINIDUMP_TYPE>(Config::debug.crashDump >= 2 ? full : small), &exception, nullptr, nullptr);
            if (!written)     // only the stacks and the modules: that takes little memory
            {
                SetFilePointer(file, 0, nullptr, FILE_BEGIN);
                SetEndOfFile(file);
                written = g_writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal, &exception, nullptr, nullptr);
            }
            CloseHandle(file);
            if (!written)
            {
                DeleteFileW(path.c_str());
            }
        }
        // After the dump: the crashed thread may hold the log's lock.
        const EXCEPTION_RECORD& record = *crash.info->ExceptionRecord;
        LOG("CRASH{}: exception {:08x}{}{} at {} (thread {}); {} {}", g_leaving ? " after the game was left" : "", record.ExceptionCode,
            *thrown(record) ? " " : "", thrown(record), where(record.ExceptionAddress), crash.threadId,
            written ? "dump written to" : "no dump written to", narrow(path));
#ifdef _M_IX86
        const void* calls[40];
        const size_t n = callers(reinterpret_cast<const uintptr_t*>(crash.info->ContextRecord->Esp), crash.stackEnd, calls, std::size(calls));
        std::string list;
        for (size_t i = 0; i < n; ++i)
        {
            list += (i ? " < " : "") + where(calls[i]);
        }
        LOG("CRASH: from {}", list);
#endif
        return 0;
    }

    LONG WINAPI onCrash(EXCEPTION_POINTERS* info)
    {
        if (InterlockedExchange(&g_crashed, 1) == 0)
        {
            const NT_TIB* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
            Crash crash = {info, GetCurrentThreadId(), static_cast<const uintptr_t*>(tib->StackBase)};
            if (g_reserve)
            {
                VirtualFree(g_reserve, 0, MEM_RELEASE);
                g_reserve = nullptr;
            }
            if (HANDLE thread = CreateThread(nullptr, 256 << 10, &writeDump, &crash, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr))
            {
                WaitForSingleObject(thread, 60000);
                CloseHandle(thread);
            }
            else
            {
                writeDump(&crash);
            }
            if (void (*fn)() = g_then)
            {
                fn();
            }
        }
        return g_next ? g_next(info) : EXCEPTION_CONTINUE_SEARCH;
    }

    // Filters set after ours (the game's CRT sets one at startup) run after the dump instead of replacing it.
    LPTOP_LEVEL_EXCEPTION_FILTER WINAPI hookSetFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter)
    {
        return reinterpret_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(
            InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&g_next), reinterpret_cast<void*>(filter)));
    }
}

void CrashDump::then(void (*fn)())
{
    g_then = fn;
}

void CrashDump::leaving()
{
    g_leaving = true;
}

void CrashDump::install(const std::wstring& dir, const wchar_t* prefix)
{
    if (Config::debug.crashDump <= 0)
    {
        return;
    }
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    HMODULE dbghelp = LoadLibraryW((std::wstring(system) + L"\\dbghelp.dll").c_str());
    g_writeDump = dbghelp ? reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbghelp, "MiniDumpWriteDump")) : nullptr;
    if (!g_writeDump)
    {
        LOG("Crash dumps: dbghelp.dll's MiniDumpWriteDump not found");
        return;
    }
    g_dir = dir;
    g_prefix = prefix;
    g_reserve = VirtualAlloc(nullptr, kReserve, MEM_RESERVE, PAGE_NOACCESS);
    g_next = SetUnhandledExceptionFilter(&onCrash);
    g_origSetFilter = &SetUnhandledExceptionFilter;
    Patch::begin();
    Patch::hook(g_origSetFilter, &hookSetFilter, "SetUnhandledExceptionFilter");
    Patch::commit();
    LOG("Crash dumps: {} dumps to {}\\{}-*.dmp", Config::debug.crashDump >= 2 ? "full" : "small", narrow(dir), narrow(prefix));
}
