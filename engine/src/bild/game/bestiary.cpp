// What the hero has beaten, and what he knows of it (bestiary.h).
#include "pch.h"
#include "game/bestiary.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/arena.h"
#include "game/balance.h"
#include "game/files.h"
#include "game/invasions.h"
#include "game/language.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/ui.h"
#include "sig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <deque>
#include <string>

namespace
{
    using namespace Bestiary;
    using Sacred::cCreature;
    using Sacred::cObject;
    using Sacred::cObjectManager;

#include "game/bestiary.inc"

    constexpr uint32_t kCounted = 0x300;        // the game's table has room for so many types, 16 bytes each: the type, how many, the highest level
    constexpr DWORD kReads = 250;               // milliseconds
    constexpr size_t kMostNews = 6;

    // A chieftain the English texts have forgotten.
    constexpr uint16_t kChieftain = 146;
    constexpr const wchar_t* kChieftainNames[] = {L"Ice Elf Chieftain", L"Capo degli Elfi del Ghiaccio", L"Häuptling der Eiselfen", L"Chef elfe de glace", L"Jefe de los elfos de hielo",
        L"Wódz Lodowych Elfów", L"A jégelfek törzsfőnöke", L"Вождь ледяных эльфов", L"Náčelník ledových elfů", L"Chefe dos Elfos do Gelo", L"アイスエルフチーフテン"};

    // For every type which beast it is, -1: none.
    const std::array<int16_t, kCounted>& beasts()
    {
        static const std::array<int16_t, kCounted> s_of = [] {
            std::array<int16_t, kCounted> of;
            of.fill(-1);
            for (size_t i = 0; i < std::size(kBeasts); ++i)
            {
                for (size_t k = 0; k < kBeasts[i].count; ++k)
                {
                    of[kTypes[kBeasts[i].first + k]] = static_cast<int16_t>(i);
                }
            }
            return of;
        }();
        return s_of;
    }

    struct Counted
    {
        uint32_t type, slain;
        uint16_t level, _0A;
        uint32_t _0C;
    };
    static_assert(sizeof(Counted) == 16);

