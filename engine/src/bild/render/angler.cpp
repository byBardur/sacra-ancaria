// The rod, the line and the float (angler.h).
#include "pch.h"
#include "render/angler.h"
#include "ddraw9/skin.h"
#include "game/things.h"
#include "log.h"
#include "render/idlers.h"
#include "render/thing_pictures.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config/debug.h"

#include <d3d.h>
#include <ddraw.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <vector>

namespace
{
    using namespace IdleMoves;
    using Angler::Scene;
    namespace Skin = DDraw9::Skin;

    // The models' axes: x across the screen, y toward the viewer, z up. A tile of the world in them, and what a pixel of the drawn ground's height is.
    constexpr float kColumnX = 25.0f, kColumnY = 27.9f, kPixelUp = 1.0f / 1.72f, kAcross = 1.92f;

    // The bones: along the rod from its butt to the tip, along the line from there to the float, the reel, its handle, the float.
    constexpr int kRod = 15, kLine = 18, kReel = kRod + kLine, kCrank = kReel + 1, kFloat = kReel + 2, kOurs = kReel + 3;
    constexpr float kLong = 98.0f, kButt = 5.5f;            // the rod, and how much of it is behind the hand
    constexpr float kCork = 0.15f;                          // the part of it that is handle
    constexpr float kReelAhead = 3.2f, kTurns = 1.1f;       // the reel, from the hand on; and how far from its middle its handle goes round

    enum Paint : int { Cork, Wood, Dark, Ring, Thread, Red, White, Brass, kPaints };
    constexpr uint8_t kPaint[kPaints][3] = {{186, 142, 96}, {118, 74, 40}, {52, 40, 34}, {150, 126, 84}, {206, 208, 204}, {188, 44, 34}, {232, 228, 216}, {170, 134, 74}};

    struct
    {
        Scene scene;
        const Sacred::cObject* object = nullptr;            // that is being drawn
        int kind = -1;                                      // which of ours it is
        bool done = false;                                  // it has been
        float x = 0.0f, y = 0.0f, ground = 0.0f;            // of what is being drawn
        float heroX = 0.0f, heroY = 0.0f, heroGround = 0.0f;
        // Taking the rod up and putting it down again: where it pointed last, and from where it goes to where it is to point since when; and as much of
        // where it lies in his hand, from where the game's staff does.
        Vec last, from, off, offFrom;
        bool fished = false;
        std::chrono::steady_clock::time_point since;

        IDirect3DDevice7* device = nullptr;
        Skin::Mesh* mesh = nullptr;
        Skin::Indices* indices = nullptr;
        Skin::Mesh* card = nullptr;                         // a square with a picture on it
        Skin::Indices* cardIndices = nullptr;
        IDirectDrawSurface7* paint = nullptr;
        bool failed = false, told = false;
    } g;

    // He holds it a little to his right. (Who looks at a rod from its end sees none: how high it goes before the viewer is up to FishingMoves.)
    struct Way
    {
        Vec ahead;                      // where he looks: the float
        float lean;                     // radians
    };
    Way way()
    {
        const float dc = static_cast<float>(g.scene.column - g.scene.fromColumn), dr = static_cast<float>(g.scene.row - g.scene.fromRow);
        const Vec ahead = unit(Vec{kColumnX * (dc - dr), kColumnY * (dc + dr), 0.0f});
        // Over his shoulder it is always the right one.
        const float back = smooth((g.scene.pitch - 55.0f) / 50.0f);
        return {ahead, 0.0174532925f * (g.scene.lean + (12.0f - g.scene.lean) * back)};
    }

    // At least so many pixels of the screen, in the models' units: anything finer would come and go from frame to frame.
    float pixels(float many)
    {
        WorldLight::Sight s;
        const float zoom = WorldLight::sight(s) ? std::max(s.zoom, 0.25f) : 1.0f, scale = std::clamp(WorldLight::scale(), 0.5f, 1.0f);
        return many * zoom / (kAcross * scale);
    }

    // How thick the rod is at that part of its length.
    float thick(float t) { return t < kCork + 0.001f ? 1.2f : 0.86f - 0.52f * (t - kCork) / (1.0f - kCork); }

    struct Frame
    {
        Vec x, y, z, at;
    };

