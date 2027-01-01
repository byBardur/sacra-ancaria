#pragma once
#include "sacred/address.h"

#include <cstdint>

// What of the game Ancaria's windows read or call, beside what engine/sacred_addr.h has already. The same code as Sacred Gear's (src/gear/engine/gear_addr.h,
// whose notes say more), found by the same signatures: game_sigs.inc. But for the last one they change nothing: two tables, three pointers, the size of a thing,
// the place it would be worn in, the picture of a thing, the game's own memory for the strings it hands out.
namespace Panels::Addr
{
    // ENG 00AAB5E4: the types of all things and creatures. A record of 0x80 bytes each from its first byte on: +0x2E the kind, +0x6A the art a rune teaches.
    inline Sacred::Global<void*> g_pTypeManager{};
    // ENG 00AD4448: the containers, 0x1180 bytes each (facts_game.cpp).
    inline Sacred::Global<void*> g_pInventory{};
    // ENG 00428D60 (stdcall): how many cells a type of things takes.
    inline Sacred::Thiscall<uint32_t(void* unused, uint32_t type, uint16_t* w, uint16_t* h)> cItemType_size{};
    // ENG 0054ACC0: the place a type goes to on the creature, the first free one of a group; 0x13: none is free, or it is not for the creature.
    inline Sacred::Thiscall<uint32_t(void* creature, uint32_t itemType)> cCreature_equipSlot{};
    inline Sacred::Cdecl<void*(uint32_t bytes)> engine_alloc{};
    inline Sacred::Thiscall<void(void* unused, void* ptr, uint32_t count)> engine_free{};
    inline Sacred::Cdecl<void*()> modelRenderer_instance{};
    inline Sacred::Thiscall<void(void* renderer, void* device, uint32_t model0, uint32_t model1, int x, int y, uint32_t type, float scale, int a8, uint32_t flags, int a10, int a11)>
        modelRenderer_drawItem{};
    inline Sacred::Cdecl<void*()> renderFlags_instance{};
    inline Sacred::Thiscall<uint32_t(void* flags, uint32_t flag, uint32_t on)> renderFlags_set{};
    // The models of a type of things, for one that the game has none loaded for: the loader, what it calls the type's, and where they go back to. All five or none.
    inline Sacred::Cdecl<void*()> modelLoader_instance{};
    inline Sacred::Thiscall<uint8_t(void* loader, const char* name, uint32_t* models, void* description)> modelLoader_load{};
    inline Sacred::Thiscall<const char*(void* typeManager, uint32_t type)> cTypeManager_modelName{};
    inline Sacred::Thiscall<void*(void* typeManager, uint32_t type)> cTypeManager_modelDescription{};
    inline Sacred::Thiscall<void(void* renderer, uint32_t model0, uint32_t model1)> modelRenderer_free{};
    // The two tables of the arts: the combat arts, 0x78 bytes each, and the spells, 0x94.
    inline Sacred::Global<uint8_t> abilityTable1First{};
    inline Sacred::Global<uint8_t> abilityTable1End{};
    inline Sacred::Global<uint8_t> abilityTable2First{};
    inline Sacred::Global<uint8_t> abilityTable2End{};
    // ENG 00AD4B2C: what the combo master asks, by the number of runes in his places.
    inline Sacred::Global<uint32_t> masterPriceTable{};
    // ENG 009ECEB0: the pictures of the game's interface, 0x54 bytes each from number 0 on: +0x28 the texture, +0x2C where it lies in it (left, top, right, bottom).
    inline Sacred::Global<uint8_t> guiImages{};
    // ENG 017EEBCC: whoever keeps the particle systems, +0x18 the first of the pointers to them. An effect in the world has its own by number.
    inline Sacred::Global<void*> particleSystems{};
    // ENG 00580D00, on the numbers of a creature (+0x3A8): the function key that picks an art, 0x10E + 1 for F1, and the art that had it has none. 0x10E: this one has none.
    // It stands in what the hero knows and is saved with him.
    inline Sacred::Thiscall<void(void* numbers, uint32_t art, uint32_t key)> cStats_artKey{};
}
