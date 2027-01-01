#pragma once
#include "render/idle_moves.h"

#include <cstdint>

struct IDirect3DDevice7;
namespace DDraw9::Skin { struct Draw; }
namespace Sacred { struct cObject; }

// The hero who fishes (game/fishing.h), as he is seen. In his hand the game has a small staff: what is drawn in its place is a rod with its reel, the line and
// the float, a mesh of our own on bones of our own, so that the rod bends and the line hangs; the light, the shadows and the water take it for one of the
// game's models. He holds it with both hands, by way of Idlers. What of ours lies on the ground is drawn as its picture instead of the bar it is made from.
namespace Angler
{
    // What is to be seen of it. Angles in degrees, places in tiles of the world.
    struct Scene
    {
        uint32_t hero = 0;              // his number; 0: nobody fishes, the rod is only carried
        float pitch = 38.0f;            // of the rod, over the horizon; beyond 90 it points back over his shoulder
        float lean = 12.0f;             // to his right of the way to the float; below 0 to his left
        float bends = 0.05f;            // toward the line: 0 it is straight, 1 it is about to break
        float whips = 0.0f;             // the tip is not where the rod is yet: as much higher (+) or lower as it bends
        float bend = 4.0f, turn = 0.0f, sway = 0.4f, up = -3.0f;    // how he stands (IdleMoves::Pose)
        float hand[3] = {10.0f, -2.2f, 7.5f};                       // the right one at the reel, from his hips: ahead, to the left, up
        float cranks = 0.0f, winds = 0.0f;                          // the reel: how far it is turned, radians, and 0 to 1 whether he turns it
        bool line = false;              // it is out
        float frees = 1.0f;             // 0 the float is still hooked in at the rod
        double column = 0.0, row = 0.0; // where the float is to lie, or lies
        double fromColumn = 0.0, fromRow = 0.0; // and where he stands
        float out = 1.0f;               // 0 at the tip of the rod, 1 there
        float high = 0.0f;              // over the straight way between the two, or over the water, in the models' units
        float low = 0.0f;               // 1 it is on the water all the way
        float swings = 0.0f;            // it hangs, and swings away from him, in the models' units
        float slack = 0.5f;             // of the line
        float tilts = 0.0f;             // the float: 0 it stands
        int hooked = -1;                // Things::Kind of what hangs on the hook
    };
    void set(const Scene& scene);       // once a frame, before the world is drawn
    uint32_t who();                     // the hero who fishes; 0: nobody
    IdleMoves::Pose pose();             // how he stands

    // WorldLight's hook of the models: this one is being drawn now, on that ground; nullptr: no longer.
    void drawn(const Sacred::cObject* object, float x, float y, float ground);
    // GpuSkin: a piece of a model comes; `rest`: the box of its vertices as they were made. True: ours is drawn in its place, or nothing.
    bool instead(IDirect3DDevice7* real, const DDraw9::Skin::Draw& piece, const float (&rest)[6], uint32_t (*palette)());
    bool waits();                       // whether `instead` wants to be asked at all: the model that is being drawn is one of ours
}
