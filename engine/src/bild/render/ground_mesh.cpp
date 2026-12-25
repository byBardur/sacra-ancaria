#include "diag/layout_check.h"
#include "ground_mesh.h"
#include "ground_textures.h"
#include "diag/d3d_stats.h"
#include "device_proxy.h"
#include "world_light.h"
#include "cliffs.h"
#include "display/resolution.h"
#include "ddraw9/ground.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "log.h"
#include "patch.h"
#include "sacred/world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;
    namespace Ground = DDraw9::Ground;

    decltype(Addr::cWorldView_renderTileRow)::Ptr g_origTileRow = nullptr;
    decltype(Addr::cWorldView_drawTileLayers)::Ptr g_origLayers = nullptr;
    decltype(Addr::cQuadBatcher_add)::Ptr g_origAdd = nullptr;
    decltype(Addr::cQuadBatcher_setTexture)::Ptr g_origSetTexture = nullptr;

    constexpr int kTilesPerSector = Sector::size * Sector::size;
    constexpr int kLoaded = 192;            // loaded tiles per side (3x3 sectors)
    constexpr float kGroundZ = 0.9f;        // the game's z for ground quads (renderTileRow)
    // Corners in the game's vertex order: left, top, bottom, right. Offsets around the tile position (renderTileRow,
    // set by cWorldView_updateViewMetrics divided by the zoom), and which of the tile's height/light bytes they take.
    constexpr float kCornerX[4] = {-48.2f, 0.0f, 0.0f, 48.2f};
    constexpr float kCornerY[4] = {0.0f, -24.2f, 24.2f, 0.0f};
    constexpr int kCornerByte[4] = {0, 1, 3, 2};
    constexpr size_t kUvFloats = cWorldView::tileUvCells * 8;

    constexpr int kMaxSectorCaches = 16;    // the 9 loaded sectors and some the camera left recently

    using Build = GroundTextures::Result;

    // The fields a tile's quads are made of.
    struct TileKey
    {
        int32_t def = 0;
        uint32_t layers = 0;
        uint32_t heights = 0;
        uint32_t light = 0;
        bool operator==(const TileKey&) const = default;
    };

    // Quads of one pass (0 base tiles, 1.. layer passes) and texture groups (atlas pages), in the order the tiles were built.
    struct Group
    {
        uint16_t pass = 0;
        int8_t group0 = -1, group1 = -1;
        bool onePass = false;   // [Render] GroundOnePass tiles (Ground::OnePassVertex, two quads of room each)
        std::vector<Ground::Vertex> vertices;
        Ground::Mesh* mesh = nullptr;
        uint32_t uploaded = 0;  // quads in the mesh
    };

    // A loaded sector as the cache knows it: the sector objects are reused for other parts of the map.
    struct SectorId
    {
        Sector* sector = nullptr;
        const Tile* tiles = nullptr;
        int32_t x = 0, y = 0;
        bool operator==(const SectorId&) const = default;
    };

    struct SectorCache
    {
        SectorId id;
        uint32_t frame = 0;     // last frame it was used
        std::vector<Group> groups;
        std::vector<TileKey> keys = std::vector<TileKey>(kTilesPerSector);
        std::vector<uint8_t> built = std::vector<uint8_t>(kTilesPerSector);
        std::vector<uint8_t> steep;     // [Render] Luce: Cliffs::steep with the layers, 0xFF not looked up yet
        std::vector<uint32_t> sheets;   // the textures its quads name
        float minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool any = false;
        bool stale = false;     // a tile changed: the sector starts over with the next frame
    };

    // What a loaded sector will show, looked through before it comes into view (lookAhead).
    struct Scan
    {
        SectorId id;
        uint32_t frame = 0;
        int next = 0;               // of its tiles twice over: first their base textures, then their layers'
        uint32_t last = 0;          // the texture seen last: neighbours share it
        std::vector<uint32_t> sheets;   // sorted: all it has seen
    };

    struct State
    {
        bool enabled = false;       // installed and not given up
        // What stood in the way of the ground (trouble), and the while it is left to the game after too much of it (rest).
        const char* trouble = nullptr;      // this frame's
        ULONGLONG patience = 0;             // ms of it in a row, and three frames at least
        ULONGLONG since = 0;
        int troubled = 0;                   // frames in a row
        int told = 0;
        bool resting = false;
        ULONGLONG restUntil = 0, rest = 0;  // ms
        std::vector<uint32_t> refused;      // this frame's textures that could not be had
        IDirect3DDevice7* real = nullptr;
        bool onePass = false;       // [Render] GroundOnePass on this device
        std::vector<std::unique_ptr<SectorCache>> caches;
        std::unique_ptr<GroundTextures::Source> textures;
        // What every cached quad depends on besides its tile.
        cMapData* mapData = nullptr;
        const TileDef* defs = nullptr;
        float uvs[kUvFloats] = {};
        bool uvsChecked = false;
        bool startOver = false;     // the textures are full: empty everything at the next frame
        std::vector<Scan> scans;            // of the loaded sectors
        std::vector<uint32_t> wanted;       // textures to get ready, the next one first
        std::vector<uint32_t> asked;        // sorted: those that are or were in `wanted`
        size_t tidyAt = 0;                  // that many textures held: those no cached sector shows go

        // This frame.
        cWorldView* view = nullptr;
        bool active = false;        // the game's ground draws are skipped
        bool groundRows = false;    // a row with ground was walked
        bool rowWalked = false;     // the first row of the frame has been seen
        bool litLogged = false;
        bool haveOffset = false;
        float offsetX = 0, offsetY = 0;     // view position of loaded tile (0, 0)
        bool drawn = false;
        uint32_t frame = 0;
        SectorCache* slots[9] = {};

        // Statistics ([Debug] D3DStats).
        uint32_t tilesBuilt = 0, sectorResets = 0, draws = 0, frames = 0, offsetMismatches = 0;
        uint32_t ahead = 0, onTheSpot = 0;  // textures ready before a tile asked for them, and not
        DWORD nextLog = 0;
    };
    State g;
    bool g_inRow = false;       // inside the game's renderTileRow while the cache draws the ground

    // renderTileRow builds every visible tile's quad (positions, cell coordinates, corner colors through byte stores
    // and dword loads that stall), adds it to the quad batcher, copies it into the blend layer list and, for water
    // and lava, into a water tile entry: ~7% of the render thread zoomed out. While the cache draws the ground only
    // the water entry needs it, so for other tiles the walk jumps from the start of the build to where the tile
    // goes on after it, as for a tile outside the screen (the only difference: the frame's count of drawn tiles, a
    // statistic, misses them).
    uintptr_t g_quadConstant = 0;   // operand of the replaced `fld dword ptr [...]` (1.0)
    uintptr_t g_quadResume = 0;     // the instruction after it
    uintptr_t g_quadSkip = 0;       // Addr::tileRowAfterGround

    __declspec(naked) void groundQuadStub()
    {
        __asm
        {
            cmp byte ptr [g_inRow], 0
            je keep
            mov eax, dword ptr [esp + 0x64]     // the tile's type byte (+0x1F); eax is free here
            and eax, 0xF0
            cmp eax, 0x90                       // water
            je keep
            cmp eax, 0xA0                       // lava
            je keep
            jmp dword ptr [g_quadSkip]
        keep:
            mov eax, dword ptr [g_quadConstant]
            fld dword ptr [eax]
            jmp dword ptr [g_quadResume]
        }
    }

    bool installQuadSkip()
    {
        const uintptr_t site = Addr::tileRowGroundQuad;
        if (!site || !Addr::tileRowAfterGround || !Patch::verify(site, {0xD9, 0x05}) ||
            !Patch::verify(Addr::tileRowAfterGround, {0xF6, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00, 0x10}))
        {
            return false;
        }
        g_quadConstant = *reinterpret_cast<const uint32_t*>(site + 2);
        g_quadResume = site + 6;
        g_quadSkip = Addr::tileRowAfterGround;
        uint8_t jump[6] = {0xE9, 0, 0, 0, 0, 0x90};     // jmp groundQuadStub; nop
        const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&groundQuadStub) - (site + 5));
        std::memcpy(jump + 1, &rel, sizeof(rel));
        return Patch::write(site, jump, sizeof(jump));
    }

    void releaseCache(SectorCache& c)
    {
        for (Group& group : c.groups)
        {
            Ground::releaseMesh(group.mesh);
        }
        c.groups.clear();
        c.sheets.clear();
        std::fill(c.built.begin(), c.built.end(), uint8_t(0));
        c.any = false;
    }

    // Forgets every cached tile and the textures they named.
    void resetAll()
    {
        for (auto& c : g.caches)
        {
            releaseCache(*c);
        }
        g.caches.clear();
        g.scans.clear();
        g.wanted.clear();
        g.asked.clear();
        g.tidyAt = 0;
        if (g.textures)
        {
            g.textures->reset();
        }
        std::fill(std::begin(g.slots), std::end(g.slots), nullptr);
    }

    void disable(const char* why)
    {
        if (!g.enabled)
        {
            return;
        }
        LOG("Ground mesh: off for this session, {}", why);
        g.enabled = false;
        g.active = false;
        resetAll();
        g.textures.reset();
    }

    // [Debug] GroundTrouble: trouble on purpose, for half a second every so many.
    bool onPurpose(int kind, int seconds)
    {
        return (Config::debug.groundTrouble & kind) && GetTickCount64() / 500 % (2 * static_cast<ULONGLONG>(seconds)) == 1;
    }

    // Something of this frame's ground could not be had. What is there is drawn, the next frame asks again.
    void trouble(const char* why, ULONGLONG patience)
    {
        if (!g.trouble && !g.troubled && g.told < 12)
        {
            ++g.told;
            D3DStats::logMemory(Fmt::format("Ground mesh: {}, tried again with the next frame{}; ", why, g.told == 12 ? " (not told again)" : ""));
        }
        g.patience = g.trouble ? std::min(g.patience, patience) : patience;
        g.trouble = why;
    }

    // Too much of it: the game draws its ground itself for a while, and nothing is lit meanwhile (WorldLight needs this ground); then all is
    // made anew. Once this lasted until the game was started again: a player lost the light to a single bad frame.
    void rest(const char* why)
    {
        constexpr ULONGLONG kFirst = 10'000, kLongest = 600'000, kGood = 60'000;
        const ULONGLONG now = GetTickCount64();
        g.rest = g.rest && now - g.restUntil < kGood ? std::min(g.rest * 3, kLongest) : kFirst;
        g.restUntil = now + g.rest;
        g.resting = true;
        LOG("Ground mesh: left to the game for {} s, {}", g.rest / 1000, why);
        g.active = false;
        resetAll();
        g.textures.reset();
        g.real = nullptr;
    }

    TileKey readKey(const Tile& tile)
    {
        TileKey key{tile.def, tile.layers};
        std::memcpy(&key.heights, tile.heights, sizeof(key.heights));
        std::memcpy(&key.light, tile.light, sizeof(key.light));
        return key;
    }

    Group& group(SectorCache& c, uint16_t pass, int group0, int group1, bool onePass = false)
    {
        for (Group& gr : c.groups)
        {
            if (gr.pass == pass && gr.group0 == group0 && gr.group1 == group1 && gr.onePass == onePass)
            {
                return gr;
            }
        }
        Group& gr = c.groups.emplace_back();
        gr.pass = pass;
        gr.onePass = onePass;
        gr.group0 = static_cast<int8_t>(group0);
        gr.group1 = static_cast<int8_t>(group1);
        return gr;
    }

    // The tile definition's texture and cell, through the atlas.
    struct Corners
    {
        float u[4], v[4];
        int group;
        uint32_t entry;
    };

    Build corners(SectorCache& c, uint32_t defIndex, uint32_t cell, Corners& out)
    {
        const GroundTextures::Texture* slot = nullptr;
        const uint32_t handle = g.defs[defIndex].texture;
        const size_t held = g.textures->held();
        if (std::find(g.refused.begin(), g.refused.end(), handle) != g.refused.end())
        {
            return Build::Unsupported;
        }
        const Build b = handle % 5 == 2 && onPurpose(4, 7) ? Build::Unsupported : g.textures->resolve(handle, slot);
        if (b != Build::Ok)
        {
            if (b == Build::Unsupported)
            {
                g.refused.push_back(handle);
            }
            return b;
        }
        g.onTheSpot += static_cast<uint32_t>(g.textures->held() - held);
        if (std::find(c.sheets.begin(), c.sheets.end(), handle) == c.sheets.end())
        {
            c.sheets.push_back(handle);
        }
        out.group = slot->group;
        out.entry = slot->entry;
        // Cells past the table read on into the view, as the game's do; the table holds 18.
        cell = std::min<uint32_t>(cell, cWorldView::tileUvCells - 1);
        for (int i = 0; i < 4; ++i)
        {
            out.u[i] = g.uvs[cell * 8 + i * 2] * slot->scaleU + slot->offsetU;
            out.v[i] = g.uvs[cell * 8 + i * 2 + 1] * slot->scaleV + slot->offsetV;
        }
        return Build::Ok;
    }

    void grow(SectorCache& c, const float (&x)[4], const float (&y)[4])
    {
        for (int i = 0; i < 4; ++i)
        {
            if (!c.any)
            {
                c.minX = c.maxX = x[i];
                c.minY = c.maxY = y[i];
                c.any = true;
            }
            c.minX = std::min(c.minX, x[i]);
            c.maxX = std::max(c.maxX, x[i]);
            c.minY = std::min(c.minY, y[i]);
            c.maxY = std::max(c.maxY, y[i]);
        }
    }

    // [Render] GroundOnePass: the samples of one tile quad (ff.hlsl's groundOnePass), from the atlas's first two pages.
    struct OneTile
    {
        Ground::OnePassVertex v[4] = {};
        int samples = 0;
        static constexpr int kMax = 6;

        static bool page(const Corners& c) { return c.group == 0 || c.group == 1; }
        // `steep`: what the sample ends, a layer, shows (Cliffs::steep), 2 bits from bit 22. `gloss`: Cliffs::gloss of it. `def`:
        // the tile definition the sample is of.
        void add(const Corners& c, uint32_t role, uint32_t steep, uint32_t gloss, uint32_t def)
        {
            const uint8_t tone = Config::render.luce && Config::render.groundHeights && g.textures->arrays() ? Cliffs::lightness(def) : uint8_t(0);
            for (int i = 0; i < 4; ++i)
            {
                v[i].uv[samples][0] = c.u[i];
                v[i].uv[samples][1] = c.v[i] + 2.0f * static_cast<float>(tone);
                v[i].diffuse |= gloss << (8 + 4 * samples);
                v[i].roles |= role << (2 * samples) | (c.group == 1 ? 1u << (16 + samples) : 0u);
                if (samples)
                {
                    v[i].roles |= (steep + 2) / 5 << (20 + 2 * samples);
                }
            }
            ++samples;
        }
    };

    // How what tile definition `def` shows takes the light: Cliffs::steep and, above it, Cliffs::gloss (0 not told). The quads of sheet arrays
    // name no table entries, it takes their place (ff.hlsl's GROUND_STEEP).
    uint32_t glossOf(uint32_t def) { return Config::render.luce && Config::render.groundGloss ? Cliffs::gloss(def) : 0u; }
    uint32_t surface(uint32_t def) { return Config::render.luce ? Cliffs::steep(def) | glossOf(def) << 4 : 0u; }

    void appendQuad(SectorCache& c, Group& gr, const float (&x)[4], const float (&y)[4], const DWORD (&diffuse)[4],
        const Corners& stage0, const Corners* stage1, uint32_t shows)
    {
        for (int i = 0; i < 4; ++i)
        {
            Ground::Vertex v;
            v.x = x[i];
            v.y = y[i];
            v.diffuse = diffuse[i];
            v.u0 = stage0.u[i];
            v.v0 = stage0.v[i];
            v.u1 = stage1 ? stage1->u[i] : 0.0f;
            v.v1 = stage1 ? stage1->v[i] : 0.0f;
            v.slots = stage0.entry | (stage1 ? stage1->entry << 16 : 0u) | (g.textures->arrays() ? shows : 0u);
            gr.vertices.push_back(v);
        }
        grow(c, x, y);
    }

    // How steep what tile `t` shows is, each layer on it covering half.
    float steepness(SectorCache& c, const Tile* tiles, int t)
    {
        if (c.steep.empty())
        {
            c.steep.assign(kTilesPerSector, uint8_t(0xFF));
        }
        uint8_t& known = c.steep[t];
        if (known == 0xFF)
        {
            float s = Cliffs::steep(static_cast<uint32_t>(tiles[t].def));
            uint32_t id = tiles[t].layers;
            for (int n = 0; id && n < 16; ++n)
            {
                const LayerRecord* r = Addr::layerRecordCache.ptr()(g.mapData, nullptr, id);
                if (!r)
                {
                    break;
                }
                s = 0.5f * (s + static_cast<float>(Cliffs::steep(r->defs & 0x1FFFF)));
                id = r->next;
            }
            known = static_cast<uint8_t>(s * (240.0f / 15.0f) + 0.5f);
        }
        return static_cast<float>(known) * (1.0f / 240.0f);
    }

    // The same at the tile's corners (left, top, bottom, right): the mean of the four tiles that meet there. `slot`: the sector's place
    // among the loaded ones, for the tiles over its edge.
    bool walls(SectorCache& c, int slot, int t, float (&wall)[4])
    {
        const int row = t / 64, col = t % 64;
        const auto at = [&](int dr, int dc) {
            int r = slot / 3 * 64 + row + dr, k = slot % 3 * 64 + col + dc;
            const int other = r >= 0 && k >= 0 && r < kLoaded && k < kLoaded ? r / 64 * 3 + k / 64 : slot;
            if (other != slot)
            {
                const Sector* sector = g.view->sectors[other];
                const Tile* tiles = sector ? sector->tiles : nullptr;
                if (tiles)
                {
                    return static_cast<float>(Cliffs::steep(static_cast<uint32_t>(tiles[r % 64 * 64 + k % 64].def))) * (1.0f / 15.0f);
                }
            }
            return steepness(c, c.id.tiles, std::clamp(row + dr, 0, 63) * 64 + std::clamp(col + dc, 0, 63));
        };
        const float self = at(0, 0), up = at(-1, 0), down = at(1, 0), before = at(0, -1), after = at(0, 1);
        wall[0] = 0.25f * (self + down + before + at(1, -1));
        wall[1] = 0.25f * (self + up + before + at(-1, -1));
        wall[2] = 0.25f * (self + down + after + at(1, 1));
        wall[3] = 0.25f * (self + up + after + at(-1, 1));
        return wall[0] + wall[1] + wall[2] + wall[3] > 0.0f;
    }

    // The base quad and the blend layer quads of tile `t`, as renderTileRow and drawTileLayers make them.
    Build buildTile(SectorCache& c, int slot, int t, const Tile& tile, const TileKey& key)
    {
        const int row = t / 64, col = t % 64;
        const float px = 48.0f * static_cast<float>(col - row);
        const float py = 24.0f * static_cast<float>(col + row);
        const int8_t* heights = tile.heights;
        const uint8_t* light = tile.light;
        float x[4], y[4];
        DWORD diffuse[4];
        for (int i = 0; i < 4; ++i)
        {
            const int b = kCornerByte[i];
            x[i] = px + kCornerX[i];
            y[i] = py + kCornerY[i] - static_cast<float>(heights[b]);
            diffuse[i] = 0xFF000000u | 0x010101u * light[b];
        }

        Corners base;
        Build b = corners(c, static_cast<uint32_t>(key.def), g.defs[static_cast<uint32_t>(key.def)].uvCell, base);
        if (b != Build::Ok)
        {
            return b;
        }
        // Definition 0 has no texture, and untextured is white. On the map it is the void: the caves' cells behind the walls, their
        // floors fading out into it, holes in the ground. Under Ancaria's light, which leaves the caves' ground here too, it is
        // black, as a base and as the color of a layer (such cells never go into one quad: they have no page).
        const DWORD black[4] = {0xFF000000u, 0xFF000000u, 0xFF000000u, 0xFF000000u};
        const auto shade = [&](uint32_t def) -> const DWORD (&)[4] { return Config::render.luce && !g.defs[def].texture ? black : diffuse; };
        // One pass: the base and as many layers as fit in one quad, the rest (in order) as their passes draw them.
        std::optional<OneTile> one;
        if (g.onePass && OneTile::page(base))
        {
            one.emplace();
            for (int i = 0; i < 4; ++i)
            {
                one->v[i].x = x[i];
                one->v[i].y = y[i];
                one->v[i].diffuse = light[kCornerByte[i]];
            }
            one->add(base, 1, 0, glossOf(static_cast<uint32_t>(key.def)), static_cast<uint32_t>(key.def));
            float wall[4];
            if (Config::render.luce && walls(c, slot, t, wall))
            {
                // How steep the base is, a corner's 4 bits from bit 12 (ff.hlsl's psGround).
                for (int i = 0; i < 4; ++i)
                {
                    one->v[i].roles |= static_cast<uint32_t>(wall[i] * 15.0f + 0.5f) << 12;
                }
            }
        }
        else
        {
            appendQuad(c, group(c, 0, base.group, -1), x, y, shade(static_cast<uint32_t>(key.def)), base, nullptr,
                surface(static_cast<uint32_t>(key.def)));
        }
        bool overflow = !one;

        // Pass 0 (and every even one) draws two-texture records, the odd ones one-texture records; a chain moves on
        // to the next pass at each change of kind.
        auto record = Addr::layerRecordCache.ptr();
        cMapData* mapData = g.mapData;
        uint32_t id = key.layers;
        int pass = 0;
        int lastPass = -1, last0 = -1, last1 = -1;      // of the tile's last layer with a quad of its own
        for (int n = 0; id && n < 256; ++n)
        {
            const LayerRecord* r = record(mapData, nullptr, id);
            if (!r)
            {
                break;
            }
            const uint32_t defs = r->defs;
            const uint32_t next = r->next;
            const uint32_t a = defs & 0x1FFFF, second = defs >> 17;
            const bool twoTextures = second != 0;
            if (twoTextures != (pass % 2 == 0))
            {
                ++pass;
            }
            Corners c0, c1{};
            b = corners(c, a, a % cWorldView::tileUvCells, c0);
            if (b == Build::Ok && twoTextures)
            {
                b = corners(c, second, second % cWorldView::tileUvCells, c1);
            }
            if (b != Build::Ok)
            {
                return b;
            }
            const uint32_t steep = Config::render.luce ? Cliffs::steep(a) : 0u;
            if (!overflow && one->samples + (twoTextures ? 2 : 1) <= OneTile::kMax && OneTile::page(c0) &&
                (!twoTextures || OneTile::page(c1)))
            {
                const uint32_t gloss = glossOf(a);
                one->add(c0, twoTextures ? 2 : 1, twoTextures ? 0 : steep, twoTextures ? 0 : gloss, a);
                if (twoTextures)
                {
                    one->add(c1, 3, steep, gloss, second);
                }
            }
            else
            {
                overflow = true;
                // A pass is drawn page by page, in the order the sector came upon them: a layer from another page than the one below it
                // could come first and end up under it. It goes into the next pass of its kind.
                const int second1 = twoTextures ? c1.group : -1;
                if (pass == lastPass && (c0.group != last0 || second1 != last1))
                {
                    pass += 2;
                }
                lastPass = pass;
                last0 = c0.group;
                last1 = second1;
                appendQuad(c, group(c, static_cast<uint16_t>(1 + pass), c0.group, second1), x, y,
                    shade(a), c0, twoTextures ? &c1 : nullptr, surface(a));
            }
            id = next;
        }
        if (one)
        {
            Group& gr = group(c, 0, 0, 1, true);
            const auto* raw = reinterpret_cast<const Ground::Vertex*>(one->v);
            gr.vertices.insert(gr.vertices.end(), raw, raw + 8);
            grow(c, x, y);
        }
        c.keys[t] = key;
        c.built[t] = 1;
        ++g.tilesBuilt;
        return Build::Ok;
    }

    // The loaded sector in `slot`; false if it has no tiles.
    bool sectorId(int slot, SectorId& id)
    {
        id.sector = g.view->sectors[slot];
        id.tiles = id.sector ? id.sector->tiles : nullptr;
        if (!id.tiles)
        {
            return false;
        }
        id.x = id.sector->originX;
        id.y = id.sector->originY;
        return true;
    }

    SectorCache* findCache(const SectorId& id)
    {
        for (auto& c : g.caches)
        {
            if (c->id == id)
            {
                return c.get();
            }
        }
        return nullptr;
    }

    SectorCache* cacheFor(const SectorId& id)
    {
        if (SectorCache* c = findCache(id))
        {
            return c;
        }
        if (g.caches.size() >= kMaxSectorCaches)
        {
            // The least recently used one that isn't in use this frame.
            auto oldest = g.caches.end();
            for (auto it = g.caches.begin(); it != g.caches.end(); ++it)
            {
                if ((*it)->frame != g.frame && (oldest == g.caches.end() || (*it)->frame < (*oldest)->frame))
                {
                    oldest = it;
                }
            }
            if (oldest == g.caches.end())
            {
                return nullptr;
            }
            releaseCache(**oldest);
            g.caches.erase(oldest);
        }
        auto& c = g.caches.emplace_back(std::make_unique<SectorCache>());
        c->id = id;
        return c.get();
    }

    // Tile `t` of loaded sector `slot` in the cache, built if it isn't or if it changed.
    bool visitTile(int slot, int t)
    {
        SectorId id;
        if (!sectorId(slot, id))
        {
            return true;
        }
        SectorCache* c = g.slots[slot];
        if (!c || !(c->id == id))
        {
            c = cacheFor(id);
            if (!c)
            {
                return true;
            }
            g.slots[slot] = c;
        }
        c->frame = g.frame;
        const Tile& tile = id.tiles[t];
        const TileKey key = readKey(tile);
        if (c->built[t])
        {
            if (c->keys[t] == key)
            {
                return true;
            }
            // Quads can't be taken out of the buffers: the sector starts over, but not in the middle of the walk (the
            // tiles it had already visited would be missing from this frame, black patches wherever the lights
            // change every frame). This frame draws it as it is; the next builds it again.
            c->stale = true;
            return true;
        }
        switch (buildTile(*c, slot, t, tile, key))
        {
        case Build::Ok:
            return true;
        case Build::Full:
            LOG("Ground mesh: textures full ({}), starting over", g.textures->summary());
            g.startOver = true;
            return false;
        case Build::Unsupported:
            // Not the whole ground for one sheet: the tile stays out, and the sector is built again with the next frame.
            c->stale = true;
            trouble("a texture could not be had", 1500);
            return true;
        }
        return false;
    }

    // Builds what is new in the row the game is about to walk, and takes the view offset from it.
    void visitRow(cWorldView* self, const RowPos& pos)
    {
        if (g.startOver || pos.sector < 0 || pos.sector > 8 || pos.tile < 0 || pos.tile > 0xFFF)
        {
            return;
        }
        const int r0 = pos.sector / 3 * 64 + pos.tile / 64;
        const int c0 = pos.sector % 3 * 64 + pos.tile % 64;
        const float ox = pos.x - 48.0f * static_cast<float>(c0 - r0);
        const float oy = pos.y - 24.0f * static_cast<float>(c0 + r0);
        if (!g.haveOffset)
        {
            g.haveOffset = true;
            g.offsetX = ox;
            g.offsetY = oy;
        }
        else if ((ox != g.offsetX || oy != g.offsetY) && g.offsetMismatches++ < 10)
        {
            LOG("Ground mesh: row at ({}, {}) sector {} tile {} gives view offset ({}, {}), the frame's first row ({}, {})",
                pos.x, pos.y, pos.sector, pos.tile, ox, oy, g.offsetX, g.offsetY);
        }
        const int length = self->rowLength;
        // Tile j of the row is (r0 - j, c0 + j) in the loaded tiles.
        for (int j = 0; j < length && g.active; ++j)
        {
            const int r = r0 - j, c = c0 + j;
            if (r < 0 || c >= kLoaded)
            {
                break;
            }
            if (!visitTile(r / 64 * 3 + c / 64, r % 64 * 64 + c % 64))
            {
                // This frame's ground is incomplete: the rows still skip the game's ground draws, the next frame
                // starts over (or the game draws it again).
                return;
            }
        }
    }

    int64_t ticks()
    {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart;
    }

    void want(Scan& scan, uint32_t handle)
    {
        if (!handle || handle == scan.last)
        {
            return;
        }
        scan.last = handle;
        const auto in = std::lower_bound(scan.sheets.begin(), scan.sheets.end(), handle);
        if (in != scan.sheets.end() && *in == handle)
        {
            return;
        }
        scan.sheets.insert(in, handle);
        const auto at = std::lower_bound(g.asked.begin(), g.asked.end(), handle);
        if (at == g.asked.end() || *at != handle)
        {
            g.asked.insert(at, handle);
            g.wanted.push_back(handle);
        }
    }

    // The textures of the loaded sectors are got ready before their tiles come into view. A sector is loaded some seconds before it does;
    // without this the frame that first shows it waits for three to five sheets at a time to be unpacked and copied. A little of it every
    // frame: some tiles looked through, a few sheets on their way in the background, one copied into the arrays. The first time, a place just
    // loaded, all is asked for at once: the workers unpack while the walk builds.
    void lookAhead()
    {
        static const int64_t perSecond = [] {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            return f.QuadPart;
        }();
        const int64_t start = ticks();
        const bool first = g.textures->held() == 0;
        const auto spent = [&](double ms) { return !first && static_cast<double>(ticks() - start) * 1000.0 > ms * static_cast<double>(perSecond); };
        // The one the hero is in first, then those beside it, then the corners.
        static constexpr int kOrder[9] = {4, 1, 3, 5, 7, 0, 2, 6, 8};
        for (int slot : kOrder)
        {
            SectorId id;
            if (!sectorId(slot, id))
            {
                continue;
            }
            auto scan = std::find_if(g.scans.begin(), g.scans.end(), [&](const Scan& s) { return s.id == id; });
            if (scan == g.scans.end())
            {
                std::erase_if(g.scans, [](const Scan& s) { return s.frame + 1 < g.frame; });
                scan = g.scans.insert(g.scans.end(), Scan{id});
            }
            scan->frame = g.frame;
            while (scan->next < 2 * kTilesPerSector && !spent(0.25))
            {
                for (const int end = std::min(scan->next + 64, 2 * kTilesPerSector); scan->next < end; ++scan->next)
                {
                    const Tile& tile = id.tiles[scan->next % kTilesPerSector];
                    if (scan->next < kTilesPerSector)
                    {
                        want(*scan, g.defs[static_cast<uint32_t>(tile.def)].texture);
                        continue;
                    }
                    uint32_t record = tile.layers;
                    for (int n = 0; record && n < 16; ++n)
                    {
                        const LayerRecord* r = Addr::layerRecordCache.ptr()(g.mapData, nullptr, record);
                        if (!r)
                        {
                            break;
                        }
                        want(*scan, g.defs[r->defs & 0x1FFFF].texture);
                        if (r->defs >> 17)
                        {
                            want(*scan, g.defs[r->defs >> 17].texture);
                        }
                        record = r->next;
                    }
                }
            }
        }
        int onTheWay = 0;
        for (size_t i = 0; i < g.wanted.size() && onTheWay < (first ? 64 : 6) && !spent(1.0);)
        {
            const GroundTextures::Ahead ahead = g.textures->prepare(g.wanted[i]);
            if (ahead == GroundTextures::Ahead::Loading)
            {
                ++onTheWay;
                ++i;
                continue;
            }
            g.wanted.erase(g.wanted.begin() + static_cast<ptrdiff_t>(i));
            if (ahead == GroundTextures::Ahead::Placed)
            {
                ++g.ahead;
                if (!first)
                {
                    break;
                }
            }
        }
    }

    // The arrays hold what sixteen sectors show: past that the textures of those the hero left long ago make room.
    void tidy()
    {
        constexpr size_t kHeld = 384;       // of the 512 that tiles of one quad can name (two arrays)
        const size_t held = g.textures->held();
        if (held < std::max(kHeld, g.tidyAt))
        {
            return;
        }
        std::vector<uint32_t> keep;
        const auto needed = [&] {
            keep = g.wanted;
            for (const auto& c : g.caches)
            {
                keep.insert(keep.end(), c->sheets.begin(), c->sheets.end());
            }
            for (const Scan& s : g.scans)
            {
                if (s.frame + 1 >= g.frame)
                {
                    keep.insert(keep.end(), s.sheets.begin(), s.sheets.end());
                }
            }
            std::sort(keep.begin(), keep.end());
            keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
            return keep.size();
        };
        if (needed() > kHeld)
        {
            // Many different grounds in a short time: only the sectors loaded now stay.
            for (auto it = g.caches.begin(); it != g.caches.end();)
            {
                if ((*it)->frame + 1 < g.frame)
                {
                    releaseCache(**it);
                    it = g.caches.erase(it);
                    continue;
                }
                ++it;
            }
            std::fill(std::begin(g.slots), std::end(g.slots), nullptr);
            needed();
        }
        g.textures->keepOnly(keep);
        g.asked = std::move(keep);
        g.tidyAt = g.textures->held() + 32;
        LOG("Ground mesh: {} textures held, {} after those no sector shows went", held, g.textures->held());
    }

    bool drawCallback(IDirect3DDevice7* real, void* context)
    {
        return Ground::draw(real, *static_cast<const Ground::Draw*>(context));
    }

    // [Debug] GroundTrouble=1: a state at the ground's draw the game never has there, another one every eight frames, half of them.
    class OddState
    {
    public:
        explicit OddState(DeviceProxy* proxy) : m_proxy(proxy)
        {
            struct State
            {
                int stage;      // -1: a render state
                DWORD type, value;
            };
            static constexpr State kOdd[] = {{-1, D3DRENDERSTATE_FOGENABLE, TRUE}, {-1, D3DRENDERSTATE_ZENABLE, D3DZB_TRUE},
                {-1, D3DRENDERSTATE_ALPHATESTENABLE, TRUE}, {-1, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE}, {-1, D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE},
                {-1, D3DRENDERSTATE_CULLMODE, D3DCULL_CW}, {0, D3DTSS_TEXCOORDINDEX, 2}, {1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2},
                {0, D3DTSS_MAGFILTER, D3DTFG_POINT}, {0, D3DTSS_COLOROP, D3DTOP_SELECTARG2}, {1, D3DTSS_COLOROP, D3DTOP_ADD}};
            if (!(Config::debug.groundTrouble & 1) || g.frame % 8 < 4)
            {
                return;
            }
            const State& odd = kOdd[g.frame / 8 % std::size(kOdd)];
            m_stage = odd.stage;
            m_type = odd.type;
            m_set = true;
            if (m_stage < 0)
            {
                m_proxy->GetRenderState(static_cast<D3DRENDERSTATETYPE>(m_type), &m_was);
                m_proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(m_type), odd.value);
                return;
            }
            m_proxy->GetTextureStageState(m_stage, static_cast<D3DTEXTURESTAGESTATETYPE>(m_type), &m_was);
            m_proxy->SetTextureStageState(m_stage, static_cast<D3DTEXTURESTAGESTATETYPE>(m_type), odd.value);
        }
        ~OddState()
        {
            if (m_set && m_stage < 0)
            {
                m_proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(m_type), m_was);
            }
            else if (m_set)
            {
                m_proxy->SetTextureStageState(m_stage, static_cast<D3DTEXTURESTAGESTATETYPE>(m_type), m_was);
            }
        }
        OddState(const OddState&) = delete;
        OddState& operator=(const OddState&) = delete;

    private:
        DeviceProxy* m_proxy;
        int m_stage = -1;
        DWORD m_type = 0, m_was = 0;
        bool m_set = false;
    };

    bool upload(Group& gr)
    {
        const uint32_t quads = static_cast<uint32_t>(gr.vertices.size() / 4);
        if (quads == gr.uploaded && gr.mesh)
        {
            return true;
        }
        if (!gr.mesh || Ground::capacity(gr.mesh) < quads)
        {
            // A new buffer with room to grow; Direct3D keeps the old one alive for frames still in flight. Where none is to be had the old
            // one stays, with the quads it has.
            const uint32_t capacity = std::max({quads + quads / 2, Ground::capacity(gr.mesh) * 2, 1024u});
            Ground::Mesh* mesh = onPurpose(2, 5) ? nullptr : Ground::createMesh(g.real, capacity);
            if (!mesh && !onPurpose(2, 5))
            {
                mesh = Ground::createMesh(g.real, quads);
            }
            if (!mesh)
            {
                return false;
            }
            Ground::releaseMesh(gr.mesh);
            gr.mesh = mesh;
            gr.uploaded = 0;
        }
        if (!Ground::write(g.real, gr.mesh, gr.uploaded, gr.vertices.data() + size_t(gr.uploaded) * 4,
                quads - gr.uploaded))
        {
            return false;
        }
        gr.uploaded = quads;
        return true;
    }

    // The ground as drawTileLayers would leave it: base tiles, then the layer passes with their render flag.
    void drawGround(IDirect3DDevice7* device)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!proxy || device != proxy || !g.haveOffset || !g.groundRows)
        {
            return;
        }
        const float zoom = g.view->zoom;
        if (!(zoom > 0.0f))
        {
            return;
        }
        const float invZoom = 1.0f / zoom;
        const float width = static_cast<float>(Resolution::width());
        const float height = static_cast<float>(Resolution::height());
        const WorldLight::Edges& edges = WorldLight::edges();       // for the light, more than the screen
        // Zoomed, the game places its statics at (x - half) / zoom + half: half * zoom on from the view's corner, in
        // units of the zoomed view. The ground's offset holds the whole units of that only (x87, so 1280 * 1.3f is
        // 1663.9999): up to a unit apart, a line of the ground (the snow under a cliff) showed past a static's edge.
        // The ground takes the fraction too.
        auto fraction = [&](float half) {
            const double shift = static_cast<double>(half) * static_cast<double>(zoom);
            return static_cast<float>(shift - std::floor(shift));
        };
        const float shiftX = fraction(width * 0.5f), shiftY = fraction(height * 0.5f);
        int maxPass = -1;
        float slotX[9], slotY[9];
        bool visible[9] = {};
        for (int s = 0; s < 9; ++s)
        {
            // Every loaded sector the cache has, walked this frame or not: water tiles filling up their list make the
            // walk draw the ground halfway down the screen, before the rows below are walked.
            SectorCache* c = g.slots[s];
            SectorId id;
            if (!c && sectorId(s, id))
            {
                c = findCache(id);
                g.slots[s] = c;
            }
            if (!c || !c->any)
            {
                continue;
            }
            c->frame = g.frame;
            // Loaded tile (64 * row, 64 * column) of this slot.
            const int sr = s / 3 * 64, sc = s % 3 * 64;
            slotX[s] = g.offsetX + shiftX + 48.0f * static_cast<float>(sc - sr);
            slotY[s] = g.offsetY + shiftY + 24.0f * static_cast<float>(sc + sr);
            if ((c->maxX + slotX[s]) * invZoom < -edges.left || (c->minX + slotX[s]) * invZoom > width + edges.right ||
                (c->maxY + slotY[s]) * invZoom < -edges.top || (c->minY + slotY[s]) * invZoom > height + edges.bottom)
            {
                continue;
            }
            visible[s] = true;
            for (Group& gr : c->groups)
            {
                if (!upload(gr))
                {
                    trouble("a vertex buffer could not be made or filled", 1500);
                }
                maxPass = std::max(maxPass, static_cast<int>(gr.pass));
            }
        }
        RenderFlags* flags = RenderFlags::instance();
        for (int pass = 0; pass <= maxPass; ++pass)
        {
            const bool twoTextures = pass >= 1 && (pass - 1) % 2 == 0;
            if (pass >= 1)
            {
                flags->set(RenderFlags::oneTextureLayers, !twoTextures);
            }
            for (int s = 0; s < 9; ++s)
            {
                if (!visible[s])
                {
                    continue;
                }
                for (Group& gr : g.slots[s]->groups)
                {
                    if (gr.pass != pass || !gr.uploaded)
                    {
                        continue;
                    }
                    // Stage 1 only for two-texture layers (and the one-pass tiles' second page); elsewhere the game leaves
                    // it as it is.
                    proxy->SetTexture(0, g.textures->surface(gr.group0));
                    if (twoTextures || gr.onePass)
                    {
                        proxy->SetTexture(1, g.textures->surface(gr.group1));
                    }
                    Ground::Draw d = {gr.mesh, 0, gr.onePass ? gr.uploaded / 2 : gr.uploaded, invZoom, slotX[s] * invZoom,
                        slotY[s] * invZoom, kGroundZ, gr.onePass};
                    if (g.textures->arrays())
                    {
                        d.arrays[0] = gr.group0;
                        d.arrays[1] = twoTextures || gr.onePass ? gr.group1 : -1;
                    }
                    const OddState odd(proxy);
                    if (onPurpose(8, 25) || !proxy->drawDirect(&drawCallback, &d))
                    {
                        trouble("a draw of it was refused", 0);
                    }
                    ++g.draws;
                }
            }
        }
        if (maxPass >= 1)
        {
            flags->set(RenderFlags::oneTextureLayers, true);
        }
    }

    bool dynamicLight();

    void __fastcall hookTileRow(cWorldView* self, void* edx, IDirect3DDevice7* device, RowPos* rowPos, int detail)
    {
        if (g.active && self == g.view && !g.rowWalked)
        {
            // The world render turns the lit ground on after the frame began (caves: the light falls off around the
            // hero and the light sources, darker towards the walls): the game draws this frame's ground itself.
            g.rowWalked = true;
            if (dynamicLight())
            {
                g.active = false;
                if (!g.litLogged)
                {
                    g.litLogged = true;
                    LOG("Ground mesh: the game lights the ground itself here (caves), its own ground draws are used");
                }
            }
        }
        WorldLight::beforeRow(self, *rowPos);
        if (!g.active || self != g.view)
        {
            g_origTileRow(self, edx, device, rowPos, detail);
            WorldLight::afterRow(self);
            return;
        }
        if (detail)
        {
            g.groundRows = true;
            visitRow(self, *rowPos);
        }
        g_inRow = g.active;
        g_origTileRow(self, edx, device, rowPos, detail);
        g_inRow = false;
        WorldLight::afterRow(self);
        // The game's blend layer list (for drawTileLayers) is not used: keep it empty, so it never fills up and asks
        // for a flush in the middle of the walk.
        self->layeredTileCount = 0;
    }

    void __fastcall hookAdd(cQuadBatcher* self, void* edx, IDirect3DDevice7* device, const float* quad)
    {
        if (!g_inRow)
        {
            g_origAdd(self, edx, device, quad);
        }
    }

    void __fastcall hookSetTexture(cQuadBatcher* self, void* edx, IDirect3DDevice7* device, uint32_t handle)
    {
        if (!g_inRow)
        {
            g_origSetTexture(self, edx, device, handle);
        }
    }

    // After the rows (or in the middle of them, before water tiles the walk flushes early): the cached ground once per
    // frame instead of the game's layers.
    void __fastcall hookLayers(cWorldView* self, void* edx, IDirect3DDevice7* device)
    {
        if (!g.active || self != g.view)
        {
            g_origLayers(self, edx, device);
            return;
        }
        if (!g.drawn)
        {
            g.drawn = true;
            drawGround(device);
        }
    }

    bool dynamicLight()
    {
        // Under Ancaria's light the ground stays here by night and in the caves too: it is lit with everything else.
        const WorldState* ws = WorldState::instance();
        return ws && ws->tileRendererLit() && !WorldLight::active();
    }

    void logStats()
    {
        if (!g.textures)
        {
            return;
        }
        ++g.frames;
        const DWORD now = GetTickCount();
        if (!g.nextLog)
        {
            g.nextLog = now + 5000;
            return;
        }
        if (static_cast<int>(now - g.nextLog) < 0)
        {
            return;
        }
        g.nextLog = now + 5000;
        size_t quads = 0, groups = 0;
        for (auto& c : g.caches)
        {
            groups += c->groups.size();
            for (const Group& gr : c->groups)
            {
                quads += gr.vertices.size() / 4;
            }
        }
        const double f = std::max<double>(g.frames, 1);
        LOG("Ground mesh: {} sectors cached ({} groups, {} quads), {:.0f} draws per frame, {} tiles built, {} sector "
            "restarts, {}; {} textures ready ahead, {} on the spot", g.caches.size(), groups, quads, g.draws / f, g.tilesBuilt, g.sectorResets,
            g.textures->summary(), g.ahead, g.onTheSpot);
        g.frames = g.draws = g.tilesBuilt = g.sectorResets = g.ahead = g.onTheSpot = 0;
    }
}

