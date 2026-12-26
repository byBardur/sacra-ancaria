// Steps, wings and voices of the mounts of ours (mounts.h).
#include "pch.h"
#include "render/mounts.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "log.h"
#include "patch.h"
#include "render/sounds.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <random>
#include <span>
#include <vector>

namespace
{
    using namespace Sacred;
    using Mounts::Beast;
    using Mounts::Kind;

    // Their skeletons are the horse's, with its names, but each has bent it its own way (personaggi\bestie\moti_*.py).
    constexpr Kind kKinds[] = {
        // Its bones point backwards: a sole looks where the beast does, not where they do.
        {541, "Zannabruma", 4, {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand"}, {"Bip01 L Toe0", "Bip01 R Toe0", "Bip01 L Finger0", "Bip01 R Finger0"},
            {1.6f, 2.6f, 4.9f, 4.4f}, {1.6f, 2.6f, 4.9f, 4.4f}, 10.0f, 1.0f, false, 0.0f, 12.0f, 141.5f, {18.0f, -11.0f}, 0.06f},
        // In front it goes on its knuckles.
        {585, "Spaccarupe", 4, {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand"}, {"Bip01 L Toe0", "Bip01 R Toe0", "Bip01 L Finger0", "Bip01 R Finger0"},
            {-1.0f, 0.0f, 5.1f, 7.1f}, {1.0f, 0.0f, 6.6f, 8.6f}, 11.0f, 1.0f, false, 0.0f, 12.0f, 0.0f, {18.0f, -1.0f}, 0.06f},
        {107, "Corvombra", 2, {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Forearm", "Bip01 R Forearm"}, {"Bip01 L Toe0", "Bip01 R Toe0", "Bip01 L Hand", "Bip01 R Hand"},
            {4.2f, 0.0f, 9.4f, 9.1f}, {}, 7.0f, 3.0f, true, 0.0f, 12.0f, 0.0f, {25.0f, -3.0f}, 0.06f},
        {201, "Scarabronzo", 6, {"Bip01 L Calf", "Bip01 R Calf", "Bip01 L Forearm", "Bip01 R Forearm", "Bip01 Tail1", "Bip01 Tail3"},
            {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand", "Bip01 L Toe0", "Bip01 R Toe0"},
            {0.0f, 0.0f, 2.0f, 1.0f}, {0.0f, 0.0f, 2.0f, 1.0f}, 18.0f, -1.0f, false, 35.0f, 10.0f, 0.0f, {}, 0.025f},
        // Its toes and fingers are its tongue and its collar.
        {358, "Bracerta", 4, {"Bip01 L HorseLink", "Bip01 R HorseLink", "Bip01 L Forearm", "Bip01 R Forearm"}, {"Bip01 L Foot", "Bip01 R Foot", "Bip01 L Hand", "Bip01 R Hand"},
            {1.6f, 2.1f, 9.6f, 9.9f}, {6.8f, 1.0f, 8.6f, 11.2f}, 12.0f, 2.0f, false, 0.0f, 12.0f, 0.0f, {24.0f, -1.0f}, 0.06f, true},
    };

    // A sound of sound.pak, and how loud the loudest twentieth of a second of it is (dB, of the most a sample can hold).
    struct Sound
    {
        uint16_t id;
        float loud;
    };
    using Choice = std::span<const Sound>;

    // A horse's hoofs, slower a heavier beast's; where the game has none for horses, a man's soles, which slowed down are as heavy.
    constexpr Sound kGrass[] = {{1119, -27.7f}, {1120, -27.5f}, {1121, -28.7f}, {1126, -27.6f}};
    constexpr Sound kStone[] = {{1122, -28.1f}, {1123, -28.6f}, {1124, -26.9f}, {1125, -25.1f}};
    constexpr Sound kWater[] = {{1127, -30.3f}, {1128, -27.5f}, {1129, -28.1f}, {1130, -27.4f}};
    constexpr Sound kSand[] = {{1030, -37.1f}, {1031, -39.0f}, {1032, -39.5f}};
    constexpr Sound kSwamp[] = {{1041, -35.5f}, {1042, -38.3f}, {1043, -34.7f}};
    constexpr Sound kSnow[] = {{1070, -28.9f}, {1071, -28.5f}, {1072, -28.6f}, {1073, -30.7f}};
    constexpr Sound kWood[] = {{1050, -33.2f}, {1051, -28.3f}, {1052, -33.7f}, {1053, -25.1f}};
    // The ground shakes under it: all of it below 200 Hz.
    constexpr Sound kThump[] = {{1170, -14.0f}, {1171, -13.3f}}, kPlunge[] = {{1172, -15.0f}, {1173, -14.3f}, {1174, -12.4f}};
    constexpr Sound kScrapes[] = {{1230, -34.0f}, {1233, -32.6f}, {1235, -32.2f}, {1236, -34.4f}};
    constexpr Sound kTicks[] = {{1245, -27.6f}, {1246, -34.0f}, {1247, -31.2f}};
    constexpr Sound kWings[] = {{1197, -16.1f}, {1198, -16.1f}};
    // A hornet goes by, 156 Hz all the way: a fifth deeper it is the beetle's hum. How loud it is at every quarter of a second, to make it even.
    constexpr uint32_t kHornet = 11483;
    constexpr float kHornetLoud[] = {-21.0f, -16.5f, -13.5f, -12.0f, -11.2f, -11.0f, -10.0f, -8.5f, -8.1f, -7.5f, -6.6f, -6.2f, -6.2f, -8.0f, -13.0f, -14.0f, -11.7f, -10.6f,
        -10.8f, -12.0f, -13.0f, -15.1f};

    constexpr Sound kGrunts[] = {{112, -15.6f}, {170, -20.9f}, {171, -22.7f}, {172, -18.9f}};
    constexpr Sound kRumbles[] = {{13760, -10.8f}, {13761, -13.2f}, {13762, -11.5f}, {13763, -17.4f}, {13764, -16.8f}};
    constexpr Sound kTrollBlows[] = {{13768, -3.4f}, {13769, -4.9f}, {13770, -4.4f}, {13771, -5.2f}, {13774, -3.5f}, {13775, -6.6f}};
    constexpr Sound kTrollHurts[] = {{13784, -5.7f}, {13785, -8.5f}, {13786, -6.2f}, {13787, -6.1f}, {13788, -4.9f}, {13789, -7.6f}};
    constexpr Sound kTrollCries[] = {{13776, -5.2f}, {13777, -3.8f}};
    constexpr Sound kTrollDies[] = {{13790, -1.9f}, {13791, -2.2f}};
    constexpr Sound kCaws[] = {{116, -18.4f}, {126, -16.0f}, {127, -14.9f}};
    constexpr Sound kCaw[] = {{126, -16.0f}, {127, -14.9f}};
    constexpr Sound kLastCaw[] = {{116, -18.4f}};
    constexpr Sound kChirrs[] = {{11540, -13.6f}, {11541, -12.9f}, {11542, -13.4f}};
    constexpr Sound kHisses[] = {{13150, -21.2f}, {13151, -21.9f}, {13152, -19.4f}, {13153, -20.3f}, {13154, -20.3f}, {13155, -20.8f}, {13156, -20.7f}, {13157, -20.0f}};
    constexpr Sound kLizardBlows[] = {{13158, -17.4f}, {13159, -17.8f}, {13161, -18.0f}, {13162, -17.8f}, {13163, -16.3f}, {13164, -14.1f}};
    constexpr Sound kLizardHurts[] = {{13168, -19.1f}, {13169, -18.6f}, {13170, -18.4f}};
    constexpr Sound kLizardCries[] = {{13167, -16.8f}};
    constexpr Sound kLizardDies[] = {{13165, -11.6f}, {13166, -14.1f}};

    enum What : uint8_t { Calls, Strikes, Hurts, Cries, Dies, kWhats };

    // What the game plays for the type, and stands for what.
    struct Range
    {
        uint16_t first, last;
        What what;
    };
    constexpr Range kBull[] = {{112, 112, Calls}};
    constexpr Range kWolf[] = {{149, 153, Calls}, {154, 156, Dies}, {160, 161, Strikes}, {165, 168, Hurts}, {169, 169, Cries}};
    constexpr Range kHarpy[] = {{13800, 13804, Calls}, {13805, 13808, Strikes}, {13809, 13810, Dies}, {13811, 13820, Hurts}};
    constexpr Range kLocust[] = {{11538, 11542, Calls}};
    constexpr Range kGrub[] = {{11489, 11493, Calls}, {11437, 11438, Strikes}, {11439, 11439, Dies}};

    // How it sounds, in the order of kKinds. Speeds: 1 as it was recorded; how loud: dB, as above, close by.
    struct Tune
    {
        float step, stepLoud;           // its feet, at a gallop; it walks softer
        float thumpLoud;                // the ground under them; 0: it doesn't shake
        Choice own;                    // what its feet sound like on dry ground, instead of that ground's own
        float voice, voiceLoud;
        Choice says[kWhats];
        std::span<const Range> game;
        float again;                    // seconds: standing, its mouth may be heard again after them
    };
    constexpr Tune kTunes[] = {
        {0.88f, -30.5f, -36.0f, {}, 0.84f, -21.0f, {kGrunts}, kBull, 2.0f},
        {0.74f, -30.0f, -24.0f, {}, 0.82f, -20.0f, {kRumbles, kTrollBlows, kTrollHurts, kTrollCries, kTrollDies}, kWolf, 2.0f},
        {1.20f, -32.0f, 0.0f, {}, 0.74f, -22.0f, {kCaws, kCaw, kCaw, kCaw, kLastCaw}, kHarpy, 0.3f},
        {1.00f, -31.0f, 0.0f, kTicks, 0.80f, -29.0f, {kChirrs}, kLocust, 2.0f},
        {1.12f, -32.0f, 0.0f, kScrapes, 0.72f, -23.0f, {kHisses, kLizardBlows, kLizardHurts, kLizardCries, kLizardDies}, kGrub, 2.0f},
    };
    static_assert(std::size(kTunes) == std::size(kKinds));
    constexpr float kFlapLoud = -22.0f, kHumLoud = -26.0f, kHumSpeed = 0.84f;

    const Tune& tuneOf(const Kind& kind) { return kTunes[&kind - kKinds]; }

    // One that is drawn, or was a moment ago.
    struct Live
    {
        Beast is;
        double seen = -100.0, stepped = -100.0, beat = -100.0, flew = -100.0, spoke = -100.0;
        double mouth = 0.0;             // its mouth is heard again from then on
        double due = 0.0;               // it calls then even if its mouth stays shut
        uint16_t last[2] = {};          // the sounds it had last: not the same twice
    };

    struct Wish
    {
        uint32_t sound;
        float speed, volume, pan;
    };

    struct
    {
        std::array<Live, 8> live;       // its lock: the game may play a sound from another thread
        std::mutex lock;
        std::vector<Wish> wishes;       // until the flip
        std::vector<std::pair<uint32_t, What>> asked;       // the game had a voice for one of them
        const cWorldView* view = nullptr;       // while a frame is drawn
        uint32_t ridden = 0, rider = 0;
        double greets = 0.0;            // just mounted, it calls then; 0: it has
        float middleX = 0.0f, middleY = 0.0f;
        bool installed = false;
        // The hum: one hornet after the other, each fading into the next.
        Sounds::Playing hum[2];
        double humSince[2] = {};
        bool humFirst[2] = {};
        int humNow = 0;
        float humUp = 0.0f;
        double humAgain = 0.0, last = 0.0;
        uint32_t logged = 0;
    } g;

    double seconds()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) * s_tick;
    }

    float roll(float from = 0.0f, float to = 1.0f)
    {
        static std::minstd_rand s_dice(static_cast<uint32_t>(GetTickCount64()) | 1u);
        return std::uniform_real_distribution<float>(from, to)(s_dice);
    }

    Live* find(uint32_t id)
    {
        for (Live& l : g.live)
        {
            if (l.is.kind && l.is.id == id)
            {
                return &l;
            }
        }
        return nullptr;
    }

    // How much of it is heard, and from which side: all of the one that is ridden, of the others less with every step away from the middle.
    float ears(const Live& l, float& pan)
    {
        pan = 0.5f;
        if (l.is.id == g.ridden)
        {
            return 1.0f;
        }
        const float dx = l.is.x - g.middleX, dy = 2.0f * (l.is.y - g.middleY), far_ = std::hypot(dx, dy) / 420.0f;
        pan = std::clamp(0.5f + dx / 2600.0f, 0.2f, 0.8f);
        const float heard = 0.55f / (1.0f + far_ * far_);
        return heard > 0.06f ? heard : 0.0f;
    }

    const Sound& oneOf(Live& l, Choice from, int slot)
    {
        size_t i = std::min(static_cast<size_t>(roll() * static_cast<float>(from.size())), from.size() - 1);
        if (from[i].id == l.last[slot])
        {
            i = (i + 1) % from.size();
        }
        l.last[slot] = from[i].id;
        return from[i];
    }

    float decibels(float d) { return std::pow(10.0f, 0.05f * d); }

    void wish(const Sound& sound, float speed, float loud, float heard, float pan)
    {
        const float volume = std::min(decibels(loud - sound.loud), 1.0f) * heard;
        if (volume > 0.004f && g.wishes.size() < 12)
        {
            g.wishes.push_back({sound.id, speed, volume, pan});
        }
    }

    void says(Live& l, What what, double now)
    {
        const Tune& t = tuneOf(*l.is.kind);
        float pan;
        const float heard = ears(l, pan);
        // The next one, whether this one is heard or not: they don't all wait for somebody to come near.
        l.mouth = now + (l.is.goes ? roll(12.0f, 25.0f) : t.again);
        l.due = now + roll(14.0f, 34.0f);
        if (t.says[what].empty() || !(heard > 0.0f) || (what == Calls && now - l.spoke < t.again) || (what != Calls && now - l.spoke < 0.5))
        {
            return;
        }
        l.spoke = now;
        const Sound& s = oneOf(l, t.says[what], 1);
        wish(s, t.voice * roll(0.95f, 1.05f), t.voiceLoud + (what == Calls ? 0.0f : 3.0f), heard, pan);
        if ((Config::debug.d3dStats || Config::debug.menuTour) && g.logged < 4000)
        {
            ++g.logged;
            LOG("Mounts: {} {} says {} with {}", l.is.kind->name, l.is.id, static_cast<int>(what), s.id);
        }
    }

    enum class Ground { Grass, Stone, Water, Sand, Swamp, Snow, Wood };

    Ground groundAt(float x, float y)
    {
        const float u = 0.5f * (x / 48.0f + y / 24.0f), v = 0.5f * (y / 24.0f - x / 48.0f);
        const Tile* const tile = g.view ? g.view->tileAt(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v))) : nullptr;
        if (!tile)
        {
            return Ground::Grass;
        }
        switch (tile->nature >> 4)
        {
        case 0x9:
        case 0xA:
            // A bridge: whoever is on it stands higher than the water does.
            return std::memcmp(tile->floors, tile->heights, sizeof(tile->floors)) ? Ground::Stone : Ground::Water;
        case 0x5:
            return Ground::Swamp;
        case 0x6:
        case 0x7:
        case 0x8:
        case 0xB:
        case 0xD:
            return Ground::Stone;
        case 0x1:
        case 0xC:
            return Ground::Sand;
        case 0x2:
            return Ground::Snow;
        case 0xE:
            return Ground::Wood;
        default:
            return Ground::Grass;
        }
    }

