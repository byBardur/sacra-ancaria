#pragma once
#include <string>

namespace GameFiles
{
    // The file the game opens by this name (relative to its folder, as it writes them): version.dll gives it those of Sacra Ancaria, of the
    // mods that are on and of remaster\ in the place of its own. What we open ourselves does not pass there. Without version.dll: `path`.
    std::string opened(const char* path);
    // The launcher's ways to play. Two have what Ancaria adds (its beasts, people, stories), and version.dll gives the game those files.
    bool newAncaria();
    // Two have the mods of other people. In the other two they stay out: for version.dll their files are not there, and Sacred Gear is
    // not loaded. Without version.dll nobody asked to keep them out: true.
    bool othersMods();
    // What Ancaria adds to the game (its people, the invasions, the arena, the book of beasts and so on), by those four. Sacra Ancaria has all of it and Vanilla nothing,
    // whatever the ini says. In the two with the mods of others the player chooses, and they begin with all of it and with nothing. `setting` is what he chose, for both
    // of them in one: -1 as they begin, 0 in neither, 1 in both, 2 in Vanilla Modded alone.
    bool adds(int setting);
    bool chooses();
    int chosen(int setting, bool on);       // the setting once he has chosen so in the one he is in
}
