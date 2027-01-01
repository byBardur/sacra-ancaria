// People who stand about (idlers.h).
#include "pch.h"
#include "render/idlers.h"
#include "log.h"
#include "mem.h"
#include "patch.h"
#include "render/angler.h"
#include "render/granny_mesh.h"
#include "render/variety.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <vector>

namespace
{
    using namespace IdleMoves;
    using Mem::field;

    struct Range
    {
        uint16_t from, to;
    };
    // Variety's people, without those whose own way of standing about is long and lively (the Dareethians, Prutuk), the riders of the leaf hoppers,
    // the unicorn and the walking tree.
    constexpr Range kMoves[] = {
        {78, 79}, {82, 83}, {104, 105}, {108, 108}, {132, 134}, {140, 141}, {146, 146}, {167, 167}, {171, 177}, {182, 182}, {184, 184}, {197, 197},
        {213, 213}, {216, 222}, {224, 231}, {238, 238}, {242, 244}, {249, 249}, {257, 260}, {262, 324}, {326, 328}, {339, 339}, {341, 341},
        {357, 357}, {361, 362}, {640, 663}, {665, 705},
    };
    constexpr Range kChildren[] = {{229, 231}, {702, 705}};
    constexpr Range kWomen[] = {
        {82, 82}, {105, 105}, {108, 108}, {132, 132}, {134, 134}, {167, 167}, {176, 177}, {213, 213}, {218, 219}, {224, 224}, {227, 228}, {259, 259},
        {304, 306}, {309, 309}, {311, 311}, {314, 314}, {316, 316}, {318, 318}, {324, 324}, {341, 341}, {645, 651}, {657, 663}, {672, 679},
        {685, 687}, {691, 691}, {694, 695}, {697, 699},
    };
    // Whose hands are not at a weapon: citizens, farmers, nobles, the people of the desert, clerics, jugglers, the smith.
    constexpr Range kAtEase[] = {
        {78, 79}, {82, 83}, {104, 104}, {216, 216}, {220, 222}, {224, 231}, {242, 244}, {310, 312}, {317, 317}, {321, 322}, {324, 324}, {361, 362},
        {640, 663}, {665, 688}, {691, 692}, {694, 705},
    };
    template <size_t N>
    bool in(const Range (&ranges)[N], uint32_t type)
    {
        const Range* r = std::lower_bound(std::begin(ranges), std::end(ranges), type, [](const Range& a, uint32_t t) { return a.to < t; });
        return r != std::end(ranges) && r->from <= type;
    }

    // granny.dll internals (image base 0x10000000).
    namespace Skeleton
    {
        constexpr uintptr_t boneCount = GrannyMesh::Skeleton::boneCount;
        constexpr uintptr_t bones = 0x18;               // 300-byte bones
        constexpr uintptr_t parent = GrannyMesh::Skeleton::parent;
    }
    namespace OneBone
    {
        constexpr size_t size = 300;
        constexpr uintptr_t of = 0x00;                  // of the model, its name at +8
        constexpr uintptr_t parent = 0xA8;
        constexpr uintptr_t local = 0xAC;               // in its parent's axes: place, turn (x, y, z, w), and a matrix that stretches it
        constexpr uintptr_t world = 0xEC;               // turn, place, and matrix (rows), as the last pose left them
    }
    static_assert(sizeof(Local) == 28);
    namespace Control
    {
        constexpr uintptr_t animation = 0x60, skeleton = 0x68;
        constexpr uint32_t durationSlot = 1;
    }
    using DurationFn = double(__fastcall*)(void* control);
    // An animation control's part of its skeleton's pose (vtable slot 2): from..to is the step for a root that moves, `at` where it is sampled.
    using SampleFn = void(__fastcall*)(uint8_t* control, void* edx, double from, double to, double at, float weight);
    SampleFn g_origSample = nullptr;

