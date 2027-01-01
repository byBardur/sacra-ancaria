// How he moves as he fishes. Nothing of it starts or stops at once: he is drawn from one hold to the next by springs, the hips and the trunk first, then the
// hands, then the rod, and its tip last of all.
#pragma once
#include "render/angler.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace FishingMoves
{
    struct Spring
    {
        float at = 0.0f, speed = 0.0f;
        // `quick`: how many times a second it would swing to and fro; `stiff`: from 1 on it never goes past.
        void to(float goal, float quick, float stiff, float seconds)
        {
            const float w = 6.2831853f * quick;
            for (float left = seconds; left > 0.0f; left -= 1.0f / 240.0f)
            {
                const float d = std::min(left, 1.0f / 240.0f);
                speed += (w * w * (goal - at) - 2.0f * stiff * w * speed) * d;
                at += speed * d;
            }
        }
    };

    enum class Does : uint8_t { Casts, Waits, Bites, Pulls, Looks };

    // How long each takes, seconds; when the arms go forward again, and when what was caught is off the hook.
    constexpr double kCasts = 2.25, kPulls = 1.65, kLooks = 2.1;
    constexpr float kForward = 0.92f, kPutAway = 1.55f;

    struct Hold
    {
        float pitch, front;             // of the rod; and when it points at the viewer, who from some 27 degrees above would look along it and see none
        float bend, turn, sway;         // the trunk, the hips
        float ahead, aside, high;       // his right hand, from the hips
        float up;                       // the head
    };
    constexpr Hold kHeld{38.0f, 7.0f, 4.0f, -4.0f, 0.30f, 12.0f, -2.0f, 7.0f, -4.0f};
    constexpr Hold kDips{27.0f, 0.0f, 8.0f, 0.0f, 0.55f, 12.4f, -2.0f, 6.0f, -4.0f};
    constexpr Hold kBack{122.0f, 118.0f, -7.0f, -22.0f, -0.85f, 5.8f, -6.4f, 15.6f, 2.0f};
    constexpr Hold kThrown{16.0f, -7.0f, 12.0f, 7.0f, 0.95f, 14.4f, -2.2f, 10.4f, 4.0f};
    constexpr Hold kFollows{30.0f, 1.0f, 7.0f, 1.0f, 0.70f, 13.0f, -2.1f, 8.4f, 1.0f};
    constexpr Hold kLeans{34.0f, 3.0f, 9.0f, -2.0f, 0.70f, 12.6f, -2.0f, 6.8f, -9.0f};
    constexpr Hold kStrikes{88.0f, 86.0f, -10.0f, -9.0f, -0.80f, 8.6f, -3.0f, 13.8f, -3.0f};
    constexpr Hold kReels{64.0f, 75.0f, -4.0f, -5.0f, -0.45f, 9.4f, -2.3f, 11.0f, -2.0f};
    constexpr Hold kShows{70.0f, 77.0f, -3.0f, -2.0f, -0.10f, 9.6f, -2.3f, 11.8f, 5.0f};

    inline float smooth(float x)
    {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);
    }

    // Slow and never the same twice: -1 to 1.
    inline float drifts(double t, float what)
    {
        const float x = static_cast<float>(std::fmod(t, 4096.0));
        return 0.5f * std::sin(x * 0.61f + what) + 0.3f * std::sin(x * 1.07f + 2.1f * what) + 0.2f * std::sin(x * 1.73f + 3.7f * what);
    }

    // A fish that takes it plucks at it, now harder and now softer: 1 at each pluck, gone again soon.
    inline float plucks(float t)
    {
        constexpr float kWhen[] = {0.0f, 0.36f, 0.58f, 1.04f, 1.30f, 1.78f, 2.10f, 2.34f, 2.90f, 3.22f}, kHard[] = {0.8f, 0.55f, 1.0f, 0.7f, 1.0f, 0.6f, 1.0f, 0.75f, 0.9f, 0.6f};
        float most = 0.0f;
        for (int i = 0; i < 10; ++i)
        {
            const float since = t - kWhen[i];
            most = since < 0.0f ? most : std::max(most, kHard[i] * std::min(since / 0.06f, 1.0f) * std::exp(-5.5f * std::max(since - 0.06f, 0.0f)));
        }
        return most;
    }

    // How far beside the way to the float he holds the rod, degrees (Angler::Scene::lean), and how much it points at the viewer then, 0 to 1. Held straight at
    // the viewer it would look like a stick he leans on, so it goes at least so far past him, on the side that is nearer. A tile is 25 by 27.9 of the models'
    // units, the second towards the viewer.
    struct Aside { float lean, faces; };
    inline Aside aside(const Angler::Scene& s)
    {
        constexpr float kUsual = 12.0f, kPast = 40.0f, kLeft = -10.0f, kDegrees = 57.2957795f;
        const float c = static_cast<float>(s.column - s.fromColumn), r = static_cast<float>(s.row - s.fromRow);
        const float way = kDegrees * std::atan2(-25.0f * (c - r), 27.9f * (c + r));                         // 0 at the viewer, above it to his right
        const float rod = way >= kLeft ? std::max(way + kUsual, kPast) : std::min(way + kUsual, -kPast);
        return {rod - way, std::max(std::cos(rod / kDegrees), 0.0f)};
    }

    struct Moves
    {
        Spring pitch, tip, pulled, bend, turn, sway, ahead, beside, high, up, nearer, lean;
        float cranks = 0.0f, winds = 0.0f;
        float flew = -1.0f;             // of the cast: when the float went off
        double last = 0.0;

        float faces = 0.0f;             // Aside

        float goes(const Hold& h) const { return h.pitch + (h.front - h.pitch) * faces; }
        void begin(double now, const Aside& is)
        {
            *this = {};
            last = now;
            faces = is.faces, lean.at = is.lean;
            const Hold& h = kHeld;
            pitch.at = tip.at = goes(h), bend.at = h.bend, sway.at = h.sway, ahead.at = h.ahead, beside.at = h.aside, high.at = h.high, up.at = h.up;
        }

        // `t`: seconds since he began to do that.
        void step(Angler::Scene& s, Does does, float t, double now)
        {
            const float d = static_cast<float>(std::clamp(now - last, 0.0, 0.1));
            last = now;
            const Aside is = aside(s);
            faces = is.faces;
            lean.to(is.lean, 0.9f, 1.0f, d);
            s.lean = lean.at;
            flew = does == Does::Casts ? t < kForward ? -1.0f : flew : -1.0f;

            // Where each of them is drawn to, and how quickly.
            Hold body = kHeld, hands = kHeld, rod = kHeld;
            float bodyQuick = 0.7f, handsQuick = 0.9f, rodQuick = 0.9f, loose = 0.95f, winding = 0.0f, higher = 0.0f;
            s.frees = 1.0f;
            switch (does)
            {
            case Does::Casts:
            {
                // He gathers himself, takes it back over the shoulder, and there he waits for the tip; then he throws, and goes after it with his whole body.
                const auto at = [](float when) -> const Hold& {
                    return when < 0.24f ? kDips : when < kForward ? kBack : when < kForward + 0.42f ? kThrown : when < kForward + 0.95f ? kFollows : kHeld;
                };
                body = at(t + 0.12f), hands = at(t + 0.06f), rod = at(t);
                const bool throws = t > kForward - 0.12f && t < kForward + 0.42f;
                bodyQuick = throws ? 1.7f : 0.95f, handsQuick = throws ? 2.5f : 1.15f, rodQuick = throws ? 2.7f : t < kForward ? 1.25f : 0.85f;
                loose = throws ? 0.72f : 0.95f;
                s.frees = smooth(t / 0.40f);
                break;
            }
            case Does::Waits:
            {
                // His weight goes from one foot to the other, he breathes, and now and then he teases it: the tip a little up, a turn or two of the reel.
                const float breath = std::sin(static_cast<float>(std::fmod(now * 1.45, 6.2831853)));
                const float each = 7.3f, u = std::fmod(t + 3.4f, each);
                const bool teases = u < 0.42f, wound = u < 1.05f;
                body.sway = 0.9f * drifts(now, 0.4f);
                body.turn = 3.5f * drifts(now, 1.9f);
                body.bend += 0.7f * breath + 1.2f * drifts(now, 5.0f);
                body.up += 2.0f * drifts(now, 3.1f);
                hands.high += 0.16f * breath + (teases ? 1.1f : 0.0f);
                hands.ahead -= teases ? 0.8f : 0.0f;
                higher = 1.6f * drifts(now, 2.6f) + (teases ? 11.0f : 0.0f);
                rodQuick = teases ? 1.5f : 0.75f, handsQuick = teases ? 1.5f : 0.8f, bodyQuick = 0.45f;
                winding = wound && !teases ? 8.0f : 0.0f;
                break;
            }
            case Does::Bites:
            {
                const float now_ = plucks(t);
                body = hands = rod = kLeans;
                higher = -5.0f * now_;
                hands.ahead += 0.7f * now_, hands.high -= 0.4f * now_;
                bodyQuick = 1.1f, handsQuick = 2.2f, rodQuick = 2.4f, loose = 0.6f;
                break;
            }
            case Does::Pulls:
            {
                // The strike goes through all of him; then he winds it in, and lifts it out with the rod.
                const bool strikes = t < 0.52f;
                body = hands = rod = strikes ? kStrikes : t < kPulls - 0.35f ? kReels : kShows;
                higher = strikes ? 0.0f : 4.5f * std::sin((t - 0.52f) * 8.2f);
                bodyQuick = strikes ? 1.6f : 0.9f, handsQuick = strikes ? 2.4f : 1.2f, rodQuick = strikes ? 2.3f : 1.2f, loose = strikes ? 0.68f : 0.9f;
                winding = t > 0.40f && t < kPulls - 0.30f ? 15.0f : 0.0f;
                break;
            }
            default:
                body = hands = rod = t < kPutAway + 0.1f ? kShows : kHeld;
                bodyQuick = 0.8f, handsQuick = 0.95f, rodQuick = 0.9f;
                s.frees = 1.0f - smooth((t - kPutAway - 0.05f) / 0.40f);
                break;
            }
            sway.to(body.sway, bodyQuick, 0.95f, d);
            bend.to(body.bend, bodyQuick, 0.85f, d);
            turn.to(body.turn, bodyQuick, 0.85f, d);
            up.to(body.up, bodyQuick, 1.0f, d);
            ahead.to(hands.ahead, handsQuick, loose + 0.1f, d);
            beside.to(hands.aside, handsQuick, loose + 0.1f, d);
            high.to(hands.high, handsQuick, loose + 0.1f, d);
            pitch.to(goes(rod) + higher, rodQuick, loose, d);
            tip.to(pitch.at, 3.4f, 0.24f, d);
            winds += (winding - winds) * (1.0f - std::exp(-9.0f * d));
            cranks = std::fmod(cranks + winds * d, 6.2831853f);

            s.pitch = pitch.at;
            s.whips = std::clamp((tip.at - pitch.at) / 55.0f, -0.45f, 0.45f);
            s.bend = bend.at, s.turn = turn.at, s.sway = std::clamp(sway.at, -1.1f, 1.1f), s.up = up.at;
            s.hand[0] = ahead.at, s.hand[1] = beside.at, s.hand[2] = high.at;
            s.cranks = cranks, s.winds = std::min(winds / 8.0f, 1.0f);

            // The line, the float and what hangs on it.
            const float wave = std::sin(static_cast<float>(std::fmod(now * 1.7, 6.2831853))), other = std::sin(static_cast<float>(std::fmod(now * 2.63 + 1.0, 6.2831853)));
            float draws = 0.05f;
            s.line = true;
            switch (does)
            {
            case Does::Casts:
            {
                if (flew < 0.0f && t > kForward && pitch.at < 66.0f)
                {
                    flew = t;
                }
                const float f = flew < 0.0f ? 0.0f : std::clamp((t - flew) / std::max(static_cast<float>(kCasts) - flew, 0.1f), 0.0f, 1.0f);
                // It goes off fast, and falls more than it flies in the end.
                const float gone = 1.0f - std::pow(1.0f - f, 1.6f);
                s.out = 0.07f + 0.93f * gone;
                s.high = 44.0f * gone * (1.0f - gone) - 9.0f * (1.0f - gone);
                s.slack = 0.10f + 0.45f * f * f;
                s.tilts = flew < 0.0f ? std::clamp(-0.10f * pitch.speed, -40.0f, 40.0f) : 38.0f * (1.0f - f);
                nearer = {};
                break;
            }
            case Does::Waits:
                nearer.to(0.018f * std::floor((t + 3.4f) / 7.3f), 0.9f, 1.0f, d);
                s.out = 1.0f - std::min(nearer.at, 0.06f);
                s.high = 0.45f * wave;
                s.tilts = 5.0f * other + 1.6f * (pitch.at - goes(kHeld));
                s.slack = 0.55f + 0.04f * wave - 0.03f * std::max(pitch.at - goes(kHeld), 0.0f);
                break;
            case Does::Bites:
            {
                const float now_ = plucks(t);
                s.out = 1.0f - std::min(nearer.at, 0.06f);
                s.high = -(0.8f + 3.4f * now_) * std::min(t / 0.08f, 1.0f);
                s.tilts = 24.0f * now_ * (std::fmod(t, 1.0f) < 0.5f ? 1.0f : -1.0f);
                s.slack = 0.50f - 0.42f * now_;
                draws = 0.06f + 0.16f * now_;
                break;
            }
            case Does::Pulls:
            {
                // Along the water to him, and out of it only near the bank.
                const float comes = smooth((t - 0.20f) / (static_cast<float>(kPulls) - 0.20f)), lifts = smooth((comes - 0.45f) / 0.55f);
                s.out = 1.0f - 0.80f * comes;
                s.high = -20.0f * lifts;
                s.low = 1.0f - lifts;
                s.slack = 0.04f;
                draws = 0.18f + 0.34f * (1.0f - comes) + 0.05f * std::sin(t * 19.0f) * (1.0f - comes);
                break;
            }
            default:
                s.out = 0.20f - 0.05f * smooth(t / 1.0f);
                s.high = -20.0f + 7.0f * smooth(t / 1.0f);
                s.swings = -11.0f * std::exp(-1.5f * t) * std::sin(t * 4.6f);
                s.slack = 0.05f;
                draws = t < kPutAway ? 0.14f : 0.05f;
                break;
            }
            pulled.to(draws, does == Does::Pulls ? 2.6f : 3.6f, 0.5f, d);
            s.bends = std::clamp(pulled.at, 0.0f, 0.62f);
        }
    };
}
