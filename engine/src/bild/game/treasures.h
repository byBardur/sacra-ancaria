#pragma once
#include <cstdint>

namespace Sacred
{
    struct cCreature;
}

// [Render] Treasures, in Sacra Ancaria and alone, not in a network game, with the parchment ([UI] WorldMap): among what the beaten leave there is now and then
// a drawing of a place in Ancaria, in ink, with a cross in it. The drawings lie beside the world map (ui/sheets.h). Who goes to that place and stands where the
// cross is finds a chest under the loose earth, and at times one more drawing on its lid.
//
// Which of them a hero was given and which he has dug up stands in the savegame, in marks of our own among the variables of the game's scripts (game/script.h):
// each is there once in a hero's life. The game's files are not changed, and a savegame is one like any other.
namespace Treasures
{
    bool wanted();      // the setting, or without one: in Sacra Ancaria
    void install();     // in no Patch transaction: nothing is changed
    void frame();       // once a frame of the world, as soon as the game has drawn it, on its thread

    // Of the drawings, a bit for each (Sheets::places): those he was ever given, and those he has dug up the chest of.
    uint32_t given();
    uint32_t dug();

    // One of the game's chests on that tile. What falls out is told by a function of the game's own scripts (`falls`; null: one for the hero's level).
    // `name`: of its lid, another for each. False: the game wouldn't.
    bool chest(const char* name, int column, int row, const Sacred::cCreature* hero, const char* falls = nullptr);
}
