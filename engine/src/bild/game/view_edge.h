#pragma once

namespace Sacred
{
    struct cWorldView;
}

// Marks in the map keep the game's view away from the world's edges: near them the view stands aside of whom it follows. At a place by the edge that no
// game leads to (30, 1000) they push it to where the map has no sector at all, and the game, which doesn't ask, crashes (ENG 0062AC30). At another
// (3763, 2922) the hero is left outside of the picture. In both the view stays at whom it follows; anywhere else nothing changes.
namespace ViewEdge
{
    void install();
    // Before the game draws its world.
    void beginFrame(Sacred::cWorldView* view);
}
