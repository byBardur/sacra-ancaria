// The drawings on the world map (sheets.h).
#include "pch.h"
#include "ui/sheets.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "log.h"
#include "render/sounds.h"
#include "ui/letters.h"

#include <libdeflate.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

namespace
{
    constexpr float kSmall = 0.150f, kApart = 0.166f, kEdge = 0.022f;       // those at the edge: how large, from one to the next, how far in, of the screen's height
    constexpr float kLarge = 0.80f, kLargeWide = 0.60f;                     // the one held up: of the screen's height, at most so much of its width
    constexpr float kMargin = 0.055f;                                       // around a sheet in its picture, for the shadow and the turn, of its size
    constexpr float kTurns[] = {-4.5f, 3.0f, -2.0f, 5.0f, -3.5f, 2.0f};     // degrees
    constexpr double kComes = 0.20, kGoes = 0.16, kStale = 0.25;            // seconds
    constexpr float kRing = 48.0f;                                          // its radius, the map's points: some 130 tiles
    constexpr float kRingAside = 0.5f;                                      // so far the place may be from its middle, of that
    constexpr uint32_t kPaper = 7106;                                       // sound.pak: a page of the game's own book

    struct Head
    {
        char magic[4];
        uint32_t version, count, side, paperSide;
    };
    struct Part
    {
        uint32_t at, size;
    };
    struct Of
    {
        Sheets::Place place;
        Part part;
    };
    static_assert(sizeof(Head) == 20 && sizeof(Of) == 12);

    // What the file says; the sheets themselves are read when they are to be shown.
    struct Book
    {
        std::wstring path;
        uint32_t side = 0, paperSide = 0;
        Part paper{};
        std::vector<Part> sheets;
        std::vector<Sheets::Place> places;
    };

    const Book& book()
    {
        static const Book s_book = [] {
            Book b;
            b.path = DDrawRhi::Anc::path(L"tesori.dat", L"ANCARIA_TESORI");
            std::ifstream f(b.path.c_str(), std::ios::binary);
            Head head{};
            if (!f.read(reinterpret_cast<char*>(&head), sizeof(head)) || std::memcmp(head.magic, "SATD", 4) != 0 || head.version != 1 || !head.count || head.count > 32 ||
                head.side < 64 || head.side > 2048 || head.paperSide < 64 || head.paperSide > head.side || !f.read(reinterpret_cast<char*>(&b.paper), sizeof(b.paper)))
            {
                return b;
            }
            std::vector<Of> all(head.count);
            if (!f.read(reinterpret_cast<char*>(all.data()), static_cast<std::streamsize>(all.size() * sizeof(Of))))
            {
                return b;
            }
            b.side = head.side;
            b.paperSide = head.paperSide;
            for (const Of& o : all)
            {
                b.sheets.push_back(o.part);
                b.places.push_back(o.place);
            }
            LOG("Sheets: {} drawings of places", b.places.size());
            return b;
        }();
        return s_book;
    }

    bool unpack(const Part& part, std::vector<uint8_t>& out)
    {
        std::ifstream f(book().path.c_str(), std::ios::binary);
        std::vector<char> packed(part.size < 8u << 20 ? part.size : 0);
        if (packed.empty() || !f.seekg(part.at) || !f.read(packed.data(), static_cast<std::streamsize>(packed.size())))
        {
            return false;
        }
        libdeflate_decompressor* const d = libdeflate_alloc_decompressor();
        const bool done = d && libdeflate_zlib_decompress(d, packed.data(), packed.size(), out.data(), out.size(), nullptr) == LIBDEFLATE_SUCCESS;
        libdeflate_free_decompressor(d);
        return done;
    }

    float smooth(double t)
    {
        const float x = static_cast<float>(std::clamp(t, 0.0, 1.0));
        return x * x * (3.0f - 2.0f * x);
    }

