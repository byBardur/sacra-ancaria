#pragma once

// [Game] NamesToggle: a tap of Alt (L3 on a controller) switches the names over everything on or off, holding it shows them as ever. Only the places
// that draw names, and that ask which name the pointer is on, hear of it. What else asks for Alt gets the key itself: with it down a click on an
// enemy is no attack, and a thing on the ground is taken before whoever stands on it.
namespace NamesToggle
{
    void install();
}
