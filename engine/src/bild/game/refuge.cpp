// Home, and the door shut (refuge.h).
#include "game/refuge.h"
#include "game/creatures.h"
#include "game/houses.h"
#include "log.h"
#include "render/world_light.h"
#include "sacred/engine.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

using namespace Sacred;
using namespace Creatures;

namespace
{
    constexpr size_t kDoor = 0x124;
    constexpr float kBefore = 350.0f;           // units from a door: from here on he goes in, as the game has it
    constexpr int kReach = 64, kSide = 2 * kReach + 1;
    constexpr uint16_t kNone = 0xFFFF;

    enum class Phase : uint8_t { Runs, Opens, Enters, Inside, Stays };
    struct Person
    {
        uint32_t id = 0, type = 0;
        const cObject* object = nullptr;
        Phase phase = Phase::Runs;
        uint32_t door = 0;
        double thinks = 0.0, since = 0.0, moved = 0.0;
        float x = 0.0f, y = 0.0f;               // where he got on last
        int32_t toX = 0, toY = 0;               // on his way: where he runs next
        int tries = 0;
    };

    struct
    {
        std::vector<Person> people;
        std::vector<uint32_t> doors;
        std::vector<uint16_t> steps;            // from every tile around the town to the nearest door
        std::vector<uint8_t> which;             // and which one of them that is
        int column = 0, row = 0;                // of the first tile
        bool ways = false, over = false;
        double told = 0.0;
        int toldOf = -1, out = 0;               // `out`: how often somebody came out again meanwhile
    } g;

    int index(int column, int row)
    {
        const int c = column - g.column, r = row - g.row;
        return c >= 0 && c < kSide && r >= 0 && r < kSide ? r * kSide + c : -1;
    }

    // The doors of the town and how far it is to them. Without the light nobody knows the tiles: then he goes straight for the door.
    void look()
    {
        WorldLight::Sight s;
        const cWorldView* const view = WorldLight::sight(s) ? static_cast<const cWorldView*>(s.view) : nullptr;
        if (!view)
        {
            return;
        }
        std::vector<uint8_t> free(static_cast<size_t>(kSide) * kSide, 0);
        for (int r = 0; r < kSide; ++r)
        {
            for (int c = 0; c < kSide; ++c)
            {
                const Tile* const tile = view->tileAt(g.column + c, g.row + r);
                const int low = tile ? tile->nature & 15 : 1;
                free[static_cast<size_t>(r * kSide + c)] = low != 1 && low != 2;
            }
        }
        g.steps.assign(free.size(), kNone);
        g.which.assign(free.size(), 0);
        std::vector<int> queue;
        for (size_t door = 0; door < g.doors.size(); ++door)
        {
            int32_t x = 0, y = 0;
            if (!Houses::beside(g.doors[door], false, x, y))
            {
                continue;
            }
            const int column = static_cast<int>(static_cast<float>(x) / kTile), row = static_cast<int>(static_cast<float>(y) / kTile);
            for (int k = 0; k < 9; ++k)
            {
                if (const int i = index(column + k % 3 - 1, row + k / 3 - 1); i >= 0 && free[static_cast<size_t>(i)] && g.steps[static_cast<size_t>(i)])
                {
                    g.steps[static_cast<size_t>(i)] = 0;
                    g.which[static_cast<size_t>(i)] = static_cast<uint8_t>(door);
                    queue.push_back(i);
                }
            }
        }
        for (size_t at = 0; at < queue.size(); ++at)
        {
            const int i = queue[at], c = i % kSide, r = i / kSide;
            constexpr int kColumn[] = {1, 0, -1, 0}, kRow[] = {0, 1, 0, -1};
            for (int d = 0; d < 4; ++d)
            {
                const int x = c + kColumn[d], y = r + kRow[d], n = y * kSide + x;
                if (x >= 0 && x < kSide && y >= 0 && y < kSide && free[static_cast<size_t>(n)] && g.steps[static_cast<size_t>(n)] == kNone)
                {
                    g.steps[static_cast<size_t>(n)] = static_cast<uint16_t>(g.steps[static_cast<size_t>(i)] + 1);
                    g.which[static_cast<size_t>(n)] = g.which[static_cast<size_t>(i)];
                    queue.push_back(n);
                }
            }
        }
        g.ways = !queue.empty();
        LOG("Refuge: {} doors, {} tiles lead to them", g.doors.size(), queue.size());
    }