    // A square picture of `from` points in one of `to`: each of these is the mean of what lies under it, or between its neighbours when it is the larger one.
    template <class At>
    std::vector<float> resize(int from, int to, const At& at)
    {
        const float step = static_cast<float>(from) / static_cast<float>(to), reach = std::max(step, 1.0f);
        struct Take
        {
            int first = 0;
            std::vector<float> weights;
        };
        std::vector<Take> takes(static_cast<size_t>(to));
        for (int i = 0; i < to; ++i)
        {
            const float middle = (static_cast<float>(i) + 0.5f) * step - 0.5f;
            Take& t = takes[i];
            t.first = std::max(static_cast<int>(std::ceil(middle - reach)), 0);
            float sum = 0.0f;
            for (int k = t.first; k <= std::min(static_cast<int>(std::floor(middle + reach)), from - 1); ++k)
            {
                t.weights.push_back(std::max(1.0f - std::abs(static_cast<float>(k) - middle) / reach, 0.0f));
                sum += t.weights.back();
            }
            for (float& w : t.weights)
            {
                w /= std::max(sum, 1e-6f);
            }
        }
        std::vector<float> rows(static_cast<size_t>(from) * to), out(static_cast<size_t>(to) * to);
        for (int y = 0; y < from; ++y)
        {
            for (int x = 0; x < to; ++x)
            {
                float s = 0.0f;
                for (size_t k = 0; k < takes[x].weights.size(); ++k)
                {
                    s += takes[x].weights[k] * at(takes[x].first + static_cast<int>(k), y);
                }
                rows[static_cast<size_t>(y) * to + x] = s;
            }
        }
        for (int y = 0; y < to; ++y)
        {
            float* const line = &out[static_cast<size_t>(y) * to];
            for (size_t k = 0; k < takes[y].weights.size(); ++k)
            {
                const float* const row = &rows[static_cast<size_t>(takes[y].first + static_cast<int>(k)) * to];
                const float w = takes[y].weights[k];
                for (int x = 0; x < to; ++x)
                {
                    line[x] += w * row[x];
                }
            }
        }
        return out;
    }

    // The sheet as it lies there, `side` pixels large and turned by `degrees`, with its shadow: premultiplied.
    Letters::Picture sheet(int number, int side, float degrees)
    {
        const Book& b = book();
        const int n = static_cast<int>(b.side), m = static_cast<int>(b.paperSide);
        std::vector<uint8_t> paper(static_cast<size_t>(m) * m * 3 + static_cast<size_t>(n) * n), drawn(static_cast<size_t>(n) * n);
        Letters::Picture p;
        if (!unpack(b.paper, paper) || !unpack(b.sheets[number], drawn))
        {
            LOG("Sheets: {} could not be read", number);
            return p;
        }
        const uint8_t* const torn = paper.data() + static_cast<size_t>(m) * m * 3;
        // Ink and cross, the paper's three colours, how much of a pixel is paper: one after the other, they need room.
        const std::vector<float> ink = resize(n, side, [&](int x, int y) { return static_cast<float>(drawn[static_cast<size_t>(y) * n + x] >> 4) / 15.0f; });
        const std::vector<float> cross = resize(n, side, [&](int x, int y) { return static_cast<float>(drawn[static_cast<size_t>(y) * n + x] & 15) / 15.0f; });
        const std::vector<float> covers = resize(n, side, [&](int x, int y) { return static_cast<float>(torn[static_cast<size_t>(y) * n + x]) / 255.0f; });
        drawn = {};
        constexpr float kInk[3] = {0.17f, 0.105f, 0.065f}, kCross[3] = {0.47f, 0.10f, 0.055f};
        const int margin = static_cast<int>(std::ceil(kMargin * static_cast<float>(side))) + 2;
        p.width = p.height = side + 2 * margin;
        p.room = margin;
        p.pixels.assign(static_cast<size_t>(p.width) * p.height, 0u);
        const float c = std::cos(degrees * 0.01745329f), s = std::sin(degrees * 0.01745329f), half = 0.5f * static_cast<float>(side), mid = 0.5f * static_cast<float>(p.width);
        const auto sample = [&](const std::vector<float>& of, float x, float y) {
            const float fx = std::floor(x), fy = std::floor(y), u = x - fx, v = y - fy;
            const auto one = [&](int i, int k) { return i < 0 || k < 0 || i >= side || k >= side ? 0.0f : of[static_cast<size_t>(k) * side + i]; };
            const int i = static_cast<int>(fx), k = static_cast<int>(fy);
            return (one(i, k) * (1.0f - u) + one(i + 1, k) * u) * (1.0f - v) + (one(i, k + 1) * (1.0f - u) + one(i + 1, k + 1) * u) * v;
        };
        const float soft = 0.016f * static_cast<float>(side) + 0.8f, down = 0.012f * static_cast<float>(side) + 0.8f, in = 0.040f * static_cast<float>(side);
        for (int channel = 0; channel < 3; ++channel)
        {
            const std::vector<float> tone = resize(m, side, [&](int x, int y) { return static_cast<float>(paper[(static_cast<size_t>(y) * m + x) * 3 + channel]) / 255.0f; });
            for (int y = 0; y < p.height; ++y)
            {
                for (int x = 0; x < p.width; ++x)
                {
                    const float dx = static_cast<float>(x) + 0.5f - mid, dy = static_cast<float>(y) + 0.5f - mid;
                    const float u = c * dx + s * dy + half - 0.5f, v = -s * dx + c * dy + half - 0.5f;
                    const float a = sample(covers, u, v);
                    uint32_t& to = p.pixels[static_cast<size_t>(y) * p.width + x];
                    if (channel == 0)
                    {
                        const auto within = [&](float at) { return 1.0f / (1.0f + std::exp(-(half - in - std::abs(at)) / soft * 1.7f)); };
                        const float shade = 0.62f * within(u - half - s * down) * within(v - half - c * down);
                        to = static_cast<uint32_t>(std::lround(255.0f * std::clamp(a + shade * (1.0f - a), 0.0f, 1.0f))) << 24;
                    }
                    if (a <= 0.0f)
                    {
                        continue;
                    }
                    const float i = 0.93f * sample(ink, u, v), k = 0.88f * sample(cross, u, v);
                    const float colour = (((1.0f - i) * sample(tone, u, v) + i * kInk[channel]) * (1.0f - k) + k * kCross[channel]) * a;
                    to |= static_cast<uint32_t>(std::lround(255.0f * std::clamp(colour, 0.0f, a))) << (16 - 8 * channel);
                }
            }
        }
        return p;
    }