    constexpr float kComes = 1.1f, kGoes = 0.28f;       // seconds: until it moves, and until it no longer does
    constexpr float kTakes = 0.4f;                      // ... until the hero has the rod in both hands
    constexpr double kForgotten = 3.0;                  // seconds since it was drawn
    constexpr double kOutOfSight = 0.3;                 // ... after which nobody knows any more whether it stands
    constexpr double kStill = 0.35;                     // seconds it has not gone anywhere, whatever it says it does
    constexpr double kAlone = 1.0;                      // seconds an animation has had somebody to itself before it is how it stands

    struct Person
    {
        uint32_t id = 0, type = 0, does = 0;
        const uint8_t* skeleton = nullptr;
        double seen = 0.0;
        double stood = 0.0;                             // how long it has been standing about
        double went = 0.0;                              // ... and how long it has not
        int32_t x = 0, y = 0;                           // where it is
        double moved = -100.0;                          // when that last was somewhere else
        float much = 0.0f;                              // 0..1, how much of what it does is seen
        float free = 0.0f;                              // ... and of what its hands do
        bool fishes = false;                            // the hero with his rod (angler.h), or he did until just now
        Pose holds;                                     // ... and how he holds it
        std::atomic<double> held{-100.0};               // when something hung on it last
        // Its bones.
        bool asked = false, fits = false;
        uint32_t count = 0;
        int16_t which[kBones] = {};
        const void* is[kBones] = {};
        Body body;
        Somebody who;
        // Its breath.
        uint32_t alone = 0;                             // the animation that has it to itself now
        double since = 0.0;                             // ... and since when
        uint32_t breathes = 0;                          // the animation
        double breath = 0.0, stretch = 0.0;             // where in it, and how far ahead of itself it still has to get
        double breathed = 0.0;
        // He who fishes stands still in the animation it was, and catches up with the game afterwards.
        uint32_t stays = 0;
        double stayed = 0.0, behind = 0.0;
    };

    struct Seen
    {
        uint32_t id, type, does;
        int32_t x, y;
        const uint8_t* skeleton;
    };

    struct
    {
        bool on = false;
        double now = 0.0, step = 0.0;                   // seconds the game's animations have run, and the last of them
        // The thread that draws.
        Seen drawing{};
        std::vector<Seen> seen;
        std::vector<std::unique_ptr<Person>> people;
        // By skeleton, made anew before every advance and only read during it.
        static constexpr uint32_t kSlots = 1024;
        struct Slot
        {
            const uint8_t* skeleton;
            Person* person;
        } slots[kSlots] = {};
        uint32_t used = 0;
        double logs = 0.0;
    } g;