    // So many tiles on towards the nearest door, which one and how far it is; false: there is no way from here.
    bool onward(int column, int row, int many, int& toColumn, int& toRow, uint32_t& door, int& steps)
    {
        uint16_t least = kNone;
        for (int k = 0; k < 25; ++k)
        {
            const int c = column + k % 5 - 2, r = row + k / 5 - 2, i = index(c, r);
            if (i >= 0 && !g.steps.empty() && g.steps[static_cast<size_t>(i)] < least)
            {
                least = g.steps[static_cast<size_t>(i)];
                toColumn = c;
                toRow = r;
            }
        }
        if (least == kNone)
        {
            return false;
        }
        steps = least;
        door = g.doors[g.which[static_cast<size_t>(index(toColumn, toRow))]];
        while (many-- > 0 && least)
        {
            constexpr int kColumn[] = {1, 0, -1, 0}, kRow[] = {0, 1, 0, -1};
            for (int k = 0, turn = rand() % 4; k < 4; ++k)
            {
                const int d = (turn + k) % 4, i = index(toColumn + kColumn[d], toRow + kRow[d]);
                if (i >= 0 && g.steps[static_cast<size_t>(i)] < least)
                {
                    least = g.steps[static_cast<size_t>(i)];
                    toColumn += kColumn[d];
                    toRow += kRow[d];
                    break;
                }
            }
        }
        return true;
    }

    // His own life stands still meanwhile: it would send him out again.
    void hold(cCreature* c)
    {
        put<uint16_t>(c, kActs, 0);
        put<uint16_t>(c, kActs + 2, kIdles);
        put<uint32_t>(c, kPace, 2);
    }

    float to(const cCreature* c, int32_t x, int32_t y) { return std::hypot(static_cast<float>(c->x - x), static_cast<float>(c->y - y)); }

    uint32_t nearest(const cCreature* c, float& away)
    {
        uint32_t best = 0;
        away = 1e9f;
        for (const uint32_t id : g.doors)
        {
            int32_t x = 0, y = 0;
            if (Houses::beside(id, false, x, y) && to(c, x, y) < away)
            {
                away = to(c, x, y);
                best = id;
            }
        }
        return best;
    }

    bool awaited(uint32_t door)                 // somebody else is about to go through
    {
        return std::ranges::any_of(g.people, [door](const Person& p) { return p.door == door && (p.phase == Phase::Opens || p.phase == Phase::Enters); });
    }

    void next(Person& p, Phase phase, double now)
    {
        p.phase = phase;
        p.since = p.moved = now;
        p.thinks = now;
    }

    void tend(Person& p, cCreature* c, double now)
    {
        if (std::hypot(static_cast<float>(c->x) - p.x, static_cast<float>(c->y) - p.y) > 25.0f)
        {
            p.x = static_cast<float>(c->x);
            p.y = static_cast<float>(c->y);
            p.moved = now;
        }
        if (!(at<uint32_t>(c, kFlags) & kLives))    // far from the hero nobody moves
        {
            p.moved = p.since = now;
            return;
        }
        if (now < p.thinks)
        {
            return;
        }
        p.thinks = now + 0.2;
        int32_t x = 0, y = 0;
        switch (p.phase)
        {
        case Phase::Runs:
        {
            hold(c);
            if (c->floor)                       // at home already
            {
                p.door = Houses::doorNear(c);
                next(p, Phase::Inside, now);
                break;
            }
            const int here = static_cast<int>(static_cast<float>(c->x) / kTile), there = static_cast<int>(static_cast<float>(c->y) / kTile);
            int column = 0, row = 0, steps = 0;
            uint32_t door = 0;
            bool way = g.ways && onward(here, there, 11, column, row, door, steps), before = way && steps < 6;
            x = static_cast<int32_t>((static_cast<float>(column) + 0.5f) * kTile);
            y = static_cast<int32_t>((static_cast<float>(row) + 0.5f) * kTile);
            if (!way)
            {
                float away = 0.0f;
                door = nearest(c, away);
                before = door && away < kBefore;
                way = door && away < 1500.0f && Houses::beside(door, false, x, y);
            }
            if (before)
            {
                p.door = door;
                next(p, Phase::Opens, now);
                break;
            }
            const bool stands = now - p.moved > 1.5;
            if (!way || (stands && now - p.moved > 6.0 && ++p.tries > 3))
            {
                next(p, Phase::Stays, now);     // no house far and wide
                put<uint16_t>(c, kActs + 2, 0);
                put<uint32_t>(c, kPace, 1);
                break;
            }
            if (!p.toX || stands || to(c, p.toX, p.toY) < 3.5f * kTile)
            {
                p.toX = x;
                p.toY = y;
                walk(c, x, y, 0, 2);
            }
            break;
        }
        case Phase::Opens:
            hold(c);
            Houses::set(p.door, true, p.id);
            if (Houses::open(p.door))
            {
                next(p, Phase::Enters, now);
                p.toX = 0;
            }
            else if (now - p.since > 4.0)       // locked, or gone
            {
                next(p, ++p.tries > 3 ? Phase::Stays : Phase::Runs, now);
            }
            break;
        case Phase::Enters:
            hold(c);
            Houses::set(p.door, true, p.id);
            if (!Houses::beside(p.door, true, x, y) || now - p.since > 12.0)
            {
                p.toX = 0;
                next(p, ++p.tries > 3 ? Phase::Stays : Phase::Runs, now);
                break;
            }
            if (c->floor && (to(c, x, y) < 60.0f || now - p.moved > 0.8))
            {
                next(p, Phase::Inside, now);
                p.tries = 0;
                if (!awaited(p.door))
                {
                    Houses::set(p.door, false, p.id);
                }
                break;
            }
            if (!p.toX || now - p.moved > 1.0)
            {
                p.toX = x;
                p.toY = y;
                walk(c, x, y, 1, 2);
            }
            break;
        case Phase::Inside:
            if (!c->floor)                      // his own life has led him out again, among the orcs
            {
                if (++g.out <= 20)
                {
                    LOG("Refuge: one came out again, type {} at {:.0f} {:.0f}, it did {} / {} / {}", p.type, static_cast<float>(c->x) / kTile, static_cast<float>(c->y) / kTile,
                        at<uint16_t>(c, kActs), at<uint16_t>(c, kActs + 2), at<uint16_t>(c, kDoes));
                }
                p.toX = 0;
                p.tries = 0;
                next(p, Phase::Runs, now);
                break;
            }
            hold(c);
            // Not all of them on the one spot behind the door: on into the house, and never back to where they came in.
            if (p.toX && p.tries < 4 && Houses::beside(p.door, true, x, y) && to(c, x, y) < 90.0f)
            {
                ++p.tries;
                int32_t outX = x, outY = y;
                Houses::beside(p.door, false, outX, outY);
                const float inX = static_cast<float>(x - outX), inY = static_cast<float>(y - outY), whole = std::max(1.0f, std::hypot(inX, inY));
                const float on = static_cast<float>(60 + rand() % 160) / whole, aside = static_cast<float>(rand() % 241 - 120) / whole;
                walk(c, x + static_cast<int32_t>(inX * on - inY * aside), y + static_cast<int32_t>(inY * on + inX * aside), 1, 1);
            }
            // Shut, whoever came in last; the hero may leave it open behind him, but not for long.
            if (p.door && Houses::open(p.door) && !awaited(p.door))
            {
                cObjectManager* const objects = cObjectManager::instance();
                const cCreature* const hero = objects ? objects->hero() : nullptr;
                if (!hero || to(hero, c->x, c->y) > 400.0f)
                {
                    Houses::set(p.door, false, p.id);
                }
            }
            break;
        case Phase::Stays:
            if (now - p.since > 8.0)            // the crowd before the door may be gone
            {
                p.toX = 0;
                p.tries = 0;
                next(p, Phase::Runs, now);
            }
            break;
        }
    }
}

