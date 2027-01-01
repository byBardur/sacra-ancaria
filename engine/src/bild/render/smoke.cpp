#include "smoke.h"
#include "ddrawrhi/luce.h"
#include "render/snowfall.h"
#include "render/sunbeams.h"
#include "render/world_light.h"
#include "settings/config/render.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <iterator>
#include <random>
#include <span>
#include <unordered_map>
#include <vector>

namespace
{
    using DDrawRhi::Luce::Puff;

    // The drawings (mixed.pak) that smoke: the chimneys of 14 houses, 54 of which stand in the world, and the grills with their embers painted.
    // The mouth and half its width, in the pixels of the packs' pictures (two for one of the game's). Found by eye in the views of all the houses.
    // The same chimneys in what is drawn of those houses while the hero is in them, where they are still in view (motore/luce/camini.py): the smoke went out
    // when he walked in.
    struct Mouthed
    {
        uint16_t number, x;
        int16_t y;                  // of one the drawing begins under: over it
        uint16_t width;
        bool grill = false;
    };
    constexpr Mouthed kMouths[] = {
        {20029, 266, 898, 14}, {20039, 68, 754, 14}, {20078, 266, 557, 14}, {20089, 60, 537, 14}, {20107, 198, 463, 14}, {20126, 49, 886, 14},
        {20137, 147, 726, 14}, {21059, 584, 27, 13}, {21074, 130, 27, 13}, {21094, 112, 27, 13}, {22065, 343, 27, 13}, {22099, 201, 27, 13},
        {22116, 227, 27, 13}, {23384, 119, 24, 13}, {23400, 109, 24, 13}, {23427, 109, 24, 13}, {24978, 87, 54, 13, true}, {24979, 71, 42, 11, true},
        {25372, 308, -10, 13}, {25405, 308, -10, 13}, {25446, 121, 27, 13}, {28739, 119, 24, 13}, {28755, 41, 465, 13}, {30511, 546, 26, 17}, {30512, 448, 45, 17}, {30528, 140, 23, 17},
        {30547, 68, 24, 17}, {30557, 74, 24, 17}, {30560, 172, 23, 17}, {30613, 706, 247, 15}, {30632, 140, 17, 15}, {30663, 228, 17, 15},
        {30713, 420, 47, 15}, {31295, 265, 32, 34}, {31300, 93, 32, 34}, {31311, 317, 212, 12}, {31416, 203, 212, 12}, {31431, 547, 162, 17},
        {31432, 33, 23, 17}, {31440, 195, 22, 17}, {31443, 149, 23, 17}, {31465, 53, 22, 17}, {31468, 51, 23, 17},
    };

    const Mouthed* find(uint32_t number)
    {
        const Mouthed* m = std::lower_bound(std::begin(kMouths), std::end(kMouths), number, [](const Mouthed& a, uint32_t n) { return a.number < n; });
        return m != std::end(kMouths) && m->number == number ? m : nullptr;
    }

    // Creature.pak's classes 5 (the undead), 9 (demons) and 11 (energies), and the horse of bones.
    constexpr uint16_t kBreathless[] = {
        0, 32, 33, 34, 36, 44, 46, 48, 50, 53, 63, 64, 65, 66, 80, 81, 90, 94, 112, 113, 114, 115, 116, 117, 119, 120, 121, 122, 123, 125,
        126, 130, 131, 135, 142, 143, 170, 178, 179, 180, 181, 183, 185, 187, 189, 192, 201, 205, 206, 207, 208, 211, 212, 214, 215, 223, 235,
        237, 250, 251, 252, 253, 254, 255, 256, 325, 329, 330, 331, 332, 334, 342, 343, 349, 355, 356, 363, 365, 366, 524, 526, 528, 557,
        588, 597, 598, 599, 706, 709, 710, 711, 712, 713, 714, 1249, 6114,
    };

    struct Source
    {
        double x, y, row;
        float width;
        bool grill;
    };

    // Who has a mouth: the breath that hangs in the air stays where it was let out.
    struct Breath
    {
        Smoke::Mouth mouth, out;
        double born = -100.0;
        int64_t turn = 0;
        uint32_t frame = 0;
        bool known = false;
    };

    // What a foot threw up: it stays behind.
    struct Cloud
    {
        Smoke::Kick kick;
        double born;
        float own;
    };
    constexpr size_t kClouds = 32;

