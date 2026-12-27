#pragma once
#include <string>

// A 32 bit program sees two gigabytes of addresses, or four if a bit in its header says that it can use them. Sacred.exe does not
// have that bit. It stays as it is; the launcher puts a copy with the bit beside it, Sacred_LAA.exe. Steam, GOG and every icon go on
// starting Sacred.exe: that one, when its own code is about to run (by then Steam has seen that the game is the player's, and its
// overlay is in), starts the copy in its place and waits for its end, so that whoever counts the hours sees the game open all the
// time. The copy is the whole program, Steam's own check of it included.
namespace FourGb
{
    // In Sacred.exe: whether there is a copy to start. It must be the same program, byte by byte, but for that bit; without it, or
    // with [Game] FourGB=0 in SacredBild.ini, the game has two gigabytes, as ever.
    bool wanted(const std::wstring& gameDir);
    // Starts the copy, waits for its end, and ends with it. It comes back only if the game did not get to run there, or fell in its
    // first minute: what happened is said, and [Game] FourGB=0 keeps it from being tried each time.
    std::string handOver(const std::wstring& gameDir);
    // In the copy: the game's own code runs.
    void here();
}
