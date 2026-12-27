// render/frame_hooks.cpp compiled once more, to hook only what a frame of the world goes through.
#include "render/frame_hooks.cpp"
#include "gioco.h"

void Gioco::Frame::connect()
{
    Patch::begin();
    Patch::hook(g_origWorldRender, Addr::cWorldView0_render, &hookWorldRender, "cWorldView0::render");
    Patch::commit();
}

bool Gioco::Frame::worldDrawn()
{
    return std::exchange(g_worldDrawn, false);
}

void Gioco::Frame::smooth()
{
    if (!g_worldSmooth)
    {
        smoothWorld(DeviceProxy::instance());
    }
}
