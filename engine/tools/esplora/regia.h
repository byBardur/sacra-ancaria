#pragma once
#include <functional>
#include <string>

struct IDirectDraw7;
struct IDirectDrawSurface7;
class DeviceProxy;

namespace Regia
{
    // --regia[=it|en|...[,scala=1.4][,ancora=0][,posti=1..5][,sposta=1]]: windows that draw, write, listen and answer as the game's do go through the DLL's own code (ui_windows, ui_anchor, ui_canvas,
    // ui/panels/panels.cpp); what is left of them on the screen, what gets to them of the clicks and the keys and what comes of it is looked at.
    // scala: [UI] Scale; ancora=0: [UI] Anchor; posti: how many places for weapons and arts the bar has; sposta: the player has put the windows elsewhere.
    // `picture(name)` keeps the screen as it is. 0: all as it should be.
    int test(IDirectDraw7* ddraw, IDirectDrawSurface7* target, DeviceProxy* proxy, int w, int h, const std::string& language, const std::function<void(const char*)>& picture);
}
