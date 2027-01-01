#pragma once
#include <cstdint>
#include <string>

// The orcs come, in Sacra Ancaria and alone ([Render] Invasions): once in an hour of play they attack one of the towns nearest to the hero. A line at the top of
// the picture tells eight minutes before; then portals open in the town, three to five of them, and twenty-eight to a hundred orcs come out, a few at a time:
// how many, how strong and for how much gold goes by the hero's level. Whoever has 85 of a hundred slain in ten minutes, by whatever hand, has saved the town.
// Else they go back with what they took. The ten minutes begin when the hero is there; if he stays away, it is over without him.
//
// Meanwhile the soldiers go for the orcs, as strong as these are for as long as it lasts, and slay about one for two of the hero's; the townspeople and the children run home and shut the door behind them
// (refuge.h), and no orc opens one. Merchants, smiths, masters and whoever has something to say are not attacked. Who falls is replaced (garrison.h).
//
// The hour is one for all: it goes on while they are switched off, and one that falls due then is gone by. Switching them off and on calls nobody.
//
// The orcs and the portals are the game's own, made by its scripts, and in no savegame (left_out.h); what stands among the variables of the scripts, which the
// savegame keeps, is only which town, until when, how many have fallen, and when the next ones come.
namespace Sacred { struct cCreature; }

namespace Invasions
{
    enum class Stage : uint8_t { None, Coming, Waits, Fight };

    // As it is now; the game's thread.
    struct Now
    {
        Stage stage = Stage::None;
        uint32_t town = 0;                  // the number of its name
        int column = 0, row = 0;            // its square
        int slain = 0, needed = 0, all = 0;
        int seconds = 0;                    // real ones: until they come, or until it is over
    };
    const Now& now();
    // What a blow of his is worth meanwhile: a soldier's of the town more than ever. `struck`: whom it hits, to know in the end who slew how many. Any thread.
    float blow(const void* striker, const void* struck = nullptr);

    // Where somebody who comes to help gets into the town while they fight: out of the hero's sight, and with a way to them. False: nowhere.
    bool wayIn(const Sacred::cCreature* hero, int& column, int& row);

    // Whether that square is in the town that was last saved, until the next one is told of. Any thread.
    bool saved(int column, int row);

    bool wanted();          // the setting, or without one: in Sacra Ancaria
    void install();         // in the caller's Patch transaction
    void frame();           // once a frame of the world, on the game's thread
}
