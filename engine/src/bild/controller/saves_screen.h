#pragma once

// [UI] SavesPage: while the game's savegame window is open, ui/saves_page.h's page stands in for it, for the mouse, the keys and the controller. What the
// player asks for there is done by the window itself (loading in the menus, going back) or by the engine as its quick keys ask it (saving.h).
namespace SavesScreen
{
    // Wraps the window's vtable; call inside a Patch transaction, after Overlay::install.
    void install();
}
