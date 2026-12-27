#pragma once
#include <string>

// Writes a minidump (`<prefix>-YYYYMMDD-HHMMSS.dmp` in `dir`) when the process crashes, then hands the crash on to
// the filter the game set ([Debug] CrashDump).
namespace CrashDump
{
    // Call early in DllMain, before the game's CRT starts and sets its own filter.
    void install(const std::wstring& dir, const wchar_t* prefix);

    // What to do once a crash was written down, instead of the game's own filter; it runs on the thread that fell.
    void then(void (*fn)());

    // The game was left, and Windows is putting its libraries away: what falls from here on (another library's last words)
    // is a line in the log and no more. The player closed the game, it did not close by itself.
    void leaving();
}
