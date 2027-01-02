// A character in the middle of the view, drawn as the game draws its own: the vertices already in the world's frame (x right, y
// toward the viewer, z up), Direct3D's lighting on, a real Z. The meshes come from motore\esplora\esporta_eroe.py, creatures with the
// pictures of Ancaria's pack ("ERO2") from motore\esplora\mostri.py.
#include "gioco.h"
#include "dati.h"

#include "ddraw9/skin.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/texture_stream.h"
#include "engine/sacred_addr.h"
#include "render/device_proxy.h"
#include "render/footprints.h"
#include "render/world_light.h"
#include "render/arms.h"
#include "render/trails.h"
#include "sacred/render.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <utility>
#include <vector>

namespace
{
    // Pixels at zoom 1 for one unit of a model: across, toward the viewer, up (measured on the game's matrices).
    constexpr float kAcross = 1.92f, kToward = 0.86f, kUp = 1.72f;

    struct Part
    {
        uint32_t width = 0, height = 0;
        std::string name;                       // of Ancaria's picture, or empty, or with a + in front, or ...
        bool shines() const { return !name.empty() && name[0] == '+'; }     // a spell's particles: added to what is there, not lit (note\strumenti_di_prova: magia.py)
        std::vector<uint8_t> pixels;            // BGRA
        std::vector<float> vertices;            // 8 each: position, normal, texture
        IDirectDrawSurface7* texture = nullptr;
        DDraw9::Skin::Mesh* mesh = nullptr;     // ... and for --eroe-scheda
        DDraw9::Skin::Indices* indices = nullptr;
        // "ERO3" (agenti\\personaggi\\strumenti\\banco.py): with the bones of the game's own model, and a pose for every moment.
        std::vector<DDraw9::Skin::Vertex> bound;
        std::vector<WORD> order;
        uint32_t who = 0, bones = 0;
        size_t palette = 0;                     // where its first one is in g_poses, in floats
    };
    std::vector<Part> g_parts;
    std::vector<float> g_poses;                 // ERO3: of every moment the palettes of all parts
    size_t g_poseFloats = 0;                    // ... so many of a moment
    uint32_t g_moments = 0;
    float g_rate = 30.0f;
    std::ifstream g_moves;                      // --moto

    // The file has her in her pose, without bones. For --eroe-scheda every vertex hangs on one of a few made up, each turned
    // and moved its own way, with the bind pose that its bone brings back to the vertex's place: the same picture must come out.
    constexpr uint32_t kBones = 7;
    float g_palette[kBones * 12];               // row-major 3x3, then the translation

    // --eroe-balla: the pose of a moment. Every bone sways about the middle of the figure on top of what makeBones gave it, and all of it walks to and fro.
    float g_rest[kBones * 12];
    void sway(float when)
    {
        for (uint32_t b = 0; b < kBones; ++b)
        {
            const float a = 0.10f * std::sin(5.0f * when), c = std::cos(a), s = std::sin(a);     // all alike: a corner of a triangle has any bone, and would part from its neighbour's
            const float turn[9] = {c, 0, s, 0, 1, 0, -s, 0, c};
            const float* const m = g_rest + b * 12;
            float* const o = g_palette + b * 12;
            for (int r = 0; r < 3; ++r)
            {
                for (int k = 0; k < 3; ++k)
                {
                    o[r * 3 + k] = turn[r * 3] * m[k] + turn[r * 3 + 1] * m[3 + k] + turn[r * 3 + 2] * m[6 + k];
                }
                o[9 + r] = turn[r * 3] * m[9] + turn[r * 3 + 1] * m[10] + turn[r * 3 + 2] * m[11];
            }
            o[9] += 9.0f * std::sin(1.3f * when);
        }
    }

    void makeBones()
    {
        for (uint32_t b = 0; b < kBones; ++b)
        {
            const float t = 0.7f * static_cast<float>(b + 1), c = std::cos(t), s = std::sin(t);
            const float turned[2][9] = {{c, -s, 0, s, c, 0, 0, 0, 1}, {1, 0, 0, 0, c, -s, 0, s, c}};
            std::memcpy(g_palette + b * 12, turned[b & 1], sizeof(turned[0]));
            g_palette[b * 12 + 9] = 17.0f * static_cast<float>(b) - 40.0f;
            g_palette[b * 12 + 10] = 31.0f - 9.0f * static_cast<float>(b);
            g_palette[b * 12 + 11] = 5.0f * static_cast<float>(b);
        }
        std::memcpy(g_rest, g_palette, sizeof(g_rest));
    }