    // Drawn round a part of the map with the pen of the crosses, once and a little more.
    Letters::Picture ring()
    {
        constexpr int kSide = 384;
        constexpr float kRadius = 166.0f;
        Letters::Picture p;
        p.width = p.height = kSide;
        p.pixels.assign(static_cast<size_t>(kSide) * kSide, 0u);
        for (int y = 0; y < kSide; ++y)
        {
            for (int x = 0; x < kSide; ++x)
            {
                const float dx = static_cast<float>(x) - 0.5f * kSide + 0.5f, dy = static_cast<float>(y) - 0.5f * kSide + 0.5f, away = std::hypot(dx, dy);
                if (std::abs(away - kRadius) > 24.0f)
                {
                    continue;
                }
                float turn = (std::atan2(dy, dx) + 2.1f) / 6.2831853f;
                turn -= std::floor(turn);
                float covers = 0.0f, shade = 0.0f;
                for (float t = turn; t < 1.09f; t += 1.0f)
                {
                    const float angle = 6.2831853f * t;
                    const float radius = kRadius * (1.0f + 0.045f * (t - 0.55f) + 0.012f * std::sin(3.0f * angle + 1.0f) + 0.008f * std::sin(5.0f * angle + 2.2f));
                    const float thick = 7.4f * std::min({1.0f, 12.0f * t + 0.35f, (1.09f - t) * 9.0f + 0.25f}) * (1.0f + 0.16f * std::sin(7.0f * angle));
                    covers = std::max(covers, std::clamp(0.5f * thick - std::abs(away - radius) + 0.5f, 0.0f, 1.0f));
                    shade = std::max(shade, std::exp(-0.5f * (away - radius) * (away - radius) / 42.0f));
                }
                // The land is painted dark: around the ink it is as light as old paper.
                const float a = 0.95f * covers, light = 0.42f * shade * (1.0f - a);
                const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(255.0f * std::clamp(v, 0.0f, 1.0f))); };
                p.pixels[static_cast<size_t>(y) * kSide + x] = byte(a + light) << 24 | byte(0.66f * a + 0.93f * light) << 16 | byte(0.10f * a + 0.83f * light) << 8 |
                    byte(0.05f * a + 0.60f * light);
            }
        }
        return p;
    }
    constexpr float kRingPicture = 384.0f / 166.0f;     // its picture's side, of its radius

    // Where a tile is on the map's sheet: the game's own sum (006C8928).
    void onSheet(float column, float row, float& x, float& y)
    {
        x = 0.35741f * (column - row) + 1018.75f;
        y = 0.35794f * (column + row) - 186.947f;
    }

    // The middle of its ring: the place is somewhere in it, for the same sheet always at the same spot.
    void ringOf(int number, float& x, float& y)
    {
        const Sheets::Place at = book().places[number];
        onSheet(at.column + 0.5f, at.row + 0.5f, x, y);
        const uint32_t h = (static_cast<uint32_t>(at.column) * 73856093u ^ static_cast<uint32_t>(at.row) * 19349663u) * 2654435761u;
        const float angle = 6.2831853f * static_cast<float>(h >> 16 & 0xFFF) / 4096.0f, away = kRing * kRingAside * std::sqrt(static_cast<float>(h >> 4 & 0xFFF) / 4096.0f);
        x += away * std::cos(angle);
        y += away * std::sin(angle);
    }

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    std::mutex g_lock;                      // of what follows, up to the presenting thread's
    uint32_t g_held = 0;
    bool g_fresh = false;                   // some of them have not been put together yet
    double g_seen = -100.0;                 // when the map was last drawn
    float g_mapX = 0.0f, g_mapY = 0.0f, g_scale = 1.0f;
    int g_up = -1;                          // the one the pointer is on
    int g_width = 0, g_height = 0;          // of the screen, as the overlay last saw it

    // The presenting thread's.
    struct Shown
    {
        nvrhi::TextureHandle texture;
        int side = 0;                       // the size it was last asked for in, 0: none
        std::shared_ptr<Letters::Picture> comes;        // being put together
        std::shared_ptr<std::atomic<bool>> done;
        double left = 0.0;                  // when it was last shown
        float up = 0.0f;
    };
    Shown g_small[32], g_large[32];
    nvrhi::TextureHandle g_ring;
    double g_last = 0.0;

    std::vector<int> those(uint32_t held)
    {
        std::vector<int> out;
        for (int i = 0; i < static_cast<int>(book().places.size()); ++i)
        {
            if (held >> i & 1u)
            {
                out.push_back(i);
            }
        }
        return out;
    }

    // The middle of the k-th of so many at the edge. More than find room there lie one over the other, each a little lower.
    void placeOf(int k, int count, float height, float& x, float& y)
    {
        const float apart = std::min(kApart, (1.0f - kSmall - kEdge) / static_cast<float>(std::max(count - 1, 1)));
        x = (kEdge + 0.5f * kSmall) * height;
        y = height * (0.5f + apart * (static_cast<float>(k) - 0.5f * static_cast<float>(count - 1)));
    }

    float largeOf(float width, float height) { return std::floor(std::min(kLarge * height, kLargeWide * width)); }
    float largeLeft(float height) { return (2.2f * kEdge + kSmall) * height; }

    // The texture of it in that size, which another thread puts together; null: not yet.
    nvrhi::ITexture* get(Shown& s, int number, int side, float degrees, double now)
    {
        s.left = now;
        if (s.done && s.done->load())
        {
            if (s.texture)
            {
                DDrawRhi::Context::forget(s.texture);
            }
            s.texture = s.comes->pixels.empty() ? nullptr : Letters::texture(*s.comes, "sheet");
            s.comes = nullptr;
            s.done = nullptr;
        }
        if (!s.done && s.side != side && side >= 16)
        {
            s.side = side;
            s.comes = std::make_shared<Letters::Picture>();
            s.done = std::make_shared<std::atomic<bool>>(false);
            std::thread([picture = s.comes, done = s.done, number, side, degrees] {
                *picture = sheet(number, side, degrees);
                done->store(true);
            }).detach();
        }
        return s.texture;
    }

    void give(Shown& s)
    {
        if (s.texture && !s.done)
        {
            DDrawRhi::Context::forget(s.texture);
            s.texture = nullptr;
            s.side = 0;
        }
    }
}

