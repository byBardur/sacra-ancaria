#include "ddrawrhi/texture_stream.h"
#include "background.h"
#include "ddrawrhi/context.h"
#include "game/files.h"
#include "log.h"
#include "room.h"

#include <libdeflate.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <new>
#include <string>
#include <thread>

namespace DDrawRhi::TextureStream
{
    namespace
    {
        constexpr uint32_t kHeader = 0x50;      // of a pak entry
        constexpr int kSlots = 32;

        // Opened on first use, kept; reads give their position, so any thread may use them.
        std::mutex g_pakMutex;
        HANDLE g_paks[kSlots] = {};

        // The file the game reads as this pak.
        std::string pakPath(uint8_t slot)
        {
            char path[64];
            if (slot)
            {
                std::snprintf(path, sizeof(path), ".\\PAK\\texture%02d.pak", slot - 1);
            }
            else
            {
                std::snprintf(path, sizeof(path), ".\\PAK\\texture.pak");
            }
            return GameFiles::opened(path);
        }

        HANDLE pak(uint8_t slot)
        {
            if (slot >= kSlots)
            {
                return INVALID_HANDLE_VALUE;
            }
            std::scoped_lock lock(g_pakMutex);
            if (!g_paks[slot])
            {
                const std::string path = pakPath(slot);
                g_paks[slot] = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                if (g_paks[slot] == INVALID_HANDLE_VALUE)
                {
                    LOG("Texture streaming: {} cannot be opened; its textures load as before", path);
                }
            }
            return g_paks[slot];
        }

        bool readAt(HANDLE file, uint64_t offset, void* into, uint32_t bytes)
        {
            OVERLAPPED at = {};
            at.Offset = static_cast<DWORD>(offset);
            at.OffsetHigh = static_cast<DWORD>(offset >> 32);
            DWORD done = 0;
            return file != INVALID_HANDLE_VALUE && ReadFile(file, into, bytes, &done, &at) && done == bytes;
        }

        struct Workers
        {
            std::mutex mutex;
            std::condition_variable wake;
            std::deque<std::shared_ptr<Job>> jobs;
        };

        std::atomic<int64_t> g_waiting{0};      // the world's objects on their way to the graphics card
        constexpr int64_t kMostWaiting = 96 << 20;

        // These and the sheets of the ground: two hundred of them, 340 MB, where a place has just been loaded.
        std::atomic<int64_t> g_unpacked{0};
        constexpr int64_t kMostUnpacked = 384 << 20, kSomeUnpacked = 8 << 20;

        std::mutex g_restingMutex;
        std::vector<std::weak_ptr<Job>> g_resting;      // the pictures that have been asked for and not drawn yet

        std::atomic<uint32_t> g_loaded{0}, g_onTheSpot{0};
        std::atomic<uint64_t> g_waitMicros{0};

        void run(Job& job)
        {
            thread_local std::vector<uint8_t> pixels;
            const Source& s = job.source;
            const uint32_t pitch = s.width * s.bytesPerPixel();
            if (s.picture ? !AncariaPack::read(*s.picture, job.upload, &job.relief) : !read(s, pixels))
            {
                // A disk that was busy, a moment without memory: the next draws with it ask again, twice.
                const bool again = ++job.failures < 3;
                LOG("Texture streaming: a {}x{} texture could not be read (pak {}, offset {}{}{}){}", s.width, s.height, s.slot, s.offset,
                    s.picture ? ", Ancaria's " : "", s.picture ? std::string_view(s.picture->name, strnlen(s.picture->name, sizeof(s.picture->name))) : std::string_view{},
                    again ? "; once more when it is drawn" : "");
                job.letGo();
                job.state.store(again ? Job::Released : Job::Failed, std::memory_order_release);
                return;
            }
            bool converted = true;
            if (s.picture)
            {
                // As it is. The ground's shape comes with its sheet.
                if (const AncariaPack::Picture* shape = AncariaPack::reliefOfGround(*s.picture))
                {
                    AncariaPack::read(*shape, pixels, &job.relief);
                }
            }
            else if (job.native)
            {
                job.upload.assign(pixels.begin(), pixels.end());
            }
            else
            {
                job.upload.resize(size_t(s.width) * s.height * 4);
                converted = toBgra8(job.format, job.pixelFormat, pixels.data(), static_cast<int>(pitch), s.width, s.height,
                    job.upload.data(), s.width * 4u);
            }
            LARGE_INTEGER now, frequency;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&frequency);
            g_waitMicros += static_cast<uint64_t>((now.QuadPart - job.queued) * 1000000 / frequency.QuadPart);
            if (converted && s.picture)
            {
                const uint32_t bytes = static_cast<uint32_t>(job.upload.size() + job.relief.size());
                job.counted = bytes;
                g_unpacked += bytes;
                if (job.goesAhead())
                {
                    g_waiting += bytes;
                }
            }
            job.ready = GetTickCount64();
            job.state.store(converted ? Job::Ready : Job::Failed, std::memory_order_release);
            const uint32_t n = ++g_loaded;
            if (n >= 64 && !(n & (n - 1)))     // 64, 128, 256, ...
            {
                LOG("Texture streaming: {} textures loaded in the background, {:.2f} ms from request to ready on average; "
                    "{} read on the spot", n, g_waitMicros.load() / 1000.0 / n, g_onTheSpot.load());
            }
        }

