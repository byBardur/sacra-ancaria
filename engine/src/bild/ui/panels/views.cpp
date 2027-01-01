// The land from above (views.h).
#include "ui/panels/views.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "log.h"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <new>
#include <system_error>
#include <thread>

namespace Panels::Views
{
    namespace
    {
        // The picture "vedute" of the file: this, the places, then the JPEGs.
#pragma pack(push, 1)
        struct Header
        {
            char magic[4];              // "VED1"
            uint32_t cell, border;      // pixels: a picture's edge, and how many of them on each side are the neighbour's
            uint32_t levels;
            float unit;                 // the world's pixels in one of the finest pictures'; in the next ones twice as many
            uint32_t count;
            uint8_t below[1252];        // a bit for each of the world's hundred by hundred sectors, row by row
        };
        struct Place
        {
            uint32_t key, offset, bytes;
        };
#pragma pack(pop)
        static_assert(sizeof(Header) == 24 + 1252 && sizeof(Place) == 12);

        constexpr double kLeft = -307200.0;             // the world's westernmost corner
        constexpr DWORD kKept = 8000, kStale = 400;     // milliseconds: unseen for so long, one is given back; not asked for since, it isn't read any more
        constexpr size_t kMost = 48, kAtOnce = 3;       // kAtOnce: so many go to the graphics card in a frame

        constexpr uint32_t keyOf(bool below, uint32_t level, uint32_t x, uint32_t y) { return (below ? 1u << 31 : 0u) | level << 28 | y << 14 | x; }

        struct Cell
        {
            nvrhi::TextureHandle texture;
            DWORD asked = 0;
            bool failed = false;
        };
        struct Read
        {
            uint32_t key;
            bool good;
            DDrawRhi::Anc::Picture picture;
        };
        // What both threads use; never destroyed, as the reading one never ends.
        struct Shared
        {
            std::mutex lock;
            std::condition_variable news;
            std::map<uint32_t, DWORD> wanted;           // and when they were last asked for
            std::vector<Read> read;
        };
        Shared& shared()
        {
            static Shared* const s = new Shared;
            return *s;
        }

        std::atomic<int> g_state{0};                    // 0 not begun, 1 on its way, 2 there, -1 there is none
        Header g_header = {};                           // both only written before it is there
        std::vector<Place> g_places;
        std::map<uint32_t, Cell> g_cells;               // the drawing thread's

        const Place* placeOf(uint32_t key)
        {
            const auto it = std::lower_bound(g_places.begin(), g_places.end(), key, [](const Place& p, uint32_t k) { return p.key < k; });
            return it != g_places.end() && it->key == key ? &*it : nullptr;
        }

        uint32_t levelsOf(uint32_t cell)
        {
            uint32_t n = 1;
            while (n < 3 && (cell >> n) >= 32)
            {
                ++n;
            }
            return n;
        }

        void serve(FILE* f, uint64_t begins)
        {
            Shared& s = shared();
            const uint32_t levels = levelsOf(g_header.cell);
            for (;;)
            {
                uint32_t key = 0;
                {
                    std::unique_lock lock(s.lock);
                    s.news.wait(lock, [&] { return !s.wanted.empty(); });
                    // The coarsest first, they stand in for the others; then what was asked for last.
                    const DWORD now = GetTickCount();
                    std::erase_if(s.wanted, [&](const auto& w) { return now - w.second > kStale; });
                    const auto best = std::max_element(s.wanted.begin(), s.wanted.end(), [](const auto& a, const auto& b) {
                        const uint32_t la = a.first >> 28 & 7, lb = b.first >> 28 & 7;
                        return la != lb ? la < lb : a.second < b.second;
                    });
                    if (best == s.wanted.end())
                    {
                        continue;
                    }
                    key = best->first;
                    s.wanted.erase(best);
                }
                Read r{key, false, {}};
                try
                {
                    const Place* const p = placeOf(key);
                    std::vector<uint8_t> jpeg(p && p->bytes < 1u << 20 ? p->bytes : 0);
                    r.good = !jpeg.empty() && _fseeki64(f, static_cast<long long>(begins + p->offset), SEEK_SET) == 0 && std::fread(jpeg.data(), 1, jpeg.size(), f) == jpeg.size() &&
                        DDrawRhi::Anc::jpeg(jpeg, g_header.cell, g_header.cell, levels, r.picture);
                    std::scoped_lock lock(s.lock);
                    s.read.push_back(std::move(r));
                }
                catch (const std::bad_alloc&)           // 2 GB of addresses: later, then
                {
                    Sleep(500);
                }
            }
        }

