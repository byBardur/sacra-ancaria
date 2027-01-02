// The bosses that come back (returns.h). The two functions of the game's that are watched stand in docs/GearDrops.md and in src/gear/world/killstat.h.
#include "game/returns.h"
#include "game/arena.h"
#include "game/balance.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/bestiary.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>

namespace
{
    using namespace Sacred;
    using Returns::Lair;

    constexpr float kTile = 53.66563f;
    constexpr double kMinute = 2.5;             // seconds that one of the game's lasts
    constexpr double kAway = 90.0 * 60.0;       // seconds: so long he stays away
    constexpr float kNearby = 40.0f;            // tiles: two of a kind that lie so close are one
    constexpr float kOutOfSight = 48.0f;        // tiles: he does not appear before the hero's eyes
    constexpr size_t kMost = 40;
    constexpr DWORD kLooks = 500;               // milliseconds
    constexpr int kStingy = 65;                 // of a hundred unique things or pieces of a set so many are something else

    // The story's, by the numbers of their names, and the demon at its end by his type and place.
    constexpr uint32_t kOfTheStory[] = {17548, 17801, 17809, 17812, 17813, 17815};
    constexpr uint32_t kStoryDemon = 53, kStoryLast = 700;
    constexpr int kDemonColumn = 6063, kDemonRow = 2514;

    constexpr int kLanguages = 11;
    constexpr const char* kBack[kLanguages] = {"Back in its lair: ", "Di nuovo nella sua tana: ", "Zurück in seinem Bau: ", "De retour dans son antre : ", "De vuelta en su guarida: ",
        "Znów w swoim leżu: ", "Ismét a barlangjában: ", "Снова в своём логове: ", "Zpět ve svém doupěti: ", "De volta ao seu covil: ", "巣に戻った："};
    constexpr const char* kAside[kLanguages] = {"The world map shows where.", "La mappa del mondo mostra dove.", "Die Weltkarte zeigt, wo.", "La carte du monde montre où.",
        "El mapa del mundo muestra dónde.", "Mapa świata pokazuje gdzie.", "A világtérkép megmutatja, hol.", "Карта мира покажет, где.", "Mapa světa ukáže kde.",
        "O mapa do mundo mostra onde.", "場所は世界地図で分かる。"};

    constexpr size_t kNameText = 0x3C, kHome = 0x2B9, kSpot = 0x18;
#pragma pack(push, 1)
    struct Spot
    {
        uint16_t sector;
        uint16_t _02;
        int32_t x, y;
        uint8_t layer;
    };
#pragma pack(pop)
    static_assert(sizeof(Spot) == 13);

    // The game's count of what its hero has slain: the type first, last where that one was, sixteen words in all.
    Thiscall<void(void* counts, uint32_t type, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
        uint32_t, uint32_t, const Spot* at)> g_record{};
    Thiscall<int*(void* creature, int forced, uint32_t bonus, uint32_t survival, uint32_t killer)> g_loot{};
    Thiscall<uint32_t(void* types, uint32_t category, uint32_t level, uint32_t most, uint32_t mask, uint32_t hero, uint32_t a, uint32_t b, uint32_t quality)> g_pick{};
    Global<uint8_t*> g_types{};
    decltype(g_record)::Ptr g_origRecord = nullptr;
    decltype(g_loot)::Ptr g_origLoot = nullptr;
    decltype(g_pick)::Ptr g_origPick = nullptr;

