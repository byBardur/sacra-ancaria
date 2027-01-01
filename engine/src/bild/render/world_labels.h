#pragma once
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

// The Alt labels (item, object and NPC names, dialog texts) are drawn by the game in screen pixels at the size it had
// at 1024x768, so on a 4k screen they are tiny. cWorldView_drawOverheadLabels is bracketed here, and while it runs the
// device proxy scales each label's pretransformed vertices about the label's own anchor (bottom center of its
// background quad), so the label grows upward from where the game put it. [UI] LabelScale: 0 = by screen height
// (1 up to 1080p, then in proportion), else the factor.
//
// The game draws them last into the world, so Ancaria's light lay on them too: snow and night made them unreadable. On the NVRHI backend what the
// game draws there is only kept (its function goes on as ever: it also finds out where the mouse can touch them), and drawn over the lit world:
// ddrawrhi/names.h, with a soft dark edge. [UI] LabelBand, LabelShadow. The lines that rise over a place (gold, experience) go the same way, and so does the
// name beside the pointer of whatever it is over. The name of what a quest wants is pink where it lies, as the line that rises when it falls.
namespace WorldLabels
{
    // Queues the hook in the caller's Patch transaction.
    void install();

    // True while the labels of this thread are being drawn and the factor is not 1, or they are kept.
    bool active();

    // The world is about to be drawn: the labels that come with it are kept until draw().
    void begin();
    // A draw of the game's while they are, `texture` the one set: true if it is kept, and not to be drawn now.
    bool keep(D3DPRIMITIVETYPE type, DWORD fvf, const void* verts, DWORD count, IDirectDrawSurface7* texture);
    // What was kept, over the frame, now that the world in it is finished.
    void draw();

    // Where the light draws the world beside the game's place (WorldLight, whole pixels of the frame), the labels go along.
    void beside(float x, float y);

    // The vertices of a pretransformed draw (`stride` bytes each, x and y first) scaled about the label's anchor, in a
    // buffer of this thread that holds until the next call. `textured` is whether a texture is set: an untextured quad is
    // a label's background and sets the anchor, the glyphs after it use it.
    const void* scale(const void* verts, DWORD count, DWORD stride, bool textured);
}
