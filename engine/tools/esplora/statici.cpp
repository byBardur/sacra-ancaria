// render/world_statics.cpp compiled once more, to reach what the DLL reads out of the game's code: here its functions and
// constants are this file's.
#include "render/world_statics.cpp"
#include "dati.h"
#include "gioco.h"

namespace Finto
{
    void* __fastcall staticObject(void*, void*, uint32_t id) { return const_cast<uint8_t*>(Dati::staticRecord(id)); }
    uint8_t* __fastcall sprite(void*, void*, int32_t id) { return Gioco::item(static_cast<uint32_t>(id)); }
    void __fastcall footprint(void* view, void*, IDirect3DDevice7* device, void* desc, uint32_t x, uint32_t y);
    void __fastcall recordLight(void*, void*, int32_t x, int32_t y, uint32_t value) { Gioco::addLight(x, y, static_cast<int32_t>(value)); }
    uint8_t* __cdecl timer() { return Gioco::timer(); }
    void* __cdecl frames() { return Gioco::view(); }
    uint32_t* __fastcall frame(void*, void*, uint32_t index)
    {
        const Dati::Frame* f = Dati::frame(index);
        return f ? const_cast<uint32_t*>(&f->count) : nullptr;
    }
    float* __fastcall frameQuads(void*, void*, uint32_t index)
    {
        const Dati::Frame* f = Dati::frame(index);
        return f ? reinterpret_cast<float*>(const_cast<Dati::FrameQuad*>(f->quads.data())) : nullptr;
    }
    uint32_t __fastcall renderFlag(void*, void*, uint32_t flag, uint32_t on)
    {
        Gioco::setRenderFlag(flag, on != 0);
        return 0;
    }
    uint32_t __fastcall lightAt(void*, void*, int32_t, int32_t, int32_t) { return Gioco::lightColor(); }
    // 0x6288A0: the depth of the models' projection at a screen row, for a point that high over the ground.
    float __fastcall spriteDepth(void* view, void*, float y, float height)
    {
        const float half = 200.0f * static_cast<float>(Gioco::settings.height) / 768.0f;
        const float back = std::sqrt(1200.0f * 1200.0f + 600.0f * 600.0f) + 600.0f;
        return (2.0f * zoom(static_cast<uint8_t*>(view)) * (half - y * 400.0f / 768.0f) - height * std::sqrt(5.0f) + back) / 3100.0f + 0.002f;
    }
    bool __fastcall halfTexel(void*, void*) { return false; }
    void __fastcall flush(void*, void*, IDirect3DDevice7*) {}
    void* __cdecl renderFlags() { return Gioco::view(); }
    void* __cdecl lightObject() { return Gioco::lightObject(); }
    uint32_t __fastcall shadowColor(void*, void*) { return 0x80000000u; }
    void* __cdecl soundManager() { return Gioco::view(); }
    void __fastcall soundUpdate(void*, void*, uint32_t, int32_t, int32_t) {}
    void __cdecl mapToWorld(float* out, const float* in)
    {
        out[0] = in[0];
        out[1] = in[1];
        out[2] = in[2];
    }
    void* __cdecl texturePak() { return Gioco::view(); }
    uint32_t __fastcall textureHandle(void*, void*, const char*) { return 0; }
    uint32_t __fastcall lightFlags(void*, void*) { return Gioco::lightObject()[0x10]; }

    float half[2], size[2];
    const float shadowCell = 1.0f / 16.0f;
    const float* pHalfW = &half[0];
    const float* pHalfH = &half[1];
    const float* pWidth = &size[0];
    const float* pHeight = &size[1];
    int32_t center[2];
    const float zero = 0.0f, one = 1.0f, full = 255.0f, texel = 1.0f / 256.0f, fadeRadius = 190.0f, fadeMin = 50.0f, fadeMax = 0.8f;
    const float cellSpan = 256.0f, angleStep = 0.0245436926f, halfFactor = 0.5f, reflectShift = 0.2f, frameRate = 1.0f / 1024.0f;
    const double linearZoom = 1.2;
    const uint8_t detail = 2;
    const uint32_t worldFlags = 0;
    void* sprites = Gioco::view();

    // The passes' stack frames: whether statics are lit, and the light object (kObjects1, kObjects2).
    alignas(8) uint8_t stack[0x80];
    const uint8_t* stackFrame()
    {
        const void* light = Gioco::lightObject();
        const auto* l = static_cast<const uint8_t*>(light);
        stack[kObjects1.lit] = stack[kObjects2.lit] = (l[0x10] & 0x20) || l[0x9E0C];
        std::memcpy(stack + kObjects1.light, &light, sizeof(light));
        std::memcpy(stack + kObjects2.light, &light, sizeof(light));
        return stack;
    }

    template <class T, class F>
    void set(T& to, F* from) { to = reinterpret_cast<T>(from); }