    const Sig::Entry kSigs[] = {
        {"cKillStat_record", "83 EC 10 8B 44 24 18 53 55 8B E9 8B 5C 24 1C", 0, Sig::Take::Match, &g_record},                                  // 00424250
        {"a creature's things", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC D8 07 00 00", 0, Sig::Take::Match, &g_loot},  // 00559BF0
        {"cTypeManager picks", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 18 02 00 00", 0, Sig::Take::Match, &g_pick},   // 005C7FA0
        {"g_pTypeManager", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_types},                                  // 00AAB5E4
    };

    struct Slain
    {
        uint32_t type, name;
        Spot at;
    };

    struct
    {
        bool installed = false;
        const void* hero = nullptr;
        uint32_t loads = 0;
        DWORD looked = 0;
        std::vector<Lair> lairs;
        std::vector<int32_t> since;         // for each of them: the clock of the game when he was slain, in its minutes
        std::deque<Slain> slain;            // since the last look
        std::deque<int> back;               // to be told
        bool shown = false;                 // where the hero was last under the open sky
        int shownColumn = 0, shownRow = 0;
        double clock = -1.0;
    } g;
    bool g_poor = false;                    // what is picked now is for one who had it all before

    template <class T>
    T at(const void* object, size_t offset)
    {
        T value;
        std::memcpy(&value, static_cast<const uint8_t*>(object) + offset, sizeof(T));
        return value;
    }

    // The sheet of the world map: its land, not what the game keeps beyond its edges, the caves and the halls.
    bool onTheMap(int column, int row)
    {
        const float x = 0.35741f * static_cast<float>(column - row) + 1018.75f, y = 0.35794f * static_cast<float>(column + row) - 186.947f;
        return x > 40.0f && x < 2008.0f && y > 40.0f && y < 2776.0f;
    }

    bool bossOf(uint32_t type, int& beast)
    {
        const std::span<const Bestiary::Beast> all = Bestiary::all();
        beast = Bestiary::ofType(type);
        return beast >= 0 && all[static_cast<size_t>(beast)].boss;
    }

    double awayFor() { return (Config::debug.returns > 0.0f ? Config::debug.returns * 60.0 : kAway) / kMinute; }      // in the game's minutes

    // --- The savegame

    enum Field { What, Where, Since, Map, fields };         // four numbers for each

    std::string named(size_t i, int field) { return "ancaria_lair" + std::to_string(i / 10) + std::to_string(i % 10) + static_cast<char>('a' + field); }

    bool keep(size_t i)
    {
        const Lair& l = g.lairs[i];
        const int32_t what = l.type | std::min(l.times, 255) << 16 | (l.back ? 1 << 24 : 0) | (l.placed ? 1 << 25 : 0);
        const bool kept = GameScript::keep(named(i, Where).c_str(), l.column | l.row << 13 | l.layer << 26) && GameScript::keep(named(i, Since).c_str(), g.since[i]) &&
            GameScript::keep(named(i, Map).c_str(), l.mapColumn | l.mapRow << 13) && GameScript::keep(named(i, What).c_str(), what);
        if (!kept)
        {
            LOG("Returns: the savegame does not take {}", named(i, What));
        }
        return kept;
    }

    void readAll()
    {
        g.lairs.clear();
        g.since.clear();
        g.slain.clear();
        g.back.clear();
        for (size_t i = 0; i < kMost; ++i)
        {
            int32_t what = 0, where = 0, since = 0, map = 0;
            if (!GameScript::value(named(i, What).c_str(), what))
            {
                break;
            }
            GameScript::value(named(i, Where).c_str(), where);
            GameScript::value(named(i, Since).c_str(), since);
            GameScript::value(named(i, Map).c_str(), map);
            Lair l;
            l.type = static_cast<uint16_t>(what & 0xFFFF);
            l.times = what >> 16 & 0xFF;
            l.back = what >> 24 & 1;
            l.placed = what >> 25 & 1;
            l.column = where & 0x1FFF;
            l.row = where >> 13 & 0x1FFF;
            l.layer = where >> 26 & 0xF;
            l.mapColumn = map & 0x1FFF;
            l.mapRow = map >> 13 & 0x1FFF;
            int beast = -1;
            bossOf(l.type, beast);
            l.beast = beast;
            g.lairs.push_back(l);
            g.since.push_back(since);
        }
        if (!g.lairs.empty())
        {
            LOG("Returns: {} lairs in this savegame", g.lairs.size());
        }
    }

    // --- What the game does

    // Whoever hears of it is in the middle of the game's work with the dead one: it is only noted.
    void __fastcall hookRecord(void* self, void* edx, uint32_t type, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t h, uint32_t i, uint32_t j,
        uint32_t k, uint32_t l, uint32_t m, uint32_t n, uint32_t o, uint32_t p, const Spot* spot)
    {
        g_origRecord(self, edx, type, a, b, c, d, e, f, h, i, j, k, l, m, n, o, p, spot);
        int beast = -1;
        if (!spot || !bossOf(type, beast) || g.slain.size() > 32)
        {
            return;
        }
        const uint8_t* const him = reinterpret_cast<const uint8_t*>(spot) - kSpot;
        Slain s{type, 0, *spot};
        if (at<uint32_t>(him, offsetof(cObject, type)) == type)
        {
            s.name = at<uint32_t>(him, kNameText);
            // Where he was at home, if that is not far from where he fell.
            const Spot home = at<Spot>(him, kHome);
            if (std::hypot(static_cast<float>(home.x) - static_cast<float>(spot->x), static_cast<float>(home.y) - static_cast<float>(spot->y)) < 60.0f * kTile && home.x > 0 && home.y > 0)
            {
                s.at = home;
            }
        }
        g.slain.push_back(s);
    }

    // He who has come back at least once: what he carries is not what he had the first time.
    bool cameBack(const void* creature)
    {
        if (!creature || g.lairs.empty())
        {
            return false;
        }
        const uint32_t type = at<uint32_t>(creature, offsetof(cObject, type));
        const Spot home = at<Spot>(creature, kHome);
        return std::ranges::any_of(g.lairs, [&](const Lair& l) {
            return l.type == type && l.back && std::hypot(static_cast<float>(home.x) / kTile - static_cast<float>(l.column), static_cast<float>(home.y) / kTile - static_cast<float>(l.row)) < kNearby;
        });
    }

    int* __fastcall hookLoot(void* creature, void* edx, int forced, uint32_t bonus, uint32_t survival, uint32_t killer)
    {
        if (Arena::fights(creature))
        {
            return nullptr;             // they fight for gold (arena.h)
        }
        g_poor = cameBack(creature);
        int* const things = g_origLoot(creature, edx, forced, bonus + Balance::luck(), survival, killer);
        g_poor = false;
        return things;
    }

    constexpr uint32_t kUnique = 15, kRare = 13, kTypes = 0x7E60;

    uint32_t __fastcall hookPick(void* types, void* edx, uint32_t category, uint32_t level, uint32_t most, uint32_t mask, uint32_t hero, uint32_t a, uint32_t b, uint32_t quality)
    {
        const auto pick = [&](uint32_t how) { return g_origPick(types, edx, category, level, most, mask, hero, a, b, how); };
        if (!g_poor)
        {
            return pick(quality);
        }
        const auto ofASet = [](uint32_t type) { return type && type < kTypes && g_types.address && *g_types && (*g_types + type * 0x80)[0x23]; };
        const uint32_t type = pick(quality);
        if ((quality < kUnique && !ofASet(type)) || rand() % 100 >= kStingy)
        {
            return type;
        }
        for (int tries = 0; tries < 8; ++tries)
        {
            if (const uint32_t other = pick(std::min(quality, kRare)); other && !ofASet(other))
            {
                return other;
            }
        }
        return type;
    }

    // --- When and where

    bool ofTheStory(const Slain& s)
    {
        const float column = static_cast<float>(s.at.x) / kTile, row = static_cast<float>(s.at.y) / kTile;
        return s.type == kStoryLast || std::ranges::find(kOfTheStory, s.name) != std::end(kOfTheStory) ||
            (s.type == kStoryDemon && std::hypot(column - kDemonColumn, row - kDemonRow) < 120.0f);
    }

    void fell(const Slain& s, double clock)
    {
        if (ofTheStory(s))
        {
            LOG("Returns: type {} (name {}) is of the story, he does not come back", s.type, s.name);
            return;
        }
        const int column = static_cast<int>(static_cast<float>(s.at.x) / kTile), row = static_cast<int>(static_cast<float>(s.at.y) / kTile);
        auto it = std::ranges::find_if(g.lairs, [&](const Lair& l) {
            return l.type == s.type && std::hypot(static_cast<float>(l.column - column), static_cast<float>(l.row - row)) < kNearby;
        });
        if (it == g.lairs.end())
        {
            if (g.lairs.size() >= kMost)
            {
                return;
            }
            Lair l;
            l.type = static_cast<uint16_t>(s.type);
            bossOf(s.type, l.beast);
            l.column = column;
            l.row = row;
            l.layer = s.at.layer & 0xF;
            g.lairs.push_back(l);
            g.since.push_back(0);
            it = std::prev(g.lairs.end());
        }
        Lair& l = *it;
        ++l.times;
        l.back = false;
        if (onTheMap(l.column, l.row))
        {
            l.placed = true;
            l.mapColumn = l.column;
            l.mapRow = l.row;
        }
        else if (g.shown)
        {
            l.placed = true;
            l.mapColumn = g.shownColumn;
            l.mapRow = g.shownRow;
        }
        const size_t i = static_cast<size_t>(it - g.lairs.begin());
        g.since[i] = static_cast<int32_t>(clock);
        keep(i);
        LOG("Returns: type {} (name {}) at {} {} {} slain, time {}; on the map at {} {}", s.type, s.name, l.column, l.row, l.layer, l.times, l.mapColumn, l.mapRow);
    }

    bool comeBack(size_t i)
    {
        Lair& l = g.lairs[i];
        const bool made = GameScript::Line(GameScript::CreateNpc).text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, l.type)
            .tile(GameScript::Position, l.column, l.row, l.layer).number(GameScript::Level, 1000).alone(GameScript::Enemy).alone(GameScript::Attack).run();
        l.back = true;                      // also when he can't be made: not once more every half second
        keep(i);
        LOG("Returns: type {} is {} at {} {} {}", l.type, made ? "back" : "NOT made", l.column, l.row, l.layer);
        return made;
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }
}

const std::vector<Lair>& Returns::lairs()
{
    return g.lairs;
}

bool Returns::wanted()
{
    return GameFiles::adds(Config::render.returns);
}

void Returns::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Returns: what is needed was not found in this build, no boss comes back");
        return;
    }
    bool ok = Patch::hook(g_origRecord, g_record.address, &hookRecord, "cKillStat_record");
    ok = Patch::hook(g_origLoot, g_loot.address, &hookLoot, "a creature's things") && ok;
    ok = Patch::hook(g_origPick, g_pick.address, &hookPick, "cTypeManager picks") && ok;
    g.installed = ok;
}

