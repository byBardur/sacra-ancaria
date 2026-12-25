#include "footprints.h"
#include "ddrawrhi/luce.h"
#include "render/smoke.h"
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

    constexpr int kLimbs = 6;           // the legs, left and right, then the arms: four-legged ones walk on them too; the beetle has two more
    using Names = const char* const[kLimbs];
    constexpr Names kAnkle = {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand", nullptr, nullptr};
    constexpr Names kTip = {"Bip01 L Toe0", "Bip01 R Toe0", "Bip01 L Finger0", "Bip01 R Finger0", nullptr, nullptr};
    // The beetle's knees and ankles (personaggi/bestie/scarabronzo.py): its foot is a sixth of the shin, and lies beyond the ankle.
    constexpr Names kKnee = {"Bip01 L Calf", "Bip01 R Calf", "Bip01 L Forearm", "Bip01 R Forearm", "Bip01 Tail1", "Bip01 Tail3"};
    constexpr Names kShin = {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand", "Bip01 L Toe0", "Bip01 R Toe0"};
    constexpr float kClaw = 0.17f;
    enum class Legs { Seen, Two, Six };
    // Mounts of ours: 201 the beetle, 107 the raven, whose hands are its wings.
    constexpr Legs legsOf(uint32_t type) { return type == 201 ? Legs::Six : type == 107 ? Legs::Two : Legs::Seen; }

    // granny.dll's skeleton (docs/RE_NOTES.md, Character skinning): how many bones, 300 bytes each; of a bone its name and its place in the
    // models' space, as the last pose left it.
    namespace Bones
    {
        constexpr size_t count = 0x10, list = 0x18, bytes = 0x12C, place = 0xFC;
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
        int ankle[kLimbs] = {-1, -1, -1, -1, -1, -1}, tip[kLimbs] = {-1, -1, -1, -1, -1, -1}, head = -1;
        bool walks = false;             // it has two feet
        Legs legs = Legs::Seen;
    };

    struct Pose
    {
        float ankle[kLimbs][3], tip[kLimbs][3];
        bool has[kLimbs];
        float head[3];
        bool hasHead = false;
    };

    bool same(const uint8_t* bone, const char* name)
    {
        const char* n = name ? Bones::name(bone) : nullptr;
        return n && std::strcmp(n, name) == 0;
    }

    // Which bones the skeleton walks on. False: nothing to be read there.
    bool look(const uint8_t* skeleton, Rig& rig)
    {
        const Names& ankles = rig.legs == Legs::Six ? kKnee : kAnkle;
        const Names& tips = rig.legs == Legs::Six ? kShin : kTip;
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
                for (int l = 0; l < kLimbs; ++l)
                {
                    if (rig.ankle[l] < 0 && same(bone, ankles[l]))
                    {
                        rig.ankle[l] = static_cast<int>(i);
                    }
                    if (rig.tip[l] < 0 && same(bone, tips[l]))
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
        const Names& ankles = rig.legs == Legs::Six ? kKnee : kAnkle;
        const Names& tips = rig.legs == Legs::Six ? kShin : kTip;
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
                if (!same(ankle, ankles[l]) || !same(tip, tips[l]))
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
    };

    struct Trodden
    {
        float x, y, dirX, dirY, halfLength, halfWidth, deep, round;
        double since;                   // the clock below
    };

    constexpr size_t kMost = 6144;      // in the whole world; the oldest go first
    constexpr float kLift = 0.40f, kLand = 0.18f;

    struct State
    {
        bool snow = false, cold = false, dust = false, drawing = false, found = false;
        bool held = false;              // the prints were put there (add): they stay
        uint32_t frame = 0, id = 0, logged = 0;
        Legs legs = Legs::Seen;         // of the one that is drawn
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
        for (int l = 2; l < 4 && g.legs == Legs::Seen; ++l)
        {
            const float far_ = std::hypot(p.tip[l][0] - p.ankle[l][0], p.tip[l][1] - p.ankle[l][1], p.tip[l][2] - p.ankle[l][2]);
            if (!p.has[l] || p.tip[l][2] - place.ground >= 2.5f * far_ + 2.0f)
            {
                return false;
            }
        }
        return g.legs == Legs::Seen;
    }

    void tread(const Trodden& t)
    {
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

void Footprints::frame(bool snow, bool cold, bool dust, float wet, float passed, float fills)
{
    g.snow = snow && Config::render.footprints;
    g.cold = cold;
    g.dust = dust;
    g.wet = wet;
    g.drawing = g.found = false;
    ++g.frame;
    if (!(passed >= 0.0f) || passed > 5.0f)     // a game was loaded, or the light was off for a while
    {
        if (!g.held)
        {
            g.prints.clear();
            g.next = 0;
        }
        g.walkers.clear();
        passed = 0.0f;
    }
    g.passed = passed;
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
    g.drawing = (g.snow || g.cold || g.dust) && id != 0;
    g.found = false;
    g.id = id;
    g.legs = legsOf(type);
}

void Footprints::posed(const void* skeleton)
{
    if (!g.drawing || g.found || !skeleton)
    {
        return;
    }
    const auto* s = static_cast<const uint8_t*>(skeleton);
    Rig& rig = g.rigs[skeleton];
    if (rig.count && rig.legs == g.legs && read(s, rig, g.pose))
    {
        g.found = rig.walks;
        return;
    }
    rig = Rig();
    rig.legs = g.legs;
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
    g.legs = Legs::Seen;
    g.found = true;
}

bool Footprints::found()
{
    return g.drawing && g.found;
}

bool Footprints::mouth(const Place& place, Smoke::Mouth& out)
{
    const Pose& p = g.pose;
    if (!g.cold || g.legs == Legs::Six || !p.hasHead || !p.has[0] || !p.has[1])
    {
        return false;
    }
    float dx = 0.0f, dy = 0.0f, foot = 0.0f;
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

void Footprints::end(const Place& place, float takes, float painted)
{
    g.drawing = g.found = false;
    if (!g.snow && !g.dust)
    {
        return;
    }
    Walker& w = g.walkers[g.id];
    const bool again = w.known && g.frame - w.frame <= 2;
    w.frame = g.frame;
    w.known = true;
    // On the ground straight below a point of the models' space, in the world's pixels.
    const auto below = [&](const float (&p)[3], float& x, float& y) {
        x = static_cast<float>(place.left + static_cast<double>(p[0]) * place.across);
        y = static_cast<float>(place.top + static_cast<double>(p[1]) * place.down - static_cast<double>(place.ground) * place.up);
    };
    const bool onSix = g.legs == Legs::Six, onFour = !onSix && fourLegged(place);
    // A dragon, a great demon: feet longer than anybody else's (a horse's reach 35, theirs 60), with claws.
    const auto foot = [&place](int l)
    {
        const float (&a)[3] = g.pose.ankle[l];
        const float (&t)[3] = g.pose.tip[l];
        return g.pose.has[l] ? place.across * std::hypot(t[0] - a[0], t[1] - a[1], t[2] - a[2]) : 0.0f;
    };
    const bool claws = !onSix && std::max(foot(0), foot(1)) > 48.0f;
    for (int l = 0; l < (onSix ? 6 : onFour ? 4 : 2); ++l)
    {
        const float (&a)[3] = g.pose.ankle[l];
        const float (&t)[3] = g.pose.tip[l];
        if (!g.pose.has[l])
        {
            continue;
        }
        const float size = place.across * std::hypot(t[0] - a[0], t[1] - a[1], t[2] - a[2]) * (onSix ? kClaw : 1.0f);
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
        limb.since += g.passed;
        limb.low = std::min(limb.low + (high - limb.low) * std::min(g.passed / 3.0f, 1.0f), high);
        limb.high = std::max(limb.high + (high - limb.high) * std::min(g.passed / 1.5f, 1.0f), high);
        w.hoofs = l == 0 ? limb.low * place.across > 0.2f * size * place.up : w.hoofs;
        const float swing = limb.high - limb.low;
        if (swing > 0.22f * size && high > limb.low + kLift * swing)
        {
            limb.lifted = true;
            limb.stands = -1.0f;
        }
        else if (limb.lifted && high < limb.low + kLand * swing)
        {
            limb.lifted = false;
            limb.stands = 0.0f;
        }
        if (limb.stands < 0.0f)
        {
            continue;
        }
        limb.stands += g.passed;
        if (limb.stands < 0.04f)
        {
            continue;
        }
        limb.stands = -1.0f;
        float ax, ay, tx, ty;
        below(a, ax, ay);
        below(t, tx, ty);
        // Who rides has its feet in the air, however they swing.
        if (limb.low > (onSix ? 2.8f * size : std::max(1.4f * size, 5.0f)) || std::hypot(tx - limb.x, ty - limb.y) < 0.6f * size)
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
        if (g.dust)
        {
            using Of = Smoke::Kick::Of;
            const Of of = std::max(takes, painted) > 0.25f ? Of::Snow : g.wet > 0.35f ? Of::Water : Of::Dust;
            const float much = of == Of::Water ? std::min(1.6f * g.wet, 1.0f) : of == Of::Dust ? 1.0f - 2.4f * g.wet : 1.0f;
            Smoke::kicks({tx, ty, wentX / went, wentY / went, size, much * std::clamp((speed - 110.0f) / 190.0f, 0.0f, 1.0f), of});
        }
        float dx = tx - ax, dy = (ty - ay) * flat;
        const float far_ = std::max(std::hypot(dx, dy), 1e-3f);
        dx /= far_;
        dy /= far_;
        const float ahead = onSix ? size : onFour ? 0.0f : -0.35f * size;
        if (g.snow)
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
            tread({tx + dx * ahead, ty + dy * ahead / flat, dx, dy, longer, wider, std::clamp(std::max(takes, 2.5f * painted), 0.0f, 1.0f), claws ? 2.0f : onFour ? 1.0f : 0.0f, g.filled});
        }
        if (g.logged < 24 && (Config::debug.d3dStats || Config::debug.menuTour))
        {
            ++g.logged;
            LOG("Footprints: object {} at ({:.1f}, {:.1f}), limb {} at ({:+.1f}, {:+.1f}), foot {:.1f} long, goes {:.1f} to {:.1f} high, {:.0f} a second{}", g.id, place.x, place.y, l,
                tx - place.x, ty - place.y, size, limb.low, limb.high, speed, onSix ? ", on six" : claws ? ", with claws" : onFour ? ", on four" : "");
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
    if (g.prints.empty() || !(view.cover > 0.0f || view.painted > 0.02f) || !Config::render.footprints)
    {
        return;
    }
    for (size_t i = g.prints.size(); i-- > 0 && g.shown.size() < DDrawRhi::Luce::kPrints;)
    {
        const Trodden& t = g.prints[(g.next + i) % g.prints.size()];        // the newest first
        const float left = 1.0f - static_cast<float>(g.filled - t.since);
        if (!(left > 0.02f))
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
}