    // The game's sheet of shadows and the corners of its cells, where the view keeps them: then the engine's own function draws them.
    void __fastcall footprint(void* view, void*, IDirect3DDevice7* device, void* desc, uint32_t x, uint32_t y)
    {
        ++Gioco::counts.shadows;
        uint8_t* v = static_cast<uint8_t*>(view);
        static uint32_t s_sheet = 0;
        if (!s_sheet)
        {
            s_sheet = Dati::texture("SHADOW_TREE00.TGA");
            for (int i = 0; i < 256; ++i)
            {
                const float corner[2] = {(i & 15) / 16.0f, (i >> 4) / 16.0f};
                std::memcpy(v + 0x30 + i * 8, corner, sizeof(corner));
            }
        }
        std::memcpy(v + 0x97070, &s_sheet, sizeof(s_sheet));
        if (s_sheet)
        {
            ::footprint(v, nullptr, device, static_cast<uint8_t*>(desc), x, y);
        }
    }
}

void Gioco::Statics::resize()
{
    Finto::size[0] = static_cast<float>(settings.width);
    Finto::size[1] = static_cast<float>(settings.height);
    Finto::half[0] = Finto::size[0] * 0.5f;
    Finto::half[1] = Finto::size[1] * 0.5f;
    Finto::center[0] = settings.width / 2;
    Finto::center[1] = settings.height / 2;
}

void Gioco::Statics::connect()
{
    using Finto::set;
    set(g.staticObject, &Finto::staticObject);
    set(g.sprite, &Finto::sprite);
    set(g.footprint, &Finto::footprint);
    set(g.recordLight, &Finto::recordLight);
    set(g.timer, &Finto::timer);
    set(g.frames, &Finto::frames);
    set(g.frame, &Finto::frame);
    set(g.frameQuads, &Finto::frameQuads);
    set(g.renderFlag, &Finto::renderFlag);
    set(g.lightAt, &Finto::lightAt);
    set(g.spriteDepth, &Finto::spriteDepth);
    set(g.halfTexel, &Finto::halfTexel);
    set(g.flush, &Finto::flush);
    g.sprites = &Finto::sprites;
    g.worldFlags = &Finto::worldFlags;
    g.filter = nullptr;
    g.batcherOffset = 0x91AEC;
    set(g.renderFlags, &Finto::renderFlags);
    set(g.lightObject, &Finto::lightObject);
    set(g.shadowColor, &Finto::shadowColor);
    g.shadowCell = &Finto::shadowCell;
    g.halfW = g.shadowHalfW = &Finto::pHalfW;
    g.halfH = g.shadowHalfH = &Finto::pHalfH;
    g.width = &Finto::pWidth;
    g.height = &Finto::pHeight;
    g.zero = &Finto::zero;
    g.one = &Finto::one;
    g.full = &Finto::full;
    g.texel = &Finto::texel;
    g.fadeRadius = &Finto::fadeRadius;
    g.fadeMin = &Finto::fadeMin;
    g.fadeMax = &Finto::fadeMax;
    g.cellSpan = &Finto::cellSpan;
    g.angleStep = &Finto::angleStep;
    g.halfFactor = &Finto::halfFactor;
    g.linearZoom = &Finto::linearZoom;
    set(g.texturePak, &Finto::texturePak);
    set(g.textureHandle, &Finto::textureHandle);
    g.glowName = "";
    set(g.lightFlags, &Finto::lightFlags);
    set(g.renderFlags, &Finto::renderFlags);
    set(g.lightObject, &Finto::lightObject);
    set(g.shadowColor, &Finto::shadowColor);
    w.renderFlags = g.renderFlags;
    w.lightObject = g.lightObject;
    w.shadowColor = g.shadowColor;
    w.timer = g.timer;
    set(w.soundManager, &Finto::soundManager);
    w.mapToWorld = &Finto::mapToWorld;
    w.soundUpdate = reinterpret_cast<void*>(&Finto::soundUpdate);
    w.reflectShift = &Finto::reflectShift;
    w.detail = &Finto::detail;
    w.frameRate = &Finto::frameRate;
    w.halfW = g.halfW;
    w.halfH = g.halfH;
    w.centerX = &Finto::center[0];
    w.centerY = &Finto::center[1];
    w.batcherOffset = 0x91AEC;
    // What WorldStatics::ready asks: both take-overs in place.
    g_site = 1;
    g_origWater = reinterpret_cast<decltype(g_origWater)>(&Finto::flush);
    resize();
}

void Gioco::Statics::sprite(const Entry& entry, bool liquid)
{
    if (!liquid)
    {
        Crowd::before(view(), &entry);
    }
    ::draw(view(), reinterpret_cast<const ::Entry*>(&entry), device(), view(), Finto::stackFrame(), liquid ? kObjects1 : kObjects2);
}

void Gioco::Statics::shadow(const Entry& entry)
{
    const uint8_t* record = Dati::staticRecord(entry.id);
    uint8_t* desc = record ? Gioco::item(*reinterpret_cast<const uint32_t*>(record + 4)) : nullptr;
    if (desc)
    {
        uint32_t x, y;
        std::memcpy(&x, &entry.x, 4);
        std::memcpy(&y, &entry.y, 4);
        Finto::footprint(Gioco::view(), nullptr, DeviceProxy::instance(), desc, x, y);
    }
}

void Gioco::Statics::miniature(const Entry& entry, bool liquid)
{
    if (!liquid)
    {
        Crowd::before(view(), &entry);
    }
    ::drawMiniature(view(), reinterpret_cast<const ::Entry*>(&entry), device(), view(), Finto::stackFrame(), liquid ? kObjects1 : kObjects2);
}

void Gioco::Statics::water()
{
    ::water(view(), nullptr, device());
}
