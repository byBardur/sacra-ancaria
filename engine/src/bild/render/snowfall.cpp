// When and where it snows for Ancaria's light (snowfall.h).
#include "pch.h"
#include "render/snowfall.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    constexpr float kDay = 1440.0f;         // minutes of the game's clock: an hour of play
    constexpr int kEvery = 4;               // one snowfall in so many days
    constexpr int kSectors = 100, kTiles = 64;

    constexpr char kClimate[2][kSectors][kSectors + 1] = {
#include "render/climate.inc"
    };

    // Between the middles of the four sectors around a place (the world's pixels at zoom 1).
    float climate(int which, float x, float y)
    {
        const float column = (x / 48.0f + y / 24.0f) * 0.5f / kTiles - 0.5f, row = (y / 24.0f - x / 48.0f) * 0.5f / kTiles - 0.5f;
        const float c = std::floor(column), r = std::floor(row), u = column - c, v = row - r;
        const auto at = [which](float column1, float row1) {
            const int i = std::clamp(static_cast<int>(column1), 0, kSectors - 1), j = std::clamp(static_cast<int>(row1), 0, kSectors - 1);
            return static_cast<float>(kClimate[which][j][i] - '0') / 9.0f;
        };
        return (at(c, r) * (1.0f - u) + at(c + 1.0f, r) * u) * (1.0f - v) + (at(c, r + 1.0f) * (1.0f - u) + at(c + 1.0f, r + 1.0f) * u) * v;
    }

    float smooth(float from, float to, float x)
    {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    float roll(int block, uint32_t what)    // 0..1, always the same for the same snowfall
    {
        uint32_t h = static_cast<uint32_t>(block) * 1664525u + what * 1013904223u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
    }

    Snowfall::Sky snowfall(int block, float since)      // `since`: minutes since the block's first midnight
    {
        // A new game starts on a morning of February: the first snow comes as its first evening does.
        const float start = block == 0 ? 17.5f * 60.0f : (6.0f + 72.0f * roll(block, 1)) * 60.0f;
        const float lasts = (block == 0 ? 13.0f : 10.0f + 6.0f * roll(block, 2)) * 60.0f, s = since - start;
        if (s <= 0.0f)
        {
            return {};
        }
        // It comes slowly, and thins out now and then.
        const float thick = 0.45f + 0.35f * roll(block, 3) + 0.18f * std::sin(s / 47.0f) + 0.10f * std::sin(s / 13.0f);
        return {std::clamp(thick, 0.15f, 1.0f) * smooth(0.0f, 20.0f, s) * (1.0f - smooth(lasts - 25.0f, lasts, s)),
            s < lasts ? smooth(0.0f, 150.0f, s) : 1.0f - smooth(0.0f, 330.0f, s - lasts)};
    }

    float toward(float x, float to, float most) { return x + std::clamp(to - x, -most, most); }

    Snowfall::Sky g_now, g_held{-1.0f, -1.0f};
    int g_asked = -1;       // by the player: 1 snow, 0 none
    float g_when = -1e9f;   // the calendar's minute of the last frame
}

Snowfall::Sky Snowfall::at(Mode mode, int day, float minutes)
{
    if (mode == Never)
    {
        return {};
    }
    const float t = static_cast<float>(day) * kDay + minutes;
    if (mode == Always)
    {
        const float wave = 0.5f + 0.28f * std::sin(t / 173.0f) + 0.22f * std::sin(t / 61.0f + 1.0f);
        return {0.75f * smooth(0.12f, 0.85f, wave), 1.0f};
    }
    const int block = (day >= 0 ? day : day - kEvery + 1) / kEvery;
    const float since = static_cast<float>(day - block * kEvery) * kDay + minutes;
    const Sky one = snowfall(block, since), before = snowfall(block - 1, since + kEvery * kDay);     // the last one may still lie
    return {std::max(one.falls, block > 0 ? before.falls : 0.0f), std::max(one.cover, block > 0 ? before.cover : 0.0f)};
}

const Snowfall::Sky& Snowfall::now(Mode mode, int day, float minutes, float passed, bool flip)
{
    if (g_held.cover >= 0.0f)
    {
        g_now = g_held;
        return g_now;
    }
    if (flip)
    {
        // Asked before, the wish turns over, also while the last one's snow is still on its way; the first time it is what is to be seen.
        const bool snows = g_asked >= 0 ? g_asked == 1 : g_now.falls > 0.05f || g_now.cover > 0.5f;
        g_asked = snows ? 0 : 1;
        LOG("Luce: {} by its key", g_asked ? "snow" : "no more snow");
    }
    const Sky due = g_asked < 0 ? at(mode, day, minutes) : g_asked ? Sky{0.75f, 1.0f} : Sky{};
    // A game loaded while another one was open takes less than those five seconds, but its clock is another one: a minute lasts 2.5 seconds.
    const float when = static_cast<float>(day) * kDay + minutes, gone = when - g_when;
    g_when = when;
    if (passed < 0.0f || passed > 5.0f || gone < -1.0f || gone > 10.0f)
    {
        g_now = due;
        return g_now;
    }
    g_now.falls = toward(g_now.falls, due.falls, passed / 14.0f);
    g_now.cover = toward(g_now.cover, due.cover, passed / (due.cover > g_now.cover ? 80.0f : 60.0f));
    return g_now;
}

void Snowfall::hold(float falls, float cover)
{
    g_held = {falls, cover};
}

float Snowfall::takes(float x, float y)
{
    return climate(0, x, y);
}

float Snowfall::painted(float x, float y)
{
    return climate(1, x, y);
}
