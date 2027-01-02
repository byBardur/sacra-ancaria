#pragma once
#include <cstdint>
#include <string>

// The arena west of Bellevue, in Sacra Ancaria and alone ([Render] Arena): the ring of the game's own map where a gladiator's story begins, and which nobody else
// could enter. Its master stands at the small market behind the tower. Whoever pays him 5,000 gold fights in the pit, on foot: three rounds against creatures of
// one kind, well above his own level, the last of them far above it, who stand as much as his blows ask for. If they all fall within ten minutes he has 10,000 gold
// and leaves by the gallery; if he falls (as he would anywhere else), or gets out by himself, he has nothing. They leave nothing behind: the prize is the gold. Each
// challenge that is won makes the next harder, without an end.
//
// The master, the fighters and the portals they come out of are made by the game's scripts and are in no savegame (left_out.h). Among the variables of the scripts,
// which the savegame keeps, stands how many were won, until when the arena rests, and whether a fight goes on: a savegame made in one gives back what was paid.
namespace Arena
{
    enum class Stage : uint8_t { None, Fight, Over };       // Over: it is won, and he is still in there

    // As it is now; the game's thread.
    struct Now
    {
        Stage stage = Stage::None;
        bool told = false;                  // the hero knows of the arena
        int won = 0;                        // so many so far
        int rests = 0;                      // real minutes until the next one; 0: whenever he likes
        int slain = 0, all = 0;
        float done = 0.0f;                  // of a fight: 0 to 1
        int seconds = 0;                    // that are left
        std::wstring title;                 // of the fight: its number, or who comes last
    };
    const Now& now();
    bool fights(const void* creature);      // one of those who came out against him
    int blow(const void* striker, const void* struck, int does);        // what is left of a blow in the pit; on any thread
    struct Words
    {
        std::wstring title, says, more;
    };
    Words onTheMap();                       // what the map of the world says about it, in the language of the game
    constexpr int kColumn = 3287, kRow = 2691;      // where its master stands: tiles
    constexpr int kPrice = 5000, kPrize = 10000;

    bool wanted();          // the setting, or without one: in Sacra Ancaria
    void install();         // in the caller's Patch transaction
    void frame();           // once a frame of the world, on the game's thread
}
