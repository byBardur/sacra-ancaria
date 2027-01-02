// The game's creatures, for what goes on in the world (creatures.h).
#include "game/creatures.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/language.h"
#include "game/left_out.h"
#include "game/script.h"
#include "log.h"
#include "render/frame_hooks.h"
#include "render/smoke.h"
#include "render/world_light.h"
#include "sacred/engine.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

using namespace Sacred;

namespace
{
    constexpr uint16_t kBlow = 4, kShot = 8;                                // of kActs
    constexpr uint32_t kPortalType = 802;                                   // the game's portal that stands open and lets nobody through

    Thiscall<void(void* creature, int a, uint32_t side)> g_side{};
    Thiscall<uint32_t(void* stats, uint32_t experience)> g_levelOn{};
    Thiscall<void(void* stats, int32_t amount)> g_learn{};
    Thiscall<void(void* stats, uint32_t level, uint32_t exactly, uint32_t beyondTheLand)> g_setLevel{};
    Cdecl<uint32_t(uint32_t level, uint32_t percent)> g_inDifficulty{};
    Thiscall<uint8_t(const void* creature)> g_shoots{};
    Thiscall<void(cCreature* self)> g_getOff{};
    uintptr_t g_order = 0;

    const Sig::Entry kSigs[] = {
        {"cCreature shoots", "56 57 8B F9 8B 87 D4 01 00 00 85 C0 74 3D 8B 0D ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 8B F0 85 F6 74 2B 8B 46 10", 0,
            Sig::Take::Match, &g_shoots},                                                                                                        // 0054A2A0
        {"cCreature's side", "8B 44 24 04 56 85 C0 8B F1 75 19 8B 46 10", 0, Sig::Take::Match, &g_side},                                       // 0052E420
        {"cStats' level", "83 EC 50 53 55 56 57 66 8B 79 56 33 F6", 0, Sig::Take::Match, &g_levelOn},                                          // 0057F8D0
        {"cStats learns", "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 38 02 00 00", 0, Sig::Take::Match, &g_learn},  // 0057E160
        {"cStats' new level", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 78 53 55 56 8B E9 57 89 6C 24 14", 0, Sig::Take::Match, &g_setLevel},   // 00564D60
        {"cCreature gets off", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 24 53 56 8B F1 57 33 DB 8B BE EC 01 00 00 3B FB 75 06 8B BE 70 05 00 00",
            0, Sig::Take::Match, &g_getOff},                                                                                                    // 00552050
        {"a creature's order", "C7 44 24 18 ?? ?? ?? ?? 89 7C 24 2C 89 7C 24 30", 4, Sig::Take::Abs32, &g_order},                              // 0089095C
    };

    // Without it they have the level they'd have in bronze.
    const Sig::Entry kLevelSig[] = {
        {"a level in this difficulty", "A1 ?? ?? ?? ?? 83 EC 08 83 F8 04 75 07 B8 03 00 00 00 EB 20 83 F8 03 75 07 B8 02 00 00 00 EB 14 83 F8 02 75 07 B8 01 00 00 00 EB 08 48 F7 D8 1B C0 "
            "83 E0 05 8B 0C 85", 0, Sig::Take::Match, &g_inDifficulty},                                                                         // 00552230
    };

    constexpr uint32_t kHighest = 300;          // the game's own (0047D34B)

    void* stats(cCreature* c) { return reinterpret_cast<uint8_t*>(c) + Creatures::kStats; }

    bool deliver(cCreature* c, const uint32_t (&event)[17])
    {
        __try
        {
            using Handler = uint32_t(__fastcall*)(cCreature* self, void* edx, const void* event);
            (*reinterpret_cast<Handler* const*>(c))[6](c, nullptr, event);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // The least experience that gives that level.
    bool least(void* of, uint32_t level, uint32_t& out)
    {
        uint32_t lo = 0, hi = 1000;
        while ((g_levelOn(of, hi) & 0xFFFF) < level)
        {
            if (hi >= 0x40000000u)
            {
                return false;
            }
            lo = hi;
            hi *= 2;
        }
        while (lo < hi)
        {
            const uint32_t middle = lo + (hi - lo) / 2;
            if ((g_levelOn(of, middle) & 0xFFFF) >= level)
            {
                hi = middle;
            }
            else
            {
                lo = middle + 1;
            }
        }
        out = lo;
        return true;
    }
}

bool Creatures::install()
{
    static const bool s_found = (Sig::resolve(kLevelSig), Sig::resolve(kSigs) == 0);
    return s_found;
}

cObject* Creatures::still(uint32_t id, const cObject* object, uint32_t type)
{
    cObjectManager* const objects = cObjectManager::instance();
    cObject* const o = id && objects ? objects->object(id) : nullptr;
    return o && o == object && o->id == id && o->type == type && !(at<uint32_t>(o, kFlags) & kGone) ? o : nullptr;
}

bool Creatures::dead(const cCreature* c)
{
    return c->health <= 0 || at<uint16_t>(c, kActs) == 9 || at<uint16_t>(c, 0x150) == 6;
}

float Creatures::gap(const cObject* o, float column, float row)
{
    return std::hypot(static_cast<float>(o->x) / kTile - column, static_cast<float>(o->y) / kTile - row);
}

cObject* Creatures::made(uint32_t type, float column, float row, Known known)
{
    cObject* best = nullptr;
    float least = 6.0f;
    everything([&](cObject* o) {
        if (o->type == type && gap(o, column, row) < least && !(known && known(o->id)))
        {
            least = gap(o, column, row);
            best = o;
        }
    });
    return best;
}

bool Creatures::knowsDifficulty() { return g_inDifficulty.address != 0; }

uint32_t Creatures::difficulty()
{
    return g_inDifficulty.address ? **reinterpret_cast<const uint32_t* const*>(g_inDifficulty.address + 1) : 0;       // the first thing it asks for
}

uint32_t Creatures::inDifficulty(int level)
{
    const auto as = static_cast<uint32_t>(std::max(level, 1));
    return std::clamp(g_inDifficulty.address ? g_inDifficulty(as, 0) & 0xFFFF : as, 1u, kHighest);
}

cCreature* Creatures::foe(uint32_t type, uint32_t arms, int column, int row, uint32_t level, Known known)
{
    GameScript::Line line(GameScript::CreateNpc);
    line.text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, static_cast<int32_t>(type));
    if (arms)
    {
        line.number(GameScript::Type, static_cast<int32_t>(arms));
    }
    line.tile(GameScript::Position, column, row).alone(GameScript::Enemy).alone(GameScript::Attack).run();
    cObject* const o = made(type, static_cast<float>(column) + 0.5f, static_cast<float>(row) + 0.5f, known);
    cCreature* const c = o ? o->asCreature() : nullptr;
    if (c)
    {
        put<uint32_t>(c, kPace, 2);
        g_setLevel(stats(c), inDifficulty(static_cast<int>(level)), 1, 1);
    }
    return c;
}

void Creatures::sendTo(cCreature* c, int32_t x, int32_t y)
{
    uint32_t e[17] = {static_cast<uint32_t>(g_order), 4};
    e[5] = 2;
    e[6] = static_cast<uint32_t>(x);
    e[7] = static_cast<uint32_t>(y);
    deliver(c, e);
}

void Creatures::walk(cCreature* c, int32_t x, int32_t y, uint32_t floor, uint32_t pace)
{
    put<int32_t>(c, kToX, x);
    put<int32_t>(c, kToY, y);
    put<uint32_t>(c, kToFloor, floor);
    put<uint32_t>(c, kToElse, 0);
    put<uint32_t>(c, kPace, pace);
    put<uint16_t>(c, kDoesOn, 0);
    put<uint16_t>(c, kDoes, 1);
}

void Creatures::use(cCreature* c, const cObject* target)
{
    uint32_t e[17] = {static_cast<uint32_t>(g_order), 7};
    e[6] = target->id;
    e[7] = static_cast<uint32_t>(target->x);
    e[8] = static_cast<uint32_t>(target->y);
    deliver(c, e);
}

bool Creatures::fights(uint16_t acts) { return acts == kBlow || acts == kShot; }

void Creatures::strike(cCreature* c, const cObject* target)
{
    if (!fights(at<uint16_t>(c, kActs)))
    {
        put<uint16_t>(c, kActs, g_shoots(c) ? kShot : kBlow);
        put<uint16_t>(c, kActs + 2, 0);
    }
    put<uint32_t>(c, kActs + 8, target->id);
}

void Creatures::press(cCreature* c)
{
    constexpr uint16_t kStepsBack = 3, kWalks = 1;
    if (at<uint16_t>(c, kActs) == kBlow && at<uint16_t>(c, kActs + 2) == kStepsBack && at<uint16_t>(c, 0x150) == kWalks)
    {
        put<uint16_t>(c, kActs + 2, 0);
    }
}

void Creatures::side(cCreature* c, uint32_t which)
{
    g_side(c, 1, which);
}

void Creatures::grow(cCreature* c, uint32_t level)
{
    const float whole = c->maxHealth > 0 ? static_cast<float>(c->health) / static_cast<float>(c->maxHealth) : 1.0f;
    g_setLevel(stats(c), std::clamp(level, 1u, kHighest), 1, 1);
    c->health = std::max(1, static_cast<int>(whole * static_cast<float>(c->maxHealth)));
}

bool Creatures::rides(const cCreature* hero)
{
    const cEngine* const engine = FrameHooks::engine();
    return engine && engine->controlled && engine->controlled != hero->id;
}

void Creatures::getOff(cCreature* hero)
{
    g_getOff(hero);
}

uint32_t Creatures::share(cCreature* hero, double part)
{
    const uint32_t level = at<uint16_t>(hero, kLevel);
    uint32_t from = 0, to = 0;
    return least(stats(hero), level, from) && least(stats(hero), level + 1, to) && to > from ? static_cast<uint32_t>((to - from) * part) : 0;
}

void Creatures::reward(cCreature* hero, int gold, uint32_t experience)
{
    if (gold)
    {
        GameScript::Line(GameScript::AddGold).text(GameScript::Name, "hero").number(GameScript::Number, gold).run();
    }
    if (experience)
    {
        g_learn(stats(hero), static_cast<int32_t>(experience));
    }
}

bool Creatures::inSight(float column, float row, const cCreature* hero, double reach)
{
    WorldLight::Sight s;
    if (!WorldLight::sight(s))
    {
        return gap(hero, column, row) < 40.0f;
    }
    const double left = (48.0 * (column - row) - s.x) / s.zoom, top = (24.0 * (column + row) - s.y) / s.zoom, more = reach / s.zoom;
    return left > -more && top > -more && left < Resolution::width() + more && top < Resolution::height() + 1.5 * more;
}

Creatures::Portal Creatures::openAt(int column, int row, double now, float half)
{
    Portal p{(static_cast<float>(column) + 0.5f) * kTile, (static_cast<float>(row) + 0.5f) * kTile, now};
    p.half = half;
    return p;
}

bool Creatures::standsIn(const Portal& p, uint32_t id)
{
    return p.id && p.id == id && still(p.id, p.object, kPortalType);
}

void Creatures::close(Portal& p)
{
    take(p.id, p.object, kPortalType);
    p = {};
}

void Creatures::shine(std::span<Portal> portals, double now, uint32_t lantern, Known known)
{
    WorldLight::Sight s;
    const bool sight = WorldLight::sight(s), lit = WorldLight::active();
    const auto eased = [](double part) { const double left = 1.0 - std::clamp(part, 0.0, 1.0); return static_cast<float>(1.0 - left * left * left); };
    const auto fades = [](double part) { const double left = std::max(0.0, 1.0 - part); return static_cast<float>(left * left); };
    for (size_t i = 0; i < portals.size(); ++i)
    {
        Portal& p = portals[i];
        if (!p)
        {
            continue;
        }
        if (p.ends && now >= p.ends)
        {
            close(p);
            continue;
        }
        const double column = p.x / kTile, row = p.y / kTile;
        // The light goes on and off (F11): the other one a moment later, as it may be for a picture or two only.
        const bool stands = p.id && still(p.id, p.object, kPortalType);
        p.other = stands == lit ? p.other ? p.other : now : 0.0;
        if (p.other && now - p.other > 0.4)
        {
            p.other = 0.0;
            if (stands)
            {
                take(p.id, p.object, kPortalType);
                p.id = 0;
            }
            else
            {
                GameScript::Line(GameScript::CreateObject).text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, static_cast<int32_t>(kPortalType))
                    .tile(GameScript::Position, static_cast<int>(column), static_cast<int>(row)).run();
                const cObject* const o = made(kPortalType, static_cast<float>(column), static_cast<float>(row), known);
                p.id = o ? o->id : 0;
                p.object = o;
            }
        }
        if (!lit || !sight)
        {
            continue;
        }
        const double age = now - p.since, left = p.ends ? p.ends - now : 9.0, own = 1.9 * static_cast<double>(i);
        const float open = std::min(eased(age / 1.2), eased(left / 0.8)), flash = 0.30f * (fades(age / 0.7) + fades(left / 0.6));
        const double x = 48.0 * (column - row), y = 24.0 * (column + row);
        Smoke::gate({x, y, open, flash, 0.13f + 0.61f * static_cast<float>(i), p.half});
        const float glows = open * (0.92f + 0.07f * static_cast<float>(std::sin(now * 1.9 + own)) + 0.04f * static_cast<float>(std::sin(now * 3.1 + 2.0 * own))) + 3.5f * flash;
        const float color[3] = {1.0f * glows, 0.36f * glows, 0.10f * glows};
        // Not over 395: such a lamp smokes (Smoke::gather).
        WorldLight::lantern(lantern + static_cast<uint32_t>(i), static_cast<float>((x - s.x) / s.zoom), static_cast<float>((y - s.y) / s.zoom), 90.0f / s.zoom, 390.0f, color);
    }
}

void Creatures::take(uint32_t id, const cObject* object, uint32_t type)
{
    if (const cObject* const o = still(id, object, type))
    {
        LeftOut::take(o);
    }
}

std::wstring Creatures::nameOf(uint32_t type)
{
    std::wstring name = Language::text(std::to_string(type).c_str());       // the key is the number, in letters
    while (!name.empty() && name.back() == L' ')
    {
        name.pop_back();
    }
    return name;
}
