// The game's world files, read as the game keeps them in memory (formats: mappa\mondo.py). Mapped read-only:
// nothing here can change them.
#pragma once
#include "sacred/world.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Dati
{
    struct File
    {
        const uint8_t* data = nullptr;
        size_t size = 0;
        bool open(const std::wstring& path);
    };

    // Ascaron's container: a 256-byte header (entries at +4), an index of {type, offset, size}, the data.
    struct Pak
    {
        File file;
        uint32_t count = 0;
        bool open(const std::wstring& path);
        const uint8_t* entry(uint32_t i, uint32_t need) const;     // null: no such entry, or shorter
        uint32_t size(uint32_t i) const;
    };

    // One quad of a drawing as the game's frame table has it.
    struct FrameQuad
    {
        uint32_t texture;
        float right, bottom, left, top, u0, v0, u1, v1;
    };
    static_assert(sizeof(FrameQuad) == 36);

    struct Frame
    {
        uint32_t count = 0;
        std::vector<FrameQuad> quads;
    };

    // A sector's memory: the fields the renderer reads, at the game's offsets.
    struct SectorObject
    {
        uint8_t bytes[0x200] = {};
        std::vector<uint8_t> blob;
        uint8_t record[0x100] = {};         // the keyx record from +0x1E9 on
        bool dungeon = false;
        Sacred::Sector* game() { return reinterpret_cast<Sacred::Sector*>(bytes); }
    };

    // An entry of the game's own texture.pak.
    struct TextureEntry
    {
        uint8_t type = 0;
        uint16_t width = 0, height = 0;
        uint32_t offset = 0, size = 0;      // the entry's header, the data after it
    };

    bool open(const std::wstring& game, std::string& error);
    // The sector at (column, row), loaded and kept; null: the map has none there.
    SectorObject* sector(int column, int row);
    const uint8_t* staticRecord(uint32_t id);       // 64 bytes
    const uint8_t* item(uint32_t type);             // 128 bytes
    const uint8_t* layer(uint32_t id);              // 16 bytes
    const Frame* frame(uint32_t number);
    const std::vector<Sacred::TileDef>& tileDefs(); // `texture`: a handle of texture()
    uint32_t texture(const std::string& name);      // a handle for a texture's name, from 1 on
    const std::string& textureName(uint32_t handle);
    size_t textures();
    uint32_t textureAt(uint32_t index);             // the handle of the texture with this number in texture.pak, 0: none
    const TextureEntry* textureEntry(const std::string& name);  // null: texture.pak has none of this name
    const char* itemName(uint32_t type);            // into the record at +0x37
}
