// The world map's painting on the NVRHI backend (mappa.h): reads its pieces one after the other and draws the part on the screen with
// shaders/mappa.hlsl.
#include "ddrawrhi/mappa.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/pipelines.h"
#include "rhi/rhi.h"
#include "log.h"

#include "ddrawrhi/shaders/mappa_shaders.inc"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace DDrawRhi::Mappa
{
    namespace
    {
        using F = nvrhi::Format;

        constexpr int kColumns = 4, kRows = 6, kPieces = kColumns * kRows;
        constexpr float kPiece = 512.0f, kEdge = 4.0f;      // units; the edge is repeated around each piece
        constexpr uint32_t kSmall = 520;                    // a small piece's lines: the game's own pixels
        constexpr uint32_t kForget = 1800;                  // frames after the map's last one

        // mappa.hlsl's constants.
        struct Constants
        {
            uint32_t dim[2];
            float origin[2];
            float limits[4];
            float scale;
            uint32_t ready;
            float unused[2];
        };
        static_assert(sizeof(Constants) == 48);

        // All pieces at one size, one layer each.
        struct Sheet
        {
            nvrhi::TextureHandle texture;
            uint32_t ready = 0;     // a bit for each piece
            uint32_t lines = 0;     // of a piece, as read
        };

        struct State
        {
            int ready = 0;          // 0 not tried, 1 ready, -1 unavailable
            Sheet fine, small;
            Sheet finer;            // for a map seen from nearer: takes the place of the fine ones once it shows all of the screen
            bool finerFails = false;
            std::shared_ptr<Anc::Reading> reading;
            int piece = -1;         // that is being read
            Sheet* readsInto = nullptr;
            uint32_t lines = 0;     // of a piece, as the last view asks for; 0: the small ones do
            nvrhi::TextureHandle nothing, out;
            nvrhi::SamplerHandle clamp;
            nvrhi::BindingLayoutHandle layout;
            nvrhi::ComputePipelineHandle pipeline;
            nvrhi::BindingSetHandle set;
            uint32_t idle = kForget, needed = 0;
            View view;
            bool drawn = false;

            bool measure = false;
            nvrhi::TimerQueryHandle timers[4];
            bool timerBusy[4] = {};
            uint32_t timer = 0;
            float ms = 0.0f;
        };
        State g;

        std::wstring path() { return Anc::path(L"mappa.anc", L"ANCARIA_MAPPA"); }

        bool init()
        {
            if (g.ready)
            {
                return g.ready > 0;
            }
            g.ready = -1;
            nvrhi::IDevice* dev = Context::device();
            if (!dev || dev->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            {
                LOG("World map: needs Direct3D 12; the game's own stays");
                return false;
            }
            g.clamp = dev->createSampler(nvrhi::SamplerDesc().setAllFilters(true).setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
            using L = nvrhi::BindingLayoutItem;
            nvrhi::BindingLayoutDesc layout;
            layout.visibility = nvrhi::ShaderType::Compute;
            layout.bindings = {L::PushConstants(0, sizeof(Constants)), L::Sampler(0), L::Texture_SRV(0), L::Texture_SRV(1), L::Texture_UAV(0)};
            g.layout = dev->createBindingLayout(layout);
            const nvrhi::ShaderHandle cs = Rhi::createShader(nvrhi::ShaderType::Compute, "MappaFoglio", kMappaFoglioDxil, sizeof(kMappaFoglioDxil),
                kMappaFoglioSpirv, sizeof(kMappaFoglioSpirv));
            g.pipeline = cs && g.layout ? Pipelines::get(nvrhi::ComputePipelineDesc().setComputeShader(cs).addBindingLayout(g.layout)) : nullptr;
            // Stands for the fine pieces while there are none.
            g.nothing = dev->createTexture(nvrhi::TextureDesc().setWidth(4).setHeight(4).setArraySize(kPieces).setDimension(nvrhi::TextureDimension::Texture2DArray)
                .setFormat(F::RGBA8_UNORM).setDebugName("world map, none").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            if (!g.clamp || !g.pipeline || !g.nothing)
            {
                LOG("World map: its shader could not be created");
                return false;
            }
            g.ready = 1;
            return true;
        }

        void give(Sheet& sheet)
        {
            sheet = {};
            g.set = nullptr;
        }

        uint32_t bit(int piece) { return 1u << piece; }

        // The pieces a view shows.
        uint32_t piecesOf(const View& v, uint32_t width, uint32_t height)
        {
            const auto at = [](float p, int count) { return std::clamp(static_cast<int>(std::floor(p / kPiece)), 0, count - 1); };
            const int c0 = at(v.x, kColumns), c1 = at(v.x + width / v.scale, kColumns), r0 = at(v.y, kRows), r1 = at(v.y + height / v.scale, kRows);
            uint32_t mask = 0;
            for (int r = r0; r <= r1; ++r)
            {
                for (int c = c0; c <= c1; ++c)
                {
                    mask |= bit(r * kColumns + c);
                }
            }
            return mask;
        }

        // Puts what was read into its layer.
        void take(Context::Cmd* cmd)
        {
            Sheet& sheet = *g.readsInto;
            Anc::Picture& p = g.reading->pictures[0];
            const auto fails = [&] {
                if (&sheet == &g.finer)
                {
                    // The fine ones stay.
                    g.finerFails = true;
                    give(g.finer);
                    return;
                }
                g.ready = -1;
            };
            if (!sheet.texture)
            {
                sheet.texture = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(p.levels[0].width).setHeight(p.levels[0].height).setArraySize(kPieces)
                    .setDimension(nvrhi::TextureDimension::Texture2DArray).setMipLevels(static_cast<uint32_t>(p.levels.size())).setFormat(p.format)
                    .setDebugName(&sheet == &g.small ? "world map, small" : "world map").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
                g.set = nullptr;
                if (!sheet.texture)
                {
                    LOG("World map: no memory for its pictures, {}x{} each", p.levels[0].width, p.levels[0].height);
                    fails();
                    return;
                }
                LOG("World map: {} pieces of {}x{}, {} MB", kPieces, p.levels[0].width, p.levels[0].height, p.data.size() * kPieces >> 20);
            }
            const nvrhi::TextureDesc& d = sheet.texture->getDesc();
            if (d.width != p.levels[0].width || d.mipLevels != p.levels.size() || d.format != p.format)
            {
                LOG("World map: its pieces differ in size");
                fails();
                return;
            }
            for (uint32_t l = 0; l < p.levels.size(); ++l)
            {
                cmd->writeTexture(sheet.texture, static_cast<uint32_t>(g.piece), l, p.data.data() + p.levels[l].at, p.levels[l].pitch);
            }
            sheet.ready |= bit(g.piece);
        }

        // One piece at a time: what is read goes into its texture, the next one is asked for.
        void stream(Context::Cmd* cmd, uint32_t lines, uint32_t first)
        {
            if (g.reading && g.reading->state)
            {
                if (g.reading->state > 0)
                {
                    take(cmd);
                }
                else if (g.readsInto == &g.finer)
                {
                    g.finerFails = true;
                    give(g.finer);
                }
                else
                {
                    g.ready = -1;
                }
                g.reading.reset();
            }
            if (g.reading || g.ready < 0)
            {
                return;
            }
            constexpr uint32_t kAll = (1u << kPieces) - 1;
            const bool small = g.small.ready != kAll;
            const bool finer = g.fine.lines && lines > g.fine.lines && !g.finerFails;
            if (!small && !lines)
            {
                return;
            }
            Sheet& sheet = small ? g.small : finer ? g.finer : g.fine;
            if (!small && !sheet.lines)
            {
                sheet.lines = lines;
            }
            uint32_t missing = kAll & ~sheet.ready;
            if (!missing)
            {
                return;
            }
            // First what is on the screen.
            missing = missing & first ? missing & first : missing;
            unsigned long piece = 0;
            _BitScanForward(&piece, missing);
            g.piece = static_cast<int>(piece);
            sheet.lines = small ? kSmall : sheet.lines;
            g.readsInto = &sheet;
            g.reading = Anc::read("World map", path(), {std::to_string(g.piece / kColumns) + "_" + std::to_string(g.piece % kColumns)}, sheet.lines);
        }

        bool target(uint32_t width, uint32_t height)
        {
            nvrhi::IDevice* dev = Context::device();
            if (!g.out || g.out->getDesc().width != width || g.out->getDesc().height != height)
            {
                g.set = nullptr;
                g.out = dev->createTexture(nvrhi::TextureDesc().setWidth(width).setHeight(height).setFormat(F::RGBA8_UNORM).setIsUAV(true)
                    .setDebugName("world map, drawn").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            }
            if (g.out && !g.set)
            {
                using B = nvrhi::BindingSetItem;
                nvrhi::BindingSetDesc set;
                set.bindings = {B::PushConstants(0, sizeof(Constants)), B::Sampler(0, g.clamp), B::Texture_SRV(0, g.fine.texture ? g.fine.texture : g.nothing),
                    B::Texture_SRV(1, g.small.texture), B::Texture_UAV(0, g.out)};
                g.set = dev->createBindingSet(set, g.layout);
            }
            return g.set != nullptr;
        }

        // The view over `screen`. The lock is held (DDrawRhi::over).
        void paint(nvrhi::ITexture* screen)
        {
            g.drawn = false;
            Context::Cmd* cmd = Context::commands();
            const uint32_t w = screen->getDesc().width, h = screen->getDesc().height;
            const View& v = g.view;
            g.needed = piecesOf(v, w, h);
            // The game's pixels are drawn as `scale` of the screen's: as fine as that asks for, not finer.
            uint32_t lines = kSmall;
            while (lines < kSmall * 4 && static_cast<float>(lines) < kSmall * v.scale * 0.94f)
            {
                lines *= 2;
            }
            lines = lines > kSmall ? lines : 0;
            g.lines = lines;
            // Finer ones are read beside those that are there. Coarser ones never: these have them as their smaller levels.
            if (g.finer.lines && g.finer.lines < lines)
            {
                g.reading.reset();
                give(g.finer);
            }
            stream(cmd, lines, g.needed);
            if (g.finer.texture && (g.finer.ready & g.needed) == g.needed && lines)
            {
                g.fine = std::move(g.finer);
                g.finer = {};
                g.set = nullptr;
                if (g.readsInto == &g.finer)
                {
                    g.readsInto = &g.fine;
                }
            }
            if (g.ready < 0 || (g.small.ready & g.needed) != g.needed || !target(w, h))
            {
                return;
            }
            const Constants c = {{w, h}, {v.x, v.y}, {0.0f, 0.0f, kWide, kHigh}, v.scale, g.fine.ready, {}};
            const uint32_t timer = g.timer;
            if (g.measure && !g.timers[timer])
            {
                g.timers[timer] = Context::device()->createTimerQuery();
            }
            const bool timed = g.measure && g.timers[timer] && !g.timerBusy[timer];
            if (timed)
            {
                cmd->beginTimerQuery(g.timers[timer]);
            }
            cmd->dispatch(g.pipeline, g.set, &c, sizeof(c), (w + 7) / 8, (h + 7) / 8);
            if (timed)
            {
                cmd->endTimerQuery(g.timers[timer]);
                g.timerBusy[timer] = true;
                g.timer = (timer + 1) % std::size(g.timers);
            }
            const RECT all = {0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
            Context::copy(g.out, all, screen, all, false);
            g.drawn = true;
        }

        void ahead(nvrhi::ITexture*)
        {
            stream(Context::commands(), 0, 0);
        }
    }

    View fit(float scrollX, float scrollY, uint32_t width, uint32_t height)
    {
        const float w = static_cast<float>(std::max(width, 1u)), h = static_cast<float>(std::max(height, 1u));
        View v;
        v.scale = std::max(std::min(w / 1024.0f, h / 768.0f), w / kWide);
        const auto along = [](float scroll, float view, float shown, float map) {
            return shown >= map ? (map - shown) * 0.5f : std::clamp(scroll - (shown - view) * 0.5f, 0.0f, map - shown);
        };
        v.x = along(scrollX, 1024.0f, w / v.scale, kWide);
        v.y = along(scrollY, 768.0f, h / v.scale, kHigh);
        return v;
    }

    bool available()
    {
        static const bool s_there = GetFileAttributesW(path().c_str()) != INVALID_FILE_ATTRIBUTES;
        return s_there && g.ready >= 0;
    }

    void onFrame(IDirect3DDevice7* device, bool world)
    {
        if (!available())
        {
            return;
        }
        if (g.idle < kForget && ++g.idle == kForget)
        {
            std::scoped_lock lock(Context::lock());
            if (g.readsInto != &g.small)
            {
                g.reading.reset();
            }
            give(g.fine);
            give(g.finer);
            g.finerFails = false;
            g.out = nullptr;
        }
        // Behind the world, a small piece every now and then.
        static uint32_t s_wait = 0;
        if (world && device && g.idle >= 2 && g.small.ready != (1u << kPieces) - 1 && ++s_wait % 8 == 0 && init())
        {
            DDrawRhi::over(device, &ahead);
        }
    }

    bool draw(IDirect3DDevice7* device, const View& view)
    {
        if (!device || !available() || !init())
        {
            return false;
        }
        g.idle = 0;
        g.view = view;
        g.view.scale = std::max(view.scale, 0.05f);
        return DDrawRhi::over(device, &paint) && g.drawn;
    }

    bool complete()
    {
        return g.drawn && (!g.lines || ((g.fine.lines >= g.lines || g.finerFails) && (g.fine.ready & g.needed) == g.needed));
    }

    void measure(bool on) { g.measure = on; }

    float milliseconds()
    {
        nvrhi::IDevice* dev = Context::device();
        for (size_t i = 0; i < std::size(g.timers); ++i)
        {
            if (dev && g.timerBusy[i] && dev->pollTimerQuery(g.timers[i]))
            {
                g.ms = dev->getTimerQueryTime(g.timers[i]) * 1000.0f;
                dev->resetTimerQuery(g.timers[i]);
                g.timerBusy[i] = false;
            }
        }
        return g.ms;
    }
}
