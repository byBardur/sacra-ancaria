#pragma once
#include <cstdint>
#include <string>

namespace Sacred
{
    struct cCreature;
    struct cObject;
}

// The things fishing (game/fishing.h) puts into the game: a rod, ten fish, what else hangs on a hook, and gold. And the saddlebags of the hero's mounts
// (game/saddlebags.h), of five grades.
//
// To the game each of them is one of its own things: a fish a kind of bar that none of its scripts nor its chests ever hands out, the rod a small staff that
// anybody may hold. So they lie in a backpack, in a chest, on a merchant's table, in a savegame as everything else does. What is ours is how they are called,
// what their label says, how they look, what they are worth, and what a fish or a pair of bags is good for. Without the DLL they are the bars and the staff they
// were made from.
namespace Things
{
    enum Kind : int
    {
        Trout, Carp, Pike, Catfish, Eel,                // rivers and lakes
        Mackerel, Cod, Bream, Scorpionfish, Ray,        // the sea
        Boot, Belt, Glasses,
        Nugget, LargeNugget, HugeNugget,
        Rod,
        Sacks, LeatherBags, IronboundBags, NobleBags, DragonBags,
        kKinds
    };
    constexpr int kFish = 10, kFresh = 5;               // the first ten are fish, the first five of them of fresh water
    constexpr int kGrades = 5;                          // of saddlebags: 1 the sacks, 5 those of dragonhide

    // The game's functions, with a Patch transaction of its own. False: something was not found in this build, and nothing of this is there.
    bool install();
    // Once a frame of the world, on its thread. `hero`: null, nobody plays, or not alone.
    void frame(Sacred::cCreature* hero);

    int of(uint32_t type);                              // which of them a type of the game's is; -1: none. Not the rod, which is a staff like others, nor bags
    bool isRod(const Sacred::cObject* thing);
    int kindOf(const Sacred::cObject* thing);           // of all of them; -1: none of ours
    constexpr int gradeOf(int kind) { return kind >= Sacks && kind < Sacks + kGrades ? kind - Sacks + 1 : 0; }      // 0: these are no saddlebags
    // Of what the game is drawing in one of its windows: a type and the two models of the thing, or of the window.
    int shown(uint32_t type, uint32_t model0, uint32_t model1);
    const std::wstring& name(int kind);
    std::string does(int kind);                         // what a fish is good for, in a few words (UTF-8); empty: nothing

    // Into the hero's backpack. False: there is no room in it.
    bool give(int kind);
    // Out of it, and out of the world.
    void remove(uint32_t id);
    // The rod and a pair of saddlebags among the wares of a merchant's page, before the game lays out the rest (game/caravan.cpp). `fine`: the wagon's, who has none
    // but the best bags, and no rod.
    void stock(void* page, bool fine = false);
    // Of the bags that a hero of that level comes upon. `chance`: 0 to 99, -1 by the clock.
    int gradeFor(int level, bool fine, int chance = -1);
    void make(Sacred::cObject* thing, int kind);        // of a thing of that kind's type, made elsewhere: one of ours
    uint32_t typeOf(int kind);
    // What the game asks for a thing of that worth, or gives for it (`buys`: the hero does); `price`: by its own rule.
    uint32_t price(uint32_t worth, bool buys, uint32_t price);
    bool areBags(uint32_t worth);

    // The rod in the hero's hand: its object, null without one.
    const Sacred::cObject* inHand();
    float large(int kind);              // how many cells of a backpack its picture is wide

    // The fish that does him good, and for how many more seconds; false: none.
    bool eaten(int& kind, float& left);

    // All values of a creature (its cStats) anew, by the game's rule and with what is ours in it.
    void anew(uint8_t* stats);

    // For the label of the rod: what fishing says of the hero (his level and what is still wanting).
    extern std::wstring (*g_rodSays)();
}