    // The trees that lose leaves: where the crown is in the drawing (hundredths), its color as it is painted, how many it loses (tenths).
    struct Crown
    {
        uint16_t number;
        uint8_t left, top, right, bottom, red, green, blue, loses;
    };
    constexpr Crown kCrowns[] = {
#include "render/leaves.inc"
    };

    const Crown* crown(uint32_t number)
    {
        const Crown* c = std::lower_bound(std::begin(kCrowns), std::end(kCrowns), number, [](const Crown& a, uint32_t n) { return a.number < n; });
        return c != std::end(kCrowns) && c->number == number ? c : nullptr;
    }

    struct Tree
    {
        const Crown* crown;
        double x, y, row;
        float width, height;
    };

    // One that came off: it swings down to its place on the ground, lies there for a while and is gone.
    struct Leaf
    {
        double x, y, row, born;         // where it came off, the row on the ground it falls to
        float falls, swings, pace, turns, size, own;
        uint32_t color;
    };
    constexpr size_t kLeaves = 40;
    constexpr float kLies = 5.0f;       // seconds on the ground

    struct State
    {
        uint32_t frame = 0, thrown = 0;
        double now = 0.0;
        std::vector<Cloud> clouds;      // the oldest first
        std::vector<Source> sources;
        std::unordered_map<uint32_t, Breath> breaths;
        std::vector<Puff> puffs;
        std::vector<Tree> trees;
        std::vector<Smoke::Gate> gates;
        std::vector<Leaf> leaves;
        std::minstd_rand dice{2412u};
    } g;

    float roll()
    {
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(g.dice);
    }

    void comesOff(const Tree& t, double now)
    {
        const Crown& c = *t.crown;
        const auto in = [](float a, float b) { return 0.01f * (a + (b - a) * roll()); };
        Leaf l;
        l.x = t.x + t.width * in(c.left, c.right);
        l.y = t.y + t.height * in(0.55f * c.top + 0.45f * c.bottom, c.bottom);
        l.row = t.row + (0.02 + 0.13 * roll()) * t.width;       // in front of the trunk: behind it nobody would see it
        l.born = now;
        l.falls = 42.0f + 20.0f * roll();
        l.swings = 9.0f + 11.0f * roll();
        l.pace = 1.9f + 1.0f * roll();
        l.turns = (roll() < 0.5f ? -1.0f : 1.0f) * (0.5f + 1.3f * roll());
        l.size = 1.05f + 0.5f * roll();
        l.own = 6.2831853f * roll();
        // Most have the color of the crown, some have turned further: orange, brown.
        const float light = 0.82f + 0.38f * roll(), turned = roll(), red = 0.26f * turned * turned * std::min(0.1f * static_cast<float>(c.loses), 1.0f);
        const auto part = [&](float v) { return static_cast<uint32_t>(std::clamp(v * light, 0.0f, 255.0f)); };
        l.color = part(c.red * (1.0f + 0.4f * red)) << 16 | part(c.green * (1.0f - red)) << 8 | part(c.blue * (1.0f - 1.6f * red));
        g.leaves.push_back(l);
    }

    // 0..1, always the same for the same place.
    float chance(double x, double y, uint32_t salt)
    {
        uint32_t h = static_cast<uint32_t>(static_cast<int64_t>(std::floor(x / 24.0))) * 1664525u + static_cast<uint32_t>(static_cast<int64_t>(std::floor(y / 24.0))) * 1013904223u + salt;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;
    }

    // How much a house burns at an hour: in the morning, at noon and most in the evening; no two at the same time.
    float hearth(float hour, float own, float cold)
    {
        const auto around = [&](float when, float wide) {
            const float d = std::remainder(hour + 1.8f * (own - 0.5f) - when, 24.0f) / wide;
            return std::exp(-d * d);
        };
        const float burns = 0.35f + 0.65f * std::max({around(7.2f, 1.9f), 0.85f * around(12.3f, 1.3f), around(20.0f, 3.4f)});
        return std::max(burns, 0.9f * cold);
    }
}

void Smoke::begin()
{
    ++g.frame;
    g.sources.clear();
    g.trees.clear();
}

void Smoke::gate(const Gate& gate)
{
    if (g.gates.size() < 8)
    {
        g.gates.push_back(gate);
    }
}

bool Smoke::burns(uint32_t number)
{
    // Asked of everything that is drawn.
    static const auto s_all = [] {
        std::bitset<32768> all;
        for (const Mouthed& m : kMouths)
        {
            all.set(m.number);
        }
        return all;
    }();
    return Config::render.smoke && number < s_all.size() && s_all[number];
}

