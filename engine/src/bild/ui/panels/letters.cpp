#include "ui/panels/letters.h"
#include "ddrawrhi/context.h"
#include "log.h"

#pragma warning(push, 0)
#pragma warning(disable: 4505)      // what is not used of it
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>
#pragma warning(pop)

namespace Panels::Letters
{
    namespace
    {
        // A font file mapped, not read: the Japanese ones have 14 MB, and only the pages of the letters in use come into memory.
        struct Font
        {
            const uint8_t* data = nullptr;
            stbtt_fontinfo info = {};
            float unit = 0.0f;                      // of an em
            float above = 0.0f, below = 0.0f;       // in ems

            bool open(const std::wstring& path)
            {
                const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                if (file == INVALID_HANDLE_VALUE)
                {
                    return false;
                }
                if (const HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr))
                {
                    data = static_cast<const uint8_t*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
                    CloseHandle(map);
                }
                CloseHandle(file);
                const int offset = data ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
                if (offset < 0 || !stbtt_InitFont(&info, data, offset))
                {
                    if (data)
                    {
                        UnmapViewOfFile(data);
                        data = nullptr;
                    }
                    return false;
                }
                int up = 0, down = 0, gap = 0;
                stbtt_GetFontVMetrics(&info, &up, &down, &gap);
                unit = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
                above = static_cast<float>(up) * unit;
                below = static_cast<float>(-down) * unit;
                return true;
            }
        };

        // Windows', in the order they are asked; the ones behind only when no other has the letter. Japanese signs fill their em: smaller, or they look
        // larger than what stands beside them.
        struct Other
        {
            std::string_view file;
            float size;
        };
        constexpr Other kOthers[] = {{"pala.ttf", 1.0f}, {"georgia.ttf", 1.0f}, {"segoeui.ttf", 1.0f}, {"YuGothM.ttc", 0.88f}, {"meiryo.ttc", 0.88f}, {"msgothic.ttc", 0.9f}};

        struct Sheet
        {
            std::vector<uint8_t> dark = std::vector<uint8_t>(size_t(kSheet) * kSheet);     // how much of each pixel a letter covers
            int x = 1, y = 1, row = 0;
            bool changed = true;
            nvrhi::TextureHandle texture;
        };

        bool g_tried = false, g_ready = false;
        Font g_faces[static_cast<size_t>(Face::count)];
        Font g_others[std::size(kOthers)];
        bool g_asked[std::size(kOthers)] = {};
        std::vector<std::unique_ptr<Sheet>> g_sheets;
        std::vector<std::unique_ptr<Set>> g_sets;
        Set* g_last[64] = {};                   // by size: a window has some forty of them, and asks for the same few over and over
        uint32_t g_generation = 1;
        std::vector<uint8_t> g_thin;            // a letter as its outline says, before it is made fuller
        std::vector<uint32_t> g_pixels;         // a sheet on its way to the card

        constexpr size_t kMostSheets = 10;

        // A letter as lines and curves, in units of `unit` ems, y upwards.
        struct Outline
        {
            std::vector<stbtt_vertex> lines;
            float unit = 0.0f, advance = 0.0f;      // ems
        };

        struct Box
        {
            float left = 0.0f, bottom = 0.0f, right = 0.0f, top = 0.0f;     // ems
        };

        Box boxOf(const Outline& o)
        {
            Box b = {1e9f, 1e9f, -1e9f, -1e9f};
            const auto take = [&](short x, short y) {
                b.left = std::min(b.left, static_cast<float>(x) * o.unit);
                b.right = std::max(b.right, static_cast<float>(x) * o.unit);
                b.bottom = std::min(b.bottom, static_cast<float>(y) * o.unit);
                b.top = std::max(b.top, static_cast<float>(y) * o.unit);
            };
            for (const stbtt_vertex& v : o.lines)
            {
                take(v.x, v.y);
                if (v.type == STBTT_vcurve || v.type == STBTT_vcubic)
                {
                    take(v.cx, v.cy);
                }
                if (v.type == STBTT_vcubic)
                {
                    take(v.cx1, v.cy1);
                }
            }
            return o.lines.empty() ? Box() : b;
        }

        Outline load(const Font& font, int index, float size)
        {
            Outline out;
            stbtt_vertex* v = nullptr;
            const int count = stbtt_GetGlyphShape(&font.info, index, &v);
            if (v)
            {
                out.lines.assign(v, v + std::max(count, 0));
                stbtt_FreeShape(&font.info, v);
            }
            int advance = 0, side = 0;
            stbtt_GetGlyphHMetrics(&font.info, index, &advance, &side);
            out.unit = font.unit * size;
            out.advance = static_cast<float>(advance) * out.unit;
            return out;
        }

