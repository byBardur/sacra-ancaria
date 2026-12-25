#pragma once
#include <cstdint>

// The game's process has two gigabytes of addresses, however much memory the PC has. The world drawn anew wants more of them than the
// game's own did, most of all in the second it takes to come on screen: what can wait goes by what is left.
namespace Room
{
    // The addresses still free, in all.
    int64_t left();
    // As many bytes as may be taken at once by who can wait: a part (one in `parts`) of what is left beyond the game's own share, never
    // under `least` nor over `most`.
    int64_t share(int64_t least, int64_t most, int64_t parts);
    // From here on a `new` of ours for which there is no memory asks `giveBack` for some and waits for the other threads to give theirs
    // back, a second and a half at most, before it throws.
    void install(void (*giveBack)());
    // How many times there was none at first.
    uint32_t timesFull();
}