void GroundMesh::install()
{
    if (!Config::render.groundMesh)
    {
        return;
    }
    if (!Config::ddraw.own())
    {
        LOG("Ground mesh: off, it needs [DDraw] Backend=d3d9 or nvrhi");
        return;
    }
    if (!Addr::cWorldView_renderTileRow || !Addr::cWorldView_drawTileLayers || !Addr::cQuadBatcher_add ||
        !Addr::cQuadBatcher_setTexture || !Addr::renderFlags_instance || !Addr::renderFlags_set ||
        !Addr::worldState_instance || !Addr::layerRecordCache || !Addr::cTextureManager_get || !Addr::g_pTextureManager)
    {
        LOG("Ground mesh: off, game code not found");
        return;
    }
    if (!Sacred::Layout::worldRows() || !Sacred::Layout::worldZoom())
    {
        LOG("Ground mesh: off, the world view is laid out differently in this exe");
        return;
    }
    Patch::begin();
    Patch::hook(g_origTileRow, Addr::cWorldView_renderTileRow, &hookTileRow, "cWorldView::renderTileRow (ground mesh)");
    Patch::hook(g_origLayers, Addr::cWorldView_drawTileLayers, &hookLayers, "cWorldView::drawTileLayers (ground mesh)");
    Patch::hook(g_origAdd, Addr::cQuadBatcher_add, &hookAdd, "cQuadBatcher::add");
    Patch::hook(g_origSetTexture, Addr::cQuadBatcher_setTexture, &hookSetTexture, "cQuadBatcher::setTexture");
    if (Patch::commit())
    {
        g.enabled = true;
        LOG("Ground mesh: on, the ground is drawn from vertex buffers per sector{}",
            installQuadSkip() ? "; the row walk builds quads for water tiles only" : "");
    }
}

