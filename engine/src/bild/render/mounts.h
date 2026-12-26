#pragma once
#include <cstdint>

namespace Sacred { struct cWorldView; }

// The five mounts of Sacra Ancaria (personaggi\bestie): creatures of ours, on types of the game's that none of its scripts uses. What their
// bones don't tell stands here: which of them they walk on, how wide a sole is, whether they leave prints.
//
// [Render] MountSounds: the game gives the horses hoofs and whoever rides anything else the steps of a person, hardly to be heard, and the beast
// the voice of its type (a wolf's, a grub's). Here a foot is heard when it comes down, by what it comes down on; the raven's wings beat, the
// beetle hums while it flies, and each has a voice of its own when it opens its mouth. All of these sounds are in the game's sound.pak.
namespace Mounts
{
    constexpr int kLimbs = 6;

    // A sole, in the models' units: how far its middle lies ahead of its leg's tip and out to its side, half its length and half its width.
    struct Sole
    {
        float ahead, out, halfLength, halfWidth;
    };

    struct Kind
    {
        uint32_t type;
        const char* name;
        int legs;                       // it walks on the first so many of these: the hind ones, then the front ones, left and right
        const char* ankle[kLimbs];
        const char* tip[kLimbs];
        Sole behind, before;            // of the first two legs, of the others
        float tall;                     // no tip is farther from the ground while its leg stands
        float print;                    // DDrawRhi::Luce::Print::round; below 0: it leaves none
        bool wings;                     // its hands, the limbs after its two legs, beat the air
        float flies;                    // its hands are this high when it flies; 0: it doesn't
        float gapes;                    // so many degrees its jaw opens for a sound
        float shut;                     // how its jaw lies turned in its head when it is shut, degrees
        float muzzle[2];                // where its breath comes out: so far ahead of the jaw's joint, and up from it; none: nobody sees it breathe
        float apart;                    // seconds: feet that come down closer to each other are heard as one
        bool embers = false;            // it has veins of fire, which glow in the dark ([Render] Eyes; ff.hlsl's embersGlow)
    };

    // One of ours; null: it is none, or this isn't Sacra Ancaria.
    const Kind* of(uint32_t type);

    // One of them in the frame that is being drawn (Footprints): where it stands in the world's pixels, and whether it goes.
    struct Beast
    {
        const Kind* kind = nullptr;
        uint32_t id = 0;
        float x = 0.0f, y = 0.0f;
        bool goes = false;
    };
    bool heard();                       // they are listened to
    void seen(const Beast& beast);      // it is drawn and moves: the game's own steps for it are not needed
    void lands(const Beast& beast, float x, float y, float strong, float snow);     // a foot comes down there, 0..1 hard, on so much snow
    void beats(const Beast& beast);     // its wings come down
    void flies(const Beast& beast);     // it is off the ground
    void gapes(const Beast& beast);     // its mouth opens

    // WorldLight, before anything of a frame is drawn: the map that is there now (the last frame's may be gone, with its tiles); and once the
    // frame is drawn: whom the hero rides and who that hero is (0: nobody), the middle of the picture in the world's pixels.
    void begin(const Sacred::cWorldView* view);
    void frame(uint32_t ridden, uint32_t rider, float middleX, float middleY);
    void onFrame();                     // FrameHooks, after the flip: what was gathered is played
    void install();                     // inside a Patch transaction
}