const std::vector<Sheets::Place>& Sheets::places()
{
    return book().places;
}

Letters::Picture Sheets::ink(int number, int side, int across)
{
    const Book& b = book();
    const int all = static_cast<int>(b.places.size()), first = std::max(number, 0), last = number < 0 ? all : number + 1;
    Letters::Picture p;
    if (!all || last > all || side < 16 || side > 2048 || across < 1)
    {
        return p;
    }
    const int n = static_cast<int>(b.side), rows = number < 0 ? (all + across - 1) / across : 1;
    p.width = side * (number < 0 ? across : 1);
    p.height = side * rows;
    p.pixels.assign(static_cast<size_t>(p.width) * p.height, 0x002B1B11u);
    std::vector<uint8_t> drawn(static_cast<size_t>(n) * n);
    for (int k = first; k < last; ++k)
    {
        if (!unpack(b.sheets[static_cast<size_t>(k)], drawn))
        {
            LOG("Sheets: {} could not be read", k);
            continue;
        }
        const std::vector<float> ink = resize(n, side, [&](int x, int y) { return static_cast<float>(drawn[static_cast<size_t>(y) * n + x] >> 4) / 15.0f; });
        const std::vector<float> cross = resize(n, side, [&](int x, int y) { return static_cast<float>(drawn[static_cast<size_t>(y) * n + x] & 15) / 15.0f; });
        const int left = (k - first) % across * side, top = (k - first) / across * side;
        for (int y = 0; y < side; ++y)
        {
            for (int x = 0; x < side; ++x)
            {
                // The cross over the ink, as on the sheets at the map.
                const size_t from = static_cast<size_t>(y) * side + x;
                // Small, its lines are thinner than a pixel: a little more ink keeps them.
                const auto strong = [&](float v) { return side < 300 ? 1.0f - (1.0f - v) * (1.0f - v) : v; };
                const float i = 0.93f * strong(ink[from]), c = 0.88f * strong(cross[from]), a = i + c - i * c, red = a > 0.0f ? c / a : 0.0f;
                const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(255.0f * std::clamp(v, 0.0f, 1.0f))); };
                p.pixels[(static_cast<size_t>(top) + y) * p.width + left + x] = byte(a) << 24 | byte(0.17f + red * (0.47f - 0.17f)) << 16 |
                    byte(0.105f + red * (0.10f - 0.105f)) << 8 | byte(0.065f + red * (0.055f - 0.065f));
            }
        }
    }
    return p;
}