bool GroundMesh::active()
{
    return g.active;
}

bool GroundMesh::enabled()
{
    return g.enabled && !g.resting;
}

void GroundMesh::settle()
{
    g.refused.clear();
    const ULONGLONG now = GetTickCount64();
    const char* why = std::exchange(g.trouble, nullptr);
    if (!why)
    {
        g.troubled = 0;
    }
    else if (++g.troubled == 1)
    {
        g.since = now;
    }
    else if (g.troubled > 2 && now - g.since >= g.patience)
    {
        g.troubled = 0;
        rest(why);
    }
    if (g.resting && now >= g.restUntil)
    {
        g.resting = false;
        LOG("Ground mesh: drawn here again");
    }
}

void GroundMesh::beginFrame(cWorldView* view, IDirect3DDevice7* device)
{
    g.active = false;
    if (!g.enabled || g.resting || !view)
    {
        return;
    }
    DeviceProxy* proxy = DeviceProxy::instance();
    if (!proxy || device != proxy)
    {
        return;
    }
    if (g.real != proxy->real())
    {
        // A new device: the buffers belonged to the old one.
        resetAll();
        g.real = proxy->real();
        if (!Ground::available(g.real))
        {
            disable("the device can't run its vertex shader");
            return;
        }
        g.onePass = false;
        if (Ground::bindless(g.real))
        {
            g.textures = GroundTextures::makeBindless(g.real);
            LOG("Ground mesh: textures named by the quads (bindless)");
        }
        else
        {
            const bool arrays = Config::render.groundArrays && Ground::arrays(g.real);
            g.textures = arrays ? GroundTextures::makeArrays(g.real) : GroundTextures::makeAtlas();
            g.onePass = Config::render.groundOnePass && Ground::onePass(g.real);
            LOG("Ground mesh: textures copied into {}{}", arrays ? "texture arrays (GroundArrays)" : "atlas pages",
                g.onePass ? ", one quad a tile (GroundOnePass)" : "");
        }
    }
    ++g.frame;
    g.view = view;
    g.groundRows = false;
    g.rowWalked = false;
    g.haveOffset = false;
    g.drawn = false;
    std::fill(std::begin(g.slots), std::end(g.slots), nullptr);
    for (auto& c : g.caches)
    {
        if (c->stale)
        {
            c->stale = false;
            releaseCache(*c);
            ++g.sectorResets;
        }
    }

    // Another map (tile definitions, cell coordinates) or full textures: everything is built again.
    cMapData* mapData = view->mapData;
    const TileDef* defs = mapData ? mapData->tileDefs : nullptr;
    if (!defs)
    {
        return;
    }
    float uvs[kUvFloats];
    std::memcpy(uvs, view->tileUvs, sizeof(uvs));
    if (g.startOver || mapData != g.mapData || defs != g.defs || std::memcmp(uvs, g.uvs, sizeof(uvs)) != 0)
    {
        if (g.mapData || g.startOver)
        {
            LOG("Ground mesh: {}, building the ground again", g.startOver ? "textures full" : "new map data");
        }
        resetAll();
        g.startOver = false;
        g.mapData = mapData;
        g.defs = defs;
        std::memcpy(g.uvs, uvs, sizeof(uvs));
        if (!g.uvsChecked)
        {
            // The cells must lie inside their sheet: the atlas copies hold the sheet and a one-texel gutter.
            g.uvsChecked = true;
            for (float uv : g.uvs)
            {
                if (!(uv >= -0.01f && uv <= 1.01f))
                {
                    LOG("Ground mesh: tile cell coordinate {} outside its texture", uv);
                    disable("the tile cells don't fit the atlas");
                    return;
                }
            }
        }
    }
    // The game lights the ground through another renderer in this mode: leave the ground to it.
    if (dynamicLight())
    {
        return;
    }
    g.active = true;
    tidy();
    lookAhead();
    if (Config::debug.d3dStats)
    {
        logStats();
    }
}
