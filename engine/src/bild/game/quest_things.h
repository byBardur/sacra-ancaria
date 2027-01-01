#pragma once

// What the quests give the hero to carry goes into a list of its own, which the log book shows: what each thing is, and its name. The game puts nothing
// into it that is there already, but where it should compare the names it asks whether the one that is there has any (ENG 005D8406): from the first thing
// without a name on, as the key out of the urns of the oasis, every other one was gone as he picked it up, and who waited for it never got it. "The
// fruit" of quest 402, the picture of 601, the sword of 154 and the book of 204 are asked for.
// The game knows two ways to say "no name", 0 and -1, and the log book reads both: here every one gets the second, which is never mistaken for another.
// Whoever has lost one of those four already gets it back when his savegame is loaded. In every mode; without the DLL the list stays as good as it is.
namespace QuestThings
{
    void install();     // in no Patch transaction
    void frame();       // once a frame of the world, on its thread
}
