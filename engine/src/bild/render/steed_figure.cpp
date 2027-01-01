// The mounts of the window (steed_figure.h).
#include "pch.h"
#include "render/steed_figure.h"
#include "ddraw9/skin.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/surface.h"
#include "log.h"
#include "render/device_proxy.h"
#include "render/variety.h"
#include "sacred/object.h"
#include "settings/config/debug.h"

#include <d3d.h>
#include <ddraw.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

namespace
{
    using namespace DDraw9;

    constexpr float kColumnX = 25.0f, kColumnY = 27.9f;             // a tile of the world, in the models' units (angler.cpp)
    constexpr float kEye = 0.24f, kHalf = 0.19f;                    // the eye: radians it looks down, half of what it sees from top to bottom
    constexpr DWORD kWanted = 600;                                  // milliseconds
    constexpr size_t kFigures = 4;                                  // his own and those of a stable

    constexpr D3DRENDERSTATETYPE kStates[] = {D3DRENDERSTATE_ALPHATESTENABLE, D3DRENDERSTATE_ALPHAREF, D3DRENDERSTATE_ALPHAFUNC, D3DRENDERSTATE_ALPHABLENDENABLE,
        D3DRENDERSTATE_SRCBLEND, D3DRENDERSTATE_DESTBLEND, D3DRENDERSTATE_CULLMODE, D3DRENDERSTATE_ZWRITEENABLE};
    constexpr D3DTEXTURESTAGESTATETYPE kStage[] = {D3DTSS_ADDRESSU, D3DTSS_ADDRESSV};

    struct Piece
    {
        Skin::Draw draw{};
        std::vector<float> palette;
        IDirectDrawSurface7* texture = nullptr;
        DWORD states[std::size(kStates)] = {}, stage[std::size(kStage)] = {};
    };

    struct Figure
    {
        uint32_t id = 0;
        DWORD asked = 0;
        std::vector<Piece> pieces;                      // since the last picture
        float x = 0.0f, y = 0.0f, ground = 0.0f;        // where it stands
        float ahead[2] = {1.0f, 0.0f};
        float tint[3] = {1.0f, 1.0f, 1.0f};
        std::array<float, 6> box{};                     // around it, along the way it looks, to its left and up; it follows slowly
        std::array<float, 6> now{};                     // of the pieces
        std::array<float, 6> body{};                    // of those of its own: without what it wears
        bool boxed = false;
        int odd = 0;                                    // so many frames in a row it was far too large
        bool leapt = false;                             // since the last picture it was brought elsewhere
        IDirectDrawSurface7* target = nullptr;
        IDirectDrawSurface7* depth = nullptr;
        int width = 0, height = 0;
        bool there = false;
    };
    constexpr std::array<float, 6> kNone = {1e9f, 1e9f, 1e9f, -1e9f, -1e9f, -1e9f};
    std::vector<Figure> g_figures;
    Figure* g_drawn = nullptr;
    bool g_worn = false;                                // what is drawn is worn by it
    uint32_t g_type = 0;

    float size(const std::array<float, 6>& box) { return std::max({box[3] - box[0], box[4] - box[1], box[5] - box[2]}); }

    void drop(std::vector<Piece>& pieces)
    {
        for (Piece& p : pieces)
        {
            if (p.texture)
            {
                p.texture->Release();
            }
        }
        pieces.clear();
    }

    void drop(IDirectDrawSurface7*& surface)
    {
        if (surface)
        {
            surface->Release();
            surface = nullptr;
        }
    }

    void drop(Figure& f)
    {
        drop(f.pieces);
        drop(f.target);
        drop(f.depth);
        f.there = false;
    }