    uint32_t slotOf(const uint8_t* skeleton) { return (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(skeleton)) * 2654435761u) >> 22; }

    Person* find(const uint8_t* skeleton)
    {
        if (!g.used || !skeleton)
        {
            return nullptr;
        }
        for (uint32_t i = slotOf(skeleton);; i = (i + 1) & (g.kSlots - 1))
        {
            if (g.slots[i].skeleton == skeleton || !g.slots[i].skeleton)
            {
                return g.slots[i].person;
            }
        }
    }

    const char* nameOf(const uint8_t* bone)
    {
        const auto* of = field<const uint8_t*>(bone, OneBone::of);
        const char* name = of ? field<const char*>(of, 8) : nullptr;
        return name ? name : "";
    }

    // Finds a person's bones, and whether they hang together as those of the game's people do and are where the pose says: once, right after a pose
    // that was left alone.
    void learn(Person& p, uint8_t* skeleton)
    {
        p.asked = true;
        p.fits = false;
        p.count = field<uint32_t>(skeleton, Skeleton::boneCount);
        auto* bones = field<uint8_t*>(skeleton, Skeleton::bones);
        if (!bones || p.count < 20 || p.count > 400)
        {
            return;
        }
        std::fill(std::begin(p.which), std::end(p.which), static_cast<int16_t>(-1));
        int fingers[2][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}};
        for (uint32_t i = 0; i < p.count; ++i)
        {
            const char* name = nameOf(bones + i * OneBone::size);
            if (std::strncmp(name, "Bip01", 5) != 0)
            {
                continue;
            }
            for (int b = 0; b < kBones; ++b)
            {
                if (std::strcmp(name, kNames[b]) == 0)
                {
                    p.which[b] = static_cast<int16_t>(i);
                }
            }
            if (std::strlen(name) == 15 && std::strncmp(name + 7, " Finger", 7) == 0 && (name[6] == 'L' || name[6] == 'R') && name[14] >= '1' && name[14] <= '4')
            {
                fingers[name[6] == 'R'][name[14] - '1'] = static_cast<int>(i);
            }
        }
        const auto bone = [&](int b) { return p.which[b] < 0 ? nullptr : bones + p.which[b] * OneBone::size; };
        for (int b = 0; b < kBones; ++b)
        {
            if (p.which[b] < 0 && !optional(b))
            {
                return;
            }
            p.is[b] = bone(b) ? field<const void*>(bone(b), OneBone::of) : nullptr;
        }
        const int last = p.which[kSpine3] >= 0 ? kSpine3 : p.which[kSpine2] >= 0 ? kSpine2 : kSpine1;
        const int hangs[kBones] = {-1, kBip, kPelvis, kSpine, kSpine1, p.which[kSpine2] >= 0 ? kSpine2 : kSpine1, last,
            p.which[kNeck1] >= 0 ? kNeck1 : kNeck, kNeck, kShoulder, kUpperArm, kForearm, kNeck, kShoulderR, kUpperArmR, kForearmR,
            kSpine, kThigh, kCalf, kSpine, kThighR, kCalfR, kNeck};
        const auto place = [&](int b) { return field<Vec>(bone(b), OneBone::world + 16); };
        for (int b = 1; b < kBones; ++b)
        {
            const uint8_t* own = bone(b);
            if (!own)
            {
                continue;
            }
            const uint8_t* on = field<const uint8_t*>(own, OneBone::parent);
            if (on != bone(hangs[b]))
            {
                return;
            }
            const Local local = field<Local>(own, OneBone::local);
            const Quat turned = field<Quat>(on, OneBone::world);
            const Vec off = field<Vec>(on, OneBone::world + 16) + unit(turned) * local.t - place(b);
            if (length(off) > 0.05f)
            {
                return;
            }
        }
        const auto apart = [&](int a, int b) { return length(place(a) - place(b)); };
        p.body = {};
        p.body.size = (apart(kThigh, kCalf) + apart(kCalf, kFoot) + apart(kPelvis, kNeck) + apart(kNeck, kHead)) / 58.2f;
        for (const uint8_t* on = field<const uint8_t*>(bone(kBip), OneBone::parent); on && on != bones; on = field<const uint8_t*>(on, OneBone::parent))
        {
            p.body.above = unit(mirrored(field<Local>(on, OneBone::local).q) * p.body.above);
        }
        p.body.hands = in(kAtEase, p.type) || p.fishes;
        for (int s = 0; s < 2 && p.body.hands; ++s)
        {
            // The game's people have four fingers beside the thumb, some of the heroes fewer.
            Vec at[4], sum;
            int there = 0;
            for (int f = 0; f < 4; ++f)
            {
                const uint8_t* own = fingers[s][f] < 0 ? nullptr : bones + fingers[s][f] * OneBone::size;
                if (own && field<const uint8_t*>(own, OneBone::parent) == bone(kHand + 4 * s))
                {
                    at[there] = mirrored(field<Local>(own, OneBone::local).t);
                    sum = sum + at[there++];
                }
            }
            p.body.hands = there >= (p.fishes ? 2 : 4);
            if (p.body.hands)
            {
                p.body.fingers[s] = sum * (1.0f / static_cast<float>(there));
                const Vec along = unit(p.body.fingers[s]), side = at[0] - at[there - 1];
                p.body.palm[s] = cross(along, unit(side - along * dot(side, along))) * (s == 0 ? 1.0f : -1.0f);
            }
        }
        p.who = {p.id, in(kChildren, p.type) ? Kind::Child : in(kWomen, p.type) ? Kind::Woman : Kind::Man};
        p.fits = p.body.size > 0.3f && p.body.size < 2.0f;
    }

    // With a long weapon in hand the heroes of the game look about them all the time, and turn hips and all. Who fishes stays where he is in that, and what
    // is seen of him is his own (game/fishing_moves.h).
    double still(Person& p, uint8_t* control, double at)
    {
        const uint32_t animation = field<uint32_t>(control, Control::animation);
        if (p.fishes && p.stays != animation && p.alone == animation && g.now - p.since > 0.3)
        {
            p.stays = animation;
            p.stayed = at;
        }
        if (p.stays != animation)
        {
            return at;
        }
        if (p.fishes)
        {
            p.behind = at - p.stayed;
            return p.stayed;
        }
        const double lasts = std::max((*reinterpret_cast<const DurationFn* const*>(control))[Control::durationSlot](control), 0.01);
        if (p.breathed != g.now)
        {
            p.breathed = g.now;
            p.behind = std::remainder(p.behind, lasts) * std::exp(-5.0 * g.step);
        }
        if (std::abs(p.behind) < 0.004)
        {
            p.stays = 0;
            return at;
        }
        const double there = std::fmod(at - p.behind, lasts);
        return there < 0.0 ? there + lasts : there;
    }

    // Where in its breath somebody is, instead of where the game has it (`at`); `step`: how far the game's goes on.
    double breath(Person& p, uint8_t* control, double step, double at, float weight)
    {
        const uint32_t animation = field<uint32_t>(control, Control::animation);
        if (weight >= 0.95f && p.alone != animation)
        {
            p.alone = animation;
            p.since = g.now;
        }
        if (p.fishes || p.stays)
        {
            return still(p, control, at);
        }
        // What it does is known from when it was drawn last, so whoever sets off still stands for a frame, and out of sight for as long as it
        // stays there. Its run must not be taken for the way it stands: it would run as slowly as it breathes, for good (a player's companion slid
        // after him over the grass, 30/12/2026). Hence the second it has to have been at it, and what moves it is no breath.
        if (p.breathes != animation && (p.stood < 1.0 || weight < 0.95f || g.now - p.since < kAlone))
        {
            return at;
        }
        if (p.breathes == animation && p.alone == animation && p.went > kStill)
        {
            p.breathes = 0;
            return at;
        }
        if (!Config::render.idlers)
        {
            p.breathes = 0;
            return at;
        }
        const double lasts = (*reinterpret_cast<const DurationFn* const*>(control))[Control::durationSlot](control);
        if (p.breathes != animation)
        {
            // It has done nothing else for a while: this is how it stands. Long ones are at their ease already.
            if (lasts < 0.6 || lasts > 2.2)
            {
                return at;
            }
            p.breathes = animation;
            p.breath = at;
            p.stretch = p.who.chance(61) * lasts;
        }
        if (p.breathed != g.now)
        {
            p.breathed = g.now;
            const double seconds = step > 0.0 ? g.step : 0.0, catches = std::min(p.stretch, seconds * 0.35);
            p.stretch -= catches;
            p.breath = std::fmod(p.breath + seconds * lasts / p.who.between(60, 0, 3.0f, 3.9f) + catches, lasts);
        }
        return p.breath;
    }

    void __fastcall hookSample(uint8_t* control, void* edx, double from, double to, double at, float weight)
    {
        if (Person* p = find(field<const uint8_t*>(control, Control::skeleton)))
        {
            at = breath(*p, control, to - from, at, weight);
        }
        g_origSample(control, edx, from, to, at, weight);
    }
}

