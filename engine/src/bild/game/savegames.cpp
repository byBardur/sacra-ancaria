// The savegames there are (savegames.h).
#include "game/savegames.h"
#include "game/files.h"
#include "log.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>

namespace
{
    // The file: "AMS" and the version, how many parts it has, the hero's kind at 0x14, the world's date at 0x48 (year, month, day, hour, minute), the
    // PC's at 0x5C (year, month, day, day of week, hour, minute, second, ms; int32 each); at 0x100 the parts, 12 bytes each: kind, place, size.
    constexpr size_t kHeader = 0x100;
    constexpr uint8_t kVersion = 0x1B;                      // the game loads no other (ENG 0071CD8E)
    constexpr size_t kNetwork = 0x2C;                       // not 0: a network game's, which the game lists only there (ENG 0071E950)
    constexpr uint32_t kName = 0x83, kPicture = 0x93, kHero = 0xC3, kMostParts = 4096;
    constexpr int kFirstDay[3] = {1370, 2, 14}, kFirstHour = 8, kYears = 10;    // every hero's
    constexpr int kDayTakes = 60;                           // minutes at the game
    constexpr const char* kAutomatic[] = {"Autosave", "Salvataggio automatico", "Automatisch gespeichert", "Sauvegarde automatique", "Guardado autom\xE1tico",
        "Autosave", "Autosave", "Autosave", "Autosave", "Salvamento autom\xE1tico", "Autosave"};
    constexpr size_t kStay = 3;                             // of a hero's automatic ones
    // Two heroes of one class often have the name that the game proposed: as long as they are that many levels apart, each keeps his own three.
    constexpr int kSameHero = 5;

    struct Close
    {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };
    using File = std::unique_ptr<std::FILE, Close>;

