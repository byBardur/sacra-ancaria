#pragma once

// [Render] Doors, too: "The Sovereign's Stolen Gold" of Underworld (quest 7600) is there to the last word, its ghost, its three talks, its diary,
// its reward and all the translations, but the one line that begins every other quest (SetUpQuest) was never written, and nobody has seen it. That
// line is given to the game here, once in every hero's life: the game remembers in the savegame which quests were begun, and asks before it begins one.
// In Sacra Ancaria and alone, not in a network game. After that everything is the game's own, with or without the DLL.
namespace LostQuest
{
    void install();     // in no Patch transaction: nothing is changed
    void frame();       // once a frame of the world, on its thread
}
