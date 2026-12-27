#pragma once

// Intro and cutscene movies (WMV). The game plays them with DirectShow's multimedia streams (amstream), which decode
// into DirectDraw surfaces and only work on a real DirectDraw; its loop also stops processing window messages.
// With [DDraw] MediaFoundation (always with Backend=d3d9) they play through Media Foundation instead: video into a
// texture drawn over the whole screen (aspect kept), audio to the default device, and the window stays responsive.
namespace Movie
{
    // Hooks the game's movie functions; call inside a Patch transaction.
    void install();
    // [Debug] Guide, "film movie\act1.wmv": one of the game's in the middle of the world, through the two functions the game calls between two acts;
    // four seconds of it, or to its end.
    void show(const char* path, bool whole);
}
