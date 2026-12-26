// A line over the picture for a moment (note.h).
#include "pch.h"
#include "ui/note.h"
#include "ddrawrhi/context.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    constexpr double kComes = 0.18, kStays = 2.1, kGoes = 0.55;     // seconds
    constexpr float kHigh = 0.125f;             // where its first line begins, of the picture's height: below what the game writes at the top
    constexpr float kLetters = 0.0215f;         // how large they are, of the same; those of the aside
    constexpr float kAside = 0.76f;
    constexpr int kFiner = 4;                   // GDI draws them so many times larger: its hinting would tear small ones about

    struct Picture                              // premultiplied BGRA
    {
        int width = 0, height = 0;
        std::vector<uint32_t> pixels;
    };

    std::mutex g_lock;
    std::wstring g_text, g_aside;
    uint32_t g_serial = 0;                      // one more with every new one
    double g_came = -100.0, g_held = -1.0;

    // The presenting thread's.
    nvrhi::TextureHandle g_texture;
    uint32_t g_drawn = 0, g_drawnFor = 0;       // which of them it shows, for a picture how high

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    // How much of it is to be seen, 0..1. Lock held.
    float shown()
    {
        const double age = g_held >= 0.0 ? g_held : seconds() - g_came;
        const double in = std::clamp(age / kComes, 0.0, 1.0), out = std::clamp((kComes + kStays + kGoes - age) / kGoes, 0.0, 1.0), t = std::min(in, out);
        return g_text.empty() ? 0.0f : static_cast<float>(t * t * (3.0 - 2.0 * t));
    }

    std::wstring wide(const char* text)
    {
        const int n = text ? MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0) : 0;
        std::wstring w(n > 0 ? static_cast<size_t>(n - 1) : 0, L'\0');
        if (n > 1)
        {
            MultiByteToWideChar(CP_UTF8, 0, text, -1, w.data(), n);
        }
        return w;
    }

    // The game's own letters, or the first of Windows' that has all of these.
    HFONT letters(HDC dc, const std::wstring& all, int size)
    {
        static const bool s_own = AddFontResourceExW(L"font\\ANTQS__.TTF", FR_PRIVATE, nullptr) > 0;
        const wchar_t* const names[] = {L"AntiquaSSK", L"Palatino Linotype", L"Georgia", L"Yu Gothic UI", L"Meiryo UI", L"MS PGothic", L"Segoe UI"};
        for (size_t i = s_own ? 0 : 1; i < std::size(names); ++i)
        {
            // Those for Japanese have thin strokes.
            HFONT font = CreateFontW(-size, 0, 0, 0, i >= 3 ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH, names[i]);
            const HGDIOBJ before = SelectObject(dc, font);
            wchar_t face[LF_FACESIZE] = {};
            GetTextFaceW(dc, LF_FACESIZE, face);
            std::vector<WORD> glyphs(all.size());
            const bool has = _wcsicmp(face, names[i]) == 0 &&
                GetGlyphIndicesW(dc, all.c_str(), static_cast<int>(all.size()), glyphs.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
                std::find(glyphs.begin(), glyphs.end(), static_cast<WORD>(0xFFFF)) == glyphs.end();
            SelectObject(dc, before);
            if (has || i + 1 == std::size(names))
            {
                return font;
            }
            DeleteObject(font);
        }
        return nullptr;
    }

    // How much of every pixel the letters of a line cover; empty: they couldn't be drawn.
    std::vector<float> line(const std::wstring& text, float size, int& width, int& height)
    {
        std::vector<float> covers;
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT font = dc && !text.empty() ? letters(dc, text, static_cast<int>(std::lround(size * kFiner))) : nullptr;
        if (font)
        {
            const HGDIOBJ oldFont = SelectObject(dc, font);
            SIZE extent = {};
            GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &extent);
            // Some room at the sides for what leans out.
            width = static_cast<int>(extent.cx) / kFiner + 4;
            height = static_cast<int>(extent.cy) / kFiner + 2;
            BITMAPINFO info = {};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), width * kFiner, -height * kFiner, 1, 32, BI_RGB};
            void* bits = nullptr;
            HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap && bits)
            {
                const HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
                std::memset(bits, 0, static_cast<size_t>(width) * height * kFiner * kFiner * 4);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(255, 255, 255));
                TextOutW(dc, 2 * kFiner, 0, text.c_str(), static_cast<int>(text.size()));
                GdiFlush();
                const auto* from = static_cast<const uint32_t*>(bits);
                covers.resize(static_cast<size_t>(width) * height);
                for (int y = 0; y < height * kFiner; ++y)
                {
                    for (int x = 0; x < width * kFiner; ++x)
                    {
                        covers[static_cast<size_t>(y / kFiner) * width + x / kFiner] += static_cast<float>((from[static_cast<size_t>(y) * width * kFiner + x] >> 8) & 0xFF) /
                            (255.0f * kFiner * kFiner);
                    }
                }
                SelectObject(dc, oldBitmap);
            }
            if (bitmap)
            {
                DeleteObject(bitmap);
            }
            SelectObject(dc, oldFont);
            DeleteObject(font);
        }
        if (dc)
        {
            DeleteDC(dc);
        }
        return covers;
    }

    void soften(std::vector<float>& a, int width, int height, float sigma)
    {
        const int reach = static_cast<int>(std::ceil(2.5f * sigma));
        std::vector<float> weights(static_cast<size_t>(reach) + 1), b(a.size());
        float sum = 0.0f;
        for (int i = 0; i <= reach; ++i)
        {
            weights[i] = std::exp(-0.5f * static_cast<float>(i * i) / (sigma * sigma));
            sum += i ? 2.0f * weights[i] : weights[i];
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            const int along = pass ? width : 1, count = pass ? height : width;
            for (int y = 0; y < height; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    const int at = pass ? y : x;
                    const size_t here = static_cast<size_t>(y) * width + x;
                    float s = a[here] * weights[0];
                    for (int i = 1; i <= reach; ++i)
                    {
                        s += weights[i] * ((at - i >= 0 ? a[here - static_cast<size_t>(i) * along] : 0.0f) + (at + i < count ? a[here + static_cast<size_t>(i) * along] : 0.0f));
                    }
                    b[here] = s / sum;
                }
            }
            a.swap(b);
        }
    }

    // Warm white letters, and around them a shadow that is dark close by and gone a few pixels on: to be read over snow and by night, and no box.
    Picture picture(const std::wstring& text, const std::wstring& aside, float size)
    {
        int w[2] = {}, h[2] = {};
        const std::vector<float> lines[2] = {line(text, size, w[0], h[0]), line(aside, size * kAside, w[1], h[1])};
        Picture p;
        if (lines[0].empty())
        {
            return p;
        }
        const float soft = 0.13f * size;
        const int room = static_cast<int>(std::ceil(3.0f * soft)) + 2, down = std::max(static_cast<int>(std::lround(0.04f * size)), 1);
        p.width = std::max(w[0], w[1]) + 2 * room;
        p.height = h[0] + h[1] + 2 * room;
        const size_t count = static_cast<size_t>(p.width) * p.height;
        std::vector<float> letter(count), shade(count);
        for (int k = 0, top = room; k < 2; top += h[k], ++k)
        {
            const int left = (p.width - w[k]) / 2;
            for (int y = 0; y < h[k] && !lines[k].empty(); ++y)
            {
                for (int x = 0; x < w[k]; ++x)
                {
                    const float c = lines[k][static_cast<size_t>(y) * w[k] + x];
                    letter[static_cast<size_t>(top + y) * p.width + left + x] = c * (k ? 0.86f : 1.0f);
                    shade[static_cast<size_t>(top + y + down) * p.width + left + x] = c;
                }
            }
        }
        std::vector<float> close = shade;
        soften(close, p.width, p.height, std::max(0.045f * size, 0.6f));
        soften(shade, p.width, p.height, soft);
        p.pixels.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            const float a = std::min(letter[i], 1.0f), dark = 1.0f - (1.0f - 0.62f * std::min(1.5f * close[i], 1.0f)) * (1.0f - 0.55f * std::min(2.0f * shade[i], 1.0f));
            const float all = a + dark * (1.0f - a);
            const auto byte = [](float x) { return static_cast<uint32_t>(std::lround(255.0f * std::clamp(x, 0.0f, 1.0f))); };
            p.pixels[i] = byte(all) << 24 | byte(0.945f * a) << 16 | byte(0.905f * a) << 8 | byte(0.815f * a);
        }
        return p;
    }
}

