#include "four_gb.h"

#include "diag/card_lost.h"
#include "fmt.h"

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace
{
    constexpr wchar_t kCopy[] = L"\\Sacred_LAA.exe";
    constexpr wchar_t kAnswer[] = L"ANCARIA_FOUR_GB";      // in the copy's environment: the event it answers with
    constexpr DWORD kFirstMoments = 60 * 1000;
    constexpr wchar_t kSince[] = L" [2]";       // ends the reason of versions that tell a fall of the graphics driver from one of the high addresses

    std::wstring iniOf(const std::wstring& gameDir) { return gameDir + L"\\SacredBild.ini"; }

    std::vector<uint8_t> read(const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        LARGE_INTEGER size = {};
        DWORD got = 0;
        std::vector<uint8_t> all;
        if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < 64 << 20)
        {
            all.resize(static_cast<size_t>(size.QuadPart));
            if (!ReadFile(file, all.data(), static_cast<DWORD>(all.size()), &got, nullptr) || got != all.size())
            {
                all.clear();
            }
        }
        CloseHandle(file);
        return all;
    }

    // Where the byte with the bit is in the file of a 32 bit program; 0: it is none.
    size_t markAt(const std::vector<uint8_t>& program)
    {
        if (program.size() < sizeof(IMAGE_DOS_HEADER))
        {
            return 0;
        }
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(program.data());
        const size_t at = static_cast<size_t>(dos->e_lfanew);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || at > program.size() || program.size() - at < sizeof(IMAGE_NT_HEADERS32))
        {
            return 0;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(program.data() + at);
        return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_I386
            ? at + offsetof(IMAGE_NT_HEADERS32, FileHeader) + offsetof(IMAGE_FILE_HEADER, Characteristics)
            : 0;
    }

    // A Sacred.exe that was changed since (another edition, a repair by Steam) is not passed over for an old copy.
    bool isCopy(const std::wstring& of, const std::wstring& path)
    {
        const std::vector<uint8_t> copy = read(path);
        std::vector<uint8_t> program = copy.empty() ? copy : read(of);
        const size_t at = markAt(program);
        if (!at || copy.size() != program.size())
        {
            return false;
        }
        program[at] |= IMAGE_FILE_LARGE_ADDRESS_AWARE;
        return program == copy;
    }

    // The codes a program ends with when it falls. Whoever ends it from outside gives others (1, -1).
    bool fell(DWORD code) { return (code & 0xF0000000) == 0xC0000000 || code == 0xE06D7363; }

    // The reason stays in the settings, with its date: the logs are of the last three times only, and a player writes later.
    std::string notAgain(const std::wstring& gameDir, const std::string& why)
    {
        SYSTEMTIME now = {};
        GetLocalTime(&now);
        const std::string said = Fmt::format("{:04}-{:02}-{:02} {:02}:{:02} {}", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, why);
        WritePrivateProfileStringW(L"Game", L"FourGB", L"0", iniOf(gameDir).c_str());
        WritePrivateProfileStringW(L"Game", L"FourGBWhy", (std::wstring(said.begin(), said.end()) + kSince).c_str(), iniOf(gameDir).c_str());
        return why + "; not tried again ([Game] FourGB=0)";
    }

    // Whether the settings say so. What an older version turned off by itself is tried once more: it blamed the high addresses for every fall.
    bool allowed(const std::wstring& gameDir)
    {
        const std::wstring ini = iniOf(gameDir);
        wchar_t why[256] = {};
        if (GetPrivateProfileIntW(L"Game", L"FourGB", 1, ini.c_str()) != 0)
        {
            return true;
        }
        if (!GetPrivateProfileStringW(L"Game", L"FourGBWhy", L"", why, static_cast<DWORD>(std::size(why)), ini.c_str()) || wcsstr(why, kSince + 1))
        {
            return false;
        }
        WritePrivateProfileStringW(L"Game", L"FourGB", L"1", ini.c_str());
        WritePrivateProfileStringW(L"Game", L"FourGBWhy", nullptr, ini.c_str());
        return true;
    }
}

