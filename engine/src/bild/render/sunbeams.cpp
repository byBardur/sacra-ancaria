#include "pch.h"
#include "render/sunbeams.h"
#include "log.h"
#include "ddrawrhi/luce.h"
#include "settings/config/render.h"

#include <algorithm>
#include <iterator>
#include <tuple>

namespace
{
    struct Pane
    {
        uint16_t number;                // a piece of the room's back wall, and its static's place
        int32_t placeX, placeY;
        int32_t x, row;                 // the middle of the window, the foot of its wall under it
        int16_t half, sill, top, reach; // half its width; its sill and its top over the ground; how far into the house the light may go
    };
#include "render/sunbeams.inc"

    constexpr size_t kShown = 16;       // at once: a hall has nine
    constexpr double kComes = 0.45;     // seconds in which it appears when the house opens

    struct State
    {
        std::vector<const Pane*> drawn;     // this frame's
        std::vector<std::pair<const Pane*, double>> open;   // since when
    } g;
}

void Sunbeams::room(uint32_t number, int32_t x, int32_t y)
{
    if (!Config::render.sunbeams)
    {
        return;
    }
    const auto key = [](const Pane& p) { return std::make_tuple(uint32_t(p.number), p.placeX, p.placeY); };
    const auto wanted = std::make_tuple(number, x, y);
    for (const Pane* p = std::lower_bound(std::begin(kPanes), std::end(kPanes), wanted, [&](const Pane& a, const auto& w) { return key(a) < w; });
        p != std::end(kPanes) && key(*p) == wanted && g.drawn.size() < 4 * kShown; ++p)
    {
        g.drawn.push_back(p);
    }
}

void Sunbeams::gather(const DDrawRhi::Luce::View& v, float width, float height, double now, std::vector<DDrawRhi::Luce::Puff>& puffs)
{
    std::sort(g.drawn.begin(), g.drawn.end());
    g.drawn.erase(std::unique(g.drawn.begin(), g.drawn.end()), g.drawn.end());
    std::erase_if(g.open, [&](const auto& o) { return !std::binary_search(g.drawn.begin(), g.drawn.end(), o.first) || now < o.second; });
    size_t shown = 0;
    for (const Pane* p : g.drawn)
    {
        auto o = std::find_if(g.open.begin(), g.open.end(), [p](const auto& one) { return one.first == p; });
        if (o == g.open.end())
        {
            g.open.emplace_back(p, now);
            o = g.open.end() - 1;
        }
        const float x = static_cast<float>((p->x - v.cornerX) * v.art), row = static_cast<float>((p->row - v.cornerY) * v.art);
        const float lands = std::min(static_cast<float>(p->reach), p->top / 0.36f + 30.0f), reach = (lands + p->half + 20.0f) * v.art;     // it never falls flatter (luce.hlsl)
        if (shown >= kShown || v.dungeon || !v.placed || x + reach < 0.0f || x - 60.0f * v.art > width || row + 0.4f * reach < 0.0f || row - 160.0f * v.art > height)
        {
            continue;
        }
        const float comes = static_cast<float>(std::clamp((now - o->second) / kComes, 0.0, 1.0));
        puffs.push_back({x, row, p->half * v.art, lands * v.art, p->sill * v.art, p->top * v.art, comes * comes * (3.0f - 2.0f * comes), 9.0f});
        ++shown;
    }
    g.drawn.clear();
}