    Choice soundsOf(Ground ground)
    {
        switch (ground)
        {
        case Ground::Stone: return kStone;
        case Ground::Water: return kWater;
        case Ground::Sand: return kSand;
        case Ground::Swamp: return kSwamp;
        case Ground::Snow: return kSnow;
        case Ground::Wood: return kWood;
        default: return kGrass;
        }
    }

    decltype(Addr::cMSS_play)::Ptr g_origPlay = nullptr;

    // What the game plays for one of ours that is in sight: its steps stay out, and its voice is ours.
    bool ours(uint32_t id, uint32_t sound)
    {
        const std::lock_guard guard(g.lock);
        const double now = seconds();
        const Live* const l = find(id);
        const bool steps = sound >= 1000 && sound <= 1260;
        if (!l)
        {
            // Under the hero its mount's steps are the hero's, for the game.
            const Live* const under = steps && g.rider && id == g.rider ? find(g.ridden) : nullptr;
            return under && now - under->seen < 0.5;
        }
        if (now - l->seen >= 0.5)
        {
            return false;
        }
        if (steps)
        {
            return true;
        }
        for (const Range& r : tuneOf(*l->is.kind).game)
        {
            if (sound >= r.first && sound <= r.last)
            {
                if (r.what != Calls && g.asked.size() < 8)      // when it calls is for its mouth to say
                {
                    g.asked.emplace_back(id, r.what);
                }
                return true;
            }
        }
        return false;
    }