    IDirectDrawSurface7* surface(IDirectDraw7* draws, DWORD caps, int width, int height)
    {
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = caps | DDSCAPS_VIDEOMEMORY;
        desc.dwWidth = static_cast<DWORD>(width);
        desc.dwHeight = static_cast<DWORD>(height);
        desc.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
        if (caps & DDSCAPS_ZBUFFER)
        {
            desc.ddpfPixelFormat.dwFlags = DDPF_ZBUFFER;
            desc.ddpfPixelFormat.dwZBufferBitDepth = 24;
            desc.ddpfPixelFormat.dwZBitMask = 0x00FFFFFF;
        }
        else
        {
            desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        }
        IDirectDrawSurface7* out = nullptr;
        return SUCCEEDED(draws->CreateSurface(&desc, &out, nullptr)) ? out : nullptr;
    }

    bool stage(Figure& f, IDirect3DDevice7* real, int width, int height)
    {
        if (f.target && f.width == width && f.height == height)
        {
            return true;
        }
        drop(f.target);
        drop(f.depth);
        f.there = false;
        IDirect3D7* direct = nullptr;
        IDirectDraw7* draws = nullptr;
        if (SUCCEEDED(real->GetDirect3D(&direct)) && direct)
        {
            direct->QueryInterface(IID_IDirectDraw7, reinterpret_cast<void**>(&draws));
            direct->Release();
        }
        if (!draws)
        {
            return false;
        }
        f.target = surface(draws, DDSCAPS_3DDEVICE, width, height);
        f.depth = surface(draws, DDSCAPS_ZBUFFER, width, height);
        draws->Release();
        if (!f.target || !f.depth || FAILED(f.target->AddAttachedSurface(f.depth)))
        {
            static bool s_told = false;
            if (!std::exchange(s_told, true))
            {
                LOG("Steed's figure: no picture of {}x{} to draw it on", width, height);
            }
            drop(f.target);
            drop(f.depth);
            return false;
        }
        f.width = width;
        f.height = height;
        return true;
    }

    // Where a point of the stage comes to lie in the picture: x to the right, y toward the eye, z up from the middle of the figure.
    struct Eye
    {
        float cot = 1.0f, away = 100.0f, width = 1.0f, height = 1.0f;

        void at(float x, float y, float z, float& px, float& py) const
        {
            const float up = -std::sin(kEye) * y + std::cos(kEye) * z, far_ = away - (std::cos(kEye) * y + std::sin(kEye) * z);
            px = 0.5f * width + 0.5f * height * cot * x / far_;
            py = 0.5f * height - 0.5f * height * cot * up / far_;
        }
    };

    struct Corner
    {
        float x, y, z, w;
        D3DCOLOR color;
    };

    void ring(IDirect3DDevice7* real, const Eye& eye, float turn, float along, float across, float z, D3DCOLOR middle)
    {
        constexpr int kAround = 40;
        Corner corners[kAround + 2];
        eye.at(0.0f, 0.0f, z, corners[0].x, corners[0].y);
        corners[0].color = middle;
        for (int i = 0; i <= kAround; ++i)
        {
            const float a = 6.2831853f * static_cast<float>(i) / kAround, u = along * std::cos(a), v = across * std::sin(a);
            eye.at(u * std::cos(turn) - v * std::sin(turn), u * std::sin(turn) + v * std::cos(turn), z, corners[i + 1].x, corners[i + 1].y);
            corners[i + 1].color = middle & 0x00FFFFFFu;
        }
        for (Corner& c : corners)
        {
            c.z = 0.0f;
            c.w = 1.0f;
        }
        real->DrawPrimitive(D3DPT_TRIANGLEFAN, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, corners, kAround + 2, 0);
    }

    D3DMATRIX unit()
    {
        D3DMATRIX m{};
        m._11 = m._22 = m._33 = m._44 = 1.0f;
        return m;
    }

    void light(IDirect3DDevice7* real, DWORD which, float x, float y, float z, float red, float green, float blue, float around)
    {
        D3DLIGHT7 l{};
        l.dltType = D3DLIGHT_DIRECTIONAL;
        l.dcvDiffuse = {red, green, blue, 1.0f};
        l.dcvAmbient = {around, around, around, 1.0f};
        l.dvDirection = {x, y, z};
        real->SetLight(which, &l);
        real->LightEnable(which, TRUE);
    }

