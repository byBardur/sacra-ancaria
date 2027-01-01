// Fish in the water (shoal.h).
#include "pch.h"
#include "render/shoal.h"
#include "ddrawrhi/luce.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <unordered_map>
#include <vector>

namespace
{
    using DDrawRhi::Luce::Fish;
    using DDrawRhi::Luce::Ring;
    using DDrawRhi::Luce::kFish;
    using DDrawRhi::Luce::kRings;

    // The plane of the water: the world's pixels, those down the picture counted twice.
    struct Point
    {
        double x = 0.0, y = 0.0;
    };

    struct One
    {
        Point at, beside;           // where it is; its place in the school
        float heads = 0.0f;         // where it looks
        float speed = 0.0f;         // pixels a second
        float turns = 0.0f;         // how fast it turns now
        float beats = 0.0f;         // of its tail
        float length = 18.0f, own = 0.0f;
        float shy = 0.0f;           // seconds until something can scare it again
        float there = 0.0f;         // 0..1
        float flees = 0.0f;         // where to
    };

    struct School
    {
        uint32_t block = 0;
        Point at, goal;
        float own = 0.0f;
        std::vector<One> fish;
    };

    struct Wave
    {
        Point at;
        double born;
        float strong;
    };

    struct Tile
    {
        uint8_t depth;
        float seen;
    };

    constexpr float kDeep = 0.36f;
    constexpr size_t kSchools = 10;
    constexpr int kBlock = 8;       // tiles: one school at most in a square of so many

    struct
    {
        uint32_t frame = 0;
        int turn = -1;
        double now = 0.0;
        std::unordered_map<uint32_t, Tile> water;
        std::vector<School> schools;
        std::vector<Wave> waves;
        std::vector<Point> people;
        std::vector<Fish> shown;
        std::vector<Ring> rings;
        std::minstd_rand dice{1224u};
    } g;

    float roll()
    {
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(g.dice);
    }

    uint32_t key(int column, int row)
    {
        return static_cast<uint32_t>(column) << 16 | static_cast<uint32_t>(row & 0xFFFF);
    }

    // Always the same for the same tile.
    uint32_t dice(uint32_t of)
    {
        uint32_t x = of * 2654435761u;
        x = (x ^ (x >> 16)) * 2246822519u;
        x = (x ^ (x >> 13)) * 3266489917u;
        return x ^ (x >> 16);
    }

    Point middle(uint32_t tile)
    {
        const double column = tile >> 16, row = tile & 0xFFFF;
        return {48.0 * (column - row), 48.0 * (column + row + 1.0)};
    }

    // 0..1; 0 where no water is known.
    float deep(const Point& p)
    {
        const double a = p.x / 48.0, b = p.y / 48.0;
        const auto at = g.water.find(key(static_cast<int>(std::floor(0.5 * (b + a))), static_cast<int>(std::floor(0.5 * (b - a)))));
        return at == g.water.end() ? 0.0f : static_cast<float>(at->second.depth) / 255.0f;
    }

    Point from(const Point& p, float heads, float away)
    {
        return {p.x + away * std::cos(heads), p.y + away * std::sin(heads)};
    }

    float around(float angle)
    {
        return std::remainder(angle, 6.2831853f);
    }

    double apart(const Point& a, const Point& b)
    {
        return std::hypot(a.x - b.x, a.y - b.y);
    }

    // Room enough to swim around there.
    bool open(const Point& at)
    {
        int many = 0;
        for (int i = 0; i < 8; ++i)
        {
            many += deep(from(at, 0.7853982f * static_cast<float>(i), 62.0f)) > kDeep;
        }
        return many >= 5;
    }

    void settle(uint32_t block, const Point& at)
    {
        School s;
        s.block = block;
        s.at = s.goal = at;
        const uint32_t h = dice(block ^ 0x5F15u);
        s.own = static_cast<float>(h & 1023) / 1023.0f;
        // Small ones keep together; one in five is a large one alone.
        const bool large = (h >> 10) % 5 == 0;
        const size_t many = large ? 1 : 2 + (h >> 14) % 3;
        for (size_t i = 0; i < many; ++i)
        {
            One f;
            f.own = roll();
            f.length = large ? 50.0f + 9.0f * f.own : 28.0f + 10.0f * f.own;
            f.heads = 6.2831853f * roll();
            f.beside = from({}, 6.2831853f * roll(), i ? 24.0f + 20.0f * roll() : 0.0f);
            f.at = {at.x + f.beside.x, at.y + f.beside.y};
            f.beats = 6.2831853f * roll();
            s.fish.push_back(f);
        }
        g.schools.push_back(std::move(s));
    }

