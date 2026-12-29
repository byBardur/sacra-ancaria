// The quest nobody could begin (lost_quest.h).
#include "game/lost_quest.h"
#include "game/doors.h"
#include "game/script.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/object.h"
#include "sig.h"

#include <cstddef>
#include <cstdint>

namespace
{
    using namespace Sacred;

    constexpr int32_t kGold = 7600;
    constexpr uint32_t kBegun = 1;
    constexpr int kSettles = 150;               // frames of the world before anything is done in it

    struct Quest                                // as the game keeps them, one after the other
    {
        int32_t number;
        char name[256];
        int32_t functions[7];
        uint32_t state;
    };
    static_assert(sizeof(Quest) == 0x124 && offsetof(Quest, state) == 0x120);

    Global<Quest*> g_first{};                   // and after it the end of them

    // Where the interpreter looks for the number of a SetUpQuest: mov ecx, [end]; mov edi, [first]; ... idiv by 0x124.
    const Sig::Entry kSigs[] = {
        {"cScripts' quests", "8B 0D ?? ?? ?? ?? 8B 3D ?? ?? ?? ?? 2B CF B8 1D 38 70 E0 F7 E9 03 D1 8B 9D", 8, Sig::Take::Abs32, &g_first},     // 00AABF18
    };

    struct
    {
        bool installed = false;
        const void* hero = nullptr;
        const Quest* quests = nullptr;
        int frames = 0;
    } g;
}

void LostQuest::install()
{
    g.installed = GameScript::there() && Sig::resolve(kSigs) == 0;
}

void LostQuest::frame()
{
    cObjectManager* const objects = g.installed ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!hero)
    {
        g.hero = nullptr;
        return;
    }
    const Quest* const first = *reinterpret_cast<Quest* const*>(g_first.address);
    if (hero != g.hero || first != g.quests)
    {
        // Another game: a new one, or one that was loaded.
        g.hero = hero;
        g.quests = first;
        g.frames = 0;
    }
    if (g.frames > kSettles || ++g.frames != kSettles || !Doors::wanted() || !GameScript::alone())
    {
        return;
    }
    const Quest* const end = *reinterpret_cast<Quest* const*>(g_first.address + 4);
    for (const Quest* q = first; q && q < end; ++q)
    {
        if (q->number == kGold && !(q->state & kBegun))
        {
            const bool done = GameScript::Line(GameScript::SetUpQuest).number(GameScript::Number, kGold).run();
            LOG("Quests: the sovereign's gold {}", done && (q->state & kBegun) ? "waits to be found" : "could not be laid out");
        }
    }
}