    void put(float* to, const Frame& f)
    {
        // Rows of the matrix, and then the place.
        const float m[12] = {f.x.x, f.y.x, f.z.x, f.x.y, f.y.y, f.z.y, f.x.z, f.y.z, f.z.z, f.at.x, f.at.y, f.at.z};
        std::copy(std::begin(m), std::end(m), to);
    }

    // ---- the mesh, as it is before its bones have moved it

    struct Making
    {
        std::vector<Skin::Vertex> vertices;
        std::vector<WORD> indices;

        void vertex(const Vec& at, const Vec& normal, int paint, int bone, float u = -1.0f, float v = 0.5f)
        {
            Skin::Vertex w{};
            w.position[0] = at.x, w.position[1] = at.y, w.position[2] = at.z;
            const Vec n = unit(normal);
            w.normal[0] = n.x, w.normal[1] = n.y, w.normal[2] = n.z;
            w.uv[0] = u >= 0.0f ? u : (static_cast<float>(paint) + 0.5f) / static_cast<float>(kPaints);
            w.uv[1] = v;
            w.bones[0] = static_cast<uint8_t>(bone);
            w.weights[0] = 1.0f;
            vertices.push_back(w);
        }
        void corner(size_t i) { indices.push_back(static_cast<WORD>(i)); }

        // A stretch of a tube, from one bone to the next: their z goes along it.
        void tube(int from, int to, float r0, float r1, int paint, int sides)
        {
            const size_t first = vertices.size();
            for (int s = 0; s <= sides; ++s)
            {
                const float a = 6.2831853f * static_cast<float>(s) / static_cast<float>(sides);
                const Vec out{std::cos(a), std::sin(a), 0.0f};
                vertex(out * r0, out, paint, from);
                vertex(out * r1, out, paint, to);
            }
            for (int s = 0; s < sides; ++s)
            {
                const size_t i = first + 2 * static_cast<size_t>(s);
                for (const size_t k : {i, i + 2, i + 1, i + 1, i + 2, i + 3})
                {
                    corner(k);
                }
            }
        }
        // A body that is round about the z of its bone: heights and widths of its rings.
        void round(int bone, std::initializer_list<std::pair<float, float>> rings, std::initializer_list<int> paints, int sides)
        {
            const auto* ring = rings.begin();
            for (const int paint : paints)
            {
                const size_t first = vertices.size();
                const auto [z0, r0] = ring[0];
                const auto [z1, r1] = ring[1];
                for (int s = 0; s <= sides; ++s)
                {
                    const float a = 6.2831853f * static_cast<float>(s) / static_cast<float>(sides);
                    const Vec out{std::cos(a), std::sin(a), 0.0f};
                    const Vec normal = out * (z1 - z0) + Vec{0.0f, 0.0f, r0 - r1};
                    vertex(out * r0 + Vec{0.0f, 0.0f, z0}, normal, paint, bone);
                    vertex(out * r1 + Vec{0.0f, 0.0f, z1}, normal, paint, bone);
                }
                for (int s = 0; s < sides; ++s)
                {
                    const size_t i = first + 2 * static_cast<size_t>(s);
                    for (const size_t k : {i, i + 2, i + 1, i + 1, i + 2, i + 3})
                    {
                        corner(k);
                    }
                }
                ++ring;
            }
        }
    };

