// What the quests give the hero to carry (quest_things.h).
#include "pch.h"
#include "game/quest_things.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/quest_log.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "sig.h"

#include <algorithm>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kNoName = 0xFFFFFFFFu;
    constexpr int kSettles = 150;               // frames of the world before anything is done in it
    constexpr uint32_t kHeroes = 17;            // the containers of this many belong to them: a hero's has the number of his own
    constexpr size_t kContainer = 0x1180;

    struct Thing
    {
        uint32_t type, name;                    // of Items.pak; a text of the game's
    };
    struct List                                 // what a container begins with
    {
        Thing *first, *end, *room;
    };

    // What is asked for at the end of a quest, and when it is due: once the first mark under the quest's number is there, which comes with it, until the second.
    struct Owed
    {
        const char* marks;
        int32_t quest, had, over;               // `over` below 0: until the quest is no more among the open ones
        Thing thing;
    };
    constexpr Owed kOwed[] = {
        {"402", 402, 2, 3, {6029, 6029}},       // the baccador's fruit
        {"601", 601, 2, 3, {6033, 6033}},       // the picture
        {"154", 154, 4, 5, {1749, 17630}},      // the sword
        {"204", 204, 2, -1, {4257, 17640}},     // the book
    };

    Global<uint8_t*> g_containers{};
    Thiscall<void(List* list, uint32_t type, uint32_t name, uint32_t tell)> g_give{};
    void(__fastcall* g_origGive)(List*, void*, uint32_t, uint32_t, uint32_t) = nullptr;

    const Sig::Entry kSigs[] = {
        {"a thing of a quest comes into its list", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 78 53 55 8B AC 24 90 00 00 00 56 8B F1 33 DB 57 66 83 BE 60 11 00 00 11",
            0, Sig::Take::Match, &g_give},                                                                                                      // 005D8280
        {"the containers", "64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 65", 9, Sig::Take::Abs32, &g_containers},                          // 00AD4448
    };

    struct
    {
        bool installed = false;
        const void* hero = nullptr;
        uint32_t loads = 0;                     // he may stand at the same address in the next world
        int frames = 0;
    } g;

    int nameless(List& list)
    {
        int found = 0;
        for (Thing* t = list.first; t && t < list.end; ++t)
        {
            if (!t->name)
            {
                t->name = kNoName;
                ++found;
            }
        }
        return found;
    }

    bool has(const List& list, const Thing& thing)
    {
        return std::any_of(list.first, list.end, [&](const Thing& t) { return t.type == thing.type || t.name == thing.name; });
    }

    void __fastcall hookGive(List* list, void* edx, uint32_t type, uint32_t name, uint32_t tell)
    {
        nameless(*list);
        const auto before = list->end - list->first;
        g_origGive(list, edx, type, name ? name : kNoName, tell);
        LOG("Quests: a thing of type {}, named {}, {}", type, static_cast<int32_t>(name), list->end - list->first > before ? "is carried along" : "was there already");
    }

    void restore(List& list)
    {
        const std::vector<QuestLog::Quest> open = QuestLog::open();
        for (const Owed& o : kOwed)
        {
            if (!has(list, o.thing) && GameScript::marked(o.marks, o.had) &&
                (o.over >= 0 ? !GameScript::marked(o.marks, o.over) : std::ranges::any_of(open, [&](const QuestLog::Quest& q) { return q.number == o.quest; })))
            {
                g_origGive(&list, nullptr, o.thing.type, o.thing.name, 0);
                LOG("Quests: what quest {} asks for had been lost, type {}: {}", o.quest, o.thing.type, has(list, o.thing) ? "he has it again" : "it could not be given back");
            }
        }
    }
}

void QuestThings::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Quests: the list of what they give to carry was not found in this build, it stays as it is");
        return;
    }
    Patch::begin();
    const bool ok = Patch::hook(g_origGive, g_give.address, &hookGive, "a thing of a quest comes into its list");
    g.installed = Patch::commit() && ok;
}

void QuestThings::frame()
{
    cObjectManager* const objects = g.installed ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!hero)
    {
        g.hero = nullptr;
        return;
    }
    if (const uint32_t loads = Resolution::loads(); hero != g.hero || loads != g.loads)
    {
        g.hero = hero;
        g.loads = loads;
        g.frames = 0;
    }
    if (g.frames > kSettles || ++g.frames != kSettles || hero->id >= kHeroes || !*g_containers)
    {
        return;
    }
    List& list = *reinterpret_cast<List*>(*g_containers + hero->id * kContainer);
    if (const int found = nameless(list))
    {
        LOG("Quests: {} of the {} things they gave him had no name, and kept out every other", found, list.end - list.first);
    }
    if (GameScript::there() && GameScript::alone())
    {
        restore(list);
    }
}
