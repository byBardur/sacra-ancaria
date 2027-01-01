// Draw-list take-over, static objects (world_statics.h). What objects2 (ENG 0x62FF60) does for a kind-1 entry, from its
// code at Addr::objects2StaticSprite (ENG 0x630217 .. 0x630A2A):
//   record = staticObject(id); descriptor = sprite(record +4); entry flag 0x10: footprint call; descriptor 0x20000: the
//   record's light; frame = descriptor +0x10 plus the animation offset (frames +0x2C, speed +0x30, from the game timer);
//   nothing while the world flags (0x182EE38) have 0x400; the frame's quads (36 bytes: texture, right, bottom, left,
//   top, u0, v0, u1, v1, relative to the entry's position at zoom 1); render flags lighting, blend factors, culling,
//   filtering off, alpha test on, depth test and write with descriptor 0x200 (depth by screen y and the record's
//   height * 28); per quad: placed by zoom around the screen center, culled, lit per corner (if the view lights statics),
//   faded by the see-through circles (descriptor 0x10), half a texel inset where the texture filter asks for it,
//   culled again and appended to the sprite batcher; then flushed, depth and alpha test off and the circles' fades
//   advanced.
// The functions and globals are taken from that code itself (calls, operands), checked byte by byte, so the patched
// operands (Resolution's screen size and center) are the ones read.
#include "world_statics.h"
#include "device_proxy.h"
#include "far_tiles.h"
#include "world_light.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/moves.h"
#include "ddrawrhi/surface.h"
#include "render/crowd.h"
#include "render/opened.h"
#include "render/sunbeams.h"
#include "render/panes.h"
#include "render/shoal.h"
#include "render/slopes.h"
#include "engine/sacred_addr.h"
#include "sacred/render.h"
#include "sacred/world.h"
#include "settings/config/ddraw.h"
#include "settings/config/render.h"
#include "log.h"
#include "patch.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace
{
    using namespace Sacred;

    uintptr_t g_site = 0;
    uintptr_t g_continue = 0;   // the entry loop's next entry
    uintptr_t g_resumeCall = 0; // the game's own code for the entry (its call of staticObject)
    uintptr_t g_resumeCall2 = 0; // the same for a miniature (kind 2)

    struct Fn
    {
        void* (__thiscall* staticObject)(void* objects, uint32_t id);
        uint8_t* (__thiscall* sprite)(void* sprites, int32_t id);
        void (__thiscall* footprint)(void* view, IDirect3DDevice7* device, void* descriptor, uint32_t x, uint32_t y);
        void (__thiscall* recordLight)(void* light, int32_t x, int32_t y, uint32_t value);
        uint8_t* (__cdecl* timer)();
        void* (__cdecl* frames)();
        uint32_t* (__thiscall* frame)(void* frames, uint32_t index);
        float* (__thiscall* frameQuads)(void* frames, uint32_t index);
        uint32_t (__thiscall* renderFlag)(void* flags, uint32_t flag, uint32_t on);
        uint32_t (__thiscall* lightAt)(void* light, int32_t x, int32_t y, int32_t z);
        float (__thiscall* spriteDepth)(void* view, float y, float height);
        bool (__thiscall* halfTexel)(void* filter);
        void (__thiscall* flush)(void* batcher, IDirect3DDevice7* device);
        void** sprites;
        const uint32_t* worldFlags;
        void* filter;
        uint32_t batcherOffset;
        // Operands read on every call (Resolution patches them): the screen center, size and 0.
        const float* const* halfW;
        const float* const* halfH;
        const float* const* width;
        const float* const* height;
        const float* zero;
        const float* fadeRadius;
        const float* fadeMin;
        const float* one;
        const float* full;      // 255
        const float* texel;
        const float* fadeMax;   // 0.8
        // Miniatures (kind 2).
        const float* cellSpan;      // 256: a grid cell's size is this / columns
        const float* angleStep;     // radians per rotation step
        const float* halfFactor;    // 0.5
        const double* linearZoom;   // 1.2: filtered above this zoom
        void* (__cdecl* texturePak)();
        uint32_t (__thiscall* textureHandle)(void* pak, const char* name);
        const char* glowName;
        uint32_t (__thiscall* lightFlags)(void* light);
        // Blob shadows (the footprint function).
        void* (__cdecl* renderFlags)();
        void* (__cdecl* lightObject)();
        uint32_t (__thiscall* shadowColor)(void* light);
        const float* shadowCell;    // 1/16: a cell of the shadow texture
        const float* const* shadowHalfW;
        const float* const* shadowHalfH;
    } g;

    decltype(Fn::footprint) g_origFootprint = nullptr;

    uintptr_t callAddr(uintptr_t at)
    {
        return at + 5 + *reinterpret_cast<const int32_t*>(at + 1);
    }

    template <class T>
    T callTarget(uintptr_t at)
    {
        return reinterpret_cast<T>(callAddr(at));
    }

    template <class T>
    T operand(uintptr_t at)
    {
        return *reinterpret_cast<T const*>(at);
    }

    // The view's fields (cWorldView): zoom, the see-through circles, the pass counters.
    struct Circle
    {
        int16_t x, y;
        uint32_t hits;
        float fade;
    };
    static_assert(sizeof(Circle) == 12);

    float zoom(const uint8_t* view) { return *reinterpret_cast<const float*>(view + 0xB60); }
    Circle* circles(uint8_t* view) { return reinterpret_cast<Circle*>(view + 0x96B3C); }
    // None for a film of the world without the hero: nothing opens about somebody who isn't there.
    int32_t circleCount(const uint8_t* view) { return WorldLight::isAlone() ? 0 : *reinterpret_cast<const int32_t*>(view + 0x96FEC); }

    struct Vertex
    {
        float x, y, z, rhw;
        uint32_t color, specular;
        float u, v;
    };
    static_assert(sizeof(Vertex) == cSpriteBatcher::vertexSize);

    IDirectDrawSurface7* lookup(uint32_t handle)
    {
        cTexture* texture = cTextureManager::instance()->get(handle);
        return texture ? texture->surface : nullptr;
    }

    // The quads of one texture, drawn through the batcher in the order they came.
    // The quads of one texture, drawn through the batcher in the order they came. A full batch is drawn and started
    // over (the 16-bit indices reach 16384 vertices).
    struct Batch
    {
        static constexpr uint32_t kQuads = 4096;
        Vertex vertices[kQuads * 4];
        uint16_t indices[kQuads * 6];
        uint32_t quads = 0;
        uint32_t texture = 0;

        Batch()
        {
            for (uint32_t q = 0; q < kQuads; ++q)
            {
                const uint16_t b = static_cast<uint16_t>(q * 4);
                uint16_t* i = &indices[q * 6];
                i[0] = b; i[1] = b + 1; i[2] = b + 2; i[3] = b + 2; i[4] = b + 1; i[5] = b + 3;
            }
        }

        // `follow`: quads that come right after this one and must share its draw (a piece's edge strips).
        void add(DeviceProxy* proxy, const Vertex* v, uint32_t follow = 0)
        {
            if (quads + 1 + follow > kQuads)
            {
                draw(proxy);
            }
            Vertex* d = &vertices[quads * 4];
            d[0] = v[0];
            d[1] = v[1];
            d[2] = v[2];
            d[3] = v[3];
            ++quads;
        }

        void draw(DeviceProxy* proxy)
        {
            if (!quads)
            {
                return;
            }
            proxy->drawQuads(&lookup, texture, 0, cSpriteBatcher::fvf, vertices, quads * 4, indices, quads * 6);
            quads = 0;
        }
    };
    Batch g_batch;     // 160 KB, static

    int32_t ftol(float v) { return static_cast<int32_t>(v); }

    // The game's integer square root (bit by bit, rounded to the nearer).
    int32_t isqrt(int32_t n)
    {
        int32_t root = 0;
        for (int32_t bit = 0x10000000; bit; bit >>= 2)
        {
            const int32_t t = bit + root;
            root >>= 1;
            if (t <= n)
            {
                n -= t;
                root += bit;
            }
        }
        return root < n ? root + 1 : root;
    }

    // The see-through circles: a corner inside one gets the alpha of its distance from the center.
    void fade(uint8_t* view, Vertex (&v)[4])
    {
        const float z = zoom(view);
        const int32_t r = ftol(*g.fadeRadius / z);
        Circle* c = circles(view);
        const int32_t n = circleCount(view);
        for (int32_t i = 0; i < n; ++i, ++c)
        {
            for (Vertex& p : v)
            {
                if (!(static_cast<float>(c->x - r) < p.x) || static_cast<float>(c->x + r) < p.x ||
                    !(static_cast<float>(c->y - r) < p.y) || !(p.y < static_cast<float>(c->y + r)))
                {
                    continue;
                }
                const int32_t dx = ftol(p.x) - c->x, dy = ftol(p.y) - c->y;
                int32_t d = 0x7D00;
                if (dx <= 0x7D00 && dy <= 0x7D00 && dx >= -0x7D00 && dy >= -0x7D00)
                {
                    d = isqrt(dy * dy + dx * dx);
                }
                double t = static_cast<double>(d) * z / *g.fadeRadius;
                if (!(t <= *g.one))
                {
                    t = *g.one;
                }
                const double alpha = (*g.one - c->fade) * static_cast<double>(*g.fadeMin) +
                    (static_cast<double>(*g.full) - *g.fadeMin) * t;
                p.color = static_cast<uint32_t>(static_cast<int32_t>(alpha)) << 24 | (p.color & 0xFFFFFF);
                ++c->hits;
            }
        }
    }

    // The same in Ancaria's light, round and soft (ff.hlsl's leftOf): a piece only says with its alpha that it opens there. Not at once, either: who
    // walks behind a house comes to be seen through it within a moment.
    struct Seen
    {
        float x, y, open;
        bool covered;
    };
    std::vector<Seen> g_seen, g_seenBefore;     // the circles of this frame, those of the last
    constexpr double kOpens = 180.0;            // milliseconds
    constexpr float kLeft = 0.10f;              // of a drawing, in the middle
    constexpr uint32_t kOpensAlpha = 0xFE;
    // ... and with one up to 250 that no more than that of it is there yet, or still (FarTiles::there).
    uint32_t coming(uint32_t color, float there)
    {
        return there >= 1.0f ? color : static_cast<uint32_t>(std::clamp(250.0f * there + 0.5f, 1.0f, 250.0f)) << 24 | (color & 0xFFFFFF);
    }
    float g_there = 1.0f;       // of the object that is being drawn

    // Whether a piece between these corners (pixels of the frame) opens anywhere. Before the first one at a circle the light keeps what lies behind it.
    bool opens(float left, float top, float right, float bottom, float reach, DeviceProxy* proxy)
    {
        bool any = false;
        for (Seen& s : g_seen)
        {
            if (left < s.x + reach && right > s.x - reach && top < s.y + reach && bottom > s.y - reach)
            {
                DDrawRhi::Device* device = s.covered ? nullptr : DDrawRhi::Device::from(proxy->real());
                if (device)
                {
                    device->behind({s.x, s.y, reach, 0.0f});
                }
                s.covered = any = true;
            }
        }
        return any;
    }

    // Before a drawing that opens: the circles the game has made by now. It makes one for each of them as it draws them, and none are left when the next
    // frame begins.
    void openings(uint8_t* view, DeviceProxy* proxy, double now)
    {
        static double s_last = 0.0, s_passed = 0.0;
        const size_t n = static_cast<size_t>(std::max(circleCount(view), 0));
        if (n < g_seen.size() || !n)
        {
            if (!g_seen.empty())
            {
                g_seenBefore.swap(g_seen);
                g_seen.clear();
                s_passed = std::clamp(now - s_last, 0.0, 100.0);
                s_last = now;
            }
            if (!n)
            {
                return;
            }
        }
        const bool more = n > g_seen.size();
        while (g_seen.size() < n)
        {
            const Circle& c = circles(view)[g_seen.size()];
            Seen s{static_cast<float>(c.x), static_cast<float>(c.y), 1.0f, false};
            float nearest = 96.0f * 96.0f;
            for (const Seen& b : g_seenBefore)
            {
                const float dx = b.x - s.x, dy = b.y - s.y, d = dx * dx + dy * dy;
                if (d < nearest)
                {
                    nearest = d;
                    s.open = std::clamp(b.open + static_cast<float>((b.covered ? s_passed : -s_passed) / kOpens), 0.0f, 1.0f);
                }
            }
            g_seen.push_back(s);
        }
        DDrawRhi::Device* device = more ? DDrawRhi::Device::from(proxy->real()) : nullptr;
        if (!device)
        {
            return;
        }
        // More of them than the shader has room for: those nearest to the middle of the screen, where the hero is.
        const Seen* order[100];
        const size_t all = std::min(g_seen.size(), std::size(order));
        for (size_t i = 0; i < all; ++i)
        {
            order[i] = &g_seen[i];
        }
        DDrawRhi::Device::Openings where = {};
        const size_t some = std::min(all, where.size());
        const float cx = **g.halfW, cy = **g.halfH;
        const auto away = [cx, cy](const Seen* s) { return (s->x - cx) * (s->x - cx) + (s->y - cy) * (s->y - cy); };
        if (all > some)
        {
            std::partial_sort(order, order + some, order + all, [&](const Seen* a, const Seen* b) { return away(a) < away(b); });
        }
        const float reach = *g.fadeRadius / zoom(view);
        for (size_t i = 0; i < some; ++i)
        {
            const float open = order[i]->open * order[i]->open * (3.0f - 2.0f * order[i]->open);
            where[i] = {order[i]->x, order[i]->y, reach, 1.0f - (1.0f - kLeft) * open};
        }
        device->openings(where);
    }

    // How much of a quad shows at `x`, `y`: a wall seen through goes from corner to corner over the two triangles (Batch).
    uint32_t alphaAt(const Vertex (&v)[4], float x, float y)
    {
        const float s = (x - v[0].x) / (v[2].x - v[0].x), t = (y - v[0].y) / (v[1].y - v[0].y);
        const auto a = [&](int c) { return static_cast<float>(v[c].color >> 24); };
        const float shows = s + t < 1.0f ? a(0) + s * (a(2) - a(0)) + t * (a(1) - a(0))
            : a(3) + (1.0f - s) * (a(1) - a(3)) + (1.0f - t) * (a(2) - a(3));
        return static_cast<uint32_t>(std::clamp(shows + 0.5f, 0.0f, 255.0f)) << 24;
    }

    // Where a pass keeps, in its stack frame, whether statics are lit and the light object.
    struct Locals
    {
        uint32_t lit, light;
    };
    constexpr Locals kObjects2 = {0x1B, 0x34};   // objects2 (0x62FF60)
    constexpr Locals kObjects1 = {0x17, 0x3C};   // the first object pass (0x62E410)

    struct Entry
    {
        uint32_t kind;
        uint32_t id;
        float x, y;
    };

    // What the game has painted more than once and shows one picture after the other, drawn between two of them ([Render] SmoothPictures,
    // ddrawrhi/moves.h): how, as long as this frame lasts.
    namespace Moves = DDrawRhi::Moves;
    struct Between
    {
        static constexpr size_t kPieces = 32;
        uint32_t picture = ~0u, shown = ~0u;    // the one it is time for, and the last whose pixels were there
        uint32_t frame = 0, number = 0;         // Moves::add's, 0: only `shown`
        float part = -1.0f;
        int16_t left = 0, top = 0, right = 0, bottom = 0;   // both pictures together, the game's pixels from the drawing's place
        int16_t nextTop = 0;                                // the second alone
    };
    std::unordered_map<uint32_t, Between> g_between;        // by the number of the first picture

    // The game's clock, a moment of one frame: whole milliseconds as the game has them, and the rest of the last one.
    int32_t clock(const uint8_t* timer, float& rest)
    {
        const int64_t counter = *reinterpret_cast<const int64_t*>(timer + 0x10) * 1000, frequency = *reinterpret_cast<const int64_t*>(timer + 0x20);
        rest = static_cast<float>(static_cast<double>(counter % frequency) / static_cast<double>(frequency));
        return static_cast<int32_t>(counter / frequency);
    }

    // A picture's pieces, and with that their sheets asked for. 0: not one that can be shown so, whole pixels and none of them scaled.
    size_t piecesOf(void* frames, uint32_t index, Moves::Piece* out)
    {
        const uint32_t* count = g.frame(frames, index);
        const float* q = count && *count <= Between::kPieces ? g.frameQuads(frames, index) : nullptr;
        if (!q)
        {
            return 0;
        }
        q += 4;
        for (uint32_t i = 0; i < *count; ++i, q += 9)
        {
            const float to[8] = {q[-1], q[0], q[-3], q[-2], q[1] * 256.0f, q[2] * 256.0f, q[3] * 256.0f, q[4] * 256.0f};
            int whole[8];
            for (int k = 0; k < 8; ++k)
            {
                whole[k] = static_cast<int>(std::lround(to[k]));
                if (std::abs(to[k] - static_cast<float>(whole[k])) > 0.01f || std::abs(whole[k]) > 0x7FFF)
                {
                    return 0;
                }
            }
            if (whole[4] < 0 || whole[5] < 0 || whole[6] > 256 || whole[7] > 256 || whole[6] - whole[4] != whole[2] - whole[0] ||
                whole[7] - whole[5] != whole[3] - whole[1] || whole[2] <= whole[0] || whole[3] <= whole[1])
            {
                return 0;
            }
            out[i] = {lookup(*reinterpret_cast<const uint32_t*>(q - 4)), static_cast<int16_t>(whole[0]), static_cast<int16_t>(whole[1]),
                static_cast<int16_t>(whole[2]), static_cast<int16_t>(whole[3]), static_cast<uint8_t>(whole[4]), static_cast<uint8_t>(whole[5])};
        }
        return *count;
    }

    // `picture` of a drawing's `count` is on, `part` of the way to the next.
    const Between& between(void* frames, uint32_t first, uint32_t count, uint32_t picture, float part)
    {
        Between& b = g_between[first];
        if (b.frame == Moves::frame() && b.picture == picture && b.part == part)
        {
            return b;       // another of its kind in the same frame
        }
        static Moves::Piece s_now[Between::kPieces], s_next[Between::kPieces];
        if (b.picture != picture)
        {
            // Every picture has sheets of its own, transparent until their pixels are there: they are asked for ahead of time.
            for (uint32_t i = 4; i > 1; --i)
            {
                piecesOf(frames, first + (picture + i) % count, s_next);
            }
        }
        b.frame = Moves::frame();
        b.picture = picture;
        b.part = part;
        b.number = 0;
        const size_t next = piecesOf(frames, first + (picture + 1) % count, s_next), now = piecesOf(frames, first + picture, s_now);
        if (now && !Moves::ready(s_now, now) && b.shown != ~0u)
        {
            return b;       // until then the one before stays
        }
        b.shown = picture;
        if (now && next && Moves::ready(s_next, next))
        {
            b.number = Moves::add(s_now, now, s_next, next, part, first, picture);
            b.left = b.top = 0x7FFF;
            b.right = b.bottom = -0x7FFF;
            for (size_t i = 0; i < now + next; ++i)
            {
                const Moves::Piece& p = i < now ? s_now[i] : s_next[i - now];
                b.left = std::min(b.left, p.left);
                b.top = std::min(b.top, p.top);
                b.right = std::max(b.right, p.right);
                b.bottom = std::max(b.bottom, p.bottom);
                b.nextTop = i <= now ? p.top : std::min(b.nextTop, p.top);
            }
        }
        return b;
    }

    // Draws what is between two pictures: one quad, its texture coordinates (all of `v` is filled in) places on the drawing.
    void drawBetween(DeviceProxy* proxy, uint32_t number, uint32_t texture, const Vertex* v)
    {
        g_batch.draw(proxy);
        proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(Moves::kState), number);
        g_batch.texture = texture;
        g_batch.add(proxy, v);
        g_batch.draw(proxy);
        proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(Moves::kState), 0);
    }

    // A house the hero is in shows no front, and its open door goes on lighting the ground before it (panes.h), as before he went in: the lamps of its
    // rooms stay in there (Luce::Lamp::room). x, y: where the static of the room's
    // piece stands, from the middle of the view.
    void frontDoors(uint32_t number, int32_t placeX, int32_t placeY, float x, float y, float halfW, float halfH, float z)
    {
        Panes::Front fronts[Panes::kFronts];
        for (size_t i = 0, count = Panes::fronts(number, placeX, placeY, fronts); i < count; ++i)
        {
            const Panes::Front& f = fronts[i];
            Panes::Pane panes[Panes::kMost];
            const size_t glazed = Panes::of(f.number, f.x, f.y, panes);
            if (Panes::Door d; Panes::door(f.number, d) && d.pane < glazed)
            {
                const float left = (x + static_cast<float>(f.x - placeX) + f.left) / z + halfW, top = (y + static_cast<float>(f.y - placeY) + f.top) / z + halfH;
                WorldLight::doorway(left + d.x0 / z, top + d.y0 / z, left + d.x1 / z, top + d.y1 / z, d.height / z, d.sill / z, d.wall / z,
                    f.whole ? 1.0f - panes[d.pane].dark : panes[d.pane].dark - 1.0f);
            }
        }
    }

    // The game counts what is on an upper storey from the cells of the ground floor, far lower than it draws it, and the light that goes with the hero,
    // who is where he is drawn, hardly reached the walls up there. The light counts all of the open storey from its own floor: how high that one is, the
    // game's pixels, and in which frame it was seen.
    struct Storey
    {
        float height;
        uint32_t when;
    };
    Storey g_storey = {};
    float above()
    {
        return g_storey.when + 1 >= Moves::frame() ? g_storey.height : 0.0f;
    }

    // The storeys of its building a static belongs to, a bit each. Without the first bit it is seen only while the hero is in there: rooms, and what
    // stands in them.
    uint16_t storeys(const uint8_t* record)
    {
        return static_cast<uint16_t>(record[0x2B] | record[0x2C] << 8);
    }
    bool roomOnly(uint16_t mask)
    {
        return mask && !(mask & 1);
    }

    // What the light gets to know about a drawing beside its place.
    uint32_t volumeOf(uint32_t index, const DDrawRhi::AncariaPack::Drawing& what, bool house)
    {
        return !house && what.what & DDrawRhi::AncariaPack::Drawing::Lantern ? WorldLight::kWarm
            : !house && WorldLight::bare(index) ? WorldLight::bare(index) : WorldLight::volume(index, what);
    }

    // What a house hides while the hero is in it: the game draws its rooms in place of its front, its roof and its doors. All that still stands there, and by
    // day the grass before the house lost its shadow at the first step inside. So the light gets it all the same, its shape alone (Luce::kHidden), and with
    // that throws the shadows on what is outside (luce.hlsl, Chiusa). What stands before such a piece is drawn there too: the game goes by its own order, not
    // by where a thing meets the ground, and only that order tells what covers what.
    struct Hidden
    {
        int32_t x, y, sprite;       // its place, the world's pixels; its descriptor
        double row;                 // its tile's, likewise
        uint8_t list;               // the game draws what lies on the ground first, then what stands, then what lies over it
        bool seen;                  // no house hides it: only there to cover those before it
        bool built;                 // the game's flag for a piece of a building
        float left, top, right, bottom;     // the drawing, from its place
    };
    struct Hides
    {
        std::vector<Hidden> pieces;
        std::vector<std::pair<uint32_t, bool>> houses;      // those about, by their numbers; is it open?
        const void* map = nullptr;
        int64_t column = 0, row = 0;    // where the view was
        float zoom = 0.0f;
        uint32_t looked = 0, frame = ~0u;
    };
    Hides g_hides;

    // Is that house open? One whose number the game doesn't know isn't.
    bool open(const cMapData* map, uint32_t number)
    {
        return map->houses && number < static_cast<size_t>(map->housesEnd - map->houses) && map->houses[number].storey != 1;
    }

    // A static's quads (of a door that stirs, its first picture's), as draw() reads them. nullptr: none.
    const float* quadsOf(int32_t sprite, uint32_t& index, uint32_t& count)
    {
        const uint8_t* const desc = g.sprite(*g.sprites, sprite);
        index = desc ? *reinterpret_cast<const uint32_t*>(desc + 0x10) : 0;
        void* const frames = index ? g.frames() : nullptr;
        const uint32_t* const n = frames ? g.frame(frames, index) : nullptr;
        const float* const q = n && *n ? g.frameQuads(frames, index) : nullptr;
        count = q ? *n : 0;
        return q ? q + 4 : nullptr;
    }

    // Looks for the pieces around the view. Seldom: the houses stay where they are.
    void lookForHidden(const cWorldView* view, double midX, double midY, float z)
    {
        Hides& h = g_hides;
        h.pieces.clear();
        h.houses.clear();
        cMapData* const map = view->mapData;
        const auto number = [](const uint8_t* record, size_t at) { uint32_t v; std::memcpy(&v, record + at, sizeof(v)); return v; };
        struct Anchor
        {
            int32_t column, row;
            bool open;
        };
        static std::vector<Anchor> s_anchors;
        s_anchors.clear();
        const auto isOpen = [&](const Tile& tile, int32_t column, int32_t row) {
            if (!(tile.marks & 1))
            {
                return false;
            }
            column += tile.houseColumn;
            row += tile.houseRow;
            for (const Anchor& a : s_anchors)
            {
                if (a.column == column && a.row == row)
                {
                    return a.open;
                }
            }
            // Of the objects there one is the house.
            const Tile* const stands = view->tileAt(column, row);
            uint32_t id = stands && stands->marks & 1 ? stands->statics : 0;
            bool found = false;
            for (int k = 0; id && k < 256; ++k)
            {
                const auto* const record = static_cast<const uint8_t*>(g.staticObject(map, id));
                if (!record)
                {
                    break;
                }
                if (number(record, 0x08) & 0x10)
                {
                    const uint32_t its = number(record, 0x27);
                    found = open(map, its);
                    h.houses.emplace_back(its, found);
                    break;
                }
                id = number(record, 0x1F);
            }
            s_anchors.push_back({column, row, found});
            return found;
        };
        // The tiles of a stretch of the world in the game's order. d: how far down, 24 of the world's pixels each; e: how far to the right, 48.
        struct Stretch
        {
            int top, bottom, left, right;
        };
        const auto each = [&](const Stretch& s, auto&& what) {
            for (int d = s.top; d <= s.bottom; ++d)
            {
                for (int e = s.left + ((s.left + d) & 1); e <= s.right; e += 2)
                {
                    const int column = (d + e) / 2, row = (d - e) / 2;
                    if (const Tile* const tile = view->tileAt(column, row))
                    {
                        what(*tile, column, row, d, e);
                    }
                }
            }
        };
        // A piece hangs on a tile near its foot: over that it may be as high as a tower, and half a hall wide.
        constexpr int kAside = 10, kAbove = 10, kBelow = 40;
        const WorldLight::Edges& edges = WorldLight::edges();
        const double halfW = 0.5 * **g.width, halfH = 0.5 * **g.height;
        const Stretch all = {static_cast<int>(std::floor((midY - (halfH + edges.top) * z) / 24.0)) - kAbove, static_cast<int>(std::ceil((midY + (halfH + edges.bottom) * z) / 24.0)) + kBelow,
            static_cast<int>(std::floor((midX - (halfW + edges.left) * z) / 48.0)) - kAside, static_cast<int>(std::ceil((midX + (halfW + edges.right) * z) / 48.0)) + kAside};
        Stretch its = {INT_MAX, INT_MIN, INT_MAX, INT_MIN};
        each(all, [&](const Tile& tile, int column, int row, int d, int e) {
            if (isOpen(tile, column, row))
            {
                its = {std::min(its.top, d), std::max(its.bottom, d), std::min(its.left, e), std::max(its.right, e)};
            }
        });
        if (its.top > its.bottom)
        {
            return;
        }
        its = {std::max(its.top - kAbove, all.top), std::min(its.bottom + kBelow, all.bottom), std::max(its.left - kAside, all.left), std::min(its.right + kAside, all.right)};
        static std::vector<Hidden> s_found;
        s_found.clear();
        each(its, [&](const Tile& tile, int column, int row, int d, int) {
            const bool opened = isOpen(tile, column, row), house = (tile.marks & 1) != 0;
            uint32_t id = tile.statics;
            for (int k = 0; id && k < 256; ++k)
            {
                const auto* const record = static_cast<const uint8_t*>(g.staticObject(map, id));
                if (!record)
                {
                    break;
                }
                const uint32_t has = number(record, 0x08);
                const int32_t sprite = static_cast<int32_t>(number(record, 0x04)), x = static_cast<int32_t>(number(record, 0x0E)), y = static_cast<int32_t>(number(record, 0x12));
                const uint16_t storey = storeys(record);
                id = number(record, 0x1F);
                const uint8_t* const desc = sprite && !(has & 0x2B0) ? g.sprite(*g.sprites, sprite) : nullptr;        // 0x20: a miniature
                const uint32_t kind = desc ? number(desc, 0) : 0;
                const bool storeyed = house && (kind & 0x800004 || has & 8);
                if (!desc || (storeyed && storey != 1))
                {
                    continue;
                }
                uint32_t index, count;
                const float* q = quadsOf(sprite, index, count);
                Hidden p = {x, y, sprite, 24.0 * d, static_cast<uint8_t>(kind & 4 ? storey == 1 ? 0 : 1 : kind & 0x800000 ? 3 : 2), !(opened && storeyed), (has & 8) != 0, 1e9f, 1e9f, -1e9f, -1e9f};
                for (uint32_t i = 0; i < count; ++i, q += 9)
                {
                    p.left = std::min(p.left, q[-1]);
                    p.right = std::max(p.right, q[-3]);
                    p.top = std::min(p.top, q[0]);
                    p.bottom = std::max(p.bottom, q[-2]);
                }
                if (count)
                {
                    s_found.push_back(p);
                }
            }
        });
        std::stable_sort(s_found.begin(), s_found.end(), [](const Hidden& a, const Hidden& b) { return a.list < b.list; });
        for (const Hidden& p : s_found)
        {
            const float x = static_cast<float>(p.x), y = static_cast<float>(p.y);
            if (!p.seen || std::any_of(h.pieces.begin(), h.pieces.end(), [&](const Hidden& o) {
                    const float dx = static_cast<float>(o.x) - x, dy = static_cast<float>(o.y) - y;
                    return !o.seen && p.left < o.right + dx && p.right > o.left + dx && p.top < o.bottom + dy && p.bottom > o.top + dy;
                }))
            {
                h.pieces.push_back(p);
            }
        }
    }

    // Once in a frame with a room in it, in the state that has the game's flags for a static. `atX`, `atY`: where the world's pixel (0, 0) is, as the entries
    // have their places.
    void drawHidden(const cWorldView* view, DeviceProxy* proxy, float atX, float atY)
    {
        Hides& h = g_hides;
        const cMapData* const map = view->mapData;
        double midX, midY, z8;
        if (!map || !WorldLight::middle(midX, midY, z8))
        {
            return;
        }
        const float z = zoom(reinterpret_cast<const uint8_t*>(view));
        const auto column = static_cast<int64_t>(std::floor(midX / 96.0)), row = static_cast<int64_t>(std::floor(midY / 96.0));
        if (h.map != map || h.column != column || h.row != row || h.zoom != z || Moves::frame() - h.looked > 240 ||
            std::any_of(h.houses.begin(), h.houses.end(), [&](const std::pair<uint32_t, bool>& its) { return open(map, its.first) != its.second; }))
        {
            h.map = map;
            h.column = column;
            h.row = row;
            h.zoom = z;
            h.looked = Moves::frame();
            lookForHidden(view, midX, midY, z);
        }
        if (h.pieces.empty())
        {
            return;
        }
        using Drawing = DDrawRhi::AncariaPack::Drawing;
        const float halfW = **g.halfW, halfH = **g.halfH, zero = *g.zero;
        const WorldLight::Edges& edges = WorldLight::edges();
        const float x0 = zero - edges.left, y0 = zero - edges.top, x1 = **g.width + edges.right, y1 = **g.height + edges.bottom;
        uint32_t texture = 0;
        DWORD drawn = 0;
        g_batch.draw(proxy);
        for (const Hidden& p : h.pieces)
        {
            const float cx = (static_cast<float>(p.x) + atX - halfW) / z + halfW, cy = (static_cast<float>(p.y) + atY - halfH) / z + halfH;
            if (!(p.left / z + cx < x1) || p.right / z + cx < x0 || !(p.top / z + cy < y1) || p.bottom / z + cy < y0)
            {
                continue;
            }
            uint32_t index, count;
            const float* q = quadsOf(p.sprite, index, count);
            const Drawing* const what = q ? WorldLight::drawing(index) : nullptr;
            // As draw() has it.
            const float its = WorldLight::rowAt(p.row), lowest = what && what->bottom ? cy + (p.top + static_cast<float>(what->bottom)) / z : 1e9f;
            const uint32_t is = what ? what->what : p.built ? Drawing::Building : 0;
            const bool house = (is & Drawing::Building) != 0, shines = (is & Drawing::Shines) != 0, flat = p.list < 2 || is & Drawing::Floor;
            const uint32_t mark = WorldLight::mark(flat ? is & Drawing::Shaped ? WorldLight::Kind::Cliff : house ? WorldLight::Kind::Deck : WorldLight::Kind::Flat
                : !house ? WorldLight::Kind::Object : shines ? WorldLight::Kind::HouseShines : WorldLight::Kind::House, lowest < 1e8f ? lowest : its, lowest,
                lowest < 1e8f ? std::max(its - lowest, 0.0f) + static_cast<float>(what->lower) / z : 0.0f, what ? volumeOf(index, *what, house) : 0);
            if (const DWORD how = p.seen ? 2 : 1; how != drawn)
            {
                g_batch.draw(proxy);
                drawn = how;
                proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(DDrawRhi::Luce::kHidden), how);
            }
            for (uint32_t i = 0; i < count; ++i, q += 9)
            {
                const float left = q[-1] / z + cx, right = q[-3] / z + cx, up = q[0] / z + cy, down = q[-2] / z + cy;
                if (!(left < x1) || right < x0 || !(up < y1) || down < y0)
                {
                    continue;
                }
                if (const uint32_t handle = *reinterpret_cast<const uint32_t*>(q - 4); handle != texture)
                {
                    g_batch.draw(proxy);
                    texture = handle;
                    g_batch.texture = handle;
                }
                const uint32_t piece = WorldLight::piece(q[1], q[2], q[3], q[4]) - (p.seen ? 0x03000000u : 0u);     // ff.hlsl, psHidden
                const Vertex v[4] = {{left, up, 0.0f, 1.0f, piece, mark, q[1], q[2]}, {left, down, 0.0f, 1.0f, piece, mark, q[1], q[4]},
                    {right, up, 0.0f, 1.0f, piece, mark, q[3], q[2]}, {right, down, 0.0f, 1.0f, piece, mark, q[3], q[4]}};
                g_batch.add(proxy, v);
            }
        }
        g_batch.draw(proxy);
        proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(DDrawRhi::Luce::kHidden), 0);
    }

    // The entry as the game draws it; false: not this device (the game's code runs).
    bool draw(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame, const Locals& at)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!proxy || device != proxy)
        {
            return false;
        }
        const uint8_t* record = static_cast<const uint8_t*>(g.staticObject(*reinterpret_cast<void**>(view + 4), entry->id));
        const int32_t spriteId = *reinterpret_cast<const int32_t*>(record + 4);
        if (!spriteId)
        {
            return true;
        }
        const float there = !WorldLight::active() ? 1.0f : FarTiles::there(*reinterpret_cast<const uint16_t*>(record + 0xC));
        if (there <= 0.0f)
        {
            return true;
        }
        g_there = there;        // for its shadow
        uint8_t* desc = g.sprite(*g.sprites, spriteId);
        const uint32_t descFlags = *reinterpret_cast<const uint32_t*>(desc);
        if (entry->kind & 0x10)
        {
            uint32_t x, y;
            std::memcpy(&x, &entry->x, 4);
            std::memcpy(&y, &entry->y, 4);
            g.footprint(view, device, desc, x, y);
        }
        void* light = *reinterpret_cast<void* const*>(frame + at.light);
        const bool luce = WorldLight::active();     // drawn for Ancaria's light (world_light.h)
        float row = luce ? WorldLight::rowOf(view, entry) : 0.0f;
        const uint16_t mask = storeys(record);
        const bool indoors = luce && roomOnly(mask);
        if (descFlags & 0x20000)
        {
            if (luce)
            {
                const float z = zoom(view), halfW = **g.halfW, halfH = **g.halfH;
                WorldLight::lamp(entry->id, (entry->x - halfW) / z + halfW, (entry->y - halfH) / z + halfH,
                    static_cast<float>(*reinterpret_cast<const uint16_t*>(desc + 0x32)) * there, row - (indoors ? above() / z : 0.0f), 0.0f,
                    indoors ? Opened::staysIn(*reinterpret_cast<const int32_t*>(record + 0xE), *reinterpret_cast<const int32_t*>(record + 0x12)) : 0);
                WorldLight::beforeRecord();
            }
            g.recordLight(light, *reinterpret_cast<const int32_t*>(record + 0xE), *reinterpret_cast<const int32_t*>(record + 0x12),
                *reinterpret_cast<const uint16_t*>(desc + 0x32));
            if (luce)
            {
                WorldLight::afterRecord(entry->x, entry->y);
            }
        }
        const uint32_t firstPicture = *reinterpret_cast<const uint32_t*>(desc + 0x10);
        uint32_t index = firstPicture;
        const uint32_t frameCount = *reinterpret_cast<const uint16_t*>(desc + 0x2C);
        float part = 0.0f;      // of the way to the next picture
        if (frameCount > 1)
        {
            const int32_t period = static_cast<int32_t>(desc[0x30] * frameCount * 10);
            float rest = 0.0f;
            const int32_t ms = clock(g.timer(), rest) % period;
            const int32_t pictures = (ms < 0 ? ms + period : ms) * static_cast<int32_t>(frameCount);    // (below zero: the PC has been on for 25 days)
            index += static_cast<uint32_t>(pictures / period);
            part = (static_cast<float>(pictures % period) + rest * static_cast<float>(frameCount)) / static_cast<float>(period);
        }
        void* frames = g.frames();
        if (*g.worldFlags & 0x400)
        {
            return true;
        }
        const Between* moving = nullptr;
        if (frameCount > 1 && luce && Config::render.smoothPictures && !(descFlags & 0x10))
        {
            moving = &between(frames, firstPicture, frameCount, index - firstPicture, part);
            index = firstPicture + moving->shown;
            moving = moving->number ? moving : nullptr;
        }
        const uint32_t* quadSet = g.frame(frames, index);
        if (!quadSet)
        {
            return true;
        }
        const float* quads = g.frameQuads(frames, index);
        if (!quads)
        {
            return true;
        }
        g.renderFlag(flags, 0x20, 0);
        g.renderFlag(flags, 8, 0);
        g.renderFlag(flags, 0x10, 0);
        g.renderFlag(flags, 2, 0);
        g.renderFlag(flags, 0x800, 0);
        g.renderFlag(flags, 0x4000, 1);
        const bool depth = (descFlags & 0x200) != 0;
        float height = 0.0f;
        if (depth)
        {
            g.renderFlag(flags, 0x100, 1);
            g.renderFlag(flags, 1, 1);
            height = static_cast<float>(record[0x33] * 0x1C);
        }
        else
        {
            g.renderFlag(flags, 0x100, 0);
            g.renderFlag(flags, 1, 0);
        }
        ++*reinterpret_cast<uint32_t*>(view + 0x97090);
        // Quads the game's batcher holds come first.
        g.flush(view + g.batcherOffset, device);
        if (indoors && g_hides.frame != Moves::frame())
        {
            g_hides.frame = Moves::frame();
            g.renderFlag(flags, 0x100, 0);
            g.renderFlag(flags, 1, 0);
            const int32_t atX = *reinterpret_cast<const int32_t*>(record + 0xE), atY = *reinterpret_cast<const int32_t*>(record + 0x12);
            if (Opened::staysIn(atX, atY) == DDrawRhi::Luce::Lamp::Tent)
            {
                WorldLight::inTent(atX, atY);
            }
            drawHidden(reinterpret_cast<const cWorldView*>(view), proxy, entry->x - static_cast<float>(atX), entry->y - static_cast<float>(atY));
            g.renderFlag(flags, 0x100, depth ? 1 : 0);
            g.renderFlag(flags, 1, depth ? 1 : 0);
        }

        const float z = zoom(view);
        const float halfW = **g.halfW, halfH = **g.halfH, w = **g.width, h = **g.height, zero = *g.zero;
        const int32_t placeX = *reinterpret_cast<const int32_t*>(record + 0xE), placeY = *reinterpret_cast<const int32_t*>(record + 0x12);
        // A tree on a slope goes where the ground took its foot.
        Slopes::Shift slope;
        const bool slopes = Config::render.treesOnSlopes && Slopes::of(firstPicture, placeX, placeY, slope);
        const float cx = (entry->x - halfW) / z + halfW;
        const float cy = (entry->y + slope.down - halfH) / z + halfH;
        row += luce ? slope.down / z : 0.0f;
        const WorldLight::Edges& edges = WorldLight::edges();       // for the light, more than the screen
        const float x0 = zero - edges.left, y0 = zero - edges.top, x1 = w + edges.right, y1 = h + edges.bottom;
        const bool lit = frame[at.lit] != 0;
        const uint32_t count = *quadSet;
        const float* q = quads + 4;     // the game's pointer: 0x10 into the 36-byte record
        const DDrawRhi::AncariaPack::Drawing* what = luce ? WorldLight::drawing(index) : nullptr;
        using Drawing = DDrawRhi::AncariaPack::Drawing;
        Drawing swings;
        if (what && frameCount > 1 && what->what & Drawing::Trunk)
        {
            swings = *what;             // a hanged one whose foot looked like a trunk in one of its pictures: roots that come and go
            swings.what &= ~Drawing::Trunk;
            what = &swings;
        }
        const bool shines = what && (what->what & Drawing::Shines) != 0;
        // Castles, gates and bridges are buildings too; the game's flag only says what opens when the hero walks in.
        const bool house = what ? (what->what & Drawing::Building) != 0 : (record[8] & 8) != 0;
        const bool inside = !luce ? false : (record[8] & 8) != 0 && mask != 0
            ? (mask & 1) == 0 && !(what && what->what & Drawing::Shell && Opened::staysInView(index, placeX, placeY)) && !Opened::roofless(index, placeX, placeY)
            : Opened::guest(index, placeX, placeY);
        // An open door. That of a tent is a piece of its own, the shadow over the ground behind it: to the light it is that ground.
        Panes::Door way{};
        const bool leads = what && Panes::door(index, way), shade = leads && way.sill <= 0.0f && way.wall <= 0.0f;
        float up = 0.0f;
        const bool planks = inside && Opened::floor(index, up), flat = descFlags & 4 || planks || shade || (what && what->what & Drawing::Floor);
        if (planks && up >= 0.0f)
        {
            g_storey = {up, Moves::frame()};
        }
        // Where a piece of a wall meets the floor. What else is in a room stands as far up, to the light, as its storey.
        const Opened::Foot* const meets = inside && !planks && what && what->bottom && count ? Opened::wall(index) : nullptr;
        const float storey = inside && !meets ? above() / z : 0.0f;
        if (inside)
        {
            Sunbeams::room(index, placeX, placeY);
        }
        if (indoors)
        {
            frontDoors(index, placeX, placeY, entry->x - halfW, entry->y - halfH, halfW, halfH, z);
        }
        const WorldLight::Kind stands = house ? shines ? WorldLight::Kind::HouseShines : WorldLight::Kind::House : WorldLight::Kind::Object;
        float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};      // the whole drawing, for what the light knows of it
        for (uint32_t i = 0; what && i < count; ++i)
        {
            const float* p = q + i * 9;
            box[0] = p[-1] < box[0] ? p[-1] : box[0];
            box[1] = p[0] < box[1] ? p[0] : box[1];
            box[2] = p[-3] > box[2] ? p[-3] : box[2];
            box[3] = p[-2] > box[3] ? p[-2] : box[3];
        }
        if (what && count && desc[0x63])
        {
            WorldLight::stood(firstPicture, static_cast<float>(*reinterpret_cast<const int16_t*>(desc + 0x5F)) * 2.0f - box[1]);
        }
        float lowest = what && what->bottom && count ? cy + (box[1] + static_cast<float>(what->bottom)) / z : 1e9f;
        float lower = what ? static_cast<float>(what->lower) / z : 0.0f;
        if (moving)
        {
            if (const Drawing* then = WorldLight::drawing(firstPicture + (index - firstPicture + 1) % frameCount); then && then->bottom && lowest < 1e8f)
            {
                lowest += (cy + static_cast<float>(moving->nextTop + then->bottom) / z - lowest) * part;
                lower += (static_cast<float>(then->lower) / z - lower) * part;
            }
        }
        // How far under its drawing the game has it stand, and how far it does. A thing's foot is never above where it is drawn to end; that of a
        // wall drawn from the ground up is, in a room upstairs.
        const float falls = lowest < 1e8f ? std::max(row - lowest, 0.0f) + lower : 0.0f;
        const float line = !meets ? std::max(falls - storey, 0.0f) : meets->corner == Opened::kShaped ? lower + static_cast<float>(meets->left) / z
            : (0.5f * static_cast<float>(meets->left + meets->right) - static_cast<float>(what->bottom)) / z;
        const float level = row - (meets ? falls - line : storey);
        const uint32_t mark = !luce ? 0u : WorldLight::mark(
            flat ? inside ? WorldLight::Kind::Room : what && what->what & Drawing::Shaped ? WorldLight::Kind::Cliff
                : house && !shade ? WorldLight::Kind::Deck : WorldLight::Kind::Flat
            : inside ? static_cast<WorldLight::Kind>(static_cast<uint32_t>(stands) + static_cast<uint32_t>(WorldLight::Kind::Inside)) : stands, lowest < 1e8f ? lowest : level, lowest, line,
            what ? volumeOf(index, *what, house) : 0);
        // A wall of a room is drawn in many pieces, and to the light it is one: each has the line where the floor meets it, from corner to corner of
        // its quads (motore/luce/piedi_muri.py), or the light would change at every joint. It also tells the light that this is a wall.
        const bool leans = luce && inside && !flat && (meets || Opened::partition(index)) && lowest < 1e8f && box[2] > box[0];
        const bool straight = leans && meets && meets->corner != Opened::kShaped;
        const float turn = straight && meets->corner ? (box[0] + static_cast<float>(meets->corner)) / z + cx : -1e6f;       // the room's corner in it
        const auto lean = [&](Vertex (&q4)[4])
        {
            for (Vertex& p : q4)
            {
                float down = line;
                if (straight)
                {
                    const float wide = box[2] - box[0], x = std::clamp((p.x - cx) * z - box[0], 0.0f, wide), c = meets->corner, l = meets->left, r = meets->right, a = meets->at;
                    down = (box[1] + (c <= 0.0f ? l + (r - l) * x / wide : x < c ? l + (a - l) * x / c : a + (r - a) * (x - c) / std::max(wide - c, 1.0f))) / z + cy - p.y;
                }
                p.specular = WorldLight::lean(mark, down, !straight);
            }
        };
        // Adds a piece of it. Where the line of the ground turns it is cut in two.
        const auto add = [&](Vertex (&q4)[4], uint32_t follow)
        {
            const bool turns = leans && q4[0].x + 0.5f < turn && turn < q4[2].x - 0.5f;
            for (int side = 0; side <= (turns ? 1 : 0); ++side)
            {
                Vertex half[4] = {q4[0], q4[1], q4[2], q4[3]};
                for (int y = 0; y < 2 && turns; ++y)
                {
                    Vertex& p = half[side ? y : y + 2];
                    p.x = turn;
                    p.u = q4[y].u + (q4[y + 2].u - q4[y].u) * (turn - q4[0].x) / (q4[2].x - q4[0].x);
                    p.color = alphaAt(q4, p.x, p.y) | (p.color & 0xFFFFFF);
                }
                if (leans)
                {
                    lean(half);
                }
                g_batch.add(proxy, half, follow + (turns && !side ? 1 : 0));
            }
        };
        // What of it was in view before the house opened is what it was then (opened.h); also of a castle's walls, which the light doesn't take for a room.
        Opened::Cut cut;
        uint32_t marks[Opened::kMost + 1] = {mark};
        if (indoors && what && Opened::of(index, cut))
        {
            for (size_t i = 0; i < cut.sources; ++i)
            {
                const Opened::From& from = cut.froms[i];
                const Drawing* was = WorldLight::drawing(from.number);
                const bool built = was && (was->what & Drawing::Building) != 0;
                const WorldLight::Kind kind = from.flat || (was && was->what & Drawing::Floor)
                    ? was && was->what & Drawing::Shaped ? WorldLight::Kind::Cliff : built ? WorldLight::Kind::Deck : WorldLight::Kind::Flat
                    : !built ? WorldLight::Kind::Object : shines ? WorldLight::Kind::HouseShines : WorldLight::Kind::House;
                marks[i + 1] = !was ? mark : WorldLight::mark(kind, row, row, static_cast<float>(from.lower) / z, WorldLight::volume(from.number, *was));
            }
        }
        // The windows and open doors of a house: each has its own light, or none.
        Panes::Pane panes[Panes::kMost];
        const size_t glazed = what && (house || inside || leads) && !shines ? Panes::of(index, placeX, placeY, panes) : 0;
        if (what && count)
        {
            float room = 1.0f;
            for (size_t i = 0; i < glazed; ++i)
            {
                room = panes[i].x1 > panes[i].x0 ? room : 1.0f - panes[i].dark;
            }
            WorldLight::drawn(*what, box[0] / z + cx, box[1] / z + cy, box[2] / z + cx, box[3] / z + cy, level,
                (descFlags & 4) != 0, room, inside ? Opened::staysIn(placeX, placeY) : 0);
            if (leads && way.pane < glazed)
            {
                WorldLight::doorway((box[0] + way.x0) / z + cx, (box[1] + way.y0) / z + cy, (box[0] + way.x1) / z + cx, (box[1] + way.y1) / z + cy,
                    way.height / z, way.sill / z, way.wall / z, 1.0f - panes[way.pane].dark);
            }
        }
        uint32_t plant = what && !house && !inside && !depth ? WorldLight::bends(index) : 0;
        for (uint32_t i = 0; plant && i < count; ++i)
        {
            const float* p = q + i * 9;
            plant = WorldLight::piece(p[1], p[2], p[3], p[4]) != 0xFF000088 ? plant : 0;    // the shader must know where a piece ends
        }
        const float reach = *g.fadeRadius / z;
        if ((descFlags & 0x10) && luce)
        {
            float rest = 0.0f;
            const int32_t ms = clock(g.timer(), rest);
            openings(view, proxy, static_cast<double>(ms) + rest);
        }
        // A bed of flowers or a bush stands down to where its drawing ends: its tile is often behind it, and what is before that wouldn't stir.
        const float foot = plant > 2 ? std::max(row, box[3] / z + cy - 3.0f / z) : row;
        const int32_t itsX = *reinterpret_cast<const int32_t*>(record + 0xE), itsY = *reinterpret_cast<const int32_t*>(record + 0x12);
        const float stands0 = plant ? WorldLight::bent(plant, foot, itsX, itsY) : 1.0f;
        // The middle of the ground it stands on: a bed lies flat, a bush is as deep as it is wide.
        const float amid = plant == 4 ? 0.5f * (box[1] + box[3]) / z + cy : foot - 0.19f * static_cast<float>(box[2] - box[0]) / z;
        const float middle = plant ? WorldLight::middle(cx, 0.5f * (box[0] + box[2]) / z, static_cast<float>(box[2] - box[0]), amid, itsX, itsY) : 0.0f;
        const float room = plant ? WorldLight::kBend / z : 0.0f;
        uint32_t texture = 0;
        moving = plant || glazed ? nullptr : moving;
        if (moving)
        {
            // Everything at once: the shader finds the pieces of both pictures. A pixel to the left and above, for those that begin before the
            // drawing but have their middle in it.
            Vertex v[4];
            for (int c = 0; c < 4; ++c)
            {
                v[c].x = c < 2 ? moving->left / z + cx - 1.0f : moving->right / z + cx;
                v[c].y = c & 1 ? moving->bottom / z + cy : moving->top / z + cy - 1.0f;
                v[c].u = c < 2 ? moving->left - z : moving->right;
                v[c].v = c & 1 ? moving->bottom : moving->top - z;
                v[c].z = depth ? g.spriteDepth(view, v[c].y, height) : 0.0f;
                v[c].rhw = 1.0f;
                v[c].color = coming(WorldLight::piece(0.0f, 0.0f, 1.0f, 1.0f), there);
                v[c].specular = mark;
            }
            if (v[0].x < x1 && v[2].x > x0 && v[0].y < y1 && v[1].y > y0)
            {
                drawBetween(proxy, moving->number, *reinterpret_cast<const uint32_t*>(quads), v);
                ++*reinterpret_cast<uint32_t*>(view + 0x97094);
            }
        }
        for (uint32_t i = moving ? count : 0; i < count; ++i, q += 9)
        {
            const float left = q[-1] / z + cx, right = q[-3] / z + cx;
            const float top = q[0] / z + cy, bottom = q[-2] / z + cy;
            if (!(left - room < x1) || right + room < x0 || !(top < y1) || bottom < y0)
            {
                continue;
            }
            Vertex v[4];
            v[0].x = v[1].x = left;
            v[2].x = v[3].x = right;
            v[0].y = v[2].y = top;
            v[1].y = v[3].y = bottom;
            for (Vertex& p : v)
            {
                p.z = middle;
                p.rhw = stands0;
                p.specular = mark;
            }
            if (luce)
            {
                v[0].color = v[1].color = v[2].color = v[3].color = coming(WorldLight::piece(q[1], q[2], q[3], q[4]), there);
            }
            else if (lit)
            {
                const int32_t xl = ftol(entry->x + q[-1]), xr = ftol(entry->x + q[-3]);
                const int32_t yt = ftol(entry->y + q[0]), yb = ftol(entry->y + q[-2]);
                v[0].color = g.lightAt(light, xl, yt, 0) | 0xFF000000;
                v[1].color = g.lightAt(light, xl, yb, 0) | 0xFF000000;
                v[2].color = g.lightAt(light, xr, yt, 0) | 0xFF000000;
                v[3].color = g.lightAt(light, xr, yb, 0) | 0xFF000000;
            }
            else
            {
                v[0].color = v[1].color = v[2].color = v[3].color = 0xFFFFFFFF;
            }
            if ((descFlags & 0x10) && !luce)
            {
                fade(view, v);
            }
            else if ((descFlags & 0x10) && there >= 1.0f && opens(left, top, right, bottom, reach, proxy))
            {
                for (Vertex& p : v)
                {
                    p.color = kOpensAlpha << 24 | (p.color & 0xFFFFFF);
                }
            }
            if (depth)
            {
                for (Vertex& p : v)
                {
                    p.z = g.spriteDepth(view, p.y, height);
                }
            }
            const uint32_t handle = *reinterpret_cast<const uint32_t*>(q - 4);
            if (handle != texture)
            {
                g_batch.draw(proxy);
                texture = handle;
                g_batch.texture = handle;
            }
            const float e = !luce && g.halfTexel(g.filter) ? *g.texel : 0.0f;
            v[0].u = v[1].u = q[1] + e;
            v[2].u = v[3].u = q[3] - e;
            v[0].v = v[2].v = q[2] + e;
            v[1].v = v[3].v = q[4] - e;
            if (plant && right > left)
            {
                // The wind moves it in the shader: room for that on both sides. Its pieces still end where they did, against each other.
                const float more = room / (right - left), u = more * (q[3] - q[1]);
                v[0].x = v[1].x = left - room;
                v[2].x = v[3].x = right + room;
                v[0].u = v[1].u = v[0].u - u;
                v[2].u = v[3].u = v[2].u + u;
                for (int row2 = 0; row2 < 2; ++row2)
                {
                    const float a = static_cast<float>(v[row2].color >> 24), b = static_cast<float>(v[row2 + 2].color >> 24), step = more * (b - a);
                    const auto alpha = [](Vertex& p, float x) { p.color = static_cast<uint32_t>(std::clamp(x + 0.5f, 0.0f, 255.0f)) << 24 | (p.color & 0xFFFFFF); };
                    alpha(v[row2], a - step);
                    alpha(v[row2 + 2], b + step);
                }
            }
            else if (what && z > 1.0f)
            {
                // From afar a drawing may begin inside a pixel, and the ground under it was never meant to be seen (snow under a
                // cliff's gate): that pixel is the drawing's too. No line where it is cut straight; a piece samples only its own
                // texels, so what is added is its first column or row again.
                constexpr float kTouch = 1.0f / 256.0f;
                if (q[-1] == box[0] && right > left)
                {
                    const float whole = std::floor(left + kTouch);
                    v[0].u = v[1].u = v[0].u + (v[2].u - v[0].u) * (whole - left) / (right - left);
                    v[0].x = v[1].x = whole;
                }
                if (q[0] == box[1] && bottom > top)
                {
                    const float whole = std::floor(top + kTouch);
                    v[0].v = v[2].v = v[0].v + (v[1].v - v[0].v) * (whole - top) / (bottom - top);
                    v[0].y = v[2].y = whole;
                }
            }
            if (slopes && luce)
            {
                for (Vertex& p : v)
                {
                    p.y += slope.lean * (p.x - cx - slope.middle / z);
                }
            }
            // The batcher's own test: some of the quad on the screen.
            float minX = v[0].x, maxX = v[0].x, minY = v[0].y, maxY = v[0].y;
            for (const Vertex& p : v)
            {
                minX = p.x < minX ? p.x : minX;
                maxX = p.x > maxX ? p.x : maxX;
                minY = p.y < minY ? p.y : minY;
                maxY = p.y > maxY ? p.y : maxY;
            }
            if (x0 < maxX && minX < x1 && y0 < maxY && minY < y1)
            {
                // Drawn for the light, a piece samples only its own texels and has no use for the strips. Nor has one the hero is seen through: twice
                // over the same pixels they showed there as a grid.
                const bool strips = z != 1.0f && !luce && (v[0].color & v[1].color & v[2].color & v[3].color) >> 24 == 0xFF;
                // Most of a big drawing's parts and windows are in its other quads: looked at one by one for every quad, a cloister's took a
                // millisecond of every frame (29/12/2026). A pixel more on every side, within() has the last word.
                const float own[4] = {q[-1] - box[0] - 1.0f, q[0] - box[1] - 1.0f, q[-3] - box[0] + 1.0f, q[-2] - box[1] + 1.0f};
                const bool even = v[0].color == v[1].color && v[1].color == v[2].color && v[2].color == v[3].color;
                // What of it lies between these corners, in the game's pixels from its own corner; false: nothing.
                const auto within = [&](float left, float top, float right, float bottom, Vertex (&out)[4])
                {
                    const float x[2] = {std::max(v[0].x, (box[0] + left) / z + cx), std::min(v[2].x, (box[0] + right) / z + cx)};
                    const float y[2] = {std::max(v[0].y, (box[1] + top) / z + cy), std::min(v[1].y, (box[1] + bottom) / z + cy)};
                    if (!(x[1] > x[0]) || !(y[1] > y[0]))
                    {
                        return false;
                    }
                    const float du = (v[2].u - v[0].u) / (v[2].x - v[0].x), dv = (v[1].v - v[0].v) / (v[1].y - v[0].y);
                    for (int c = 0; c < 4; ++c)
                    {
                        out[c] = v[c];
                        out[c].x = x[c >> 1];
                        out[c].y = y[c & 1];
                        out[c].u = v[0].u + (out[c].x - v[0].x) * du;
                        out[c].v = v[0].v + (out[c].y - v[0].y) * dv;
                        out[c].z = depth ? g.spriteDepth(view, out[c].y, height) : out[c].z;
                        out[c].color = even ? out[c].color : alphaAt(v, out[c].x, out[c].y) | (out[c].color & 0xFFFFFF);
                    }
                    return true;
                };
                Vertex some[4];
                for (size_t one = 0; one < cut.count; ++one)
                {
                    const Opened::Part& p = cut.parts[one];       // at the drawing's own edges the piece's
                    if (p.y0 >= own[3])
                    {
                        break;          // the table has them from the top down
                    }
                    if (p.y1 <= own[1] || p.x1 <= own[0] || p.x0 >= own[2])
                    {
                        continue;
                    }
                    if (within(p.x0 ? p.x0 : -1e6f, p.y0 ? p.y0 : -1e6f, p.x1 < cut.width ? p.x1 : 1e6f, p.y1 < cut.height ? p.y1 : 1e6f, some))
                    {
                        if (p.from)
                        {
                            some[0].specular = some[1].specular = some[2].specular = some[3].specular = marks[p.from];
                            g_batch.add(proxy, some);
                        }
                        else
                        {
                            add(some, 0);
                        }
                    }
                }
                if (!cut.count)
                {
                    add(v, strips ? 2 : static_cast<uint32_t>(glazed));
                }
                for (size_t pane = 0; pane < glazed; ++pane)
                {
                    // The same pixels once more, and at the corners how dark this window is (ff.hlsl, psLuce).
                    const Panes::Pane& p = panes[pane];
                    const float dark = std::round(p.dark * 255.0f);
                    // Seen from afar the lit glass spreads by a texel of the smaller picture: a thin orange line stayed around a dark one (27/12/2026).
                    const float spread = z > 1.0f ? 1.5f * z : 0.0f;
                    if (!(p.x1 > p.x0) || dark < 1.0f || p.x1 + spread <= own[0] || p.x0 - spread >= own[2] || p.y1 + spread <= own[1] || p.y0 - spread >= own[3])
                    {
                        continue;
                    }
                    if (!cut.count && within(p.x0 - spread, p.y0 - spread, p.x1 + spread, p.y1 + spread, some))
                    {
                        some[0].rhw = some[1].rhw = some[2].rhw = some[3].rhw = 2.0f + dark;
                        add(some, 0);
                    }
                    // Of an open house, part by part: a window of its front is what it was then.
                    for (size_t one = 0; one < cut.count; ++one)
                    {
                        const Opened::Part& bit = cut.parts[one];
                        const float left0 = p.x0 - spread, top0 = p.y0 - spread, right0 = p.x1 + spread, bottom0 = p.y1 + spread;
                        if (bit.x0 >= right0 || bit.y0 >= bottom0 || bit.x1 <= left0 || bit.y1 <= top0 ||
                            !within(std::max<float>(bit.x0, left0), std::max<float>(bit.y0, top0), std::min<float>(bit.x1, right0), std::min<float>(bit.y1, bottom0), some))
                        {
                            continue;
                        }
                        some[0].rhw = some[1].rhw = some[2].rhw = some[3].rhw = 2.0f + dark;
                        if (bit.from)
                        {
                            some[0].specular = some[1].specular = some[2].specular = some[3].specular = marks[bit.from];
                            g_batch.add(proxy, some);
                        }
                        else
                        {
                            add(some, 0);
                        }
                    }
                }
                if (strips)
                {
                    // Zoomed, a piece keeps the fraction of its position while the ground and the pieces around are a
                    // unit off at most: a gap at its left and top edges, where the pixels show what lies behind (snow
                    // under a cliff, a roof's light rows). Strips a unit wide in front of those edges close it, each
                    // the edge's own texel column or row drawn out; the piece itself is left as it is (stretching it
                    // moves its texels: new lines). Added after the piece, the batcher maps them through its atlas
                    // cell (coordinates inside the quad before) instead of placing a piece of their own.
                    const float pad = 1.0f / z;
                    constexpr float kSpan = 1.0f / 1024.0f;     // the edge texels, not a blend with the next
                    Vertex l[4] = {v[0], v[1], v[0], v[1]};     // 0 1 out at left - pad (0 at the corner), 2 3 on the edge
                    l[0].x = l[1].x = left - pad;
                    l[0].y = l[2].y = top - pad;
                    l[2].u = l[3].u = v[0].u + (v[2].u - v[0].u) * kSpan;
                    g_batch.add(proxy, l);
                    Vertex t[4] = {v[0], v[0], v[2], v[2]};     // 0 2 out at top - pad, 1 3 on the edge
                    t[0].y = t[2].y = top - pad;
                    t[1].v = t[3].v = v[0].v + (v[1].v - v[0].v) * kSpan;
                    g_batch.add(proxy, t);
                }
                ++*reinterpret_cast<uint32_t*>(view + 0x97094);
            }
        }
        g_batch.draw(proxy);
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            LOG("World statics: first static object drawn by SacredBild ({} quads); about the hero they open {} pixels wide, down to {} of {} at first, {} later", count,
                *g.fadeRadius, *g.fadeMin, *g.full, *g.fadeMax);
        }
        g.renderFlag(flags, 0x100, 0);
        g.renderFlag(flags, 1, 0);
        g.renderFlag(flags, 0x4000, 0);
        // The circles' fades go up with how many corners they faded.
        Circle* c = circles(view);
        const uint32_t n = static_cast<uint32_t>(circleCount(view));
        for (uint32_t i = 0; i < n; ++i, ++c)
        {
            if (c->hits)
            {
                c->fade = static_cast<float>(static_cast<double>(c->hits) / static_cast<int32_t>(count << 2) + c->fade);
                if (c->fade > *g.fadeMax)
                {
                    c->fade = 0.8f;
                }
            }
        }
        return true;
    }

    bool __cdecl drawEntry(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame)
    {
        Crowd::before(view, entry);
        return draw(view, entry, device, flags, frame, kObjects2);
    }

    bool drawMiniature(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame, const Locals& at);

    bool __cdecl drawEntry1(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame)
    {
        return draw(view, entry, device, flags, frame, kObjects1);
    }

    bool __cdecl drawMiniatureEntry1(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame)
    {
        return drawMiniature(view, entry, device, flags, frame, kObjects1);
    }

    uintptr_t g_continue1 = 0, g_resume1 = 0, g_resume1Mini = 0;

    // The first object pass: esi the view, ebp the entry, edi the device, ebx the render flags.
    __declspec(naked) void stub1()
    {
        __asm
        {
            pushad
            lea eax, [esp + 32]
            push eax
            push ebx
            push edi
            push ebp
            push esi
            call drawEntry1
            add esp, 20
            test al, al
            popad
            jne done
            mov eax, dword ptr [ebp + 4]
            mov ecx, dword ptr [esi + 4]
            push eax
            jmp dword ptr [g_resume1]
        done:
            jmp dword ptr [g_continue1]
        }
    }

    __declspec(naked) void stub1Mini()
    {
        __asm
        {
            pushad
            lea eax, [esp + 32]
            push eax
            push ebx
            push edi
            push ebp
            push esi
            call drawMiniatureEntry1
            add esp, 20
            test al, al
            popad
            jne done
            mov ecx, dword ptr [ebp + 4]
            push ecx
            mov ecx, dword ptr [esi + 4]
            jmp dword ptr [g_resume1Mini]
        done:
            jmp dword ptr [g_continue1]
        }
    }

    // The first object pass's static objects and miniatures: the same code as objects2's (instruction for instruction,
    // other registers and frame slots), at Addr::objects1StaticSprite and +0x805.
    bool resolvePass1(uintptr_t s)
    {
        if (!Patch::verify(s, {0x8B, 0x45, 0x04, 0x8B, 0x4E, 0x04, 0x50, 0xE8}) || !Patch::verify(s + 0x015, {0x0F, 0x84}) ||
            !Patch::verify(s + 0x805, {0x8B, 0x4D, 0x04, 0x51, 0x8B, 0x4E, 0x04, 0xE8}) ||
            callAddr(s + 0x007) != reinterpret_cast<uintptr_t>(g.staticObject) ||
            callAddr(s + 0x80C) != reinterpret_cast<uintptr_t>(g.staticObject))
        {
            LOG("World statics: the first object pass's code is not the expected one; the game draws its static objects");
            return false;
        }
        g_continue1 = s + 0x015 + 6 + *reinterpret_cast<const int32_t*>(s + 0x017);
        g_resume1 = s + 0x007;
        g_resume1Mini = s + 0x80C;
        return true;
    }

    // At the site: esi the view, ebx the entry, edi the render flags, [ebp + 8] the device; the function's frame at esp.
    __declspec(naked) void stub()
    {
        __asm
        {
            pushad
            lea eax, [esp + 32]
            push eax
            push edi
            push dword ptr [ebp + 8]
            push ebx
            push esi
            call drawEntry
            add esp, 20
            test al, al
            popad
            jne done
            mov ecx, dword ptr [ebx + 4]
            push ecx
            mov ecx, dword ptr [esi + 4]
            jmp dword ptr [g_resumeCall]
        done:
            jmp dword ptr [g_continue]
        }
    }

    // A flame between two cells of its sheet: `pace`, as the game counts, four thousandths of a millisecond a thousandth of the round.
    uint32_t flicker(uint32_t sheet, uint32_t pace, uint32_t cells, int32_t columns, int32_t wide, int32_t high)
    {
        struct Round
        {
            uint32_t sheet = 0, pace = 0, frame = 0, number = 0;
        };
        static Round s_rounds[8];
        static uint32_t s_oldest = 0;
        Round* round = std::find_if(std::begin(s_rounds), std::end(s_rounds), [&](const Round& r) { return r.sheet == sheet && r.pace == pace; });
        if (round == std::end(s_rounds))
        {
            round = &s_rounds[s_oldest++ % std::size(s_rounds)];
            *round = {sheet, pace};
        }
        if (!pace || (round->frame == Moves::frame() && round->number))
        {
            return pace ? round->number : 0;
        }
        float rest = 0.0f;
        const uint32_t ms = static_cast<uint32_t>(clock(g.timer(), rest)), whole = pace * 1000;
        const double at = (static_cast<double>((static_cast<uint64_t>(ms) << 2) % whole) + rest * 4.0) * cells / whole;
        const uint32_t now = static_cast<uint32_t>(at) % cells;
        IDirectDrawSurface7* surface = lookup(sheet);
        const auto cell = [&](uint32_t n) {
            return Moves::Piece{surface, 0, 0, static_cast<int16_t>(wide), static_cast<int16_t>(high), static_cast<uint8_t>(static_cast<int32_t>(n) % columns * wide),
                static_cast<uint8_t>(static_cast<int32_t>(n) / columns * high)};
        };
        const Moves::Piece one = cell(now), two = cell((now + 1) % cells);
        round->frame = Moves::frame();
        round->number = Moves::ready(&one, 1) ? Moves::add(&one, 1, &two, 1, static_cast<float>(at - std::floor(at))) : 0;
        return round->number;
    }

    // A miniature (kind 2): one quad from a static record's own texture (its descriptor's +4), either a square cut out
    // of it (+0x2E, +0x2F the corner, +0x30 the size) or a cell of a grid of +0x2E x +0x2F cells animated over time
    // (record flag 0x40; +0x30 the rotation in steps, +0x31 / +0x32 the speed), lit per corner, and a glow over it
    // where the view lights statics and the descriptor has a light of its own.
    bool drawMiniature(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame, const Locals& at)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!proxy || device != proxy)
        {
            return false;
        }
        const uint8_t* record = static_cast<const uint8_t*>(g.staticObject(*reinterpret_cast<void**>(view + 4), entry->id));
        const uint8_t* desc = g.sprite(*g.sprites, *reinterpret_cast<const int32_t*>(record + 4));
        const uint32_t descFlags = *reinterpret_cast<const uint32_t*>(desc);
        const float z = zoom(view);
        const float halfW = **g.halfW, halfH = **g.halfH, w = **g.width, h = **g.height, zero = *g.zero;
        const float a = static_cast<float>(record[0x2E]), b = static_cast<float>(record[0x2F]);
        const uint8_t step = record[0x30];
        const float c = static_cast<float>(step);
        const float cx = (entry->x - halfW) / z + halfW;
        const float cy = (entry->y - halfH) / z + halfH;
        const float texel = *g.texel;
        void* light = *reinterpret_cast<void* const*>(frame + at.light);
        const int32_t recordX = *reinterpret_cast<const int32_t*>(record + 0xE);
        const int32_t recordY = *reinterpret_cast<const int32_t*>(record + 0x12);
        float corner[4][2] = {};
        float u0, v0, u1, v1, r;
        uint32_t moving = 0;        // Moves::add's
        const bool luce = WorldLight::active();
        const auto recordMiniature = [&](int32_t x, int32_t y, float width, float height) {
            const float radius = *reinterpret_cast<const uint16_t*>(desc + 0x32);
            if (luce)
            {
                // The flames of the game's sheets burn in the lower half of their cell.
                WorldLight::lamp(entry->id, width * 0.5f / z + cx, height * 0.72f / z + cy, radius,
                    WorldLight::rowOf(view, entry) - (roomOnly(storeys(record)) ? above() / z : 0.0f), height / z,
                    roomOnly(storeys(record)) ? Opened::staysIn(recordX, recordY) : 0);
                WorldLight::beforeRecord();
            }
            g.recordLight(light, x, y, *reinterpret_cast<const uint16_t*>(desc + 0x32));
            if (luce)
            {
                WorldLight::afterRecord(entry->x + static_cast<float>(x - recordX), entry->y + static_cast<float>(y - recordY));
            }
        };
        if (record[8] & 0x40)
        {
            const float cellW = *g.cellSpan / a, cellH = *g.cellSpan / b;
            corner[1][0] = cellW;
            corner[2][1] = cellH;
            corner[3][0] = cellW;
            corner[3][1] = cellH;
            if (step)
            {
                const double angle = static_cast<double>(c) * *g.angleStep;
                const float sn = static_cast<float>(std::sin(angle));
                const double cs = std::cos(angle);
                for (float(&p)[2] : corner)
                {
                    const double x = p[0], y = p[1];
                    p[0] = static_cast<float>(x * cs + y * sn);
                    p[1] = static_cast<float>(y * cs - x * sn);
                }
            }
            const uint8_t* t = g.timer();
            const int64_t counter = *reinterpret_cast<const int64_t*>(t + 0x10);
            const int64_t frequency = *reinterpret_cast<const int64_t*>(t + 0x20);
            const uint32_t ms = static_cast<uint32_t>(counter * 1000 / frequency);
            const int32_t columns = record[0x2E];
            const uint32_t q = (ms << 2) / (static_cast<uint32_t>(record[0x31]) * static_cast<uint32_t>(columns));
            const int32_t cell = static_cast<int32_t>((q % 1000) * record[0x32]) / 1000;
            u0 = static_cast<float>(cell % columns) * cellW * texel;
            v0 = static_cast<float>(cell / columns) * cellH * texel;
            u1 = cellW * texel + u0;
            v1 = cellH * texel + v0;
            r = cellW / z;
            const uint32_t cells = record[0x32];
            const int32_t wide = static_cast<int32_t>(cellW), high = static_cast<int32_t>(cellH);
            if (luce && Config::render.smoothPictures && cells > 1 && static_cast<float>(wide) == cellW && static_cast<float>(high) == cellH)
            {
                moving = flicker(*reinterpret_cast<const uint32_t*>(desc + 4), static_cast<uint32_t>(record[0x31]) * static_cast<uint32_t>(columns), cells, columns, wide, high);
            }
            if (descFlags & 0x20000)
            {
                const int32_t y = ftol(static_cast<float>(recordY) + cellH * *g.halfFactor);
                const int32_t x = ftol(static_cast<float>(recordX) + cellW * *g.halfFactor);
                recordMiniature(x, y, cellW, cellH);
            }
        }
        else
        {
            corner[1][0] = c;
            corner[2][1] = c;
            corner[3][0] = c;
            corner[3][1] = c;
            u0 = a * texel;
            v0 = b * texel;
            u1 = (c + a) * texel;
            v1 = (c + b) * texel;
            r = c / z;
            if (descFlags & 0x20000)
            {
                const float half = c * *g.halfFactor;
                const int32_t y = ftol(static_cast<float>(recordY) + half);
                const int32_t x = ftol(static_cast<float>(recordX) + half);
                recordMiniature(x, y, c, c);
            }
        }
        // Those with a light of their own and the flames without one (MiniObjTex37 to 39) shine under Ancaria's light. What else is animated are
        // small falls of water, painted with the rocks around them, and the faces of two old trees (27, 28): of those only the red eyes shine.
        const uint32_t type = *reinterpret_cast<const uint32_t*>(record + 4);
        const bool changes = (record[8] & 0x40) != 0, face = changes && (type == 1028 || type == 1029);
        const bool flame = (descFlags & 0x20000) || (changes && type >= 1064 && type <= 1066) || face;
        const uint32_t mark = luce ? WorldLight::mark(flame ? WorldLight::Kind::Lava : WorldLight::Kind::Flat, face ? 12000.0f : 0.0f) : 0u;
        Vertex v[4] = {};
        for (int i = 0; i < 4; ++i)
        {
            v[i].x = corner[i][0] / z + cx;
            v[i].y = corner[i][1] / z + cy;
            v[i].rhw = 1.0f;
            v[i].specular = mark;
        }
        const WorldLight::Edges& edges = WorldLight::edges();
        if (!(v[0].x - r < w + edges.right) || v[1].x + r < zero - edges.left || !(v[0].y - r < h + edges.bottom) || v[2].y + r < zero - edges.top)
        {
            return true;
        }
        v[0].u = u0; v[0].v = v0;
        v[1].u = u1; v[1].v = v0;
        v[2].u = u0; v[2].v = v1;
        v[3].u = u1; v[3].v = v1;
        const bool lit = frame[at.lit] != 0;
        const uint32_t whole = !luce || flame ? 0xFFFFFFFF : WorldLight::piece(0.0f, 0.0f, 1.0f, 1.0f);
        for (int i = 0; i < 4; ++i)
        {
            if (luce)
            {
                v[i].color = whole;
            }
            else if (!(descFlags & 0x20000) && lit)
            {
                const int32_t y = ftol(static_cast<float>(ftol(corner[i][1])) + entry->y);
                const int32_t x = ftol(static_cast<float>(ftol(corner[i][0])) + entry->x);
                v[i].color = g.lightAt(light, x, y, 0) | 0xFF000000;
            }
            else
            {
                v[i].color = 0xFFFFFFFF;
            }
        }
        g.renderFlag(flags, 8, 0);
        g.renderFlag(flags, 0x10, 0);
        g.renderFlag(flags, 0x100, 0);
        g.renderFlag(flags, 1, 0);
        g.renderFlag(flags, 0x800, z > *g.linearZoom ? 1 : 0);
        g_batch.texture = *reinterpret_cast<const uint32_t*>(desc + 4);
        if (moving)
        {
            for (int i = 0; i < 4; ++i)
            {
                v[i].u = i & 1 ? *g.cellSpan / a : 0.0f;
                v[i].v = i & 2 ? *g.cellSpan / b : 0.0f;
            }
            drawBetween(proxy, moving, g_batch.texture, v);
        }
        else
        {
            g_batch.add(proxy, v);
            g_batch.draw(proxy);
        }
        ++*reinterpret_cast<uint32_t*>(view + 0x9708C);
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            LOG("World statics: first miniature drawn by SacredBild ({})", record[8] & 0x40 ? "animated" : "square");
        }
        if (!lit || luce || !(descFlags & 0x20000))
        {
            return true;
        }
        v[0].x -= r; v[0].y -= r;
        v[1].x += r; v[1].y -= r;
        v[2].x -= r; v[2].y += r;
        v[3].x += r; v[3].y += r;
        v[0].u = 0.0f; v[0].v = 0.0f;
        v[1].u = 0.0f; v[1].v = 1.0f;
        v[2].u = 1.0f; v[2].v = 0.0f;
        v[3].u = 1.0f; v[3].v = 1.0f;
        const uint8_t* l = static_cast<const uint8_t*>(light);
        uint32_t glow = 0xFFFFFFFF;
        if (l[0x9E0C])
        {
            glow = 0x40FFDA2B;
        }
        else if (g.lightFlags(light) & 0x20)
        {
            glow = *reinterpret_cast<const uint32_t*>(l + 0x12E54) << 23 | 0xFFEC95;
        }
        for (Vertex& p : v)
        {
            p.color = glow;
        }
        g.renderFlag(flags, 0x800, 1);
        g_batch.texture = g.textureHandle(g.texturePak(), g.glowName);
        g_batch.add(proxy, v);
        g_batch.draw(proxy);
        return true;
    }

    bool __cdecl drawMiniatureEntry(uint8_t* view, const Entry* entry, IDirect3DDevice7* device, void* flags, const uint8_t* frame)
    {
        Crowd::before(view, entry);
        return drawMiniature(view, entry, device, flags, frame, kObjects2);
    }

    __declspec(naked) void stub2()
    {
        __asm
        {
            pushad
            lea eax, [esp + 32]
            push eax
            push edi
            push dword ptr [ebp + 8]
            push ebx
            push esi
            call drawMiniatureEntry
            add esp, 20
            test al, al
            popad
            jne done
            mov ecx, dword ptr [ebx + 4]
            push ecx
            mov ecx, dword ptr [esi + 4]
            jmp dword ptr [g_resumeCall2]
        done:
            jmp dword ptr [g_continue]
        }
    }

    // A blob shadow under a static object (the game's footprint function, ENG 0x631EB0, also called by the first object
    // pass): one quad of the view's shadow texture (+0x97070; 16 x 16 cells, the cell's corner at view +0x30 + 8 * the
    // descriptor's +0x5B) at twice the descriptor's offset (+0x5D, +0x5F), +0x64 wide, slanted where +0x63 says so, in
    // the light's shadow color. The quad is the view's own vertex template (+0x96FF0), filled in as the game does.
    void __fastcall footprint(uint8_t* view, void*, IDirect3DDevice7* device, uint8_t* desc, uint32_t xBits, uint32_t yBits)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!proxy || device != proxy)
        {
            g_origFootprint(view, device, desc, xBits, yBits);
            return;
        }
        float x, y;
        std::memcpy(&x, &xBits, 4);
        std::memcpy(&y, &yBits, 4);
        const float z = zoom(view);
        const float halfW = **g.shadowHalfW, halfH = **g.shadowHalfH;
        const float cx = (x - halfW) / z + halfW;
        const float cy = (y - halfH) / z + halfH;
        const float ox = static_cast<float>(*reinterpret_cast<const int16_t*>(desc + 0x5D)) * 2.0f;
        const float oy = static_cast<float>(*reinterpret_cast<const int16_t*>(desc + 0x5F)) * 2.0f;
        const float size = static_cast<float>(*reinterpret_cast<const uint16_t*>(desc + 0x64));
        const uint16_t cellIndex = *reinterpret_cast<const uint16_t*>(desc + 0x5B);
        if (WorldLight::active())
        {
            // The light casts the shadows. But a tree is flat, and so is the shadow it would have: the sheet's first cells are the outlines
            // of trees (the 47th is a gate), and the light lays them where the sun throws them.
            if (desc[0x63] && cellIndex < 50 && cellIndex != 46)
            {
                WorldLight::casts(lookup(*reinterpret_cast<const uint32_t*>(view + 0x97070)), ox / z + cx, oy / z + cy, size / z, cellIndex,
                    *reinterpret_cast<const uint32_t*>(desc + 0x10), g_there);
            }
            return;
        }
        void* flags = g.renderFlags();
        Vertex* v = reinterpret_cast<Vertex*>(view + 0x96FF0);
        const uint32_t color = g.shadowColor(g.lightObject());
        for (int i = 0; i < 4; ++i)
        {
            v[i].color = color;
        }
        if (desc[0x63])
        {
            v[0].x = ox / z + cx;
            v[1].x = (size + size + ox) / z + cx;
            v[2].x = (ox - size) / z + cx;
            v[3].x = (size + ox) / z + cx;
        }
        else
        {
            v[0].x = v[2].x = (ox - size) / z + cx;
            v[1].x = v[3].x = (size + ox) / z + cx;
        }
        v[0].y = v[1].y = (oy - size) / z + cy;
        v[2].y = v[3].y = oy / z + cy;
        const float* cell = reinterpret_cast<const float*>(view + 0x30 + cellIndex * 8);
        const float step = *g.shadowCell;
        v[0].u = cell[0];        v[0].v = cell[1];
        v[1].u = cell[0] + step; v[1].v = cell[1];
        v[2].u = cell[0];        v[2].v = cell[1] + step;
        v[3].u = cell[0] + step; v[3].v = cell[1] + step;
        g.renderFlag(flags, 0x100, 0);
        g.renderFlag(flags, 1, 0);
        g.renderFlag(flags, 8, 0);
        g.renderFlag(flags, 0x10, 0);
        g.renderFlag(flags, 0x800, 1);
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            LOG("World statics: first blob shadow drawn by SacredBild");
        }
        g_batch.texture = *reinterpret_cast<const uint32_t*>(view + 0x97070);
        g_batch.add(proxy, v);
        g_batch.draw(proxy);
    }

    bool resolveFootprint(uintptr_t f)
    {
        struct Check
        {
            uint32_t offset;
            std::initializer_list<uint8_t> bytes;
        };
        const Check checks[] = {
            {0x000, {0x83, 0xEC, 0x08, 0x53, 0x55, 0x56, 0x57, 0x8B, 0xF1, 0xE8}}, {0x012, {0xD8, 0x25}},
            {0x04A, {0xD8, 0x25}}, {0x084, {0xE8}}, {0x08B, {0xE8}}, {0x090, {0x89, 0x86, 0x60, 0x70, 0x09, 0x00}},
            {0x1B0, {0xD8, 0x05}}, {0x202, {0xE8}}, {0x236, {0x8B, 0x96, 0x70, 0x70, 0x09, 0x00}},
            {0x274, {0xFF, 0x52, 0x64}}, {0x27E, {0xC2, 0x10, 0x00}},
        };
        for (const Check& c : checks)
        {
            if (!Patch::verify(f + c.offset, c.bytes))
            {
                LOG("World statics: the footprint function's code at +{:#x} is not the expected one; the game draws blob shadows", c.offset);
                return false;
            }
        }
        if (callAddr(f + 0x202) != reinterpret_cast<uintptr_t>(g.renderFlag))
        {
            return false;
        }
        g.renderFlags = callTarget<decltype(g.renderFlags)>(f + 0x009);
        g.shadowHalfW = reinterpret_cast<const float* const*>(f + 0x014);
        g.shadowHalfH = reinterpret_cast<const float* const*>(f + 0x04C);
        g.lightObject = callTarget<decltype(g.lightObject)>(f + 0x084);
        g.shadowColor = callTarget<decltype(g.shadowColor)>(f + 0x08B);
        g.shadowCell = operand<const float*>(f + 0x1B2);
        return true;
    }

    // ---- The water pass (cWorldView::drawWaterTiles, ENG 0x62DD00) ----
    // The view's liquid cells (+0x3FF2C, 0x98 bytes each, count +0x80E3C): the tile (+0), the cell's screen position
    // (+0x04, +0x08 floats), its tile position (+0x0C, +0x10 ints), the region index (+0x14 short), and four
    // pretransformed corners (+0x18, 32 bytes each) for the reflection quad. Each cell is
    // water (tile type 0x90) or lava (0xA0); its region picks the liquid's material in the light object (+0x91E8 + 0xD8
    // * material: frame textures, animation rate +0xC8, alpha factor +0xD0, reflection on +0xCC).
    // With the detail setting (byte at 0x182EE78) 2 or more: a reflection quad per cell from its corners, shifted by 0.2 /
    // zoom, gray by the tile corners' depth bytes (+0x10..+0x13) and the light's shadow alpha, additive, with the
    // texture the liquid batcher had last; the cells' average position goes to the water sound. Then the surface: a quad
    // per cell from the view's corner offsets (+0xA90, one set per position modulo 4), the animated frame, per-corner
    // light where the view lights statics, alpha by the depth bytes times the material's factor.
    struct Water
    {
        void* (__cdecl* renderFlags)();
        void* (__cdecl* lightObject)();
        uint32_t (__thiscall* shadowColor)(void* light);
        uint8_t* (__cdecl* timer)();
        void (__cdecl* soundManager)();
        void (__cdecl* mapToWorld)(float* out, const float* in);
        void* soundUpdate;
        const float* reflectShift;
        const uint8_t* detail;
        const float* frameRate;
        const float* const* halfW;
        const float* const* halfH;
        const int32_t* centerX;
        const int32_t* centerY;
        uint32_t batcherOffset;
    } w;

    decltype(Addr::cWorldView_drawWaterTiles)::Ptr g_origWater = nullptr;

    // sound(count, x, y) as the game makes it: the sound manager is fetched with the arguments already pushed, and its
    // update (thiscall) takes them.
    __declspec(naked) void __cdecl waterSound(uint32_t, int32_t, int32_t)
    {
        __asm
        {
            push dword ptr [esp + 12]
            push dword ptr [esp + 12]
            push dword ptr [esp + 12]
            call dword ptr [w.soundManager]
            mov ecx, eax
            call dword ptr [w.soundUpdate]
            ret
        }
    }

    bool onScreen(const Vertex* v)
    {
        const float wd = **g.width, ht = **g.height, zero = *g.zero;
        float minX = v[0].x, maxX = v[0].x, minY = v[0].y, maxY = v[0].y;
        for (int k = 0; k < 4; ++k)
        {
            const Vertex& p = v[k];
            minX = p.x < minX ? p.x : minX;
            maxX = p.x > maxX ? p.x : maxX;
            minY = p.y < minY ? p.y : minY;
            maxY = p.y > maxY ? p.y : maxY;
        }
        const WorldLight::Edges& e = WorldLight::edges();
        return zero - e.left < maxX && minX < wd + e.right && zero - e.top < maxY && minY < ht + e.bottom;
    }

    // The liquid's material for a cell, or null (not a liquid tile).
    const uint8_t* material(uint8_t* view, const uint8_t* cell, const uint8_t* light)
    {
        const uint8_t* tile = *reinterpret_cast<uint8_t* const*>(cell);
        const int16_t regionIndex = *reinterpret_cast<const int16_t*>(cell + 0x14);
        const uint8_t* region = *reinterpret_cast<uint8_t* const*>(view + 0x970B0 + regionIndex * 4);
        const uint8_t type = tile[0x1F] & 0xF0;
        uint8_t index;
        if (type == 0x90)
        {
            index = (*reinterpret_cast<uint8_t* const*>(region + 0x17C))[0xF7];
        }
        else if (type == 0xA0)
        {
            index = (*reinterpret_cast<uint8_t* const*>(region + 0x17C))[0xF8];
        }
        else
        {
            return nullptr;
        }
        return light + index * 0xD8 + 0x91E8;
    }

    // The texture a liquid shows now, of its style's frames (+0, their number at +0xC8). Every frame is a texture of its own and,
    // streamed ([Render] TextureStreaming), transparent until its pixels are there: the next ones are asked for ahead of time,
    // and the one shown last stays on until this one is ready.
    uint32_t liquidFrame(const uint8_t* m, int32_t style, int32_t index)
    {
        struct Shown
        {
            int32_t wanted = -1;
            uint32_t handle = 0;
            bool there = false;
        };
        static Shown s_shown[16];
        constexpr int32_t kAhead = 10;      // of 50 in 2 seconds
        const auto* frames = reinterpret_cast<const uint32_t*>(m);
        const int32_t count = *reinterpret_cast<const int32_t*>(m + 0xC8);
        if (style < 0 || style >= static_cast<int32_t>(std::size(s_shown)) || !frames[index])
        {
            return frames[index];
        }
        Shown& s = s_shown[style];
        if (s.wanted != index)
        {
            s.wanted = index;
            s.there = false;
            for (int32_t i = 1; i <= kAhead && i < count; ++i)
            {
                lookup(frames[(index + i) % count]);
            }
        }
        if (!s.there)
        {
            const DDrawRhi::Surface* surface = DDrawRhi::Surface::from(lookup(frames[index]));
            s.there = !surface || !surface->pending();
            if (s.there || !s.handle)
            {
                s.handle = frames[index];
            }
        }
        return s.handle;
    }

    // Lava and sulphur shine by themselves: the game marks their materials (+0xD4). A cell of either nature can hold one, by its
    // sector's styles. The order of the fourteen materials is the exe's: 4..8 and 12 are the lavas and the sulphur.
    bool liquidShines(const uint8_t* m, int32_t style)
    {
        constexpr uint32_t kShining = 1u << 4 | 1u << 5 | 1u << 6 | 1u << 7 | 1u << 8 | 1u << 12;
        return m[0xD4] || (style >= 0 && style < 32 && (kShining >> style & 1));
    }

    uint32_t clampByte(int32_t v)
    {
        return v < 0 ? 0u : v > 0xFF ? 0xFFu : static_cast<uint32_t>(v);
    }

    void __fastcall water(uint8_t* view, void*, IDirect3DDevice7* device)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (!proxy || device != proxy)
        {
            g_origWater(reinterpret_cast<cWorldView*>(view), nullptr, device);
            return;
        }
        const bool luce = WorldLight::active();
        void* flags = w.renderFlags();
        uint8_t* light = static_cast<uint8_t*>(w.lightObject());
        const bool lit = (light[0x10] & 0x20) || light[0x9E0C];
        const float z = zoom(view);
        const float shift = *w.reflectShift / z;
        const int32_t count = *reinterpret_cast<const int32_t*>(view + 0x80E3C);
        if (!count)
        {
            waterSound(static_cast<uint16_t>(count), *reinterpret_cast<const int32_t*>(view + 0x14),
                *reinterpret_cast<const int32_t*>(view + 0x18));
            return;
        }
        uint32_t* batcherTexture = reinterpret_cast<uint32_t*>(view + w.batcherOffset + 0x4FC0);
        uint8_t* cells = view + 0x3FF2C;
        if (*w.detail >= 2)
        {
            g.renderFlag(flags, 0x800, 1);
            g.renderFlag(flags, 8, 1);
            g.renderFlag(flags, 0x10, 1);
            g.renderFlag(flags, 4, 1);
            g.renderFlag(flags, 0x4000, 0);
            const uint32_t shade = w.shadowColor(w.lightObject()) >> 24;
            w.timer();
            uint32_t sumX = 0, sumY = 0;
            bool any = false;
            // Quads the liquid batcher holds come first, with its texture, as the reflection quads do.
            g.flush(view + w.batcherOffset, device);
            g_batch.texture = *batcherTexture;
            for (int32_t i = 0; i < count; ++i)
            {
                uint8_t* cell = cells + i * 0x98;
                const uint8_t* m = material(view, cell, light);
                if (!m || !m[0xCC])
                {
                    continue;
                }
                const float* c = reinterpret_cast<const float*>(cell + 0x18);
                const int32_t cx = *reinterpret_cast<const int32_t*>(cell + 0xC), cy = *reinterpret_cast<const int32_t*>(cell + 0x10);
                Vertex* t = reinterpret_cast<Vertex*>(view + 0x81640 + ((cx & 1) + (cy & 1) * 2) * 0x80);
                t[0].x = shift + c[0];
                t[0].y = c[1];
                t[1].x = c[8];
                t[1].y = shift + c[9];
                t[2].x = c[0x10];
                t[2].y = c[0x11] - shift;
                t[3].x = c[0x18] - shift;
                t[3].y = c[0x19];
                const uint8_t* tile = *reinterpret_cast<uint8_t* const*>(cell);
                const uint8_t depth[4] = {0x10, 0x11, 0x13, 0x12};
                for (int k = 0; k < 4; ++k)
                {
                    const uint32_t g8 = clampByte(-static_cast<int8_t>(tile[depth[k]]) * 8) * shade >> 8;
                    t[k].color = (g8 << 8 | g8) << 8 | g8;
                }
                const int16_t regionIndex = *reinterpret_cast<const int16_t*>(cell + 0x14);
                const uint8_t* region = *reinterpret_cast<uint8_t* const*>(view + 0x970B0 + regionIndex * 4);
                sumX += *reinterpret_cast<const uint32_t*>(region + 0x44) + *reinterpret_cast<const uint32_t*>(region + 0x34) + cx;
                sumY += *reinterpret_cast<const uint32_t*>(region + 0x48) + *reinterpret_cast<const uint32_t*>(region + 0x38) + cy;
                any = true;
                if (!luce && onScreen(t))   // Ancaria's water mirrors by itself
                {
                    g_batch.add(proxy, t);
                }
            }
            if (any)
            {
                const uint32_t ax = sumX / static_cast<uint32_t>(count), ay = sumY / static_cast<uint32_t>(count);
                const float in[3] = {static_cast<float>(ax), static_cast<float>(ay), 0.0f};
                float out[3] = {};
                w.mapToWorld(out, in);
                const int32_t y = ftol(out[1]);
                const int32_t x = ftol(out[0]);
                waterSound(static_cast<uint16_t>(count), x, y);
            }
            else
            {
                waterSound(0, 0, 0);
            }
            g_batch.draw(proxy);
        }
        g.renderFlag(flags, 0x800, 1);
        g.renderFlag(flags, 8, 0);
        g.renderFlag(flags, 0x10, 0);
        const float halfW = **w.halfW, halfH = **w.halfH;
        const int32_t centerX = *w.centerX, centerY = *w.centerY;
        // The game's cells lap over each other by a fifth of a pixel (48.2 and 24.2 instead of 48 and 24): where they do the water counts twice,
        // and along the cells' edges ran lines of brighter dots. With the light they meet exactly.
        const float* corners = reinterpret_cast<const float*>(view + 0xA90);
        const bool laps = luce && std::abs(corners[6] * 24.2f - corners[5] * 48.2f) < 0.01f * std::abs(corners[6]);
        const float narrower = laps ? 48.0f / 48.2f : 1.0f, lower = laps ? 24.0f / 24.2f : 1.0f;
        uint32_t texture = *batcherTexture;
        g_batch.texture = texture;
        uint32_t moving[16] = {}, between = 0;      // Moves::add's of this frame, and the one that is on
        bool asked[16] = {};
        for (int32_t i = 0; i < count; ++i)
        {
            uint8_t* cell = cells + i * 0x98;
            const uint8_t* m = material(view, cell, light);
            if (!m)
            {
                continue;
            }
            int32_t frameIndex = 0;
            float part = -1.0f;     // of the way to the picture after it
            if (*w.detail >= 1)
            {
                const int32_t rate = *reinterpret_cast<const int32_t*>(m + 0xC8);
                const uint8_t* t = w.timer();
                const int64_t counter = *reinterpret_cast<const int64_t*>(t + 0x10);
                const int64_t frequency = *reinterpret_cast<const int64_t*>(t + 0x20);
                const uint32_t ms = static_cast<uint32_t>(counter * 1000 / frequency);
                const int64_t phase = (ms >> 1) & 0x3FF;
                frameIndex = static_cast<int32_t>(static_cast<double>(phase * rate) * *w.frameRate);
                if (luce && Config::render.smoothPictures && rate > 1)
                {
                    float rest = 0.0f;
                    const uint32_t exact = static_cast<uint32_t>(clock(t, rest));
                    const double at = (static_cast<double>(exact & 0x7FF) + rest) * 0.5 * rate * *w.frameRate;
                    part = static_cast<float>(at - std::floor(at));
                    frameIndex = static_cast<int32_t>(at) % rate;
                }
            }
            const float cellX = *reinterpret_cast<const float*>(cell + 0x4);
            const float cellY = *reinterpret_cast<const float*>(cell + 0x8);
            const int32_t ix = *reinterpret_cast<const int32_t*>(cell + 0xC), iy = *reinterpret_cast<const int32_t*>(cell + 0x10);
            Vertex* t = reinterpret_cast<Vertex*>(view + 0x80E40 + ((ix & 3) + (iy & 3) * 4) * 0x80);
            const float* offsets = reinterpret_cast<const float*>(view + 0xA90);
            for (int k = 0; k < 4; ++k)
            {
                t[k].x = offsets[k * 2] * narrower + cellX;
                t[k].y = cellY + offsets[k * 2 + 1] * lower;
            }
            uint32_t colors[4] = {0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF};
            if (lit && !luce)
            {
                const int32_t bx = ftol((cellX - halfW) * z) + centerX;
                const int32_t by = ftol((cellY - halfH) * z) + centerY;
                const int32_t* lightOffsets = reinterpret_cast<const int32_t*>(view + 0xAB0);
                for (int k = 0; k < 4; ++k)
                {
                    colors[k] = g.lightAt(light, bx + lightOffsets[k * 2], lightOffsets[k * 2 + 1] + by, 0);
                }
            }
            const uint8_t* tile = *reinterpret_cast<uint8_t* const*>(cell);
            const int32_t factor = *reinterpret_cast<const int32_t*>(m + 0xD0);
            const uint8_t depth[4] = {0x10, 0x11, 0x13, 0x12};
            for (int k = 0; k < 4; ++k)
            {
                t[k].color = clampByte(static_cast<int8_t>(tile[depth[k]]) * factor) << 24 | colors[k];
            }
            const int32_t style = static_cast<int32_t>((m - light - 0x91E8) / 0xD8);
            const uint32_t handle = liquidFrame(m, style, frameIndex);
            if (handle != texture)
            {
                g_batch.draw(proxy);
                texture = handle;
                g_batch.texture = handle;
                *batcherTexture = handle;
            }
            const bool known = style >= 0 && style < static_cast<int32_t>(std::size(moving));
            if (known && part >= 0.0f && !asked[style])
            {
                // The picture after this one, once a frame for each liquid there is.
                const uint32_t* pictures = reinterpret_cast<const uint32_t*>(m);
                asked[style] = true;
                moving[style] = handle == pictures[frameIndex] ? Moves::add(lookup(pictures[(frameIndex + 1) % *reinterpret_cast<const int32_t*>(m + 0xC8)]), part) : 0;
            }
            if (const uint32_t wanted = known ? moving[style] : 0; wanted != between)
            {
                g_batch.draw(proxy);
                between = wanted;
                proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(Moves::kState), between);
            }
            if (onScreen(t))
            {
                Vertex v[4] = {t[0], t[1], t[2], t[3]};
                const bool lava = luce && liquidShines(m, style);
                const bool mud = factor <= -200;        // opaque from its first step of depth on, like the lavas
                float what = lava ? -3000.0f : 100.0f;
                if (luce && !lava && !mud)
                {
                    const uint8_t* region = *reinterpret_cast<uint8_t* const*>(view + 0x970B0 + *reinterpret_cast<const int16_t*>(cell + 0x14) * 4);
                    const int column = *reinterpret_cast<const int32_t*>(region + 0x44) + ix, row = *reinterpret_cast<const int32_t*>(region + 0x48) + iy;
                    what = 1000.0f + 100.0f * WorldLight::stillWater(column, row);
                    // Blue says how much of a shore it gets at each corner (ff.hlsl, bank): all of it, or none where it is but a film.
                    if (std::max({t[0].color >> 24, t[1].color >> 24, t[2].color >> 24, t[3].color >> 24}) < 77)
                    {
                        int much[3][3];
                        for (int k = 0; k < 9; ++k)
                        {
                            much[k / 3][k % 3] = WorldLight::film(column + k % 3 - 1, row + k / 3 - 1);
                        }
                        constexpr int kCorner[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
                        for (int k = 0; k < 4; ++k)
                        {
                            const int x = kCorner[k][0], y = kCorner[k][1];
                            const int sum = much[y][x] + much[y][x + 1] + much[y + 1][x] + much[y + 1][x + 1];
                            v[k].color = (v[k].color & 0xFFFFFF00) | static_cast<uint32_t>(255 * (16 - sum) / 16);
                        }
                    }
                    if (Shoal::asks(column, row))
                    {
                        Shoal::cell(column, row, std::min({t[0].color >> 24, t[1].color >> 24, t[2].color >> 24, t[3].color >> 24}));
                    }
                }
                for (Vertex& p : v)
                {
                    p.specular = luce ? WorldLight::mark(lava ? WorldLight::Kind::Lava : WorldLight::Kind::Water, what) : p.specular;
                }
                g_batch.add(proxy, v);
            }
            ++*reinterpret_cast<uint32_t*>(view + 0x97098);
        }
        g_batch.draw(proxy);
        if (between)
        {
            proxy->SetRenderState(static_cast<D3DRENDERSTATETYPE>(Moves::kState), 0);
        }
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            LOG("World statics: first water drawn by SacredBild ({} cells)", count);
        }
    }

    bool resolveWater(uintptr_t f)
    {
        struct Check
        {
            uint32_t offset;
            std::initializer_list<uint8_t> bytes;
        };
        const Check checks[] = {
            {0x008, {0xE8}}, {0x013, {0xE8}}, {0x038, {0xD9, 0x05}}, {0x056, {0xA0}}, {0x06F, {0xE8}}, {0x0AA, {0xE8}},
            {0x0B6, {0xE8}}, {0x2DB, {0x8D, 0x8F}}, {0x2E3, {0xE8}}, {0x34D, {0xE8}}, {0x371, {0xE8}}, {0x378, {0xE8}},
            {0x3A3, {0xE8}}, {0x496, {0xD8, 0x0D}}, {0x50C, {0xD8, 0x25}}, {0x520, {0xD8, 0x25}}, {0x528, {0x81, 0xC3}},
            {0x539, {0x05}}, {0x571, {0xE8}}, {0x68C, {0xE8}}, {0x6E3, {0xC2, 0x04, 0x00}},
            // The cell array and its count where this file reads them (ReBorn moved them).
            {0x044, {0x8B, 0x87, 0x3C, 0x0E, 0x08, 0x00}}, {0x0D7, {0x8D, 0xB7, 0x44, 0xFF, 0x03, 0x00}},
            {0x3E2, {0x8D, 0xAF, 0x3C, 0xFF, 0x03, 0x00}},
        };
        for (const Check& c : checks)
        {
            if (!Patch::verify(f + c.offset, c.bytes))
            {
                LOG("World statics: the water pass's code at +{:#x} is not the expected one; the game draws water", c.offset);
                return false;
            }
        }
        if (callAddr(f + 0x06F) != reinterpret_cast<uintptr_t>(g.renderFlag) ||
            callAddr(f + 0x571) != reinterpret_cast<uintptr_t>(g.lightAt) ||
            callAddr(f + 0x3A3) != reinterpret_cast<uintptr_t>(g.flush) ||
            callAddr(f + 0x0B6) != reinterpret_cast<uintptr_t>(g.timer))
        {
            LOG("World statics: the water pass calls other functions than expected; the game draws water");
            return false;
        }
        w.renderFlags = callTarget<decltype(w.renderFlags)>(f + 0x008);
        w.lightObject = callTarget<decltype(w.lightObject)>(f + 0x013);
        w.reflectShift = operand<const float*>(f + 0x03A);
        w.detail = operand<const uint8_t*>(f + 0x057);
        w.shadowColor = callTarget<decltype(w.shadowColor)>(f + 0x0AA);
        w.timer = callTarget<decltype(w.timer)>(f + 0x0B6);
        w.batcherOffset = operand<uint32_t>(f + 0x2DD);
        w.mapToWorld = callTarget<decltype(w.mapToWorld)>(f + 0x34D);
        w.soundManager = callTarget<decltype(w.soundManager)>(f + 0x371);
        w.soundUpdate = callTarget<void*>(f + 0x378);
        w.frameRate = operand<const float*>(f + 0x498);
        w.halfW = reinterpret_cast<const float* const*>(f + 0x50E);
        w.halfH = reinterpret_cast<const float* const*>(f + 0x522);
        w.centerX = reinterpret_cast<const int32_t*>(f + 0x52A);
        w.centerY = reinterpret_cast<const int32_t*>(f + 0x53A);
        return true;
    }

    bool resolve(uintptr_t s)
    {
        struct Check
        {
            uint32_t offset;
            std::initializer_list<uint8_t> bytes;
        };
        const Check checks[] = {
            {0x000, {0x8B, 0x4B, 0x04, 0x51, 0x8B, 0x4E, 0x04, 0xE8}},
            {0x015, {0x0F, 0x84}}, {0x01B, {0x8B, 0x0D}}, {0x022, {0xE8}}, {0x044, {0xE8}}, {0x070, {0xE8}},
            {0x08F, {0xE8}}, {0x0FB, {0xE8}}, {0x104, {0xA1}}, {0x125, {0xE8}}, {0x13F, {0xE8}}, {0x156, {0xE8}},
            {0x203, {0xD8, 0x25}}, {0x216, {0xD8, 0xB6, 0x60, 0x0B, 0x00, 0x00}}, {0x23B, {0xD8, 0x25}},
            {0x2CF, {0xD8, 0x1D}}, {0x2EC, {0xD8, 0x1D}}, {0x303, {0xD8, 0x1D}}, {0x354, {0xE8}}, {0x40F, {0xD9, 0x05}},
            {0x54A, {0xD8, 0x15}}, {0x56C, {0xD8, 0x0D}}, {0x572, {0xD9, 0x05}}, {0x5FF, {0xE8}}, {0x682, {0x8D, 0x8E}},
            {0x691, {0xB9}}, {0x696, {0xE8}}, {0x6A2, {0xD8, 0x05}}, {0x76F, {0xE8}}, {0x7F2, {0xD8, 0x1D}},
            // Miniatures (kind 2).
            {0x820, {0x8B, 0x4B, 0x04, 0x51, 0x8B, 0x4E, 0x04, 0xE8}}, {0x838, {0xE8}}, {0x8C4, {0xD8, 0x3D}},
            {0x932, {0xD8, 0x0D}}, {0x977, {0xE8}}, {0xA63, {0xD8, 0x0D}}, {0xB6C, {0xE8}}, {0xCE8, {0xE8}},
            {0xD4A, {0xDC, 0x1D}}, {0xED9, {0xE8}}, {0xF23, {0x68}}, {0xF28, {0xE8}}, {0xF2F, {0xE8}},
        };
        for (const Check& c : checks)
        {
            if (!Patch::verify(s + c.offset, c.bytes))
            {
                LOG("World statics: objects2's code at +{:#x} is not the expected one; the game draws static objects", c.offset);
                return false;
            }
        }
        g.staticObject = callTarget<decltype(g.staticObject)>(s + 0x007);
        g_continue = s + 0x015 + 6 + *reinterpret_cast<const int32_t*>(s + 0x017);
        g.sprites = operand<void**>(s + 0x01D);
        g.sprite = callTarget<decltype(g.sprite)>(s + 0x022);
        g.footprint = callTarget<decltype(g.footprint)>(s + 0x044);
        g.recordLight = callTarget<decltype(g.recordLight)>(s + 0x070);
        g.timer = callTarget<decltype(g.timer)>(s + 0x08F);
        g.frames = callTarget<decltype(g.frames)>(s + 0x0FB);
        g.worldFlags = operand<const uint32_t*>(s + 0x105);
        g.frame = callTarget<decltype(g.frame)>(s + 0x125);
        g.frameQuads = callTarget<decltype(g.frameQuads)>(s + 0x13F);
        g.renderFlag = callTarget<decltype(g.renderFlag)>(s + 0x156);
        g.halfW = reinterpret_cast<const float* const*>(s + 0x205);
        g.halfH = reinterpret_cast<const float* const*>(s + 0x23D);
        g.width = reinterpret_cast<const float* const*>(s + 0x2D1);
        g.zero = operand<const float*>(s + 0x2EE);
        g.height = reinterpret_cast<const float* const*>(s + 0x305);
        g.lightAt = callTarget<decltype(g.lightAt)>(s + 0x354);
        g.fadeRadius = operand<const float*>(s + 0x411);
        g.one = operand<const float*>(s + 0x54C);
        g.fadeMin = operand<const float*>(s + 0x56E);
        g.full = operand<const float*>(s + 0x574);
        g.spriteDepth = callTarget<decltype(g.spriteDepth)>(s + 0x5FF);
        g.batcherOffset = operand<uint32_t>(s + 0x684);
        g.filter = operand<void*>(s + 0x692);
        g.halfTexel = callTarget<decltype(g.halfTexel)>(s + 0x696);
        g.texel = operand<const float*>(s + 0x6A4);
        g.flush = callTarget<decltype(g.flush)>(s + 0x76F);
        g.fadeMax = operand<const float*>(s + 0x7F4);
        g_resumeCall = s + 0x007;
        // The miniature code calls the same functions (checked: its calls go where the static object's go).
        if (callAddr(s + 0x827) != reinterpret_cast<uintptr_t>(g.staticObject) ||
            callAddr(s + 0x838) != reinterpret_cast<uintptr_t>(g.sprite) ||
            callAddr(s + 0x977) != reinterpret_cast<uintptr_t>(g.timer) ||
            callAddr(s + 0xB6C) != reinterpret_cast<uintptr_t>(g.recordLight) ||
            callAddr(s + 0xCE8) != reinterpret_cast<uintptr_t>(g.lightAt))
        {
            LOG("World statics: objects2's miniature code calls other functions than expected; the game draws static objects");
            return false;
        }
        g.cellSpan = operand<const float*>(s + 0x8C6);
        g.angleStep = operand<const float*>(s + 0x934);
        g.halfFactor = operand<const float*>(s + 0xA65);
        g.linearZoom = operand<const double*>(s + 0xD4C);
        g.lightFlags = callTarget<decltype(g.lightFlags)>(s + 0xED9);
        g.glowName = operand<const char*>(s + 0xF24);
        g.texturePak = callTarget<decltype(g.texturePak)>(s + 0xF28);
        g.textureHandle = callTarget<decltype(g.textureHandle)>(s + 0xF2F);
        g_resumeCall2 = s + 0x827;
        return true;
    }
}

