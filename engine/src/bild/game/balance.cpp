// How dangerous the enemies are (balance.h).
#include "game/balance.h"
#include "display/resolution.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/game.h"
#include "sig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <iterator>
#include <span>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kHeroes = 16;                // the types up to that are heroes
    constexpr int kMax = 36;                        // from that level on a foe's blow counts in full
    constexpr float kFirst = 0.62f;                 // at level 1
    // The demons of Sakkara, the crab that hunts with its axes, the elder of the Styx, the black bear and the bloody one: twelve hundredths of the hero's health a second
    // and more, where others of their level take one or two (agenti\bilanciamento, 1/1/2027).
    constexpr uint16_t kTooHard[] = {94, 347, 360, 538, 600};
    constexpr float kHalf = 0.5f;

    // Bronze, silver, gold.
    constexpr uint32_t kThree = 3;
    constexpr std::array<float, kThree> kStrikes = {1.8f, 1.4f, 1.25f}, kStands = {1.25f, 1.1f, 1.0f};
    constexpr float kLearns = 1.25f, kGold = 1.25f, kMany = 1.25f;
    constexpr uint32_t kLuck = 50;

    // The game's tables have a row for each difficulty: silver, gold, platinum, niobium, one that nothing uses, bronze.
    constexpr std::array<size_t, kThree> kRow = {5, 0, 1};

    Global<float> g_health{}, g_learns{}, g_many{};
    Global<int32_t> g_gold{};
    Cdecl<float(const cCreature* striker, const cCreature* struck)> g_share{};
    Thiscall<void(void* stats, uint32_t a)> g_life{};
    const Sig::Entry kSigs[] = {
        {"how much of a foe's blow counts", "8B 44 24 04 56 85 C0 0F 84 ?? ?? ?? ?? 8B 48 0C BA 10 00 00 00 3B CA 0F 86", 0, Sig::Take::Match, &g_share},         // 0056A890
    };
    const Sig::Entry kHardSigs[] = {
        {"how much anybody stands", "83 EC 0C 56 57 8B F1 E8 ?? ?? ?? ?? 8B 4E 04 8B 40 14 33 D2 8A 51 39 3B D0 0F 85", 0, Sig::Take::Match, &g_life},            // 005658F0
        {"... by the difficulty", "D9 44 24 10 D8 0C 85 ?? ?? ?? ?? DA 8E 2C 01 00 00", 7, Sig::Take::Abs32, &g_health},                                          // 00AD4BB8
        {"what is learned by it", "83 F8 01 75 3B D9 05 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 8B C6 D8 C9", 7, Sig::Take::Abs32, &g_learns},                              // 00AD4C00
        {"how many there are", "DB 44 24 2C D8 0D ?? ?? ?? ?? EB 0A", 6, Sig::Take::Abs32, &g_many},                                                              // 00AD4E14
        {"how much gold lies about", "8B 0D ?? ?? ?? ?? 8B D6 66 8B 82 FE 03 00 00 8B 15", 2, Sig::Take::Abs32, &g_gold},                                         // 00AD4D3C
    };

    // A number of the game's tables: as the game has read it from its file, and as it is now.
    struct Number
    {
        void* at;
        bool whole;                         // no fraction
        float by;
        bool everywhere;                    // one for all difficulties: it is changed while one of the three is played
        bool known = false;
        uint32_t was = 0, is = 0;
    };
    std::array<Number, 9> g_numbers{};
    size_t g_count = 0;

    std::atomic<bool> g_even{false}, g_hard{false};
    std::atomic<uint32_t> g_difficulty{0};
    bool g_chosen = false;                  // for the world that is there
    uint32_t g_loads = ~0u;
    bool g_installed = false;

    void number(void* at, float by, bool whole = false, bool everywhere = false)
    {
        if (by != 1.0f)
        {
            g_numbers[g_count++] = {at, whole, by, everywhere};
        }
    }

    uint32_t times(uint32_t bits, const Number& n)
    {
        if (n.whole)
        {
            return static_cast<uint32_t>(static_cast<int32_t>(static_cast<float>(static_cast<int32_t>(bits)) * n.by + 0.5f));
        }
        return std::bit_cast<uint32_t>(std::bit_cast<float>(bits) * n.by);
    }

    // The tables as they are to be now: every frame, and before anybody is given his health, for they are filled while a world is loaded and before it is drawn.
    void settle()
    {
        static std::atomic_flag s_busy;
        if (!g_count || s_busy.test_and_set(std::memory_order_acquire))
        {
            return;
        }
        if (const uint32_t loads = Resolution::loads(); loads != g_loads)
        {
            g_loads = loads;
            g_chosen = Balance::canBeHard() && Config::game.hard;
        }
        g_difficulty = Creatures::difficulty();
        const bool three = g_difficulty < kThree, chosen = g_chosen && GameScript::alone(), hard = chosen && three;
        for (Number& n : std::span(g_numbers).first(g_count))
        {
            uint32_t now = 0;
            std::memcpy(&now, n.at, sizeof(now));
            if (!n.known || now != n.is)
            {
                n.was = now;                // the game has just read it
                n.known = true;
            }
            n.is = (n.everywhere ? hard : chosen) ? times(n.was, n) : n.was;
            if (n.is != now)
            {
                std::memcpy(n.at, &n.is, sizeof(n.is));
            }
        }
        if (hard != g_hard.exchange(hard))
        {
            LOG("Balance: the game is {}, difficulty {}", hard ? "hard" : "as it was", g_difficulty.load());
        }
        s_busy.clear(std::memory_order_release);
    }

    decltype(g_life)::Ptr g_origLife = nullptr;
    void __fastcall hookLife(void* stats, void* edx, uint32_t a)
    {
        settle();
        g_origLife(stats, edx, a);
    }

    // Below 1 it is a common foe of a level under 36 who strikes a hero.
    decltype(g_share)::Ptr g_origShare = nullptr;
    float __cdecl hookShare(const cCreature* striker, const cCreature* struck)
    {
        const float was = g_origShare(striker, struck);
        if (!(was < 1.0f) || !striker || !g_even.load(std::memory_order_relaxed))
        {
            return was;
        }
        const int level = std::clamp<int>(Creatures::at<uint16_t>(striker, Creatures::kLevel), 1, kMax);
        return kFirst + (1.0f - kFirst) * static_cast<float>(level - 1) / static_cast<float>(kMax - 1);
    }
}

