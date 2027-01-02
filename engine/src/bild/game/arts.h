#pragma once

// The combat arts and the spells of the heroes in Sacra Ancaria ([Game] Arts). In the game of 2004 a level more of an art makes it far slower to recharge (3
// seconds for a Hard Hit, 18 or 24 for a blessing), so whoever reads his runes can use it less and less. Here
//   what hurts takes a sixth of that more with every level (half a second for most blows), and grows in strength by three tenths (a blow), seven (several blows at
//   one foe), half (a spell) or three quarters (a spell that is ready again at once) of what it did: over time it does somewhat more than before, in every hero's hand;
//   whatever strengthens, guards, calls, binds or changes the hero takes a third of it (two thirds, where it would never go out), and is as strong and lasts as long
//   as before.
// At level 1 every art is what it was. Into a combo go only those that strengthen the hero.
//
// The recharge follows from the level whenever the hero's values are worked out: the two functions everybody asks for it answer with the new one, and the game goes on
// to shorten it by what he has learned (concentration and its like, 0x566070). Nobody may write over that; when the setting changes he is worked out again. The strength
// stands in two tables of the program's memory, which are as they were again for a network game. A savegame has nothing of it but the recharge of the combos, which
// the game adds up when one is made: it is added up again wherever it isn't what it would be, in Vanilla too.
namespace Arts
{
    struct Recharge
    {
        float first, step;                  // seconds: first + step * level
    };

    bool wanted();                          // the setting, or without one: in Sacra Ancaria
    bool on();                              // ... and it holds now: everything was found, and it is a game of one's own
    Recharge recharge(int art, Recharge was);       // what the game's table has -> as it is now
    bool inCombos(int art);                 // it strengthens the hero; while it isn't on: any
    void install();                         // in the caller's Patch transaction
    void frame();                           // once a frame of the world, on the game's thread
}