        // The game's process has 2 GB of addresses: a picture there is no room for now is asked for again by the next draw with it
        // (Surface::streamUpload). Thrown out of a thread, the exception would end the game.
        void runIfRoom(Job& job)
        {
            try
            {
                run(job);
            }
            catch (const std::bad_alloc&)
            {
                job.letGo();
                job.state.store(Job::Released, std::memory_order_release);
                noRoom();
            }
        }

        void work(Workers& workers)
        {
            SetThreadDescription(GetCurrentThread(), L"SacredBild textures");
            for (;;)
            {
                // The frames send some to the graphics card meanwhile. Never for good: they may have stopped.
                for (int i = 0; i < 80 && (g_waiting.load(std::memory_order_relaxed) > kMostWaiting ||
                    g_unpacked.load(std::memory_order_relaxed) > Room::share(kSomeUnpacked, kMostUnpacked, 2)); ++i)
                {
                    Sleep(3);
                }
                std::shared_ptr<Job> job;
                {
                    std::unique_lock lock(workers.mutex);
                    workers.wake.wait(lock, [&] { return !workers.jobs.empty(); });
                    job = std::move(workers.jobs.front());
                    workers.jobs.pop_front();
                }
                Job::State expected = Job::Queued;
                if (job.use_count() > 1 && job->state.compare_exchange_strong(expected, Job::Loading))
                {
                    runIfRoom(*job);
                }
            }
        }
    }

    void Job::letGo()
    {
        std::vector<uint8_t>().swap(upload);
        std::vector<uint8_t>().swap(relief);
        const uint32_t bytes = counted.exchange(0);
        g_unpacked -= bytes;
        if (goesAhead())
        {
            g_waiting -= bytes;
        }
    }

    namespace
    {
        constexpr uint64_t kPatience = 450;         // ms
        std::atomic<uint32_t> g_absent{0};
        uint64_t g_leapt = 0;
    }

    void leapt()
    {
        g_leapt = GetTickCount64();
    }

    void absent()
    {
        g_absent.fetch_add(1, std::memory_order_relaxed);
    }

    uint32_t missing()
    {
        return g_absent.load(std::memory_order_relaxed);
    }

    bool holds()
    {
        const uint32_t missing = g_absent.exchange(0, std::memory_order_relaxed);
        if (!g_leapt)
        {
            return false;
        }
        const uint64_t passed = GetTickCount64() - g_leapt;
        if (missing && passed < kPatience)
        {
            return true;
        }
        LOG("Texture streaming: another place, shown after {} ms{}", passed, missing ? ", not all of it" : "");
        g_leapt = 0;
        return false;
    }

    void settle()
    {
        static uint64_t s_next = 0;
        const uint64_t now = GetTickCount64();
        if (now < s_next)
        {
            return;
        }
        s_next = now + 200;
        static uint32_t s_full = 0;
        if (const uint32_t n = Room::timesFull(); n != s_full)
        {
            s_full = n;
            LOG("Memory: there was none left, {} times so far", n);
        }
        const bool tight = Room::left() < 192 << 20;
        std::scoped_lock lock(g_restingMutex);
        std::erase_if(g_resting, [&](const std::weak_ptr<Job>& weak) {
            const std::shared_ptr<Job> job = weak.lock();
            if (!job)
            {
                return true;
            }
            const Job::State state = job->state.load(std::memory_order_acquire);
            if (state == Job::Queued || state == Job::Loading)
            {
                return false;
            }
            if (state != Job::Ready)
            {
                return true;
            }
            if (job->goesAhead() || now - job->ready < 1000)
            {
                return false;
            }
            if (!tight)
            {
                g_unpacked -= job->counted.exchange(0);
                return false;
            }
            if (Taken taken(job.get()); taken)
            {
                job->letGo();
                taken.after = Job::Released;
            }
            return true;
        });
    }

    void giveBack()
    {
        // Also from a thread that holds the lock: then without.
        std::unique_lock lock(g_restingMutex, std::try_to_lock);
        if (!lock)
        {
            return;
        }
        for (const std::weak_ptr<Job>& weak : g_resting)
        {
            const std::shared_ptr<Job> job = weak.lock();
            if (Taken taken(job.get()); taken)
            {
                job->letGo();
                taken.after = Job::Released;
            }
        }
    }

    int64_t waiting()
    {
        return g_waiting.load(std::memory_order_relaxed);
    }

    std::string upper(std::string_view name)
    {
        std::string key(name);
        for (char& c : key)
        {
            const uint8_t b = uint8_t(c);
            c = (b >= 'a' && b <= 'z') || (b >= 0xE0 && b <= 0xFE && b != 0xF7) ? char(b - 32) : c;
        }
        return key;
    }

    bool someoneElses(uint8_t slot, std::string_view name)
    {
        // Whose each pak is. The game came with texture.pak and texture03.pak: if somebody changed one by hand, the launcher wrote into
        // remaster\mod\ which entries are not the game's. The others in remaster\ are Ancaria's, but for those in remaster\mod\.
        struct Pak
        {
            enum { Unknown, Ours, Theirs, Some } whose = Unknown;
            std::vector<std::string> names;     // Some: upper case, sorted
        };
        static Pak paks[kSlots];
        static std::mutex mutex;
        if (slot >= kSlots || !GameFiles::othersMods())
        {
            return false;
        }
        std::scoped_lock lock(mutex);
        Pak& p = paks[slot];
        if (p.whose == Pak::Unknown)
        {
            const std::string path = pakPath(slot);
            std::string low = path;
            std::transform(low.begin(), low.end(), low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
            const bool mod = low.find("\\remaster\\mod\\") != std::string::npos, ancarias = !mod && low.find("\\remaster\\") != std::string::npos;
            p.whose = ancarias ? Pak::Ours : Pak::Theirs;
            if (!mod && !ancarias && (!slot || slot == 4))
            {
                std::ifstream list(".\\remaster\\mod\\" + path.substr(path.find_last_of('\\') + 1) + ".txt");
                p.whose = list ? Pak::Some : Pak::Ours;
                for (std::string line; std::getline(list, line);)
                {
                    if (!line.empty() && line.back() == '\r')
                    {
                        line.pop_back();
                    }
                    if (!line.empty() && line.front() != '#')
                    {
                        p.names.push_back(line);
                    }
                }
                std::sort(p.names.begin(), p.names.end());
            }
            if (p.whose != Pak::Ours)
            {
                LOG("Texture streaming: pak {} is of another mod; {} pictures stay as it has them", slot,
                    p.whose == Pak::Theirs ? std::string("all its") : std::to_string(p.names.size()));
            }
        }
        if (p.whose != Pak::Some)
        {
            return p.whose == Pak::Theirs;
        }
        return std::binary_search(p.names.begin(), p.names.end(), upper(name));
    }

    bool entryNamed(uint8_t slot, uint32_t offset, const char* name, size_t length)
    {
        char header[kHeader] = {};
        return length <= sizeof(header) && readAt(pak(slot), offset, header, sizeof(header)) && std::strncmp(header, name, length) == 0;
    }

    bool read(const Source& s, std::vector<uint8_t>& pixels)
    {
        const size_t bytes = size_t(s.width) * s.height * s.bytesPerPixel();
        if (s.picture)
        {
            // The level of the entry's size, in the entry's format.
            thread_local std::vector<uint8_t> color;
            const AncariaPack::Picture& p = *s.picture;
            uint32_t level = 0;
            size_t at = 0;
            while (level < p.levels && (p.width >> level) > s.width)
            {
                at += size_t(p.width >> level) * (p.height >> level) * 4;
                ++level;
            }
            if (level == p.levels || (p.width >> level) != s.width || (p.height >> level) != s.height || !AncariaPack::read(p, color, nullptr))
            {
                return false;
            }
            AncariaPack::unblock(p, color);
            pixels.resize(bytes);
            if (s.bytesPerPixel() == 4)
            {
                std::memcpy(pixels.data(), color.data() + at, bytes);
                return true;
            }
            uint16_t* out = reinterpret_cast<uint16_t*>(pixels.data());
            const uint8_t* in = color.data() + at;
            for (size_t i = 0; i < size_t(s.width) * s.height; ++i, in += 4)
            {
                const auto four = [](uint8_t v) { return static_cast<uint16_t>((v * 15 + 127) / 255); };
                out[i] = static_cast<uint16_t>(four(in[0]) | four(in[1]) << 4 | four(in[2]) << 8 | four(in[3]) << 12);
            }
            return true;
        }
        pixels.resize(bytes);
        const HANDLE file = pak(s.slot);
        if (s.type != 4)
        {
            return readAt(file, uint64_t(s.offset) + kHeader, pixels.data(), static_cast<uint32_t>(bytes));
        }
        thread_local std::vector<uint8_t> packed;
        thread_local libdeflate_decompressor* decompressor = libdeflate_alloc_decompressor();
        packed.resize(s.size);
        if (!decompressor || !readAt(file, uint64_t(s.offset) + kHeader, packed.data(), s.size))
        {
            return false;
        }
        size_t in = 0, out = 0;
        const libdeflate_result result = libdeflate_zlib_decompress_ex(decompressor, packed.data(), packed.size(), pixels.data(),
            pixels.size(), &in, &out);
        if (result != LIBDEFLATE_SUCCESS)
        {
            return false;
        }
        std::fill(pixels.begin() + out, pixels.end(), uint8_t(0));
        return true;
    }

    void queue(const std::shared_ptr<Job>& job)
    {
        static Workers* const workers = [] {
            Room::install(&giveBack);
            Workers* made = new Workers;    // never freed: the threads live as long as the process
            // Ancaria's pictures are three to five times the bytes of the game's.
            const unsigned count = AncariaPack::present() ? std::clamp(std::thread::hardware_concurrency() / 3, 1u, 6u)
                : std::clamp(std::thread::hardware_concurrency() / 4, 1u, 3u);
            unsigned at = 0;
            while (at < count && background(work, std::ref(*made)))
            {
                ++at;
            }
            LOG("Texture streaming: {} worker threads{}", at, at < count ? ", there was no room for more" : "");
            return made;
        }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        job->queued = now.QuadPart;
        if (job->source.picture)
        {
            std::scoped_lock lock(g_restingMutex);
            g_resting.push_back(job);
        }
        {
            std::scoped_lock lock(workers->mutex);
            workers->jobs.push_back(job);
        }
        workers->wake.notify_one();
    }

    void finish(Job& job)
    {
        Job::State expected = Job::Queued;
        if (job.state.compare_exchange_strong(expected, Job::Loading))
        {
            runIfRoom(job);
            return;
        }
        while (job.state.load(std::memory_order_acquire) == Job::Loading)
        {
            SwitchToThread();
        }
    }

    void noRoom()
    {
        static std::atomic<uint32_t> s_times{0};
        const uint32_t n = ++s_times;
        if (!(n & (n - 1)))     // 1, 2, 4, 8, ...
        {
            try
            {
                LOG("Texture streaming: no memory for a picture, {} times so far", n);
            }
            catch (const std::bad_alloc&)
            {
                // nor for the line
            }
        }
    }

    void countReadOnTheSpot()
    {
        const uint32_t n = ++g_onTheSpot;
        if (!(n & (n - 1)))
        {
            LOG("Texture streaming: {} textures read on the spot for CPU access", n);
        }
    }
}
