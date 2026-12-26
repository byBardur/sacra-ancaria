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
}