    bool makeSkinned(IDirect3DDevice7* real, Part& p)
    {
        if (p.bones)
        {
            p.mesh = DDraw9::Skin::createMesh(real, p.bound.data(), static_cast<uint32_t>(p.bound.size()));
            p.indices = p.mesh ? DDraw9::Skin::createIndices(real, p.order.data(), static_cast<uint32_t>(p.order.size())) : nullptr;
            return p.indices != nullptr;
        }
        const uint32_t n = static_cast<uint32_t>(p.vertices.size() / 8);
        std::vector<DDraw9::Skin::Vertex> out(n);
        std::vector<WORD> order(n);
        for (uint32_t i = 0; i < n; ++i)
        {
            const float* v = p.vertices.data() + size_t(i) * 8;
            const uint32_t b = (i * 5 + i / 3) % kBones;
            const float* m = g_palette + b * 12;
            DDraw9::Skin::Vertex& o = out[i];
            for (int r = 0; r < 3; ++r)         // the inverse: the transposed turn
            {
                o.position[r] = o.normal[r] = 0.0f;
                for (int k = 0; k < 3; ++k)
                {
                    o.position[r] += m[k * 3 + r] * (v[k] - m[9 + k]);
                    o.normal[r] += m[k * 3 + r] * v[3 + k];
                }
            }
            o.uv[0] = v[6];
            o.uv[1] = v[7];
            const uint8_t bone = static_cast<uint8_t>(b), other = static_cast<uint8_t>((b + 3) % kBones);
            const uint8_t bones[4] = {bone, other, bone, other};
            const float weights[4] = {0.625f, 0.0f, 0.375f, 0.0f};
            std::memcpy(o.bones, bones, sizeof(bones));
            std::memcpy(o.weights, weights, sizeof(weights));
            order[i] = static_cast<WORD>(i);
        }
        p.mesh = DDraw9::Skin::createMesh(real, out.data(), n);
        p.indices = p.mesh ? DDraw9::Skin::createIndices(real, order.data(), n) : nullptr;
        return p.indices != nullptr;
    }
    alignas(16) uint8_t g_object[0x200];
    Gioco::Entry g_entry;

    template <class T>
    void put(size_t offset, const T& v) { std::memcpy(g_object + offset, &v, sizeof(v)); }

    IDirectDrawSurface7* upload(IDirectDraw7* ddraw, const Part& p)
    {
        DDSURFACEDESC2 desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
        desc.dwWidth = p.width;
        desc.dwHeight = p.height;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        IDirectDrawSurface7* s = nullptr;
        if (!p.name.empty() && !p.shines())
        {
            const DDrawRhi::AncariaPack::Picture* const picture = DDrawRhi::AncariaPack::find(p.name);
            if (!picture)
            {
                // The game's own.
                const uint32_t own = Dati::texture(p.name);
                Sacred::cTexture* const t = own ? (*Sacred::Addr::g_pTextureManager)->get(own) : nullptr;
                if (!t || !t->surface)
                {
                    LOG("Esplora: no picture {}", p.name);
                    return nullptr;
                }
                return t->surface;
            }
            desc.dwWidth = picture->width / 2;
            desc.dwHeight = picture->height / 2;
            DDrawRhi::TextureStream::Source source;
            source.type = 6;
            source.width = static_cast<uint16_t>(desc.dwWidth);
            source.height = static_cast<uint16_t>(desc.dwHeight);
            source.picture = picture;
            source.hints = DDrawRhi::Figures::hintsOf(p.name);
            if (FAILED(ddraw->CreateSurface(&desc, &s, nullptr)) || !DDrawRhi::Surface::from(s)->stream(source))
            {
                return nullptr;
            }
            DDrawRhi::Surface::from(s)->finishLoading();
            return s;
        }
        if (FAILED(ddraw->CreateSurface(&desc, &s, nullptr)))
        {
            return nullptr;
        }
        DDSURFACEDESC2 locked{};
        locked.dwSize = sizeof(locked);
        if (FAILED(s->Lock(nullptr, &locked, DDLOCK_WAIT, nullptr)))
        {
            s->Release();
            return nullptr;
        }
        for (uint32_t y = 0; y < p.height; ++y)
        {
            std::memcpy(static_cast<uint8_t*>(locked.lpSurface) + size_t(y) * locked.lPitch, p.pixels.data() + size_t(y) * p.width * 4, size_t(p.width) * 4);
        }
        s->Unlock(nullptr);
        return s;
    }
}