    int16_t __fastcall hookPlay(cMSS* self, void* edx, uint32_t sound, int force, float pitch, float pan, int placed, int32_t place, float a, int loop, int b)
    {
        if (placed && place > 0 && Mounts::heard() && ours(static_cast<uint32_t>(place), sound))
        {
            return -1;      // as when no channel is free
        }
        return g_origPlay(self, edx, sound, force, pitch, pan, placed, place, a, loop, b);
    }

    void hums(double now, float passed)
    {
        Live* one = nullptr;
        float loudest = 0.0f, side = 0.5f;
        for (Live& l : g.live)
        {
            float pan = 0.5f;
            if (const float heard = l.is.kind && now - l.flew < 0.2 ? ears(l, pan) : 0.0f; heard > loudest)
            {
                loudest = heard;
                side = pan;
                one = &l;
            }
        }
        const float to = one ? loudest : 0.0f, most = passed / (to > g.humUp ? 0.35f : 0.5f);
        g.humUp += std::clamp(to - g.humUp, -most, most);
        if (g.humUp <= 0.0f)
        {
            for (Sounds::Playing& p : g.hum)
            {
                if (p.channel >= 0)
                {
                    Sounds::end(p);
                }
            }
            return;
        }
        // A hum that is never quite the same: slowly a little faster, a little slower.
        const float speed = kHumSpeed * (1.0f + 0.018f * static_cast<float>(std::sin(now * 1.7) + 0.6 * std::sin(now * 4.3 + 1.0)));
        constexpr float kFrom = 0.3f, kTo = 5.1f, kFade = 0.9f;     // of the recording's seconds: what is used of it
        const auto at = [&](int i) { return static_cast<float>(now - g.humSince[i]) * kHumSpeed; };
        const bool plays = g.hum[g.humNow].channel >= 0 && at(g.humNow) < kTo && Sounds::on(g.hum[g.humNow]);
        if ((!plays || at(g.humNow) > kTo - kFade - kFrom) && now >= g.humAgain)
        {
            const int next = g.humNow ^ 1;
            Sounds::end(g.hum[next]);
            g.hum[next] = Sounds::play(kHornet, speed, 0.002f, side);
            g.humSince[next] = now;
            g.humFirst[next] = !plays;
            g.humNow = next;
            g.humAgain = now + 1.0;
        }
        for (int i = 0; i < 2; ++i)
        {
            if (g.hum[i].channel < 0)
            {
                continue;
            }
            // The first one is there at once; two that overlap are together as loud as one.
            const float t = at(i), rises = g.humFirst[i] ? 1.0f : std::clamp((t - kFrom) / kFade, 0.0f, 1.0f), falls = std::clamp((kTo - t) / kFade, 0.0f, 1.0f);
            if (t >= kTo || !Sounds::on(g.hum[i]))
            {
                Sounds::end(g.hum[i]);
                continue;
            }
            const float q = std::clamp(t * 4.0f, 0.0f, static_cast<float>(std::size(kHornetLoud)) - 1.001f);
            const size_t k = static_cast<size_t>(q);
            const float loud = kHornetLoud[k] + (kHornetLoud[k + 1] - kHornetLoud[k]) * (q - static_cast<float>(k));
            Sounds::change(g.hum[i], speed, std::min(decibels(kHumLoud - loud), 1.0f) * g.humUp * std::sqrt(rises * falls), side);
        }
    }
}