void Returns::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = wanted() && GameScript::there() && GameScript::alone() ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    float minutes = 0.0f;
    int day = 0;
    if (!hero || !WorldLight::clock(minutes, day))
    {
        g.hero = nullptr;
        g.lairs.clear();
        g.since.clear();
        g.slain.clear();
        return;
    }
    const DWORD now = GetTickCount();
    const double clock = day * 1440.0 + minutes;
    // Another hero, or another savegame of his: the clock goes no other way than on, and never far at once.
    const uint32_t loads = Resolution::loads();
    const bool anew = g.hero != hero || g.loads != loads || clock < g.clock - 1.0 || clock > g.clock + 60.0;
    if (anew)
    {
        g.hero = hero;
        g.loads = loads;
        g.shown = false;
        readAll();
    }
    else if (g.slain.empty() && now - g.looked < kLooks)
    {
        return;
    }
    g.looked = now;
    g.clock = clock;
    const int column = static_cast<int>(static_cast<float>(hero->x) / kTile), row = static_cast<int>(static_cast<float>(hero->y) / kTile);
    if (onTheMap(column, row))
    {
        g.shown = true;
        g.shownColumn = column;
        g.shownRow = row;
    }
    while (!g.slain.empty())
    {
        const Slain s = g.slain.front();
        g.slain.pop_front();
        fell(s, clock);
    }
    for (size_t i = 0; i < g.lairs.size(); ++i)
    {
        Lair& l = g.lairs[i];
        if (l.back)
        {
            l.minutes = 0;
            continue;
        }
        const double left = g.since[i] + awayFor() - clock;
        l.minutes = static_cast<int>(std::ceil(std::max(left, 0.0) * kMinute / 60.0));
        if (left <= 0.0 && std::hypot(static_cast<float>(l.column - column), static_cast<float>(l.row - row)) > kOutOfSight && comeBack(i))
        {
            g.back.push_back(l.beast);
        }
    }
    if (!g.back.empty() && Happenings::heard())
    {
        const int l = language();
        Happenings::announce(Happenings::wide(kBack[l]) + Bestiary::name(g.back.front()), kAside[l]);
        g.back.pop_front();
    }
}
