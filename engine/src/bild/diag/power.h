#pragma once

// What Windows says about the PC's power, for the log: on the mains or on battery, its plan and mode, whether the link to the graphics card may
// sleep. A laptop's card that is short of power, or that has to wake its link in a hurry, can stop just as the work comes.
namespace Power
{
    // One line, `when` in it ("at the start").
    void note(const char* when);

    // Looks every few seconds, for as long as the game runs, and notes it again when the plug is pulled or put in or Windows starts or stops saving.
    void watch();
}
