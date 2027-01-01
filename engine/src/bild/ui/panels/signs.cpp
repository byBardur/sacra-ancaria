// The signs of our maps (signs.h).
#include "ui/panels/signs.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"

#include <memory>

namespace Panels::Signs
{
    namespace
    {
        constexpr int kAcross = 8, kDown = 3;       // the cells of a row; the rows of the bright ones, and the grey ones' below
        std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
        nvrhi::TextureHandle g_sheet;
    }

    bool ready()
    {
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("The signs of the maps", DDrawRhi::Anc::path(L"segni.anc", L"ANCARIA_SEGNI"), {"bronzo"}, 0);
        }
        if (!g_sheet && g_reading->state > 0 && !g_reading->pictures.empty() && !g_reading->pictures[0].levels.empty())
        {
            g_sheet = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[0], "the signs of the maps");
        }
        return g_sheet != nullptr;
    }

    nvrhi::ITexture* sheet(Of of, bool awake, float (&uv)[4])
    {
        const int at = static_cast<int>(of);
        const float u = static_cast<float>(at % kAcross), v = static_cast<float>(at / kAcross + (awake ? 0 : kDown));
        constexpr float across = static_cast<float>(kAcross), down = static_cast<float>(2 * kDown);
        uv[0] = u / across;
        uv[1] = v / down;
        uv[2] = (u + 1.0f) / across;
        uv[3] = (v + 1.0f) / down;
        return g_sheet;
    }

    void draw(Of of, bool awake, float x, float y, float half, Color tint)
    {
        float uv[4];
        sheet(of, awake, uv);
        Draw::picture(g_sheet, x - half, y - half, 2.0f * half, 2.0f * half, uv[0], uv[1], uv[2], uv[3], tint);
    }
}
