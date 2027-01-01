// The quests of the hero's log book (quest_log.h).
#include "game/quest_log.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "sacred/text.h"
#include "sig.h"

#include <cstddef>

namespace
{
    using namespace Sacred;

    struct Entry                                    // as the game keeps them, one after the other
    {
        int32_t kind, state, number;
        uint32_t flags;
        int32_t goal[2];                            // the first -1: the second is an object, else a tile
        int32_t place[2];                           // the tile, as it was when last asked for
        int32_t radius;
        uint32_t title, texts[10];
        uint32_t more[71];
        uint16_t chapter;
        uint16_t left[3];
    };
    static_assert(sizeof(Entry) == 0x174 && offsetof(Entry, title) == 0x24 && offsetof(Entry, texts) == 0x28 && offsetof(Entry, chapter) == 0x16C);

    constexpr int32_t kStory = 3;                   // of `kind`; 4: a side quest
    constexpr int32_t kSolved = 100, kFailed = 101; // of `state`; 1 and 2: open

    Global<Entry*> g_first{};                       // and after it the end of them
    Global<uint8_t> g_scripts{};                    // cScripts, which they belong to
    Thiscall<int32_t(void* scripts)> g_followed{}, g_story{};       // of this PC's player: an index; of the side quests, of the story
    Thiscall<void(void* scripts, int32_t index)> g_follow{};
    Thiscall<void(void* scripts, int32_t index)> g_place{};         // brings `place` up to date

    const Sig::Entry kSigs[] = {
        {"cScripts brings a quest's place up to date", "8B 15 ?? ?? ?? ?? A1 ?? ?? ?? ?? 2B D0 B8 C1 02 0B 2C F7 EA 83 EC 10 C1 FA 06 8B C2 56 8B 74 24 18", 0, Sig::Take::Match, &g_place},  // 004A6450
        {"the log book's quests", "8B 15 ?? ?? ?? ?? A1 ?? ?? ?? ?? 2B D0 B8 C1 02 0B 2C F7 EA 83 EC 10 C1 FA 06 8B C2 56 8B 74 24 18", 7, Sig::Take::Abs32, &g_first},                        // 00AAD3A4
        {"cScripts follows a quest", "56 8B F1 E8 ?? ?? ?? ?? 8B 40 14 83 F8 01 7C 05 83 F8 10 7E 14 8B 4C 24 08 B8 01 00 00 00 89 8C C6 A0 03 00 00 5E", 0, Sig::Take::Match, &g_follow},    // 0049DAB0
        {"cScripts' followed quest", "56 8B F1 E8 ?? ?? ?? ?? 8B 40 14 83 F8 01 7C 05 83 F8 10 7E 05 B8 01 00 00 00 8B 84 C6 A0 03 00 00 5E", 0, Sig::Take::Match, &g_followed},              // 0049DA50
        {"cScripts' quest of the story", "56 8B F1 E8 ?? ?? ?? ?? 8B 40 14 83 F8 01 7C 05 83 F8 10 7E 05 B8 01 00 00 00 8B 84 C6 9C 03 00 00 5E", 0, Sig::Take::Match, &g_story},             // 0049DA80
    };

    std::wstring text(uint32_t id)
    {
        cTextResources* const texts = id ? cTextResources::instance() : nullptr;
        const wchar_t* const* const found = texts ? texts->text(id) : nullptr;
        std::wstring s = found && *found ? std::wstring(*found) : std::wstring();
        for (wchar_t& c : s)
        {
            c = c == L'\n' || c == L'\r' || c == L'\t' ? L' ' : c;
        }
        const size_t from = s.find_first_not_of(L' ');
        return from == std::wstring::npos ? std::wstring() : s.substr(from, s.find_last_not_of(L' ') + 1 - from);
    }

    bool isStory(const Entry& q) { return q.kind == kStory; }
    bool isOver(const Entry& q) { return q.state == kSolved || q.state == kFailed; }

    // The first and the end of them; nullptr: there are none.
    const Entry* entries(const Entry*& end)
    {
        const Entry* const first = QuestLog::there() ? *reinterpret_cast<const Entry* const*>(g_first.address) : nullptr;
        end = first ? *reinterpret_cast<const Entry* const*>(g_first.address + 4) : nullptr;
        return end > first && end - first < 4096 ? first : nullptr;
    }
}

void QuestLog::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        g_first = {};
        LOG("Quests: the log book was not found in this build");
        return;
    }
    g_scripts.address = g_first.address - 0x424;
}

bool QuestLog::there()
{
    return g_first.address != 0;
}

std::vector<QuestLog::Quest> QuestLog::open()
{
    std::vector<Quest> all;
    const Entry* end = nullptr;
    const Entry* const first = entries(end);
    if (!first)
    {
        return all;
    }
    void* const scripts = reinterpret_cast<void*>(g_scripts.address);
    const int32_t followed = g_followed(scripts), story = g_story(scripts);
    for (const Entry* q = first; q != end; ++q)
    {
        if (isOver(*q) || !q->title)
        {
            continue;
        }
        Quest quest;
        quest.index = static_cast<int32_t>(q - first);
        quest.number = q->number;
        quest.kind = isStory(*q) ? Kind::Story : Kind::Side;
        quest.followed = quest.index == (quest.kind == Kind::Story ? story : followed);
        if (q->goal[0] || q->goal[1])
        {
            g_place(scripts, quest.index);
            quest.placed = q->place[0] > 0 && q->place[1] > 0;
            quest.column = q->place[0];
            quest.row = q->place[1];
        }
        quest.title = text(q->title);
        quest.goal = text(q->texts[0]);
        for (const uint32_t id : q->texts)
        {
            quest.now = id ? text(id) : quest.now;
        }
        if (!quest.title.empty())
        {
            all.push_back(std::move(quest));
        }
    }
    return all;
}

QuestLog::End QuestLog::ended(int32_t index, int32_t number)
{
    const Entry* end = nullptr;
    const Entry* const first = entries(end);
    const Entry* const q = first && index >= 0 && index < end - first && first[index].number == number ? first + index : nullptr;
    return !q || !isOver(*q) ? End::Not : q->state == kFailed ? End::Failed : End::Solved;
}

bool QuestLog::follow(int32_t index)
{
    const Entry* end = nullptr;
    const Entry* const first = entries(end);
    if (!first || index < 0 || index >= end - first || isOver(first[index]) || isStory(first[index]))
    {
        return false;
    }
    g_follow(reinterpret_cast<void*>(g_scripts.address), index);
    return true;
}
