#pragma once
#include "ui/panels/brush.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

// What the window of the hero's mount (steed.cpp) and that of a stable (stable.cpp) are drawn of, both.
namespace Panels::Parts
{
    constexpr Style kPlain{25.0f, 30.0f, Ink::Soft}, kLess{22.0f, 26.0f, Ink::Pale}, kPart{27.0f, 32.0f, Ink::Amber, Letters::Face::Fancy};

    // A shoe, its opening below.
    inline void shoe(float x, float y, float k, Color color, Color nails)
    {
        std::vector<Draw::Point> p;
        constexpr int kSteps = 14;
        const auto at = [&](float a, float rx, float ry) { return Draw::Point{x + k * rx * std::sin(a), y - k * ry * std::cos(a)}; };
        for (int i = 0; i <= kSteps; ++i)
        {
            p.push_back(at(-2.45f + 4.9f * static_cast<float>(i) / kSteps, 15.0f, 17.0f));
        }
        for (int i = kSteps; i >= 0; --i)
        {
            p.push_back(at(-2.45f + 4.9f * static_cast<float>(i) / kSteps, 8.4f, 10.6f));
        }
        Draw::shape(p, color);
        for (const float a : {-1.9f, -1.15f, -0.45f, 0.45f, 1.15f, 1.9f})
        {
            const Draw::Point n = at(a, 11.7f, 13.8f);
            Draw::disc(n.x, n.y, 1.5f * k, nails);
        }
    }

    inline void bar(float x, float y, float w, float part, Color color)
    {
        constexpr float kBarHigh = 16.0f;
        Draw::fill(x, y, w, kBarHigh, 0xD00C0A08);
        if (part > 0.0f)
        {
            const float full = std::max(3.0f, (w - 4.0f) * std::min(part, 1.0f));
            Draw::fill(x + 2.0f, y + 2.0f, full, kBarHigh - 4.0f, color);
            Draw::shade(x + 2.0f, y + 2.0f, full, kBarHigh - 4.0f, 0x50FFFFFF, 0x50FFFFFF, 0x60000000, 0x60000000);
        }
        Draw::rule(x, y, w, Ink::Line, 1.5f);
        Draw::rule(x, y + kBarHigh - 1.5f, w, Ink::Line, 1.5f);
        Draw::fill(x, y, 1.5f, kBarHigh, Ink::Line);
        Draw::fill(x + w - 1.5f, y, 1.5f, kBarHigh, Ink::Line);
    }

    inline void saddlebags(float x, float y, float k, Color leather, Color edge)
    {
        for (const float s : {-1.0f, 1.0f})
        {
            const auto at = [&](float ax, float ay) { return Draw::Point{x + s * k * ax, y + k * ay}; };
            Draw::shape({at(3.0f, -14.0f), at(25.0f, -14.0f), at(28.0f, -8.0f), at(28.0f, 16.0f), at(23.0f, 21.0f), at(8.0f, 21.0f), at(3.0f, 16.0f)}, leather);
            Draw::shape({at(1.0f, -16.0f), at(27.0f, -16.0f), at(29.0f, -10.0f), at(27.0f, 2.0f), at(16.0f, 6.0f), at(4.0f, 2.0f)}, edge);
            Draw::shape({at(14.0f, 0.0f), at(18.0f, 0.0f), at(18.0f, 11.0f), at(14.0f, 11.0f)}, 0xFFC9A45C);
        }
        Draw::shape({{x - 5.0f * k, y - 18.0f * k}, {x + 5.0f * k, y - 18.0f * k}, {x + 5.0f * k, y - 12.0f * k}, {x - 5.0f * k, y - 12.0f * k}}, edge);
    }

    constexpr float kButtonHigh = 38.0f;

    // `can`: something comes of a click on it.
    inline void button(std::wstring_view says, float x, float y, float w, bool over, bool can = true)
    {
        const bool lit = over && can;
        const Color edge = lit ? Ink::StrongLine : Ink::Line;
        Draw::fill(x, y, w, kButtonHigh, lit ? 0xC05A3A1C : can ? 0xA0301F12 : 0x60201812);
        Draw::rule(x, y, w, edge, 1.5f);
        Draw::rule(x, y + kButtonHigh - 1.5f, w, edge, 1.5f);
        Draw::fill(x, y, 1.5f, kButtonHigh, edge);
        Draw::fill(x + w - 1.5f, y, 1.5f, kButtonHigh, edge);
        const Style style = kPlain.in(lit ? Ink::White : can ? Ink::Soft : Ink::Pale);
        Draw::textCenter(says, x, y + 4.0f, w, Draw::fit(says, style, w - 12.0f));
    }

    inline float paragraph(std::wstring_view s, float x, float y, float w, const Style& style, size_t most = 9)
    {
        std::vector<std::wstring> lines = Draw::wrap(s, style, w);
        lines.resize(std::min(lines.size(), most));
        for (const std::wstring& line : lines)
        {
            Draw::text(line, x, y, style);
            y += style.line;
        }
        return y;
    }
}
