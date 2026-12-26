// The names over the world as the game draws them with Alt (cWorldView::drawOverheadLabels, ENG 0x627180), last of all into the world: a dark band, then
// letter by letter from a font page. What becomes of them after that is the DLL's own (render/world_labels.h).
#include "gioco.h"

#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"
#include "render/world_labels.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr int kPage = 512;
    constexpr int kEm = 20;                 // the letters' size in the game's pixels, as in a player's picture

    struct Letter
    {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        int width = 0;
    };
    std::map<wchar_t, Letter> g_letters;
    int g_line = 0;                         // how high they are
    IDirectDrawSurface7* g_page = nullptr;

    struct Name
    {
        const wchar_t* text;
        uint32_t color;
    };
    constexpr Name kNames[] = {{L"Mannaro di Zhurao-Nar", 0xFFFFFFFF}, {L"Spada lunga", 0xFFC8C8C8}, {L"Scudo del Falco", 0xFF8C9CFF}, {L"Anello della Fenice", 0xFFFFFF40},
        {L"Elmo di Anducar", 0xFF50F050}, {L"Arco di Ahlendorf", 0xFFFFA040}, {L"Kabari Sen", 0xFFFFFFFF}, {L"Pozione di guarigione", 0xFFFFFFFF},
        {L"Mercante", 0xFFFFFFFF}, {L"Lupo delle pianure", 0xFFFF6060}};

    // The page with every letter of theirs, as fine as the engine draws the game's again (render/font_shadow.h).
    bool makePage(IDirectDraw7* ddraw)
    {
        const float finer = std::clamp(std::ceil(static_cast<float>(Gioco::settings.height) / 768.0f * 8.0f - 0.01f) / 8.0f, 1.0f, 4.0f);
        AddFontResourceExW(L"font\\ANTQS__.TTF", FR_PRIVATE, nullptr);
        HDC dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info = {};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), kPage, -kPage, 1, 32, BI_RGB};
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const auto font = [](float size) {
            return CreateFontW(-static_cast<int>(std::lround(size)), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH, L"AntiquaSSK");
        };
        HFONT plain = font(kEm), fine = font(kEm * finer);
        const HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, plain);
        std::memset(bits, 0, size_t(kPage) * kPage * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TEXTMETRICW metric = {};
        GetTextMetricsW(dc, &metric);
        g_line = metric.tmHeight;
        const int high = static_cast<int>(std::lround(static_cast<float>(g_line) * finer));
        int x = 0, y = 0;
        for (const Name& n : kNames)
        {
            for (const wchar_t* c = n.text; *c; ++c)
            {
                if (g_letters.contains(*c))
                {
                    continue;
                }
                Letter& l = g_letters[*c];
                SIZE size = {};
                SelectObject(dc, plain);
                GetTextExtentPoint32W(dc, c, 1, &size);
                l.width = size.cx;
                const int wide = static_cast<int>(std::lround(static_cast<float>(l.width) * finer));
                if (x + wide > kPage)
                {
                    x = 0;
                    y += high;
                }
                SelectObject(dc, fine);
                RECT cell = {x, y, x + wide, y + high};
                ExtTextOutW(dc, x, y, ETO_CLIPPED, &cell, c, 1, nullptr);
                l.u0 = static_cast<float>(x) / kPage;
                l.v0 = static_cast<float>(y) / kPage;
                l.u1 = static_cast<float>(x + wide) / kPage;
                l.v1 = static_cast<float>(y + high) / kPage;
                x += wide;
            }
        }
        GdiFlush();
        DDSURFACEDESC2 desc = {};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        desc.dwWidth = desc.dwHeight = kPage;
        desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
        DDSURFACEDESC2 locked = {};
        locked.dwSize = sizeof(locked);
        const bool made = SUCCEEDED(ddraw->CreateSurface(&desc, &g_page, nullptr)) && SUCCEEDED(g_page->Lock(nullptr, &locked, DDLOCK_WAIT, nullptr));
        if (made)
        {
            for (int row = 0; row < kPage; ++row)
            {
                const uint32_t* from = static_cast<const uint32_t*>(bits) + size_t(row) * kPage;
                uint32_t* to = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(locked.lpSurface) + size_t(row) * locked.lPitch);
                for (int column = 0; column < kPage; ++column)
                {
                    to[column] = (from[column] & 0xFF) << 24 | 0xFFFFFF;
                }
            }
            g_page->Unlock(nullptr);
        }
        SelectObject(dc, oldFont);
        SelectObject(dc, oldBitmap);
        DeleteObject(plain);
        DeleteObject(fine);
        DeleteObject(bitmap);
        DeleteDC(dc);
        LOG("Names over the world: letters of {} pixels, {} fine, {} of them", g_line, finer, g_letters.size());
        return made;
    }

    IDirectDraw7* g_ddraw = nullptr;

    void __fastcall labels(cWorldView*, void*, IDirect3DDevice7* device)
    {
        if (Gioco::settings.names <= 0 || (!g_page && !makePage(g_ddraw)))
        {
            return;
        }
        Gioco::setRenderFlag(0x8, false);
        Gioco::setRenderFlag(0x10, false);
        struct Band { float x, y, z, rhw; uint32_t color, specular; float u, v; };
        struct Glyph { float x, y, z, rhw; uint32_t color; float u, v, u2, v2; };
        static_assert(sizeof(Band) == 32 && sizeof(Glyph) == 36);
        std::vector<RECT> placed;
        // Strewn over the picture, none on another, as the game pushes them apart.
        const auto halton = [](int i, int base) {
            double part = 1.0, all = 0.0;
            for (; i > 0; i /= base)
            {
                part /= base;
                all += part * (i % base);
            }
            return all;
        };
        for (int i = 1, made = 0; made < Gioco::settings.names && i < 4000; ++i)
        {
            const Name& name = kNames[made % std::size(kNames)];
            int width = 0;
            for (const wchar_t* c = name.text; *c; ++c)
            {
                width += g_letters[*c].width;
            }
            const int x = static_cast<int>(Gioco::settings.width * (0.06 + 0.86 * halton(i, 2)) - width / 2), y = static_cast<int>(Gioco::settings.height * (0.05 + 0.9 * halton(i, 3)));
            const RECT at = {x - 3, y - 1, x + width + 3, y - 1 + g_line}, wide = {at.left - 14, at.top - 8, at.right + 14, at.bottom + 8};
            RECT both;
            if (std::any_of(placed.begin(), placed.end(), [&](const RECT& r) { return IntersectRect(&both, &r, &wide) != 0; }))
            {
                continue;
            }
            placed.push_back(at);
            ++made;
            const float left = static_cast<float>(at.left), top = static_cast<float>(at.top), right = static_cast<float>(at.right), bottom = static_cast<float>(at.bottom);
            Band band[4] = {{left, top, 0, 1, 0xCF303030, 0, 0, 0}, {right, top, 0, 1, 0xCF303030, 0, 1, 0}, {left, bottom, 0, 1, 0xCF303030, 0, 0, 1}, {right, bottom, 0, 1, 0xCF303030, 0, 1, 1}};
            device->SetTexture(0, nullptr);
            device->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0x1C4, band, 4, 1);
            device->SetTexture(0, g_page);
            float pen = left + 2.0f;
            for (const wchar_t* c = name.text; *c; ++c)
            {
                const Letter& l = g_letters[*c];
                const float next = pen + static_cast<float>(l.width), over = top - 2.0f, under = over + static_cast<float>(g_line);
                Glyph glyph[4] = {{pen, over, 0, 1, name.color, l.u0, l.v0, 0, 0}, {next, over, 0, 1, name.color, l.u1, l.v0, 0, 0},
                    {pen, under, 0, 1, name.color, l.u0, l.v1, 0, 0}, {next, under, 0, 1, name.color, l.u1, l.v1, 0, 0}};
                device->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0x244, glyph, 4, 1);
                pen = next;
            }
        }
    }
}

void Gioco::Names::connect(IDirectDraw7* ddraw)
{
    g_ddraw = ddraw;
    Addr::cWorldView_drawOverheadLabels.address = reinterpret_cast<uintptr_t>(&labels);
    if (!settings.namesLit)
    {
        Patch::begin();
        WorldLabels::install();
        Patch::commit();
    }
}

void Gioco::Names::draw()
{
    Addr::cWorldView_drawOverheadLabels(reinterpret_cast<cWorldView*>(view()), device());
}