const Mounts::Kind* Mounts::of(uint32_t type)
{
    for (const Kind& k : kKinds)
    {
        if (k.type == type)
        {
            return GameFiles::newAncaria() ? &k : nullptr;
        }
    }
    return nullptr;
}

bool Mounts::heard()
{
    return g.installed && Config::render.mountSounds && Config::render.luce;
}

void Mounts::seen(const Beast& beast)
{
    if (!heard())
    {
        return;
    }
    const double now = seconds();
    const std::lock_guard guard(g.lock);
    Live* l = find(beast.id);
    if (!l)
    {
        l = &*std::ranges::min_element(g.live, {}, &Live::seen);
        *l = Live();
        l->mouth = now + roll(1.0f, 5.0f);
        l->due = now + roll(8.0f, 30.0f);
    }
    l->is = beast;
    l->seen = now;
}

void Mounts::lands(const Beast& beast, float x, float y, float strong, float snow)
{
    const double now = seconds();
    Live* const l = heard() ? find(beast.id) : nullptr;
    if (!l || now - l->stepped < beast.kind->apart)
    {
        return;
    }
    l->stepped = now;
    float pan;
    const float heard = ears(*l, pan);
    if (!(heard > 0.0f))
    {
        return;
    }
    const Tune& t = tuneOf(*beast.kind);
    const Ground under = groundAt(x, y), on = snow > 0.25f && under != Ground::Water ? Ground::Snow : under;
    const bool own = !t.own.empty() && on != Ground::Water && on != Ground::Snow;
    const float loud = t.stepLoud - 4.0f * (1.0f - strong) + roll(-1.5f, 1.0f);
    wish(oneOf(*l, own ? t.own : soundsOf(on), 0), t.step * roll(0.93f, 1.07f), loud, heard, pan);
    if (t.thumpLoud < 0.0f)
    {
        const Choice deep = on == Ground::Water ? Choice(kPlunge) : Choice(kThump);
        wish(deep[std::min(static_cast<size_t>(roll() * static_cast<float>(deep.size())), deep.size() - 1)], roll(0.92f, 1.06f),
            t.thumpLoud - 7.0f * (1.0f - strong) - (on == Ground::Snow || on == Ground::Sand ? 3.0f : 0.0f), heard, pan);
    }
    if ((Config::debug.d3dStats || Config::debug.menuTour) && g.logged < 4000)
    {
        ++g.logged;
        LOG("Mounts: {} {} lands at ({:.0f}, {:.0f}), {:.2f} hard, on {}, snow {:.2f}", beast.kind->name, beast.id, x, y, strong, static_cast<int>(on), snow);
    }
}

