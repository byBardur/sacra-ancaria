#pragma once

// What is seen of an art ends with the art. The game lets two things go on for two seconds more: who had a skin of stone blinks, and the mage's whirlwind turns
// on at full strength while it unwinds. Nobody could tell in 2004; beside the seconds that are left of an art (ui/panels, [UI] Lasting) it looks as if they had
// been counted wrong (a player, 30/12/2026). Here both come in the last two seconds of the art: the blinking says that it is about to end, and then it is gone.
//
// Only what is seen. Who is hidden from his enemies or cannot be hurt blinks for two seconds afterwards as well, but there the game goes on with what it did
// for him as long as he blinks: that stays as it is.
namespace Endings
{
    void install();     // the game's functions; in the caller's Patch transaction
}
