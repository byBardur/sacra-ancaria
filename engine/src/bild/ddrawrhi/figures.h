#pragma once
#include <cstdint>
#include <string_view>

namespace nvrhi
{
    class ITexture;
}

// Ancaria's light on the characters ([Render] Figures). The game gives the light a shape of few triangles and a flat picture; what is painted on
// it, folds, plates, rivets, the mesh of a mail, has no part in the light, and metal shines like cloth. Here a second texture is made of every
// one a model of the world wears (shaders/figures.hlsl): the slope of what it shows and what it is made of. On the graphics card, the first time
// the texture is drawn: nothing to download, nothing in the game's memory, and what other mods bring gets one too.
namespace DDrawRhi::Figures
{
    // What the name of a texture tells of it; its colors tell the rest.
    enum Hint : uint8_t
    {
        kBare = 1,          // people: skin may show
        kMetal = 2,         // metal too, where it has the color and the lights of it
        kArmour = 4,        // most of it is metal
        kLeather = 8,
        kCoat = 16,         // an animal's hair or feathers
        kScales = 32,       // horn, scales, slime
        kHead = 64,
        kPlain = 128,       // a ghost, a light
        kUnknown = kBare | kMetal,
        kBeard = kBare | kCoat,                 // people all in one texture, a grey beard in it
        kHide = kBare | kScales | kMetal,       // a monster's skin, or bones: what has the color of skin is no metal, but it has its relief
    };
    uint8_t hintsOf(std::string_view name);

    bool on();
    void newFrame();
    // Makes `into` (BGRA8 with levels, a render target) of `picture` and its levels. False: not in this frame, enough was made.
    bool make(nvrhi::ITexture* picture, uint8_t hints, nvrhi::ITexture* into);
    // The largest side one of them has. Else it is as large as the game's own picture: what is painted is told apart at the size the painters had.
    constexpr uint32_t kSide = 512;
}
