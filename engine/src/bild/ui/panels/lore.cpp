#include "ui/panels/facts.h"
#include "ui/panels/lore.h"
#include "ui/panels/words.h"
#include "ddrawrhi/anc.h"
#include "log.h"

namespace Panels::Lore
{
    namespace
    {
        constexpr const char* kSections[] = {"en", "it", "de", "fr", "es", "pl", "hu", "ru", "cz", "pt", "ja"};

        struct Known
        {
            std::unordered_map<int, Entry> skills;      // id * 16 + hero, 0: everybody
            std::unordered_map<int, Entry> arts;
        };
        Known g_known[std::size(kSections)];
        bool g_read = false;

        std::wstring wide(std::string_view s)
        {
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            std::wstring out(static_cast<size_t>(std::max(n, 0)), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
            return out;
        }

        std::string_view trim(std::string_view s)
        {
            const size_t from = s.find_first_not_of(" \t\r");
            return from == std::string_view::npos ? std::string_view() : s.substr(from, s.find_last_not_of(" \t\r") - from + 1);
        }

        int numberAt(std::string_view s, size_t& at)
        {
            int n = 0;
            for (; at < s.size() && s[at] >= '0' && s[at] <= '9'; ++at)
            {
                n = n * 10 + (s[at] - '0');
            }
            return n;
        }

        void line(Known* to, std::string_view s)
        {
            std::vector<std::string_view> parts;
            for (size_t from = 0;;)
            {
                const size_t bar = s.find('|', from);
                parts.push_back(trim(s.substr(from, bar == std::string_view::npos ? std::string_view::npos : bar - from)));
                if (bar == std::string_view::npos)
                {
                    break;
                }
                from = bar + 1;
            }
            const std::string_view key = parts[0];
            if (parts.size() < 2 || key.size() < 2 || !to)
            {
                return;
            }
            size_t at = 1;
            const int id = numberAt(key, at);
            if (key[0] == 's')
            {
                const bool one = at < key.size() && key[at] == '.';
                at += one;
                const int hero = one ? numberAt(key, at) : 0;
                Entry& e = to->skills[id * 16 + hero];
                (one ? e.tip : e.says) = wide(parts[1]);
                if (!one)
                {
                    e.brief = parts.size() > 2 ? wide(parts[2]) : std::wstring();
                }
            }
            else if (key[0] == 'a')
            {
                Entry& e = to->arts[id];
                e.says = wide(parts[1]);
                e.tip = parts.size() > 2 ? wide(parts[2]) : std::wstring();
                e.helped.clear();
                for (size_t p = 0; parts.size() > 3 && p < parts[3].size(); ++p)
                {
                    const size_t before = p;
                    const int skill = numberAt(parts[3], p);
                    if (p > before)
                    {
                        e.helped.push_back(skill);
                    }
                }
            }
        }

        // With the names the game has for them: without what is in brackets, and with a capital. A name it doesn't know leaves the whole word out.
        std::wstring named(const std::wstring& text, Source& source)
        {
            std::wstring out;
            for (size_t i = 0; i < text.size(); ++i)
            {
                const size_t end = text[i] == L'{' ? text.find(L'}', i) : std::wstring::npos;
                if (end == std::wstring::npos)
                {
                    out += text[i];
                    continue;
                }
                const int id = static_cast<int>(std::wcstol(text.c_str() + i + 2, nullptr, 10));
                std::wstring name = text[i + 1] == L'a' ? source.artName(id) : source.word(Game::SkillName + static_cast<uint32_t>(id));
                name.resize(std::min(name.size(), name.find_first_of(L"(/")));
                while (!name.empty() && name.back() == L' ')
                {
                    name.pop_back();
                }
                if (name.empty())
                {
                    return std::wstring();
                }
                CharUpperBuffW(name.data(), 1);
                out += name;
                i = end;
            }
            return out;
        }

        void read()
        {
            g_read = true;
            const std::wstring path = DDrawRhi::Anc::path(L"finestre.txt", L"ANCARIA_SPIEGAZIONI");
            const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            std::string all;
            if (file != INVALID_HANDLE_VALUE)
            {
                const DWORD size = GetFileSize(file, nullptr);
                DWORD got = 0;
                all.resize(size < 4u << 20 ? size : 0);
                all.resize(!all.empty() && ReadFile(file, all.data(), size, &got, nullptr) ? got : 0);
                CloseHandle(file);
            }
            if (all.empty())
            {
                LOG("Windows: no explanations (ancaria\\finestre.txt): the game's own texts instead");
                return;
            }
            Known* now = nullptr;
            const std::string_view s = all;
            for (size_t from = s.starts_with("\xEF\xBB\xBF") ? 3 : 0; from < s.size();)
            {
                size_t end = s.find('\n', from);
                end = end == std::string_view::npos ? s.size() : end;
                const std::string_view l = trim(s.substr(from, end - from));
                from = end + 1;
                if (l.size() >= 4 && l.front() == '[' && l.back() == ']')
                {
                    const auto found = std::find(std::begin(kSections), std::end(kSections), l.substr(1, l.size() - 2));
                    now = found == std::end(kSections) ? nullptr : &g_known[found - std::begin(kSections)];
                }
                else if (!l.empty() && l.front() != '#')
                {
                    line(now, l);
                }
            }
        }
    }

    const Entry* skill(Source& source, int id, int hero)
    {
        const int language = source.language();
        hero = hero == 7 ? 6 : hero;        // the Vampiress by night
        if (!g_read)
        {
            read();
        }
        if (language < 0 || language >= static_cast<int>(std::size(g_known)))
        {
            return nullptr;
        }
        // What is said to everybody and the word for this hero, together.
        static std::unordered_map<int, Entry> s_whole;
        const int key = (language * 1024 + id) * 16 + hero;
        const auto made = s_whole.find(key);
        if (made != s_whole.end())
        {
            return made->second.says.empty() ? nullptr : &made->second;
        }
        const auto& known = g_known[language].skills;
        Entry e;
        if (const auto all = known.find(id * 16); all != known.end())
        {
            e = all->second;
        }
        if (const auto one = known.find(id * 16 + hero); one != known.end())
        {
            e.tip = one->second.tip;
        }
        e.tip = named(e.tip, source);
        const Entry& kept = s_whole.emplace(key, std::move(e)).first->second;
        return kept.says.empty() ? nullptr : &kept;
    }

    const Entry* art(int language, int id)
    {
        if (!g_read)
        {
            read();
        }
        if (language < 0 || language >= static_cast<int>(std::size(g_known)))
        {
            return nullptr;
        }
        // Of two arts with one disc what is said of the one stands for the other as well.
        const auto& arts = g_known[language].arts;
        auto found = arts.find(id);
        found = found == arts.end() ? arts.find(pageArt(id)) : found;
        return found == arts.end() || found->second.says.empty() ? nullptr : &found->second;
    }
}