void Smoke::over(uint32_t number, double left, double top, double row)
{
    if (const Mouthed* m = find(number); m && g.sources.size() < 64)
    {
        g.sources.push_back({left + 0.5 * m->x, top + 0.5 * m->y, row, 0.5f * static_cast<float>(m->width), m->grill});
    }
}

bool Smoke::sheds(uint32_t number)
{
    // Asked of everything that is drawn.
    static const auto s_all = [] {
        std::bitset<32768> all;
        for (const Crown& c : kCrowns)
        {
            all.set(c.number);
        }
        return all;
    }();
    return Config::render.leaves && number < s_all.size() && s_all[number];
}

void Smoke::tree(uint32_t number, double left, double top, double width, double height, double row)
{
    if (const Crown* c = crown(number); c && g.trees.size() < 512)
    {
        g.trees.push_back({c, left, top, row, static_cast<float>(width), static_cast<float>(height)});
    }
}

bool Smoke::alive(uint32_t type)
{
    return !std::binary_search(std::begin(kBreathless), std::end(kBreathless), type);
}

void Smoke::breathes(uint32_t id, const Mouth& mouth)
{
    Breath& b = g.breaths[id];
    b.known = b.known && g.frame - b.frame < 30;
    b.mouth = mouth;
    b.frame = g.frame;
}

void Smoke::kicks(const Kick& kick)
{
    if (!(kick.force > 0.03f))
    {
        return;
    }
    if (g.clouds.size() >= kClouds)
    {
        g.clouds.erase(g.clouds.begin());
    }
    g.clouds.push_back({kick, g.now, chance(24.0 * ++g.thrown, 0.0, 53u)});
}