Idlers::Posing::Posing(uint8_t* skeleton)
{
    if (!g.used)
    {
        return;
    }
    Person* p = find(skeleton);
    if (!p)
    {
        // What hangs on somebody is in its hands, as far as we know.
        const auto* bearer = field<const uint8_t*>(skeleton, Skeleton::parent);
        if (Person* by = bearer ? find(bearer) : nullptr)
        {
            by->held.store(g.now, std::memory_order_relaxed);
        }
        return;
    }
    m_who = p;
    m_skeleton = skeleton;
    auto* bones = field<uint8_t*>(skeleton, Skeleton::bones);
    if (!p->fits || p->much <= 0.0f || !bones || field<uint32_t>(skeleton, Skeleton::boneCount) != p->count)
    {
        return;
    }
    Local now[kBones];
    Local* ptrs[kBones] = {};
    for (int b = 0; b < kBones; ++b)
    {
        if (p->which[b] < 0)
        {
            continue;
        }
        const uint8_t* bone = bones + p->which[b] * OneBone::size;
        if (field<const void*>(bone, OneBone::of) != p->is[b])
        {
            return;     // another skeleton, where that one was
        }
        m_were[b] = field<Local>(bone, OneBone::local);
        now[b] = mirrored(m_were[b]);
        now[b].q = unit(now[b].q);
        ptrs[b] = &now[b];
    }
    Pose pose = p->fishes ? p->holds : p->who.at(g.now);
    if (pose.ahead)
    {
        // From the world to the axes of the model, which the first of its bones has put where it stands.
        const Vec there = mirrored(unit(field<Quat>(bones, OneBone::world)).back() * (about(Vec{0.0f, 0.0f, 1.0f}, pose.front) * Vec{1.0f, 0.0f, 0.0f}));
        pose.front = 57.2957795f * std::atan2(there.y, there.x);
    }
    pose.hand[0].much *= p->free;
    pose.hand[1].much *= p->free;
    Local* const(&all)[kBones] = ptrs;
    apply(all, p->body, pose, smooth(p->much));
    m_bones = bones;
    for (int b = 0; b < kBones; ++b)
    {
        if (p->which[b] >= 0)
        {
            const Local as = mirrored(now[b]);
            std::memcpy(bones + p->which[b] * OneBone::size + OneBone::local, &as, sizeof(Local));
        }
    }
}