bool Balance::wanted()
{
    return GameFiles::adds(Config::game.balance);
}

bool Balance::canBeHard()
{
    return GameFiles::adds(-1) || GameFiles::chooses();
}

bool Balance::hard() { return g_hard.load(std::memory_order_relaxed); }

float Balance::blow(const void* striker, const void* struck)
{
    if (!striker || !struck || static_cast<const cObject*>(struck)->type > kHeroes || static_cast<const cObject*>(striker)->type <= kHeroes)
    {
        return 1.0f;
    }
    const float fair = g_even.load(std::memory_order_relaxed) && std::ranges::find(kTooHard, static_cast<const cObject*>(striker)->type) != std::end(kTooHard) ? kHalf : 1.0f;
    return fair * (hard() ? kStrikes[std::min<size_t>(g_difficulty.load(std::memory_order_relaxed), kThree - 1)] : 1.0f);
}

uint32_t Balance::luck() { return hard() ? kLuck : 0; }

void Balance::install()
{
    if (Sig::resolve(kSigs) != 0 || !Patch::hook(g_origShare, g_share.address, &hookShare, "how much of a foe's blow counts"))
    {
        LOG("Balance: how much of a foe's blow counts was not found in this build, it leaps as it always did");
    }
    if (Sig::resolve(kHardSigs) != 0 || !Creatures::install() || !Creatures::knowsDifficulty())
    {
        LOG("Balance: the tables of the difficulties were not found in this build, the game can't be made hard");
        return;
    }
    for (size_t i = 0; i < kThree; ++i)
    {
        number(reinterpret_cast<float*>(g_health.address) + kRow[i], kStands[i]);
        number(reinterpret_cast<float*>(g_learns.address) + kRow[i], kLearns);
    }
    number(reinterpret_cast<float*>(g_many.address), kMany, false, true);
    number(reinterpret_cast<int32_t*>(g_gold.address), kGold, true, true);
    number(reinterpret_cast<int32_t*>(g_gold.address) + 1, kGold, true, true);
    g_installed = Patch::hook(g_origLife, g_life.address, &hookLife, "how much anybody stands");
    if (!g_installed)
    {
        g_count = 0;
    }
}

void Balance::frame()
{
    g_even = wanted() && GameScript::alone();
    settle();
}
