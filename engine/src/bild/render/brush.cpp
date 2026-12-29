#include "pch.h"
#include "render/brush.h"
#include "log.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr double kReach = 24.0, kWide = 0.8, kMost = 90.0;      // how far from its middle a plant feels who passes: that much, and of half its width so much
    constexpr float kStiff = 11.0f, kDamped = 0.24f;    // the plant's own swing: 1.75 a second

    struct Walker
    {
        double x = 0.0, y = 0.0, seen = -1.0;
        float goesX = 0.0f, goesY = 0.0f;   // pixels a second, down the ground as across it
    };
    struct Mover
    {
        double x, y;
        float across;                       // which way it goes, -1..1
        float hard;                         // how fast, 0..1
    };
    struct Plant
    {
        float at = 0.0f, moves = 0.0f;
        double now = 0.0;
    };
    struct State
    {
        double now = 0.0;
        std::unordered_map<uint32_t, Walker> walkers;
        std::vector<Mover> movers, next;    // the last frame's, left to right; this one's
        std::unordered_map<uint64_t, Plant> plants;     // those that aren't still
    } g;
}

void Brush::frame(double now)
{
    if (now == g.now)
    {
        return;
    }
    g.now = now;
    static double s_told = 0.0;
    if (Config::debug.d3dStats && now - s_told > 2.0)
    {
        s_told = now;
        float most = 0.0f;
        for (const auto& [key, p] : g.plants)
        {
            most = std::max(most, std::abs(p.at));
        }
        LOG("Brush: {} walkers, {} on their way, {} plants pushed, {:.2f} at most", g.walkers.size(), g.next.size(), g.plants.size(), most);
    }
    std::swap(g.movers, g.next);
    g.next.clear();
    std::sort(g.movers.begin(), g.movers.end(), [](const Mover& a, const Mover& b) { return a.x < b.x; });
    std::erase_if(g.plants, [now](const auto& p) { return !(now >= p.second.now) || now - p.second.now > 0.5; });
    if (g.walkers.size() > 256)
    {
        std::erase_if(g.walkers, [now](const auto& w) { return !(now >= w.second.seen) || now - w.second.seen > 2.0; });
    }
}

void Brush::passes(uint32_t id, double x, double y)
{
    if (!Config::render.brush)
    {
        return;
    }
    Walker& w = g.walkers[id];
    const double passed = g.now - w.seen;
    if (passed == 0.0)
    {
        return;     // the body has been there, this is its sword or its hair
    }
    if (!(passed > 0.0) || passed > 0.3)
    {
        w = {x, y, g.now, 0.0f, 0.0f};
        return;
    }
    // Its pace of the last few frames: the game moves some of them in steps.
    const float part = static_cast<float>(1.0 - std::exp(-passed / 0.09));
    const float across = static_cast<float>((x - w.x) / passed), down = static_cast<float>(2.0 * (y - w.y) / passed);
    if (std::abs(across) + std::abs(down) > 2000.0f)        // it was put somewhere else
    {
        w = {x, y, g.now, 0.0f, 0.0f};
        return;
    }
    w.goesX += (across - w.goesX) * part;
    w.goesY += (down - w.goesY) * part;
    w.x = x;
    w.y = y;
    w.seen = g.now;
    const float pace = std::sqrt(w.goesX * w.goesX + w.goesY * w.goesY);
    if (pace > 14.0f && g.next.size() < 96)
    {
        g.next.push_back({x, y, w.goesX / pace, std::min((pace - 14.0f) / 70.0f, 1.0f)});
    }
}

float Brush::pushed(int32_t x, int32_t y, double middle, double row, double half)
{
    if (!Config::render.brush || (g.movers.empty() && g.plants.empty()))
    {
        return 0.0f;
    }
    float push = 0.0f;
    const double reach = std::min(kReach + kWide * half, kMost);
    for (auto m = std::lower_bound(g.movers.begin(), g.movers.end(), middle - reach, [](const Mover& a, double left) { return a.x < left; });
        m != g.movers.end() && m->x < middle + reach; ++m)
    {
        const double dx = middle - m->x, dy = 2.0 * (row - m->y), away = std::sqrt(dx * dx + dy * dy) / reach;
        if (away < 1.0)
        {
            // Aside from who comes by, and along with them.
            const float close = static_cast<float>(1.0 - away * away), aside = static_cast<float>(dx / (std::abs(dx) + 7.0));
            push += close * (0.25f + 0.75f * m->hard) * (0.75f * aside + 0.45f * m->across);
        }
    }
    push = std::clamp(push, -1.0f, 1.0f);
    const uint64_t key = static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y);
    auto p = g.plants.find(key);
    if (p == g.plants.end())
    {
        if (std::abs(push) < 0.02f)
        {
            return 0.0f;
        }
        p = g.plants.emplace(key, Plant{0.0f, 0.0f, g.now}).first;
    }
    Plant& one = p->second;
    float left = static_cast<float>(std::clamp(g.now - one.now, 0.0, 0.1));
    one.now = g.now;
    while (left > 0.0f)
    {
        const float step = std::min(left, 0.008f);
        one.moves += (kStiff * kStiff * (push - one.at) - 2.0f * kDamped * kStiff * one.moves) * step;
        one.at += one.moves * step;
        left -= step;
    }
    const float at = std::clamp(one.at, -1.0f, 1.0f);
    if (push == 0.0f && std::abs(one.at) < 0.006f && std::abs(one.moves) < 0.08f)
    {
        g.plants.erase(p);
        return 0.0f;
    }
    return at;
}
