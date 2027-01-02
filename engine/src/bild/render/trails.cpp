#include "render/trails.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <unordered_map>
#include <vector>

#include <d3d.h>

namespace
{
    constexpr double kLasts = 0.14;                     // seconds
    // How fast a weapon turns (1 / s) for a trail to begin, and for all of it. In the game's 500 animations it turns by 9 at most in who runs, by 16 in a parry, by
    // 25 to 70 in a blow (01/01/2027).
    constexpr float kSlow = 14.0f, kFast = 26.0f;

    using Vec = std::array<float, 3>;

    constexpr double kApart = 0.009;                    // edges nearer to one another than this are one

    struct Edge
    {
        double at;
        Vec hilt, point, way;
        float much;         // how much of a blow it was
    };

    struct Blade
    {
        std::deque<Edge> edges;     // the newest first
        uint32_t color = 0;
        uint32_t frame = 0;         // it was last drawn in
    };

    std::unordered_map<uint64_t, Blade> g_blades;
    uint32_t g_frame = 1;

    Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
    float norm(const Vec& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

    // The way one looks at what is drawn with the matrices that are set, in the space it is drawn in.
    Vec sight(IDirect3DDevice7* device)
    {
        D3DMATRIX m[3] = {};
        device->GetTransform(D3DTRANSFORMSTATE_WORLD, &m[0]);
        device->GetTransform(D3DTRANSFORMSTATE_VIEW, &m[1]);
        device->GetTransform(D3DTRANSFORMSTATE_PROJECTION, &m[2]);
        // Where x and y on the screen come from: across both of them is the way in.
        Vec to[2];
        for (int axis = 0; axis < 2; ++axis)
        {
            float v[4];
            for (int i = 0; i < 4; ++i)
            {
                v[i] = (&m[2]._11)[4 * i + axis];
            }
            for (int k = 1; k >= 0; --k)
            {
                float r[4];
                for (int i = 0; i < 4; ++i)
                {
                    const float* const row = &m[k]._11 + 4 * i;
                    r[i] = row[0] * v[0] + row[1] * v[1] + row[2] * v[2] + row[3] * v[3];
                }
                std::copy(r, r + 4, v);
            }
            to[axis] = {v[0], v[1], v[2]};
        }
        Vec in = cross(to[0], to[1]);
        const float l = std::max(norm(in), 1e-12f);
        return {in[0] / l, in[1] / l, in[2] / l};
    }

    Vec mix(const Vec& a, const Vec& b, float t) { return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t}; }

    // Through b and c, as a and d lead there.
    Vec round(const Vec& a, const Vec& b, const Vec& c, const Vec& d, float t)
    {
        Vec r;
        for (int i = 0; i < 3; ++i)
        {
            r[i] = 0.5f * (2.0f * b[i] + (c[i] - a[i]) * t + (2.0f * a[i] - 5.0f * b[i] + 4.0f * c[i] - d[i]) * t * t + (3.0f * b[i] - a[i] - 3.0f * c[i] + d[i]) * t * t * t);
        }
        return r;
    }
}

void Trails::begin()
{
    ++g_frame;
    if (g_blades.size() > 64)
    {
        std::erase_if(g_blades, [](const auto& b) { return g_frame - b.second.frame > 600; });      // whoever held them is gone
    }
}

void Trails::swing(uint64_t who, double seconds, const float (&hilt)[3], const float (&point)[3], const float (&way)[3], uint32_t color)
{
    Blade& b = g_blades[who];
    b.color = color;
    if (!b.edges.empty() && b.edges.front().at == seconds)
    {
        return;         // the game stands still, or it is drawn twice
    }
    if (!b.edges.empty() && (b.edges.front().at > seconds || b.edges.front().at < seconds - 0.1))
    {
        b.edges.clear();        // the clock went back, or it wasn't seen for a while
    }
    while (!b.edges.empty() && b.edges.back().at < seconds - 1.5 * kLasts)
    {
        b.edges.pop_back();
    }
    Edge now{seconds, {hilt[0], hilt[1], hilt[2]}, {point[0], point[1], point[2]}, {way[0], way[1], way[2]}, 0.0f};
    if (b.edges.size() > 1 && seconds - b.edges[1].at < kApart)
    {
        b.edges.pop_front();
    }
    if (!b.edges.empty())
    {
        const Edge& before = b.edges.front();
        float turned = 0.0f, length = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            turned += (now.way[i] - before.way[i]) * (now.way[i] - before.way[i]);
            length += now.way[i] * now.way[i];
        }
        const float pace = std::sqrt(turned / std::max(length, 1e-4f)) / static_cast<float>(seconds - before.at), t = std::clamp((pace - kSlow) / (kFast - kSlow), 0.0f, 1.0f);
        const float due = t * t * (3.0f - 2.0f * t), k = 1.0f - std::exp(-static_cast<float>(seconds - before.at) / 0.02f);
        now.much = before.much + (due - before.much) * k;
    }
    b.edges.push_front(now);
}

