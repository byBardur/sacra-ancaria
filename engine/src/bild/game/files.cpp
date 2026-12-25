#include "game/files.h"

#include <windows.h>
#include <cwchar>
#include <iterator>
#include <string>

namespace
{
    using AncariaPath = const char*(WINAPI*)(const char* name, char* buffer);

    // `name` in the game's folder.
    std::wstring beside(const wchar_t* name)
    {
        wchar_t path[MAX_PATH];
        const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        wchar_t* const last = n && n < MAX_PATH ? std::wcsrchr(path, L'\\') : nullptr;
        return last ? std::wstring(path, last + 1) + name : std::wstring();
    }

    AncariaPath asks()
    {
        static const AncariaPath ask = [] {
            const std::wstring path = beside(L"version.dll");       // the game's, not the one of Windows that it loads itself
            const HMODULE module = path.empty() ? nullptr : GetModuleHandleW(path.c_str());
            return module ? reinterpret_cast<AncariaPath>(GetProcAddress(module, "AncariaPath")) : nullptr;
        }();
        return ask;
    }
}

std::string GameFiles::opened(const char* path)
{
    char buffer[MAX_PATH];
    return asks() ? asks()(path, buffer) : path;
}

bool GameFiles::newAncaria()
{
    static const bool on = [] {
        wchar_t mode[64] = L"";
        GetPrivateProfileStringW(L"motore", L"modalita", L"", mode, static_cast<DWORD>(std::size(mode)), beside(L"remaster\\sacred_motore.ini").c_str());
        return asks() && _wcsicmp(mode, L"nuova_ancaria") == 0;
    }();
    return on;
}
