// The people of the towns, again (garrison.h).
#include "game/garrison.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/invasions.h"
#include "game/script.h"
#include "log.h"
#include "render/world_light.h"
#include "sacred/engine.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace Sacred;
using namespace Creatures;

namespace
{
    constexpr double kAfter = 240.0;            // of the game's minutes: ten of play
    constexpr double kRelief = 36.0;            // ... a minute and a half: a soldier's, as long as they fight for the town
    constexpr double kSettles = 6.0;            // seconds a part of the world is there before anybody is missed
    constexpr float kHomeIs = 1.6f;             // tiles between the place of the script and the home of who came of it
    constexpr int kSector = 64;                 // tiles; the game has the nine around the hero
    constexpr size_t kTypes = 1024;             // of creatures

    // One line of the scripts: somebody who lives in a town.
    struct Post
    {
        int column = 0, row = 0;
        uint32_t type = 0;
        bool begins = false;                    // it stands in the function Sector...Init, not in ...Enter
        bool first = false;                     // ... or among what every game begins with
        bool soldier = false;
        std::vector<uint8_t> line;
        size_t placeAt = 0, exactAt = 0;        // in it: the tile, and the place in units of the world; 0: it has none
        std::array<uint8_t, 13> home{};         // of the one who stood here last

        bool seen = false;                      // alive, since the game was started
        double fell = -1.0;                     // the game's minute; less than 0: nobody saw it
        double made = -1.0;                     // seconds: when the last one was made here
        bool never = false;                     // whoever was made was not found again: better nobody than a crowd
        bool here = false;
        uint32_t body = 0;                      // who lies there dead, and has been counted
    };

    struct
    {
        bool installed = false;
        std::atomic<bool> read = false;
        std::vector<Post> posts;
        std::unordered_map<int, std::vector<size_t>> of;        // a part of the world -> its posts
        std::map<int, double> there;                            // the parts the game has now -> since when
        double looked = 0.0, told = 0.0;
        int came = 0;
    } g;

    constexpr int key(int sectorColumn, int sectorRow) { return sectorColumn * 1000 + sectorRow; }

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    // ---- What the scripts say