bool Gioco::Hero::load(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    char magic[4];
    uint32_t parts = 0;
    if (f.read(magic, 4) && std::memcmp(magic, "ERO3", 4) == 0)
    {
        f.read(reinterpret_cast<char*>(&parts), 4);
        f.read(reinterpret_cast<char*>(&g_moments), 4);
        f.read(reinterpret_cast<char*>(&g_rate), 4);
        if (!f || parts > 2048 || g_moments == 0 || !(g_rate > 0.0f))
        {
            return false;
        }
        g_parts.resize(parts);
        g_poseFloats = 0;
        for (Part& p : g_parts)
        {
            char name[32] = {};
            uint32_t head[4];
            if (!f.read(name, sizeof(name)) || !f.read(reinterpret_cast<char*>(head), sizeof(head)) || head[1] > 65535 || head[2] > 65535 || head[3] > 256)
            {
                g_parts.clear();
                return false;
            }
            p.name.assign(name, strnlen(name, sizeof(name)));
            p.who = head[0];
            p.bones = head[3];
            p.bound.resize(head[1]);
            p.order.resize(head[2]);
            static_assert(sizeof(DDraw9::Skin::Vertex) == 52);
            f.read(reinterpret_cast<char*>(p.bound.data()), std::streamsize(p.bound.size() * sizeof(DDraw9::Skin::Vertex)));
            f.read(reinterpret_cast<char*>(p.order.data()), std::streamsize(p.order.size() * sizeof(WORD)));
            p.palette = g_poseFloats;
            g_poseFloats += size_t(p.bones) * 12;
        }
        g_poses.resize(g_poseFloats * g_moments);
        f.read(reinterpret_cast<char*>(g_poses.data()), std::streamsize(g_poses.size() * sizeof(float)));
        settings.heroOnCard = true;
        return static_cast<bool>(f);
    }
    f.seekg(0);
    if (!f.read(magic, 4) || (std::memcmp(magic, "EROE", 4) != 0 && std::memcmp(magic, "ERO2", 4) != 0) ||
        !f.read(reinterpret_cast<char*>(&parts), 4) || parts > 256)
    {
        return false;
    }
    g_parts.resize(parts);
    for (Part& p : g_parts)
    {
        uint32_t head[3];
        char name[32] = {};
        if (magic[3] == '2' && f.read(name, sizeof(name)))
        {
            p.name.assign(name, strnlen(name, sizeof(name)));
        }
        if (!f.read(reinterpret_cast<char*>(head), sizeof(head)) || head[0] > 4096 || head[1] > 4096 || head[2] > 65535)
        {
            g_parts.clear();
            return false;
        }
        p.width = head[0];
        p.height = head[1];
        p.pixels.resize(p.name.empty() || p.shines() ? size_t(p.width) * p.height * 4 : 0);
        p.vertices.resize(size_t(head[2]) * 8);
        f.read(reinterpret_cast<char*>(p.pixels.data()), std::streamsize(p.pixels.size()));
        f.read(reinterpret_cast<char*>(p.vertices.data()), std::streamsize(p.vertices.size() * sizeof(float)));
    }
    return static_cast<bool>(f);
}

bool Gioco::Hero::moves(const std::string& path)
{
    g_moves.open(path, std::ios::binary);
    return static_cast<bool>(g_moves);
}