        // 0 as well when the letter has a place in the font, but nothing in it.
        int glyphOf(const Font& font, wchar_t letter)
        {
            const int index = font.data && letter ? stbtt_FindGlyphIndex(&font.info, letter) : 0;
            return index && stbtt_IsGlyphEmpty(&font.info, index) ? 0 : index;
        }

        // CAROLING has the small e with its accents one place further on, and signs of its own where two letters belong.
        wchar_t placeOf(Face face, wchar_t letter)
        {
            if (face != Face::Fancy)
            {
                return letter;
            }
            switch (letter)
            {
            case 0xE8:
            case 0xE9:
            case 0xEA:
            case 0xEB:
                return static_cast<wchar_t>(letter + 1);
            case 0xEC:
            case 0xFE:
            case 0xFF:
                return 0;
            default:
                return letter;
            }
        }

        // The accents, which ANTQS__ has by themselves too.
        struct Mark
        {
            wchar_t joined, alone;
        };
        constexpr Mark kMarks[] = {{0x300, 0x60}, {0x301, 0xB4}, {0x302, 0x2C6}, {0x303, 0x2DC}, {0x304, 0xAF}, {0x306, 0x2D8}, {0x307, 0x2D9}, {0x308, 0xA8}, {0x30A, 0x2DA},
            {0x30B, 0x2DD}, {0x30C, 0x2C7}, {0x327, 0xB8}, {0x328, 0x2DB}};

        // A letter the font lacks, put together from the bare one and its accent. False: it cannot be.
        bool compose(Face face, wchar_t letter, Outline& out)
        {
            const Font& own = g_faces[static_cast<size_t>(face)];
            const Font& plain = g_faces[static_cast<size_t>(Face::Plain)];
            wchar_t parts[8] = {};
            if (FoldStringW(MAP_COMPOSITE, &letter, 1, parts, 8) != 2)
            {
                return false;
            }
            const auto mark = std::find_if(std::begin(kMarks), std::end(kMarks), [&](const Mark& m) { return m.joined == parts[1]; });
            const bool dotted = parts[0] == L'i' || parts[0] == L'j';
            const int bare = dotted ? glyphOf(own, parts[0] == L'i' ? 0x131 : 0x237) : 0;
            const int base = bare ? bare : glyphOf(own, placeOf(face, parts[0]));
            // Beside the tall ones the caron is a comma.
            const bool beside = letter == 0x10F || letter == 0x165 || letter == 0x13E || letter == 0x13D;
            const int accent = mark == std::end(kMarks) ? 0 : glyphOf(plain, beside ? 0x2019 : mark->alone);
            if (!base || !accent)
            {
                return false;
            }
            out = load(own, base, 1.0f);
            if (dotted && !bare)
            {
                // Without its dot: the part that stands off the line.
                std::vector<stbtt_vertex> kept;
                for (size_t from = 0; from < out.lines.size();)
                {
                    size_t to = from + 1;
                    short low = out.lines[from].y;
                    while (to < out.lines.size() && out.lines[to].type != STBTT_vmove)
                    {
                        low = std::min(low, out.lines[to++].y);
                    }
                    if (static_cast<float>(low) * out.unit < 0.25f)
                    {
                        kept.insert(kept.end(), out.lines.begin() + static_cast<ptrdiff_t>(from), out.lines.begin() + static_cast<ptrdiff_t>(to));
                    }
                    from = to;
                }
                out.lines = std::move(kept);
            }
            // CAROLING's letters are lower, its accents smaller.
            const float size = face == Face::Fancy ? 0.68f : 1.0f;
            const Outline sign = load(plain, accent, size);
            const Box b = boxOf(out), m = boxOf(sign);
            float dx = (face == Face::Fancy ? out.advance : b.left + b.right) * 0.5f - (m.left + m.right) * 0.5f, dy = 0.0f;
            if (beside)
            {
                dx = b.right + 0.02f - m.left;
                dy = b.top - m.top + (parts[0] == L't' ? 0.06f : 0.0f);
                out.advance = std::max(out.advance, b.right) + 0.03f + m.right - m.left;
            }
            else if (parts[1] == 0x328)
            {
                dx = parts[0] == L'e' || parts[0] == L'E' ? b.left + (b.right - b.left) * 0.62f - (m.left + m.right) * 0.5f : b.right - m.right - 0.01f;
            }
            else if (parts[1] != 0x327)
            {
                // Where it stands by itself it is right for a small letter; a capital wears it a little closer.
                constexpr float kSmall = 0.491f;
                dy = b.top - kSmall * size - (b.top > 0.55f ? 0.025f : 0.0f);
            }
            const auto put = [&](short& x, short& y) {
                x = static_cast<short>(std::lround((static_cast<float>(x) * sign.unit + dx) / out.unit));
                y = static_cast<short>(std::lround((static_cast<float>(y) * sign.unit + dy) / out.unit));
            };
            for (stbtt_vertex v : sign.lines)
            {
                put(v.x, v.y);
                put(v.cx, v.cy);
                put(v.cx1, v.cy1);
                out.lines.push_back(v);
            }
            return true;
        }