    void draw(Figure& f, IDirect3DDevice7* real, float degrees)
    {
        const float w = static_cast<float>(f.width), h = static_cast<float>(f.height), turn = (90.0f + degrees) * 0.0174532925f;
        const std::array<float, 6>& b = f.box;
        const float across = 0.5f * std::hypot(b[3] - b[0], b[4] - b[1]), high = b[5] - b[2], middle[3] = {0.5f * (b[0] + b[3]), 0.5f * (b[1] + b[4]), 0.5f * (b[2] + b[5])};
        Eye eye;
        eye.width = w;
        eye.height = h;
        eye.cot = 1.0f / std::tan(kHalf);
        eye.away = eye.cot * std::max(1.06f * across * h / w, 0.56f * (high * std::cos(kEye) + 1.2f * across * std::sin(kEye))) + 0.6f * across;

        real->SetTexture(0, nullptr);
        real->SetTexture(1, nullptr);
        constexpr std::pair<D3DRENDERSTATETYPE, DWORD> kFlat[] = {{D3DRENDERSTATE_ZENABLE, D3DZB_FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE}, {D3DRENDERSTATE_LIGHTING, FALSE},
            {D3DRENDERSTATE_ALPHATESTENABLE, FALSE}, {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA},
            {D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE}, {D3DRENDERSTATE_FOGENABLE, FALSE},
            {D3DRENDERSTATE_SPECULARENABLE, FALSE}, {D3DRENDERSTATE_STENCILENABLE, FALSE}, {D3DRENDERSTATE_CLIPPLANEENABLE, 0}, {D3DRENDERSTATE_SHADEMODE, D3DSHADE_GOURAUD},
            {D3DRENDERSTATE_FILLMODE, D3DFILL_SOLID}, {D3DRENDERSTATE_TEXTUREFACTOR, 0xFFFFFFFF}, {D3DRENDERSTATE_VERTEXBLEND, D3DVBLEND_DISABLE},
            {D3DRENDERSTATE_COLORKEYENABLE, FALSE}, {D3DRENDERSTATE_ZBIAS, 0}};
        for (const auto& [state, value] : kFlat)
        {
            real->SetRenderState(state, value);
        }
        constexpr std::pair<D3DTEXTURESTAGESTATETYPE, DWORD> kPlain[] = {{D3DTSS_COLOROP, D3DTOP_SELECTARG2}, {D3DTSS_COLORARG1, D3DTA_TEXTURE}, {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
            {D3DTSS_ALPHAOP, D3DTOP_SELECTARG2}, {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE}, {D3DTSS_TEXCOORDINDEX, 0},
            {D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE}, {D3DTSS_MAGFILTER, D3DTFG_LINEAR}, {D3DTSS_MINFILTER, D3DTFN_LINEAR}, {D3DTSS_MIPFILTER, D3DTFP_NONE}};
        for (const auto& [state, value] : kPlain)
        {
            real->SetTextureStageState(0, state, value);
        }
        real->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        real->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        // The stage: a dim room, light on its floor, and the shadow of whoever stands there.
        constexpr D3DCOLOR kAbove = 0xFF241F1A, kWall = 0xFF5A4D41, kFloor = 0xFF332B24;
        const float floor = b[2] - middle[2];
        float x = 0.0f, line = 0.0f;
        eye.at(0.0f, -2.6f * across, floor, x, line);
        line = std::clamp(line, 0.3f * h, 0.9f * h);
        const auto band = [&](float top, float bottom, D3DCOLOR upper, D3DCOLOR lower) {
            const Corner corners[4] = {{0.0f, top, 0.0f, 1.0f, upper}, {w, top, 0.0f, 1.0f, upper}, {0.0f, bottom, 0.0f, 1.0f, lower}, {w, bottom, 0.0f, 1.0f, lower}};
            real->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, const_cast<Corner*>(corners), 4, 0);
        };
        band(0.0f, line, kAbove, kWall);
        band(line, h, kWall, kFloor);
        ring(real, eye, 0.0f, 2.3f * across, 2.0f * across, floor, 0x58C8A878);
        const float along = 0.5f * (b[3] - b[0]), aside = 0.5f * (b[4] - b[1]);
        ring(real, eye, turn, 1.12f * along, 1.75f * aside, floor, 0xD0000000);
        ring(real, eye, turn, 0.80f * along, 1.10f * aside, floor, 0x90000000);

        // It, as it stands there: first so that it looks along x, with its middle in the middle, and then turned.
        const float c0 = f.ahead[0], s0 = f.ahead[1], c = std::cos(turn), s = std::sin(turn);
        const float from[2] = {-(f.x * c0 + f.y * s0) - middle[0], -(f.y * c0 - f.x * s0) - middle[1]};
        D3DMATRIX world = unit(), view = unit(), projection{};
        world._11 = c0 * c + s0 * s, world._12 = c0 * s - s0 * c;
        world._21 = s0 * c - c0 * s, world._22 = s0 * s + c0 * c;
        world._41 = from[0] * c - from[1] * s, world._42 = from[0] * s + from[1] * c, world._43 = -f.ground - middle[2];
        view._22 = -std::sin(kEye), view._32 = std::cos(kEye);
        view._23 = -std::cos(kEye), view._33 = -std::sin(kEye), view._43 = eye.away;
        const float nearest = std::max(1.0f, eye.away - 3.0f * across - high), farthest = eye.away + 3.0f * across + high;
        projection._11 = eye.cot * h / w, projection._22 = eye.cot, projection._33 = farthest / (farthest - nearest), projection._34 = 1.0f;
        projection._43 = -nearest * projection._33;
        real->SetTransform(D3DTRANSFORMSTATE_WORLD, &world);
        real->SetTransform(D3DTRANSFORMSTATE_VIEW, &view);
        real->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection);