    std::string utf8(const wchar_t* s, size_t n)
    {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, s, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
        std::string out(static_cast<size_t>(std::max(bytes, 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s, static_cast<int>(n), out.data(), bytes, nullptr, nullptr);
        return out;
    }

    std::string words(const char* s, size_t most, unsigned codePage)
    {
        wchar_t w[128];
        const int n = MultiByteToWideChar(codePage, 0, s, static_cast<int>(strnlen(s, most)), w, static_cast<int>(std::size(w)));
        std::string out = utf8(w, static_cast<size_t>(std::max(n, 0)));
        while (!out.empty() && out.back() == ' ')
        {
            out.pop_back();
        }
        // The game's own word for a savegame without a name ("<empty>", in its language).
        return out.size() > 2 && out.front() == '<' && out.back() == '>' ? std::string() : out;
    }

    template <class T, size_t N>
    std::array<T, N> values(const uint8_t* from)
    {
        std::array<T, N> v;
        std::memcpy(v.data(), from, sizeof(v));
        return v;
    }

    int64_t days(int year, int month, int day)
    {
        const SYSTEMTIME t = {static_cast<WORD>(year + 400), static_cast<WORD>(month), 0, static_cast<WORD>(day)};     // Windows' calendar begins in 1601
        FILETIME f = {};
        SystemTimeToFileTime(&t, &f);
        return static_cast<int64_t>((static_cast<uint64_t>(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 864000000000ull);
    }

    bool read(const std::string& path, unsigned codePage, Savegames::Save& s)
    {
        std::FILE* opened = nullptr;
        if (fopen_s(&opened, path.c_str(), "rb") != 0 || !opened)
        {
            return false;
        }
        const File f(opened);
        uint8_t head[kHeader];
        if (std::fread(head, 1, kHeader, f.get()) != kHeader || std::memcmp(head, "AMS", 3) != 0 || values<uint32_t, 1>(head + kNetwork)[0])
        {
            return false;
        }
        s.loads = head[3] == kVersion;
        const uint32_t parts = values<uint32_t, 1>(head + 4)[0];
        s.kind = values<uint32_t, 1>(head + 0x14)[0];
        if (const auto d = values<int32_t, 5>(head + 0x48); d[0] >= kFirstDay[0] && d[0] < kFirstDay[0] + kYears)
        {
            s.day = static_cast<int>(days(d[0], d[1], d[2]) - days(kFirstDay[0], kFirstDay[1], kFirstDay[2])) + 1;
            s.played = std::max(((s.day - 1) * 1440 + (d[3] - kFirstHour) * 60 + d[4]) * kDayTakes / 1440, 0);
        }
        const auto t = values<int32_t, 8>(head + 0x5C);
        const SYSTEMTIME when = {static_cast<WORD>(t[0]), static_cast<WORD>(t[1]), 0, static_cast<WORD>(t[2]), static_cast<WORD>(t[4]), static_cast<WORD>(t[5]),
            static_cast<WORD>(t[6]), static_cast<WORD>(t[7])};
        FILETIME saved = {};
        if (t[0] < 2004 || !SystemTimeToFileTime(&when, &saved))    // old ones don't say it: the file's own
        {
            WIN32_FILE_ATTRIBUTE_DATA data = {};
            GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data);
            FileTimeToLocalFileTime(&data.ftLastWriteTime, &saved);
        }
        s.saved = static_cast<uint64_t>(saved.dwHighDateTime) << 32 | saved.dwLowDateTime;
        if (!parts || parts > kMostParts)
        {
            s.whole = s.loads = false;
            return true;
        }
        std::vector<std::array<uint32_t, 3>> table(parts);
        table.resize(std::fread(table.data(), 12, parts, f.get()));
        std::fseek(f.get(), 0, SEEK_END);
        const auto end = static_cast<uint32_t>(std::max(std::ftell(f.get()), 0L));
        s.whole = table.size() == parts && std::all_of(table.begin(), table.end(), [end](const auto& p) { return !p[0] || p[1] < end; });
        const auto part = [&](uint32_t kind, void* to, size_t most) -> size_t {
            const auto p = std::find_if(table.begin(), table.end(), [kind](const auto& one) { return one[0] == kind; });
            return p == table.end() || std::fseek(f.get(), static_cast<long>((*p)[1]), SEEK_SET) != 0 ? 0 : std::fread(to, 1, std::min<size_t>(most, (*p)[2]), f.get());
        };
        char name[64] = {};
        part(kName, name, sizeof(name) - 1);
        s.name = words(name, sizeof(name) - 1, codePage);
        s.automatic = s.number >= Savegames::kAuto && s.number <= Savegames::kAutoLast &&
            std::any_of(std::begin(kAutomatic), std::end(kAutomatic), [&](const char* own) { return std::strcmp(own, name) == 0; });
        uint8_t hero[0x50] = {};
        if (part(kHero, hero, sizeof(hero)) == sizeof(hero))        // his level, his kind, his name (UTF-16)
        {
            s.level = values<uint32_t, 1>(hero)[0];
            s.kind = values<uint32_t, 1>(hero + 4)[0];
            const auto letters = values<wchar_t, 32>(hero + 8);
            s.hero = utf8(letters.data(), wcsnlen(letters.data(), letters.size()));
        }
        else
        {
            s.whole = false;
        }
        s.loads = s.loads && s.whole;
        std::vector<uint16_t> picture(size_t{Savegames::kWide} * Savegames::kHigh);
        if (part(kPicture, picture.data(), picture.size() * 2) == picture.size() * 2 &&
            std::any_of(picture.begin(), picture.end(), [](uint16_t p) { return p & 0x0EEE; }))
        {
            s.picture.reserve(picture.size());
            for (const uint16_t p : picture)
            {
                s.picture.push_back(0xFF000000u | (p >> 8 & 15) * 0x110000u | (p >> 4 & 15) * 0x1100u | (p & 15) * 0x11u);
            }
        }
        return true;
    }

    // Where they are: each of the launcher's ways to play has a folder of its own for them.
    std::string folder()
    {
        const std::string one = GameFiles::opened("Save\\GAME01.PAK");
        return one.substr(0, one.find_last_of("\\/") + 1);
    }

    std::string fileOf(uint32_t number)
    {
        char name[32];
        std::snprintf(name, sizeof(name), "GAME%02u.PAK", number);
        return folder() + name;
    }

    bool toTheBin(const std::string& file)
    {
        char full[MAX_PATH + 2] = {};               // two zeros at the end
        // Longer than MAX_PATH it is left empty, and nobody should ask Windows to delete that.
        if (const DWORD n = GetFullPathNameA(file.c_str(), MAX_PATH, full, nullptr); !n || n >= MAX_PATH)
        {
            return false;
        }
        SetFileAttributesA(full, FILE_ATTRIBUTE_NORMAL);
        SHFILEOPSTRUCTA what = {};
        what.wFunc = FO_DELETE;
        what.pFrom = full;
        what.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        int failed = 0;
        bool gone = false;
        for (int i = 0; !gone && i < 5; ++i)        // whoever reads the list, or a virus scanner, may hold it for a moment
        {
            Sleep(i ? 100 : 0);
            failed = SHFileOperationA(&what);
            gone = GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES;
        }
        LOG("Savegames: {} {} ({})", file.substr(file.find_last_of("\\/") + 1), gone ? "is in the recycle bin" : "could not be deleted", failed);
        return gone;
    }

    // The recycle bin wants COM, which not every thread has.
    void aside(std::string file, std::function<void(bool)> then)
    {
        std::thread([file = std::move(file), then = std::move(then)] {
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
            const bool gone = toTheBin(file);
            if (com)
            {
                CoUninitialize();
            }
            if (then)
            {
                then(gone);
            }
        }).detach();
    }
}

unsigned Savegames::codePage(int language)
{
    constexpr unsigned kPages[] = {1252, 1252, 1252, 1252, 1252, 1250, 1250, 1251, 1250, 1252, 932};
    return language >= 0 && language < static_cast<int>(std::size(kPages)) ? kPages[language] : 1252;
}

std::vector<Savegames::Save> Savegames::read(unsigned codePage)
{
    std::vector<Save> all;
    const ULONGLONG began = GetTickCount64();
    WIN32_FIND_DATAA found;
    const std::string where = folder();
    const HANDLE h = FindFirstFileA((where + "GAME*.PAK").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE)
    {
        return all;
    }
    do
    {
        // GAME and nothing but digits, as the game lists them.
        const std::string name = found.cFileName;
        const std::string digits = name.size() > 8 ? name.substr(4, name.size() - 8) : std::string();
        if (digits.empty() || digits.size() > 5 || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
        {
            continue;
        }
        Save s;
        s.number = static_cast<uint32_t>(std::atoi(digits.c_str()));
        if (fileOf(s.number) == where + name || _stricmp(fileOf(s.number).c_str(), (where + name).c_str()) == 0)
        {
            if (::read(where + name, codePage, s))
            {
                all.push_back(std::move(s));
            }
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
    std::stable_sort(all.begin(), all.end(), [](const Save& a, const Save& b) { return a.saved > b.saved; });
    LOG("Savegames: {} read in {} ms", all.size(), GetTickCount64() - began);
    return all;
}

const char* Savegames::automaticName(int language)
{
    return kAutomatic[language >= 0 && language < static_cast<int>(std::size(kAutomatic)) ? language : 0];
}

void Savegames::tidyAside(uint32_t newest, std::function<void(uint32_t)> then)
{
    std::thread([newest, then = std::move(then)] {
        std::vector<Save> own;
        uint32_t others = 0;
        for (uint32_t n = kAuto; n <= kAutoLast; ++n)
        {
            Save s;
            s.number = n;
            if (::read(fileOf(n), 1252, s) && s.automatic)
            {
                own.push_back(std::move(s));
            }
            else if (GetFileAttributesA(fileOf(n).c_str()) != INVALID_FILE_ATTRIBUTES)
            {
                others |= 1u << (n - kAuto);
            }
        }
        if (const auto made = std::find_if(own.begin(), own.end(), [newest](const Save& s) { return s.number == newest; }); made != own.end() && made->whole)
        {
            std::vector<const Save*> his;
            for (const Save& s : own)
            {
                if (s.number != newest && s.kind == made->kind && s.hero == made->hero && std::abs(static_cast<int>(s.level) - static_cast<int>(made->level)) <= kSameHero)
                {
                    his.push_back(&s);
                }
            }
            std::stable_sort(his.begin(), his.end(), [](const Save* a, const Save* b) { return a->saved > b->saved; });
            for (size_t i = kStay - 1; i < his.size(); ++i)
            {
                const bool gone = DeleteFileA(fileOf(his[i]->number).c_str()) != 0;
                LOG("Savegames: GAME{:02}.PAK, an older automatic one of the same hero, {}", his[i]->number, gone ? "is gone" : "could not be deleted");
            }
        }
        if (then)
        {
            then(others);
        }
    }).detach();
}

bool Savegames::written(uint32_t number, uint64_t since)
{
    constexpr uint32_t kPacked = 0xBAADC0DE;                // a part that begins so says how long it is packed, and has 32 bytes before that
    constexpr uint64_t kCoarse = 20000000;                  // two seconds: so exact is the time of a file on some disks
    const std::string path = fileOf(number);
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    std::FILE* opened = nullptr;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data) ||
        (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime) + kCoarse < since ||
        fopen_s(&opened, path.c_str(), "rb") != 0 || !opened)
    {
        return false;
    }
    const File f(opened);
    uint8_t head[kHeader];
    if (std::fread(head, 1, kHeader, f.get()) != kHeader || std::memcmp(head, "AMS", 3) != 0)
    {
        return false;
    }
    const uint32_t parts = values<uint32_t, 1>(head + 4)[0];
    std::vector<std::array<uint32_t, 3>> table(parts <= kMostParts ? parts : 0);
    if (table.empty() || std::fread(table.data(), 12, parts, f.get()) != parts)
    {
        return false;
    }
    const auto last = *std::max_element(table.begin(), table.end(), [](const auto& a, const auto& b) { return (a[0] ? a[1] : 0) < (b[0] ? b[1] : 0); });
    uint32_t begins[2] = {};
    if (std::fseek(f.get(), static_cast<long>(last[1]), SEEK_SET) != 0 || std::fread(begins, 4, 2, f.get()) != 2)
    {
        return false;
    }
    return data.nFileSizeLow >= last[1] + (begins[0] == kPacked ? 32 + begins[1] : last[2]);
}

void Savegames::eraseAside(uint32_t number, std::function<void(bool)> then) { aside(fileOf(number), std::move(then)); }

void Savegames::eraseHeroAside(int place, std::function<void(bool)> then)
{
    char name[32];
    std::snprintf(name, sizeof(name), "HERO%02d.PAX", place);
    aside(folder() + name, std::move(then));
}

bool Savegames::erase(uint32_t number) { return toTheBin(fileOf(number)); }
