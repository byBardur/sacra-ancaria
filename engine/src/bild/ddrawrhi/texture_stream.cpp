#include "ddrawrhi/texture_stream.h"
#include "ddrawrhi/context.h"
#include "log.h"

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

        // The file the game reads as this pak: version.dll hands it those in remaster\ and in the folders of the mods that are on.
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
            using AncariaPath = const char*(WINAPI*)(const char* name, char* buffer);
            static const AncariaPath ask = [] {
                constexpr wchar_t kName[] = L"version.dll";     // the game's, not the one of Windows that it loads itself
                wchar_t beside[MAX_PATH + std::size(kName)];
                const DWORD n = GetModuleFileNameW(nullptr, beside, MAX_PATH);
                wchar_t* const name = n && n < MAX_PATH ? std::wcsrchr(beside, L'\\') : nullptr;
                if (name)
                {
                    std::wmemcpy(name + 1, kName, std::size(kName));
                }
                const HMODULE module = name ? GetModuleHandleW(beside) : nullptr;
                return module ? reinterpret_cast<AncariaPath>(GetProcAddress(module, "AncariaPath")) : nullptr;
            }();
            char buffer[MAX_PATH];
            return ask ? ask(path, buffer) : path;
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

        std::atomic<int64_t> g_waiting{0};
        constexpr int64_t kMostWaiting = 96 << 20;

        std::atomic<uint32_t> g_loaded{0}, g_onTheSpot{0};
        std::atomic<uint64_t> g_waitMicros{0};

        void run(Job& job)
        {
            thread_local std::vector<uint8_t> pixels;
            const Source& s = job.source;
            const uint32_t pitch = s.width * s.bytesPerPixel();
            if (s.picture ? !AncariaPack::read(*s.picture, job.upload, &job.relief) : !read(s, pixels))
            {
                job.state.store(Job::Failed, std::memory_order_release);
                LOG("Texture streaming: a {}x{} texture could not be read (pak {}, offset {})", s.width, s.height, s.slot, s.offset);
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
            if (converted && job.goesAhead())
            {
                job.counted = static_cast<uint32_t>(job.upload.size() + job.relief.size());
                g_waiting += job.counted;
            }
            job.state.store(converted ? Job::Ready : Job::Failed, std::memory_order_release);
            const uint32_t n = ++g_loaded;
            if (n >= 64 && !(n & (n - 1)))     // 64, 128, 256, ...
            {
                LOG("Texture streaming: {} textures loaded in the background, {:.2f} ms from request to ready on average; "
                    "{} read on the spot", n, g_waitMicros.load() / 1000.0 / n, g_onTheSpot.load());
            }
        }

        void work(Workers& workers)
        {
            SetThreadDescription(GetCurrentThread(), L"SacredBild textures");
            for (;;)
            {
                // The frames send some to the graphics card meanwhile. Never for good: they may have stopped.
                for (int i = 0; i < 30 && g_waiting.load(std::memory_order_relaxed) > kMostWaiting; ++i)
                {
                    Sleep(8);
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
                    run(*job);
                }
            }
        }
    }

    void Job::letGo()
    {
        std::vector<uint8_t>().swap(upload);
        std::vector<uint8_t>().swap(relief);
        g_waiting -= counted;
        counted = 0;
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
        if (slot >= kSlots)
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
            Workers* made = new Workers;    // never freed: the threads live as long as the process
            // Ancaria's pictures are three to five times the bytes of the game's.
            const unsigned count = AncariaPack::present() ? std::clamp(std::thread::hardware_concurrency() / 3, 1u, 6u)
                : std::clamp(std::thread::hardware_concurrency() / 4, 1u, 3u);
            for (unsigned i = 0; i < count; ++i)
            {
                std::thread(work, std::ref(*made)).detach();
            }
            LOG("Texture streaming: {} worker threads", count);
            return made;
        }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        job->queued = now.QuadPart;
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
            run(job);
            return;
        }
        while (job.state.load(std::memory_order_acquire) == Job::Loading)
        {
            SwitchToThread();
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
