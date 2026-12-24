#pragma once
#include "ddrawrhi/ancaria_pack.h"

#include <cstdint>
#include <string_view>

// [Render] TextureStreaming: sacred.exe's cTextureLoader::load replaced for its pak textures. It makes the surface as the
// game would and hands the entry to DDrawRhi::TextureStream (ddrawrhi/texture_stream.h).
namespace TextureLoader
{
    void install();
    // The name of an entry of the game's table of textures (cTexture + 0x10), as MOUSE_MAIN.TGA; empty before the first texture is loaded.
    std::string_view name(uint32_t index);
    // Ancaria's picture for that entry; null where there is none, or where another mod brought its own.
    const DDrawRhi::AncariaPack::Picture* picture(uint32_t index);
}
