#pragma once
#include "render/idle_moves.h"

#include <cstdint>

namespace Sacred { struct cObject; }

// [Render] Idlers, with the light and AsyncAnimation: whoever of the game's people stands about, a citizen, a merchant, a guard, breathes twice as
// fast as a runner and does nothing else, all of them in step. Here they breathe as people do who stand at ease, each in its own time, put their
// weight from one leg on the other, look about, and those with nothing in their hands use them now and then (idle_moves.h: what, and how).
//
// All of it goes on top of what the game's animation has given the bones, while a skeleton is posed and only then (granny.dll 0x10008460): the
// picture, the shadow, the feet in the snow and what hangs on somebody follow, the game knows nothing of it, and as soon as somebody does
// anything else, walks, talks, draws a sword, it is gone. The feet stay where they are.
namespace Idlers
{
    void install();                                 // granny.dll's functions; in the caller's Patch transaction, after GpuSkin's
    void drawn(const Sacred::cObject* object);      // WorldLight's hook of the models: this one is being drawn now, nullptr: no longer
    void noted(const uint8_t* skeleton);            // GpuSkin: a skeleton is being drawn
    bool grip(IdleMoves::Vec& at);                  // where the hero who fishes has his right palm, in the world; false: nobody does
    void before(double seconds);                    // the advance is asked for, that far on (the thread that draws; nothing is being posed)

    // Around the posing of a skeleton, on whatever thread does it: the bones as they are to be, and then as the animation left them.
    class Posing
    {
    public:
        explicit Posing(uint8_t* skeleton);
        ~Posing();
        Posing(const Posing&) = delete;
        Posing& operator=(const Posing&) = delete;

    private:
        uint8_t* m_skeleton = nullptr;
        void* m_who = nullptr;                      // nullptr: nobody of ours
        uint8_t* m_bones = nullptr;                 // nullptr: nothing was changed
        IdleMoves::Local m_were[IdleMoves::kBones];
    };
}
