#pragma once
#include "ui/panels/windows.h"

// The cards that open beside what the mouse is on: a thing beside the one the hero wears, a skill, an art, in plain words and with their numbers.
namespace Panels::Cards
{
    // Where a card goes: its bottom edge at `y` (up) or its top one. It keeps within the room.
    struct Place
    {
        float x = 0.0f, y = 0.0f;
        bool up = false;
        float top = 8.0f;       // ... and no higher than this
    };

    // The player may have moved the windows (arrange.h): the screen, and on it the window the next card speaks of, in pixels. A card that would reach beyond the
    // screen goes to that window's other side. `wide` 0: it stays where it belongs.
    struct Room
    {
        float wide = 0.0f, high = 0.0f, left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
    };
    void within(const Room& room);

    // A thing of the backpack, the chest or a stall. Too tall for the room over the backpack, it goes beside it (kAside). `says`: a line of ours below it.
    void thing(Source& source, const Thing& thing, Word where, Place place, const wchar_t* says = nullptr);
    // What the hero wears.
    void worn(Source& source, const Thing& thing, float x, float middle);
    void skill(Source& source, const Hero& hero, int id, float x, float y);
    // One of the six attributes, in the game's own words.
    void attribute(Source& source, const Hero& hero, int id, float x, float y);
    // The hero's gold, and that a click drops it.
    void gold(Source& source, const Hero& hero, float right, float y);
    // From here on things have the card the game has always written of them, without the one beside it.
    void plain(bool on);
    // What the game's sheet says of one of its lower rows; its right edge, and as near to `y` as the screen lets it.
    void detail(Source& source, Detail of, float right, float y);
    // `keys`: it stands on the page on which an art he knows can be given a key.
    void art(Source& source, const Hero& hero, int id, Place place, bool keys = false);
    // What one of the smith's three buttons adds, beside what the thing before him has now (null: nothing lies there).
    void work(Source& source, int button, const Thing* thing, Place place);
    // The button that makes it, the smith's or the combo master's: what the game says of it (the number of that text), what he asks for, -1: nothing yet.
    void make(Source& source, uint32_t says, int price, Place place);
    // The stable's window, where the game has it: a horse for sale beside the hero's own, or that one alone. Who keeps the stable and the words to click on are the
    // game's, drawn over it.
    void stable(Source& source, const Scene& scene);

    // The column between the backpack and the hero's sheet.
    constexpr Place kAside = {1236.0f, 60.0f, false};
}
