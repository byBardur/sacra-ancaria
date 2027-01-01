#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Whoever deals in horses has a stable to sell as well ([Render] Steeds, game/steeds.h; in Sacra Ancaria and alone): one in each town, with two stalls, the hero's
// for good once it is paid. What he leaves there is safe from everything and gets well, and has its level, its name, its barding and its saddlebags when he fetches
// it: it is no copy but the creature itself, which stands near the dealer and has no master meanwhile. So the game's own savegame has all of it; without the DLL
// it can still be had again with a click, like any mount without a master.
// Its window is ui/panels/stable.h, beside the one the game opens for whoever talks to the dealer.
namespace Stables
{
    constexpr int kStalls = 2;

    struct Stable
    {
        uint32_t keeper = 0;                        // the number of the text that is his name; 0: there is none
        std::wstring town;
        int price = 0;
        bool bought = false;
        bool reach = false;                         // the mount he has is near enough to be left here
        std::array<int, kStalls> in{-1, -1};        // Steeds::Steed::place, -1: an empty stall
        bool operator==(const Stable&) const = default;
    };

    void install();                                 // in no Patch transaction, after Steeds
    void frame();                                   // once a frame of the world, on its thread

    // On the game's thread.
    void pressed();                                 // the left button goes down over the world
    Stable at();                                    // the one of the dealer whose window is open
    std::wstring townOf(uint32_t keeper);
    bool buy();
    bool leave();                                   // the mount he has goes in
    bool fetch(int place);                          // that one comes out and is his; the one he had goes in for it

    // For what an exported hero takes along (game/carryover.h): the names of the variables that tell which stables are his; and a mount comes to where he stands.
    // Or it is to stand in its stable: in a new world the piece that is in is made only when he comes there, and whoever was put into it before is not to be seen.
    std::vector<std::string> variables();
    bool bring(int place);
    void comes(int place);
}