        Outline outlineOf(Face face, wchar_t letter)
        {
            const Font& own = g_faces[static_cast<size_t>(face)];
            if (letter == L' ' || letter == 0xA0 || (letter >= 0x2000 && letter <= 0x200A) || letter == 0x202F || letter == 0x3000)
            {
                Outline space;
                int advance = 0, side = 0;
                stbtt_GetCodepointHMetrics(&own.info, L' ', &advance, &side);
                space.unit = own.unit;
                space.advance = letter == 0x3000 ? 0.88f : static_cast<float>(advance) * own.unit;
                return space;
            }
            if (const int index = glyphOf(own, placeOf(face, letter)))
            {
                return load(own, index, 1.0f);
            }
            Outline made;
            if (compose(face, letter, made))
            {
                return made;
            }
            if (const int index = face == Face::Plain ? 0 : glyphOf(g_faces[static_cast<size_t>(Face::Plain)], letter))
            {
                return load(g_faces[static_cast<size_t>(Face::Plain)], index, 0.8f);
            }
            for (size_t i = 0; i < std::size(kOthers); ++i)
            {
                if (!g_asked[i])
                {
                    g_asked[i] = true;
                    wchar_t windows[MAX_PATH] = {};
                    GetWindowsDirectoryW(windows, MAX_PATH);
                    if (g_others[i].open(std::wstring(windows) + L"\\Fonts\\" + std::wstring(kOthers[i].file.begin(), kOthers[i].file.end())))
                    {
                        LOG("Windows: letters from {} too", kOthers[i].file);
                    }
                }
                if (const int index = glyphOf(g_others[i], letter))
                {
                    return load(g_others[i], index, kOthers[i].size);
                }
            }
            return load(own, 0, 1.0f);      // the box for a letter nobody has
        }

