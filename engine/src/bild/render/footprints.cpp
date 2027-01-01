#include "footprints.h"
#include "ddrawrhi/luce.h"
#include "render/mounts.h"
#include "render/smoke.h"
#include "render/brush.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace
{
    using DDrawRhi::Luce::Print;

    constexpr int kLimbs = Mounts::kLimbs;      // the legs, left and right, then the arms: four-legged ones walk on them too; a beetle has two more
    using Names = const char* const[kLimbs];
    constexpr Names kAnkle = {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand", nullptr, nullptr};
    constexpr Names kTip = {"Bip01 L Toe0", "Bip01 R Toe0", "Bip01 L Finger0", "Bip01 R Finger0", nullptr, nullptr};
    // The mounts of ours have bones of their own for them (mounts.h), and a jaw.
    const char* ankleOf(const Mounts::Kind* kind, int l) { return kind ? kind->ankle[l] : kAnkle[l]; }
    const char* tipOf(const Mounts::Kind* kind, int l) { return kind ? kind->tip[l] : kTip[l]; }
    constexpr const char* kJaw = "Bip01 Ponytail1";

    // granny.dll's skeleton (docs/RE_NOTES.md, Character skinning): how many bones, 300 bytes each; of a bone its name, and how it lies in the
    // models' space as the last pose left it: its three axes and its place, four numbers each.
    namespace Bones
    {
        constexpr size_t count = 0x10, list = 0x18, bytes = 0x12C, axes = 0xCC, place = 0xFC;
        const char* name(const uint8_t* bone)
        {
            const uint8_t* s = *reinterpret_cast<const uint8_t* const*>(bone);
            return s ? *reinterpret_cast<const char* const*>(s + 8) : nullptr;
        }
    }

    struct Rig
    {
        const uint8_t* bones = nullptr;
        uint32_t count = 0;
        int ankle[kLimbs] = {-1, -1, -1, -1, -1, -1}, tip[kLimbs] = {-1, -1, -1, -1, -1, -1}, head = -1, jaw = -1;
        bool walks = false;             // it has two feet
        const Mounts::Kind* kind = nullptr;     // one of the mounts of ours
    };

    struct Pose
    {
        float ankle[kLimbs][3], tip[kLimbs][3];
        bool has[kLimbs];
        float head[3], jaw[3];
        float headAxes[3][4], jawAxes[3][4];
        bool hasHead = false, hasJaw = false;
    };

    bool same(const uint8_t* bone, const char* name)
    {
        const char* n = name ? Bones::name(bone) : nullptr;
        return n && std::strcmp(n, name) == 0;
    }

    // Which bones the skeleton walks on. False: nothing to be read there.
    bool look(const uint8_t* skeleton, Rig& rig)
    {
        __try
        {
            rig.count = *reinterpret_cast<const uint32_t*>(skeleton + Bones::count);
            rig.bones = *reinterpret_cast<const uint8_t* const*>(skeleton + Bones::list);
            if (!rig.bones || rig.count > 512)
            {
                rig.count = 0;
                return false;
            }
            for (uint32_t i = 0; i < rig.count; ++i)
            {
                const uint8_t* bone = rig.bones + i * Bones::bytes;
                rig.head = rig.head < 0 && same(bone, "Bip01 Head") ? static_cast<int>(i) : rig.head;
                rig.jaw = rig.kind && rig.jaw < 0 && same(bone, kJaw) ? static_cast<int>(i) : rig.jaw;
                for (int l = 0; l < kLimbs; ++l)
                {
                    if (rig.ankle[l] < 0 && same(bone, ankleOf(rig.kind, l)))
                    {
                        rig.ankle[l] = static_cast<int>(i);
                    }
                    if (rig.tip[l] < 0 && same(bone, tipOf(rig.kind, l)))
                    {
                        rig.tip[l] = static_cast<int>(i);
                    }
                }
            }
            rig.walks = rig.ankle[0] >= 0 && rig.ankle[1] >= 0 && rig.tip[0] >= 0 && rig.tip[1] >= 0;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // The rig is still this skeleton's (another may have taken its memory), and where its feet are now.
    bool read(const uint8_t* skeleton, const Rig& rig, Pose& pose)
    {
        __try
        {
            if (*reinterpret_cast<const uint32_t*>(skeleton + Bones::count) != rig.count ||
                *reinterpret_cast<const uint8_t* const*>(skeleton + Bones::list) != rig.bones)
            {
                return false;
            }
            for (int l = 0; l < kLimbs && rig.walks; ++l)
            {
                pose.has[l] = rig.ankle[l] >= 0 && rig.tip[l] >= 0;
                if (!pose.has[l])
                {
                    continue;
                }
                const uint8_t* ankle = rig.bones + rig.ankle[l] * Bones::bytes;
                const uint8_t* tip = rig.bones + rig.tip[l] * Bones::bytes;
                if (!same(ankle, ankleOf(rig.kind, l)) || !same(tip, tipOf(rig.kind, l)))
                {
                    return false;
                }
                std::memcpy(pose.ankle[l], ankle + Bones::place, 12);
                std::memcpy(pose.tip[l], tip + Bones::place, 12);
            }
            pose.hasHead = rig.head >= 0;
            if (pose.hasHead)
            {
                std::memcpy(pose.head, rig.bones + rig.head * Bones::bytes + Bones::place, 12);
            }
            pose.hasJaw = pose.hasHead && rig.jaw >= 0;
            if (pose.hasJaw)
            {
                const uint8_t* jaw = rig.bones + rig.jaw * Bones::bytes;
                std::memcpy(pose.jaw, jaw + Bones::place, 12);
                std::memcpy(pose.jawAxes, jaw + Bones::axes, sizeof(pose.jawAxes));
                std::memcpy(pose.headAxes, rig.bones + rig.head * Bones::bytes + Bones::axes, sizeof(pose.headAxes));
            }
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // A foot on its way: how low and how high it goes, and since when it stands.
    struct Limb
    {
        float low = 0.0f, high = 0.0f, stands = -1.0f, since = 0.0f;    // the last print
        float x = 0.0f, y = 0.0f;       // its last print
        bool lifted = false;
    };
    struct Walker
    {
        uint32_t frame = 0;
        bool known = false;
        bool hoofs = false;             // it stands on the tips of its hind legs' last bones, high over the ground
        Limb limb[kLimbs];
        // One of the mounts of ours:
        double x = 0.0, y = 0.0;        // where it was,
        float speed = 0.0f;             // how fast it goes, the world's pixels a second across,
        float still = 0.0f;             // for how long its bones have not moved: the game stands still
        float posed[kLimbs + 1][3] = {};        // ... since these: its tips, its head
        bool gapes = false;             // its mouth is open
    };

    struct Trodden
    {
        float x, y, dirX, dirY, halfLength, halfWidth, deep, round;
        double since;                   // the clock below
        bool sand = false;              // no snow lay there
    };

    constexpr size_t kMost = 6144;      // in the whole world; the oldest go first
    constexpr float kLift = 0.40f, kLand = 0.18f;

    struct State
    {
        bool snow = false, cold = false, dust = false, sand = false, drawing = false, found = false;
        bool held = false;              // the prints were put there (add): they stay
        uint32_t frame = 0, id = 0, type = 0, logged = 0, told = 0;
        double clock = 0.0;             // the seconds that passed
        const Mounts::Kind* kind = nullptr;     // of the one that is drawn, when it is a mount of ours
        float passed = 0.0f, wet = 0.0f;
        double filled = 0.0;            // goes on by 1 while the snow fills a print
        Pose pose;
        std::unordered_map<const void*, Rig> rigs;
        std::unordered_map<uint32_t, Walker> walkers;
        std::vector<Trodden> prints;
        size_t next = 0;
        std::vector<Print> shown;
    } g;

    // Its hands are on the ground too.
    bool fourLegged(const Footprints::Place& place)
    {
        const Pose& p = g.pose;
        for (int l = 2; l < 4; ++l)
        {
            const float far_ = std::hypot(p.tip[l][0] - p.ankle[l][0], p.tip[l][1] - p.ankle[l][1], p.tip[l][2] - p.ankle[l][2]);
            if (!p.has[l] || p.tip[l][2] - place.ground >= 2.5f * far_ + 2.0f)
            {
                return false;
            }
        }
        return true;
    }

    // Which way one of the mounts of ours looks, in the ground's plane: from its hind legs to its front ones, on two legs as its feet do.
    bool heading(const Mounts::Kind& kind, float& dx, float& dy)
    {
        const Pose& p = g.pose;
        dx = dy = 0.0f;
        for (int l = 0; l < 2; ++l)
        {
            const float (&to)[3] = kind.legs > 2 ? p.ankle[l + 2] : p.tip[l];
            dx += to[0] - p.ankle[l][0];
            dy += to[1] - p.ankle[l][1];
        }
        const float far_ = std::hypot(dx, dy);
        dx /= std::max(far_, 1e-3f);
        dy /= std::max(far_, 1e-3f);
        return far_ > 0.5f && far_ < 1000.0f;
    }

    // How far its jaw is open, degrees; below 0: nothing to be read there.
    float gapes(const Mounts::Kind& kind)
    {
        const Pose& p = g.pose;
        if (!p.hasJaw)
        {
            return -1.0f;
        }
        // The axes are as long as the beast is scaled.
        const auto dot = [](const float (&a)[4], const float (&b)[4]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
        float jaw[3], head[3];
        for (int i = 0; i < 3; ++i)
        {
            jaw[i] = std::sqrt(dot(p.jawAxes[i], p.jawAxes[i]));
            head[i] = std::sqrt(dot(p.headAxes[i], p.headAxes[i]));
            if (!(jaw[i] > 0.01f && jaw[i] < 100.0f) || !(head[i] > 0.01f && head[i] < 100.0f))
            {
                return -1.0f;
            }
        }
        const auto turned = [&](int j, int h) { return dot(p.jawAxes[j], p.headAxes[h]) / (jaw[j] * head[h]); };
        const float shut = kind.shut * 0.01745329f, c = std::cos(shut), s = std::sin(shut);
        const float trace = c * (turned(0, 0) + turned(1, 1)) + s * (turned(0, 1) - turned(1, 0)) + turned(2, 2);
        return 57.29578f * std::acos(std::clamp(0.5f * (trace - 1.0f), -1.0f, 1.0f));
    }

    // A limb goes on by this frame's time, its tip so high over the ground. True: it comes down now. Less than `least` is no step.
    bool comesDown(Limb& limb, float high, float least)
    {
        limb.since += g.passed;
        limb.low = std::min(limb.low + (high - limb.low) * std::min(g.passed / 3.0f, 1.0f), high);
        limb.high = std::max(limb.high + (high - limb.high) * std::min(g.passed / 1.5f, 1.0f), high);
        const float swing = limb.high - limb.low;
        if (swing > least && high > limb.low + kLift * swing)
        {
            limb.lifted = true;
            limb.stands = -1.0f;
        }
        else if (limb.lifted && high < limb.low + kLand * swing)
        {
            limb.lifted = false;
            limb.stands = 0.0f;
            return true;
        }
        return false;
    }

    // ... and it has stood there for a moment: now it leaves its print.
    bool stands(Limb& limb)
    {
        if (limb.stands < 0.0f || (limb.stands += g.passed) < 0.04f)
        {
            return false;
        }
        limb.stands = -1.0f;
        return true;
    }

    // How white the ground is there, 0..1, as the light shows it (luce.hlsl, imbiancaTerra): of the snow that melts nothing is to be seen any more where a third of it is
    // left, neither on a road nor in the grass.
    float white(float takes, float painted)
    {
        const auto smooth = [](float from, float to, float x) { const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
        return std::max(smooth(0.34f, 0.66f, takes), smooth(0.20f, 0.45f, painted));
    }

    // Snow, mud or dust from under a foot that long, that came so far since it stood last. What has just been under snow is damp: no dust there.
    void throwsUp(float x, float y, float wentX, float wentY, float speed, float size, float takes, float painted)
    {
        using Of = Smoke::Kick::Of;
        const float went = std::max(std::hypot(wentX, wentY), 1e-3f), snow = white(takes, painted), damp = std::max(2.4f * g.wet, 4.0f * takes);
        const Of of = snow > 0.20f ? Of::Snow : g.wet > 0.35f ? Of::Water : Of::Dust;
        const float much = of == Of::Water ? std::min(1.6f * g.wet, 1.0f) : of == Of::Dust ? 1.0f - damp : snow;
        Smoke::kicks({x, y, wentX / went, wentY / went, size, much * std::clamp((speed - 110.0f) / 190.0f, 0.0f, 1.0f), of});
    }

    void tread(const Trodden& t)
    {
        const float looks = std::hypot(t.dirX, t.dirY);
        if (!(looks > 0.5f && looks < 2.0f) || !(t.halfLength > 0.0f && t.halfWidth > 0.0f))
        {
            return;
        }
        // Whoever treads where a foot like it has been treads that print anew: beasts that fight on one spot leave a trodden
        // place, not a heap of rings.
        const float near_ = 0.55f * t.halfWidth;
        for (Trodden& o : g.prints)
        {
            const float dx = o.x - t.x, dy = 2.2f * (o.y - t.y);
            if (dx * dx + dy * dy < near_ * near_ && o.round == t.round && std::abs(o.halfLength - t.halfLength) < 0.3f * t.halfLength)
            {
                o = t;
                return;
            }
        }
        if (g.prints.size() < kMost)
        {
            g.prints.push_back(t);
            return;
        }
        g.prints[g.next] = t;
        g.next = (g.next + 1) % kMost;
    }
}

void Footprints::frame(bool snow, bool cold, bool dust, bool sand, float wet, float passed, float fills, bool anew)
{
    g.snow = snow && Config::render.footprints;
    g.cold = cold;
    g.dust = dust;
    g.sand = sand && Config::render.footprints;
    g.wet = wet;
    g.drawing = g.found = false;
    ++g.frame;
    if (anew && !g.held)
    {
        g.prints.clear();
        g.next = 0;
    }
    if (anew || !(passed >= 0.0f) || passed > 5.0f)     // ... or the map was open, or the light was off for a while: nobody has walked on
    {
        g.walkers.clear();
        passed = 0.0f;
    }
    g.passed = passed;
    g.clock += passed;
    g.filled += static_cast<double>(passed) * fills;
    if (g.frame % 4096 == 0)
    {
        std::erase_if(g.walkers, [](const auto& one) { return g.frame - one.second.frame > 4096; });
        if (g.rigs.size() > 4096)
        {
            g.rigs.clear();
        }
    }
}

void Footprints::begin(uint32_t id, uint32_t type)
{
    g.type = type;
    g.kind = Mounts::of(type);
    g.drawing = (Config::debug.feet || g.snow || g.sand || g.cold || g.dust || Config::render.brush || (g.kind && Mounts::heard())) && id != 0;
    g.found = false;
    g.id = id;
}

void Footprints::posed(const void* skeleton)
{
    if (!g.drawing || g.found || !skeleton)
    {
        return;
    }
    const auto* s = static_cast<const uint8_t*>(skeleton);
    Rig& rig = g.rigs[skeleton];
    if (rig.count && rig.kind == g.kind && read(s, rig, g.pose))
    {
        g.found = rig.walks;
        return;
    }
    rig = Rig();
    rig.kind = g.kind;
    g.found = look(s, rig) && rig.walks && read(s, rig, g.pose);
}

void Footprints::posed(const float (&marks)[5][3])
{
    if (!g.drawing || g.found)
    {
        return;
    }
    g.pose = Pose();
    for (int l = 0; l < 2; ++l)
    {
        std::memcpy(g.pose.ankle[l], marks[2 * l], 12);
        std::memcpy(g.pose.tip[l], marks[2 * l + 1], 12);
        g.pose.has[l] = true;
    }
    std::memcpy(g.pose.head, marks[4], 12);
    g.pose.hasHead = true;
    g.kind = nullptr;
    g.found = true;
}

bool Footprints::found()
{
    return g.drawing && g.found;
}

bool Footprints::mouth(const Place& place, Smoke::Mouth& out)
{
    const Pose& p = g.pose;
    if (!g.cold || !p.hasHead || !p.has[0] || !p.has[1])
    {
        return false;
    }
    float dx = 0.0f, dy = 0.0f, foot = 0.0f;
    if (g.kind)
    {
        const float (&muzzle)[2] = g.kind->muzzle;
        if (!p.hasJaw || !(muzzle[0] > 0.0f) || !heading(*g.kind, dx, dy))
        {
            return false;
        }
        const double y = place.top + static_cast<double>(p.jaw[1] + dy * muzzle[0]) * place.down;
        out.x = place.left + static_cast<double>(p.jaw[0] + dx * muzzle[0]) * place.across;
        out.y = y - static_cast<double>(p.jaw[2] + muzzle[1]) * place.up;
        out.row = y - static_cast<double>(place.ground) * place.up;
        out.dirX = dx;
        out.dirY = dy;
        out.size = (g.kind->legs > 2 ? 17.0f : 10.0f) * place.across;
        return std::hypot(out.x - place.x, out.row - place.y) < 600.0;
    }
    for (int l = 0; l < 2; ++l)
    {
        dx += p.tip[l][0] - p.ankle[l][0];
        dy += p.tip[l][1] - p.ankle[l][1];
        foot += 0.5f * std::hypot(p.tip[l][0] - p.ankle[l][0], p.tip[l][1] - p.ankle[l][1], p.tip[l][2] - p.ankle[l][2]);
    }
    const float far_ = std::hypot(dx, dy), high = p.head[2] - place.ground;
    const bool onFour = fourLegged(place);
    if (!(foot > 0.3f) || !(foot < 100.0f) || !(far_ > 0.1f * foot) || !(high > (onFour ? 1.5f : 3.0f) * foot) || !(high < 60.0f * foot))
    {
        return false;
    }
    dx /= far_;
    dy /= far_;
    const float ahead = (onFour ? 1.8f : 0.55f) * foot;
    const double y = place.top + static_cast<double>(p.head[1] + dy * ahead) * place.down;
    out.x = place.left + static_cast<double>(p.head[0] + dx * ahead) * place.across;
    out.y = y - static_cast<double>(p.head[2] + 0.12f * foot) * place.up;
    out.row = y - static_cast<double>(place.ground) * place.up;
    out.dirX = dx;
    out.dirY = dy;
    out.size = foot * place.across;
    return std::hypot(out.x - place.x, out.row - place.y) < 600.0;
}

namespace
{
    // One of the mounts of ours: its legs are those Mounts tells of, and what they do is heard as well as seen.
    // How deep a foot goes in there, 0..1.
    float deep(const Footprints::Place& place, float takes, float painted)
    {
        return std::clamp(std::max({takes, 2.5f * painted, g.sand ? place.sand : 0.0f}), 0.0f, 1.0f);
    }

    void mount(const Footprints::Place& place, Walker& w, bool again, float takes, float painted)
    {
        const Mounts::Kind& kind = *g.kind;
        const Pose& p = g.pose;
        const float flat = place.across / std::max(place.down, 0.01f);     // the ground lies flat: down the screen it is that much shorter
        const int limbs = kind.wings ? kind.legs + 2 : kind.legs;
        float x[kLimbs], y[kLimbs], high[kLimbs], dx, dy;                  // its tips: the ground below them in the world's pixels, how high over it
        for (int l = 0; l < limbs; ++l)
        {
            x[l] = static_cast<float>(place.left + static_cast<double>(p.tip[l][0]) * place.across);
            y[l] = static_cast<float>(place.top + static_cast<double>(p.tip[l][1]) * place.down - static_cast<double>(place.ground) * place.up);
            high[l] = p.tip[l][2] - place.ground;
            if (!p.has[l] || !(std::abs(high[l]) < 1000.0f) || std::hypot(x[l] - place.x, y[l] - place.y) > 600.0)
            {
                w.known = false;
                return;
            }
        }
        if (!heading(kind, dx, dy))
        {
            return;
        }
        // The game stands still, a menu is open: the same bones, frame after frame.
        const bool same = std::memcmp(w.posed, p.tip, sizeof(p.tip[0]) * limbs) == 0 && std::memcmp(w.posed[kLimbs], p.head, sizeof(p.head)) == 0;
        std::memcpy(w.posed, p.tip, sizeof(p.tip[0]) * limbs);
        std::memcpy(w.posed[kLimbs], p.head, sizeof(p.head));
        w.still = same ? w.still + g.passed : 0.0f;
        if (!again)
        {
            w.speed = 0.0f;
            w.still = 1.0f;
            w.gapes = true;         // whatever it was about to say, it has said
        }
        else if (g.passed > 0.0f)
        {
            const float now = static_cast<float>(std::hypot(place.x - w.x, 2.0 * (place.y - w.y))) / g.passed;
            w.speed += (std::min(now, 1500.0f) - w.speed) * std::min(g.passed / 0.2f, 1.0f);
        }
        w.x = place.x;
        w.y = place.y;
        const Mounts::Beast beast{&kind, g.id, static_cast<float>(place.x), static_cast<float>(place.y), w.speed > 40.0f};
        const float strong = std::clamp((w.speed - 120.0f) / 200.0f, 0.0f, 1.0f), snow = white(takes, painted);
        const bool flies = kind.flies > 0.0f && std::min(high[2], high[3]) > kind.flies;
        if (w.still < 0.2f)
        {
            Mounts::seen(beast);
            if (flies)
            {
                Mounts::flies(beast);
            }
        }
        if (g.told < 12 && (Config::debug.d3dStats || Config::debug.menuTour))
        {
            ++g.told;
            LOG("Footprints: {} {} at ({:.1f}, {:.1f}) looks to ({:+.2f}, {:+.2f}), {:.0f} a second, tips {:.1f} {:.1f} {:.1f} {:.1f} high, mouth {:.1f} open", kind.name, g.id, place.x, place.y,
                dx, dy, w.speed, high[0], high[1], limbs > 2 ? high[2] : 0.0f, limbs > 3 ? high[3] : 0.0f, gapes(kind));
        }
        if (const float open = gapes(kind); open >= 0.0f)
        {
            if (!w.gapes && open > kind.gapes)
            {
                Mounts::gapes(beast);
            }
            w.gapes = open > (w.gapes ? 0.5f * kind.gapes : kind.gapes);
        }
        if (kind.wings)
        {
            // Both beat together. They are heard as they come down, from a sixth of the way on.
            Limb& wing = w.limb[2];
            const float hands = 0.5f * (high[2] + high[3]);
            if (!again)
            {
                wing = Limb();
                wing.low = wing.high = hands;
            }
            wing.low = std::min(wing.low + (hands - wing.low) * std::min(g.passed / 3.0f, 1.0f), hands);
            wing.high = std::max(wing.high + (hands - wing.high) * std::min(g.passed / 1.5f, 1.0f), hands);
            const float swing = wing.high - wing.low;
            if (swing > 30.0f && hands > wing.low + 0.92f * swing)
            {
                wing.lifted = true;
            }
            else if (wing.lifted && hands < wing.low + 0.85f * swing)
            {
                wing.lifted = false;
                Mounts::beats(beast);
            }
        }
        for (int l = 0; l < kind.legs; ++l)
        {
            Limb& limb = w.limb[l];
            if (!again)
            {
                limb = Limb();
                limb.low = limb.high = high[l];
                limb.x = x[l];
                limb.y = y[l];
                continue;
            }
            const bool down = !flies && high[l] < kind.tall;
            if (comesDown(limb, high[l], 2.5f) && down)
            {
                Mounts::lands(beast, x[l], y[l], strong, snow);
            }
            if (!stands(limb) || !down)
            {
                continue;
            }
            const Mounts::Sole& sole = l < 2 ? kind.behind : kind.before;
            const float wentX = x[l] - limb.x, wentY = (y[l] - limb.y) * flat, went = std::hypot(wentX, wentY), speed = went / std::max(limb.since, 0.08f);
            if (went < sole.halfLength * place.across)
            {
                continue;
            }
            limb.x = x[l];
            limb.y = y[l];
            limb.since = 0.0f;
            if (g.dust && !place.roofed)
            {
                throwsUp(x[l], y[l], wentX, wentY, speed, std::clamp(3.0f * sole.halfLength * place.across, 14.0f, 48.0f), takes, painted);
            }
            const bool sand = g.sand && place.sand > 0.0f;
            if ((g.snow || sand) && !place.roofed && kind.print >= 0.0f)
            {
                // To its left is (dy, -dx) here, where y goes down; which side this leg is on, the other one of its pair tells.
                const float side = (x[l] - x[l ^ 1]) * dy - (y[l] - y[l ^ 1]) * flat * dx > 0.0f ? 1.0f : -1.0f;
                const float ax = (dx * sole.ahead + side * dy * sole.out) * place.across, ay = (dy * sole.ahead - side * dx * sole.out) * place.across;
                tread({x[l] + ax, y[l] + ay / flat, dx, dy, sole.halfLength * place.across, sole.halfWidth * place.across,
                    deep(place, takes, painted), kind.print, g.filled, sand && std::max(takes, painted) < 0.05f});
            }
        }
    }
}

namespace
{
    // [Debug] Feet: one line of numbers for each that is drawn.
    void note(const Footprints::Place& place)
    {
        static FILE* file = nullptr;
        static bool tried = false;
        if (!tried)
        {
            tried = true;
            CreateDirectoryW(L"Capture", nullptr);
            _wfopen_s(&file, L"Capture\\feet.bin", L"wb");
        }
        if (!file)
        {
            return;
        }
        float line[30] = {static_cast<float>(g.frame), static_cast<float>(g.id & 0xFFFFF), static_cast<float>(g.type), static_cast<float>(g.clock), static_cast<float>(place.x), static_cast<float>(place.y)};
        for (int l = 0; l < 4; ++l)
        {
            for (int k = 0; k < 2 && g.pose.has[l]; ++k)
            {
                const float (&at)[3] = k ? g.pose.tip[l] : g.pose.ankle[l];
                float* const to = line + 6 + (2 * l + k) * 3;
                to[0] = static_cast<float>(place.left + static_cast<double>(at[0]) * place.across - place.x);
                to[1] = static_cast<float>(place.top + static_cast<double>(at[1]) * place.down - static_cast<double>(place.ground) * place.up - place.y);
                to[2] = (at[2] - place.ground) * static_cast<float>(place.up);
            }
        }
        fwrite(line, sizeof(line), 1, file);
    }
}

void Footprints::end(const Place& place, float takes, float painted)
{
    g.drawing = g.found = false;
    if (Config::debug.feet)
    {
        note(place);
    }
    if (!place.roofed)
    {
        // Where its feet are on the picture: on a hill that is higher than where the game says it is.
        double x = 0.0, y = 0.0;
        int feet = 0;
        for (int l = 0; l < 4; ++l)
        {
            if (g.pose.has[l])
            {
                x += place.left + static_cast<double>(g.pose.ankle[l][0]) * place.across;
                y += place.top + static_cast<double>(g.pose.ankle[l][1]) * place.down - static_cast<double>(place.ground) * place.up;
                ++feet;
            }
        }
        if (feet && std::hypot(x / feet - place.x, y / feet - place.y) < 600.0)
        {
            Brush::passes(g.id, x / feet, y / feet);
        }
    }
    if (place.roofed)
    {
        takes = painted = 0.0f;
    }
    const bool sand = g.sand && !place.roofed && place.sand > 0.0f;
    if (!g.snow && !g.dust && !sand && !(g.kind && Mounts::heard()))
    {
        return;
    }
    Walker& w = g.walkers[g.id];
    const bool again = w.known && g.frame - w.frame <= 2;
    w.frame = g.frame;
    w.known = true;
    if (g.kind)
    {
        mount(place, w, again, takes, painted);
        return;
    }
    // On the ground straight below a point of the models' space, in the world's pixels.
    const auto below = [&](const float (&p)[3], float& x, float& y) {
        x = static_cast<float>(place.left + static_cast<double>(p[0]) * place.across);
        y = static_cast<float>(place.top + static_cast<double>(p[1]) * place.down - static_cast<double>(place.ground) * place.up);
    };
    const bool onFour = fourLegged(place);
    // A dragon, a great demon: feet longer than anybody else's (a horse's reach 35, theirs 60), with claws.
    const auto foot = [&place](int l)
    {
        const float (&a)[3] = g.pose.ankle[l];
        const float (&t)[3] = g.pose.tip[l];
        return g.pose.has[l] ? place.across * std::hypot(t[0] - a[0], t[1] - a[1], t[2] - a[2]) : 0.0f;
    };
    const bool claws = std::max(foot(0), foot(1)) > 48.0f;
    for (int l = 0; l < (onFour ? 4 : 2); ++l)
    {
        const float (&a)[3] = g.pose.ankle[l];
        const float (&t)[3] = g.pose.tip[l];
        if (!g.pose.has[l])
        {
            continue;
        }
        const float size = foot(l);
        const float high = place.up * (t[2] - place.ground);
        if (!(size > 0.5f) || !(size < 200.0f) || !(std::abs(high) < 2000.0f))
        {
            continue;
        }
        Limb& limb = w.limb[l];
        if (!again)
        {
            limb = Limb();
            limb.low = limb.high = high;
            below(t, limb.x, limb.y);
            continue;
        }
        comesDown(limb, high, 0.22f * size);
        w.hoofs = l == 0 ? limb.low * place.across > 0.2f * size * place.up : w.hoofs;
        if (!stands(limb))
        {
            continue;
        }
        float ax, ay, tx, ty;
        below(a, ax, ay);
        below(t, tx, ty);
        // Who rides has its feet in the air, however they swing.
        if (limb.low > std::max(1.4f * size, 5.0f) || std::hypot(tx - limb.x, ty - limb.y) < 0.6f * size)
        {
            continue;
        }
        if (std::hypot(tx - place.x, ty - place.y) > 600.0)
        {
            continue;       // its bones are somewhere else than the game has it
        }
        // The ground lies flat: down the screen it is that much shorter.
        const float flat = place.across / std::max(place.down, 0.01f);
        const float wentX = tx - limb.x, wentY = (ty - limb.y) * flat, went = std::hypot(wentX, wentY), speed = went / std::max(limb.since, 0.08f);
        limb.x = tx;
        limb.y = ty;
        limb.since = 0.0f;
        if (g.dust && !place.roofed)
        {
            throwsUp(tx, ty, wentX, wentY, speed, size, takes, painted);
        }
        float dx = tx - ax, dy = (ty - ay) * flat, far_ = std::hypot(dx, dy);
        // The bones of a paw may stand straight up (a hare's do) and point nowhere: then it looks where it goes. A print without a
        // direction would be everywhere at once and fill its squares of the picture.
        const bool upright = !(far_ > 0.1f * size);
        if (upright)
        {
            dx = wentX;
            dy = wentY;
            far_ = went;
        }
        dx /= std::max(far_, 1e-3f);
        dy /= std::max(far_, 1e-3f);
        const float ahead = onFour ? 0.0f : -0.35f * size;
        if ((g.snow || sand) && !place.roofed)
        {
            // How long the print is, how wide, from the models' own soles: a shoe or a bare foot is 0.8 of these bones on either side of
            // the middle. On four legs they reach from the ankle down to the last joint, which stands as high as the hoof under it:
            // a hoof is a little wider than it is high, a paw a third of the bones.
            float longer = 0.98f * size, wider = 0.46f * size;
            if (claws)
            {
                longer = 0.95f * size;
                wider = 0.72f * size;
            }
            else if (onFour)
            {
                const float hoof = limb.low / std::max(place.up, 0.01f) * place.across;
                longer = w.hoofs ? std::clamp(0.62f * hoof, 0.21f * size, 0.34f * size) : 0.33f * size;
                wider = 0.86f * longer;
            }
            tread({tx + dx * ahead, ty + dy * ahead / flat, dx, dy, longer, wider, deep(place, takes, painted), claws ? 2.0f : onFour ? 1.0f : 0.0f, g.filled,
                sand && std::max(takes, painted) < 0.05f});
        }
        if ((g.logged < 24 || (upright && g.logged < 60)) && (Config::debug.d3dStats || Config::debug.menuTour))
        {
            ++g.logged;
            LOG("Footprints: object {} at ({:.1f}, {:.1f}), limb {} at ({:+.1f}, {:+.1f}), foot {:.1f} long, goes {:.1f} to {:.1f} high, {:.0f} a second{}{}", g.id, place.x, place.y, l,
                tx - place.x, ty - place.y, size, limb.low, limb.high, speed, claws ? ", with claws" : onFour ? ", on four" : "", upright ? ", upright" : "");
        }
    }
}

void Footprints::add(float x, float y, float dirX, float dirY, float halfLength, float halfWidth, float deep, float round)
{
    g.held = true;
    tread({x, y, dirX, dirY, halfLength, halfWidth, deep, round, g.filled});
}

void Footprints::gather(DDrawRhi::Luce::View& view, float width, float height)
{
    g.shown.clear();
    view.print = nullptr;
    view.prints = 0;
    // Where no snow lies those in the sand show.
    const bool snow = view.cover > 0.0f || view.painted > 0.02f;
    view.sand = view.dungeon ? 0.0f : 1.0f - std::min(50.0f * view.painted, 1.0f);
    if (g.prints.empty() || !(snow || view.sand > 0.0f) || !Config::render.footprints)
    {
        view.sand = 0.0f;
        return;
    }
    for (size_t i = g.prints.size(); i-- > 0 && g.shown.size() < DDrawRhi::Luce::kPrints;)
    {
        const Trodden& t = g.prints[(g.next + i) % g.prints.size()];        // the newest first
        const float left = 1.0f - static_cast<float>(g.filled - t.since);
        if (!(left > 0.02f) || !(snow || t.sand))
        {
            continue;
        }
        const float x = static_cast<float>((t.x - view.cornerX) * view.art), y = static_cast<float>((t.y - view.cornerY) * view.art);
        const float reach = 1.8f * std::max(t.halfLength, t.halfWidth) * view.art;
        if (x < -reach || y < -reach || x > width + reach || y > height + reach)
        {
            continue;
        }
        // Filling up, it gets shallow and its edges wide.
        const float deep = t.deep * std::min(left * 1.6f, 1.0f);
        g.shown.push_back({x, y, t.dirX, t.dirY, t.halfLength * view.art, t.halfWidth * view.art, deep, t.round});
    }
    view.print = g.shown.data();
    view.prints = static_cast<uint32_t>(g.shown.size());
    view.sand = view.prints ? view.sand : 0.0f;
}
