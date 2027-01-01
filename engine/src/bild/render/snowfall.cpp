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

    constexpr char kClimate[3][kSectors][kSectors + 1] = {
#include "render/climate.inc"
#include "render/rains.inc"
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
        // It comes slowly, and thins out now and then. The ground gets white with it, not behind it: a game may be loaded at any minute, and forty of
        // them, before and after it, are less than two of ours.
        const float thick = 0.45f + 0.35f * roll(block, 3) + 0.18f * std::sin(s / 47.0f) + 0.10f * std::sin(s / 13.0f);
        return {std::clamp(thick, 0.15f, 1.0f) * smooth(0.0f, 20.0f, s) * (1.0f - smooth(lasts - 25.0f, lasts, s)),
            s < lasts ? smooth(0.0f, 36.0f, s) : 1.0f - smooth(0.0f, 330.0f, s - lasts)};
    }

    float toward(float x, float to, float most) { return x + std::clamp(to - x, -most, most); }

    Snowfall::Sky g_now, g_held{-1.0f, -1.0f};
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

const Snowfall::Sky& Snowfall::now(Mode mode, double minute, float passed, bool anew, Wish wish, float others)
{
    if (g_held.cover >= 0.0f)
    {
        g_now = g_held;
        return g_now;
    }
    const int day = static_cast<int>(std::floor(minute / kDay));
    const Sky calendar = at(mode, day, static_cast<float>(minute - day * static_cast<double>(kDay)));
    Sky due = wish == Wish::Calendar ? calendar : wish == Wish::None ? Sky{} : wish == Wish::Lies ? Sky{0.0f, anew ? calendar.cover : g_now.cover}
        : Sky{wish == Wish::Blizzard ? 1.0f : 0.75f, 1.0f};
    g_now.falls = anew ? due.falls : toward(g_now.falls, due.falls, passed / (wish == Wish::Calendar ? 14.0f : 7.0f));
    // The game's own snow stays on the ground too, if there is to be any that does.
    const float own = mode == Never ? 0.0f : others, falls = std::max(g_now.falls, own);
    if (own > 0.05f || (falls > 0.05f && !anew))
    {
        due.cover = 1.0f;
    }
    g_now.cover = anew ? due.cover : toward(g_now.cover, due.cover, passed * (due.cover > g_now.cover ? (0.4f + falls) / 69.0f : 1.0f / 90.0f));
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

float Snowfall::rains(float x, float y)
{
    return climate(2, x, y);
}

uint32_t Snowfall::takesPicture(int column, int row)
{
    if (column < 0 || column >= kSectors || row < 0 || row >= kSectors)
    {
        return 0;
    }
    // Each shows a square about its sector's middle, half as wide as the sector is: beside it the next column or row, half its height lower or higher.
    constexpr float kHalf = 24.0f * kTiles;
    const float x = 48.0f * kTiles * static_cast<float>(column - row), y = 24.0f * kTiles * static_cast<float>(column + row + 1);
    uint32_t corners = 0;
    for (int i = 0; i < 4; ++i)
    {
        const float here = takes(x + (i & 1 ? kHalf : -kHalf), y + (i & 2 ? kHalf : -kHalf));
        corners |= static_cast<uint32_t>(std::lround(255.0f * std::clamp(here, 0.0f, 1.0f))) << (8 * i);
    }
    return corners;
}
