#pragma once
#include "ddraw9/d3d9_api.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/figures.h"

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
        uint8_t hints = Figures::kUnknown;      // what its name tells of what it is made of (figures.h)
        uint32_t snows = 0;     // one of the map's pictures of the land: how much snow its corners take (render/snowfall.h's takesPicture)
        uint32_t shines = 0;    // one of the pictures of the spells: its color (render/glints.h's of)
        bool ofMap = false;     // one of those, under the earth or above it ([UI] MapInk)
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
            Failed,     // three times: never asked for again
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
        uint64_t ready = 0;             // when they were there (GetTickCount64)
        std::atomic<uint32_t> counted{0};       // of a picture's pixels, those the workers go by
        int failures = 0;               // how often it could not be read

        // A picture with a relief (a sheet of the world's objects): it goes to the graphics card as soon as it is unpacked
        // (Surface::uploadReady), and is counted while it waits for that.
        bool goesAhead() const { return source.picture && source.picture->reliefBytes; }
        void letGo();                   // of the pixels
        ~Job() { letGo(); }
    };

    // The pixels of a job that is Ready, as long as this lives; then the job is Ready again, or what `after` says. Without it they may be
    // let go meanwhile, for want of memory (giveBack).
    struct Taken
    {
        explicit Taken(Job* job)
        {
            Job::State ready = Job::Ready;
            if (job && job->state.compare_exchange_strong(ready, Job::Loading, std::memory_order_acquire))
            {
                m_job = job;
            }
        }
        ~Taken()
        {
            if (m_job)
            {
                m_job->state.store(after, std::memory_order_release);
            }
        }
        Taken(const Taken&) = delete;
        Taken& operator=(const Taken&) = delete;
        explicit operator bool() const { return m_job != nullptr; }

        Job::State after = Job::Ready;

    private:
        Job* m_job = nullptr;
    };

    // The bytes unpacked for the world's objects that have not gone to the graphics card yet. The game's process has 2 GB of
    // addresses: over a limit the workers slow down.
    int64_t waiting();
    // Once a frame. Sheets of the ground beyond the edge of the screen stay unpacked until it gets there: after a second the workers no
    // longer wait for them, and where little memory is left they are read again when they are drawn.
    void settle();
    // The view has leapt to another place (a portal, a door, a game that was loaded). What stands there would come up in pieces: the window
    // keeps what it shows until a frame has all of its pictures, for not quite half a second at most.
    void leapt();
    // Something is drawn whose picture has not come yet.
    void absent();
    // How often that was in this frame so far.
    uint32_t missing();
    // Asked once for every frame, before it is shown: not this one.
    bool holds();

    // Memory ran out: everything unpacked that has not been drawn goes. It is read again when it is.
    void giveBack();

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
    // Memory for a picture was refused: it is asked for again later (logged now and then).
    void noRoom();
    // A streamed texture was read again for CPU access (logged now and then).
    void countReadOnTheSpot();
}
