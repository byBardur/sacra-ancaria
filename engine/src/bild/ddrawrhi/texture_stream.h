#pragma once
#include "ddraw9/d3d9_api.h"
#include "ddrawrhi/ancaria_pack.h"

#include <ddraw.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// [Render] TextureStreaming: the game's pak textures loaded by SacredBild, off the engine thread (perf/texture_loader.cpp
// takes the loader's place).
//
// cTextureLoader::load is replaced: it makes the surface as the game would, and returns at once. A worker thread reads
// the Texture*.pak entry, unpacks and converts it, and the next draw with the surface moves the pixels into its GPU
// texture; until then it draws as fully transparent. The GPU texture is the only copy (no system memory copy; a CPU
// access reads the entry again on the spot). The game's texture manager still decides what stays loaded: its budget
// ([Render] TextureBudgetMB) and least-recently-used eviction release the surfaces.
//
// Entries of a type not handled here, and textures replaced by a loose file in PAK\, load as before.
namespace DDrawRhi::TextureStream
{
    // A texture's entry in a Texture*.pak.
    struct Source
    {
        uint8_t slot = 0;       // 0: texture.pak, n: texture<n-1>.pak
        uint8_t type = 0;       // 0-2: 16 bit rows, 4: the same zlib-packed, 6: 32 bit rows
        uint16_t width = 0, height = 0;
        uint32_t offset = 0;    // of the entry's header in the pak
        uint32_t size = 0;      // of the data after the header
        const AncariaPack::Picture* picture = nullptr;  // Ancaria's picture in the entry's place (it may be larger)

        uint32_t bytesPerPixel() const { return type == 6 ? 4 : 2; }
    };

    struct Job
    {
        enum State
        {
            Queued,
            Loading,    // a thread has taken it
            Ready,      // `upload` holds the pixels
            Uploaded,
            Failed,
            Released,   // was Ready, but the pixels went into arrays only (Surface::releaseStreamPixels): read again if drawn
        };

        Source source;
        d9::D3DFORMAT format = {};      // the surface's
        DDPIXELFORMAT pixelFormat = {};
        bool native = false;            // the texture takes the pak's 16-bit pixels as they are
        std::vector<uint8_t> upload;    // BGRA8, width * 4 a row; native: width * 2; a picture: its levels
        std::vector<uint8_t> relief;    // a picture's, BC5; a sheet of the ground's own (AncariaPack::reliefOfGround)
        std::atomic<State> state{Queued};
        int64_t queued = 0;             // QueryPerformanceCounter
        uint32_t counted = 0;           // of its pixels, those in waiting()

        // A picture with a relief (a sheet of the world's objects): it goes to the graphics card as soon as it is unpacked
        // (Surface::uploadReady), and is counted while it waits for that.
        bool goesAhead() const { return source.picture && source.picture->reliefBytes; }
        void letGo();                   // of the pixels
        ~Job() { letGo(); }
    };

    // The bytes unpacked for the world's objects that have not gone to the graphics card yet. The game's process has 2 GB of
    // addresses: over a limit the workers slow down.
    int64_t waiting();

    // The name of a texture in capitals, the accented letters of Windows-1252 too (six of the game's have one), as the launcher writes
    // them (Mods.Mark).
    std::string upper(std::string_view name);
    // True if somebody else's mod brought the slot's entry of this name: a skin in a pak of its own, a changed texture.pak. Ancaria's
    // picture of that name leaves it alone.
    bool someoneElses(uint8_t slot, std::string_view name);
    // True if the entry at `offset` of the slot's pak carries this name.
    bool entryNamed(uint8_t slot, uint32_t offset, const char* name, size_t length);
    // The entry's pixels in the surface's format, rows packed; false if the pak can't be read or unpacked.
    bool read(const Source& source, std::vector<uint8_t>& pixels);
    // Hands the job to the workers; one only they still hold (its surface went away) is skipped.
    void queue(const std::shared_ptr<Job>& job);
    // The job done now: on this thread if no worker has taken it, else after the one that has.
    void finish(Job& job);
    // A streamed texture was read again for CPU access (logged now and then).
    void countReadOnTheSpot();
}
