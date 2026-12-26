// Drawings between two of their pictures (moves.h).
#include "ddrawrhi/moves.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/bindless.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/surface.h"
#include "log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <future>
#include <mutex>
#include <system_error>
#include <vector>

namespace DDrawRhi::Moves
{
    namespace
    {
        // What the shader reads (ff.hlsl's MOVES), in elements of 16 bytes: this, then the pieces of both.
        struct Block
        {
            float part = 0.0f;
            uint32_t counts = 0;            // the first picture's pieces | the second's << 8
            uint32_t other = 0;             // without pieces: the second picture's entry in the texture table
            uint32_t ways = 0;              // the map's entry; 0: none
            float mapX = 0.0f, mapY = 0.0f, mapW = 0.0f, mapH = 0.0f;   // the map in its sheet, in coordinates
            float left = 0.0f, top = 0.0f;  // the drawing's corner that the map begins at
            float scale = 0.0f;             // texels of the map per pixel of the drawing
            float most = 0.0f;              // how far the ends of its scale go, the game's pixels
        };
        static_assert(sizeof(Block) == 48);
        struct Part
        {
            uint32_t from, to;              // left | top << 16
            uint32_t corner;                // u | v << 8
            uint32_t entries;               // the sheet's | its relief's << 16
        };
        static_assert(sizeof(Part) == 16);

        struct Entry
        {
            uint32_t number = 0;
            Block block;
            std::vector<Part> parts;
            std::vector<nvrhi::TextureHandle> textures;     // what the parts name, to be ready for reading when they are drawn
            uint64_t serial = 0;            // the submission it goes with
            uint32_t at = 0, epoch = 0;     // where place() put it, and in which command list
        };
        // Kept for some frames, so that draws held back find theirs: a frame has one for every kind of drawing that moves in it.
        constexpr uint32_t kEntries = 1024;
        std::vector<Entry> g_entries;       // number % kEntries
        uint32_t g_frame = 1;
        uint32_t g_last = 0, g_kept = 0;    // the last one made, and the last whose textures are let go

        // One drawing's maps in MOTI's sheet.
#pragma pack(push, 1)
        struct Ways
        {
            uint32_t first;                 // its first picture (mixed.pak)
            uint16_t pictures, cell;        // how many; the drawing's pixels for a texel
            int16_t left, top;              // the corner of its box
            uint16_t w, h, x, y, across;    // a map's texels, where the first lies, how many side by side
            uint16_t none;
            float most;
            uint32_t none2;
        };
#pragma pack(pop)
        static_assert(sizeof(Ways) == 32);

        struct Maps
        {
            std::vector<Ways> ways;         // by their first picture
            std::vector<uint8_t> pixels;    // until they are on the graphics card
            uint32_t w = 0, h = 0;
            nvrhi::TextureHandle sheet;
        };

        // MOTI: a picture of 32 bits, whose first rows are a table: "MOT1", how many, 0, 0, then the Ways.
        Maps readMaps()
        {
            Maps m;
            const AncariaPack::Picture* p = AncariaPack::find("MOTI");
            uint32_t head[4] = {};
            if (!p || p->kind != 1 || p->blocks || p->levels != 1 || !AncariaPack::read(*p, m.pixels, nullptr) || m.pixels.size() < sizeof(head))
            {
                return {};
            }
            std::memcpy(head, m.pixels.data(), sizeof(head));
            const uint32_t most = static_cast<uint32_t>((m.pixels.size() - sizeof(head)) / sizeof(Ways));
            if (std::memcmp(head, "MOT1", 4) != 0 || head[1] > most)
            {
                LOG("Drawings that move: their sheet is damaged or of another version; they only fade");
                return {};
            }
            m.w = p->width;
            m.h = p->height;
            m.ways.resize(head[1]);
            std::memcpy(m.ways.data(), m.pixels.data() + sizeof(head), m.ways.size() * sizeof(Ways));
            std::erase_if(m.ways, [&m](const Ways& w) {
                const uint32_t down = w.across ? (w.pictures + w.across - 1u) / w.across : 0u;
                return !w.pictures || !w.cell || !w.across || w.x + uint32_t(w.across) * w.w > m.w || w.y + down * w.h > m.h;
            });
            std::sort(m.ways.begin(), m.ways.end(), [](const Ways& a, const Ways& b) { return a.first < b.first; });
            LOG("Drawings that move: the ways of {} of them", m.ways.size());
            return m;
        }

        // Read aside (prepare) and on the graphics card before the first of them is drawn (newFrame); until then they only fade.
        std::future<Maps> g_reading;
        Maps g_maps;

        Entry& next()
        {
            if (g_entries.empty())
            {
                g_entries.resize(kEntries);
            }
            g_last += g_last == 0xFFFFFFFFu ? 2 : 1;        // never 0
            Entry& e = g_entries[g_last % kEntries];
            e.number = g_last;
            e.block = {};
            e.parts.clear();
            e.textures.clear();
            e.serial = Context::recordingSerial();
            e.at = e.epoch = 0;
            return e;
        }

        // The texture's entry in the table; it stays alive as long as `e`.
        uint32_t named(Entry& e, nvrhi::ITexture* texture)
        {
            if (!texture)
            {
                return 0;       // the white one: no relief
            }
            if (std::find(e.textures.begin(), e.textures.end(), texture) == e.textures.end())
            {
                e.textures.push_back(texture);
            }
            return Bindless::texture(texture);
        }