void Gioco::Hero::step()
{
    uint32_t prints = 0;
    if (!g_moves.is_open() || !g_moves.read(reinterpret_cast<char*>(&prints), sizeof(prints)))
    {
        return;
    }
    for (float p[8]; prints > 0 && g_moves.read(reinterpret_cast<char*>(p), sizeof(p)); --prints)
    {
        Footprints::add(p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
    }
    for (Part& p : g_parts)
    {
        g_moves.read(reinterpret_cast<char*>(p.vertices.data()), std::streamsize(p.vertices.size() * sizeof(float)));
    }
}

bool Gioco::Hero::there() { return !g_parts.empty(); }

// The entry of the draw list: the game's own function draws it, with SacredBild's hook on it.
void Gioco::Hero::draw(const Entry& entry)
{
    g_entry = entry;
    put(0x0C, uint32_t(1));
    put(0x10, settings.heroType);
    put(0x7C, 0.0f);
    put(0x80, 0.0f);
    put(0x84, 0.0f);
    put(0xF0, 0.0f);
    // The trees drawn after her go transparent about the middle of what is seen of her (view +0x96B3C, SacredBild's Circle). In a film
    // (--moto) nobody stands in the middle.
    uint8_t* v = view();
    int32_t n;
    std::memcpy(&n, v + 0x96FEC, 4);
    if (n >= 0 && n < 99 && !g_moves.is_open())
    {
        const int16_t at[2] = {static_cast<int16_t>(entry.x), static_cast<int16_t>(entry.y - 61.0f / settings.zoom)};
        std::memset(v + 0x96B3C + n * 12, 0, 12);
        std::memcpy(v + 0x96B3C + n * 12, at, 4);
        ++n;
        std::memcpy(v + 0x96FEC, &n, 4);
    }
    Sacred::Addr::cObject3D_drawModel(g_object, device(), nullptr, nullptr, 0, 0);
    if (!settings.sign.empty())
    {
        sign(device());
    }
}

// As the game draws it (ENG 004090D0): upright over the head, once with its color, once more added in a beat.
void Gioco::Hero::sign(IDirect3DDevice7* d)
{
    static uint32_t s_picture = 0;
    s_picture = s_picture ? s_picture : Dati::texture(settings.sign);
    Sacred::cTexture* const t = (*Sacred::Addr::g_pTextureManager)->get(s_picture);
    if (!t)
    {
        ++counts.missing;
        return;
    }
    const float sine = kToward / kAcross, cosine = kUp / kAcross;
    D3DMATRIX world{1, 0, 0, 0, 0, -sine, cosine, 0, 0, -cosine, -sine, 0, 0, 0, 66.0f, 1}, before;
    d->GetTransform(D3DTRANSFORMSTATE_WORLD, &before);
    d->SetTransform(D3DTRANSFORMSTATE_WORLD, &world);
    for (const auto& [flag, on] : {std::pair{0x1u, true}, {0x100u, false}, {0x20u, false}, {0x4u, true}, {0x10u, false}, {0x800u, true}, {0x8u, false}, {0x4000u, false}})
    {
        setRenderFlag(flag, on);
    }
    d->SetTexture(0, t->surface);
    struct Corner { float x, y, z; DWORD reserved, color, specular; float u, v; };
    const DWORD color = settings.signDark ? 0xFF3F3F3F : 0xFFFFFF00, beat = static_cast<DWORD>((std::sin(settings.seconds * 5.0) + 1.0) * 127.0) & 255;
    for (int pass = 0; pass < 2; ++pass)
    {
        const DWORD c = pass ? beat << 16 | beat << 8 | beat : color;
        Corner corner[4] = {{-10, 20, 0, 0, c, 0, 0, 1}, {-10, 40, 0, 0, c, 0, 0, 0}, {10, 20, 0, 0, c, 0, 1, 1}, {10, 40, 0, 0, c, 0, 1, 0}};
        if (pass)
        {
            setRenderFlag(0x10, true);
            setRenderFlag(0x8, true);
        }
        d->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZ | D3DFVF_RESERVED1 | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1, corner, 4, 0);
    }
    for (const auto& [flag, on] : {std::pair{0x10u, false}, {0x8u, false}, {0x100u, true}})
    {
        setRenderFlag(flag, on);
    }
    d->SetTransform(D3DTRANSFORMSTATE_WORLD, &before);
}

