#include "far_tiles.h"
#include "world_light.h"
#include "world_statics.h"
#include "ddrawrhi/luce.h"
#include "sacred/world.h"

#include <windows.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <memory>

namespace
{
    using namespace Sacred;

    // How far from a tile it is looked for what reaches into the picture, in the game's pixels: the world's biggest reach 1173 down, 1682 to the right,
    // 1357 up and 882 to the left of theirs, a lamp's light 1260. The shadow of a tree (Luce::kShadow) begins beside what else is drawn, not beyond it.
    constexpr int kDown = 1200, kRight = 1700, kUp = 1400, kLeft = 1300;
    constexpr int kShade = static_cast<int>(DDrawRhi::Luce::kShadow) + 600;       // from its tile: its foot stands up to half a thousand to the right
    constexpr int kAsked = 384;         // tiles whose objects are asked about in one frame: after a leap the rest follows in the next ones

    struct Reach
    {
        uint32_t chain = 0;             // the tile's first object when it was asked about: another one, and it is asked again
        int16_t box[4] = {1, 1, 0, 0};  // left, top, right, bottom from the tile's own pixel; nothing there: right before left
        int16_t shade[4] = {1, 1, 0, 0};        // where the shadows of its trees fall: they count only in the picture itself
    };
    struct Known
    {
        const Tile* tiles = nullptr;
        int32_t originX = INT_MIN, originY = INT_MIN;
        std::unique_ptr<Reach[]> reach;
        uint32_t used = 0;
    };
    Known g_known[12];
    uint32_t g_frame = 0;
    std::vector<FarTiles::Place> g_places;

    // The last answer holds while the walk begins on the same tile.
    struct Key
    {
        int32_t v[20];
        bool operator==(const Key& o) const { return std::memcmp(v, o.v, sizeof v) == 0; }
    };
    Key g_key = {};
    bool g_whole = false;
    float g_x = 0.0f, g_y = 0.0f;       // where it began in the view then

    Known& known(const Sector& s)
    {
        Known* oldest = g_known;
        for (Known& k : g_known)
        {
            if (k.tiles == s.tiles && k.originX == s.originX && k.originY == s.originY)
            {
                k.used = g_frame;
                return k;
            }
            oldest = k.used < oldest->used ? &k : oldest;
        }
        oldest->tiles = s.tiles;
        oldest->originX = s.originX;
        oldest->originY = s.originY;
        oldest->used = g_frame;
        oldest->reach = std::make_unique<Reach[]>(static_cast<size_t>(Sector::size) * Sector::size);
        return *oldest;
    }

    // How much of what stands in each of the nine pieces is there (FarTiles::there). A piece goes when the hero is over the side of the middle one that is
    // the farther from it: a few tiles before that what stands in it goes already, and what is new comes a few tiles after.
    struct Piece
    {
        int32_t originX = INT_MIN, originY = INT_MIN;
        float there = 1.0f;
        int32_t number = -1;            // as its objects have it; -1: nothing stands in it
    };

    int32_t numberOf(const cWorldView* view, const Sector& s)
    {
        for (int i = 0; i < Sector::size * Sector::size; ++i)
        {
            if (s.tiles[i].statics)
            {
                return WorldStatics::pieceOf(view, s.tiles[i].statics);
            }
        }
        return -1;
    }
    Piece g_pieces[9];
    bool g_changing = false;            // not all of them are wholly there
    double g_settled = 0.0;             // seconds
    constexpr float kBefore = 2.5f;     // tiles; a horse does them in the time below
    constexpr float kSoftly = 0.3f;     // seconds

    double seconds()
    {
        LARGE_INTEGER c, f;
        QueryPerformanceCounter(&c);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
    }

    void settle(const cWorldView* view, const FarTiles::Walk& w)
    {
        const double now = seconds();
        const float step = std::clamp(static_cast<float>(now - g_settled), 0.0f, 0.1f) / kSoftly;
        g_settled = now;
        // The tile in the middle of the view, counted in the nine pieces: the hero's.
        const float across = (0.5f * w.width - w.x) / 48.0f, down = (0.5f * w.height - w.y) / 24.0f;
        const float column = static_cast<float>(w.column) + 0.5f * (down + across), row = static_cast<float>(w.row) + 0.5f * (down - across);
        const float size = static_cast<float>(Sector::size);
        Piece next[9];
        bool any = false;
        for (int i = 0; i < 9; ++i)
        {
            const Sector* s = view->sectors[i];
            if (!s || !s->tiles)
            {
                continue;
            }
            const int c = i % 3, r = i / 3;
            float left = c == 0 ? 2.0f * size - column : c == 2 ? column - size : size;
            left = std::min(left, r == 0 ? 2.0f * size - row : r == 2 ? row - size : size);
            next[i] = {s->originX, s->originY, left > kBefore ? 1.0f : 0.0f};
            for (const Piece& p : g_pieces)
            {
                any = any || (p.originX == s->originX && p.originY == s->originY);
            }
        }
        g_changing = false;
        for (Piece& n : next)
        {
            if (n.originX == INT_MIN)
            {
                continue;
            }
            float was = any ? 0.0f : n.there;       // all of it new: another place, nothing to soften
            const Piece* same = nullptr;
            for (const Piece& p : g_pieces)
            {
                same = p.originX == n.originX && p.originY == n.originY ? &p : same;
            }
            was = same ? same->there : was;
            n.number = same ? same->number : numberOf(view, *view->sectors[&n - next]);
            n.there = std::clamp(n.there, was - step, was + step);
            g_changing = g_changing || n.there < 1.0f;
        }
        std::copy(std::begin(next), std::end(next), std::begin(g_pieces));
    }

