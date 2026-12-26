#pragma once

namespace Sacred { struct cObject; }

// [Render] MountSaddle: the way the game has somebody climb onto a horse, and get off it again, is made for a horse's back: only in the last
// fifth of a second does it look where the saddle is. The mounts of Sacra Ancaria (mounts.h) are taller than a horse, or carry their saddle
// somewhere else: whoever climbed one sat down in its back, or behind the saddle, and jumped onto it at the end.
//
// Here the climber swings up to where that saddle is, and comes down from there. It is moved while the skeletons are posed and only then
// (GrannyAsync's advance): the picture and everything that hangs on it (weapons, shadow, light) follow, and the game finds it where it left it.
namespace Saddle
{
    void drawn(const Sacred::cObject* object);      // WorldLight's hook of the models: who sits on one of ours, or climbs it
    void before();                                  // the advance is asked for (the thread that draws): how far each of them is moved
    void move(bool there);                          // on the thread that makes it: there right before, back right after
    void install();                                 // granny.dll's functions, as the game calls them
}
