#include "gioco.h"
#include "dati.h"

#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/hdr.h"
#include "ddrawrhi/smaa.h"
#include "ddrawrhi/moves.h"
#include "ddrawrhi/surface.h"
#include "diag/layout_check.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "render/device_proxy.h"
#include "render/far_tiles.h"
#include "render/ground_mesh.h"
#include "render/world_light.h"
#include "sacred/render.h"
#include "settings/config/render.h"
#include "log.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

Gioco::Settings Gioco::settings;
Gioco::Counts Gioco::counts;

// The game's screen size and the layout of its objects: here they are what this program makes them.
void Resolution::install() {}
int Resolution::width() { return Gioco::settings.width; }
int Resolution::height() { return Gioco::settings.height; }
float Resolution::nearest() { return kCamera - (kCamera + 600.0f) * static_cast<float>(Gioco::settings.height) / 768.0f; }
float Resolution::farthest() { return kCamera + (2500.0f - kCamera) * static_cast<float>(Gioco::settings.height) / 768.0f; }
bool Resolution::active() { return true; }
void Resolution::refresh() {}
uint32_t Resolution::loads() { return 0; }
void Resolution::beforeFlip(Sacred::dxDriver7*) {}
int Resolution::centerX() { return (Gioco::settings.width - 1024) / 2; }
int Resolution::centerY() { return (Gioco::settings.height - 768) / 2; }
void Sacred::Layout::check() {}
bool Sacred::Layout::worldRows() { return true; }
bool Sacred::Layout::worldPick() { return false; }
bool Sacred::Layout::worldZoom() { return true; }
bool Sacred::Layout::light() { return true; }

namespace
{
    using namespace Sacred;
    using namespace Gioco;

    alignas(16) uint8_t g_view[0x98000];
    alignas(16) uint8_t g_map[0x10000];
    alignas(16) uint8_t g_light[0x14000];
    alignas(16) uint8_t g_manager[0xC0100];
    alignas(16) uint8_t g_timer[0x40];
    uint32_t g_flagObject[2];
    cTextureManager* g_managerPointer = reinterpret_cast<cTextureManager*>(g_manager);
    IDirectDraw7* g_ddraw = nullptr;
    IDirect3DDevice7* g_device = nullptr;

    constexpr size_t kLists = 5;
    std::vector<Entry> g_lists[kLists], g_liquid;

    template <class T>
    T at(const uint8_t* p, size_t offset)
    {
        T v;
        std::memcpy(&v, p + offset, sizeof(v));
        return v;
    }
    template <class T>
    void put(uint8_t* p, size_t offset, const T& v) { std::memcpy(p + offset, &v, sizeof(v)); }

    cWorldView* world() { return reinterpret_cast<cWorldView*>(g_view); }

    // ---- The render flags (0x643470) ----
    uint32_t g_flagsKnown = 0, g_flags = 0;