    std::vector<uint8_t> file(const char* name)
    {
        std::ifstream in(GameFiles::opened((std::string("bin\\TYPE_NPC_SERAPHIM\\") + name).c_str()), std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    uint32_t word(const std::vector<uint8_t>& b, size_t at)
    {
        uint32_t w = 0;
        if (at + 4 <= b.size())
        {
            std::memcpy(&w, b.data() + at, 4);
        }
        return w;
    }

    struct Said
    {
        bool whole = false;                     // nothing in it is unknown here
        bool soldier = false, lives = false, foe = false, exact = false, placed = false, named = false, friendly = false;
        int column = 0, row = 0, group = 0;
        size_t placeAt = 0, exactAt = 0;
        uint32_t type = 0;
        std::string at, name;                   // a place by its name; a name of its own
        std::vector<int32_t> numbers;
    };

    // From behind the command and the length on. The labels are those of script.h; what each has behind it is in docs/RE_NOTES.md, "Scripts".
    Said understand(const std::vector<uint8_t>& b, size_t at, size_t end)
    {
        Said s;
        const auto text = [&] {
            const size_t from = at;
            while (at < end && b[at])
            {
                ++at;
            }
            return std::string(b.begin() + static_cast<ptrdiff_t>(from), b.begin() + static_cast<ptrdiff_t>(at++));
        };
        while (at < end)
        {
            const uint8_t label = b[at++];
            switch (label)
            {
            case GameScript::Name:
                s.name = text();
                s.named = s.name != "NON_UNIQUE";
                break;
            case GameScript::Type:
                s.type = s.type ? s.type : word(b, at);
                at += 4;
                break;
            case GameScript::Direction:
                at += 2;
                break;
            case GameScript::Position:
                if (word(b, at) == 0xFFFFFFFE)
                {
                    at += 4;
                    s.at = text();
                }
                else
                {
                    s.column = static_cast<int>(word(b, at));
                    s.row = static_cast<int>(word(b, at + 4));
                    s.placed = true;
                    s.placeAt = at;
                    at += 12;
                }
                break;
            case GameScript::Number:
                s.numbers.push_back(static_cast<int32_t>(word(b, at)));
                at += 4;
                break;
            case 17:                            // a group
                s.group = static_cast<int>(word(b, at));
                at += 4;
                break;
            case GameScript::Level:
                at += 4;
                break;
            case 32:                            // the place in units of the world
                s.exact = true;
                s.exactAt = at;
                at += 12;
                break;
            case GameScript::Enemy:
            case GameScript::Attack:
                s.foe = true;
                break;
            case GameScript::Friend:
                s.friendly = true;
                break;
            case GameScript::Soldier:
                s.soldier = s.lives = true;
                break;
            case 35:                            // a smith, a merchant, a master
            case 36:
            case 37:
            case GameScript::Farmer:
            case GameScript::Townsman:
                s.lives = true;
                break;
            default:
                return s;
            }
        }
        s.whole = at == end;
        return s;
    }

    void add(const std::vector<uint8_t>& from, size_t at, size_t size, const Said& s, bool begins, bool first)
    {
        Post p;
        p.column = s.column;
        p.row = s.row;
        p.type = s.type;
        p.begins = begins;
        p.first = first;
        p.soldier = s.soldier;
        p.placeAt = s.placeAt > at ? s.placeAt - at : 0;
        p.exactAt = s.exactAt > at ? s.exactAt - at : 0;
        p.line.assign(from.begin() + static_cast<ptrdiff_t>(at), from.begin() + static_cast<ptrdiff_t>(at + size));
        g.of[key(p.column / kSector, p.row / kSector)].push_back(g.posts.size());
        g.posts.push_back(std::move(p));
    }

    // The towns are the same for every hero. What an editor put there stands in the functions of the 64 x 64 tiles they lie in, with the place to the unit.
    void readTowns()
    {
        const std::vector<uint8_t> list = file("Vectoren.bin"), code = file("FunkCode.bin"), start = file("StartCode.bin");
        const uint32_t functions = word(list, 0);
        for (uint32_t i = 0; i < functions && 4 + 84 * (static_cast<size_t>(i) + 1) <= list.size(); ++i)
        {
            const size_t entry = 4 + 84 * static_cast<size_t>(i);
            const std::string name(reinterpret_cast<const char*>(list.data() + entry), strnlen(reinterpret_cast<const char*>(list.data() + entry), 64));
            const bool begins = name.ends_with("Init");
            if (!name.starts_with("Sector") || (!begins && !name.ends_with("Enter")))
            {
                continue;
            }
            const size_t from = word(list, entry + 64), end = from + word(list, entry + 68);
            for (size_t at = from; at + 4 <= std::min(end, code.size());)
            {
                const uint32_t head = word(code, at);
                const size_t size = head >> 16;
                if (size < 4 || at + size > code.size())
                {
                    break;
                }
                if ((head & 0xFFFF) == GameScript::CreateNpc)
                {
                    if (const Said s = understand(code, at + 4, at + size); s.whole && s.lives && !s.foe && s.exact && s.placed && s.type && s.type < kTypes)
                    {
                        add(code, at, size, s, begins, false);
                    }
                }
                at += size;
            }
        }
        // The guards at the gate of Bellevue stand there from the first moment of a game on.
        std::unordered_map<std::string, std::pair<int, int>> places;
        for (size_t at = 0; at + 4 <= start.size();)
        {
            const uint32_t head = word(start, at);
            const size_t size = head >> 16;
            if (size < 4 || at + size > start.size())
            {
                break;
            }
            constexpr uint32_t kPlace = 23;     // DefPos
            if ((head & 0xFFFF) == kPlace || (head & 0xFFFF) == GameScript::CreateNpc)
            {
                Said s = understand(start, at + 4, at + size);
                if ((head & 0xFFFF) == kPlace)
                {
                    if (s.numbers.size() > 1)
                    {
                        places[s.name] = {s.numbers[0], s.numbers[1]};
                    }
                }
                else if (s.whole && s.soldier && s.friendly && !s.foe && s.name.empty() && s.group == 1 && s.type && s.type < kTypes)
                {
                    if (const auto is = places.find(s.at); !s.placed && is != places.end())
                    {
                        s.column = is->second.first;
                        s.row = is->second.second;
                        s.placed = true;
                    }
                    if (s.placed)
                    {
                        add(start, at, size, s, false, true);
                    }
                }
            }
            at += size;
        }
        LOG("Garrison: {} people of the towns in {} parts of the world, {} of them from the beginning on", g.posts.size(), g.of.size(), std::ranges::count(g.posts, true, &Post::first));
        g.read = true;
    }

    // ---- What the game has done

    // Each 64 x 64 tiles have a record of their own, with a mark once the scripts have put there whoever belongs there (00626130, 006261A0). The savegame keeps it.
    constexpr size_t kSectors = 0x240, kNumbers = 0x284, kMarks = 0x30;
    constexpr uint32_t kBegan = 0x400, kEntered = 0x800, kLoaded = 0x10000;
    constexpr int kSide = 128;

    bool peopled(const Post& p)
    {
        const uint8_t* const map = at<const uint8_t*>(cObjectManager::instance(), 0);
        const int column = p.column / kSector, row = p.row / kSector;
        if (!map || column < 0 || column >= kSide || row < 0 || row >= kSide)
        {
            return false;
        }
        const uint8_t* const* const sectors = at<const uint8_t* const*>(map, kSectors);
        const uint16_t number = at<uint16_t>(map, kNumbers + 2 * static_cast<size_t>(row * kSide + column));
        const uint8_t* const sector = sectors && number ? sectors[number] : nullptr;
        const uint32_t wanted = kLoaded | (p.first ? 0 : p.begins ? kBegan : kEntered);
        return sector && (at<uint32_t>(sector, kMarks) & wanted) == wanted;
    }

    // ---- Who is there

    // Somebody new for that post. He may begin at another tile: his home is the post, and when they have fought he goes there.
    bool comes(const Post& p, int column, int row)
    {
        if (column == p.column && row == p.row)
        {
            return GameScript::run(p.line);
        }
        std::vector<uint8_t> line = p.line;
        const auto write = [&line](size_t where, int32_t value) { std::memcpy(line.data() + where, &value, sizeof(value)); };
        write(p.placeAt, column);
        write(p.placeAt + 4, row);
        if (p.exactAt)
        {
            write(p.exactAt, static_cast<int32_t>((static_cast<float>(column) + 0.5f) * kTile));
            write(p.exactAt + 4, static_cast<int32_t>((static_cast<float>(row) + 0.5f) * kTile));
        }
        const bool done = GameScript::run(line);
        cObject* const o = made(p.type, static_cast<float>(column) + 0.5f, static_cast<float>(row) + 0.5f, nullptr);
        cCreature* const c = o ? o->asCreature() : nullptr;
        if (!done || !c || dead(c))
        {
            return false;
        }
        std::memcpy(reinterpret_cast<uint8_t*>(c) + kHome, p.home.data(), p.home.size());
        return true;
    }

    void look(const cCreature* hero, double clock, double now)
    {
        const int column = static_cast<int>(static_cast<float>(hero->x) / kTile) / kSector, row = static_cast<int>(static_cast<float>(hero->y) / kTile) / kSector;
        std::erase_if(g.there, [&](const auto& s) { return std::abs(s.first / 1000 - column) > 1 || std::abs(s.first % 1000 - row) > 1; });
        std::vector<Post*> all;
        std::bitset<kTypes> types;
        for (int i = 0; i < 9; ++i)
        {
            const int sector = key(column + i % 3 - 1, row + i / 3 - 1);
            const double since = g.there.try_emplace(sector, now).first->second;
            const auto posts = g.of.find(sector);
            if (now - since < kSettles || posts == g.of.end())
            {
                continue;
            }
            for (const size_t which : posts->second)
            {
                Post& p = g.posts[which];
                if (peopled(p))
                {
                    p.here = false;
                    all.push_back(&p);
                    types.set(p.type);
                }
            }
        }
        if (all.empty())
        {
            return;
        }
        int alive = 0;
        float farthest = 0.0f;
        everything([&](cObject* o) {
            if (o->type >= kTypes || !types[o->type])
            {
                return;
            }
            cCreature* const c = o->asCreature();
            if (!c)
            {
                return;
            }
            const float x = static_cast<float>(at<int32_t>(c, kHome + 4)) / kTile, y = static_cast<float>(at<int32_t>(c, kHome + 8)) / kTile;
            Post* best = nullptr;
            float least = kHomeIs;
            for (Post* const p : all)
            {
                const float away = p->type == o->type && !p->here ? std::hypot(x - (static_cast<float>(p->column) + 0.5f), y - (static_cast<float>(p->row) + 0.5f)) : 1e9f;
                if (away < least)
                {
                    least = away;
                    best = p;
                }
            }
            if (!best)
            {
                return;
            }
            if (dead(c))
            {
                if (best->fell < 0.0 && best->body != c->id)
                {
                    best->fell = clock;
                    best->body = c->id;
                    LOG("Garrison: the one at {} {} fell, type {}, level {}", best->column, best->row, best->type, at<uint16_t>(c, kLevel));
                }
                return;
            }
            farthest = std::max(farthest, least);
            best->here = best->seen = true;
            std::memcpy(best->home.data(), reinterpret_cast<const uint8_t*>(c) + kHome, best->home.size());
            best->fell = -1.0;
            best->made = -1.0;
            ++alive;
        });
        const Invasions::Now& raid = Invasions::now();
        int missing = 0, made = 0;
        for (Post* const p : all)
        {
            if (p->here || p->never)
            {
                continue;
            }
            ++missing;
            if (p->made >= 0.0)
            {
                if (now - p->made > 5.0)
                {
                    p->never = true;
                    LOG("Garrison: the one of type {} made for {} {} was not found there", p->type, p->column, p->row);
                }
                continue;
            }
            // Another savegame has another time.
            p->fell = p->fell < 0.0 && p->seen ? clock : std::min(p->fell, clock);
            // While they fight for the town only soldiers come after those who fell, and they come soon.
            const float c = static_cast<float>(p->column) + 0.5f, r = static_cast<float>(p->row) + 0.5f;
            const bool fight = raid.stage == Invasions::Stage::Fight && std::hypot(c - static_cast<float>(raid.column), r - static_cast<float>(raid.row)) < 110.0f;
            if (p->fell >= 0.0 && clock - p->fell < (Config::debug.guardsTime > 0 ? Config::debug.guardsTime : fight ? kRelief : kAfter))
            {
                continue;
            }
            // Nobody comes out of thin air before the hero's eyes: for who fell there, as long as they fight, another one runs into the town from where he doesn't see.
            int fromColumn = p->column, fromRow = p->row;
            if (made > 1 || (fight && !p->soldier) || (inSight(c, r, hero, 500.0) && !(fight && p->seen && p->placeAt && Invasions::wayIn(hero, fromColumn, fromRow))))
            {
                continue;
            }
            ++made;
            ++g.came;
            const bool done = comes(*p, fromColumn, fromRow);
            p->made = now;
            LOG("Garrison: somebody new at {} {}, type {}, {}, he comes in at {} {}{}", p->column, p->row, p->type, p->fell < 0.0 ? "missed" : "the other fell", fromColumn, fromRow,
                done ? "" : ": the scripts refused");
        }
        // Only what is new: a town in peace has nothing to tell.
        static std::array<size_t, 3> s_told{};
        const std::array<size_t, 3> is{static_cast<size_t>(all.size()), static_cast<size_t>(missing), static_cast<size_t>(g.came)};
        if (now - g.told > 20.0 && is != s_told)
        {
            g.told = now;
            s_told = is;
            LOG("Garrison: {} at home of {} around here, {} missing, {} came so far; homes at most {:.2f} tiles off", alive, all.size(), missing, g.came, farthest);
        }
    }
}

bool Garrison::wanted()
{
    return GameFiles::adds(Config::render.guards);
}

void Garrison::install()
{
    g.installed = Creatures::install();
    if (!g.installed)
    {
        LOG("Garrison: not in this build");
    }
}

void Garrison::frame()
{
    if (!g.installed || !wanted() || !GameScript::there() || !GameScript::alone())
    {
        return;
    }
    const double now = seconds();
    if (now - g.looked < 1.0)
    {
        return;
    }
    if (now - g.looked > 5.0)                   // a menu, another game, or the first look
    {
        g.there.clear();
    }
    g.looked = now;
    static const bool s_reads = [] {
        std::thread(readTowns).detach();
        return true;
    }();
    cObjectManager* const objects = cObjectManager::instance();
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    float minutes = 0.0f;
    int day = 0;
    if (!s_reads || !g.read || !hero || dead(hero) || !WorldLight::clock(minutes, day))
    {
        return;
    }
    look(hero, day * 1440.0 + minutes, now);
}

bool Garrison::knows(uint32_t type, int column, int row)
{
    if (!g.installed || !g.read || !wanted())
    {
        return false;
    }
    return std::ranges::any_of(g.posts, [&](const Post& p) { return p.type == type && std::abs(p.column - column) < 2 && std::abs(p.row - row) < 2; });
}