    bool make(IDirect3DDevice7* device)
    {
        if (g.device != device)
        {
            // Those of the last device went with it.
            g.device = device;
            g.mesh = g.card = nullptr;
            g.indices = g.cardIndices = nullptr;
            g.paint = nullptr;
            g.failed = false;
        }
        if (g.mesh || g.failed)
        {
            return !g.failed;
        }
        Making m;
        for (int i = 0; i + 1 < kRod; ++i)
        {
            const float t0 = static_cast<float>(i) / static_cast<float>(kRod - 1), t1 = static_cast<float>(i + 1) / static_cast<float>(kRod - 1);
            const bool cork = t1 < kCork + 0.001f;
            m.tube(i, i + 1, cork ? thick(t0) : std::min(thick(t0), 0.86f), cork ? thick(t1) : std::min(thick(t1), 0.86f), cork ? Cork : Wood, 6);
        }
        // Rings that the line goes through, and where the handle ends.
        for (const int at : {4, 7, 10, 12, kRod - 1})
        {
            const float wide = thick(static_cast<float>(at) / static_cast<float>(kRod - 1)) + 0.22f;
            m.round(at, {{-0.6f, wide}, {0.6f, wide}}, {Ring}, 6);
        }
        m.round(0, {{-0.6f, 0.0f}, {-0.5f, 1.4f}, {0.7f, 1.4f}}, {Dark, Dark}, 6);
        for (int i = 0; i + 1 < kLine; ++i)
        {
            m.tube(kRod + i, kRod + i + 1, 1.0f, 1.0f, Thread, 3);
        }
        m.round(kReel, {{-1.0f, 0.0f}, {-1.0f, 2.0f}, {-0.7f, 2.0f}, {-0.7f, 1.3f}, {0.7f, 1.3f}, {0.7f, 2.0f}, {1.0f, 2.0f}, {1.0f, 0.0f}},
            {Dark, Dark, Dark, Thread, Dark, Dark, Dark}, 8);
        m.round(kCrank, {{0.0f, 0.35f}, {1.6f, 0.35f}, {1.6f, 0.0f}}, {Brass, Brass}, 5);
        m.round(kFloat, {{-2.1f, 0.0f}, {-1.2f, 0.9f}, {0.0f, 1.35f}, {0.9f, 1.05f}, {1.7f, 0.35f}, {3.4f, 0.22f}, {3.4f, 0.0f}}, {White, White, Red, Red, Red, Red}, 7);
        g.mesh = Skin::createMesh(device, m.vertices.data(), static_cast<uint32_t>(m.vertices.size()));
        g.indices = Skin::createIndices(device, m.indices.data(), static_cast<uint32_t>(m.indices.size()));
        const size_t many = m.vertices.size();

        Making c;
        for (int side = 0; side < 2; ++side)
        {
            const Vec normal{0.0f, 0.0f, side ? -1.0f : 1.0f};
            const size_t first = c.vertices.size();
            for (int k = 0; k < 4; ++k)
            {
                const float u = static_cast<float>(k & 1), v = static_cast<float>(k >> 1);
                c.vertex({u - 0.5f, 0.5f - v, 0.0f}, normal, 0, 0, u, v);
            }
            for (const size_t k : side ? std::initializer_list<size_t>{0, 1, 2, 2, 1, 3} : std::initializer_list<size_t>{0, 2, 1, 1, 2, 3})
            {
                c.corner(first + k);
            }
        }
        g.card = Skin::createMesh(device, c.vertices.data(), static_cast<uint32_t>(c.vertices.size()));
        g.cardIndices = Skin::createIndices(device, c.indices.data(), static_cast<uint32_t>(c.indices.size()));

        // The colors, each a square of its own; no finer ones are wanted at this size.
        constexpr int kSquare = 4;
        std::vector<unsigned char> pixels(static_cast<size_t>(kPaints) * kSquare * kSquare * 4);
        for (int y = 0; y < kSquare; ++y)
        {
            for (int x = 0; x < kPaints * kSquare; ++x)
            {
                unsigned char* const to = pixels.data() + (static_cast<size_t>(y) * kPaints * kSquare + static_cast<size_t>(x)) * 4;
                const uint8_t(&is)[3] = kPaint[x / kSquare];
                to[0] = is[2], to[1] = is[1], to[2] = is[0], to[3] = 255;
            }
        }
        g.paint = ThingPictures::make(device, pixels.data(), kPaints * kSquare, kSquare);
        g.failed = !g.mesh || !g.indices || !g.card || !g.cardIndices || !g.paint;
        LOG("Angler: the rod{}, {} corners", g.failed ? " could not be made" : " is there", many);
        return !g.failed;
    }

    // ---- where its bones are

    // The axes of a place on the way along `z`; `side`: about where its x goes.
    Frame along(const Vec& at, const Vec& z, const Vec& side, float wide, float deep = 1.0f)
    {
        const Vec w = unit(z), v = unit(cross(w, side)), u = cross(v, w);
        return {u * wide, v * wide, w * deep, at};
    }

    float waterAt(double column, double row, float otherwise)
    {
        WorldLight::Sight s;
        const auto* const view = WorldLight::sight(s) ? static_cast<const Sacred::cWorldView*>(s.view) : nullptr;
        const Sacred::Tile* const tile = view ? view->tileAt(static_cast<int>(std::floor(column)), static_cast<int>(std::floor(row))) : nullptr;
        if (!tile)
        {
            return otherwise;
        }
        const float a = static_cast<float>(column - std::floor(column)), b = static_cast<float>(row - std::floor(row));
        const int8_t(&h)[4] = tile->heights;    // left, top, right, bottom
        return kPixelUp * ((1.0f - a) * ((1.0f - b) * h[1] + b * h[0]) + a * ((1.0f - b) * h[2] + b * h[3]));
    }