void Mounts::beats(const Beast& beast)
{
    const double now = seconds();
    Live* const l = heard() ? find(beast.id) : nullptr;
    if (!l || now - l->beat < 0.4)
    {
        return;
    }
    l->beat = now;
    float pan;
    const float heard = ears(*l, pan);
    if (heard > 0.0f)
    {
        wish(kWings[roll() < 0.5f ? 0 : 1], roll(0.90f, 1.08f), kFlapLoud + (beast.goes ? 0.0f : -3.0f) + roll(-1.5f, 1.0f), heard, pan);
    }
}

void Mounts::flies(const Beast& beast)
{
    if (Live* const l = heard() ? find(beast.id) : nullptr)
    {
        l->flew = seconds();
    }
}

void Mounts::gapes(const Beast& beast)
{
    const double now = seconds();
    if (Live* const l = heard() ? find(beast.id) : nullptr; l && now >= l->mouth)
    {
        says(*l, Calls, now);
    }
}

void Mounts::begin(const Sacred::cWorldView* view)
{
    g.view = view;
}

void Mounts::frame(uint32_t ridden, uint32_t rider, float middleX, float middleY)
{
    const std::lock_guard guard(g.lock);
    g.view = nullptr;
    g.greets = !ridden ? 0.0 : ridden != g.ridden ? seconds() + 0.9 : g.greets;
    g.ridden = ridden;
    g.rider = rider;
    g.middleX = middleX;
    g.middleY = middleY;
}

