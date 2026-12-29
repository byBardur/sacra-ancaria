#include "glints.h"
#include "display/resolution.h"
#include "settings/config/render.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <vector>

namespace
{
    struct Picture
    {
        std::string_view name;
        uint32_t color;
    };

    constexpr Picture kPictures[] = {
#include "glints.inc"
    };

    constexpr float kCell = 48.0f;      // pixels of the frame
    constexpr float kLargest = 420.0f;  // a ray over half the picture counts no more than a flame that large

    struct Cell
    {
        float color[3] = {};
    };

    struct State
    {
        int across = 0, down = 0;
        std::vector<Cell> now, last;
        bool any = false, before = false;
    } g;
}

uint32_t Glints::of(std::string_view name)
{
    std::array<char, 40> upper = {};
    size_t length = 0;
    for (; length < name.size() && length + 1 < upper.size() && name[length] != '.'; ++length)
    {
        upper[length] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[length])));
    }
    const std::string_view wanted(upper.data(), length);
    const auto at = std::lower_bound(std::begin(kPictures), std::end(kPictures), wanted, [](const Picture& p, std::string_view n) { return p.name < n; });
    return at != std::end(kPictures) && at->name == wanted ? at->color : 0;
}

bool Glints::on()
{
    return Config::render.spellColors;
}

void Glints::newFrame()
{
    const int across = static_cast<int>(static_cast<float>(Resolution::width()) / kCell) + 1, down = static_cast<int>(static_cast<float>(Resolution::height()) / kCell) + 1;
    if (across != g.across || down != g.down)
    {
        g.across = across;
        g.down = down;
        g.now.assign(static_cast<size_t>(across) * down, {});
        g.last = g.now;
        g.any = g.before = false;
        return;
    }
    if (g.before)
    {
        std::fill(g.last.begin(), g.last.end(), Cell{});
    }
    g.now.swap(g.last);
    g.before = g.any;
    g.any = false;
}

void Glints::add(uint32_t picture, uint32_t color, bool faded, float left, float top, float right, float bottom)
{
    const int column = static_cast<int>(std::floor(0.5f * (left + right) / kCell)), row = static_cast<int>(std::floor(0.5f * (top + bottom) / kCell));
    if (g.now.empty() || column < 0 || row < 0 || column >= g.across || row >= g.down)
    {
        return;
    }
    const float much = std::min(right - left, kLargest) * std::min(bottom - top, kLargest) * (faded ? static_cast<float>(color >> 24) / 255.0f : 1.0f) / (255.0f * 255.0f);
    Cell& cell = g.now[static_cast<size_t>(row) * g.across + column];
    for (int i = 0; i < 3; ++i)
    {
        cell.color[i] += much * static_cast<float>(picture >> (16 - 8 * i) & 255) * static_cast<float>(color >> (16 - 8 * i) & 255);
    }
    g.any = true;
}

bool Glints::around(float x, float y, float unit, float (&color)[3])
{
    if (!g.before)
    {
        return false;
    }
    // Beside the light, and above it more than below: its place is on the ground, what burns there stands.
    const float wide = 130.0f * unit, tall = 145.0f * unit, middle = y - 85.0f * unit;
    const auto cellOf = [](float at, int cells) { return std::clamp(static_cast<int>(std::floor(at / kCell)), 0, cells - 1); };
    float sum[3] = {};
    for (int row = cellOf(middle - tall, g.down), end = cellOf(middle + tall, g.down); row <= end; ++row)
    {
        for (int column = cellOf(x - wide, g.across), last = cellOf(x + wide, g.across); column <= last; ++column)
        {
            const float dx = ((static_cast<float>(column) + 0.5f) * kCell - x) / wide, dy = ((static_cast<float>(row) + 0.5f) * kCell - middle) / tall;
            const float beside = std::max(1.15f - dx * dx - dy * dy, 0.0f);
            const Cell& cell = g.last[static_cast<size_t>(row) * g.across + column];
            for (int i = 0; i < 3; ++i)
            {
                sum[i] += beside * cell.color[i];
            }
        }
    }
    const float most = std::max({sum[0], sum[1], sum[2]});
    if (most < 60.0f * unit * unit)
    {
        return false;       // a speck or two
    }
    for (int i = 0; i < 3; ++i)
    {
        color[i] = sum[i] / most;
    }
    // The night is blue, and white in it looks like a candle's light: what is as good as white, ice above all, shines cold. Not what leans to the warm.
    constexpr float kCold[3] = {0.26f, 0.13f, 0.0f};
    const float least = std::min({color[0], color[1], color[2]}), pale = least * least * std::clamp(1.0f + 4.0f * (color[2] - color[0]), 0.0f, 1.0f);
    for (int i = 0; i < 3; ++i)
    {
        color[i] *= 1.0f - kCold[i] * pale;
    }
    return true;
}