    int floorDiv(int a, int b) { return a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0); }
}

const std::vector<FarTiles::Place>& FarTiles::find(const cWorldView* view, const Walk& w)
{
    if (!WorldLight::active() || !WorldStatics::ready())
    {
        g_places.clear();
        g_whole = false;
        g_changing = false;
        return g_places;
    }
    ++g_frame;
    settle(view, w);
    const WorldLight::Edges& e = WorldLight::edges();
    const float z = view->zoom;
    Key key = {{w.row, w.column, w.first, w.last, w.left, w.length, static_cast<int>(w.width), static_cast<int>(w.height), static_cast<int>(e.left * z),
        static_cast<int>(e.top * z), static_cast<int>(e.right * z)}};
    for (int i = 0; i < 9; ++i)
    {
        const Sector* s = view->sectors[i];
        key.v[11 + i] = s && s->tiles ? s->originX * 65536 + s->originY : INT_MIN;
    }
    if (g_whole && key == g_key)
    {
        for (Place& p : g_places)
        {
            p.x += w.x - g_x;
            p.y += w.y - g_y;
        }
        g_x = w.x;
        g_y = w.y;
        return g_places;
    }
    g_places.clear();
    g_key = key;
    g_whole = true;
    g_x = w.x;
    g_y = w.y;
    // What is drawn, from the walk's first tile; the view moves by up to a tile while that one stays.
    const float left = -e.left * z - w.x - 96.0f, top = -e.top * z - w.y - 48.0f;
    const float right = w.width + e.right * z - w.x + 96.0f, bottom = w.height + e.bottom * z - w.y + 48.0f;
    const float seen[4] = {-w.x - 96.0f, -w.y - 48.0f, w.width - w.x + 96.0f, w.height - w.y + 48.0f};
    int asked = 0;
    Known* slots[9] = {};
    const int n0 = static_cast<int>(std::floor((top - kDown) / 24.0f)), n1 = static_cast<int>(std::ceil((bottom + kUp) / 24.0f));
    for (int n = n0; n <= n1; ++n)
    {
        const int down = floorDiv(n, 2), odd = n - 2 * down;
        const bool walked = n >= w.first && n <= w.last;
        // Tile j is (row - j, column + j): those of the loaded ones, no others.
        const int r0 = w.row + down, c0 = w.column + down + odd;
        const int j0 = std::max({static_cast<int>(std::floor((std::min(left - kRight, seen[0] - kShade)) / 96.0f)), r0 - 3 * Sector::size + 1, -c0});
        const int j1 = std::min({static_cast<int>(std::ceil((right + kLeft) / 96.0f)), r0, 3 * Sector::size - 1 - c0});
        for (int j = j0; j <= j1; ++j)
        {
            if (walked && j >= -w.left && j < w.length)      // near the end of what is loaded a row may begin inside the walk
            {
                j = w.length - 1;
                continue;
            }
            const int r = r0 - j, c = c0 + j;
            const int slot = r / Sector::size * 3 + c / Sector::size;
            const Sector* s = view->sectors[slot];
            if (!s || !s->tiles)
            {
                continue;
            }
            const int at = r % Sector::size * Sector::size + c % Sector::size;
            const uint32_t chain = s->tiles[at].statics;
            if (!chain)
            {
                continue;
            }
            slots[slot] = slots[slot] ? slots[slot] : &known(*s);
            Reach& reach = slots[slot]->reach[at];
            if (reach.chain != chain)
            {
                if (++asked > kAsked)
                {
                    g_whole = false;
                    continue;
                }
                const int column = s->originX + c % Sector::size, row = s->originY + r % Sector::size;
                int32_t box[4], shade[4];
                WorldStatics::reach(view, chain, 48 * (column - row), 24 * (column + row), box, shade);
                for (int i = 0; i < 4; ++i)
                {
                    reach.box[i] = static_cast<int16_t>(std::clamp(box[i], -30000, 30000));
                    reach.shade[i] = static_cast<int16_t>(std::clamp(shade[i], -30000, 30000));
                }
                reach.chain = chain;
            }
            const float x = 48.0f * static_cast<float>(2 * j + odd), y = 24.0f * static_cast<float>(n);
            const auto meets = [x, y](const int16_t (&b)[4], float l, float t, float r, float d) {
                return b[2] > b[0] && x + b[2] > l && x + b[0] < r && y + b[3] > t && y + b[1] < d;
            };
            if (meets(reach.box, left, top, right, bottom) || meets(reach.shade, seen[0], seen[1], seen[2], seen[3]))
            {
                g_places.push_back({n, j, w.x + x, w.y + y, static_cast<int16_t>(slot), static_cast<int16_t>(at)});
            }
        }
    }
    return g_places;
}

void FarTiles::jumped()
{
    std::fill(std::begin(g_pieces), std::end(g_pieces), Piece{});
}

float FarTiles::there(uint16_t piece)
{
    if (g_changing)
    {
        for (const Piece& p : g_pieces)
        {
            if (p.originX != INT_MIN && p.number == piece)
            {
                return p.there;
            }
        }
    }
    return 1.0f;
}