        D3DMATERIAL7 material{};
        material.dcvDiffuse = material.dcvAmbient = {f.tint[0], f.tint[1], f.tint[2], 1.0f};
        real->SetMaterial(&material);
        for (DWORD i = 0; i < 8; ++i)
        {
            BOOL on = FALSE;
            if (SUCCEEDED(real->GetLightEnable(i, &on)) && on)
            {
                real->LightEnable(i, FALSE);
            }
        }
        light(real, 0, 0.45f, -0.60f, -0.66f, 1.05f, 0.99f, 0.89f, 0.0f);
        light(real, 1, -0.80f, 0.45f, -0.40f, 0.42f, 0.48f, 0.60f, 0.0f);
        constexpr std::pair<D3DRENDERSTATETYPE, DWORD> kLit[] = {{D3DRENDERSTATE_ZENABLE, D3DZB_TRUE}, {D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL}, {D3DRENDERSTATE_LIGHTING, TRUE},
            {D3DRENDERSTATE_AMBIENT, 0xFF6C6A70}, {D3DRENDERSTATE_COLORVERTEX, FALSE}, {D3DRENDERSTATE_NORMALIZENORMALS, TRUE},
            {D3DRENDERSTATE_DIFFUSEMATERIALSOURCE, D3DMCS_MATERIAL}, {D3DRENDERSTATE_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL}};
        for (const auto& [state, value] : kLit)
        {
            real->SetRenderState(state, value);
        }
        real->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        real->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        for (Piece& p : f.pieces)
        {
            for (size_t i = 0; i < std::size(kStates); ++i)
            {
                real->SetRenderState(kStates[i], p.states[i]);
            }
            for (size_t i = 0; i < std::size(kStage); ++i)
            {
                real->SetTextureStageState(0, kStage[i], p.stage[i]);
            }
            real->SetTexture(0, p.texture);
            p.draw.palette = p.palette.data();
            Skin::draw(real, p.draw);
        }
    }

    Figure* of(uint32_t id)
    {
        const auto f = std::ranges::find(g_figures, id, &Figure::id);
        return f != g_figures.end() ? &*f : nullptr;
    }
}

