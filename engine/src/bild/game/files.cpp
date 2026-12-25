#include "game/files.h"

#include <windows.h>
#include <cwchar>
#include <iterator>

std::string GameFiles::opened(const char* path)
{
    using AncariaPath = const char*(WINAPI*)(const char* name, char* buffer);
    static const AncariaPath ask = [] {
        constexpr wchar_t kName[] = L"version.dll";     // the game's, not the one of Windows that it loads itself
        wchar_t beside[MAX_PATH + std::size(kName)];
        const DWORD n = GetModuleFileNameW(nullptr, beside, MAX_PATH);
        wchar_t* const name = n && n < MAX_PATH ? std::wcsrchr(beside, L'\\') : nullptr;
        if (name)
        {
            std::wmemcpy(name + 1, kName, std::size(kName));
        }
        const HMODULE module = name ? GetModuleHandleW(beside) : nullptr;
        return module ? reinterpret_cast<AncariaPath>(GetProcAddress(module, "AncariaPath")) : nullptr;
    }();
    char buffer[MAX_PATH];
    return ask ? ask(path, buffer) : path;
}