void Trails::draw(IDirect3DDevice7* device, uint64_t who, double seconds, const float (&root)[3], float much)
{
    const auto it = g_blades.find(who);
    if (it == g_blades.end() || it->second.frame == g_frame)
    {
        return;
    }
    it->second.frame = g_frame;
    if (it->second.edges.size() < 3)
    {
        return;
    }
    const std::deque<Edge>& e = it->second.edges;
    float most = 0.0f;
    for (const Edge& x : e)
    {
        most = std::max(most, x.much);
    }
    if (most < 0.02f)
    {
        return;
    }
    struct Corner { float x, y, z; DWORD color; };
    // Across the edge: nothing at the hilt, most of it near the point, and a thin end.
    static constexpr float kAcross[4] = {0.22f, 0.58f, 0.88f, 1.0f}, kMuch[4] = {0.0f, 0.40f, 1.0f, 0.0f};
    const Vec in = sight(device);
    static std::array<std::vector<Corner>, 3> strips;
    for (auto& s : strips)
    {
        s.clear();
    }
    const uint32_t rgb = it->second.color & 0xFFFFFF;
    for (size_t i = 0; i + 1 < e.size(); ++i)
    {
        const Edge &a = e[i ? i - 1 : 0], &b = e[i], &c = e[i + 1], &d = e[std::min(i + 2, e.size() - 1)];
        const int fine = std::clamp(static_cast<int>((b.at - c.at) / 0.004), 2, 6);
        for (int k = 0; k < fine + (i + 2 == e.size()); ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(fine);
            const double at = b.at + (c.at - b.at) * t;
            const float age = static_cast<float>(std::clamp((seconds - at) / kLasts, 0.0, 1.0)), fades = much * (1.0f - age) * std::sqrt(1.0f - age) * (b.much + (c.much - b.much) * t);
            const Vec hilt = round(a.hilt, b.hilt, c.hilt, d.hilt, t), point = round(a.point, b.point, c.point, d.point, t);
            // An arc is flat: seen from its side it was a hard white line in the air (02/01/2027).
            const Vec from = mix(a.point, b.point, t), on = mix(c.point, d.point, t), across = cross({point[0] - hilt[0], point[1] - hilt[1], point[2] - hilt[2]}, {on[0] - from[0], on[1] - from[1], on[2] - from[2]});
            const float facing = std::abs(across[0] * in[0] + across[1] * in[1] + across[2] * in[2]) / std::max(norm(across), 1e-6f), open = std::clamp((facing - 0.10f) / 0.22f, 0.0f, 1.0f);
            // And the more of it one sees, the fainter it is: a long sword's was a white wall.
            const float shown = fades * open * open * (3.0f - 2.0f * open) * (0.78f - 0.28f * facing);
            for (int s = 0; s < 3; ++s)
            {
                for (int side = 0; side < 2; ++side)
                {
                    const Vec v = mix(hilt, point, kAcross[s + side]);
                    strips[s].push_back({v[0] + root[0], v[1] + root[1], v[2] + root[2], static_cast<DWORD>(std::lround(255.0f * std::clamp(shown * kMuch[s + side], 0.0f, 1.0f))) << 24 | rgb});
                }
            }
        }
    }
    const std::pair<D3DRENDERSTATETYPE, DWORD> states[] = {{D3DRENDERSTATE_LIGHTING, FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE}, {D3DRENDERSTATE_ALPHATESTENABLE, FALSE},
        {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA}, {D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE}, {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE}};
    DWORD before[std::size(states)], op[4];
    for (size_t i = 0; i < std::size(states); ++i)
    {
        device->GetRenderState(states[i].first, &before[i]);
        device->SetRenderState(states[i].first, states[i].second);
    }
    const std::pair<D3DTEXTURESTAGESTATETYPE, DWORD> stage[4] = {{D3DTSS_COLOROP, D3DTOP_SELECTARG1}, {D3DTSS_COLORARG1, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_SELECTARG1}, {D3DTSS_ALPHAARG1, D3DTA_DIFFUSE}};
    for (size_t i = 0; i < 4; ++i)
    {
        device->GetTextureStageState(0, stage[i].first, &op[i]);
        device->SetTextureStageState(0, stage[i].first, stage[i].second);
    }
    for (auto& s : strips)
    {
        device->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZ | D3DFVF_DIFFUSE, s.data(), static_cast<DWORD>(s.size()), 0);
    }
    for (size_t i = 0; i < 4; ++i)
    {
        device->SetTextureStageState(0, stage[i].first, op[i]);
    }
    for (size_t i = 0; i < std::size(states); ++i)
    {
        device->SetRenderState(states[i].first, before[i]);
    }
}