namespace
{
    // Where a weapon was in the moments before this one, for the arc it leaves (render/trails.h).
    void trail(IDirect3DDevice7* d, const Part& p)
    {
        size_t weapon = 0, kind = 0;
        for (const Part& one : g_parts)
        {
            const bool is = one.name.find("SWORD") != std::string::npos || one.name.find("AXE_") != std::string::npos;
            if (&one == &p && !is)
            {
                return;
            }
            if (&one == &p)
            {
                kind = static_cast<size_t>(std::clamp(Gioco::settings.blades[weapon % 4], 0, 6));
                break;
            }
            weapon += is;
        }
        // Its point is what is farthest from the hand, and the hand is where its bones have their middle.
        float point[3] = {}, far2 = 0.0f;
        for (const auto& v : p.bound)
        {
            const float* const x = reinterpret_cast<const float*>(&v);
            const float r2 = x[0] * x[0] + x[1] * x[1] + x[2] * x[2];
            if (r2 > far2)
            {
                far2 = r2;
                std::copy(x, x + 3, point);
            }
        }
        const uint64_t who = static_cast<uint64_t>(&p - g_parts.data()) + 1;
        const auto last = static_cast<int64_t>(std::max(0.0, Gioco::settings.heroMoment) * g_rate + 1e-4);
        for (int64_t back = std::min<int64_t>(last, static_cast<int64_t>(0.3f * g_rate)); back >= 0; --back)
        {
            const float* const m = g_poses.data() + static_cast<size_t>((last - back) % g_moments) * g_poseFloats + p.palette;
            float hilt[3], tip[3];
            for (int r = 0; r < 3; ++r)
            {
                hilt[r] = m[9 + r];
                tip[r] = m[r * 3] * point[0] + m[r * 3 + 1] * point[1] + m[r * 3 + 2] * point[2] + m[9 + r];
            }
            const float way[3] = {tip[0] - hilt[0], tip[1] - hilt[1], tip[2] - hilt[2]};
            Trails::swing(who, static_cast<double>(last - back) / g_rate, hilt, tip, way, Arms::color(static_cast<int>(kind)));
        }
        const float here[3] = {};
        Trails::draw(d, who, static_cast<double>(last) / g_rate, here, 1.0f);
    }
}