void Sheets::hold(uint32_t those)
{
    std::scoped_lock lock(g_lock);
    g_fresh = g_fresh || (those & ~g_held);
    g_held = those;
}

void Sheets::onMap(float mapX, float mapY, float scale, float pointerX, float pointerY)
{
    int was, is = -1;
    {
        std::scoped_lock lock(g_lock);
        g_seen = seconds();
        g_mapX = mapX;
        g_mapY = mapY;
        g_scale = scale;
        was = g_up;
        const std::vector<int> all = those(g_held);
        for (size_t k = 0; k < all.size() && g_height; ++k)
        {
            float x, y;
            placeOf(static_cast<int>(k), static_cast<int>(all.size()), static_cast<float>(g_height), x, y);
            const float half = 0.5f * kSmall * static_cast<float>(g_height);
            if (std::abs(pointerX - x) < half && std::abs(pointerY - y) < half)
            {
                is = all[k];
            }
        }
        g_up = is;
    }
    if (is >= 0 && is != was)
    {
        Sounds::play(kPaper, 1.0f, 0.55f);
    }
}

bool Sheets::over(float x, float y)
{
    std::scoped_lock lock(g_lock);
    const std::vector<int> all = those(g_held);
    for (size_t k = 0; k < all.size() && g_height; ++k)
    {
        float atX, atY;
        placeOf(static_cast<int>(k), static_cast<int>(all.size()), static_cast<float>(g_height), atX, atY);
        const float half = 0.5f * kSmall * static_cast<float>(g_height);
        if (std::abs(x - atX) < half && std::abs(y - atY) < half)
        {
            return true;
        }
    }
    return false;
}

bool Sheets::leads(float& mapX, float& mapY, UiCanvas::Bounds& into)
{
    std::scoped_lock lock(g_lock);
    if (g_up < 0 || !g_height)
    {
        return false;
    }
    ringOf(g_up, mapX, mapY);
    const float w = static_cast<float>(g_width), h = static_cast<float>(g_height), round = 1.15f * kRing * g_scale;
    const float right = w - round, left = std::min(largeLeft(h) + largeOf(w, h) + round, right);
    into = {left, std::min(round, 0.5f * h), right, std::max(h - round, 0.5f * h)};
    return true;
}