bool WorldStatics::ready()
{
    return g_site && g_origWater;
}

void WorldStatics::installWater()
{
    if (!Config::ddraw.nvrhi || !Config::render.takeOverStatics || !Addr::objects2StaticSprite ||
        !Addr::cWorldView_drawWaterTiles || !Addr::cTextureManager_get || !Addr::g_pTextureManager)
    {
        return;
    }
    // The functions it shares with the static objects are taken from objects2's code.
    if (!resolve(Addr::objects2StaticSprite) || !resolveWater(Addr::cWorldView_drawWaterTiles))
    {
        return;
    }
    Patch::begin();
    const bool hooked = Patch::hook(g_origWater, Addr::cWorldView_drawWaterTiles, &water, "cWorldView::drawWaterTiles");
    if (Patch::commit() && hooked)
    {
        LOG("World statics: SacredBild draws the water and lava surfaces");
    }
}

const uint8_t* WorldStatics::record(const void* view, uint32_t id)
{
    return g.staticObject ? static_cast<const uint8_t*>(g.staticObject(*reinterpret_cast<void* const*>(static_cast<const uint8_t*>(view) + 4), id)) : nullptr;
}

uint16_t WorldStatics::pieceOf(const void* view, uint32_t id)
{
    const auto* record = static_cast<const uint8_t*>(g.staticObject(*reinterpret_cast<void* const*>(static_cast<const uint8_t*>(view) + 4), id));
    return *reinterpret_cast<const uint16_t*>(record + 0xC);
}