Idlers::Posing::~Posing()
{
    auto* p = static_cast<Person*>(m_who);
    if (m_bones)
    {
        for (int b = 0; b < kBones; ++b)
        {
            if (p->which[b] >= 0)
            {
                std::memcpy(m_bones + p->which[b] * OneBone::size + OneBone::local, &m_were[b], sizeof(Local));
            }
        }
    }
    else if (p && !p->asked)
    {
        learn(*p, m_skeleton);
        if (Config::debug.d3dStats)
        {
            LOG("Idlers: person {} kind {}: {} bones, {}, size {:.2f}, hands {}", p->id, p->type, p->count, p->fits ? "it fits" : "left alone", p->body.size, p->body.hands);
        }
    }
}

void Idlers::install()
{
    if (!Config::render.asyncAnimation)
    {
        return;
    }
    const uintptr_t sample = GrannyMesh::find("Idlers", "Granny's animation control sampling",
        "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 50 56 8B F1 8B 46 68 8A 40 6C 84 C0", 0);
    g.on = sample && Patch::hook(g_origSample, sample, &hookSample, "granny animation control sampling");
}

bool Idlers::grip(Vec& at)
{
    const auto it = std::ranges::find_if(g.people, [](const auto& p) { return p->fishes && p->fits && p->body.hands; });
    if (it == g.people.end())
    {
        return false;
    }
    const Person& p = **it;
    const auto* bones = field<const uint8_t*>(p.skeleton, Skeleton::bones);
    if (p.much <= 0.0f || !bones || field<uint32_t>(p.skeleton, Skeleton::boneCount) != p.count)
    {
        return false;
    }
    const uint8_t* const hand = bones + p.which[kHandR] * OneBone::size;
    at = field<Vec>(hand, OneBone::world + 16) + unit(field<Quat>(hand, OneBone::world)) * mirrored(p.body.fingers[1] * 0.75f + p.body.palm[1] * (0.7f * p.body.size));
    return true;
}