    struct Skeleton
    {
        float palette[kOurs][12];
        Vec tip, floats;                // the float's place
    };

    // `staff`: where the game's is held; `goes`: where it points, if it is only carried.
    void pose(Skeleton& s, const Vec& staff, const Vec& goes)
    {
        const Scene& is = g.scene;
        const bool fishes = is.hero != 0;
        Vec toward = goes, lies = staff, higher{0.0f, 0.0f, 1.0f};
        if (fishes)
        {
            const float dc = static_cast<float>(is.column - is.fromColumn), dr = static_cast<float>(is.row - is.fromRow);
            lies = {g.heroX + kColumnX * (dc - dr), g.heroY + kColumnY * (dc + dr), waterAt(is.column, is.row, g.heroGround)};
            const Way w = way();
            const float a = is.pitch * 0.0174532925f;
            const Vec right{-w.ahead.y, w.ahead.x, 0.0f};
            toward = w.ahead * (std::cos(a) * std::cos(w.lean)) + right * (std::abs(std::cos(a)) * std::sin(w.lean)) + Vec{0.0f, 0.0f, std::sin(a)};
            higher = unit(w.ahead * (-std::sin(a) * std::cos(w.lean)) + right * ((std::cos(a) < 0.0f ? 1.0f : -1.0f) * std::sin(a) * std::sin(w.lean)) + Vec{0.0f, 0.0f, std::cos(a)});
        }
        const auto now = std::chrono::steady_clock::now();
        if (fishes != g.fished)
        {
            g.fished = fishes;
            g.from = g.last;
            g.offFrom = g.off;
            g.since = now;
        }
        const float there = smooth(std::chrono::duration<float>(now - g.since).count() / 0.45f);
        if (const Vec between = g.from * (1.0f - there) + toward * there; there < 1.0f && length(g.from) > 0.5f && length(between) > 0.2f)
        {
            toward = unit(between);
        }
        g.last = toward;
        // The game's hangs below his fist. While he fishes ours goes right through it.
        Vec palm;
        g.off = g.offFrom * (1.0f - there) + (fishes && Idlers::grip(palm) ? palm - staff : Vec{}) * there;
        const Vec hand = staff + g.off;
        const Vec butt = hand - toward * kButt;
        // It bends to where the line pulls it, the more the nearer to the tip, and by its own weight as it is moved.
        const Vec straight = butt + toward * kLong;
        const float frees = fishes && is.line ? is.frees : 0.0f;
        Vec pull = unit(unit(lies + Vec{0.0f, 0.0f, is.high} - straight) * frees + Vec{0.0f, 0.0f, -1.0f - 0.01f * frees} * (1.0f - frees));
        pull = pull - toward * dot(pull, toward);
        higher = higher - toward * dot(higher, toward);
        const float bends = fishes ? is.bends : 0.02f, whips = fishes ? is.whips * there : 0.0f;
        const auto on = [&](float t) {
            const float k = std::pow(t, 2.4f), both = bends + std::abs(whips);
            return butt + toward * (kLong * t * (1.0f - 0.25f * k * both * both)) + (pull * bends + higher * whips) * (kLong * 0.62f * k);
        };
        const Vec side = unit(cross(toward, std::abs(toward.z) > 0.985f ? higher : Vec{0.0f, 0.0f, 1.0f}));
        const float least = pixels(0.95f);
        for (int i = 0; i < kRod; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(kRod - 1);
            const float wide = std::max(1.0f, least * (1.0f - 0.4f * t) / thick(t));
            put(s.palette[i], along(on(t), on(std::min(t + 0.02f, 1.02f)) - on(std::max(t - 0.02f, 0.0f)), side, wide));
        }
        s.tip = on(1.0f);

        // The line: out to the float, or along the rod to where it is hooked in.
        const Vec below = unit(cross(side, toward)) * -1.0f;
        s.floats = on(0.30f) + below * 1.6f;
        if (frees > 0.0f)
        {
            Vec free = s.tip + (lies - s.tip) * is.out + Vec{0.0f, 0.0f, is.high} + way().ahead * is.swings;
            free.z += (lies.z - free.z) * is.low;
            s.floats = s.floats * (1.0f - frees) + free * frees;
        }
        const float away = length(s.floats - s.tip), hangs = 0.3f + frees * (is.slack * std::min(0.16f * away, 13.0f) - 0.3f);
        const float thin = std::max(0.13f, pixels(0.42f));
        const auto down = [&](float t) { return s.tip + (s.floats - s.tip) * t - Vec{0.0f, 0.0f, 4.0f * hangs * t * (1.0f - t)}; };
        for (int i = 0; i < kLine; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(kLine - 1);
            put(s.palette[kRod + i], along(down(t), down(std::min(t + 0.02f, 1.0f)) - down(std::max(t - 0.02f, 0.0f)), side, thin));
        }
        const Vec reel = on((kButt + kReelAhead) / kLong) + below * 2.2f;
        const float large = std::max(1.0f, 0.6f * least);
        put(s.palette[kReel], along(reel, side, toward, large, large));
        const Vec turns = toward * std::cos(is.cranks) + below * std::sin(is.cranks);
        put(s.palette[kCrank], along(reel + side * large + turns * (kTurns * large), side, toward, large, large));     // for his left hand
        const float tilt = is.tilts * 0.0174532925f;
        const Vec stands = unit(toward * (1.0f - frees) + Vec{std::sin(tilt), 0.0f, std::cos(tilt)} * frees);
        // The float is what he looks at: it is never too small to be seen going under.
        const float bobs = 1.0f + frees * (std::max(1.25f, pixels(1.9f)) - 1.0f);
        put(s.palette[kFloat], along(s.floats, stands, {1.0f, 0.2f, 0.0f}, bobs, bobs));
    }

