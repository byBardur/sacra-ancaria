#pragma once
#include "controller/keys.h"

#include <array>
#include <cstdint>

// [Input] Walk: the hero walks on W A S D, or on the arrows, and the mouse's buttons fight. Held down the left one strikes again and again toward the pointer: whom the weapon
// reaches that way, else the air; the right one does it with the art. Where there is something to do under the pointer (people, things on the ground, chests, doors) a click is
// the game's as always. Everything goes through the orders the game's own mouse gives, so nothing is stronger or quicker than by hand.
namespace KeyPlay
{
    enum : int { Mouse, Letters, Arrows };

    void install();             // call inside a Patch transaction, after UiCanvas
    bool possible();            // with this game
    bool on();
    // The keys for up, left, down and right. The letters go by their place on the keyboard: Z Q S D on a French one.
    std::array<uint8_t, 4> keys(int walk);
    // What the game has on the keys of `to` moves to free ones; what those of `from` had comes home.
    void rearrange(Keys::Map& map, int from, int to);

    // The window's thread: a key of the keyboard. True: it walks.
    bool key(uint8_t key, bool down);
    // The game's events: a button of the mouse over the world, the pointer in the screen's pixels (0 left, 2 right). True: the game does not get it.
    bool press(uint32_t button, bool down, int x, int y);

    void onFrame();             // the presenting thread, after Controller::onFrame
}
