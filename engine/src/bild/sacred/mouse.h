#pragma once
#include "engine/sacred_addr.h"

#include <cstddef>
#include <cstdint>

// The mouse (cMouse, one instance): the cursor the UI and the world poll, and the cursor image drawn at it.
namespace Sacred
{
    // What is drawn at the mouse (made by ENG 006546E0, drawn by 006548A0): a picture of 64x64 whose corner goes to its position plus the offset, or the thing that
    // hangs from it, as a model.
    struct cMouseImage
    {
        enum : uint16_t { Item = 2 };   // a thing, drawn as a model
        uint16_t flags;
        int16_t x, y;
        int16_t width, height;          // 0: 64
        uint16_t _0A;
        uint32_t texture;
        float u0, v0, u1, v1;
        uint32_t models[2];             // of a thing: loaded for this image alone
        uint32_t type;
    };
    static_assert(offsetof(cMouseImage, texture) == 0x0C && offsetof(cMouseImage, u0) == 0x10 && offsetof(cMouseImage, models) == 0x20 && offsetof(cMouseImage, type) == 0x28);

    // What hangs from it.
    struct cMouseItem
    {
        uint16_t kind;                  // 1: a thing, 2 and 3: a combat art
        uint16_t _02;
        uint32_t id;                    // of a thing: the object's number; of an art: its own
        uint32_t type;
    };

    struct cMouse
    {
        // setPosition (ENG 006554E0, called on WM_MOUSEMOVE) copies x/y to the drawn position first, then sets them;
        // with bit 0 of the flags it clamps them to `clamp` instead when the previous position was outside it.
        uint16_t flags;
        uint8_t _02[2];
        int32_t x, y;
        int32_t drawnX, drawnY;
        int32_t clamp[4];           // left, top, right, bottom
        uint8_t lock[0x18];         // a CRITICAL_SECTION: the image is made and deleted under it, by the window's thread, too
        uint8_t _3C[0x64 - 0x3C];
        cMouseImage* cursorImage;   // getCursorPos writes its outputs only while this is set
        cMouseItem* heldItem;       // the item the cursor carries
        uint32_t pointed;           // the object under the cursor, 0: none

        // In flags: the left button is held. Only the window procedure sets and clears it (button messages); a
        // player's follow-the-cursor walk (move executor ENG 004F4770, at 004F681A) ends as soon as it is clear.
        static constexpr uint16_t leftHeld = 0x100;
        static constexpr uint16_t rightHeld = 0x200;

        // Made on first use.
        static cMouse* instance() { return Addr::cMouse_instance(); }

        // The drawn cursor's top-left corner (drawn position minus the cursor's hot spot); writes nothing while no
        // cursor image is set.
        void cursorPos(int& left, int& top) { Addr::cMouse_getCursorPos(this, &left, &top); }
    };
    static_assert(offsetof(cMouse, x) == 0x04 && offsetof(cMouse, drawnX) == 0x0C && offsetof(cMouse, clamp) == 0x14 && offsetof(cMouse, lock) == 0x24);
    static_assert(offsetof(cMouse, cursorImage) == 0x64 && offsetof(cMouse, heldItem) == 0x68 && offsetof(cMouse, pointed) == 0x6C);
}
