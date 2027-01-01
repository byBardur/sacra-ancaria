#pragma once

// [Render] Doors, in Sacra Ancaria and alone, not in a network game: the game's map holds rooms under the ground that its makers finished and
// never gave a way in, and on the land above mouths of caves that lead nowhere. Who walks up to such a mouth comes out in one of these rooms;
// their stairs, or the daylight painted at their end, lead back. Nothing of the game's files is changed: the hero is moved by the game itself,
// as by a line of its scripts (game/script.h), and a savegame made in there is one like any other.
//
// The way out is there in every mode as long as there is the DLL: nobody whose savegame was made inside may stay shut in.
namespace Doors
{
    bool wanted();      // the setting, or without one: in Sacra Ancaria
    void install();     // in no Patch transaction: nothing is changed
    void frame();       // once a frame of the world, as soon as the game has drawn it, on its thread
    bool endsAt(int column, int row);       // the chest at the far end of one of these rooms stands there
}
