#pragma once
#include "sacred/object.h"

#include <cstdint>
#include <string>
#include <cstring>
#include <span>

// What goes on in the world and is no quest of the game's (game/invasions.h, game/arena.h) needs the same few things of the game's creatures: to have them made,
// to know them again, to give them a level and an order, and to take them away. On the game's thread.
namespace Creatures
{
    using Sacred::cCreature;
    using Sacred::cObject;

    constexpr float kTile = 53.66563f;          // a tile's edge, in the world's units

    // Where a creature has what (docs/RE_NOTES.md, "Objects and creatures").
    constexpr size_t kFlags = 0x14, kNameText = 0x3C, kActs = 0xFC, kWorn = 0x1A4, kSides = 0x1F0, kBehavior = 0x1F4, kPace = 0x1F8, kTrades = 0x200, kSays = 0x245, kGroup = 0x249,
        kMaster = 0x251, kFlagsToo = 0x2B7, kHome = 0x2B9, kStats = 0x3A8, kLevel = 0x3FE;
    // What it is about: 1 at the first is "goes to that place", 2 "is there", and from 3 on it strikes, shoots, uses something, does an art.
    constexpr size_t kDoes = 0x150, kDoesOn = 0x152, kToX = 0x158, kToY = 0x15C, kToFloor = 0x160, kToElse = 0x164;
    constexpr uint16_t kHalts = 2;
    constexpr uint16_t kIdles = 6;              // of the step of its own life (+0xFE): the one that does nothing, not even wander about
    constexpr uint32_t kGone = 0x10, kLives = 0x4000000, kNowhere = 2;      // of kFlags: taken out of the world; its part of the world lives; it stands nowhere in it
    constexpr uint32_t kPeople = 3, kUntouched = 4, kGuards = 7, kOrcs = 8;              // of kSides

    template <class T>
    T at(const void* object, size_t offset)
    {
        T value;
        std::memcpy(&value, static_cast<const uint8_t*>(object) + offset, sizeof(T));
        return value;
    }

    template <class T>
    void put(void* object, size_t offset, T value)
    {
        std::memcpy(static_cast<uint8_t*>(object) + offset, &value, sizeof(T));
    }

    std::wstring nameOf(uint32_t type);         // what the game calls such a creature, in its language
    bool install();                             // finds what of the game's is needed; false: not in this build

    // The object under that number, if it is still the same; null: it is gone, or the world is another.
    cObject* still(uint32_t id, const cObject* object, uint32_t type);
    bool dead(const cCreature* c);
    float gap(const cObject* o, float column, float row);                   // tiles
    template <class F>
    void everything(F&& of)
    {
        Sacred::cObjectManager* const objects = Sacred::cObjectManager::instance();
        cObject* const* const first = objects ? at<cObject* const*>(objects, 4) : nullptr;
        cObject* const* const last = objects ? at<cObject* const*>(objects, 8) : nullptr;
        for (cObject* const* p = first; p && p < last; ++p)
        {
            cObject* const o = *p;
            if (o && o->id == static_cast<uint32_t>(p - first) && !(at<uint32_t>(o, kFlags) & kGone))
            {
                of(o);
            }
        }
    }

    using Known = bool (*)(uint32_t id);
    // What the scripts have just made there; not one of those that are known already.
    cObject* made(uint32_t type, float column, float row, Known known);
    // The level the game gives a creature of that level in the difficulty that is played (00552230): 66 for a 60 in silver. Before it holds two levels against each
    // other it takes that off again (00551530), so whoever has a level as bronze knows it stands far below the hero there: he gives hardly any experience and
    // can't defend himself.
    uint32_t inDifficulty(int level);
    uint32_t difficulty();                                                  // 0 bronze, 1 silver, 2 gold, 3 platinum, 4 niobium
    bool knowsDifficulty();
    // A foe of the hero's of that level, as bronze knows it, whatever the land has; the scripts alone give nobody more than that. `arms`: what he has in his hand,
    // 0 nothing.
    cCreature* foe(uint32_t type, uint32_t arms, int column, int row, uint32_t level, Known known);

    void sendTo(cCreature* c, int32_t x, int32_t y);                        // units of the world
    // There, as the game's own life of a creature does it (004F1353): at a walk (1) or a run (2). The order above only makes a guard stand guard (004EE1A4).
    void walk(cCreature* c, int32_t x, int32_t y, uint32_t floor, uint32_t pace);
    void use(cCreature* c, const cObject* target);                          // as a click on it does: gets on it, opens it, talks to it
    // As the game's own monsters begin (00544120). An order for it (7, as a click gives) would have them talk to whoever has something to say.
    void strike(cCreature* c, const cObject* target);
    bool fights(uint16_t acts);                                             // of kActs: goes for somebody, with a blade or a bow
    // After a blow the game has its people step back and walk round for a while: at him again.
    void press(cCreature* c);
    void side(cCreature* c, uint32_t which);
    void grow(cCreature* c, uint32_t level);                                // that level, or back to it, and as well as before

    bool rides(const cCreature* hero);
    // Off his mount at once, which stays where it stands: so the game does it itself before it puts a hero back at the stone of his resurrection (00541381). Its
    // Teleport leaves a hero who rides where he is, and says that it was done.
    void getOff(cCreature* hero);

    // Of the experience that the hero's level takes from its beginning to its end.
    uint32_t share(cCreature* hero, double part);
    void reward(cCreature* hero, int gold, uint32_t experience);            // gold may be less than 0

    // On the screen, or as near as that. Without the light nobody knows what is there: near enough, then.
    bool inSight(float column, float row, const cCreature* hero, double reach);

    // A portal that stands open and lets nobody through: a ring of fire of ours (Smoke::gate) while the light draws the world, the game's own while it does not.
    struct Portal
    {
        float x = 0.0f, y = 0.0f;               // units of the world
        double since = 0.0, ends = 0.0;         // seconds; `since` 0: there is none; `ends`: it closes then, 0: it does not
        uint32_t id = 0;                        // of the game's, while it stands in
        const cObject* object = nullptr;
        double other = 0.0;                     // since when it is the other of the two that is wanted
        float half = 62.0f;                     // of the ring of fire: half its width

        explicit operator bool() const { return since > 0.0; }
    };
    Portal openAt(int column, int row, double now, float half = 62.0f);
    bool standsIn(const Portal& p, uint32_t id);        // that is the game's one, there for it
    // Every frame: they open, they burn, they light what is around them, they close when their time has come. `lantern`: the number of the first's light.
    void shine(std::span<Portal> portals, double now, uint32_t lantern, Known known);
    void close(Portal& p);                      // at once
    void take(uint32_t id, const cObject* object, uint32_t type);
}
