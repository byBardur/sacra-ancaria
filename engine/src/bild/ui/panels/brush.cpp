#include "ui/panels/brush.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "log.h"

namespace Panels::Draw
{
    namespace
    {
        using Vertex = Recording::Vertex;
        using Run = Recording::Run;
        static_assert(sizeof(Vertex) == 20);

        // The pictures: 0 pezzi, 1 fondi, 2 libro (read when the book opens), 3 mestieri (at the smith's, at the combo master's), then the heroes' discs, each
        // read when its hero needs it.
        constexpr int kBook = 2, kTrades = 3, kArtsFrom = 4, kPictures = kArtsFrom + 10;
        std::shared_ptr<DDrawRhi::Anc::Reading> g_reading, g_readingBook, g_readingTrades, g_readingArts[10];
        nvrhi::TextureHandle g_pictures[kPictures];

        Recording g_nowhere;
        Recording* g_to = &g_nowhere;                   // the pictures of the layers done, and their letters
        std::vector<std::vector<Vertex>> g_shades, g_letters;    // of this layer, by sheet
        RECT g_clip = {}, g_letterClip = {};
        bool g_clipped = false;
        float g_left = 0.0f, g_top = 0.0f, g_scale = 1.0f;
        std::vector<Said>* g_said = nullptr;

        constexpr RECT kEverywhere = {0, 0, 32000, 32000};

        uint32_t cardColor(Color c) { return (c & 0xFF00FF00u) | (c & 0xFFu) << 16 | (c >> 16 & 0xFFu); }
        float px(float x) { return g_left + x * g_scale; }
        float py(float y) { return g_top + y * g_scale; }
        float snapX(float x) { return std::round(px(x)); }
        float snapY(float y) { return std::round(py(y)); }

        const RECT& clipNow() { return g_clipped ? g_clip : kEverywhere; }

        void quad(std::vector<Vertex>& to, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t color)
        {
            to.push_back({x0, y0, u0, v0, color});
            to.push_back({x1, y0, u1, v0, color});
            to.push_back({x1, y1, u1, v1, color});
            to.push_back({x0, y1, u0, v1, color});
        }

        // A quad in the screen's pixels.
        void add(nvrhi::ITexture* texture, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color color)
        {
            if (!texture || x1 <= x0 || y1 <= y0 || !(color >> 24))
            {
                return;
            }
            const RECT& clip = clipNow();
            std::vector<Run>& runs = g_to->runs;
            if (runs.empty() || runs.back().texture != texture || std::memcmp(&runs.back().left, &clip, sizeof(clip)) != 0 || runs.back().count >= 16000)
            {
                runs.push_back({texture, -1, static_cast<uint32_t>(g_to->quads.size() / 4), 0, clip.left, clip.top, clip.right, clip.bottom});
            }
            ++runs.back().count;
            quad(g_to->quads, x0, y0, x1, y1, u0, v0, u1, v1, cardColor(color));
        }

        // The letters gathered go over the pictures: first the dark behind all of them, then themselves.
        void settle()
        {
            for (auto* kind : {&g_shades, &g_letters})
            {
                for (size_t sheet = 0; sheet < kind->size(); ++sheet)
                {
                    std::vector<Vertex>& v = (*kind)[sheet];
                    for (size_t at = 0; at < v.size(); at += 64000)
                    {
                        const size_t n = std::min<size_t>(v.size() - at, 64000);
                        g_to->runs.push_back({nullptr, static_cast<int>(sheet), static_cast<uint32_t>(g_to->quads.size() / 4), static_cast<uint32_t>(n / 4),
                            g_letterClip.left, g_letterClip.top, g_letterClip.right, g_letterClip.bottom});
                        g_to->quads.insert(g_to->quads.end(), v.begin() + static_cast<ptrdiff_t>(at), v.begin() + static_cast<ptrdiff_t>(at + n));
                    }
                    v.clear();
                }
            }
        }

        bool anyLetters()
        {
            return std::any_of(g_letters.begin(), g_letters.end(), [](const auto& v) { return !v.empty(); });
        }

