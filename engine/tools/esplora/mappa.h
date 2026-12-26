#pragma once
#include <functional>

struct IDirectDraw7;
struct IDirectDrawSurface7;
class DeviceProxy;

namespace Mappa
{
    // The world map around (x, y) of the game's sheet, 2048x2816; `picture` is called with it on the target. `symbols`: test symbols on it, checked. 0: all right.
    // `more`: called with a name for each of the other views the test goes through (the whole sheet, from near).
    int test(IDirectDraw7* ddraw, IDirectDrawSurface7* target, DeviceProxy* proxy, int w, int h, double x, double y, bool symbols,
        const std::function<void()>& picture, const std::function<void(const char*)>& more = {});
}