    bool draw(IDirect3DDevice7* real, const Skin::Draw& piece, Skin::Mesh* mesh, Skin::Indices* indices, const float* palette, uint32_t bones, uint32_t id, uint64_t mark,
        IDirectDrawSurface7* texture)
    {
        if (!texture)
        {
            return false;
        }
        IDirectDrawSurface7* was = nullptr;
        real->GetTexture(0, &was);
        real->SetTexture(0, texture);
        Skin::Draw d = piece;
        d.mesh = mesh;
        d.indices = indices;
        d.palette = palette;
        d.bones = bones;
        d.paletteId = id;
        d.normalizeSkinned = true;
        d.who = piece.who ^ mark;
        if (d.diffuse)
        {
            d.diffuse = nullptr;
            d.vertexColor = false;
        }
        const bool drawn = Skin::draw(real, d);
        real->SetTexture(0, was);
        if (was)
        {
            was->Release();
        }
        return drawn;
    }
}

void Angler::set(const Scene& scene)
{
    g.scene = scene;
}

uint32_t Angler::who()
{
    return g.scene.hero;
}

IdleMoves::Pose Angler::pose()
{
    const Way w = way();
    const Scene& is = g.scene;
    const float a = is.pitch * 0.0174532925f, raised = std::clamp((is.hand[2] - 8.0f) / 8.0f, 0.0f, 1.0f);
    Pose p;
    p.ahead = true;
    p.front = 57.2957795f * std::atan2(w.ahead.y, w.ahead.x);       // in the world, for now
    p.bend = is.bend;
    const float leans = 57.2957795f * w.lean;
    p.turn = is.turn - 0.3f * (leans - 12.0f);
    p.sway = is.sway;
    p.up = is.up;
    p.look = -0.6f * p.turn;            // his eyes stay on the water as he turns
    // Where the rod goes, from his hips, and his hands on it: the right one at the reel, the left one behind it, or before it where the rod goes to his left,
    // or at the handle as he winds.
    const Vec rod = unit(Vec{std::cos(a) * std::cos(w.lean), -std::abs(std::cos(a)) * std::sin(w.lean), std::sin(a)});
    const Vec right{is.hand[0], is.hand[1], is.hand[2]}, below = unit(Vec{rod.z, 0.0f, -rod.x});
    const Vec handle = right + rod * kReelAhead + below * 2.0f + Vec{0.0f, 2.4f, 0.0f} + (rod * std::cos(is.cranks) + below * std::sin(is.cranks)) * kTurns;
    const float before = smooth((4.0f - leans) / 12.0f);
    const Vec left = (right + rod * (9.4f * before - 3.6f) + Vec{0.0f, 0.5f, 0.0f}) * (1.0f - is.winds) + handle * is.winds;
    p.hand[1].does = p.hand[0].does = Hand::Holds;
    p.hand[1].much = p.hand[0].much = 1.0f;
    p.hand[1].at = right;
    p.hand[1].along = {0.55f, 0.75f, 0.15f};
    p.hand[1].elbow = {-0.45f + 0.25f * raised, -1.0f, -0.75f + 0.65f * raised};
    p.hand[0].at = left;
    p.hand[0].along = {0.45f, -0.85f, 0.1f};
    p.hand[0].elbow = {-0.35f, 1.0f, -0.8f};
    return p;
}

