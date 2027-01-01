#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Sacred
{
    struct cCreature;
    struct cObject;
}

// [Render] Steeds, in Sacra Ancaria and alone, not in a network game: what the hero rides is his for good. It has a name he gives it and a level that grows with
// every step he rides, up to 200; with the level its pace grows, and what a mount does for its rider (the game's own rule, 005526C0). It can't be killed any more:
// brought down it throws him off, and has to rest. And whoever gets on another one loses the first no longer: it stays where it was left, with all it wears.
//
// All of that lies in the game's own savegame: the level is the creature's, which of sixteen places it has is the number of its name (creature +0x3C), and what
// belongs to the place, the letters of the name, the way ridden, the saddlebags, the stable, are variables of the scripts. Without the DLL it is a mount like any.
// Its window is ui/panels/steed.h.
namespace Steeds
{
    constexpr int kPlaces = 16, kTop = 200, kLetters = 20, kRanks = 4;
    constexpr uint32_t kNames = 40000;                              // Texts::kNames and on

    struct Steed
    {
        int place = -1;                 // which of the sixteen
        uint32_t id = 0, type = 0;
        std::wstring name, kind;        // the name he gave it, empty: none yet; what the game calls such a creature
        int rank = 0;                   // how rare such a mount is: 0 the common horses, 3 the beasts of Ancaria and what else is no horse of a stable's
        int level = 0;
        float part = 0.0f;              // of the way to the next level
        int steps = 0;                  // ... and how many are still to go
        int faster = 0;                 // percent
        int health = 0, maxHealth = 0;
        int rests = 0;                  // seconds, until it can be ridden again
        uint32_t gear = 0;              // its barding, an object; 0: none
        int bags = 0;                   // the grade of the saddlebags it carries, 1 to 5; 0: none
        uint32_t stable = 0;            // the stable it stands in (its keeper's name, a text's number); 0: none
        std::wstring town;              // ... where that is
        int away = 0;                   // from the hero, in metres
        bool ridden = false, his = false;       // he sits on it; it is the one he would get on
        bool operator==(const Steed&) const = default;
    };

    bool wanted();                      // the setting, or without one: in Sacra Ancaria
    void install();                     // in no Patch transaction
    void frame();                       // once a frame of the world, on its thread

    // On the game's thread, too.
    bool his(Steed& to);                // the one he has; false: none
    std::vector<Steed> all();           // that one first
    bool any();                         // ... and whether there is one at all, wherever it stands
    bool wears(uint32_t thing);         // one of them has that barding on
    bool call(int place, std::wstring_view name);
    void carry(int place, int bags);                    // saddlebags of that grade, 0: none (game/saddlebags.h)
    int placeOf(const Sacred::cObject* object);         // -1: none of them

    // For the stables (game/stables.h): the creature itself, null if it isn't there; it stands in that stable from now on and nothing can harm it, 0: no longer;
    // the hero has that one from now on, 0: none, and the one he had stays where it is.
    Sacred::cCreature* body(int place);
    void stand(int place, uint32_t stable);
    void own(Sacred::cCreature* hero, uint32_t id);

    // For what an exported hero takes along (game/carryover.h): the names of the variables a place has, the way as it is now written down; and all is read anew.
    std::vector<std::string> variables(int place);
    void anew();

    // Things' hook of the values of a creature, which have just been worked out anew (game/things.cpp).
    void reckoned(uint8_t* stats);
}