void Gioco::Hero::model(IDirectDraw7* ddraw, IDirect3DDevice7* d)
{
    struct State { D3DRENDERSTATETYPE what; DWORD value, before; };
    State states[] = {{D3DRENDERSTATE_ZENABLE, TRUE}, {D3DRENDERSTATE_ZWRITEENABLE, TRUE}, {D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL},
        {D3DRENDERSTATE_LIGHTING, TRUE}, {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE}, {D3DRENDERSTATE_ALPHATESTENABLE, TRUE},
        {D3DRENDERSTATE_ALPHABLENDENABLE, FALSE}, {D3DRENDERSTATE_AMBIENT, 0xFF808080}, {D3DRENDERSTATE_COLORVERTEX, FALSE}};
    for (State& s : states)
    {
        d->GetRenderState(s.what, &s.before);
        d->SetRenderState(s.what, s.value);
    }
    struct Stage { D3DTEXTURESTAGESTATETYPE what; DWORD value, before; };
    Stage stages[] = {{D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE}, {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
        {D3DTSS_ALPHAOP, D3DTOP_SELECTARG1}, {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_MAGFILTER, D3DTFG_LINEAR},
        {D3DTSS_MINFILTER, D3DTFN_LINEAR}, {D3DTSS_ADDRESSU, D3DTADDRESS_WRAP}, {D3DTSS_ADDRESSV, D3DTADDRESS_WRAP}};
    for (Stage& s : stages)
    {
        d->GetTextureStageState(0, s.what, &s.before);
        d->SetTextureStageState(0, s.what, s.value);
    }
    const float w = static_cast<float>(settings.width), h = static_cast<float>(settings.height), sine = kToward / kAcross, cosine = kUp / kAcross;
    const float unit = 2.0f * kAcross / settings.zoom;
    D3DMATRIX world{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    D3DMATRIX view{1, 0, 0, 0, 0, -sine, -cosine, 0, 0, cosine, -sine, 0, 0, 0, 0, 1};
    // The game's depth: -600..2500 along a view from 1341.6 units away; the ground that far down the screen is nearer.
    const float down = (g_entry.y - 0.5f * h) * settings.zoom / kAcross;
    D3DMATRIX projection{unit / w, 0, 0, 0, 0, unit / h, 0, 0, 0, 0, 1.0f / 3100.0f, 0, 2.0f * (g_entry.x - 0.5f * w) / w, -2.0f * (g_entry.y - 0.5f * h) / h,
        (1941.64f - 2.0f * down) / 3100.0f, 1};
    d->SetTransform(D3DTRANSFORMSTATE_WORLD, &world);
    d->SetTransform(D3DTRANSFORMSTATE_VIEW, &view);
    d->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection);
    D3DMATERIAL7 material{};
    material.diffuse = material.ambient = {1.0f, 1.0f, 1.0f, 1.0f};
    d->SetMaterial(&material);
    D3DLIGHT7 light{};
    light.dltType = D3DLIGHT_DIRECTIONAL;
    light.dcvDiffuse = {0.7f, 0.7f, 0.7f, 1.0f};
    light.dvDirection = {0.5f, -0.4f, -0.77f};
    d->SetLight(0, &light);
    d->LightEnable(0, TRUE);
    static uint32_t poses = 1;
    ++poses;
    int held = 0;
    for (Part& p : g_parts)
    {
        if (settings.blades[0])
        {
            bool weapon = false;
            for (const char* word : {"SWORD", "AXE_", "MAGIERSTAB"})
            {
                weapon = weapon || p.name.find(word) != std::string::npos;
            }
            WorldLight::nextHolds(weapon ? settings.blades[held++ % 4] : 0);
        }
        if (!p.texture)
        {
            p.texture = upload(ddraw, p);
        }
        d->SetTexture(0, p.texture);
        if (p.shines())
        {
            struct Corner { float x, y, z; DWORD color; float u, v; };
            std::vector<Corner> corners;
            for (size_t i = 0; i + 8 <= p.vertices.size(); i += 8)
            {
                const float* const v = &p.vertices[i];
                corners.push_back({v[0], v[1], v[2], 0xFFFFFFFF, v[6], v[7]});
            }
            const std::pair<D3DRENDERSTATETYPE, DWORD> glow[] = {{D3DRENDERSTATE_LIGHTING, FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE},
                {D3DRENDERSTATE_ALPHATESTENABLE, FALSE}, {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA},
                {D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE}};
            DWORD before[std::size(glow)];
            for (size_t i = 0; i < std::size(glow); ++i)
            {
                d->GetRenderState(glow[i].first, &before[i]);
                d->SetRenderState(glow[i].first, glow[i].second);
            }
            for (size_t i = 0; i < corners.size(); i += 6000)
            {
                d->DrawPrimitive(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, &corners[i], DWORD(std::min<size_t>(corners.size() - i, 6000)), 0);
            }
            for (size_t i = 0; i < std::size(glow); ++i)
            {
                d->SetRenderState(glow[i].first, before[i]);
            }
            continue;
        }
        DeviceProxy* proxy = settings.heroOnCard ? DeviceProxy::instance() : nullptr;
        if (proxy)
        {
            if (p.bones)
            {
            }
            else if (!p.indices)
            {
                makeBones();
            }
            else if (settings.heroDances)
            {
                sway(static_cast<float>(settings.heroMoment));
            }
            const float nothing[3 * 8] = {};    // through the proxy: the state held there reaches the device
            d->DrawPrimitive(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, const_cast<float*>(nothing), 3, 0);
            DDraw9::Skin::Draw draw = {};
            if (p.indices || makeSkinned(proxy->real(), p))
            {
                draw.mesh = p.mesh;
                draw.indices = p.indices;
                draw.palette = g_palette;
                draw.bones = kBones;
                draw.paletteId = settings.heroDances ? poses : 1;
                draw.who = settings.heroUnknown ? 0 : 1 + static_cast<uint64_t>(&p - g_parts.data());
                if (p.bones)
                {
                    const uint32_t moment = static_cast<uint32_t>(std::max(0.0, settings.heroMoment) * g_rate + 1e-4) % g_moments;
                    draw.palette = g_poses.data() + moment * g_poseFloats + p.palette;
                    draw.bones = p.bones;
                    draw.paletteId = poses * 4096 + static_cast<uint32_t>(&p - g_parts.data());
                }
                draw.normals = draw.normalizeSkinned = true;
                if (DDraw9::Skin::draw(proxy->real(), draw))
                {
                    if (settings.trails && p.bones)
                    {
                        trail(d, p);
                    }
                    continue;
                }
            }
            LOG("Esplora: the hero could not be skinned on the card");
            ++counts.missing;
        }
        d->DrawPrimitive(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1, p.vertices.data(), DWORD(p.vertices.size() / 8), 0);
    }
    d->LightEnable(0, FALSE);
    d->SetTexture(0, nullptr);
    for (const Stage& s : stages)
    {
        d->SetTextureStageState(0, s.what, s.before);
    }
    for (const State& s : states)
    {
        d->SetRenderState(s.what, s.before);
    }
}
