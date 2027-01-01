#pragma once

// What the game leaves behind when a hero is exported (Save\HeroNN.pax), for another world, another difficulty: the mounts he isn't with, the names, the ways and
// the saddlebags of all of them with what lies in there, and the stables he has bought. All of it goes along at the end of that file, behind what the game reads of
// it; without the DLL nobody looks there. As the hero has come into the new world he gets it back.
namespace Carryover
{
    void install();         // in no Patch transaction
    void frame();           // once a frame of the world, on its thread, before Steeds::frame()
}