        void open()
        {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const std::wstring file = DDrawRhi::Anc::path(L"minimappa.anc", L"ANCARIA_MINIMAPPA");
            DDrawRhi::Anc::Place at;
            FILE* f = nullptr;
            bool good = DDrawRhi::Anc::find(file, "vedute", at) && _wfopen_s(&f, file.c_str(), L"rb") == 0 && f && _fseeki64(f, static_cast<long long>(at.offset), SEEK_SET) == 0 &&
                std::fread(&g_header, sizeof(g_header), 1, f) == 1 && std::memcmp(g_header.magic, "VED1", 4) == 0 && g_header.cell > 2 * g_header.border && g_header.cell <= 1024 &&
                g_header.levels >= 1 && g_header.levels <= 7 && g_header.unit > 0.0f && g_header.count < 200000;
            if (good)
            {
                try
                {
                    g_places.resize(g_header.count);
                    good = std::fread(g_places.data(), sizeof(Place), g_places.size(), f) == g_places.size() && std::is_sorted(g_places.begin(), g_places.end(), [](const Place& a, const Place& b) { return a.key < b.key; });
                }
                catch (const std::bad_alloc&)
                {
                    good = false;
                }
            }
            LOG("Views: the land from above {}", good ? std::to_string(g_places.size()) + " pictures of it" : std::string("can't be read: there is no small map"));
            g_state = good ? 2 : -1;
            if (good)
            {
                serve(f, at.offset);        // does not come back
            }
            if (f)
            {
                std::fclose(f);
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
        }

        // The picture, if it is there; else it is asked for.
        nvrhi::ITexture* have(uint32_t key, DWORD now)
        {
            Cell& c = g_cells[key];
            c.asked = now;
            if (!c.texture && !c.failed)
            {
                Shared& s = shared();
                {
                    std::scoped_lock lock(s.lock);
                    if (std::none_of(s.read.begin(), s.read.end(), [key](const Read& r) { return r.key == key; }))
                    {
                        s.wanted[key] = now;
                    }
                }
                s.news.notify_one();
            }
            return c.texture.Get();
        }
    }

    bool ready()
    {
        if (g_state == 0)
        {
            g_state = 1;
            try
            {
                std::thread(open).detach();
            }
            catch (const std::system_error&)
            {
                g_state = -1;
            }
        }
        return g_state == 2;
    }

    bool failed() { return g_state < 0; }

    bool below(double column, double row)
    {
        const int c = static_cast<int>(column) / 64, r = static_cast<int>(row) / 64;
        const int bit = r * 100 + c;
        return g_state == 2 && c >= 0 && c < 100 && r >= 0 && r < 100 && (g_header.below[bit / 8] >> (bit % 8) & 1);
    }

    bool within(bool below, double left, double top, double right, double bottom, double sharp, std::vector<Piece>& out)
    {
        out.clear();
        if (g_state != 2)
        {
            return false;
        }
        const DWORD now = GetTickCount();
        const uint32_t top_ = g_header.levels - 1;
        uint32_t level = 0;
        while (level < top_ && g_header.unit * static_cast<double>(2u << level) <= sharp * 1.3)
        {
            ++level;
        }
        const double inner = g_header.cell - 2 * g_header.border;
        const float edge = static_cast<float>(g_header.border) / static_cast<float>(g_header.cell), room = 1.0f - 2.0f * edge;
        const auto sizeOf = [&](uint32_t l) { return inner * g_header.unit * static_cast<double>(1u << l); };
        bool whole = true;
        const double size = sizeOf(level);
        for (int y = std::max(0, static_cast<int>(std::floor(top / size))); y <= static_cast<int>(std::floor(bottom / size)); ++y)
        {
            for (int x = std::max(0, static_cast<int>(std::floor((left - kLeft) / size))); x <= static_cast<int>(std::floor((right - kLeft) / size)); ++x)
            {
                const uint32_t key = keyOf(below, level, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
                if (!placeOf(key))
                {
                    continue;       // there is no land
                }
                nvrhi::ITexture* picture = have(key, now);
                float u0 = 0.0f, v0 = 0.0f, part = 1.0f;
                for (uint32_t l = top_; l > level; --l)         // these are asked for even while nobody needs them: they are few
                {
                    have(keyOf(below, l, static_cast<uint32_t>(x) >> (l - level), static_cast<uint32_t>(y) >> (l - level)), now);
                }
                if (!picture)
                {
                    whole = false;
                    for (uint32_t l = level + 1; l <= top_ && !picture; ++l)
                    {
                        const uint32_t d = l - level;
                        const auto it = g_cells.find(keyOf(below, l, static_cast<uint32_t>(x) >> d, static_cast<uint32_t>(y) >> d));
                        if (it != g_cells.end() && it->second.texture)
                        {
                            picture = it->second.texture.Get();
                            part = 1.0f / static_cast<float>(1u << d);
                            u0 = part * static_cast<float>(x & ((1 << d) - 1));
                            v0 = part * static_cast<float>(y & ((1 << d) - 1));
                        }
                    }
                    if (!picture)
                    {
                        continue;
                    }
                }
                out.push_back({picture, x * size + kLeft, y * size, size, size, edge + room * u0, edge + room * v0, edge + room * (u0 + part), edge + room * (v0 + part)});
            }
        }
        return whole;
    }

    void frame()
    {
        if (g_state != 2)
        {
            return;
        }
        std::vector<Read> come;
        {
            Shared& s = shared();
            std::scoped_lock lock(s.lock);
            const size_t n = std::min(s.read.size(), kAtOnce);
            come.assign(std::make_move_iterator(s.read.begin()), std::make_move_iterator(s.read.begin() + static_cast<ptrdiff_t>(n)));
            s.read.erase(s.read.begin(), s.read.begin() + static_cast<ptrdiff_t>(n));
        }
        const DWORD now = GetTickCount();
        for (Read& r : come)
        {
            Cell& c = g_cells[r.key];
            c.asked = c.asked ? c.asked : now;
            if (!c.texture)
            {
                c.texture = r.good ? DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), r.picture, "the land from above") : nullptr;
                c.failed = !c.texture;
            }
        }
        for (auto it = g_cells.begin(); it != g_cells.end();)
        {
            const DWORD unseen = now - it->second.asked;
            if (unseen > kKept || (g_cells.size() > kMost && unseen > kStale))
            {
                if (it->second.texture)
                {
                    DDrawRhi::Context::forget(it->second.texture);
                }
                it = g_cells.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }
}