void SteedFigure::wants(uint32_t id)
{
    if (!id)
    {
        return;
    }
    const DWORD now = GetTickCount();
    Figure* f = of(id);
    if (!f)
    {
        if (g_figures.size() >= kFigures)
        {
            const auto oldest = std::ranges::min_element(g_figures, {}, &Figure::asked);
            drop(*oldest);
            g_figures.erase(oldest);
        }
        f = &g_figures.emplace_back();
        f->id = id;
    }
    f->asked = now;
}

void SteedFigure::drawn(const Sacred::cObject* object, float x, float y, float ground)
{
    g_drawn = nullptr;
    if (!object || g_figures.empty())
    {
        return;
    }
    const auto* const o = reinterpret_cast<const uint8_t*>(object);
    const bool worn = (*reinterpret_cast<const uint32_t*>(o + 0x14) & 0x400) != 0;      // by the one at +0x2C
    Figure* const f = of(worn ? *reinterpret_cast<const uint32_t*>(o + 0x2C) : object->id);
    if (!f || GetTickCount() - f->asked > kWanted)
    {
        return;
    }
    // Who sits on it is no part of it.
    if (worn && const_cast<Sacred::cObject*>(object)->asCreature())
    {
        return;
    }
    g_drawn = f;
    g_worn = worn;
    g_type = object->type;
    if (worn)
    {
        return;
    }
    f->leapt = f->leapt || std::hypot(x - f->x, y - f->y) > 1.5f * kColumnX;
    f->x = x;
    f->y = y;
    f->ground = ground;
    const float column = *reinterpret_cast<const float*>(o + 0x70), row = *reinterpret_cast<const float*>(o + 0x74);
    const float ax = kColumnX * (column - row), ay = kColumnY * (column + row), length = std::hypot(ax, ay);
    if (length > 0.001f)
    {
        f->ahead[0] = ax / length;
        f->ahead[1] = ay / length;
    }
    const Variety::Look look = Variety::of(object->type, object->id);
    f->tint[0] = look.red;
    f->tint[1] = look.green;
    f->tint[2] = look.blue;
}

bool SteedFigure::waits()
{
    return g_drawn != nullptr;
}

void SteedFigure::piece(IDirect3DDevice7* real, const Skin::Draw& piece, const float (*points)[3], size_t count)
{
    Figure& f = *g_drawn;
    if (!piece.normals || f.pieces.size() >= 48)
    {
        return;         // its shadow
    }
    IDirectDrawSurface7* texture = nullptr;
    real->GetTexture(0, &texture);
    if (std::ranges::any_of(f.pieces, [&](const Piece& p) { return p.draw.mesh == piece.mesh && p.draw.indices == piece.indices && p.texture == texture; }))
    {
        if (texture)
        {
            texture->Release();
        }
        return;         // it is drawn again: on the water, or as it shines
    }
    if (f.pieces.empty())
    {
        f.now = f.body = kNone;
    }
    std::array<float, 6> own = kNone;
    for (size_t i = 0; i < count; ++i)
    {
        const float x = points[i][0] - f.x, y = points[i][1] - f.y, z = points[i][2] - f.ground;
        const float at[3] = {x * f.ahead[0] + y * f.ahead[1], y * f.ahead[0] - x * f.ahead[1], z};
        for (size_t k = 0; k < 3; ++k)
        {
            own[k] = std::min(own[k], at[k]);
            own[3 + k] = std::max(own[3 + k], at[k]);
        }
    }
    // What it has been given this very moment is drawn once or twice where it lay before. That is no part of it yet, or it gets small for a while to make room.
    if (const std::array<float, 6>& body = f.body[0] < f.body[3] ? f.body : f.box; g_worn && body[0] < body[3])
    {
        const float room = 0.4f * size(body);
        for (size_t k = 0; k < 3; ++k)
        {
            if (own[k] < body[k] - room || own[3 + k] > body[3 + k] + room)
            {
                if (texture)
                {
                    texture->Release();
                }
                return;
            }
        }
    }
    for (std::array<float, 6>* const box : {&f.now, g_worn ? nullptr : &f.body})
    {
        for (size_t k = 0; box && k < 3; ++k)
        {
            (*box)[k] = std::min((*box)[k], own[k]);
            (*box)[3 + k] = std::max((*box)[3 + k], own[3 + k]);
        }
    }
    if (static int s_told = 0; Config::debug.uiTrace && s_told < 60)
    {
        ++s_told;
        LOG("Steed's figure: a piece of {} ({}, type {}): {} bones, {} points; so far {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}", f.id, g_worn ? "worn" : "itself", g_type, piece.bones, count,
            f.now[0], f.now[1], f.now[2], f.now[3], f.now[4], f.now[5]);
    }
    Piece& p = f.pieces.emplace_back();
    p.draw = piece;
    p.palette.assign(piece.palette, piece.palette + static_cast<size_t>(piece.bones) * 12);
    p.draw.who = 0;
    p.draw.vertexColor = false;
    p.draw.diffuse = nullptr;
    p.draw.color = 0xFFFFFFFF;
    p.texture = texture;
    for (size_t i = 0; i < std::size(kStates); ++i)
    {
        real->GetRenderState(kStates[i], &p.states[i]);
    }
    for (size_t i = 0; i < std::size(kStage); ++i)
    {
        real->GetTextureStageState(0, kStage[i], &p.stage[i]);
    }
}

