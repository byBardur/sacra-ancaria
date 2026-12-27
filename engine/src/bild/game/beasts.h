#pragma once
#include <cstdint>

// The box of a horse, under the pointer and at the stable, names its class: "Horse Class: Light Riding Horse". The beasts of Nuova
// Ancaria have names of their own, which the game never writes: for them it says "Savage Mount: Corvombra", both from the texts of that
// mode. Only the words change; without those texts nothing does.
namespace Beasts
{
    // Call inside a Patch transaction, after the addresses are resolved.
    void install();
    // The object of the horse the stable's window was opened for the last time, 0: none yet.
    uint32_t shown();
}