void Idlers::drawn(const Sacred::cObject* object)
{
    g.drawing.id = 0;
    if (g.on && object && object->type <= Variety::kLastCreature && (in(kMoves, object->type) || Angler::who() == object->id))
    {
        g.drawing = {object->id, object->type, field<uint32_t>(object, 0x64), object->x, object->y, nullptr};
    }
}

void Idlers::noted(const uint8_t* skeleton)
{
    // Its own is the one that hangs on no other: whoever rides, a weapon and a shield do.
    if (g.drawing.id && skeleton && !field<const uint8_t*>(skeleton, Skeleton::parent))
    {
        g.drawing.skeleton = skeleton;
        g.seen.push_back(g.drawing);
        g.drawing.id = 0;
    }
}

void Idlers::before(double seconds)
{
    if (!g.on)
    {
        return;
    }
    // After a long one (a saved game, a place read from the disk) nobody stands as before.
    g.step = std::clamp(seconds, 0.0, 0.25);
    const float step = static_cast<float>(g.step);
    g.now += seconds;
    for (const Seen& s : g.seen)
    {
        const auto it = std::ranges::find_if(g.people, [&](const auto& p) { return p->id == s.id; });
        Person& p = it != g.people.end() ? **it : *g.people.emplace_back(std::make_unique<Person>());
        if (p.skeleton != s.skeleton || p.type != s.type)
        {
            p.asked = p.fits = false;
            p.much = p.free = 0.0f;
            p.breathes = p.alone = 0;
        }
        if (p.x != s.x || p.y != s.y)
        {
            p.x = s.x;
            p.y = s.y;
            p.moved = g.now;
        }
        p.id = s.id;
        p.type = s.type;
        p.does = s.does;
        p.skeleton = s.skeleton;
        p.seen = g.now;
    }
    g.seen.clear();
    std::erase_if(g.people, [](const auto& p) { return g.now - p->seen > kForgotten; });
    if (g.used)
    {
        std::fill(std::begin(g.slots), std::end(g.slots), decltype(g)::Slot{});
        g.used = 0;
    }
    for (const auto& own : g.people)
    {
        Person& p = *own;
        const bool fishes = Angler::who() == p.id;
        if (fishes)
        {
            p.asked = p.asked && p.fishes;      // his hands are asked for now
            p.fishes = true;
            p.holds = Angler::pose();
        }
        const bool stands = p.fishes ? fishes && g.now - p.seen < kOutOfSight
            : p.does <= 1 && g.now - p.seen < kOutOfSight && g.now - p.moved > kStill && Config::render.idlers;                 // 0: nothing yet
        p.stood = stands ? p.stood + step : 0.0;
        p.went = stands ? 0.0 : p.went + step;
        p.much = std::clamp(p.much + (stands ? step / (p.fishes ? kTakes : kComes) : -step / kGoes), 0.0f, 1.0f);
        const bool empty = p.fishes || g.now - p.held.load(std::memory_order_relaxed) > 1.0;
        p.free = p.fishes ? 1.0f : std::clamp(p.free + (stands && empty ? step / kComes : -step / kGoes), 0.0f, 1.0f);
        p.fishes = p.fishes && (fishes || p.much > 0.0f);
        if (g.used < g.kSlots / 2)
        {
            uint32_t i = slotOf(p.skeleton);
            while (g.slots[i].skeleton && g.slots[i].skeleton != p.skeleton)
            {
                i = (i + 1) & (g.kSlots - 1);
            }
            g.used += g.slots[i].skeleton ? 0 : 1;
            g.slots[i] = {p.skeleton, &p};
        }
    }
    if (Config::debug.d3dStats && g.now > g.logs)
    {
        g.logs = g.now + 10.0;
        const auto many = [](auto which) { return std::ranges::count_if(g.people, [&](const auto& p) { return which(*p); }); };
        LOG("Idlers: {} people in sight, {} stand about, {} of them have their hands free; {} left alone", g.people.size(),
            many([](const Person& p) { return p.fits && p.much > 0.0f; }), many([](const Person& p) { return p.fits && p.body.hands && p.free > 0.0f; }),
            many([](const Person& p) { return p.asked && !p.fits; }));
    }
}
