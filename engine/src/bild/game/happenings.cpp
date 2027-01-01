// What goes on in the world and is no quest (happenings.h).
#include "game/happenings.h"
#include "controller/ui_nav.h"
#include "engine/sacred_addr.h"
#include "game/language.h"
#include "log.h"
#include "sig.h"
#include "ui/note.h"
#include "ui/panels/event_bar.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>

namespace
{
    constexpr DWORD kStays = 7000;
    Happenings::All g_all;

    struct Text                                 // the game's std::wstring
    {
        const wchar_t *begin, *end, *room;
    };
    Sacred::Thiscall<void(void* ui, uint32_t channel, uint32_t font, const Text* text, uint32_t color)> g_say{};
    const Sig::Entry kSigs[] = {
        {"cUI_Manager's message", "8B 44 24 10 8B 54 24 0C 50 8B 44 24 0C 52 8B 54 24 0C 50 52 81 C1 4C 01 00 00", 0, Sig::Take::Match, &g_say},    // 0075A770
    };
}

void Happenings::set(Which which, Happening what)
{
    g_all[static_cast<size_t>(which)] = std::move(what);
}

void Happenings::end(Which which, bool good)
{
    std::optional<Happening>& h = g_all[static_cast<size_t>(which)];
    if (h && h->end == Happening::End::Not)
    {
        h->end = good ? Happening::End::Good : Happening::End::Bad;
        h->endedAt = GetTickCount();
    }
}

void Happenings::clear(Which which)
{
    g_all[static_cast<size_t>(which)].reset();
}

const Happenings::All& Happenings::all()
{
    for (std::optional<Happening>& h : g_all)
    {
        if (h && h->end != Happening::End::Not && GetTickCount() - h->endedAt > kStays)
        {
            h.reset();
        }
    }
    return g_all;
}

bool Happenings::heard()
{
    return !UiState::exclusiveWindow() && !UiState::messageBox() && !UiNav::npcDialogOpen();
}

void Happenings::announce(const std::wstring& line, const char* aside)
{
    static const bool s_found = Sig::resolve(kSigs) == 0;
    LOG("News: {}", narrow(line));
    if (Panels::EventBar::tell(line, wide(aside)))
    {
        return;
    }
    const Text text = {line.data(), line.data() + line.size(), line.data() + line.size() + 1};
    if (s_found && Sacred::Addr::g_pUiManager.address && *Sacred::Addr::g_pUiManager)
    {
        g_say(*Sacred::Addr::g_pUiManager, 16, 3, &text, 0);
    }
    Note::show(aside, "", 5.5f, Note::kBelowTheGames);      // about as long as the game leaves its own there
}

std::wstring Happenings::wide(const char* text)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    std::wstring w(n > 0 ? static_cast<size_t>(n - 1) : 0, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, w.data(), n);
    return w;
}

std::string Happenings::narrow(const std::wstring& text)
{
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(std::max(n, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string Happenings::filled(const char* text, const std::vector<std::string>& with)
{
    std::string s = text;
    for (size_t n = 0; n < with.size(); ++n)
    {
        const std::string mark = "%" + std::to_string(n + 1);
        if (const size_t i = s.find(mark); i != std::string::npos)
        {
            s.replace(i, mark.size(), with[n]);
        }
    }
    return s;
}

std::string Happenings::large(uint32_t number)
{
    const int l = Language::ofOurs(Language::code());       // a comma in English and Japanese, a gap in French, Polish, Hungarian, Russian and Czech
    std::string s = std::to_string(number);
    for (size_t i = s.size(); i > 3; i -= 3)
    {
        s.insert(i - 3, l <= 0 || l == 10 ? "," : l == 3 || (l >= 5 && l <= 8) ? " " : ".");
    }
    return s;
}

double Happenings::chance(int day, uint32_t which)
{
    uint64_t h = static_cast<uint64_t>(day + 1) * 0x9E3779B97F4A7C15ull + which * 0xC2B2AE3D27D4EB4Full + 0x51A7C0DEull;
    h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
    return static_cast<double>((h ^ (h >> 31)) >> 32) / 4294967296.0;
}
