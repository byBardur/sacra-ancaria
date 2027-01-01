#pragma once

// The hero answers at once ([Input] Ready; RE_NOTES.md "The creatures' clock"). In 2004 every creature thinks once in 106 ms: an order is seen to at its next step, and of
// what follows a thing done (a walk at its end, the halt, the stand, the blow) every part waits for one step more. From the click to the swing that is a quarter of a second,
// and more where he had to run first. Here the hero takes those parts one after the other as soon as he can. Only what he does next: nothing that goes by the time
// (the length of a swing, poisons, what heals) goes any faster, and between two swings he waits as he always did. Never in a network game.
namespace Ready
{
    void install();     // within the Patch transaction
    void onFrame();
}