void Angler::drawn(const Sacred::cObject* object, float x, float y, float ground)
{
    g.object = object;
    g.kind = object ? Things::kindOf(object) : -1;
    g.done = false;
    if (!object)
    {
        return;
    }
    g.x = x;
    g.y = y;
    g.ground = ground;
    if (object->id == g.scene.hero)
    {
        g.heroX = x;
        g.heroY = y;
        g.heroGround = ground;
    }
}

bool Angler::waits()
{
    return g.kind >= 0;
}

bool Angler::instead(IDirect3DDevice7* real, const Skin::Draw& piece, const float (&rest)[6], uint32_t (*palette)())
{
    if (g.kind < 0 || !make(real))
    {
        return false;
    }
    if (!piece.normals)
    {
        return true;            // the game's own flat shadow of what is not there
    }
    if (g.done)
    {
        return true;            // one piece of ours for all of theirs
    }
    if (g.kind != Things::Rod)
    {
        // It lies on the ground, a little toward the viewer so that the ground doesn't cut it.
        IDirectDrawSurface7* const picture = ThingPictures::of(real, g.kind, 1);
        if (!picture)
        {
            return false;
        }
        constexpr float kWide = 17.0f;
        const float a = 0.35f + 0.9f * static_cast<float>(g.object->id % 7);
        float card[12];
        put(card, {Vec{std::cos(a), -std::sin(a), 0.0f} * kWide, Vec{-std::sin(a), -std::cos(a), 0.0f} * kWide, {0.0f, 0.0f, 1.0f}, {g.x, g.y, g.ground + 0.6f}});
        g.done = draw(real, piece, g.card, g.cardIndices, card, 1, palette(), 0x4600000000000000ull, picture);
        return g.done;
    }
    // Where the staff is held is where its own axes begin; it goes along the longest side of its box, to the far end.
    const float* const m = piece.palette;
    const Vec staff{m[9], m[10], m[11]};
    int axis = 0;
    for (int k = 1; k < 3; ++k)
    {
        axis = rest[3 + k] - rest[k] > rest[3 + axis] - rest[axis] ? k : axis;
    }
    const float ahead = std::abs(rest[3 + axis]) >= std::abs(rest[axis]) ? 1.0f : -1.0f;
    const Vec goes = unit(Vec{m[axis], m[3 + axis], m[6 + axis]} * ahead);
    static Skeleton s_bones;
    pose(s_bones, staff, goes);
    if (!g.told && Config::debug.uiTrace)
    {
        g.told = true;
        LOG("Angler: held at {:.1f} {:.1f} {:.1f}, the hero at {:.1f} {:.1f} {:.1f}; its box {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}; the float at {:.1f} {:.1f} {:.1f}", staff.x, staff.y,
            staff.z, g.heroX, g.heroY, g.heroGround, rest[0], rest[1], rest[2], rest[3], rest[4], rest[5], s_bones.floats.x, s_bones.floats.y, s_bones.floats.z);
    }
    g.done = draw(real, piece, g.mesh, g.indices, &s_bones.palette[0][0], kOurs, palette(), 0x5200000000000000ull, g.paint);
    if (g.done && g.scene.hooked >= 0 && g.scene.line)
    {
        // It hangs on the hook by its mouth, which is in the upper left corner of its picture, and is seen from the front.
        if (IDirectDrawSurface7* const picture = ThingPictures::of(real, g.scene.hooked, 1))
        {
            constexpr float kWide = 27.0f;
            float card[12];
            constexpr float kDown = 0.7071f;
            put(card, {Vec{kDown, 0.0f, -kDown} * kWide, Vec{kDown, 0.0f, kDown} * kWide, {0.0f, 1.0f, 0.0f}, s_bones.floats + Vec{0.0f, 0.5f, -0.55f * kWide - 2.0f}});
            draw(real, piece, g.card, g.cardIndices, card, 1, palette(), 0x4800000000000000ull, picture);
        }
    }
    return g.done;
}
