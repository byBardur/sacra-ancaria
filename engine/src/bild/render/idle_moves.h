#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// How somebody who stands and waits moves: the weight goes from one foot to the other and the feet stay where they are, a look to the side,
// a hand on the hip or in the hair. Nothing but arithmetic on the local places of the bones, for any body that has 3ds Max's Biped, as all the
// people of the game do (render/idlers.h puts it to use). The person looks along +x, its left is +y, up is +z; sizes are those of a man of 71.
namespace IdleMoves
{
    struct Vec
    {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        Vec operator+(const Vec& o) const { return {x + o.x, y + o.y, z + o.z}; }
        Vec operator-(const Vec& o) const { return {x - o.x, y - o.y, z - o.z}; }
        Vec operator*(float k) const { return {x * k, y * k, z * k}; }
    };
    inline float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    inline float length(const Vec& v) { return std::sqrt(dot(v, v)); }
    inline Vec unit(const Vec& v) { const float l = length(v); return l > 1e-6f ? v * (1.0f / l) : Vec{1.0f, 0.0f, 0.0f}; }

    struct Quat
    {
        float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
        // First o, then this one.
        Quat operator*(const Quat& o) const
        {
            return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w,
                w * o.w - x * o.x - y * o.y - z * o.z};
        }
        Vec operator*(const Vec& v) const
        {
            const Vec q{x, y, z}, t = cross(q, v) * 2.0f;
            return v + t * w + cross(q, t);
        }
        Quat back() const { return {-x, -y, -z, w}; }
    };
    inline Quat unit(const Quat& q)
    {
        const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return l > 1e-6f ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : Quat{};
    }
    // `degrees` about a unit axis.
    inline Quat about(const Vec& axis, float degrees)
    {
        const float half = degrees * 0.00872664626f, s = std::sin(half);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
    }
    // The shortest turn that takes `from` to `to`.
    inline Quat arc(const Vec& from, const Vec& to)
    {
        const Vec a = unit(from), b = unit(to), c = cross(a, b);
        const float k = dot(a, b);
        return k < -0.9999f ? Quat{} : unit(Quat{c.x, c.y, c.z, 1.0f + k});
    }
    inline Quat between(const Quat& a, Quat b, float much)
    {
        float k = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        if (k < 0.0f)
        {
            b = {-b.x, -b.y, -b.z, -b.w};
            k = -k;
        }
        float p = 1.0f - much, q = much;
        if (k < 0.9995f)
        {
            const float angle = std::acos(k), s = 1.0f / std::sin(angle);
            p = std::sin(angle * p) * s;
            q = std::sin(angle * q) * s;
        }
        return unit(Quat{a.x * p + b.x * q, a.y * p + b.y * q, a.z * p + b.z * q, a.w * p + b.w * q});
    }
    // The turn whose axes are these three (each at right angles to the others, right-handed).
    inline Quat axes(const Vec& a, const Vec& b, const Vec& c)
    {
        const float trace = a.x + b.y + c.z;
        Quat q;
        if (trace > 0.0f)
        {
            q = {b.z - c.y, c.x - a.z, a.y - b.x, 1.0f + trace};
        }
        else if (a.x > b.y && a.x > c.z)
        {
            q = {1.0f + a.x - b.y - c.z, b.x + a.y, c.x + a.z, b.z - c.y};
        }
        else if (b.y > c.z)
        {
            q = {b.x + a.y, 1.0f - a.x + b.y - c.z, c.y + b.z, c.x - a.z};
        }
        else
        {
            q = {c.x + a.z, c.y + b.z, 1.0f - a.x - b.y + c.z, a.y - b.x};
        }
        return unit(q);
    }

    // A bone's place in its parent's axes.
    struct Local
    {
        Vec t;
        Quat q;
    };
    // The game's pictures are left-handed, and so it turns round the y of every model it loads: what lies in its memory is a body as in a mirror, whose
    // elbows bend the other way too. The poses here are for the body as it was made, and it goes there and back through these. (Until 31/12/2026 it did
    // not: who was to have his hands before him had them behind his back, and who was to touch his chin his neck.)
    inline Vec mirrored(const Vec& v) { return {v.x, -v.y, v.z}; }
    inline Quat mirrored(const Quat& q) { return {-q.x, q.y, -q.z, q.w}; }
    inline Local mirrored(const Local& l) { return {mirrored(l.t), mirrored(l.q)}; }

    // Left before right, a hand's things one after the other. The thighs hang on the spine, the shoulders on the neck.
    enum Bone : uint8_t
    {
        kBip, kPelvis, kSpine, kSpine1, kSpine2, kSpine3, kNeck, kHead,
        kShoulder, kUpperArm, kForearm, kHand, kShoulderR, kUpperArmR, kForearmR, kHandR,
        kThigh, kCalf, kFoot, kThighR, kCalfR, kFootR,
        kNeck1,                                 // the dark elves' heads hang on a second one
        kBones
    };
    inline constexpr const char* kNames[kBones] = {"Bip01", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2", "Bip01 Spine3", "Bip01 Neck",
        "Bip01 Head", "Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand", "Bip01 R Clavicle", "Bip01 R UpperArm", "Bip01 R Forearm",
        "Bip01 R Hand", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 R Thigh", "Bip01 R Calf", "Bip01 R Foot",
        "Bip01 Neck1"};
    // The way a head looks, in its own axes.
    inline constexpr Vec kFace{0.0f, 1.0f, 0.0f};
    // Only these may be missing.
    inline constexpr bool optional(int bone) { return bone == kSpine2 || bone == kSpine3 || bone == kNeck1; }

    // What of a body never changes.
    struct Body
    {
        float size = 1.0f;                      // 1: a man of 71
        bool hands = false;                     // its hands are free, and have fingers
        Vec fingers[2];                         // in the hand's axes: to the middle of the knuckles
        Vec palm[2];                            // ... and out of the palm
        Quat above;                             // how what "Bip01" hangs on is turned
    };

    enum class Hand : uint8_t { Rests, Hip, Hair, Behind, Front, Chin, Holds };

    struct Pose
    {
        float sway = 0.0f;                      // the hips, over the left foot (+) or the right one
        float turn = 0.0f, bend = 0.0f;         // the trunk, degrees: to the left, forward
        float look = 0.0f, up = 0.0f, tilt = 0.0f;
        struct
        {
            Hand does = Hand::Rests;
            float much = 0.0f, stirs = 0.0f;
            Vec at, along, elbow;               // Holds: the palm, from the hips; where the fingers point; on which side the elbow is
        } hand[2];
        // He holds something before him: the trunk, the face and the hands go by `front`, where he is to look (degrees, in the axes of the model), and no
        // longer by how his hips happen to stand. With a long weapon they stand aslant, each hero's in a way of its own.
        bool ahead = false;
        float front = 0.0f;
    };

    inline float smooth(float x)
    {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);
    }
    // 0, up to 1 in `rise`, there for `hold`, back in `fall`.
    inline float bell(float t, float rise, float hold, float fall)
    {
        return smooth(t / rise) * (1.0f - smooth((t - rise - hold) / fall));
    }

    enum class Kind : uint8_t { Man, Woman, Child };

    // What somebody does at a time (seconds) follows from who it is: nothing to remember, and no two do the same.
    struct Somebody
    {
        uint32_t who = 0;
        Kind kind = Kind::Man;

        // 0..1
        float chance(uint32_t what, int32_t which = 0) const
        {
            uint32_t h = who * 2654435761u + what * 1013904223u + static_cast<uint32_t>(which) * 2246822519u + 374761393u;
            h = (h ^ (h >> 15)) * 2246822519u;
            h = (h ^ (h >> 13)) * 3266489917u;
            return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;
        }
        float between(uint32_t what, int32_t which, float from, float to) const { return from + (to - from) * chance(what, which); }

        Pose at(double seconds) const
        {
            constexpr double kTurn = 6.283185307179586;
            Pose p;
            const double t = seconds * (kind == Kind::Child ? 1.4 : 1.0);
            // Every so often: the how manyeth time, and how long ago it began (less than 0: it has not yet).
            const auto every = [&](uint32_t what, float least, float most, float late, int32_t& which)
            {
                const double period = between(what, 0, least, most), n = t / period + chance(what, 1);
                which = static_cast<int32_t>(std::floor(n));
                return static_cast<float>((n - which) * period) - late * chance(what + 1, which);
            };
            int32_t n = 0;
            // The weight.
            float since = every(10, 8.0f, 13.0f, 3.6f, n);
            const auto stands = [&](int32_t which) { return ((which & 1) != 0 ? 1.0f : -1.0f) * between(12, which, 0.45f, 1.1f); };
            p.sway = stands(n - 1) + (stands(n) - stands(n - 1)) * smooth(since / between(13, n, 1.5f, 2.3f));
            // A look.
            since = every(20, 6.8f, 10.2f, 1.4f, n);
            if (chance(22, n) < 0.8f)
            {
                const float rise = between(23, n, 0.6f, 0.95f), much = bell(since, rise, between(24, n, 0.7f, 2.6f), rise * 1.25f);
                const float to = between(25, n, 12.0f, 46.0f) * (chance(26, n) < 0.5f ? -1.0f : 1.0f) * much;
                p.turn = 0.28f * to;
                p.look = 0.72f * to;
                p.up = between(27, n, -8.0f, 6.0f) * much;
            }
            p.bend = 1.2f * static_cast<float>(std::sin(kTurn * (t / between(30, 0, 7.5f, 10.0f) + chance(30, 1))));
            p.tilt = 2.6f * static_cast<float>(std::sin(kTurn * (t / between(31, 0, 13.0f, 20.0f) + chance(31, 1))));
            // The hands.
            since = every(40, 12.5f, 18.0f, 1.6f, n);
            if (chance(42, n) < 0.66f)
            {
                const float r = chance(43, n);
                const Hand does = kind == Kind::Man ? (r < 0.16f ? Hand::Hair : r < 0.44f ? Hand::Hip : r < 0.68f ? Hand::Behind : r < 0.82f ? Hand::Front : Hand::Chin)
                    : (r < 0.32f ? Hand::Hair : r < 0.62f ? Hand::Hip : r < 0.92f ? Hand::Front : Hand::Behind);
                const bool face = does == Hand::Hair || does == Hand::Chin;     // the longer way
                const float hold = does == Hand::Hair ? between(44, n, 0.8f, 1.6f) : face ? between(44, n, 1.6f, 3.2f) : between(44, n, 2.8f, 5.4f);
                const float much = bell(since, between(45, n, 1.2f, 1.5f) + (face ? 0.4f : 0.0f), hold, between(46, n, 1.1f, 1.4f) + (face ? 0.4f : 0.0f));
                const bool both = does == Hand::Behind || does == Hand::Front;
                const int one = chance(47, n) < 0.5f ? 0 : 1;
                for (int side = 0; side < 2; ++side)
                {
                    if (both || side == one)
                    {
                        p.hand[side] = {does, much, does == Hand::Hair ? static_cast<float>(std::sin(kTurn * 1.5 * t)) : 0.0f};
                    }
                }
            }
            return p;
        }
    };

    // Two bones, from a to b to c: the turns of the first and then of the second that bring c to `to`, the joint between them on the side of `pole`.
    inline void reach(const Vec& a, const Vec& b, const Vec& c, const Vec& to, const Vec& pole, Quat& first, Quat& second)
    {
        const float l1 = length(b - a), l2 = length(c - b);
        const Vec way = to - a, u = unit(way);
        const float d = std::clamp(length(way), std::abs(l1 - l2) + 0.05f, l1 + l2 - 0.0001f);
        const Vec v = unit(pole - u * dot(pole, u));
        const float x = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d), y = std::sqrt(std::max(l1 * l1 - x * x, 0.0f));
        const Vec joint = u * x + v * y;
        first = arc(b - a, joint);
        second = arc(first * (c - b), u * d - joint);
    }
    // An arm of `l1` and `l2` from its shoulder at `a` to `to`, the elbow on the side of `pole`: how the upper arm is turned (in the world) and the
    // forearm (in the upper arm). In every body of the game both lie along their x, and the elbow is a hinge about z that bends the forearm to -y.
    // It never gets quite straight (next to that the elbow would jump at every breath) nor bends more than an elbow does.
    inline void arm(const Vec& a, float l1, float l2, const Vec& to, const Vec& pole, Quat& upper, Quat& fore)
    {
        const Vec way = to - a, u = unit(way);
        float d = length(way);
        const float most = (l1 + l2) * 0.90f, rest = (l1 + l2) * 0.07f;
        d = d > most ? most + rest * std::tanh((d - most) / rest) : d;
        d = std::max(d, std::sqrt(l1 * l1 + l2 * l2 - 1.64f * l1 * l2));
        const Vec v = unit(pole - u * dot(pole, u));
        const float x = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d), y = std::sqrt(std::max(l1 * l1 - x * x, 0.0f));
        const Vec along = unit(u * x + v * y), hinge = cross(u, v);
        upper = axes(along, cross(hinge, along), hinge);
        const float bend = std::acos(std::clamp((d * d - l1 * l1 - l2 * l2) / (2.0f * l1 * l2), -1.0f, 1.0f));
        fore = {0.0f, 0.0f, -std::sin(0.5f * bend), std::cos(0.5f * bend)};
    }

    // Puts a pose on the bones as the game's animation left them (`bone`, one for each of kNames, nullptr for one that is missing), as much as `much`.
    // Of somebody who does not stand, who sits or lies, only the head moves.
    inline void apply(Local* const (&bone)[kBones], const Body& body, const Pose& pose, float much)
    {
        constexpr Vec kX{1.0f, 0.0f, 0.0f}, kY{0.0f, 1.0f, 0.0f}, kZ{0.0f, 0.0f, 1.0f};
        // The place of a bone whose parent is at `at`, turned like `parent`.
        struct Place
        {
            Vec at;
            Quat q;
            Place then(const Local& l) const { return {at + q * l.t, q * l.q}; }
        };
        // Turns a bone, and all that hangs on it, about the axes of the world.
        const auto turn = [](Local& l, const Quat& parent, const Quat& by) { l.q = unit(parent.back() * by * parent * l.q); };
        // The axes are those of the hips, not of the model: some stand at an angle.
        const auto nearest = [](float degrees) { return degrees - 360.0f * std::round(degrees / 360.0f); };
        float front = 0.0f;                     // where he is to look, from there
        Place bip{{}, unit(body.above * bone[kBip]->q)};
        {
            const Place spine = bip.then(*bone[kPelvis]).then(*bone[kSpine]);
            const Vec left = spine.q * (bone[kThigh]->t - bone[kThighR]->t);
            const float stands = 57.2957795f * std::atan2(-left.x, left.y);
            bip.q = unit(about(kZ, -stands) * bip.q);
            front = pose.ahead ? nearest(pose.front - stands) : 0.0f;
        }
        // How far the trunk and the face are turned already.
        float chestIs = 0.0f, faceIs = 0.0f;
        if (pose.ahead)
        {
            Place on = bip.then(*bone[kPelvis]);
            for (int b = kSpine; b <= kSpine3; ++b)
            {
                on = bone[b] ? on.then(*bone[b]) : on;
            }
            on = on.then(*bone[kNeck]);
            const Vec across = on.then(*bone[kShoulder]).then(*bone[kUpperArm]).at - on.then(*bone[kShoulderR]).then(*bone[kUpperArmR]).at;
            chestIs = 57.2957795f * std::atan2(-across.x, across.y);
            const Vec looks = (bone[kNeck1] ? on.then(*bone[kNeck1]) : on).then(*bone[kHead]).q * kFace;
            faceIs = 57.2957795f * std::atan2(looks.y, looks.x);
        }
        const Quat fronts = about(kZ, front);

        // Where the feet are.
        Place foot[2];
        Vec knee[2];
        const float head = much;
        {
            const Place spine = bip.then(*bone[kPelvis]).then(*bone[kSpine]);
            Place thigh[2], calf[2];
            for (int s = 0; s < 2; ++s)
            {
                thigh[s] = spine.then(*bone[kThigh + 3 * s]), calf[s] = thigh[s].then(*bone[kCalf + 3 * s]);
                foot[s] = calf[s].then(*bone[kFoot + 3 * s]);
                const float high = (thigh[s].at.z - foot[s].at.z) / (length(bone[kCalf + 3 * s]->t) + length(bone[kFoot + 3 * s]->t));
                much = std::min(much, head * smooth((high - 0.72f) / 0.14f));
            }
            for (int s = 0; s < 2; ++s)
            {
                // Where the knee points; a leg that is as good as straight bends forward.
                const Vec leg = unit(foot[s].at - thigh[s].at), out = calf[s].at - thigh[s].at;
                knee[s] = out - leg * dot(out, leg);
                const float forward = much * (1.0f - smooth(length(knee[s]) / 1.5f));
                knee[s] = knee[s] * (1.0f - forward) + kX * forward;
            }
        }

        const float sway = pose.sway * much, look = (pose.look + (pose.ahead ? nearest(chestIs - faceIs) : 0.0f)) * head, bend = pose.bend * much;
        const float twist = (pose.turn + (pose.ahead ? std::clamp(nearest(front - chestIs), -75.0f, 75.0f) : 0.0f)) * much;
        bone[kPelvis]->t = bone[kPelvis]->t + bip.q.back() * (Vec{0.0f, sway, -(0.35f * much + 0.10f * std::abs(sway))} * body.size);
        turn(*bone[kPelvis], bip.q, about(kX, 1.7f * sway));
        Place at = bip.then(*bone[kPelvis]);
        const Place hips = at;
        const int spines = 2 + (bone[kSpine2] ? 1 : 0) + (bone[kSpine3] ? 1 : 0);
        const float share = 1.0f / static_cast<float>(spines);
        Place spine;
        for (int b = kSpine; b <= kSpine3; ++b)
        {
            if (!bone[b])
            {
                continue;
            }
            const float straight = b == kSpine ? -1.4f : b == (bone[kSpine2] ? kSpine2 : kSpine1) ? -1.0f : 0.0f;
            turn(*bone[b], at.q, about(fronts * kY, bend * share) * about(kZ, twist * share) * about(kX, straight * sway));
            at = at.then(*bone[b]);
            if (b == kSpine)
            {
                spine = at;
            }
        }
        turn(*bone[kNeck], at.q, about(kZ, look * 0.35f));
        const Place neck = at.then(*bone[kNeck]);
        const Place throat = bone[kNeck1] ? neck.then(*bone[kNeck1]) : neck;
        const Quat aside = about(kZ, look);
        turn(*bone[kHead], throat.q, about(aside * kX, pose.tilt * head) * about(aside * kY, -pose.up * head) * about(kZ, look * 0.65f));
        const Place face = throat.then(*bone[kHead]);

        // The legs: the feet stay.
        for (int s = 0; s < 2; ++s)
        {
            Local &thigh = *bone[kThigh + 3 * s], &calf = *bone[kCalf + 3 * s];
            const Place a = spine.then(thigh), b = a.then(calf), c = b.then(*bone[kFoot + 3 * s]);
            Quat first, second;
            reach(a.at, b.at, c.at, foot[s].at, knee[s], first, second);
            turn(thigh, spine.q, first);
            const Place upper = spine.then(thigh);
            turn(calf, upper.q, second);
            bone[kFoot + 3 * s]->q = unit(upper.then(calf).q.back() * foot[s].q);
        }

        // The hands. Where the chest looks, and from there the face.
        const Place shoulders[2] = {neck.then(*bone[kShoulder]).then(*bone[kUpperArm]), neck.then(*bone[kShoulderR]).then(*bone[kUpperArmR])};
        const Vec across = shoulders[0].at - shoulders[1].at;
        const float chestTurn = 57.2957795f * std::atan2(-across.x, across.y);
        const Quat chest = about(kZ, chestTurn), toFace = about(kZ, chestTurn + look * 0.65f);
        for (int s = 0; s < 2 && body.hands; ++s)
        {
            const auto& hand = pose.hand[s];
            const float part = hand.much * much;
            if (part <= 0.001f || hand.does == Hand::Rests)
            {
                continue;
            }
            const float l = s == 0 ? 1.0f : -1.0f;
            Vec palm, fingers, elbow;       // where to, which way the fingers point, which way the elbow
            switch (hand.does)
            {
            case Hand::Hip:
                palm = {1.6f, 5.4f * l, 3.4f}, fingers = {0.75f, -0.55f * l, -0.35f}, elbow = {-0.55f, l, 0.05f};
                break;
            case Hand::Behind:
                palm = {-6.8f, 0.9f * l, 3.2f + 0.5f * l}, fingers = {-0.1f, -l, -0.25f}, elbow = {-0.5f, l, 0.1f};
                break;
            case Hand::Front:
                palm = {7.4f + 0.8f * l, 0.8f * l, 3.4f + 0.4f * l}, fingers = {0.25f, -l, -0.25f}, elbow = {-0.45f, l, -0.3f};
                break;
            case Hand::Chin:
                palm = {4.9f, 1.5f * l, -1.9f}, fingers = {-0.1f, -0.8f * l, 0.5f}, elbow = {0.3f, 0.5f * l, -1.0f};
                break;
            case Hand::Holds:
                palm = fronts * hand.at, fingers = fronts * hand.along, elbow = fronts * hand.elbow;
                break;
            default:
                palm = {-0.6f + 0.35f * hand.stirs, 3.9f * l, 6.2f + 0.8f * hand.stirs}, fingers = {-0.15f, -0.6f * l, 0.8f}, elbow = {0.35f, l, -0.35f};
                break;
            }
            const bool up = hand.does == Hand::Hair || hand.does == Hand::Chin;
            if (up)
            {
                palm = toFace * palm, fingers = toFace * fingers, elbow = chest * elbow;
            }
            const Vec goal = (up ? face.at : hips.at) + palm * body.size;
            const Vec f = unit(fingers);
            const float out = length(body.fingers[s]) * 0.75f;
            const Vec fingersIn = unit(body.fingers[s]);
            const Place shoulder = neck.then(*bone[kShoulder + 4 * s]);
            Local &hangs = *bone[kUpperArm + 4 * s], &bends = *bone[kForearm + 4 * s];
            Local upper = hangs, fore = bends, wrist = *bone[kHand + 4 * s];
            const Vec a = shoulder.then(hangs).at;
            const float l1 = length(bends.t), l2 = length(wrist.t);
            for (int again = 0; again < 4; ++again)
            {
                const Quat before = shoulder.then(upper).then(fore).q * wrist.q;
                // First the arm with the hand as it hangs, then the hand turns as little as it must.
                const Quat turned = again == 0 ? before : unit(arc(before * fingersIn, f) * before);
                Quat world;
                arm(a, l1, l2, goal - turned * fingersIn * out - turned * body.palm[s] * (0.7f * body.size), elbow, world, fore.q);
                upper.q = unit(shoulder.q.back() * world);
                if (again != 0)
                {
                    wrist.q = unit((world * fore.q).back() * turned);
                }
            }
            if (up)
            {
                // The way there goes by the forearm held out before the belly, or the arm would swing out to the side.
                Quat world, on;
                arm(a, l1, l2, a + chest * Vec{0.80f * l2, 0.12f * l * l2, -0.75f * l1}, chest * Vec{-0.35f, 0.3f * l, -1.0f}, world, on);
                const Quat by = unit(shoulder.q.back() * world);
                hangs.q = between(between(hangs.q, by, part), between(by, upper.q, part), part);
                bends.q = between(between(bends.q, on, part), between(on, fore.q, part), part);
            }
            else
            {
                hangs.q = between(hangs.q, upper.q, part);
                bends.q = between(bends.q, fore.q, part);
            }
            bone[kHand + 4 * s]->q = between(bone[kHand + 4 * s]->q, wrist.q, part);
        }
    }
}
