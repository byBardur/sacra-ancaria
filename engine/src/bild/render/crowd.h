#pragma once
#include <cstdint>
#include <vector>

// [Render] Crowd, under Ancaria's light: the towns have the people towns have. At the market, at the long tables, around the well, on their
// way home: the game does not know them, they are only drawn. They wear the bodies and the movements of the game's own people (read from the
// models.pak it plays with, crowd_models.h) with some clothes and gestures of ours; who they are, where and when, tells ancaria\abitanti.dat
// (motore\folla). Nothing of the game's state is changed and nothing is kept: where everybody is follows from the time alone, but that
// whoever is in somebody's way steps aside or lets them pass, whoever sees a monster runs to the nearest door, or out of sight, until it is over, and so does, less in a
// hurry, who gets wet or has done for the day. Some have a day of their own, by the game's clock: who lights the lamps, who takes the sheep out.
// Nobody can talk to them, hit them or be stopped by them. Render thread only.
namespace Crowd
{
    // The setting, or without one: in Sacra Ancaria, not in Vanilla.
    bool on();

    // The world's objects are drawn one after the other, from the back to the front; whoever of the crowd stands behind the next one is drawn
    // before it. WorldStatics: an entry of the view's draw lists.
    void before(const void* view, const void* entry);
    // WorldLight: a model of the game's, and where the object stands (the world's pixels).
    void before(uint32_t id, double x, double y);
    // A creature of the game's one of ours stands in for: the merchant with the wagon (caravan.h). It is not to be seen itself.
    bool instead(uint32_t id);
    // How much of its light a street lamp at that place of the world has: none until somebody has come by in the evening and lit it, nor in the
    // morning after it was put out. 1 where nobody does that.
    float lit(double x, double y);
    // Who is to be seen in this frame, for what Alt shows (render/world_labels.h).
    struct Named
    {
        float x, y, size;           // over its head, the frame's pixels; those of one of the world's
        const wchar_t* name;
        uint16_t sign;              // of what it does: the game's own, by their number (004090D0), kOurs and on one of Panels::Signs'; 0: none
    };
    constexpr uint16_t kOurs = 200;
    void named(std::vector<Named>& out);
    // FrameHooks: the world is drawn. Who is left, and this frame is over.
    void rest();

    // For the explorer: these files, not those of the game's folder, read at once, and everybody dressed in the first frame.
    void from(const char* people, const char* models);

    // For the explorer: that moment, and nobody drawn. Where everybody is, in sight or all around it; `heedless`: none of them looks out for the
    // others. Less than 0 seconds: that is over.
    struct There
    {
        uint32_t who;
        float x, y, yaw, moves, shown;
        float holds, late, aside;           // it lets somebody pass; the seconds it has lost by that; the pixels it is off its way
        uint8_t kind, flags, flees, wall;   // PersonRecord's; 0: it doesn't; 1: it stands where nobody can, 2: the map isn't there
    };
    void rehearse(double seconds, float hour, float rain, bool everywhere, bool heedless, std::vector<There>& out);
}