        // Room for a picture of w x h, with a pixel around it.
        Sheet& room(int w, int h, int& x, int& y, uint16_t& number)
        {
            if (!g_sheets.empty())
            {
                Sheet& s = *g_sheets.back();
                if (s.x + w + 1 > kSheet)
                {
                    s.x = 1;
                    s.y += s.row + 1;
                    s.row = 0;
                }
                if (s.y + h + 1 <= kSheet)
                {
                    x = s.x;
                    y = s.y;
                    s.x += w + 1;
                    s.row = std::max(s.row, h);
                    number = static_cast<uint16_t>(g_sheets.size() - 1);
                    return s;
                }
            }
            g_sheets.push_back(std::make_unique<Sheet>());
            Sheet& s = *g_sheets.back();
            x = y = 1;
            s.x = w + 2;
            s.row = h;
            number = static_cast<uint16_t>(g_sheets.size() - 1);
            return s;
        }
    }

    bool ready()
    {
        if (!g_tried)
        {
            g_tried = true;
            g_ready = g_faces[0].open(L"font\\ANTQS__.TTF") && g_faces[1].open(L"font\\CAROLING.TTF");
            if (!g_ready)
            {
                LOG("Windows: the game's fonts are not where they were (font\\ANTQS__.TTF, font\\CAROLING.TTF): the game's own windows stay");
            }
        }
        return g_ready;
    }

    const Set& set(Face face, float size)
    {
        const uint32_t eighths = static_cast<uint32_t>(std::lround(std::clamp(size, 4.0f, 400.0f) * 8.0f));
        Set*& last = g_last[(eighths * 2 + static_cast<uint32_t>(face)) % std::size(g_last)];
        if (last && last->eighths == eighths && last->face == face)
        {
            return *last;
        }
        const auto known = std::find_if(g_sets.begin(), g_sets.end(), [&](const auto& s) { return s->eighths == eighths && s->face == face; });
        if (known != g_sets.end())
        {
            return *(last = known->get());
        }
        g_sets.push_back(std::make_unique<Set>());
        last = g_sets.back().get();
        last->face = face;
        last->eighths = eighths;
        return *last;
    }

    const Glyph& Set::make(wchar_t letter, uint32_t half) const
    {
        Glyph g;
        Outline o = outlineOf(face, letter);
        const float size = static_cast<float>(eighths) / 8.0f, scale = o.unit * size;
        g.advance = o.advance * size;
        const float shift = half ? 0.5f : 0.0f;
        const Box box = boxOf(o);
        const int x0 = static_cast<int>(std::floor(box.left * size + shift)), x1 = static_cast<int>(std::ceil(box.right * size + shift));
        const int y0 = static_cast<int>(std::floor(-box.top * size)), y1 = static_cast<int>(std::ceil(-box.bottom * size));
        const int thin = x1 - x0, w = thin + 2, h = y1 - y0;
        if (!o.lines.empty() && thin > 0 && h > 0 && w < kSheet - 2 && h < kSheet - 2)
        {
            g_thin.assign(static_cast<size_t>(thin) * static_cast<size_t>(h), 0);
            stbtt__bitmap picture = {thin, h, thin, g_thin.data()};
            stbtt_Rasterize(&picture, 0.35f, o.lines.data(), static_cast<int>(o.lines.size()), scale, scale, shift, 0.0f, x0, y0, 1, nullptr);
            int x = 0, y = 0;
            Sheet& s = room(w, h, x, y, g.sheet);
            // Covered as the outline says, white letters on dark leather look thin: a quarter of what stands beside a pixel is added to it, less for
            // small letters, and the edges are lifted.
            const float more = 0.25f * std::min(1.2f, size / 29.0f);
            static const std::array<uint8_t, 256> kLifted = [] {
                std::array<uint8_t, 256> out;
                for (size_t i = 0; i < out.size(); ++i)
                {
                    out[i] = static_cast<uint8_t>(std::lround(255.0 * std::pow(static_cast<double>(i) / 255.0, 0.8)));
                }
                return out;
            }();
            for (int row = 0; row < h; ++row)
            {
                const uint8_t* from = g_thin.data() + size_t(row) * thin;
                uint8_t* to = s.dark.data() + size_t(y + row) * kSheet + x;
                for (int i = 0; i < w; ++i)
                {
                    const auto at = [&](int j) { return j >= 0 && j < thin ? static_cast<float>(from[j]) : 0.0f; };
                    const float own = at(i - 1), beside = std::max(at(i - 2), at(i));
                    to[i] = kLifted[static_cast<size_t>(std::min(255.0f, own + more * beside * (1.0f - own / 255.0f) + 0.5f))];
                }
            }
            s.changed = true;
            g.left = static_cast<int16_t>(x0 - 1);
            g.top = static_cast<int16_t>(y0);
            g.w = static_cast<uint16_t>(w);
            g.h = static_cast<uint16_t>(h);
            g.u = static_cast<uint16_t>(x);
            g.v = static_cast<uint16_t>(y);
        }
        glyphs.push_back(g);
        const auto number = static_cast<uint16_t>(glyphs.size());
        if (letter < kClose)
        {
            close[half][letter] = number;
        }
        else
        {
            others[static_cast<uint32_t>(letter) | half << 16] = number;
        }
        return glyphs.back();
    }

    float width(Face face, float size, std::wstring_view text)
    {
        const Set& letters = set(face, size);
        float w = 0.0f;
        for (const wchar_t c : text)
        {
            w += letters.glyph(c, 0).advance;
        }
        return w;
    }

    void reach(Face face, float size, float& above, float& below)
    {
        const Font& f = g_faces[static_cast<size_t>(face)];
        above = f.above * size;
        below = f.below * size;
    }

    nvrhi::ITexture* sheet(int index)
    {
        if (index < 0 || static_cast<size_t>(index) >= g_sheets.size())
        {
            return nullptr;
        }
        Sheet& s = *g_sheets[static_cast<size_t>(index)];
        if (!s.texture)
        {
            s.texture = DDrawRhi::Context::device()->createTexture(nvrhi::TextureDesc().setWidth(kSheet).setHeight(kSheet).setFormat(nvrhi::Format::RGBA8_UNORM)
                .setDebugName("letters of the windows").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            s.changed = true;
        }
        if (s.texture && s.changed)
        {
            s.changed = false;
            g_pixels.resize(s.dark.size());
            for (size_t i = 0; i < s.dark.size(); ++i)
            {
                g_pixels[i] = 0x00FFFFFFu | static_cast<uint32_t>(s.dark[i]) << 24;
            }
            DDrawRhi::Context::commands()->writeTexture(s.texture, 0, 0, g_pixels.data(), size_t(kSheet) * 4);
        }
        return s.texture;
    }

    void newFrame()
    {
        if (g_sheets.size() <= kMostSheets)
        {
            return;
        }
        for (const auto& s : g_sheets)
        {
            if (s->texture)
            {
                DDrawRhi::Context::forget(s->texture);
            }
        }
        g_sheets.clear();
        std::fill(std::begin(g_last), std::end(g_last), nullptr);
        g_sets.clear();
        ++g_generation;
    }

    uint32_t generation()
    {
        return g_generation;
    }

    int sheets()
    {
        return static_cast<int>(g_sheets.size());
    }
}