    void swims(One& f, const School& s, float passed)
    {
        const Point aim{s.goal.x + f.beside.x, s.goal.y + f.beside.y};
        const float away = static_cast<float>(apart(aim, f.at)), t = static_cast<float>(std::fmod(g.now, 3600.0));
        float want = away > 12.0f ? static_cast<float>(std::atan2(aim.y - f.at.y, aim.x - f.at.x)) : f.heads;
        want += 0.35f * std::sin(0.9f * t + 40.0f * f.own) + 0.25f * std::sin(1.7f * t + 17.0f * f.own);
        float pace = std::clamp(0.50f * away, 3.0f, 30.0f) * (0.8f + 0.4f * f.own);

        // Whoever comes near makes it dart off, once: then it needs a moment.
        f.shy = std::max(f.shy - passed, 0.0f);
        if (f.shy <= 0.0f)
        {
            for (const Point& p : g.people)
            {
                if (apart(p, f.at) < 105.0)
                {
                    f.flees = static_cast<float>(std::atan2(f.at.y - p.y, f.at.x - p.x)) + 0.9f * (roll() - 0.5f);
                    f.speed = 120.0f + 50.0f * roll();
                    f.shy = 3.0f + 2.5f * roll();
                    break;
                }
            }
        }
        const bool flees = f.speed > 55.0f;
        if (flees)
        {
            want = f.flees;
            pace = 20.0f;
        }
        // Before a bank it takes the way that stays in the water.
        const float ahead = 26.0f + 0.35f * f.speed;
        if (deep(from(f.at, f.heads, ahead)) < kDeep || deep(from(f.at, want, ahead)) < kDeep)
        {
            const float home = static_cast<float>(std::atan2(s.at.y - f.at.y, s.at.x - f.at.x));
            float best = home, least = 1e9f;
            for (const float turn : {0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.6f, -1.6f, 2.3f, -2.3f, 3.1f})
            {
                const float way = want + turn, cost = std::abs(turn) + 0.35f * std::abs(around(way - f.heads));
                if (cost < least && deep(from(f.at, way, ahead)) >= kDeep)
                {
                    least = cost;
                    best = way;
                }
            }
            want = best;
            f.flees = flees ? best : f.flees;
        }
        const float most = 1.5f + 0.045f * f.speed, off = std::clamp(3.0f * around(want - f.heads), -most, most);
        f.turns += (off - f.turns) * (1.0f - std::exp(-7.0f * passed));
        f.heads = around(f.heads + f.turns * passed);
        f.speed += (pace - f.speed) * (1.0f - std::exp(-(f.speed > pace ? 2.2f : 1.6f) * passed));
        f.beats = std::fmod(f.beats + (4.0f + 0.24f * f.speed + 1.6f * std::abs(f.turns)) * passed, 6.2831853f);
        const Point next = from(f.at, f.heads, f.speed * passed);
        if (deep(next) > 0.25f)
        {
            f.at = next;
        }
        else
        {
            f.speed *= std::exp(-6.0f * passed);
        }
    }
}

bool Shoal::asks(int column, int row)
{
    return g.turn >= 0 && ((column + row) & 3) == g.turn;
}

void Shoal::cell(int column, int row, uint32_t depth)
{
    g.water.insert_or_assign(key(column, row), Tile{static_cast<uint8_t>(std::min(depth, 255u)), static_cast<float>(std::fmod(g.now, 7200.0))});
}

void Shoal::walker(double x, double y)
{
    if (!g.schools.empty() && g.people.size() < 64)
    {
        g.people.push_back({x, 2.0 * y});
    }
}

void Shoal::ring(double x, double y, float strong)
{
    if (g.waves.size() < kRings)
    {
        g.waves.push_back({{x, 2.0 * y}, g.now, strong});
    }
}

