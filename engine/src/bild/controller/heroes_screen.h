#pragma once

// [UI] HeroesPage: while the game asks for the hero of a new game, ui/heroes_page.h's page stands in for its window with the eight statues, for the mouse,
// the keys and the controller. What the player asks for there is done by the window itself, as if he had clicked on it.
namespace HeroesScreen
{
    // Wraps the window's vtable; call inside a Patch transaction, after Overlay::install.
    void install();
}