void WorldStatics::reach(const void* view, uint32_t first, int32_t x, int32_t y, int32_t (&box)[4], int32_t (&shade)[4])
{
    box[0] = box[1] = shade[0] = shade[1] = INT32_MAX;
    box[2] = box[3] = shade[2] = shade[3] = INT32_MIN;
    const auto grow = [](int32_t (&b)[4], int32_t left, int32_t top, int32_t right, int32_t bottom) {
        b[0] = std::min(b[0], left);
        b[1] = std::min(b[1], top);
        b[2] = std::max(b[2], right);
        b[3] = std::max(b[3], bottom);
    };
    const auto take = [&](int32_t left, int32_t top, int32_t right, int32_t bottom) { grow(box, left, top, right, bottom); };
    void* objects = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(view) + 4);
    void* frames = g.frames();
    for (int k = 0; first && k < 256; ++k)
    {
        const uint8_t* r = static_cast<const uint8_t*>(g.staticObject(objects, first));
        if (!r)
        {
            break;
        }
        // All of it before the next one is asked for: that may take this one's place.
        const int32_t kind = *reinterpret_cast<const int32_t*>(r + 4), px = *reinterpret_cast<const int32_t*>(r + 0xE) - x, py = *reinterpret_cast<const int32_t*>(r + 0x12) - y;
        const uint32_t flags = *reinterpret_cast<const uint32_t*>(r + 8);
        first = *reinterpret_cast<const uint32_t*>(r + 0x1F);
        const uint8_t* desc = kind && !(flags & 0x290) ? g.sprite(*g.sprites, kind) : nullptr;
        if (!desc)
        {
            continue;
        }
        if (*reinterpret_cast<const uint32_t*>(desc) & 0x20000)
        {
            // World_light.cpp's gatherLamps: 2.1 times as far as the game's, and it may hang at a lantern beside. A wall over it is lit all the way up.
            const int32_t light = *reinterpret_cast<const uint16_t*>(desc + 0x32) * 21 / 10 + 110;
            take(px - light, py - light * 108 / 100 - 90, px + light, py + light * 65 / 100 + 90);
        }
        if (desc[0x63] && !(flags & 0x20) && *reinterpret_cast<const uint16_t*>(desc + 0x5B) < 50)
        {
            // A tree's (footprint): to the right, for sun and moon stand at the left, 34 degrees behind the picture's row to 14 before it (ore.h).
            constexpr int32_t kLong = static_cast<int32_t>(DDrawRhi::Luce::kShadow);
            const int32_t foot[2] = {px + *reinterpret_cast<const int16_t*>(desc + 0x5D) * 2, py + *reinterpret_cast<const int16_t*>(desc + 0x5F) * 2};
            const int32_t side = *reinterpret_cast<const uint16_t*>(desc + 0x64) * 2;
            grow(shade, foot[0] - side, foot[1] - kLong / 8 - side, foot[0] + kLong + side, foot[1] + kLong * 3 / 10 + side);
        }
        const uint32_t picture = *reinterpret_cast<const uint32_t*>(desc + 0x10);
        Slopes::Shift slope;
        const int32_t down = Config::render.treesOnSlopes && Slopes::of(picture, px + x, py + y, slope) ? static_cast<int32_t>(slope.down) : 0;
        const uint32_t* count = flags & 0x20 || !picture ? nullptr : g.frame(frames, picture);      // 0x20: a miniature, never bigger than a tile
        const float* quads = count ? g.frameQuads(frames, picture) : nullptr;
        for (uint32_t i = 0; quads && i < *count; ++i)
        {
            const float* q = quads + i * 9;     // texture, right, bottom, left, top
            take(px + static_cast<int32_t>(std::floor(q[3])), py + down + static_cast<int32_t>(std::floor(q[4])), px + static_cast<int32_t>(std::ceil(q[1])), py + down + static_cast<int32_t>(std::ceil(q[2])));
        }
    }
}

