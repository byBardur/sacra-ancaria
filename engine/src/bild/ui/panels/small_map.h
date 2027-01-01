#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nvrhi
{
    class ITexture;
}

// The small map ([UI] SmallMap): the land around the hero as it looks from above, round, in a frame of the interface's own at the top right beside his portrait, always
// there. On it who he is and where he looks, his foes as far as he sees them, who goes along with him, who has something for him, sells or forges, the mounts he has left
// somewhere, and where his quests lead: a thing too far off for the glass is an arrow at its rim. The wheel shows more or less of the land, a click opens the world map.
namespace Panels::SmallMap
{
    enum class Sign : uint8_t       // in the order of agenti\minimappa\segni.py
    {
        Hero, Foe, Friend, Mate, Goal, Toward, Gate, Asks,
        Mount, Stable, Smith, Merchant, Master, Boss, Arena, Caravan,
        Orcs, Closer, Farther
    };
    struct Mark
    {
        Sign sign = Sign::Foe;
        double x = 0.0, y = 0.0;                // the world's pixels: 48 * (column - row), 24 * (column + row)
        uint32_t tint = 0xFFFFFFFF;
        bool stays = false;                     // when it lies beyond the glass its arrow stands at the rim
        std::wstring says;                      // with the pointer on it
    };
    struct Shown
    {
        float scale = 1.0f;                     // pixels to a line of the 1440
        float x = 0.0f, y = 0.0f;               // the middle, in pixels
        double heroX = 0.0, heroY = 0.0;
        float toX = 1.0f, toY = 0.0f;           // where he looks, on the screen; of the length 1
        double reach = 4000.0;                  // of the world's pixels, from the middle to the rim
        float hour = 12.0f;
        bool below = false;                     // he is under the ground
        bool over = false;                      // the pointer is on it, there:
        float pointerX = 0.0f, pointerY = 0.0f;     // in lines, from the middle
        std::vector<Mark> marks;
    };
    // The land and the frame are there. The first call starts to read them.
    bool ready();
    // DDrawRhi::Context lock held. For tools\esplora, too.
    void draw(const Shown& what, nvrhi::ITexture* target);

    // The game's, on the thread that draws, once the portraits are there.
    void frame();
    // How far from the right end of the screen its left one is, in lines; 0: it isn't there.
    float leftEnd();
    // Either thread; in the screen's pixels.
    bool covers(int x, int y);
    bool button(uint32_t bit, bool down, int x, int y);
    bool wheel(int delta);
}
