#pragma once
#include <cstdint>

// [Render] Crowd, under Ancaria's light: the towns have the people towns have. At the market, at the long tables, around the well, on their
// way home: the game does not know them, they are only drawn. They wear the bodies and the movements of the game's own people (read from the
// models.pak it plays with, crowd_models.h) with some clothes and gestures of ours; who they are, where and when, tells ancaria\abitanti.dat
// (motore\folla). Nothing of the game's state is changed and nothing is kept: where everybody is follows from the time alone, but that
// whoever is in somebody's way steps aside, and whoever sees a monster runs to the nearest door, or out of sight, until it is over. Nobody can talk to them, hit them or be stopped by them. Render thread only.
namespace Crowd
{
    // The setting, or without one: in Sacra Ancaria, not in Vanilla.
    bool on();

    // The world's objects are drawn one after the other, from the back to the front; whoever of the crowd stands behind the next one is drawn
    // before it. WorldStatics: an entry of the view's draw lists.
    void before(const void* view, const void* entry);
    // WorldLight: a model of the game's, and where the object stands (the world's pixels).
    void before(uint32_t id, double x, double y);
    // FrameHooks: the world is drawn. Who is left, and this frame is over.
    void rest();

    // For the explorer: these files, not those of the game's folder, read at once, and everybody dressed in the first frame.
    void from(const char* people, const char* models);
}