bool Refuge::install()
{
    return Creatures::install() && Houses::install();
}

void Refuge::begin(int column, int row)
{
    forget();
    g.column = column - kReach;
    g.row = row - kReach;
}

void Refuge::flee(cCreature* c)
{
    if (g.over || std::ranges::any_of(g.people, [c](const Person& p) { return p.id == c->id && p.object == c; }))
    {
        return;
    }
    if (const uint32_t door = Houses::doorNear(c); door && std::ranges::find(g.doors, door) == g.doors.end())
    {
        g.doors.push_back(door);
        g.ways = false;
    }
    g.people.push_back({c->id, c->type, c});
}

void Refuge::frame(double now)
{
    if (g.people.empty())
    {
        return;
    }
    if (!g.ways && !g.doors.empty() && !g.over)
    {
        look();
    }
    std::erase_if(g.people, [](const Person& p) {
        const cObject* const o = still(p.id, p.object, p.type);
        return !o || dead(static_cast<const cCreature*>(o));
    });
    for (Person& p : g.people)
    {
        if (!p.since)
        {
            p.since = p.moved = now;
        }
        tend(p, static_cast<cCreature*>(still(p.id, p.object, p.type)), now);
    }
    if (const int is = running() * 1000 + hidden(); now - g.told > 5.0 && is != g.toldOf)
    {
        g.told = now;
        g.toldOf = is;
        LOG("Refuge: {} on the way, {} at home, {} out of {} have no house", running(), hidden(),
            std::ranges::count_if(g.people, [](const Person& p) { return p.phase == Phase::Stays; }), g.people.size());
    }
}

bool Refuge::hides(uint32_t id)
{
    return std::ranges::any_of(g.people, [id](const Person& p) { return p.id == id && (p.phase == Phase::Inside || p.phase == Phase::Enters); });
}

void Refuge::over()
{
    // Their own life goes on: by day it leads them out of the house, and they shut the door behind them.
    for (const Person& p : g.people)
    {
        if (cObject* const o = still(p.id, p.object, p.type))
        {
            put<uint16_t>(o, kActs + 2, 0);
            put<uint32_t>(o, kPace, 1);
            put<uint32_t>(o, kDoor, 0);
        }
    }
    LOG("Refuge: {} may come out again", hidden());
    g.people.clear();
    g.doors.clear();
    g.over = true;
}

void Refuge::forget()
{
    g.people.clear();
    g.doors.clear();
    g.steps.clear();
    g.which.clear();
    g.ways = g.over = false;
    g.out = 0;
}

int Refuge::running()
{
    return static_cast<int>(std::ranges::count_if(g.people, [](const Person& p) { return p.phase == Phase::Runs || p.phase == Phase::Opens || p.phase == Phase::Enters; }));
}

int Refuge::hidden()
{
    return static_cast<int>(std::ranges::count(g.people, Phase::Inside, &Person::phase));
}