void WorldStatics::flush(const void* view, IDirect3DDevice7* device)
{
    if (g.flush)
    {
        g.flush(static_cast<uint8_t*>(const_cast<void*>(view)) + g.batcherOffset, device);
    }
}

uint32_t WorldStatics::lightAt(float x, float y)
{
    return g.lightAt && g.lightObject ? g.lightAt(g.lightObject(), ftol(x), ftol(y), 0) & 0xFFFFFFu : 0xFFFFFFu;
}

void WorldStatics::glow(IDirect3DDevice7* device, float x, float y, float size, float strong)
{
    DeviceProxy* const proxy = DeviceProxy::instance();
    const uint8_t* const light = g.lightObject && g.textureHandle ? static_cast<const uint8_t*>(g.lightObject()) : nullptr;
    if (!light || !proxy || device != proxy || light[0x9E0C] || !(light[0x10] & 0x20))
    {
        return;
    }
    // The game's: half as much of it as it is night (drawMiniature).
    const float night = static_cast<float>(*reinterpret_cast<const uint32_t*>(light + 0x12E54) & 0xFFu) / 255.0f;
    const uint32_t color = static_cast<uint32_t>(255.0f * std::clamp(night * strong, 0.0f, 1.0f)) << 24 | 0xFFEC95u;
    Vertex v[4] = {};
    for (int i = 0; i < 4; ++i)
    {
        v[i].x = x + (i & 1 ? size : -size);
        v[i].y = y + (i & 2 ? size : -size);
        v[i].rhw = 1.0f;
        v[i].color = color;
        v[i].u = i & 2 ? 1.0f : 0.0f;
        v[i].v = i & 1 ? 1.0f : 0.0f;
    }
    constexpr uint16_t kQuad[6] = {0, 1, 2, 2, 1, 3};
    proxy->drawQuads(&lookup, g.textureHandle(g.texturePak(), g.glowName), 0, cSpriteBatcher::fvf, v, 4, kQuad, 6);
}

