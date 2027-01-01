#pragma once
#include <cstdint>

namespace Sacred
{
    struct cObject;
}

// What of ours stands in the game's world for a while and in no savegame: the merchant with the wagon, the orcs of an attack and their portals. After a load each
// of them is made anew, where the clock of the game says, and without the DLL nothing of it was ever there.
namespace LeftOut
{
    // Whether the object with that number is such a one: asked for each one a savegame is about to keep. To the game such a number is a free one.
    using Asked = bool (*)(uint32_t id);
    void ask(Asked who);
    // In the caller's Patch transaction, the first time; then it only tells. False: the savegames would keep all of it.
    bool install();

    // Takes one of ours out of the world, wherever it is.
    void take(const Sacred::cObject* object);
}