void Shoal::gather(DDrawRhi::Luce::View& v, float width, float height, double now)
{
    v.fish = nullptr;
    v.ring = nullptr;
    v.fishes = v.rings = 0;
    const float passed = static_cast<float>(now - g.now);
    g.now = now;
    ++g.frame;
    if (!v.wildlife || v.dungeon || !v.placed)
    {
        g.turn = -1;
        g.schools.clear();
        g.waves.clear();
        g.water.clear();
        g.people.clear();
        return;
    }
    g.turn = g.frame % 6 == 0 ? static_cast<int>(g.frame / 6 % 4) : -1;
    const double left = v.cornerX, top = 2.0 * v.cornerY, wide = width / v.art, tall = 2.0 * height / v.art;
    const auto beyond = [&](const Point& p) { return std::max({left - p.x, p.x - left - wide, top - p.y, p.y - top - tall}); };     // how far out of the picture
    if (g.frame % 256 == 0 && g.water.size() > 3000)
    {
        const float t = static_cast<float>(std::fmod(now, 7200.0));
        std::erase_if(g.water, [&](const auto& w) { return std::abs(t - w.second.seen) > 12.0f; });
    }
    std::erase_if(g.schools, [&](const School& s) { return beyond(s.at) > 700.0; });
    // Where there is room for one, every other square has a school: the place in it is a matter of luck.
    if (g.frame % 24 == 23)
    {
        struct Best
        {
            uint32_t luck = 0, tile = 0;
        };
        static std::unordered_map<uint32_t, Best> s_best;
        s_best.clear();
        for (const auto& [tile, water] : g.water)
        {
            const uint32_t block = key(static_cast<int>(tile >> 16) / kBlock, static_cast<int>(tile & 0xFFFF) / kBlock);
            if (water.depth < 96 || dice(block ^ 4u) % 2 == 0)
            {
                continue;
            }
            Best& best = s_best[block];
            const uint32_t luck = dice(tile) | 1u;
            if (luck > best.luck && beyond(middle(tile)) < 420.0 && open(middle(tile)))
            {
                best = {luck, tile};
            }
        }
        size_t many = 0;
        for (const School& s : g.schools)
        {
            many += s.fish.size();
        }
        for (const auto& [block, best] : s_best)
        {
            const bool known = std::any_of(g.schools.begin(), g.schools.end(), [&](const School& s) { return s.block == block; });
            if (best.luck && !known && g.schools.size() < kSchools && many + 4 <= kFish)
            {
                settle(block, middle(best.tile));
                many += g.schools.back().fish.size();
            }
        }
    }
    std::erase_if(g.waves, [&](const Wave& w) { return !(now >= w.born) || now - w.born > 2.4; });
    g.shown.clear();
    g.rings.clear();
    if (passed > 0.0f && passed < 0.5f)
    {
        const float step = std::min(passed, 0.1f), t = static_cast<float>(std::fmod(now, 3600.0));
        // They come up to feed in the morning and in the evening.
        const float feeds = std::max(1.0f - std::abs(v.hour - 6.8f) / 1.8f, 1.0f - std::abs(v.hour - 19.4f) / 2.2f), rises = (0.006f + 0.020f * std::max(feeds, 0.0f)) * (1.0f - std::min(3.0f * v.rain, 1.0f));
        for (School& s : g.schools)
        {
            const float a = 0.10f * t + 31.0f * s.own, b = 0.13f * t + 57.0f * s.own;
            const Point goal{s.at.x + 95.0 * std::sin(a) + 40.0 * std::sin(2.3f * a + 1.0f), s.at.y + 95.0 * std::cos(b) + 40.0 * std::sin(1.9f * b)};
            if (deep(goal) >= kDeep)
            {
                s.goal = goal;
            }
            for (One& f : s.fish)
            {
                swims(f, s, step);
                f.there = std::min(f.there + step / 1.6f, 1.0f);
                if (f.there >= 1.0f && f.speed < 40.0f && g.waves.size() < kRings && roll() < rises * step)
                {
                    g.waves.push_back({from(f.at, f.heads, 0.45f * f.length), now, 0.7f + 0.3f * f.length / 34.0f});
                }
            }
        }
    }
    g.people.clear();
    for (const School& s : g.schools)
    {
        for (const One& f : s.fish)
        {
            if (g.shown.size() < kFish && f.there > 0.02f && beyond(f.at) < f.length)
            {
                const float under = std::clamp((deep(f.at) - 0.18f) / 0.3f, 0.0f, 1.0f);
                g.shown.push_back({static_cast<float>((f.at.x - left) * v.art), static_cast<float>(0.5 * (f.at.y - top) * v.art), std::cos(f.heads), std::sin(f.heads),
                    f.length * v.art, f.beats, std::clamp(0.30f * f.turns, -0.55f, 0.55f), f.there * under * (0.78f + 0.16f * f.own)});
            }
        }
    }
    for (const Wave& w : g.waves)
    {
        if (g.rings.size() < kRings && beyond(w.at) < 60.0)
        {
            g.rings.push_back({static_cast<float>((w.at.x - left) * v.art), static_cast<float>(0.5 * (w.at.y - top) * v.art), static_cast<float>(now - w.born), w.strong});
        }
    }
    v.fish = g.shown.data();
    v.fishes = static_cast<uint32_t>(g.shown.size());
    v.ring = g.rings.data();
    v.rings = static_cast<uint32_t>(g.rings.size());
}
