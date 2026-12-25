#pragma once
#include <string>

namespace GameFiles
{
    // The file the game opens by this name (relative to its folder, as it writes them): version.dll gives it those of Nuova Ancaria, of the
    // mods that are on and of remaster\ in the place of its own. What we open ourselves does not pass there. Without version.dll: `path`.
    std::string opened(const char* path);
    // The launcher's other mode, whose files version.dll gives the game: Nuova Ancaria.
    bool newAncaria();
}