void Smoke::gather(DDrawRhi::Luce::View& v, float width, float height, double now)
{
    g.puffs.clear();
    const float passed = static_cast<float>(now - g.now);
    g.now = now;
    v.puff = nullptr;
    v.puffs = 0;
    std::erase_if(g.clouds, [&](const Cloud& c) { return !(now >= c.born) || now - c.born > 2.0; });
    std::erase_if(g.leaves, [&](const Leaf& l) { return !(now >= l.born - 5.0) || now - l.born > (l.row - l.y) / l.falls + kLies; });
    Sunbeams::gather(v, width, height, now, g.puffs);
    for (const Gate& gate : v.placed ? std::span<const Gate>(g.gates) : std::span<const Gate>())
    {
        const float x = static_cast<float>((gate.x - v.cornerX) * v.art), row = static_cast<float>((gate.row - v.cornerY) * v.art), half = gate.half * v.art;
        if (gate.open > 0.005f && x > -2.1f * half && x < width + 2.1f * half && row > -1.05f * half && row < height + 5.2f * half)
        {
            g.puffs.push_back({x, row, row, half, std::min(gate.open, 1.0f), gate.flash, gate.seed, 10.0f});
        }
    }
    g.gates.clear();
    if (v.dungeon || !v.placed)
    {
        g.leaves.clear();
        v.puff = g.puffs.data();
        v.puffs = static_cast<uint32_t>(g.puffs.size());
        return;
    }
    const double art = v.art;
    const auto across = [&](double x) { return static_cast<float>((x - v.cornerX) * art); };
    const auto down = [&](double y) { return static_cast<float>((y - v.cornerY) * art); };
    const auto cold = [&](double x, double y) {
        const float wx = static_cast<float>(x), wy = static_cast<float>(y);
        return std::max(v.cover > 0.0f ? v.cover * Snowfall::takes(wx, wy) : 0.0f, Snowfall::painted(wx, wy));
    };
    const auto seen = [&](float x, float y, float around, float above) {
        return x > -around && x < width + around && y > -20.0f && y - above < height;
    };
    // The wind takes it along, and breathes itself.
    const float gust = static_cast<float>(std::sin(now * 0.45) + 0.6 * std::sin(now * 0.173 + 2.0));
    const auto leans = [&](float own) { return 1.7f * v.wind * (1.0f + 0.22f * gust) + 0.07f * (own - 0.5f); };

    size_t chimneys = 0;
    for (const Source& c : g.sources)
    {
        const float x = across(c.x), y = down(c.y), own = chance(c.x, c.y, 11u);
        if (chimneys >= 12 || !seen(x, y, 200.0f * v.art, 200.0f * v.art))
        {
            continue;
        }
        const float burns = c.grill ? 0.26f : 0.46f * hearth(v.hour, own, std::min(1.6f * cold(c.x, c.y), 1.0f));
        g.puffs.push_back({x, y, down(c.row), c.width * v.art, burns, leans(own), 1.0f + 60.0f * own, c.grill ? 1.0f : 0.0f});
        ++chimneys;
    }
    // The fires on the ground (WorldLight's gatherLamps): those the game's own table has, and the large flames it draws as objects.
    size_t fires = 0;
    for (uint32_t i = 0; Config::render.smoke && i < v.lamps && fires < 8; ++i)
    {
        using DDrawRhi::Luce::Lamp;
        const Lamp& l = v.lamp[i];
        const bool flame = l.phase >= Lamp::Drawn && l.phase < Lamp::Glow && l.radius > 395.0f * v.art && l.height < 60.0f * v.art;
        const float burns = flame ? 1.0f : l.phase >= Lamp::Glow && l.phase < Lamp::Still ? l.fire : 0.0f;
        const float x = l.x, y = l.row - 38.0f * v.art;
        const bool known = std::any_of(g.sources.begin(), g.sources.end(), [&](const Source& c) {
            return c.grill && std::abs(across(c.x) - x) + std::abs(down(c.y) - l.row) < 110.0f * v.art;
        });
        if (burns < 0.05f || known || !seen(x, y, 150.0f * v.art, 140.0f * v.art))
        {
            continue;
        }
        const float own = chance(v.cornerX + x / art, v.cornerY + l.row / art, 23u);
        g.puffs.push_back({x, y, l.row, 5.0f * v.art, 0.30f * burns * (1.0f + 0.35f * v.rain), leans(own), 1.0f + 60.0f * own, 1.0f});
        ++fires;
    }
    // Everyone breathes at a pace of their own.
    size_t many = 0;
    for (auto& [id, b] : g.breaths)
    {
        const float own = chance(id * 24.0, 0.0, 37u);
        const double pace = 3.1 + 1.1 * own;
        const auto turn = static_cast<int64_t>(std::floor(now / pace + own));
        if (b.frame == g.frame && turn != b.turn)
        {
            b.born = b.known ? now : -100.0;
            b.out = b.mouth;
        }
        if (b.frame == g.frame)
        {
            b.turn = turn;
            b.known = true;
        }
        const float age = static_cast<float>((now - b.born) / 1.5);
        if (!(age >= 0.0f) || age >= 1.0f || many >= 28)
        {
            continue;
        }
        const float freezes = std::clamp((cold(b.out.x, b.out.row) - 0.25f) * 3.0f, 0.0f, 1.0f);
        if (freezes < 0.02f || WorldLight::underRoof(b.out.x, b.out.row + v.kHalfTile))      // indoors it is warm
        {
            continue;
        }
        const float size = std::clamp(b.out.size / 10.0f, 0.35f, 2.2f), goes = 1.0f - (1.0f - age) * (1.0f - age);
        // It goes where the mouth looks, slower and slower, and rises a little.
        const double ahead = size * (2.0 + 13.0 * goes);
        const float x = across(b.out.x + b.out.dirX * ahead), y = down(b.out.y + 0.45 * b.out.dirY * ahead - 5.0 * size * goes);
        const float r = size * (3.0f + 13.5f * goes) * v.art;
        if (x < -r || y < -r || x > width + r || y > height + r)
        {
            continue;
        }
        g.puffs.push_back({x, y, down(b.out.row), r, 0.62f * freezes * std::pow(1.0f - age, 1.2f) * std::min(age / 0.10f, 1.0f),
            std::atan2(0.45f * b.out.dirY - 0.30f * goes, b.out.dirX),
            1.0f + 60.0f * own + static_cast<float>(turn % 17), 2.0f});
        ++many;
    }
    // It stays behind the runner: the dust rises a little, spreads and hangs there, the snow falls down again. No two alike.
    for (const Cloud& c : g.clouds)
    {
        const Kick& k = c.kick;
        const float gone = static_cast<float>(now - c.born), mine = std::fmod(c.own * 7.31f, 1.0f), other = std::fmod(c.own * 29.7f, 1.0f);
        const float size = std::clamp(k.size / 8.0f, 0.4f, 2.2f) * (0.70f + 0.75f * mine) * (0.65f + 0.35f * k.force);
        const float much = (0.35f + 0.65f * k.force) * (0.55f + 0.45f * other);
        Puff p = {across(k.x), down(k.y), down(k.y), 0.0f, 0.0f, 0.0f, 1.0f + 60.0f * c.own, 0.0f};
        if (k.of != Kick::Of::Dust)
        {
            // Water is gone sooner, and keeps lower than snow.
            const bool snow = k.of == Kick::Of::Snow;
            const float lasts = snow ? 0.8f : 0.55f;
            if (gone >= lasts)
            {
                continue;
            }
            p.width = (snow ? 40.0f : 29.0f) * size * v.art;
            p.dense = (snow ? 0.95f : 0.80f) * much * std::min((lasts - gone) / 0.25f, 1.0f);
            p.leans = gone;
            const float turn = std::atan2(k.dirY, k.dirX) / 6.2831853f;
            p.kind = (snow ? 4.0f : 5.0f) + std::min(turn - std::floor(turn), 0.999f);
        }
        else
        {
            const float age = gone / (1.10f + 0.35f * c.own), goes = 1.0f - (1.0f - age) * (1.0f - age);
            if (age >= 1.0f)
            {
                continue;
            }
            const float back = size * (1.0f + (4.0f + 7.0f * other) * goes), aside = size * (other - 0.5f) * 7.0f * goes;
            p.x += (-k.dirX * back - k.dirY * aside + leans(0.5f) * 14.0f * goes) * v.art;
            p.y += (0.45f * (k.dirX * aside - k.dirY * back) - size * (2.5f + 7.5f * goes)) * v.art;
            p.width = size * (9.0f + 17.0f * goes) * v.art;
            p.dense = 0.85f * much * std::pow(1.0f - age, 1.1f) * std::min(0.25f + age / 0.22f, 1.0f);
            p.leans = 0.35f * (mine - 0.5f);
            p.kind = 3.0f;
        }
        if (p.x > -p.width && p.y > -p.width && p.x < width + p.width && p.y < height + p.width)
        {
            g.puffs.push_back(p);
        }
    }
    // The more the wind blows, the more of them. None where it is winter.
    const float blows = passed > 0.0f && passed < 0.5f ? passed / 9.0f * (0.7f + 1.5f * std::min(std::abs(v.wind) * 3.0f, 1.0f)) : 0.0f;
    for (const Tree& t : g.trees)
    {
        const float x = across(t.x + 0.5 * t.width);
        if (g.leaves.size() < kLeaves && roll() < blows * 0.1f * t.crown->loses && x > -40.0f * v.art && x < width + 40.0f * v.art && down(t.row) > 0.0f
            && down(t.y) < height && cold(t.x + 0.5 * t.width, t.row) < 0.3f)
        {
            // Now and then a gust shakes off a few of them.
            const int torn = roll() < 0.28f ? 2 + static_cast<int>(3.0f * roll()) : 1;
            for (int i = 0; i < torn; ++i)
            {
                comesOff(t, now + i * (0.2 + 0.5 * roll()));
            }
        }
    }
    for (const Leaf& l : g.leaves)
    {
        if (now < l.born)
        {
            continue;
        }
        const float since = static_cast<float>(now - l.born), whole = static_cast<float>(l.row - l.y) / l.falls;
        const float fell = std::min(since, whole), high = (whole - fell) * l.falls, still = std::clamp(1.0f - high / 26.0f, 0.0f, 1.0f);
        const float phase = l.own + l.pace * fell, side = std::sin(phase);
        // To and fro like a pendulum: up a little at each end, and flat there; on its edge through the middle.
        const float gone = l.falls * fell, up = 3.5f * side * side * (1.0f - still);
        const float sx = across(l.x + leans(0.5f) * 0.45f * gone + (l.swings * side) * std::min(fell / 0.8f, 1.0f) * (1.0f - 0.8f * still));
        const float sy = down(l.y + gone - up);
        const float flat = (0.30f + 0.70f * std::abs(side)) * (1.0f - still) + 0.52f * still;
        const float there = std::min(fell / 0.35f, 1.0f) * std::clamp((whole + kLies - since) / 1.5f, 0.0f, 1.0f), wide = 5.0f * l.size * v.art + 1.0f;
        if (sx > -wide && sy > -wide && sx < width + wide && sy < height + wide)
        {
            g.puffs.push_back({sx, sy, down(l.row), wide, there, l.own + l.turns * fell + 0.5f * side * (1.0f - still), static_cast<float>(l.color), 7.0f + 0.99f * flat});
        }
    }
    if (g.frame % 4096 == 0)
    {
        std::erase_if(g.breaths, [](const auto& one) { return g.frame - one.second.frame > 4096; });
    }
    v.puff = g.puffs.data();
    v.puffs = static_cast<uint32_t>(g.puffs.size());
}