    bool read(uint32_t type, Counted& out)
    {
        if (Config::debug.known > 0 && type < kCounted && type % 11 != 5)
        {
            const uint32_t many = type * 2654435761u >> 12;
            out = {type, 1 + many % static_cast<uint32_t>(Config::debug.known), static_cast<uint16_t>(4 + many % 37), 0, 0};
            return true;
        }
        __try
        {
            const auto* const table = reinterpret_cast<const Counted*>(Sacred::Addr::killStatistics);
            if (!table || type >= kCounted)
            {
                return false;
            }
            out = table[type];
            return out.slain > 0 && out.slain < 10000000;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    struct
    {
        const void* hero = nullptr;
        DWORD read = 0;
        std::array<uint32_t, std::size(kBeasts)> slain{};
        std::deque<News> news;
        uint32_t version = 1;
    } g;

    // The pages he has looked at, a bit for each beast: numbers among the variables of the scripts, which the game keeps in the savegame.
    constexpr size_t kWords = (std::size(kBeasts) + 31) / 32;
    constexpr DWORD kComes = 1500;              // milliseconds of the world until its savegame is asked
    struct
    {
        std::array<std::atomic<uint32_t>, kWords> looked{};
        std::array<uint32_t, kWords> kept{};
        std::atomic<bool> known{false};
        uint32_t loads = 0;
        DWORD since = 0;
    } g_pages;

    void pages(bool anew, DWORD now)
    {
        if (const uint32_t loads = Resolution::loads(); anew || loads != g_pages.loads)
        {
            g_pages.loads = loads;
            g_pages.since = now;
            g_pages.known = false;
        }
        if (!GameScript::alone() || (!g_pages.known && now - g_pages.since < kComes))
        {
            return;
        }
        int fresh = 0;
        for (size_t w = 0; w < kWords; ++w)
        {
            const std::string name = "sa_book_" + std::to_string(w);
            if (!g_pages.known)
            {
                uint32_t knows = 0;
                for (size_t i = 32 * w; i < std::min(32 * w + 32, std::size(kBeasts)); ++i)
                {
                    knows |= g.slain[i] ? 1u << i % 32 : 0;
                }
                int32_t kept = 0;
                const bool there = GameScript::value(name.c_str(), kept);
                g_pages.looked[w] = there ? static_cast<uint32_t>(kept) : knows;
                g_pages.kept[w] = there ? static_cast<uint32_t>(kept) : ~knows;         // to be written down
                fresh += std::popcount(knows & ~g_pages.looked[w].load());
            }
            if (const uint32_t looked = g_pages.looked[w]; looked != g_pages.kept[w])
            {
                g_pages.kept[w] = looked;
                GameScript::keep(name.c_str(), static_cast<int32_t>(looked));
            }
        }
        if (!g_pages.known.exchange(true))
        {
            LOG("Bestiary: {} pages of the book he hasn't looked at yet", fresh);
        }
    }

    // Whose blows are stronger; null: nobody's. The game's fights ask on a thread of their own choosing.
    std::atomic<const void*> g_strikes{nullptr};

    // The end of the game's sum of what a blow does (0056DAA1): the damage, armor and all taken off, with a half added is cut to a whole number.
    uintptr_t g_cut = 0;            // the call that does it

    float __cdecl harder(const cObject* struck, const void* striker)
    {
        if (!striker || striker != g_strikes.load(std::memory_order_relaxed) || !struck || struck->type >= kCounted)
        {
            return 1.0f;
        }
        const int beast = beasts()[struck->type];
        return beast < 0 ? 1.0f : 1.0f + 0.01f * kHarder[rank(kBeasts[beast].boss, tally(beast).slain)];
    }

    int __cdecl whole(double damage, const cObject* struck, const void* striker)
    {
        const float more = harder(struck, striker) * Invasions::blow(striker, struck) * Balance::blow(striker, struck);
        const int all = static_cast<int>(damage * more), does = Arena::blow(striker, struck, all);
        if (Config::debug.uiTrace && (more != 1.0f || does != all || (struck && struck->type <= 16)))      // and whatever strikes a hero
        {
            LOG("Bestiary: a blow at type {} by type {}: {:.2f} by {:.3f} is {}", struck->type, striker ? static_cast<const cObject*>(striker)->type : 0, damage, more, does);
        }
        return does;
    }

    // edi holds the blow, with the one who is struck at +4; ebp who strikes; the damage is on top of the x87's stack. What this takes the place of leaves ecx alone.
    __declspec(naked) void wholeStub()
    {
        __asm
        {
            push ecx
            push ebp
            push dword ptr [edi + 4]
            sub esp, 8
            fstp qword ptr [esp]
            call whole
            add esp, 16
            pop ecx
            ret
        }
    }

    const Sig::Entry kSigs[] = {
        {"a blow's damage", "D9 44 24 30 D8 05 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B F0 8B 47 04 89 74 24 18 8B 48 10 51 8B 0D", 10, Sig::Take::Match, &g_cut},      // 0056DAAB
    };
}

std::span<const Beast> Bestiary::all()
{
    return kBeasts;
}

int Bestiary::ofType(uint32_t type)
{
    return type < kCounted ? beasts()[type] : -1;
}

std::wstring Bestiary::name(int beast)
{
    const uint16_t type = kTypes[kBeasts[beast].first];
    std::wstring s = Language::text(std::to_string(type).c_str());
    while (!s.empty() && s.back() == L' ')
    {
        s.pop_back();
    }
    if (type == kChieftain && s.size() < 5)     // "None", or nothing at all
    {
        s = kChieftainNames[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, static_cast<int>(std::size(kChieftainNames)) - 1)];
    }
    return s;
}

Tally Bestiary::tally(int beast)
{
    Tally t;
    for (size_t k = 0; k < kBeasts[beast].count; ++k)
    {
        if (Counted c; read(kTypes[kBeasts[beast].first + k], c))
        {
            t.slain += c.slain;
            t.level = std::max(t.level, c.level);
        }
    }
    return t;
}

bool Bestiary::wanted()
{
    return GameFiles::adds(Config::ui.bestiary);
}

void Bestiary::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Bestiary: the game's sum of a blow was not found in this build, what the hero knows makes him no stronger");
        return;
    }
    if (!Patch::redirectCall(g_cut, reinterpret_cast<const void*>(&wholeStub)))
    {
        LOG("Bestiary: the game's sum of a blow could not be reached");
    }
}

void Bestiary::frame()
{
    cObjectManager* const objects = wanted() ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    g_strikes = hero && GameScript::alone() ? hero : nullptr;
    if (!hero)
    {
        g.hero = nullptr;
        return;
    }
    const DWORD now = GetTickCount();
    const bool anew = g.hero != hero;
    if (!anew && now - g.read < kReads)
    {
        return;
    }
    g.read = now;
    g.hero = hero;
    if (anew)
    {
        g.news.clear();
        ++g.version;
    }
    for (int i = 0; i < static_cast<int>(std::size(kBeasts)); ++i)
    {
        const uint32_t slain = tally(i).slain, was = std::exchange(g.slain[i], slain);
        if (slain == was)
        {
            continue;
        }
        ++g.version;
        // A savegame that is loaded over another one has fewer, or many more at once.
        if (const int r = rank(kBeasts[i].boss, slain); !anew && slain > was && slain - was < 40 && r > rank(kBeasts[i].boss, was))
        {
            g.news.push_back({i, r});
            g_pages.looked[static_cast<size_t>(i) / 32] &= ~(1u << i % 32);
            if (g.news.size() > kMostNews)
            {
                g.news.pop_front();
            }
            LOG("Bestiary: {} of type {} beaten, rank {}", slain, kTypes[kBeasts[i].first], r);
        }
    }
    pages(anew, now);
}

bool Bestiary::fresh(int beast)
{
    const auto i = static_cast<size_t>(beast);
    return g_pages.known && i < std::size(kBeasts) && g.slain[i] && !(g_pages.looked[i / 32] >> i % 32 & 1u);
}

void Bestiary::looked(int beast)
{
    if (fresh(beast))
    {
        g_pages.looked[static_cast<size_t>(beast) / 32] |= 1u << beast % 32;
    }
}

bool Bestiary::news(News& out)
{
    if (g.news.empty())
    {
        return false;
    }
    out = g.news.front();
    g.news.pop_front();
    return true;
}

uint32_t Bestiary::version()
{
    return g.version;
}