        void put(Entry& e, const Piece* pieces, size_t count)
        {
            const auto both = [](int a, int b) { return (static_cast<uint32_t>(a) & 0xFFFF) | static_cast<uint32_t>(b) << 16; };
            for (size_t i = 0; i < count; ++i)
            {
                const Piece& p = pieces[i];
                Surface* surface = Surface::from(p.sheet);
                nvrhi::ITexture* texture = surface ? surface->texture() : nullptr;
                const uint32_t color = named(e, texture), relief = named(e, surface ? surface->relief() : nullptr);
                e.parts.push_back({both(p.left, p.top), both(p.right, p.bottom), p.u | uint32_t(p.v) << 8, color | relief << 16});
            }
        }
    }

    bool ready(const Piece* pieces, size_t count)
    {
        return std::all_of(pieces, pieces + count, [](const Piece& p) {
            const Surface* surface = Surface::from(p.sheet);
            return surface && !surface->pending();
        });
    }

    uint32_t add(const Piece* a, size_t countA, const Piece* b, size_t countB, float part, uint32_t first, uint32_t picture)
    {
        if (!countA || !countB || countA > 255 || countB > 255)
        {
            return 0;
        }
        std::scoped_lock lock(Context::lock());
        Entry& e = next();
        put(e, a, countA);
        put(e, b, countB);
        e.block.part = std::clamp(part, 0.0f, 1.0f);
        e.block.counts = static_cast<uint32_t>(countA | countB << 8);
        const Maps& m = g_maps;
        const auto way = std::lower_bound(m.ways.begin(), m.ways.end(), first, [](const Ways& w, uint32_t n) { return w.first < n; });
        if (first && m.sheet && way != m.ways.end() && way->first == first && way->most > 0.0f)
        {
            const uint32_t k = picture % way->pictures;
            e.block.ways = named(e, m.sheet);
            e.block.mapX = static_cast<float>(way->x + k % way->across * way->w) / static_cast<float>(m.w);
            e.block.mapY = static_cast<float>(way->y + k / way->across * way->h) / static_cast<float>(m.h);
            e.block.mapW = static_cast<float>(way->w) / static_cast<float>(m.w);
            e.block.mapH = static_cast<float>(way->h) / static_cast<float>(m.h);
            e.block.left = way->left;
            e.block.top = way->top;
            e.block.scale = 1.0f / static_cast<float>(way->cell);
            e.block.most = way->most;
        }
        return e.number;
    }

    uint32_t add(IDirectDrawSurface7* b, float part)
    {
        Surface* surface = Surface::from(b);
        if (!surface || surface->pending())
        {
            return 0;
        }
        std::scoped_lock lock(Context::lock());
        Entry& e = next();
        e.block.part = std::clamp(part, 0.0f, 1.0f);
        e.block.other = named(e, surface->texture());
        return e.block.other ? e.number : 0;
    }

    uint32_t frame()
    {
        return g_frame;
    }

    void prepare(bool wait)
    {
        static const bool s_asked = [] {
            try
            {
                g_reading = std::async(std::launch::async, readMaps);
            }
            catch (const std::system_error&)
            {
                LOG("Drawings that move: no thread to read their ways; they only fade");
            }
            return true;
        }();
        static_cast<void>(s_asked);
        if (wait && g_reading.valid())
        {
            g_reading.wait();
        }
    }

    void newFrame()
    {
        ++g_frame;
        if (g_last - g_kept > kEntries)
        {
            g_kept = g_last - kEntries;
        }
        while (g_kept != g_last && Context::serialDone(g_entries[(g_kept + 1) % kEntries].serial))
        {
            g_entries[++g_kept % kEntries].textures.clear();
        }
        if (g_reading.valid() && g_reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            g_maps = g_reading.get();
            Maps& m = g_maps;
            if (!m.pixels.empty())
            {
                m.sheet = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(m.w).setHeight(m.h).setFormat(nvrhi::Format::BGRA8_UNORM)
                    .setDebugName("drawings that move").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
                if (m.sheet)
                {
                    Context::commands()->writeTexture(m.sheet, 0, 0, m.pixels.data(), size_t(m.w) * 4);
                }
                std::vector<uint8_t>().swap(m.pixels);
            }
        }
    }

    uint32_t place(uint32_t number)
    {
        if (!number || g_entries.empty() || g_entries[number % kEntries].number != number)
        {
            return 0;
        }
        Entry& e = g_entries[number % kEntries];
        e.serial = Context::recordingSerial();
        for (const nvrhi::TextureHandle& texture : e.textures)
        {
            Context::commandsKeepPending()->sample(texture);
        }
        if (e.at && e.epoch == Context::epoch())
        {
            return e.at;
        }
        Context::Upload room;
        const uint32_t bytes = static_cast<uint32_t>(sizeof(Block) + e.parts.size() * sizeof(Part));
        do
        {
            if (!Context::upload(bytes, room))
            {
                return 0;
            }
        } while (!room.offset);     // the ring's very first place reads as none
        std::memcpy(room.data, &e.block, sizeof(Block));
        std::copy(e.parts.begin(), e.parts.end(), reinterpret_cast<Part*>(room.data + sizeof(Block)));
        e.at = room.offset / 16;
        e.epoch = Context::epoch();
        return e.at;
    }
}
