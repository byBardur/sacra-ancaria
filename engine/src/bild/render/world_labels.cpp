#include "world_labels.h"
#include "ddrawrhi/names.h"
#include "device_proxy.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "font_shadow.h"
#include "fvf.h"
#include "log.h"
#include "patch.h"
#include "sacred/world.h"
#include "settings/config/ddraw.h"
#include "settings/config/ui.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
    using namespace Sacred;

    decltype(Addr::cWorldView_drawOverheadLabels)::Ptr g_orig = nullptr;

    thread_local bool t_active = false;
    thread_local bool t_keeps = false;
    thread_local bool t_anchored = false;
    thread_local float t_anchorX = 0.0f, t_anchorY = 0.0f;
    thread_local std::vector<uint8_t> t_buffer;
    float g_besideX = 0.0f, g_besideY = 0.0f;
    bool g_begun = false;                               // between begin() and draw()
    std::vector<DDrawRhi::Names::Quad> g_kept;          // in the game's order: a name's band, then its letters

    float factor()
    {
        if (Config::ui.labelScale > 0.0f)
        {
            return std::clamp(Config::ui.labelScale, 1.0f, 8.0f);
        }
        return std::clamp(static_cast<float>(Resolution::height()) / 1080.0f, 1.0f, 8.0f);
    }

    void __fastcall hookLabels(cWorldView* self, void* edx, IDirect3DDevice7* device)
    {
        const bool outer = !t_active;
        if (outer)
        {
            t_keeps = g_begun && Config::ddraw.nvrhi && device && device == DeviceProxy::instance() && DDrawRhi::Names::ready();
            t_active = t_keeps || factor() > 1.001f || g_besideX != 0.0f || g_besideY != 0.0f;
        }
        t_anchored = false;
        g_orig(self, edx, device);
        if (outer)
        {
            t_active = t_keeps = false;
        }
    }
}

void WorldLabels::install()
{
    if (!Addr::cWorldView_drawOverheadLabels)
    {
        return;
    }
    Patch::hook(g_orig, Addr::cWorldView_drawOverheadLabels, &hookLabels, "cWorldView::drawOverheadLabels");
    LOG("WorldLabels: scale {:.2f}", factor());
}

bool WorldLabels::active()
{
    return t_active;
}

void WorldLabels::begin()
{
    g_begun = true;
    g_kept.clear();
}

bool WorldLabels::keep(D3DPRIMITIVETYPE type, DWORD fvf, const void* verts, DWORD count, IDirectDrawSurface7* texture)
{
    if (!t_keeps || type != D3DPT_TRIANGLESTRIP || count != 4 || !verts || !Fvf::pretransformed(fvf) || !(fvf & D3DFVF_DIFFUSE) || (texture && !Fvf::texCount(fvf)))
    {
        return false;
    }
    const auto* const bytes = static_cast<const uint8_t*>(verts);
    const UINT stride = Fvf::stride(fvf), uv = texture ? Fvf::texCoordOffset(fvf, 0) : 0;
    const auto corner = [&](DWORD i, UINT offset) { return reinterpret_cast<const float*>(bytes + size_t(i) * stride + offset); };
    // Two corners across from each other are all there is to an upright one.
    for (DWORD i = 0; i < 4; ++i)
    {
        const float *const a = corner(i, 0), *const b = corner(3 - i, 0);
        if (a[0] < b[0] && a[1] < b[1])
        {
            const DWORD other = i ^ 1;
            const float *const c = corner(other, 0), *const d = corner(3 - other, 0);
            if (!((c[0] == a[0] && c[1] == b[1] && d[0] == b[0] && d[1] == a[1]) || (c[0] == b[0] && c[1] == a[1] && d[0] == a[0] && d[1] == b[1])))
            {
                return false;
            }
            const float *const s = texture ? corner(i, uv) : nullptr, *const t = texture ? corner(3 - i, uv) : nullptr;
            g_kept.push_back({a[0], a[1], b[0], b[1], s ? s[0] : 0.0f, s ? s[1] : 0.0f, t ? t[0] : 0.0f, t ? t[1] : 0.0f,
                *reinterpret_cast<const uint32_t*>(corner(i, 16)), texture});
            return true;
        }
    }
    return true;        // nothing of it is to be seen
}

void WorldLabels::draw()
{
    DeviceProxy* const proxy = DeviceProxy::instance();
    g_begun = false;
    if (g_kept.empty() || !proxy)
    {
        return;
    }
    // As scale() has them.
    const float s = factor();
    float x = 0.0f, y = 0.0f;
    bool anchored = false;
    for (DDrawRhi::Names::Quad& q : g_kept)
    {
        if (!q.page || !anchored)
        {
            x = (q.x0 + q.x1) * 0.5f;
            y = q.y1;
            anchored = true;
        }
        const float high = q.y1 - q.y0;
        q.x0 = x + (q.x0 - x) * s + g_besideX;
        q.x1 = x + (q.x1 - x) * s + g_besideX;
        q.y0 = y + (q.y0 - y) * s + g_besideY;
        q.y1 = y + (q.y1 - y) * s + g_besideY;
        FontShadow::showTail(q.page, q.y0, q.y1, q.v0, q.v1, high);
    }
    proxy->syncBatch();
    DDrawRhi::Names::draw(proxy->real(), g_kept, {s, static_cast<float>(Config::ui.labelBand) * 0.01f, static_cast<float>(Config::ui.labelShadow) * 0.01f});
    g_kept.clear();
}

void WorldLabels::beside(float x, float y)
{
    g_besideX = x;
    g_besideY = y;
}

const void* WorldLabels::scale(const void* verts, DWORD count, DWORD stride, bool textured)
{
    if (!t_active || !verts || count == 0 || stride < 8)
    {
        return verts;
    }
    t_buffer.resize(size_t(stride) * count);
    std::memcpy(t_buffer.data(), verts, t_buffer.size());
    float minX = 1e30f, maxX = -1e30f, maxY = -1e30f;
    for (DWORD i = 0; i < count; ++i)
    {
        const auto* p = reinterpret_cast<const float*>(t_buffer.data() + size_t(i) * stride);
        minX = std::min(minX, p[0]);
        maxX = std::max(maxX, p[0]);
        maxY = std::max(maxY, p[1]);
    }
    if (!textured || !t_anchored)
    {
        t_anchorX = (minX + maxX) * 0.5f;
        t_anchorY = maxY;
        t_anchored = true;
    }
    const float s = factor();
    for (DWORD i = 0; i < count; ++i)
    {
        auto* p = reinterpret_cast<float*>(t_buffer.data() + size_t(i) * stride);
        p[0] = t_anchorX + (p[0] - t_anchorX) * s + g_besideX;
        p[1] = t_anchorY + (p[1] - t_anchorY) * s + g_besideY;
    }
    return t_buffer.data();
}
