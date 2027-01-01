#include "game/files.h"
#include "settings/config/debug.h"

#include <windows.h>
#include <cwchar>
#include <iterator>
#include <string>
#include <string_view>

namespace
{
    using AncariaPath = const char*(WINAPI*)(const char* name, char* buffer);
    using AncariaMode = const char*(WINAPI*)();

    // `name` in the game's folder.
    std::wstring beside(const wchar_t* name)
    {
        wchar_t path[MAX_PATH];
        const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        wchar_t* const last = n && n < MAX_PATH ? std::wcsrchr(path, L'\\') : nullptr;
        return last ? std::wstring(path, last + 1) + name : std::wstring();
    }

    FARPROC inVersionDll(const char* name)
    {
        const std::wstring path = beside(L"version.dll");       // the game's, not the one of Windows that it loads itself
        const HMODULE module = path.empty() ? nullptr : GetModuleHandleW(path.c_str());
        return module ? GetProcAddress(module, name) : nullptr;
    }

    AncariaPath asks()
    {
        static const auto ask = reinterpret_cast<AncariaPath>(inVersionDll("AncariaPath"));
        return ask;
    }

    // The way to play: vanilla (or nothing), vanilla_mod, nuova_ancaria, nuova_ancaria_mod. version.dll tells the one in force, which is Vanilla too when the folder of
    // the one the launcher wrote is missing: people and mounts of the new one must not come into a Vanilla world. What the launcher wrote counts while version.dll
    // hasn't chosen yet (this DLL can start first) and with one that doesn't tell.
    std::string_view way()
    {
        static const auto tells = reinterpret_cast<AncariaMode>(inVersionDll("AncariaMode"));
        if (const char* const inForce = tells ? tells() : nullptr)
        {
            return inForce;
        }
        static const std::string written = [] {
            char mode[64] = "";
            wchar_t wide[64] = L"";
            GetPrivateProfileStringW(L"motore", L"modalita", L"", wide, static_cast<DWORD>(std::size(wide)), beside(L"remaster\\sacred_motore.ini").c_str());
            WideCharToMultiByte(CP_ACP, 0, wide, -1, mode, static_cast<int>(sizeof(mode)) - 1, nullptr, nullptr);
            _strlwr_s(mode);
            return std::string(mode);
        }();
        return written;
    }
}

std::string GameFiles::opened(const char* path)
{
    char buffer[MAX_PATH];
    return asks() ? asks()(path, buffer) : path;
}

bool GameFiles::newAncaria()
{
    return asks() && way().starts_with("nuova_ancaria");
}

bool GameFiles::othersMods()
{
    return !asks() || way().ends_with("_mod");
}

bool GameFiles::chooses() { return othersMods() || Config::debug.choose; }

bool GameFiles::adds(int setting)
{
    return !chooses() ? newAncaria() : setting == 1 || setting == (newAncaria() ? -1 : 2);
}

int GameFiles::chosen(int setting, bool on)
{
    const bool there = newAncaria() ? on : setting == 1 || setting == -1, vanilla = newAncaria() ? setting == 1 || setting == 2 : on;
    return there ? vanilla ? 1 : -1 : vanilla ? 2 : 0;
}
