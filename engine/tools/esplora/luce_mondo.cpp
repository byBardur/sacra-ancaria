// render/world_light.cpp compiled once more, to give it a clock: the game's is found by its code, which isn't here.
#include "render/world_light.cpp"
#include "gioco.h"

namespace
{
    // The clock object: +0x18 year, +0x1C month, +0x1E day, +0x20 hour, +0x22 minute, +0x24 second.
    const uint8_t* __cdecl clockObject()
    {
        static uint8_t s_clock[0x28];
        const int seconds = static_cast<int>(std::lround(std::fmod(Gioco::settings.hour + 24.0f, 24.0f) * 3600.0f)) % 86400;
        const uint16_t time[3] = {static_cast<uint16_t>(seconds / 3600), static_cast<uint16_t>(seconds / 60 % 60), static_cast<uint16_t>(seconds % 60)};
        std::memcpy(s_clock + 0x20, time, sizeof(time));
        const int32_t year = 1370;
        const uint16_t date[2] = {static_cast<uint16_t>(2 + (13 + Gioco::settings.day) / 31), static_cast<uint16_t>(1 + (13 + Gioco::settings.day) % 31)};
        std::memcpy(s_clock + 0x18, &year, sizeof(year));
        std::memcpy(s_clock + 0x1C, date, sizeof(date));
        return s_clock;
    }
}

void Gioco::Light::connect()
{
    g_clock = reinterpret_cast<uintptr_t>(&clockObject);
}

void Gioco::Light::sky(FILE* out, double seconds)
{
    const DDrawRhi::Luce::View& v = g.light;
    std::fprintf(out, "%.3f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.3f %.3f %.3f\n", seconds, v.hour, v.rain, v.fog, v.snow, v.cover, v.wet, v.wind, v.flash, v.slips, v.drift);
}

void Gioco::Light::tell(FILE* out, int frame)
{
    for (uint32_t i = 0; i < g.light.lamps; ++i)
    {
        const DDrawRhi::Luce::Lamp& l = g.light.lamp[i];
        std::fprintf(out, "%d %u %.3f %.3f %.3f %.2f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", frame, i, l.x, l.row, l.height, l.radius, l.red, l.green, l.blue,
            l.phase, l.casts, g.light.originX, g.light.originY);
    }
    if (std::getenv("ANCARIA_CASTS"))        // the trees that throw a shadow, too: their number is 1000 and more
    {
        for (size_t i = 0; i < g.casts.size(); ++i)
        {
            const DDrawRhi::Luce::Cast& c = g.casts[i];
            std::fprintf(out, "%d %u %.3f %.3f %.3f %.0f 0 0 0 0 0 %.3f %.3f\n", frame, static_cast<uint32_t>(1000 + i), c.x, c.row, c.size, c.cell, g.light.originX, g.light.originY);
        }
    }
}