bool Sheets::pending()
{
    std::scoped_lock lock(g_lock);
    return g_held && (g_fresh || seconds() - g_seen < 3.0 * kStale);      // a little longer than it is open: what was large is given back
}

void Sheets::drawRhi(nvrhi::ITexture* target)
{
    const nvrhi::TextureDesc& frame = target->getDesc();
    const float width = static_cast<float>(frame.width), height = static_cast<float>(frame.height);
    const double now = seconds();
    uint32_t held;
    int up;
    float mapX, mapY, scale;
    bool open;
    {
        std::scoped_lock lock(g_lock);
        g_width = static_cast<int>(frame.width);
        g_height = static_cast<int>(frame.height);
        held = g_held;
        open = now - g_seen < kStale;
        up = open ? g_up : -1;
        mapX = g_mapX;
        mapY = g_mapY;
        scale = g_scale;
    }
    const double dt = std::clamp(now - g_last, 0.0, 0.1);
    g_last = now;
    const std::vector<int> all = those(held);
    const int side = static_cast<int>(kSmall * height);
    if (!open || all.empty())
    {
        // Closed: what is large is not kept.
        for (Shown& s : g_large)
        {
            s.up = 0.0f;
            if (s.done && s.done->load())
            {
                s.comes = nullptr;
                s.done = nullptr;
                s.side = 0;
            }
            give(s);
        }
        // Those at the edge are put together one after the other before he opens it: the first time they would take seconds to come.
        const auto next = std::ranges::find_if(all, [&](int i) { return g_small[i].done || g_small[i].side != side; });
        if (next != all.end())
        {
            get(g_small[*next], *next, side, kTurns[*next % std::size(kTurns)], now);
        }
        else
        {
            std::scoped_lock lock(g_lock);
            g_fresh = g_fresh && held != g_held;
        }
        return;
    }
    for (size_t k = 0; k < all.size(); ++k)
    {
        Shown& s = g_small[all[k]];
        nvrhi::ITexture* const t = get(s, all[k], side, kTurns[all[k] % std::size(kTurns)], now);
        s.up = std::clamp(s.up + static_cast<float>(all[k] == up ? dt / kComes : -dt / kGoes), 0.0f, 1.0f);
        if (!t)
        {
            continue;
        }
        float x, y;
        placeOf(static_cast<int>(k), static_cast<int>(all.size()), height, x, y);
        const float grown = 1.0f + 0.07f * smooth(s.up), w = static_cast<float>(t->getDesc().width) * grown;
        Letters::quad(target, t, x - 0.5f * w - 0.5f, y - 0.5f * w - 0.5f, w, w, 1.0f);
    }
    const int large = static_cast<int>(largeOf(width, height));
    for (int i = 0; i < static_cast<int>(book().places.size()); ++i)
    {
        Shown& s = g_large[i];
        nvrhi::ITexture* const t = i == up || s.up > 0.0f ? get(s, i, large, 0.0f, now) : nullptr;
        s.up = std::clamp(s.up + static_cast<float>(i == up && t ? dt / kComes : -dt / kGoes), 0.0f, 1.0f);
        if (now - s.left > 8.0)
        {
            give(s);
        }
        if (!t || s.up <= 0.0f)
        {
            continue;
        }
        const float alpha = smooth(s.up);
        if (!g_ring)
        {
            g_ring = Letters::texture(ring(), "ring");
        }
        if (g_ring)
        {
            float x, y;
            ringOf(i, x, y);
            const float w = kRing * scale * kRingPicture * (1.35f - 0.35f * alpha);
            Letters::quad(target, g_ring, (x - mapX) * scale - 0.5f * w - 0.5f, (y - mapY) * scale - 0.5f * w - 0.5f, w, w, alpha);
        }
        // Up from the edge it lies at.
        const float grown = 0.93f + 0.07f * alpha, w = static_cast<float>(t->getDesc().width) * grown;
        const float x = largeLeft(height) + 0.5f * static_cast<float>(large) - (1.0f - alpha) * 0.03f * height, y = 0.5f * height;
        Letters::quad(target, t, std::floor(x - 0.5f * w) - 0.5f, std::floor(y - 0.5f * w) - 0.5f, w, w, alpha);
    }
}