        void upload(const std::shared_ptr<DDrawRhi::Anc::Reading>& reading, int first, const char* name)
        {
            for (size_t i = 0; i < reading->pictures.size(); ++i)
            {
                nvrhi::TextureHandle& to = g_pictures[static_cast<size_t>(first) + i];
                if (!to && !reading->pictures[i].levels.empty())
                {
                    to = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), reading->pictures[i], name);
                }
            }
        }

        const std::wstring& file()
        {
            static const std::wstring path = DDrawRhi::Anc::path(L"finestre.anc", L"ANCARIA_FINESTRE");
            return path;
        }

        // A picture read when it is first asked for; null until it is there.
        nvrhi::ITexture* later(std::shared_ptr<DDrawRhi::Anc::Reading>& reading, int at, const std::string& name)
        {
            if (!reading)
            {
                reading = DDrawRhi::Anc::read("Windows", file(), {name}, 0);
            }
            if (!g_pictures[at] && reading->state > 0)
            {
                upload(reading, at, "windows");
            }
            g_to->whole = g_to->whole && (g_pictures[at] || reading->state < 0);
            return g_pictures[at];
        }

        nvrhi::ITexture* pictureOf(const PieceAt& p)
        {
            return p.picture == kBook ? later(g_readingBook, kBook, "libro") : p.picture == kTrades ? later(g_readingTrades, kTrades, "mestieri") : g_pictures[p.picture].Get();
        }

        // The images that stand within a text.
        const PieceAt* inText(wchar_t c)
        {
            if (c < 0xE000 || c > 0xE75D)
            {
                return nullptr;
            }
            static constexpr std::pair<int, Piece> kIn[] = {{205, Piece::DamagePhysical}, {206, Piece::DamageFire}, {207, Piece::DamageMagic}, {208, Piece::DamagePoison},
                {209, Piece::ResistPhysical}, {210, Piece::ResistFire}, {211, Piece::ResistMagic}, {212, Piece::ResistPoison}, {393, Piece::SocketBronze}, {394, Piece::SocketSilver},
                {395, Piece::SocketGold}, {414, Piece::ItemMark}, {110, Piece::PlusLit}, {111, Piece::PlusDark}, {139, Piece::Booklet}};
            for (const auto& [image, piece] : kIn)
            {
                if (image == c - 0xE000)
                {
                    return &kPieces[static_cast<size_t>(piece)];
                }
            }
            return nullptr;
        }

        constexpr bool isImage(wchar_t c) { return c >= 0xE000 && c <= 0xE75D; }
        constexpr bool isInk(wchar_t c) { return c >= kInkOwn && c <= kInkLast; }

        // In pixels, the images in it included (those this has no piece for take no room).
        float measured(std::wstring_view s, const Style& style)
        {
            const Letters::Set& letters = Letters::set(style.face, style.size * g_scale);
            float w = 0.0f;
            for (const wchar_t c : s)
            {
                if (c < 0xE000 || !(isImage(c) || isInk(c)))
                {
                    w += letters.glyph(c, 0).advance;
                }
                else if (const PieceAt* p = inText(c))
                {
                    w += (p->w + 3.0f) * style.size / 29.0f * g_scale;
                }
            }
            return w;
        }

        // The pen from x, in pixels, on the base line `base`; the dark first, so that no letter's lies over the next.
        void write(std::wstring_view s, float x, float base, const Style& style)
        {
            if (g_said && !s.empty())
            {
                // What of it shows.
                const float from = g_clipped ? std::max(x, static_cast<float>(g_clip.left)) : x, to = x + measured(s, style);
                const float shown = g_clipped ? std::min(to, static_cast<float>(g_clip.right)) - from : to - from;
                g_said->push_back({false, (from - g_left) / g_scale, (base - g_top) / g_scale - style.size * 0.62f, std::max(shown, 0.0f) / g_scale, style.size * 0.78f, style.size, std::wstring(s)});
            }
            const float size = style.size * g_scale, dark = std::max(1.0f, std::floor(2.0f * g_scale + 0.25f));
            const uint32_t shade = style.color & 0xFF000000u;
            const Letters::Set& letters = Letters::set(style.face, size);
            uint32_t color = cardColor(style.color);
            constexpr float k = 1.0f / static_cast<float>(Letters::kSheet);
            const RECT& clip = clipNow();
            if (std::memcmp(&g_letterClip, &clip, sizeof(clip)) != 0)
            {
                if (anyLetters())
                {
                    settle();
                }
                g_letterClip = clip;
            }
            for (const wchar_t c : s)
            {
                if (isInk(c))
                {
                    constexpr Color kInks[] = {0, Ink::White, Ink::Green, Ink::Red, Ink::Yellow, Ink::Pale};
                    static_assert(std::size(kInks) == kInkLast - kInkOwn + 1);
                    color = cardColor(c == kInkOwn ? style.color : kInks[c - kInkOwn]);
                    continue;
                }
                if (isImage(c))
                {
                    if (const PieceAt* p = inText(c))
                    {
                        const float to = style.size / 29.0f * g_scale, w = std::round(p->w * to), h = std::round(p->h * to), left = std::round(x), top = std::round(base - style.size * g_scale * 0.34f - h * 0.5f);
                        const float pw = kPictureWide[p->picture], ph = kPictureHigh[p->picture];
                        add(pictureOf(*p), left, top, left + w, top + h, p->x / pw, p->y / ph, (p->x + p->w) / pw, (p->y + p->h) / ph, style.color | 0x00FFFFFFu);
                        x += (p->w + 3.0f) * to;
                    }
                    continue;
                }
                const float at = std::round(x * 2.0f) * 0.5f, whole = std::floor(at);
                const Letters::Glyph& g = letters.glyph(c, at > whole ? 1u : 0u);
                if (g.w)
                {
                    if (g_letters.size() <= g.sheet)
                    {
                        g_letters.resize(size_t(g.sheet) + 1);
                        g_shades.resize(size_t(g.sheet) + 1);
                    }
                    const float x0 = whole + g.left, y0 = base + g.top, x1 = x0 + g.w, y1 = y0 + g.h;
                    const float u0 = g.u * k, v0 = g.v * k, u1 = (g.u + g.w) * k, v1 = (g.v + g.h) * k;
                    if (style.shadow)
                    {
                        quad(g_shades[g.sheet], x0 + dark, y0 + dark, x1 + dark, y1 + dark, u0, v0, u1, v1, shade);
                    }
                    quad(g_letters[g.sheet], x0, y0, x1, y1, u0, v0, u1, v1, color);
                }
                x += g.advance;
            }
        }

        float baseLine(float y, const Style& style)
        {
            float above = 0.0f, below = 0.0f;
            Letters::reach(style.face, style.size * g_scale, above, below);
            return std::round(py(y) + (style.line * g_scale - above - below) * 0.5f + above);
        }
    }

    bool failed()
    {
        return (g_reading && g_reading->state < 0) || !Letters::ready();
    }

    bool ready()
    {
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("Windows", file(), {"pezzi", "fondi"}, 0);
        }
        return g_reading->state > 0 && Letters::ready();
    }

    void frame()
    {
        Letters::newFrame();
        if (g_reading && g_reading->state > 0 && !g_pictures[0])
        {
            upload(g_reading, 0, "windows");
        }
    }

    void start(Recording& to)
    {
        g_to = &to;
        to.quads.clear();
        to.runs.clear();
        to.held.clear();
        to.letters = Letters::generation();
        to.whole = true;
        for (auto* kind : {&g_shades, &g_letters})
        {
            for (auto& v : *kind)
            {
                v.clear();
            }
        }
        g_clipped = false;
        g_letterClip = kEverywhere;
    }

    void place(float left, float top, float scale)
    {
        g_left = left;
        g_top = top;
        g_scale = scale;
    }

    float scale()
    {
        return g_scale;
    }

    void layer()
    {
        settle();
    }

    void clip(float x, float y, float w, float h)
    {
        g_clip = {static_cast<LONG>(snapX(x)), static_cast<LONG>(snapY(y)), static_cast<LONG>(snapX(x + w)), static_cast<LONG>(snapY(y + h))};
        g_clipped = true;
    }

    void clip()
    {
        g_clipped = false;
    }

    void fill(float x, float y, float w, float h, Color color)
    {
        add(DDrawRhi::Context::whiteTexture(), snapX(x), snapY(y), snapX(x + w), snapY(y + h), 0.0f, 0.0f, 1.0f, 1.0f, color);
    }

    void rule(float x, float y, float w, Color color, float thick)
    {
        const float top = snapY(y);
        add(DDrawRhi::Context::whiteTexture(), snapX(x), top, snapX(x + w), top + std::max(1.0f, std::round(thick * g_scale)), 0.0f, 0.0f, 1.0f, 1.0f, color);
    }

    void ruleDown(float x, float y, float h, Color color)
    {
        const float left = snapX(x);
        add(DDrawRhi::Context::whiteTexture(), left, snapY(y), left + std::max(1.0f, std::round(g_scale)), snapY(y + h), 0.0f, 0.0f, 1.0f, 1.0f, color);
    }

    void part(Piece which, float partX, float partY, float partW, float partH, float x, float y, float w, float h, Color tint)
    {
        const PieceAt& p = kPieces[static_cast<size_t>(which)];
        const float wide = kPictureWide[p.picture], high = kPictureHigh[p.picture];
        add(pictureOf(p), snapX(x), snapY(y), snapX(x + w), snapY(y + h), (p.x + partX) / wide, (p.y + partY) / high, (p.x + partX + partW) / wide, (p.y + partY + partH) / high, tint);
    }

    void piece(Piece which, float x, float y, float w, float h, Color tint)
    {
        const PieceAt& p = kPieces[static_cast<size_t>(which)];
        part(which, 0.0f, 0.0f, p.w, p.h, x, y, w > 0.0f ? w : p.w, h > 0.0f ? h : p.h, tint);
    }

    void along(Piece which, float x, float y, float w, Color tint)
    {
        const PieceAt& p = kPieces[static_cast<size_t>(which)];
        for (float at = 0.0f; at < w - 0.01f; at += p.w)
        {
            const float now = std::min(p.w, w - at);
            part(which, 0.0f, 0.0f, now, p.h, x + at, y, now, p.h, tint);
        }
    }

    void down(Piece which, float x, float y, float h, Color tint)
    {
        const PieceAt& p = kPieces[static_cast<size_t>(which)];
        for (float at = 0.0f; at < h - 0.01f; at += p.h)
        {
            const float now = std::min(p.h, h - at);
            part(which, 0.0f, 0.0f, p.w, now, x, y + at, p.w, now, tint);
        }
    }

    bool art(int hero, int id, bool lit, float x, float y, float size, Color tint)
    {
        hero = hero == 7 ? 6 : hero;        // by night
        if (hero < 0 || hero >= static_cast<int>(std::size(kArtSheets)))
        {
            return false;
        }
        const ArtSheet& sheet = kArtSheets[hero];
        const auto found = std::find(sheet.arts.begin(), sheet.arts.end(), static_cast<int16_t>(id));
        if (found == sheet.arts.end())
        {
            return false;
        }
        if (nvrhi::ITexture* texture = later(g_readingArts[hero], kArtsFrom + hero, "arti" + std::to_string(hero)))
        {
            const int cell = static_cast<int>(found - sheet.arts.begin()) * 2 + (lit ? 0 : 1);
            const float u = static_cast<float>(cell % 8) * 128.0f + 4.0f, v = static_cast<float>(cell / 8) * 128.0f + 4.0f;
            add(texture, snapX(x), snapY(y), snapX(x + size), snapY(y + size), u / 1024.0f, v / sheet.high, (u + 120.0f) / 1024.0f, (v + 120.0f) / sheet.high, tint);
        }
        return true;
    }

    void picture(nvrhi::ITexture* texture, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Color tint)
    {
        if (texture && std::none_of(g_to->held.begin(), g_to->held.end(), [&](const auto& held) { return held.get() == texture; }))
        {
            texture->AddRef();
            g_to->held.emplace_back(texture, [](void* t) { static_cast<nvrhi::ITexture*>(t)->Release(); });
        }
        add(texture, snapX(x), snapY(y), snapX(x + w), snapY(y + h), u0, v0, u1, v1, tint);
    }

    void tab(float x, float y, float w, bool laced)
    {
        const float high = laced ? 81.0f : 47.0f, left = 92.0f, right = 79.0f;
        part(Piece::TabLeft, 0.0f, 0.0f, left, high, x, y, left, high);
        // One clean column of the game's middle piece, as wide as it takes.
        part(Piece::TabMiddle, 1.0f, 0.0f, 2.0f, high, x + left, y, w - left - right, high);
        part(Piece::TabRight, 0.0f, 0.0f, right, high, x + w - right, y, right, high);
    }

    void leather(float x, float y, float w, float h)
    {
        const PieceAt& p = kPieces[static_cast<size_t>(Piece::Card)];
        const float k = std::max({1.0f, w / p.w, h / p.h});
        if (g_said)
        {
            g_said->push_back({true, x, y, w, h, 0.0f, {}});
        }
        fill(x, y, w, h, 0xFF0B0A08);
        part(Piece::Card, 0.0f, 0.0f, w / k, h / k, x, y, w, h);
    }

    void listen(std::vector<Said>* to)
    {
        g_said = to;
    }

    std::array<float, 4> onScreen(float x, float y, float w, float h)
    {
        return {px(x), py(y), w * g_scale, h * g_scale};
    }

    void frame(Frame which, float x, float y, float w, float h, bool crown)
    {
        const auto at = [&](Piece silver, Piece steel) { return which == Frame::Silver ? silver : steel; };
        const Piece tl = at(Piece::SilverTopLeft, Piece::SteelTopLeft), tr = at(Piece::SilverTopRight, Piece::SteelTopRight), bl = at(Piece::SilverBottomLeft, Piece::SteelBottomLeft),
            br = at(Piece::SilverBottomRight, Piece::SteelBottomRight), top = at(Piece::SilverTop, Piece::SteelTop), bottom = at(Piece::SilverBottom, Piece::SteelBottom),
            left = at(Piece::SilverLeft, Piece::SteelLeft), right = at(Piece::SilverRight, Piece::SteelRight);
        const auto size = [](Piece p) -> const PieceAt& { return kPieces[static_cast<size_t>(p)]; };
        const float cw = size(tl).w, ch = size(tl).h;
        along(top, x + cw, y, w - 2.0f * cw);
        along(bottom, x + cw, y + h - size(bottom).h, w - 2.0f * cw);
        down(left, x, y + ch, h - 2.0f * ch);
        down(right, x + w - size(right).w, y + ch, h - 2.0f * ch);
        piece(tl, x, y);
        piece(tr, x + w - cw, y);
        piece(bl, x, y + h - ch);
        piece(br, x + w - cw, y + h - ch);
        if (crown)
        {
            piece(Piece::SilverCrown, x + w * 0.5f - 22.0f, y - 10.0f);
        }
    }

    float wide(std::wstring_view s, const Style& style)
    {
        return measured(s, style) / g_scale;
    }

    Style fit(std::wstring_view s, const Style& style, float room)
    {
        const float w = wide(s, style);
        return w > room && w > 0.0f ? style.at(std::floor(style.size * room / w * 4.0f) * 0.25f) : style;
    }

    void text(std::wstring_view s, float x, float y, const Style& style)
    {
        write(s, px(x), baseLine(y, style), style);
    }

    void textRight(std::wstring_view s, float x, float y, float w, const Style& style)
    {
        write(s, px(x + w) - measured(s, style), baseLine(y, style), style);
    }

    void textCenter(std::wstring_view s, float x, float y, float w, const Style& style)
    {
        write(s, px(x) + (w * g_scale - measured(s, style)) * 0.5f, baseLine(y, style), style);
    }

    std::vector<std::wstring> wrap(std::wstring_view s, const Style& style, float room)
    {
        // What does not begin a line in Japanese, and what does not end one.
        static constexpr std::wstring_view kStays = L"\u3001\u3002\uFF0C\uFF0E\u30FB\uFF1A\uFF1B\uFF1F\uFF01\u300D\u300F\uFF09\u30FC\u3063\u3083\u3085\u3087\u3041\u3043\u3045\u3047\u3049\u30C3\u30E3\u30E5\u30E7\u30A1\u30A3\u30A5\u30A7\u30A9\u3005",
            kOpens = L"\u300C\u300E\uFF08";
        std::vector<std::wstring> out;
        std::wstring line, word;
        float used = 0.0f;
        const float space = wide(L" ", style);
        bool spaced = false;
        // The ink a line ends in is the next one's.
        const auto inkOf = [](const std::wstring& of) {
            const auto last = std::find_if(of.rbegin(), of.rend(), isInk);
            return last == of.rend() || *last == kInkOwn ? std::wstring() : std::wstring(1, *last);
        };
        const auto put = [&] {
            if (word.empty())
            {
                return;
            }
            const float w = wide(word, style), more = spaced && !line.empty() ? space : 0.0f;
            if (!line.empty() && used + more + w > room)
            {
                out.push_back(line);
                line = inkOf(line) + word;
                used = w;
            }
            else
            {
                line += more > 0.0f ? L" " + word : word;
                used += more + w;
            }
            word.clear();
            spaced = false;
        };
        for (const wchar_t c : s)
        {
            if (c == L' ')
            {
                put();
                spaced = true;
            }
            else if (c == L'\n')
            {
                put();
                out.push_back(line);
                line = inkOf(line);
                used = 0.0f;
                spaced = false;
            }
            else
            {
                const bool east = c >= 0x3000 && c < 0xFFF0;
                if (east && !word.empty() && kStays.find(c) == std::wstring_view::npos && kOpens.find(word.back()) == std::wstring_view::npos)
                {
                    put();
                }
                word += c;
            }
        }
        put();
        if (!line.empty())
        {
            out.push_back(line);
        }
        return out;
    }

    Label label(std::wstring_view s, const Style& style, float room)
    {
        const Style one = fit(s, style, room);
        if (one.size >= style.size * 0.78f || s.find(L' ') == std::wstring_view::npos)
        {
            return {{std::wstring(s)}, one};
        }
        // Broken where the letters stay largest, the first line as full as it can be; what stands in brackets whole, if that costs little.
        const Style two = style.at(style.size * 0.86f, style.line * 0.74f);
        Label best = {{std::wstring(s)}, one};
        float most = one.size;
        for (size_t at = s.rfind(L' '); at != std::wstring_view::npos && at > 0; at = s.rfind(L' ', at - 1))
        {
            const std::wstring_view first = s.substr(0, at), second = s.substr(at + 1);
            const float size = std::min(fit(first, two, room).size, fit(second, two, room).size), good = size + (second.starts_with(L'(') ? style.size * 0.1f : 0.0f);
            if (size > one.size && good > most)
            {
                most = good;
                best = {{std::wstring(first), std::wstring(second)}, two, std::round(two.line * 0.6f)};
                best.style.size = size;
            }
        }
        return best;
    }

    void text(const Label& label, float x, float y)
    {
        y += (label.style.line * (label.lines.size() > 1 ? 1.0f / 0.74f : 1.0f) + label.more - static_cast<float>(label.lines.size()) * label.style.line) * 0.5f;
        for (const std::wstring& line : label.lines)
        {
            text(line, x, y, label.style);
            y += label.style.line;
        }
    }

    void finish()
    {
        settle();
        g_to = &g_nowhere;
    }

    bool good(const Recording& what)
    {
        return what.whole && what.letters == Letters::generation();
    }

    void play(const Recording& what, nvrhi::ITexture* target)
    {
        using namespace DDrawRhi;
        if (what.runs.empty() || !target || what.letters != Letters::generation())
        {
            return;
        }
        uint32_t longest = 0;
        for (const Run& r : what.runs)
        {
            longest = std::max(longest, r.count);
        }
        const size_t bytes = what.quads.size() * sizeof(Vertex);
        Context::Upload vertices, indices;
        if (!Context::upload(static_cast<uint32_t>(bytes), vertices) || !Context::upload(longest * 6 * static_cast<uint32_t>(sizeof(uint16_t)), indices))
        {
            return;
        }
        std::memcpy(vertices.data, what.quads.data(), bytes);
        auto* index = static_cast<uint16_t*>(static_cast<void*>(indices.data));
        for (uint32_t i = 0; i < longest; ++i)
        {
            for (const uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u})
            {
                *index++ = static_cast<uint16_t>(i * 4 + corner);
            }
        }
        for (const Run& r : what.runs)
        {
            nvrhi::ITexture* texture = r.texture ? r.texture : Letters::sheet(r.sheet);
            if (texture)
            {
                Context::drawUi(target, Context::UiVertex::ImGui, false, texture, true, vertices, indices, 0, r.count * 6, r.first * 4, RECT{r.left, r.top, r.right, r.bottom});
            }
        }
    }
}