    void applyFlag(IDirect3DDevice7* d, uint32_t flag, bool on)
    {
        switch (flag)
        {
        case 0x1: d->SetRenderState(D3DRENDERSTATE_ZENABLE, on ? D3DZB_TRUE : D3DZB_FALSE); break;
        case 0x2: d->SetRenderState(D3DRENDERSTATE_CULLMODE, on ? D3DCULL_CCW : D3DCULL_NONE); break;
        case 0x4: d->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, on); break;
        case 0x8: d->SetRenderState(D3DRENDERSTATE_SRCBLEND, on ? D3DBLEND_ONE : D3DBLEND_SRCALPHA); break;
        case 0x10: d->SetRenderState(D3DRENDERSTATE_DESTBLEND, on ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA); break;
        case 0x20: d->SetRenderState(D3DRENDERSTATE_LIGHTING, on); break;
        case 0x40: d->SetRenderState(D3DRENDERSTATE_ZFUNC, on ? D3DCMP_GREATER : D3DCMP_LESSEQUAL); break;
        case 0x80: d->SetRenderState(D3DRENDERSTATE_SPECULARENABLE, on); break;
        case 0x100: d->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, on); break;
        case 0x200: d->SetRenderState(D3DRENDERSTATE_COLORVERTEX, on); break;
        case 0x400: d->SetRenderState(D3DRENDERSTATE_FILLMODE, on ? D3DFILL_WIREFRAME : D3DFILL_SOLID); break;
        case 0x800:
            for (DWORD s = 0; s < 2; ++s)
            {
                d->SetTextureStageState(s, D3DTSS_MAGFILTER, on ? D3DTFG_LINEAR : D3DTFG_POINT);
                d->SetTextureStageState(s, D3DTSS_MINFILTER, on ? D3DTFN_LINEAR : D3DTFN_POINT);
            }
            break;
        case 0x1000: d->SetTextureStageState(0, D3DTSS_ADDRESS, on ? D3DTADDRESS_WRAP : D3DTADDRESS_MIRROR); break;
        case 0x2000:
            d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
            d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
            d->SetTextureStageState(0, D3DTSS_ALPHAOP, on ? D3DTOP_MODULATE : D3DTOP_SELECTARG1);
            d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            d->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
            d->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
            d->SetTextureStageState(1, D3DTSS_COLOROP, on ? D3DTOP_DISABLE : D3DTOP_SELECTARG2);
            d->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
            d->SetTextureStageState(1, D3DTSS_ALPHAOP, on ? D3DTOP_DISABLE : D3DTOP_SELECTARG1);
            d->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
            break;
        case 0x4000: d->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, on); break;
        case 0x10000: d->SetRenderState(D3DRENDERSTATE_STENCILENABLE, on); break;
        default: break;
        }
    }

    // ---- Textures ----
    struct Loaded
    {
        alignas(8) uint8_t object[0x40] = {};
        bool finished = false;
        uint32_t used = 0;          // the last frame that asked for it
        uint32_t bytes = 0;
        cTexture* texture() { return reinterpret_cast<cTexture*>(object); }
    };
    std::vector<std::unique_ptr<Loaded>> g_textures;
    uint32_t g_frame = 0, g_made = 0, g_dropped = 0;

    // As the DLL's loader (perf/texture_loader.cpp) makes a texture of the game: the surface in the pak entry's size and format,
    // its pixels streamed: Ancaria's picture of that name if there is one, else the pak's.
    IDirectDrawSurface7* makeSurface(const std::string& name, uint32_t& bytes)
    {
        const Dati::TextureEntry* e = Dati::textureEntry(name);
        const DDrawRhi::AncariaPack::Picture* picture = settings.original ? nullptr : DDrawRhi::AncariaPack::find(name);
        if (!e)
        {
            return nullptr;
        }
        if (picture && !(picture->width == e->width && picture->height == e->height) &&
            !(picture->levels > 1 && picture->width == e->width * 2 && picture->height == e->height * 2))
        {
            picture = nullptr;
        }
        Dati::TextureEntry asInstalled = *e;
        if (settings.installed && picture && picture->width == e->width * 2)
        {
            asInstalled.width = picture->width;
            asInstalled.height = picture->height;
            asInstalled.type = 6;
            e = &asInstalled;
        }
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        desc.dwWidth = e->width;
        desc.dwHeight = e->height;
        bytes = uint32_t(e->width) * e->height * 2;
        if (e->type == 6)
        {
            desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        }
        else
        {
            desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {16}, {0x0F00}, {0x00F0}, {0x000F}, {0xF000}};
        }
        IDirectDrawSurface7* s = nullptr;
        DDrawRhi::TextureStream::Source source;
        source.type = e->type;
        source.width = e->width;
        source.height = e->height;
        source.offset = e->offset;
        source.size = e->size;
        source.picture = picture;
        if (FAILED(g_ddraw->CreateSurface(&desc, &s, nullptr)))
        {
            return nullptr;
        }
        if (!DDrawRhi::Surface::from(s)->stream(source))
        {
            s->Release();
            return nullptr;
        }
        return s;
    }

    cTexture* __fastcall textureGet(cTextureManager*, void*, uint32_t handle, int)
    {
        if (!handle || handle >= Dati::textures())
        {
            return nullptr;
        }
        if (g_textures.size() <= handle)
        {
            g_textures.resize(Dati::textures());
        }
        auto& slot = g_textures[handle];
        if (!slot)
        {
            slot = std::make_unique<Loaded>();
            slot->texture()->surface = makeSurface(Dati::textureName(handle), slot->bytes);
            ++g_made;
            if (!slot->texture()->surface)
            {
                ++counts.missing;
                LOG("Esplora: no texture {}", Dati::textureName(handle));
            }
        }
        slot->used = g_frame;
        return slot->texture()->surface ? slot->texture() : nullptr;
    }

    // The manager's budget: the ones not asked for the longest go first.
    void makeRoom()
    {
        ++g_frame;
        if (!settings.budgetMB)
        {
            return;
        }
        uint64_t held = 0;
        std::vector<Loaded*> old;
        for (auto& t : g_textures)
        {
            if (t && t->texture()->surface)
            {
                held += t->bytes;
                if (t->used + 2 < g_frame)
                {
                    old.push_back(t.get());
                }
            }
        }
        const uint64_t budget = uint64_t(settings.budgetMB) << 20;
        if (held <= budget)
        {
            return;
        }
        std::sort(old.begin(), old.end(), [](const Loaded* a, const Loaded* b) { return a->used < b->used; });
        for (Loaded* t : old)
        {
            if (held <= budget)
            {
                break;
            }
            held -= t->bytes;
            t->texture()->surface->Release();
            t->texture()->surface = nullptr;
            t->bytes = 0;
            ++g_dropped;
        }
        for (auto& t : g_textures)
        {
            if (t && !t->texture()->surface && !t->bytes)
            {
                t.reset();
            }
        }
    }

    // ---- The light object, the night ----
    float nightLevel(float minutes)
    {
        if (minutes < 200.0f || minutes >= 1340.0f) return 255.0f;
        if (minutes < 320.0f) return (320.0f - minutes) * 2.125f;
        if (minutes >= 1220.0f) return (minutes - 1220.0f) * 2.125f;
        return 0.0f;
    }

    // Where the table of lights counts from, compared with the draw lists: the corner the view had a step of the world before
    // (seen in the game, on the way). Some pixels more are made up here to see that WorldLight finds them out.
    constexpr int kTableX = 12, kTableY = -5;
    double g_tableX = 0.0, g_tableY = 0.0, g_lastX = -1.0, g_lastY = -1.0;

    void prepareLight(bool dungeon)
    {
        const float minutes = std::fmod(settings.hour + 24.0f, 24.0f) * 60.0f;
        const int level = static_cast<int>(nightLevel(minutes));
        g_light[0x10] = level ? 0x20 : 0;
        g_light[0x9E0C] = dungeon && Config::render.luce;     // else the game draws the ground there itself: nothing here does
        put(g_light, 0x12E54, level);
        put(g_light, 0xFE14, 0);
        put(g_light, 0x1C, static_cast<int>(settings.rain * 1200.0f));
        put(g_light, 0x17C, static_cast<int>(settings.fog * 80.0f));
        put(g_light, 0x9154, static_cast<int>(settings.snow * 1200.0f));
        g_tableX = g_lastX < 0.0 ? settings.x : g_lastX;
        g_tableY = g_lastX < 0.0 ? settings.y : g_lastY;
        g_lastX = settings.x;
        g_lastY = settings.y;
        // The hero's own light, the first of a frame; those of --luci (without a width a companion's, half the hero's).
        const int radius = dungeon ? 200 : level ? 1000 - level * 700 / 255 : 700;
        static double s_x = 0.0, s_y = 0.0;
        if (!settings.heroWaits || std::abs(settings.x - s_x) + std::abs(settings.y - s_y) > 160.0)
        {
            s_x = settings.x;
            s_y = settings.y;
        }
        addLight(static_cast<int32_t>(s_x), static_cast<int32_t>(s_y) + 24, settings.heroDark ? 1 : 2 * radius);
        for (const auto& l : settings.tableLights)
        {
            addLight(static_cast<int32_t>(settings.x) + l[0], static_cast<int32_t>(settings.y) + l[1] + 24, l[2] ? l[2] : radius);
        }
    }

    const char* const kLiquids[] = {"B_WATER", "B_WATER", "C_WATER", "D_WATER", "A_LAVA", "B_LAVA", "C_LAVA", "A_SCHWEFEL", "D_LAVA", "E_WATER",
        "F_WATER", "G_WATER", "E_LAVA", "B_WATER"};
    const int kLiquidAlpha[] = {-12, -12, -12, -12, -255, -255, -255, -255, -255, -255, -24, -12, -255, -12};

    void makeLiquids()
    {
        for (size_t s = 0; s < std::size(kLiquids); ++s)
        {
            uint8_t* m = g_light + 0x91E8 + s * 0xD8;
            int frames = 0;
            for (int i = 0; i < 50; ++i)
            {
                char name[32];
                sprintf_s(name, "%s%02d.TGA", kLiquids[s], i);
                if (!Dati::textureEntry(name))
                {
                    break;
                }
                put(m, size_t(i) * 4, Dati::texture(name));
                ++frames;
            }
            put(m, 0xC8, frames);
            m[0xCC] = 1;
            m[0xD4] = kLiquidAlpha[s] == -255 && std::strcmp(kLiquids[s], "E_WATER") != 0;
            put(m, 0xD0, kLiquidAlpha[s]);
        }
    }

    // ---- The world view ----
    constexpr float kCornerX[4] = {-48.2f, 0.0f, 0.0f, 48.2f};     // left, top, bottom, right
    constexpr float kCornerY[4] = {0.0f, -24.2f, 24.2f, 0.0f};

    struct ViewCorner { double left, top; };
    ViewCorner g_corner;
    int g_columns = 0, g_rowsBase = 0;      // the tile the loaded sectors begin at
    int g_heroColumn = -1, g_heroRow = -1;  // the tile Hero stands on
    int g_openHouse = -1;                   // the anchor cell (houseOf) of the house Settings::floor opens

    // The cell that holds the object of the building this one belongs to, -1: no building's.
    int houseOf(const uint8_t* tile, int column, int row)
    {
        return tile[0x1E] & 1 ? (column + static_cast<int8_t>(tile[0x1C])) << 16 | (row + static_cast<int8_t>(tile[0x1D])) : -1;
    }

    // The game's own table of what is open (cMapData::houses), for the module to ask.
    void tellHouses(cWorldView* v)
    {
        static std::vector<House> s_houses;
        for (House& h : s_houses)
        {
            h.storey = 1;
        }
        const Tile* const stands = g_openHouse >= 0 ? v->tileAt(g_openHouse >> 16, g_openHouse & 0xFFFF) : nullptr;
        uint32_t id = stands ? stands->statics : 0;
        for (int k = 0; id && k < 256; ++k)
        {
            const uint8_t* r = Dati::staticRecord(id);
            if (!r)
            {
                break;
            }
            if (at<uint32_t>(r, 8) & 0x10)
            {
                const size_t number = at<uint32_t>(r, 0x27);
                if (number >= s_houses.size() && number < 0x100000)
                {
                    s_houses.resize(number + 1, House{{}, 1, {}});
                }
                if (number < s_houses.size())
                {
                    s_houses[number].storey = static_cast<uint16_t>(1u << settings.floor);
                }
                break;
            }
            id = at<uint32_t>(r, 0x1F);
        }
        v->mapData->houses = s_houses.data();
        v->mapData->housesEnd = s_houses.data() + s_houses.size();
    }

    void prepareView()
    {
        cWorldView* v = world();
        v->mapData = reinterpret_cast<cMapData*>(g_map);
        v->mapData->tileDefs = const_cast<TileDef*>(Dati::tileDefs().data());
        v->zoom = settings.zoom;
        v->rowEdgeLeft = v->rowEdgeRight = 6;
        v->rowLength = static_cast<int32_t>(settings.width * settings.zoom / 96.0f) + 12;
        v->layeredTileCount = v->waterTileCount = 0;
        static bool made = false;
        if (!made)
        {
            made = true;
            // The cells of a ground sheet (the diamonds' corners, from the sheets themselves) and the liquids' vertices.
            constexpr float corner[4][2] = {{2.0f, 23.5f}, {50.0f, 0.5f}, {50.0f, 48.0f}, {97.5f, 23.5f}};
            for (uint32_t cell = 0; cell < cWorldView::tileUvCells; ++cell)
            {
                const uint32_t r = cell / 2, c = cell % 2;
                for (int k = 0; k < 4; ++k)
                {
                    v->tileUvs[cell][k * 2] = (corner[k][0] + 104.0f * c + (r % 2 ? 52.0f : 0.0f)) / 256.0f;
                    v->tileUvs[cell][k * 2 + 1] = (corner[k][1] + 25.0f * r) / 256.0f;
                }
            }
            for (int j = 0; j < 4; ++j)
            {
                for (int i = 0; i < 4; ++i)
                {
                    const float uv[4][2] = {{float(i), float(j + 1)}, {float(i), float(j)}, {float(i + 1), float(j + 1)}, {float(i + 1), float(j)}};
                    for (int k = 0; k < 4; ++k)
                    {
                        const float vertex[8] = {0, 0, 0, 1.0f, 0, 0, uv[k][0] / 4.0f, uv[k][1] / 4.0f};
                        put(g_view, 0x80E40 + size_t(i + j * 4) * 0x80 + size_t(k) * 32, vertex);
                        put(g_view, 0x81640 + size_t((i & 1) + (j & 1) * 2) * 0x80 + size_t(k) * 32, vertex);
                    }
                }
            }
        }
        for (int k = 0; k < 4; ++k)
        {
            put(g_view, 0xA90 + size_t(k) * 8, kCornerX[k] / settings.zoom);
            put(g_view, 0xA94 + size_t(k) * 8, kCornerY[k] / settings.zoom);
            put(g_view, 0xAB0 + size_t(k) * 8, static_cast<int32_t>(kCornerX[k]));
            put(g_view, 0xAB4 + size_t(k) * 8, static_cast<int32_t>(kCornerY[k]));
        }
        double gx, gy;
        toTile(settings.x, settings.y, gx, gy);
        g_heroColumn = Hero::there() ? static_cast<int>(std::floor(gx)) : -1;
        g_heroRow = static_cast<int>(std::floor(gy));
        g_openHouse = -1;
        put(g_view, 0x96FEC, 0);        // no creature yet for the trees to fade about
        const int column = static_cast<int>(std::floor(gx / Sector::size)) - 1, row = static_cast<int>(std::floor(gy / Sector::size)) - 1;
        g_columns = column * Sector::size;
        g_rowsBase = row * Sector::size;
        for (int s = 0; s < 9; ++s)
        {
            Dati::SectorObject* o = Dati::sector(column + s % 3, row + s / 3);
            v->sectors[s] = o ? o->game() : nullptr;
        }
        // The house nearest to the middle of the view, within a few cells.
        for (int ring = 0; settings.floor > 0 && g_openHouse < 0 && ring < 12; ++ring)
        {
            for (int k = 0; k < (2 * ring + 1) * (2 * ring + 1) && g_openHouse < 0; ++k)
            {
                const int c = static_cast<int>(std::floor(gx)) - ring + k % (2 * ring + 1), r = static_cast<int>(std::floor(gy)) - ring + k / (2 * ring + 1);
                const Sector* s = v->sectors[(r - g_rowsBase) / Sector::size * 3 + (c - g_columns) / Sector::size];
                if (s && s->tiles)
                {
                    g_openHouse = houseOf(reinterpret_cast<const uint8_t*>(&s->tiles[(r - g_rowsBase) % Sector::size * Sector::size + (c - g_columns) % Sector::size]), c, r);
                }
            }
        }
        if (settings.floor > 0 && settings.house >= 0)
        {
            g_openHouse = settings.house;
        }
        tellHouses(v);
        const double halfW = settings.width * 0.5, halfH = settings.height * 0.5;
        g_corner = {settings.x - std::floor(halfW * settings.zoom), settings.y - std::floor(halfH * settings.zoom)};
        for (auto& l : g_lists)
        {
            l.clear();
        }
        g_liquid.clear();
    }

    void publishLists()
    {
        for (size_t i = 0; i < kLists; ++i)
        {
            const Entry* b = g_lists[i].data();
            const Entry* p[3] = {b, b + g_lists[i].size(), b + g_lists[i].capacity()};
            put(g_view, 0x96AD0 + i * 12, p);
        }
    }

    void append(std::vector<Entry>& list, uint32_t kind, uint32_t id, const uint8_t* record)
    {
        const float x = static_cast<float>(at<int32_t>(record, 0x0E) - settings.x + settings.width * 0.5);
        const float y = static_cast<float>(at<int32_t>(record, 0x12) - settings.y + settings.height * 0.5);
        list.push_back({kind, id, x, y, static_cast<int32_t>(x), static_cast<int32_t>(y)});
    }

    // What the light takes for ground though the game's flag doesn't say so: a carpet, a deck; a gate painted in a hill.
    bool laidFlat(uint32_t drawing)
    {
        const DDrawRhi::AncariaPack::Drawing* what = DDrawRhi::AncariaPack::drawing(drawing);
        return what && (what->what & DDrawRhi::AncariaPack::Drawing::Floor);
    }

    // `state`: a building's cell shows only what belongs to the building's state (1 from outside, a bit a storey), 0: not a building's.
    void walkStatics(uint32_t id, bool liquid, uint32_t state)
    {
        for (int k = 0; id && k < 256; ++k)
        {
            const uint8_t* r = Dati::staticRecord(id);
            if (!r)
            {
                return;
            }
            const uint32_t self = id, flags = at<uint32_t>(r, 8);
            const uint16_t level = at<uint16_t>(r, 0x2B);
            const uint8_t* d = item(at<uint32_t>(r, 4));
            id = at<uint32_t>(r, 0x1F);
            if (!d || (flags & 0x290))
            {
                continue;
            }
            const uint32_t type = at<uint32_t>(d, 0);
            if (state && ((type & 0x800004) || (flags & 8)) && level != state)
            {
                continue;
            }
            const bool miniature = (flags & 0x20) != 0;
            if (settings.groundOnly && (miniature || !((type & 4) || laidFlat(at<uint32_t>(d, 0x10)))))
            {
                continue;
            }
            const size_t list = type & 4 ? (miniature || level == 1 ? 0 : 2) : type & 0x800000 ? 4 : 3;
            const bool shadow = (type & 0x10000) && !(flags & 0x800);
            if (shadow && level == 1)
            {
                append(g_lists[1], 8, self, r);
            }
            if (miniature)
            {
                if (at<uint32_t>(d, 4))
                {
                    append(liquid && (type & 4) ? g_liquid : g_lists[list], 2, self, r);
                }
            }
            else if (at<uint32_t>(d, 0x10) || (type & 0x20000))
            {
                append(g_lists[list], shadow && level > 1 ? 0x11 : 1, self, r);
            }
        }
    }

    std::vector<std::remove_reference_t<decltype(std::declval<cWorldView>().waterTiles[0])>> g_waterAside;     // those that didn't fit

    // ENG 0x62AE90: a row of tiles, from left to right: its ground (GroundMesh's here), its liquid cells, its objects.
    void __fastcall tileRow(cWorldView* self, void*, IDirect3DDevice7*, RowPos* pos, int detail)
    {
        ++counts.rows;
        const int r0 = pos->sector / 3 * Sector::size + pos->tile / Sector::size;
        const int c0 = pos->sector % 3 * Sector::size + pos->tile % Sector::size;
        constexpr int kLoaded = 3 * Sector::size;
        const float viewWidth = settings.width * settings.zoom;
        for (int j = 0; j < self->rowLength; ++j)
        {
            const int r = r0 - j, c = c0 + j;
            if (r < 0 || c >= kLoaded)
            {
                break;
            }
            const int slot = r / Sector::size * 3 + c / Sector::size;
            Sector* s = self->sectors[slot];
            if (!s || !s->tiles)
            {
                continue;
            }
            ++counts.tiles;
            Tile& tile = s->tiles[r % Sector::size * Sector::size + c % Sector::size];
            const auto* raw = reinterpret_cast<const uint8_t*>(&tile);
            const uint8_t nature = raw[0x1F] & 0xF0;
            const bool liquid = nature == 0x90 || nature == 0xA0;
            const float x = pos->x + 96.0f * j;
            if (liquid && detail && x > -96.0f * (1 + WorldLight::tilesLeft()) && x < viewWidth + 96.0f * (1 + WorldLight::liquidRight()))     // Resolution's hook
            {
                if (self->waterTileCount >= cWorldView::waterTileCapacity)
                {
                    // As the module does (resolution.cpp's WaterList): all of it after the rows, or what lies on its ground shows dry in the first part.
                    ++counts.waterFlushes;
                    g_waterAside.insert(g_waterAside.end(), self->waterTiles, self->waterTiles + self->waterTileCount);
                    self->waterTileCount = 0;
                }
                uint8_t* cell = self->waterTiles[self->waterTileCount++]._00;
                Tile* t = &tile;
                put(cell, 0, t);
                put(cell, 4, x / settings.zoom);
                put(cell, 8, pos->y / settings.zoom);
                put(cell, 0xC, c % Sector::size);
                put(cell, 0x10, r % Sector::size);
                put(cell, 0x14, static_cast<int16_t>(slot));
                for (int k = 0; k < 4; ++k)
                {
                    put(cell, 0x18 + size_t(k) * 32, x / settings.zoom + kCornerX[k] / settings.zoom);
                    put(cell, 0x1C + size_t(k) * 32, pos->y / settings.zoom + kCornerY[k] / settings.zoom);
                }
                ++counts.water;
            }
            const int house = houseOf(raw, c + g_columns, r + g_rowsBase);
            walkStatics(at<uint32_t>(raw, 4), liquid, house < 0 ? 0u : house == g_openHouse ? 1u << settings.floor : 1u);
            if (c + g_columns == g_heroColumn && r + g_rowsBase == g_heroRow)
            {
                const float half[2] = {settings.width * 0.5f, settings.height * 0.5f};
                g_lists[3].push_back({0, 1, half[0], half[1], static_cast<int32_t>(half[0]), static_cast<int32_t>(half[1])});
            }
        }
        publishLists();
    }

    // The game's own ground: GroundMesh draws it instead.
    void __fastcall tileLayers(cWorldView* self, void*, IDirect3DDevice7*) { self->layeredTileCount = 0; }
    void __fastcall quadAdd(cQuadBatcher* self, void*, IDirect3DDevice7*, const float*) { ++self->triangles; }
    void __fastcall quadTexture(cQuadBatcher* self, void*, IDirect3DDevice7*, uint32_t handle) { self->texture0 = handle; }

    LayerRecord* __fastcall layerRecord(cMapData*, void*, uint32_t id)
    {
        return reinterpret_cast<LayerRecord*>(const_cast<uint8_t*>(Dati::layer(id)));
    }

    RenderFlags* __cdecl flagsInstance() { return reinterpret_cast<RenderFlags*>(g_flagObject); }
    uint32_t __fastcall flagsSet(RenderFlags*, void*, uint32_t flag, uint32_t on)
    {
        setRenderFlag(flag, on != 0);
        return 0;
    }
    WorldState* __cdecl worldState() { return reinterpret_cast<WorldState*>(g_light); }

    uint32_t __fastcall drawModel(void*, void*, IDirect3DDevice7* device, void*, void*, uint32_t, uint32_t)
    {
        ++counts.models;
        Hero::model(g_ddraw, device);
        return 1;
    }

    // Row `d` (column + row of its tiles) as initRowWalk places it, clipped to the loaded sectors as Resolution's hook does; false:
    // none of it is loaded.
    bool place(int first, int n, RowPos& pos, int& length)
    {
        // The even rows begin on the last tile that lies 6 to the left, the odd ones a tile column further (RowPos).
        const int d = first + n;
        int e = static_cast<int>(std::floor((g_corner.left - 6 * 96) / 48.0));
        e += (n & 1) - ((e + first) & 1);
        int column = (d + e) / 2, row = (d - e) / 2;
        const int skip = std::max({-WorldLight::tilesLeft(), g_columns - column, row - (g_rowsBase + 3 * Sector::size - 1)});
        column += skip;
        row -= skip;
        length -= skip;
        const int c = column - g_columns, r = row - g_rowsBase;
        if (length <= 0 || c >= 3 * Sector::size || r < 0)
        {
            return false;
        }
        pos.x = static_cast<float>(48.0 * (column - row) - g_corner.left);
        pos.y = static_cast<float>(24.0 * d + 24.0 - g_corner.top);
        pos.sector = static_cast<int16_t>(r / Sector::size * 3 + c / Sector::size);
        pos.tile = static_cast<int16_t>(r % Sector::size * Sector::size + c % Sector::size);
        return true;
    }

    // ENG 0x632140, the world view's part.
    void __fastcall worldRender(cWorldView* self, void*, IDirect3DDevice7* device)
    {
        prepareView();
        setRenderFlag(0x1, false);
        setRenderFlag(0x100, false);
        setRenderFlag(0x20, false);
        setRenderFlag(0x2, false);
        setRenderFlag(0x4000, false);
        setRenderFlag(0x4, true);
        setRenderFlag(0x8, false);
        setRenderFlag(0x10, false);
        const int full = self->rowLength;
        const float viewHeight = settings.height * settings.zoom;
        const int first = static_cast<int>(std::ceil((g_corner.top - 24.0 - 5 * 48) / 24.0));
        const int steps = static_cast<int>(viewHeight / 48.0f) + 24;
        // Resolution's beginFar and farTiles.
        FarTiles::Walk walk;
        const int e = static_cast<int>(std::floor((g_corner.left - 6 * 96) / 48.0)), e0 = e - ((e + first) & 1);
        walk.row = (first - e0) / 2 - g_rowsBase;
        walk.column = (first + e0) / 2 - g_columns;
        walk.x = static_cast<float>(48.0 * e0 - g_corner.left);
        walk.y = static_cast<float>(24.0 * first + 24.0 - g_corner.top);
        walk.first = -2 * WorldLight::rowsAbove();
        walk.last = steps * 2 - 1;
        walk.left = WorldLight::tilesLeft();
        walk.length = full;
        walk.width = settings.width * settings.zoom;
        walk.height = viewHeight;
        static const std::vector<FarTiles::Place> s_none;
        const std::vector<FarTiles::Place>& places = settings.alone ? s_none : FarTiles::find(self, walk);
        size_t next = 0;
        const auto farTiles = [&](int n, int j) {
            for (; next < places.size() && (places[next].n < n || (places[next].n == n && places[next].j < j)); ++next)
            {
                RowPos pos = {};
                pos.x = places[next].x;
                pos.y = places[next].y;
                pos.sector = places[next].sector;
                pos.tile = places[next].tile;
                self->rowLength = 1;
                ++counts.beside;
                Addr::cWorldView_renderTileRow(self, device, &pos, 0);
            }
        };
        for (int n = walk.first; n <= walk.last; ++n)       // Resolution's rowsAbove
        {
            farTiles(n, -walk.left);
            RowPos pos = {};
            int length = full;
            if (!place(first, n, pos, length))
            {
                continue;
            }
            setRenderFlag(0x800, settings.zoom > 1.2f);
            self->rowLength = length;
            Addr::cWorldView_renderTileRow(self, device, &pos, WorldLight::detailed(pos.y, pos.y < viewHeight + 160.0f ? 1 : 0));
        }
        farTiles(INT_MAX, 0);
        self->rowLength = full;
        DDrawRhi::Context::part("terra");
        self->drawTileLayers(device);
        DDrawRhi::Context::part("acqua");
        for (const Entry& e : g_liquid)
        {
            ++counts.liquid;
            Statics::miniature(e, true);
        }
        if (!g_waterAside.empty())
        {
            g_waterAside.insert(g_waterAside.end(), self->waterTiles, self->waterTiles + self->waterTileCount);
            for (size_t at = 0; at < g_waterAside.size(); at += cWorldView::waterTileCapacity)
            {
                self->waterTileCount = static_cast<uint32_t>(std::min<size_t>(g_waterAside.size() - at, cWorldView::waterTileCapacity));
                std::copy_n(g_waterAside.data() + at, self->waterTileCount, self->waterTiles);
                Statics::water();
            }
            g_waterAside.clear();
        }
        else
        {
            Statics::water();
        }
        setRenderFlag(0x1, true);
        DDrawRhi::Context::part("oggetti");
        for (const auto& list : g_lists)
        {
            for (const Entry& e : list)
            {
                switch (e.kind)
                {
                case 1:
                case 0x11: ++counts.sprites; Statics::sprite(e, false); break;
                case 2: ++counts.miniatures; Statics::miniature(e, false); break;
                case 8: Statics::shadow(e); break;
                case 0: Hero::draw(e); break;
                default: break;
                }
            }
        }
        if (settings.names > 0)
        {
            Names::draw();
        }
    }
}