void WorldStatics::install()
{
    if (!Config::ddraw.nvrhi || !Config::render.takeOverStatics || !Addr::objects2StaticSprite || !Addr::cTextureManager_get ||
        !Addr::g_pTextureManager)
    {
        return;
    }
    const uintptr_t s = Addr::objects2StaticSprite;
    if (!resolve(s))
    {
        return;
    }
    // jmp stub; nop; nop (over mov ecx,[ebx+4]; push ecx; mov ecx,[esi+4])
    auto jump = [](uintptr_t at, void (*to)()) {
        uint8_t code[7] = {0xE9, 0, 0, 0, 0, 0x90, 0x90};
        const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (at + 5));
        std::memcpy(code + 1, &rel, sizeof(rel));
        return Patch::write(at, code, sizeof(code));
    };
    if (resolveFootprint(reinterpret_cast<uintptr_t>(g.footprint)))
    {
        g_origFootprint = g.footprint;
        if (Patch::hook(g_origFootprint, &footprint, "cWorldView::drawFootprint"))
        {
            LOG("World statics: SacredBild draws the blob shadows of static objects");
        }
    }
    if (Addr::objects1StaticSprite && resolvePass1(Addr::objects1StaticSprite) && jump(Addr::objects1StaticSprite, &stub1) &&
        jump(Addr::objects1StaticSprite + 0x805, &stub1Mini))
    {
        LOG("World statics: SacredBild draws the first object pass's static objects and miniatures");
    }
    if (jump(s, &stub) && jump(s + 0x820, &stub2))
    {
        g_site = s;
        LOG("World statics: SacredBild draws the draw lists' static objects and miniatures");
    }
}
