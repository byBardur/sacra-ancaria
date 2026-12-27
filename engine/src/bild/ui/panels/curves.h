#pragma once
#include "ui/panels/words.h"

#include <cstdint>
#include <span>
#include <string>

// What a hero's skill gives at a level: the game's own curves, read out of bin\Balance.bin. A curve is three numbers a, m, c:
//   value(L) = a + (c - a) * 2 * (L - 1) / ((L - 1) + m), rounded down
// (checked against 48 public values out of 48, and against the numbers of two saved heroes).
namespace Panels::Curves
{
    struct Effect
    {
        Word what;
        uint8_t curve;      // 0..37 from the file's word 17 on, 38..42 from its word 1184 on
    };

    // The file is there and holds the curves this knows (reads it the first time).
    bool ready();
    // What a skill raises; empty: not known, its card shows the game's text alone.
    std::span<const Effect> of(int skill);
    // In percent; 0 below the first level.
    int at(const Effect& effect, int level);
    std::wstring shown(const Effect& effect, int level);    // "+13%"
    // What Weapon Lore, Magic Lore and Ballistics add to damage, not rounded: 1.155 for 115.5%. Not a number: the file doesn't have it.
    double more(int skill, int level);
}
