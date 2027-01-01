#pragma once
#include <cstddef>
#include <cstdint>

struct IDirect3DDevice7;
namespace DDraw9::Skin { struct Draw; }
namespace nvrhi { class ITexture; }
namespace Sacred { struct cObject; }

// The hero's mounts as their window shows them (ui/panels/steed.h): by themselves on a small stage, with all they wear, turned as one likes. The game has no
// picture of a mount but the one in the world; the pieces of that are listened to while it is drawn, and drawn once more with a light and an eye of their own.
namespace SteedFigure
{
    void wants(uint32_t id);            // its pieces are to be kept, for a while

    // WorldLight's hook of the models: this one is being drawn now, and stands there; nullptr: no longer.
    void drawn(const Sacred::cObject* object, float x, float y, float ground);
    bool waits();                       // the one that is being drawn is wanted
    // GpuSkin: a piece of it; `points`: where some of its vertices lie now, x, y and z of each.
    void piece(IDirect3DDevice7* real, const DDraw9::Skin::Draw& piece, const float (*points)[3], size_t count);

    // `turn`: degrees, 0: it looks at who looks at it, more: to its left. Drawn anew if the game has drawn it since the last time, else as it was. On the thread
    // that draws, when nobody else does; null: it hasn't been seen yet.
    nvrhi::ITexture* picture(uint32_t id, float turn, int width, int height);
    void forget();                      // all of them: the window is closed
}
