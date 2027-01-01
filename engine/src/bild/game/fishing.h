#pragma once
#include <cstdint>

namespace Sacred
{
    struct cCreature;
    struct cEngine;
}

// [Render] Fishing, in Sacra Ancaria and alone, not in a network game: every merchant with weapons has a fishing rod (game/things.h). With it in his hand the hero
// casts the line when water close by is clicked, a river, a lake or the sea; when the float goes down, the next click pulls it in. What hangs on it is a fish, now
// and then gold, or something nobody misses. He gets better at it with everything he catches: ten levels, kept in the savegame.
namespace Fishing
{
    bool wanted();          // the setting, or without one: in Sacra Ancaria
    void install();         // in no Patch transaction
    void frame();           // once a frame of the world, as soon as the game has drawn it, on its thread

    // The hero is told to go to a place, the world's units (controller/click_walk.cpp). True: that was for the rod, and he stays where he is.
    bool clicked(Sacred::cEngine* engine, Sacred::cCreature* hero, int32_t x, int32_t y);
    void ordered();         // he is told something else
    // Who walks with the keys or a gamepad sends him nowhere with a click: the same for a place under his pointer, and out of the line's reach he goes there.
    bool pointed(Sacred::cEngine* engine, Sacred::cCreature* hero, int32_t x, int32_t y);
    // And with no pointer at all: the nearest water that way, on the screen. True: there is some, or his line is out.
    bool ahead(Sacred::cEngine* engine, Sacred::cCreature* hero, float x, float y);
}