void Gioco::toWorld(double gx, double gy, double& x, double& y)
{
    x = 48.0 * (gx - gy);
    y = 24.0 * (gx + gy);
}

void Gioco::toTile(double x, double y, double& gx, double& gy)
{
    gx = (x / 48.0 + y / 24.0) * 0.5;
    gy = (y / 24.0 - x / 48.0) * 0.5;
}

uint8_t* Gioco::view() { return g_view; }
uint8_t* Gioco::lightObject() { return g_light; }
uint8_t* Gioco::timer() { return g_timer; }
IDirect3DDevice7* Gioco::device() { return g_device; }

void Gioco::setRenderFlag(uint32_t flag, bool on)
{
    if ((g_flagsKnown & flag) && ((g_flags & flag) != 0) == on)
    {
        return;
    }
    g_flagsKnown |= flag;
    g_flags = on ? g_flags | flag : g_flags & ~flag;
    if (g_device)
    {
        applyFlag(g_device, flag, on);
    }
}

void Gioco::addLight(int32_t x, int32_t y, int32_t radius)
{
    const int32_t n = at<int32_t>(g_light, 0xFE14);
    if (!((g_light[0x10] & 0x20) || g_light[0x9E0C]) || n >= 1024)
    {
        return;
    }
    const int32_t entry[3] = {static_cast<int32_t>(x - g_tableX + settings.width * 0.5) + kTableX,
        static_cast<int32_t>(y - g_tableY + settings.height * 0.5) + kTableY, radius};
    put(g_light, 0xCE14 + size_t(n) * 12, entry);
    put(g_light, 0xFE14, n + 1);
}

