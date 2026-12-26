// The way up to the saddles of our mounts, and down (saddle.h).
#include "pch.h"
#include "render/saddle.h"
#include "log.h"
#include "patch.h"
#include "render/gpu_skin.h"
#include "render/mounts.h"
#include "render/variety.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

namespace
{
    using namespace Sacred;

    // What a creature does (its animation's number, +0x64): it climbs, rides, gets off, is thrown off, rides.
    enum : uint32_t { kClimbs = 165, kRides, kGetsOff, kFalls, kRidesToo };

    // Where a horse that stands has its saddle ("horse_bone"), in its own axes: what those two movements were made for.
    constexpr float kHorse[3] = {-4.7f, 0.0f, 61.4f};
    // The hips' height over the ground, the models' units: up to the first it still stands, from the second on it sits.
    constexpr float kStands = 44.0f, kSits = 60.0f;

    using IndexFn = int(__stdcall*)(void* scene, void* sequence, const char* name, uint32_t* index);
    using StateFn = int(__stdcall*)(void* scene, void* sequence, uint32_t index, uint32_t what, void* state);
    using PositionFn = int(__stdcall*)(void* scene, void* sequence, const float* position);
    IndexFn g_index = nullptr;
    StateFn g_state = nullptr;
    PositionFn g_position = nullptr;

    // What GrannyGetBoneState gives: the bone in the models' space as the last pose left it, or, of the root, where the game has put it.
    enum : uint32_t { kPlace = 1, kAxes = 2, kOwn = 0x100 };
    struct State
    {
        uint8_t _00[0x20];
        float place[3];
        float axes[3][3];
        uint8_t _50[0x100 - 0x50];      // it writes 0xDC bytes
    };

    struct Handle
    {
        void* scene = nullptr;
        void* sequence = nullptr;
    };

    struct Climber
    {
        uint32_t id = 0, mount = 0;
        uint64_t seen = 0;
        float shift[3] = {};            // how far it was moved in the pose that is drawn
        float saddle[3] = {};           // how far from a horse's its mount's saddle is
        uint32_t does = 0;
        Handle handle;                  // for the next pose
        uint32_t root = 0;
        bool moves = false;
        bool begins = false;            // the frame it begins to climb, get off or fall
    };

    struct
    {
        std::vector<Climber> all;       // the thread that draws; the one that poses only while the other waits for it
        uint32_t logged = 0;
    } g;

    template <class T>
    T at(const cObject* object, size_t offset)
    {
        T t;
        std::memcpy(&t, reinterpret_cast<const uint8_t*>(object) + offset, sizeof(t));
        return t;
    }

    Handle handleOf(const cObject* object) { return {at<void*>(object, 0x40), at<void*>(object, 0x44)}; }

    bool bone(const Handle& of, const char* name, uint32_t what, State& state, uint32_t* index = nullptr)
    {
        uint32_t i = 0;
        if (!of.sequence || g_index(of.scene, of.sequence, name, &i) != 0 || g_state(of.scene, of.sequence, i, what, &state) != 0)
        {
            return false;
        }
        if (index)
        {
            *index = i;
        }
        return true;
    }

    // How far the climber is to be moved now. Off a beast that falls it falls from where the saddle was.
    bool way(Climber& c, const cObject* object, const cObject* mount, uint32_t does, float (&out)[3])
    {
        // The game has it hang on the saddle already (its place is the saddle's then), a frame before it says that it rides.
        if (std::abs(at<float>(object, 0x7C)) + std::abs(at<float>(object, 0x80)) < 1.0f)
        {
            return false;
        }
        State hips, saddle, stands, root;
        const Handle own = handleOf(object), under = handleOf(mount);
        if (!bone(own, "Bip01", kPlace, hips) || !bone(under, "horse_bone", kPlace, saddle) || !bone(under, "__Root", kPlace | kAxes, stands) ||
            !bone(own, "__Root", kPlace | kOwn, root, &c.root))
        {
            return false;
        }
        const float ground = at<float>(object, 0x84), high = hips.place[2] - c.shift[2] - ground;
        // Getting off, it sits at first: its last pose is still that of a rider.
        const float t = does != kClimbs && c.does != does ? 1.0f : std::clamp((high - kStands) / (kSits - kStands), 0.0f, 1.0f), up = t * t * (3.0f - 2.0f * t);
        for (int i = 0; i < 3; ++i)
        {
            float horse = stands.place[i];
            for (int k = 0; k < 3; ++k)
            {
                horse += kHorse[k] * stands.axes[k][i];
            }
            c.saddle[i] = does == kFalls && c.does == kFalls ? c.saddle[i] : saddle.place[i] - horse;
            out[i] = up * c.saddle[i];
        }
        if ((Config::debug.d3dStats || Config::debug.menuTour) && g.logged < 2400)
        {
            ++g.logged;
            LOG("Saddle: {} {} high {:.1f} up {:.2f} | hips {:.1f} {:.1f} {:.1f} | saddle {:.1f} {:.1f} {:.1f} | mount {:.1f} {:.1f} {:.1f}, ahead {:.2f} {:.2f} {:.2f}, left {:.2f} {:.2f} | root {:.1f} {:.1f} {:.1f}, object {:.1f} {:.1f} {:.1f} | moved {:.1f} {:.1f} {:.1f}",
                does, c.id, high, up, hips.place[0], hips.place[1], hips.place[2], saddle.place[0], saddle.place[1], saddle.place[2],
                stands.place[0], stands.place[1], stands.place[2], stands.axes[0][0], stands.axes[0][1], stands.axes[0][2], stands.axes[1][0], stands.axes[1][1],
                root.place[0], root.place[1], root.place[2], at<float>(object, 0x7C), at<float>(object, 0x80), ground, out[0], out[1], out[2]);
        }
        const float far_ = std::abs(out[0]) + std::abs(out[1]) + std::abs(out[2]);
        return far_ > 0.01f && far_ < 400.0f;
    }
}