void Note::show(const char* text, const char* aside)
{
    std::scoped_lock lock(g_lock);
    g_text = wide(text);
    g_aside = wide(aside);
    g_came = seconds();
    ++g_serial;
}

void Note::hold(double age)
{
    std::scoped_lock lock(g_lock);
    g_held = age;
}

bool Note::pending()
{
    std::scoped_lock lock(g_lock);
    return shown() > 0.0f;
}

void Note::drawRhi(nvrhi::ITexture* target)
{
    std::wstring text, aside;
    uint32_t serial = 0;
    float alpha = 0.0f;
    {
        std::scoped_lock lock(g_lock);
        alpha = shown();
        text = g_text;
        aside = g_aside;
        serial = g_serial;
    }
    const nvrhi::TextureDesc& frame = target->getDesc();
    if (alpha <= 0.0f || !frame.height)
    {
        return;
    }
    if (g_drawn != serial || g_drawnFor != frame.height)
    {
        g_drawn = serial;
        g_drawnFor = frame.height;
        if (g_texture)
        {
            DDrawRhi::Context::forget(g_texture);
            g_texture = nullptr;
        }
        const Picture p = picture(text, aside, kLetters * static_cast<float>(frame.height));
        if (!p.pixels.empty())
        {
            g_texture = DDrawRhi::Context::device()->createTexture(nvrhi::TextureDesc().setWidth(static_cast<uint32_t>(p.width)).setHeight(static_cast<uint32_t>(p.height))
                .setFormat(nvrhi::Format::BGRA8_UNORM).setDebugName("note").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
        }
        if (g_texture)
        {
            DDrawRhi::Context::commands()->writeTexture(g_texture, 0, 0, p.pixels.data(), static_cast<size_t>(p.width) * 4);
        }
        else
        {
            LOG("Note: could not be drawn");
        }
    }
    DDrawRhi::Context::Upload vertices, indices;
    struct Vertex
    {
        float x, y, z, rhw;
        uint32_t color;
        float u, v;
    };
    static_assert(sizeof(Vertex) == 28);
    if (!g_texture || !DDrawRhi::Context::upload(4 * sizeof(Vertex), vertices) || !DDrawRhi::Context::upload(6 * sizeof(uint16_t), indices))
    {
        return;
    }
    const nvrhi::TextureDesc& own = g_texture->getDesc();
    // Whole pixels, its letters are made for them; Direct3D 9's have their middle at whole numbers.
    const float width = static_cast<float>(own.width), height = static_cast<float>(own.height);
    const float left = std::floor((static_cast<float>(frame.width) - width) * 0.5f) - 0.5f, top = std::floor(kHigh * static_cast<float>(frame.height)) - 0.5f;
    const uint32_t a = static_cast<uint32_t>(std::lround(255.0f * alpha)), color = a << 24 | a << 16 | a << 8 | a;
    const Vertex corners[4] = {{left, top, 0.0f, 1.0f, color, 0.0f, 0.0f}, {left + width, top, 0.0f, 1.0f, color, 1.0f, 0.0f},
        {left, top + height, 0.0f, 1.0f, color, 0.0f, 1.0f}, {left + width, top + height, 0.0f, 1.0f, color, 1.0f, 1.0f}};
    const uint16_t order[6] = {0, 1, 2, 2, 1, 3};
    std::memcpy(vertices.data, corners, sizeof(corners));
    std::memcpy(indices.data, order, sizeof(order));
    DDrawRhi::Context::drawUi(target, DDrawRhi::Context::UiVertex::Rhw, true, g_texture, true, vertices, indices, 0, 6, 0,
        {0, 0, static_cast<LONG>(frame.width), static_cast<LONG>(frame.height)});
}