uint32_t Gioco::lightColor()
{
    const int level = at<int32_t>(g_light, 0x12E54);
    const auto part = [level](int night) { return static_cast<uint32_t>(255 + (night - 255) * level / 255); };
    return part(96) << 16 | part(110) << 8 | part(170);
}

uint8_t* Gioco::item(uint32_t type)
{
    struct Item { std::array<uint8_t, 128> bytes; bool there; };
    static std::unordered_map<uint32_t, Item> s_items;
    const auto [it, made] = s_items.try_emplace(type);
    if (made)
    {
        const uint8_t* d = Dati::item(type);
        it->second.there = d != nullptr;
        if (d)
        {
            std::memcpy(it->second.bytes.data(), d, 128);
            put(it->second.bytes.data(), 4, at<uint32_t>(d, 0x10) ? 0u : Dati::textureAt(at<uint32_t>(d, 4)));
        }
    }
    return it->second.there ? it->second.bytes.data() : nullptr;
}

void Gioco::connect()
{
    const auto here = [](auto* f) { return reinterpret_cast<uintptr_t>(f); };
    Addr::cWorldView_renderTileRow.address = here(&tileRow);
    Addr::cWorldView_drawTileLayers.address = here(&tileLayers);
    Addr::cQuadBatcher_add.address = here(&quadAdd);
    Addr::cQuadBatcher_setTexture.address = here(&quadTexture);
    Addr::renderFlags_instance.address = here(&flagsInstance);
    Addr::renderFlags_set.address = here(&flagsSet);
    Addr::worldState_instance.address = here(&worldState);
    Addr::layerRecordCache.address = here(&layerRecord);
    Addr::cTextureManager_get.address = here(&textureGet);
    Addr::g_pTextureManager.address = here(&g_managerPointer);
    Addr::cObject3D_drawModel.address = here(&drawModel);
    Addr::cWorldView0_render.address = here(&worldRender);
    makeLiquids();
    GroundMesh::install();
    Statics::connect();
    Frame::connect();
    WorldLight::install();
    Light::connect();
}