bool FourGb::wanted(const std::wstring& gameDir)
{
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    BOOL on64 = FALSE;      // a Windows of 32 bits has no more to give
    if ((nt->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) || !IsWow64Process(GetCurrentProcess(), &on64) || !on64)
    {
        return false;
    }
    wchar_t program[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, program, MAX_PATH);
    const wchar_t* name = wcsrchr(program, L'\\');
    if (!n || n >= MAX_PATH || !name || _wcsicmp(name, L"\\Sacred.exe") != 0)      // the server, the settings, a program others made of it
    {
        return false;
    }
    const std::wstring copy = gameDir + kCopy;
    return GetFileAttributesW(copy.c_str()) != INVALID_FILE_ATTRIBUTES && allowed(gameDir) && isCopy(program, copy);
}

std::string FourGb::handOver(const std::wstring& gameDir)
{
    const std::wstring copy = gameDir + kCopy;
    const std::wstring name = L"Local\\SacraAncaria-FourGB-" + std::to_wstring(GetCurrentProcessId());
    const HANDLE answer = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    // Whoever ends this program from outside means the game; what the game itself starts (its server) is not held.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    const bool held = job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    STARTUPINFOW start = {};
    GetStartupInfoW(&start);
    start.lpReserved = nullptr;
    start.cbReserved2 = 0;
    start.lpReserved2 = nullptr;
    start.dwFlags &= ~STARTF_USESTDHANDLES;
    DWORD code = 0;
    std::string why;
    // The graphics driver's fall is not the high addresses': the copy starts again, and uses the card in another way (CardLost::startAfter).
    constexpr int kWays = 3;
    for (int way = 1; way == 1 || (way <= kWays && fell(code) && CardLost::driverFell(gameDir)); ++way)
    {
        PROCESS_INFORMATION game = {};
        std::wstring line = GetCommandLineW();      // CreateProcessW writes into it
        SetEnvironmentVariableW(kAnswer, name.c_str());
        BOOL started = FALSE;
        DWORD error = 0;
        for (int i = 0; answer && ResetEvent(answer) && !started && i < 10; ++i)      // the first time an antivirus may be reading the copy still
        {
            started = CreateProcessW(copy.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &start, &game);
            error = started ? 0 : GetLastError();
            if (error != ERROR_SHARING_VIOLATION && error != ERROR_ACCESS_DENIED)
            {
                break;
            }
            Sleep(200);
        }
        SetEnvironmentVariableW(kAnswer, nullptr);
        if (!started)
        {
            if (job)
            {
                CloseHandle(job);
            }
            return notAgain(gameDir, Fmt::format("Sacred_LAA.exe does not start: error {}", answer ? error : GetLastError()));
        }
        if (held)
        {
            AssignProcessToJobObject(job, game.hProcess);
        }
        AllowSetForegroundWindow(game.dwProcessId);
        ResumeThread(game.hThread);
        CloseHandle(game.hThread);

        const HANDLE both[] = {answer, game.hProcess};
        why = "ended before the game ran";
        if (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0)
        {
            SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));     // the memory is the game's
            const ULONGLONG began = GetTickCount64();
            WaitForSingleObject(game.hProcess, INFINITE);
            const ULONGLONG lasted = GetTickCount64() - began;
            GetExitCodeProcess(game.hProcess, &code);
            // A fall in the first moments: something of others in the game (an overlay, a mod) may not stand the high addresses. The game
            // goes on here with two gigabytes, and the player does not find one that no longer opens.
            if (!fell(code) || lasted > kFirstMoments)
            {
                TerminateProcess(GetCurrentProcess(), code);     // no library says goodbye: they never began, and the logs are the copy's
            }
            why = Fmt::format("fell {:.1f} s after its start", lasted / 1000.0);
        }
        GetExitCodeProcess(game.hProcess, &code);
        CloseHandle(game.hProcess);
    }
    CloseHandle(answer);
    if (job)
    {
        CloseHandle(job);
    }
    return notAgain(gameDir, Fmt::format("Sacred_LAA.exe {}, with {:#x}", why, code));
}

void FourGb::here()
{
    wchar_t name[96] = {};
    const DWORD n = GetEnvironmentVariableW(kAnswer, name, static_cast<DWORD>(std::size(name)));
    if (!n || n >= std::size(name))
    {
        return;
    }
    SetEnvironmentVariableW(kAnswer, nullptr);
    if (const HANDLE answer = OpenEventW(EVENT_MODIFY_STATE, FALSE, name))
    {
        SetEvent(answer);
        CloseHandle(answer);
    }
}