nvrhi::ITexture* SteedFigure::picture(uint32_t id, float turn, int width, int height)
{
    wants(id);
    Figure* const f = of(id);
    DeviceProxy* const proxy = DeviceProxy::instance();
    if (!f || !proxy || width < 16 || height < 16)
    {
        return nullptr;
    }
    IDirect3DDevice7* const real = proxy->real();
    // In the frame that takes it through a gate some of it is still here and some already there: the last picture stays.
    f->odd = f->boxed && !f->pieces.empty() && size(f->now) > 1.8f * size(f->box) ? f->odd + 1 : 0;
    if ((f->odd > 0 && f->odd < 12) || (std::exchange(f->leapt, false) && f->there))
    {
        drop(f->pieces);
    }
    if (!f->pieces.empty() && stage(*f, real, std::min(width, 2048), std::min(height, 2048)))
    {
        const float less = size(f->box) > 1.5f * size(f->now) ? 0.25f : 0.01f;
        for (size_t k = 0; k < 6; ++k)
        {
            // What it needs at once, what it doesn't need any more little by little: it doesn't come and go with every breath.
            const bool more = k < 3 ? f->now[k] < f->box[k] : f->now[k] > f->box[k];
            f->box[k] = f->boxed ? f->box[k] + (f->now[k] - f->box[k]) * (more ? 0.25f : less) : f->now[k];
        }
        f->boxed = true;
        proxy->syncBatch();
        DWORD before = 0;
        IDirectDrawSurface7* target = nullptr;
        if (SUCCEEDED(real->CreateStateBlock(D3DSBT_ALL, &before)) && SUCCEEDED(real->GetRenderTarget(&target)) && target)
        {
            if (SUCCEEDED(real->SetRenderTarget(f->target, 0)))
            {
                real->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF241F1A, 1.0f, 0);
                draw(*f, real, turn);
                f->there = true;
            }
            real->SetRenderTarget(target, 0);
            real->ApplyStateBlock(before);
        }
        if (target)
        {
            target->Release();
        }
        if (before)
        {
            real->DeleteStateBlock(before);
        }
    }
    drop(f->pieces);
    DDrawRhi::Surface* const s = f->there ? DDrawRhi::Surface::from(f->target) : nullptr;
    return s ? s->gpu() : nullptr;
}

void SteedFigure::forget()
{
    g_drawn = nullptr;
    for (Figure& f : g_figures)
    {
        drop(f);
    }
    g_figures.clear();
}
