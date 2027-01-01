// The guide's film (recorder.h): each frame is copied into one of a few read-back textures; once the card is done with it, a thread of its own writes the mapped memory
// into the pipe, so that the game waits for neither.
#include "ddrawrhi/recorder.h"
#include "ddrawrhi/context.h"
#include "display/focus.h"
#include "render/film_clock.h"
#include "render/tour_guide.h"
#include "ui/voices.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace DDrawRhi::Recorder
{
    namespace
    {
        constexpr int kSlots = 8;

        struct Slot
        {
            nvrhi::StagingTextureHandle texture;
            uint64_t serial = 0;
            const uint8_t* bits = nullptr;      // mapped, while the thread writes it
            size_t pitch = 0;
            std::atomic<bool> taken{false}, written{false};
        };
        Slot g_slots[kSlots];
        std::deque<int> g_copied;               // recorded, the card may still work on them
        std::mutex g_mutex;
        std::condition_variable g_cv;
        std::deque<int> g_queue;                // for the thread; -1: the end
        std::atomic<bool> g_started{false}, g_read{false}, g_broken{false}, g_ended{true};
        bool g_over = false;
        int g_seconds = 0;
        What g_what = What::All;
        double g_begin = 0.0, g_rate = 60.0;
        int64_t g_sent = 0;
        nvrhi::TextureHandle g_worded;          // the world, with the words drawn into it
        std::string g_lines;                    // of Capture\\record.txt
        uint32_t g_width = 0, g_height = 0;

        double seconds()
        {
            LARGE_INTEGER now, second;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&second);
            return static_cast<double>(now.QuadPart) / static_cast<double>(second.QuadPart);
        }

        bool put(HANDLE pipe, const uint8_t* data, size_t size)
        {
            while (size)
            {
                DWORD done = 0;
                if (!WriteFile(pipe, data, static_cast<DWORD>(std::min<size_t>(size, 8u << 20)), &done, nullptr) || !done)
                {
                    return false;
                }
                data += done;
                size -= done;
            }
            return true;
        }

        void write()
        {
            const HANDLE pipe = CreateNamedPipeW(L"\\\\.\\pipe\\SacraAncaria", PIPE_ACCESS_OUTBOUND, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 32u << 20, 0, 0, nullptr);
            if (pipe == INVALID_HANDLE_VALUE)
            {
                LOG("Recorder: no pipe ({})", GetLastError());
                g_broken = true;
                return;
            }
            LOG("Recorder: waiting for a reader, {} seconds of {}x{} at {}", g_seconds, g_width, g_height, g_rate);
            if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED)
            {
                g_read = true;
            }
            while (g_read && !g_broken)
            {
                int i = -1;
                {
                    std::unique_lock lock(g_mutex);
                    g_cv.wait(lock, [] { return !g_queue.empty() || g_broken; });
                    if (!g_broken)
                    {
                        i = g_queue.front();
                        g_queue.pop_front();
                    }
                }
                if (i < 0)
                {
                    break;
                }
                Slot& s = g_slots[i];
                const size_t row = size_t(g_width) * 4;
                bool good = true;
                if (s.pitch == row)
                {
                    good = put(pipe, s.bits, row * g_height);
                }
                else
                {
                    for (uint32_t y = 0; y < g_height && good; ++y)
                    {
                        good = put(pipe, s.bits + y * s.pitch, row);
                    }
                }
                g_broken = g_broken || !good;
                s.written = true;
            }
            FilmClock::end();
            FlushFileBuffers(pipe);
            CloseHandle(pipe);
            if (FILE* f = nullptr; fopen_s(&f, "Capture\\record.txt", "w") == 0)
            {
                fwrite(g_lines.data(), 1, g_lines.size(), f);
                fclose(f);
            }
            LOG("Recorder: over, {} frames{}", g_sent, g_broken ? "; the reader went away or was too slow" : "");
            g_ended = true;
        }

        // Its number, when it was shown, and where the pointer stood on it: that is not in the picture, Windows draws it.
        void note(double now)
        {
            POINT p = {};
            if (!TourGuide::pointer(p.x, p.y))
            {
                GetCursorPos(&p);
                ScreenToClient(Focus::window(), &p);
            }
            char line[96];
            const int n = sprintf_s(line, "%lld 1 %.6f %ld %ld\n", static_cast<long long>(g_sent), now, p.x, p.y);
            g_lines.append(line, static_cast<size_t>(std::max(n, 0)));
        }

        void hand(int i)
        {
            {
                std::scoped_lock lock(g_mutex);
                g_queue.push_back(i);
            }
            g_cv.notify_one();
        }

        void breaks()
        {
            {
                std::scoped_lock lock(g_mutex);
                g_broken = true;
            }
            g_cv.notify_one();
        }

        // What the thread has written is free again, what the card has copied goes to the thread.
        void turnOver()
        {
            nvrhi::IDevice* dev = Context::device();
            for (Slot& s : g_slots)
            {
                if (s.written)
                {
                    dev->unmapStagingTexture(s.texture);
                    s.bits = nullptr;
                    s.written = false;
                    s.taken = false;
                }
            }
            while (!g_copied.empty() && Context::serialDone(g_slots[g_copied.front()].serial))
            {
                Slot& s = g_slots[g_copied.front()];
                s.bits = static_cast<const uint8_t*>(dev->mapStagingTexture(s.texture, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &s.pitch));
                if (s.bits)
                {
                    hand(g_copied.front());
                }
                else
                {
                    s.taken = false;
                }
                g_copied.pop_front();
            }
        }
    }

    void start(int seconds, What what, double rate)
    {
        if (seconds <= 0 || (g_started && !g_ended))
        {
            return;
        }
        // One after the other as many as one likes; what the last one left mapped the next frame gives back.
        g_started = false;
        {
            std::scoped_lock lock(g_mutex);
            g_queue.clear();
        }
        for (Slot& s : g_slots)
        {
            s.written = s.written || s.bits;        // a reader that went away left it so
        }
        g_read = g_broken = false;
        g_over = false;
        g_begin = 0.0;
        g_sent = 0;
        g_width = g_height = 0;
        g_lines.clear();
        CreateDirectoryW(L"Capture", nullptr);
        g_seconds = seconds;
        g_what = what;
        g_rate = std::clamp(rate, 10.0, 240.0);
        g_ended = false;
        g_started = true;
    }

    bool runs(What what)
    {
        return g_started && !g_ended && g_what == what;
    }

    void world(nvrhi::ITexture* picture)
    {
        if (!picture || (!runs(What::World) && !runs(What::Words)))
        {
            return;
        }
        if (g_what == What::World)
        {
            frame(picture);
            return;
        }
        if (!g_worded)
        {
            nvrhi::TextureDesc desc = picture->getDesc();
            desc.setIsRenderTarget(true).setIsUAV(false).setInitialState(nvrhi::ResourceStates::RenderTarget).setKeepInitialState(true).setDebugName("the world and its words");
            g_worded = Context::device()->createTexture(desc);
        }
        if (g_worded)
        {
            Context::commands()->copyTexture(g_worded, nvrhi::TextureSlice(), picture, nvrhi::TextureSlice());
            Voices::drawRhi(g_worded);
            frame(g_worded);
        }
    }

    void frame(nvrhi::ITexture* picture)
    {
        if (!g_started || !picture)
        {
            return;
        }
        nvrhi::IDevice* dev = Context::device();
        const nvrhi::TextureDesc& desc = picture->getDesc();
        if (!g_width)
        {
            g_width = desc.width;
            g_height = desc.height;
            std::thread(write).detach();
        }
        turnOver();
        if (!g_read || g_over || g_broken || desc.width != g_width || desc.height != g_height)
        {
            return;
        }
        const double now = seconds();
        if (g_begin == 0.0)
        {
            g_begin = now;
            FilmClock::begin(g_rate);
            LOG("Recorder: the first frame");
        }
        if (g_sent >= static_cast<int64_t>(g_seconds * g_rate))
        {
            if (g_copied.empty())
            {
                g_over = true;
                FilmClock::end();
                hand(-1);
            }
            return;
        }
        // Every frame of the game is one of the film: its time goes on by the same for each (film_clock.h), and where the reader is behind the game waits for it.
        const auto room = [] { return std::ranges::find_if(g_slots, [](const Slot& s) { return !s.taken; }); };
        auto slot = room();
        while (slot == std::end(g_slots) && !g_broken)
        {
            Sleep(1);
            turnOver();
            slot = room();
            if (seconds() - now > 5.0)
            {
                breaks();
            }
        }
        if (slot == std::end(g_slots))
        {
            return;
        }
        if (!slot->texture)
        {
            slot->texture = dev->createStagingTexture(nvrhi::TextureDesc().setWidth(g_width).setHeight(g_height)
                .setFormat(nvrhi::Format::BGRA8_UNORM).setDebugName("film read-back"), nvrhi::CpuAccessMode::Read);
            if (!slot->texture)
            {
                LOG("Recorder: no memory for the frames");
                breaks();
                return;
            }
        }
        note(now);
        ++g_sent;
        slot->taken = true;
        slot->serial = Context::recordingSerial();
        Context::commands()->copyTexture(slot->texture, nvrhi::TextureSlice(), picture, nvrhi::TextureSlice());
        g_copied.push_back(static_cast<int>(slot - g_slots));
    }
}