void Gioco::deviceReady(IDirectDraw7* ddraw, IDirect3DDevice7* device)
{
    g_ddraw = ddraw;
    g_device = device;
    g_flagsKnown = 0;
    if (settings.names > 0)
    {
        Names::connect(ddraw);
    }
    // 0x643190, the device's setup.
    device->SetRenderState(D3DRENDERSTATE_ALPHAREF, 0x40);
    device->SetRenderState(D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATER);
    for (const auto& [flag, on] : {std::pair{0x1u, false}, {0x2u, true}, {0x4u, true}, {0x8u, false}, {0x10u, false}, {0x20u, false}, {0x40u, false},
             {0x80u, false}, {0x100u, false}, {0x200u, false}, {0x400u, false}, {0x800u, false}, {0x1000u, true}, {0x2000u, true}, {0x4000u, false}, {0x10000u, false}})
    {
        setRenderFlag(flag, on);
    }
}

void Gioco::frame()
{
    counts = {.missing = counts.missing};
    makeRoom();
    constexpr int64_t kFrequency = 10000000;
    put(g_timer, 0x10, static_cast<int64_t>(settings.seconds * kFrequency));
    put(g_timer, 0x20, kFrequency);
    double gx, gy;
    toTile(settings.x, settings.y, gx, gy);
    const Dati::SectorObject* here = Dati::sector(static_cast<int>(std::floor(gx / Sector::size)), static_cast<int>(std::floor(gy / Sector::size)));
    prepareLight(settings.dungeon || (here && here->dungeon));
    D3DVIEWPORT7 vp{0, 0, DWORD(settings.width), DWORD(settings.height), 0.0f, 1.0f};
    g_device->SetViewport(&vp);
    setRenderFlag(0x100, true);
    g_device->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
    g_device->BeginScene();
    world()->zoom = settings.zoom;      // the game has it before the world is drawn: the light reads it at the frame's start
    Addr::cWorldView0_render(world(), g_device);
    DeviceProxy* proxy = DeviceProxy::instance();
    if (Frame::worldDrawn() && proxy)
    {
        Frame::smooth();
        DDrawRhi::Hdr::world(proxy->real());
    }
    g_device->EndScene();
}

void Gioco::finishTextures()
{
    for (auto& t : g_textures)
    {
        if (t && !t->finished && t->texture()->surface)
        {
            DDrawRhi::Surface::from(t->texture()->surface)->finishLoading();
            t->finished = true;
        }
    }
    DDrawRhi::Surface::uploadReady(true);
    DDrawRhi::Moves::prepare(true);
}

Gioco::Sheets Gioco::sheets()
{
    Sheets s;
    s.made = g_made;
    s.dropped = g_dropped;
    for (auto& t : g_textures)
    {
        if (t && t->texture()->surface)
        {
            ++s.alive;
            s.bytes += t->bytes;
            s.waiting += t->used == g_frame && DDrawRhi::Surface::from(t->texture()->surface)->pending();
        }
    }
    return s;
}

void Gioco::dropTextures()
{
    for (auto& t : g_textures)
    {
        if (t && t->texture()->surface)
        {
            t->texture()->surface->Release();
        }
        t.reset();
    }
}