void Mounts::onFrame()
{
    if (!heard())
    {
        return;
    }
    const double now = seconds();
    const float passed = static_cast<float>(std::clamp(now - g.last, 0.0, 0.25));
    g.last = now;
    std::vector<std::pair<uint32_t, What>> asked;
    {
        const std::lock_guard guard(g.lock);
        asked.swap(g.asked);
    }
    for (const auto& [id, what] : asked)
    {
        if (Live* const l = find(id))
        {
            says(*l, what, now);
        }
    }
    for (Live& l : g.live)
    {
        if (!l.is.kind || now - l.seen > 0.3)
        {
            continue;
        }
        if (l.is.id == g.ridden && g.greets > 0.0 && now >= g.greets)
        {
            g.greets = 0.0;
            says(l, Calls, now);
        }
        else if (now >= l.due)
        {
            says(l, Calls, now);
        }
    }
    hums(now, passed);
    for (const Wish& w : g.wishes)
    {
        Sounds::play(w.sound, w.speed, w.volume, w.pan);
    }
    g.wishes.clear();
}

void Mounts::install()
{
    if (!GameFiles::newAncaria() || !Config::render.mountSounds)
    {
        return;
    }
    if (!Addr::cMSS_play.address)
    {
        LOG("Mounts: the game's sounds were not found in this build, they sound as in the game");
        return;
    }
    g.installed = Patch::hook(g_origPlay, Addr::cMSS_play, &hookPlay, "cMSS_play");
}
