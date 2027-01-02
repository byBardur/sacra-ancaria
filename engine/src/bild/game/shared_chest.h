#pragma once
#include <string>
#include <vector>

// The chest that stands in the towns has a second side: what lies there is there for all heroes of the player. The side he has always had stays as it is.
//
// To the game it is one more of its containers, which nothing uses and every savegame has. What lies in it goes into the savegame, as all else does, and with it into a
// file beside the savegames, which the next hero who comes reads (game/chest_ledger.h tells how the two are kept from contradicting each other). A savegame that is
// loaded again, an exported hero, a computer that goes out while it writes: nothing that has lain in there is lost by any of it.
namespace SharedChest
{
    constexpr int kContainer = 30;

    void install();
    void frame();                               // once a frame of the world, after Carryover's and Saddlebags'

    bool there();                               // the chest stands open, and it has the second side
    bool shown();                               // that is the one before him
    void choose(bool shared);                   // from a click; any thread
    int waiting();                              // how many things in it wait for a free place
    // He is about to be written into a file of his own: what he took and what he put in since the last savegame is told before.
    void exporting();
    std::vector<std::string> variables();       // the scripts' of it, which go along with him (game/carryover.cpp)
}