void Saddle::drawn(const cObject* object)
{
    if (!g_position || object->type > Variety::kLastCreature)
    {
        return;
    }
    const uint32_t does = at<uint32_t>(object, 0x64), mount = at<uint32_t>(object, 0x104);
    if (does < kClimbs || does > kRidesToo || !mount)
    {
        return;
    }
    cObjectManager* objects = cObjectManager::instance();
    const cObject* under = objects ? objects->object(mount) : nullptr;
    if (!under || !Mounts::of(under->type))
    {
        return;
    }
    const uint64_t now = GetTickCount64();
    const auto it = std::ranges::find(g.all, object->id, &Climber::id);
    Climber& c = it != g.all.end() ? *it : g.all.emplace_back();
    c.id = object->id;
    c.mount = mount;
    c.seen = now;
}

void Saddle::before()
{
    if (g.all.empty())
    {
        return;
    }
    const uint64_t now = GetTickCount64();
    std::erase_if(g.all, [now](const Climber& c) { return now - c.seen > 500; });
    cObjectManager* objects = Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
    for (Climber& c : g.all)
    {
        const cObject* object = objects ? objects->object(c.id) : nullptr;
        const uint32_t does = object ? at<uint32_t>(object, 0x64) : 0;
        const cObject* mount = does == kClimbs || does == kGetsOff || does == kFalls ? objects->object(at<uint32_t>(object, 0x104)) : nullptr;
        float shift[3] = {};
        c.moves = mount && Mounts::of(mount->type) && way(c, object, mount, does, shift);
        c.begins = c.moves && c.does != does;
        c.does = does;
        if (c.moves)
        {
            c.handle = handleOf(object);
        }
        for (int i = 0; i < 3; ++i)
        {
            c.shift[i] = c.moves ? shift[i] : 0.0f;
        }
    }
}

void Saddle::move(bool there)
{
    // While it rides another skeleton is drawn, on the mount's bone: its own, which was not drawn lately, must not wait
    // for the draw to be posed, when it is no longer moved.
    GpuSkin::poseAll(there && std::ranges::any_of(g.all, &Climber::begins));
    for (const Climber& c : g.all)
    {
        State root;
        if (c.moves && g_state(c.handle.scene, c.handle.sequence, c.root, kPlace | kOwn, &root) == 0)
        {
            for (int i = 0; i < 3; ++i)
            {
                root.place[i] += there ? c.shift[i] : -c.shift[i];
            }
            g_position(c.handle.scene, c.handle.sequence, root.place);
        }
    }
}

void Saddle::install()
{
    if (!Config::render.mountSaddle)
    {
        return;
    }
    g_index = reinterpret_cast<IndexFn>(Patch::importTarget("granny.dll", "_GrannyGetBoneIndexFromName@16"));
    g_state = reinterpret_cast<StateFn>(Patch::importTarget("granny.dll", "_GrannyGetBoneState@20"));
    g_position = g_index && g_state ? reinterpret_cast<PositionFn>(Patch::importTarget("granny.dll", "_GrannySetSequencePosition@12")) : nullptr;
    if (!g_position)
    {
        LOG("Saddle: granny.dll's functions not found; the mounts are climbed as the game does it");
    }
}
