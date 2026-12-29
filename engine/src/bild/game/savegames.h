#pragma once
#include <cstdint>
#include <string>
#include <vector>

// What is in the folder of the savegames, read from the files themselves: for the page of them (ui/saves_page.h). Nothing here writes one.
namespace Savegames
{
    constexpr uint32_t kQuick = 0, kAuto = 901, kAutoLast = 903;    // GAME00.PAK is the game's quick one, those three are AutoSave's
    constexpr int kWide = 128, kHigh = 96;

    struct Save
    {
        uint32_t number = 0;
        std::string name;                   // what the player called it, UTF-8; empty: nothing
        std::string hero;                   // his name, UTF-8
        uint32_t kind = 0, level = 0;       // 1 Seraphim, 2 Gladiator, 3 Battle Mage, 4 Dark Elf, 5 Wood Elf, 6 and 7 Vampiress, 8 Dwarf, 9 Daemon
        uint64_t saved = 0;                 // when: a FILETIME of local time
        int day = 0;                        // of his days in Ancaria, from 1 on; 0: unknown
        bool loads = true;                  // it is of this version of the game, and whole
        bool whole = true;                  // not cut off, as a full disk or a computer that went out leaves one
        std::vector<uint32_t> picture;      // kWide x kHigh, BGRA; empty: the game kept none
    };

    // Newest first. A millisecond or so for each: not on the game's thread. `codePage`: of the names, the game keeps them in Windows' letters.
    std::vector<Save> read(unsigned codePage);
    // It was written since then (a FILETIME), to its end: on a full disk the game leaves half a file, or the old one, and says nothing.
    bool written(uint32_t number, uint64_t since);
    // Into the recycle bin (COM, some milliseconds). False: it is still there.
    bool erase(uint32_t number);
    // The code page a language's names are written in (Language::ofOurs).
    unsigned codePage(int language);
}
