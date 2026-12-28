#include "pch.h"
#include "background.h"
#include "controller/aim_assist.h"
#include "render/crowd.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/figures.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/texture_stream.h"
#include "display/resolution.h"
#include "game/files.h"
#include "render/crowd_models.h"
#include "render/device_proxy.h"
#include "render/footprints.h"
#include "render/smoke.h"
#include "render/snowfall.h"
#include "render/variety.h"
#include "render/world_light.h"
#include "render/world_statics.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
    namespace Skin = DDraw9::Skin;
    using namespace Sacred;

    constexpr float kAcross = 1.92f, kToward = 0.86f, kUp = 1.72f;     // a unit of the models in the world's pixels: across, toward the viewer, up
    constexpr float kTau = 6.2831853f;
    constexpr uint16_t kNone = 0xFFFF;

    // abitanti.dat, as motore\folla writes it: the head, then all things (each with its corners), all bodies, clips (each with its bones and
    // poses), pictures, places, checks, people, points, turns and stops.
#pragma pack(push, 1)
    struct Head
    {
        char magic[4];                      // "ABI1"
        uint32_t things, bodies, clips, pictures, places, checks, people, points, turns, stops;
    };
    struct ThingRecord
    {
        char name[32], picture[32], bone[24];
        float place[12];
        uint32_t corners;                   // 0: the game's model of that name, turned and moved by `place`
    };
    struct BodyRecord
    {
        char model[32];
        uint16_t things[2];                 // what it holds
    };
    struct ClipRecord
    {
        uint32_t body;
        int32_t slot;                       // of the model's movements; less than 0: one of ours, its poses follow
        float rate, seconds, unit;
        uint32_t frames, bones;
    };
    struct PlaceRecord
    {
        char name[32];
        int32_t left, top, right, bottom;   // tiles
        uint32_t firstCheck, checks, first, people;
    };
    struct CheckRecord
    {
        uint16_t column, row, type, none;   // a tile, and what it is there
    };
    struct PersonRecord
    {
        enum Kind : uint8_t { Stands, Walks, Rounds, Ring };
        enum Flag : uint8_t { DryOnly = 1, Stays = 2, Small = 4 };       // goes in when it rains; steps aside for nobody; leaves no prints
        uint16_t body, picture;             // the first of its pictures, one a piece
        uint16_t clip, second;              // what it does; what it does in its turns, or where it stops
        uint8_t kind, flags;
        int16_t beside;                     // Walks, Rounds: pixels to the right of the way (two that go together); 0: on the right side of the road
        float x, y, yaw;                    // the world's pixels; radians, 0 to the right, up the screen a quarter turn. Ring: its middle
        float start;                        // seconds it is ahead
        float scale, red, green, blue;
        float front;                        // is drawn as if it stood that much nearer
        float from, to;                     // hours of the day; the same: always
        float pace;                         // Walks, Rounds: pixels a second; Ring: how far from the middle, less than 0: the other way round
        float stride;                       // pixels its clip goes in a second
        float round;                        // Stands: the seconds after which its turns come again; Ring: those of a round
        uint32_t first, count;              // Walks, Rounds: points; Stands: turns
        uint32_t firstStop, stops;
    };
    struct Point
    {
        float x, y;
    };
    struct Turn
    {
        float from, to;
    };
    struct StopRecord
    {
        float at, seconds, yaw;             // along the way; less than -100: it looks ahead; less than -2000: there is a door, and it is behind it so long
    };
#pragma pack(pop)

    // What somebody can do besides what is written down for it, of the game's own movements: stand, walk and run.
    enum Gait : uint8_t { Stand, Walk, Run, kGaits };
    struct Body
    {
        CrowdModels::Body of;
        uint16_t gaits[kGaits] = {kNone, kNone, kNone};     // clips
        float strides[kGaits] = {};                         // pixels they go in a second
        float hurries = 0.0f;                               // ... and it goes when it runs
        bool flees = false;                                 // it has them all
        bool guard = false;                                 // not drawn: the towns have soldiers of the game's, who fight
        Skin::Mesh* mesh = nullptr;
        std::vector<Skin::Indices*> pieces;
        bool good = false;
        int torch = -1;                     // of its palette: the bone a burning torch hangs on; and where that burns, as the body rests
        float flame[3] = {};
    };
    struct Clip
    {
        CrowdModels::Clip of;
        bool good = false;
    };
    struct Picture
    {
        std::string name;
        IDirectDrawSurface7* surface = nullptr;
        bool missing = false;
    };
    struct Place : PlaceRecord
    {
        bool close = false, known = false, ours = false;    // in sight or nearly; whether the map there is the one it was made for
        double since = 0.0;                                 // it came near
    };
    // A part of a walk: from one place of the way to another, or a stay. Seconds count from the start of its round.
    struct Leg
    {
        enum Door : uint8_t { Enters = 1, Leaves = 2, Inside = 4, On = 8 };      // it ends at a door, begins at one, is spent behind it; round and round without a rest
        float begins, from, to;
        float yaw, before, after;           // a stay: how it stands, how it came and how it goes on
        float covered;                      // the pixels its clip has gone in this round before
        uint8_t door;
    };
    // A monster is near: how somebody gets out of its way, and back when it is over.
    struct Flight
    {
        enum Does : uint8_t { Starts, Runs, Hides, Comes, Settles } does = Starts;
        bool indoors = false;               // where it hides is behind a door
        Gait gait = Run;
        float x = 0.0f, y = 0.0f, yaw = 0.0f;       // as Moment's
        float pace = 0.0f, weight = 0.0f;   // pixels a second; how much of its pose is its gait's
        float wait = 0.0f, shown = 1.0f;    // seconds until it runs, or comes back; in a doorway
        float sillX = 0.0f, sillY = 0.0f;   // of the door it went to
        double went = 0.0;                  // seconds of its gait's clip
        std::vector<Point> trail;           // where it came through, the first is where it was
    };
    struct Person : PersonRecord
    {
        uint32_t firstLeg = 0, legs = 0, place = 0;
        float lasts = 0.0f, covers = 0.0f;  // a round of its walk: seconds, and the pixels its clip goes
        bool good = false, there = false;
        float asideX = 0.0f, asideY = 0.0f, side = 0.0f;
        double asideAt = 0.0;
        double late = 0.0;                  // a walk: the seconds it was away from its way; it goes on where it left it
        std::unique_ptr<Flight> flight;
    };

    struct World
    {
        std::vector<Body> bodies;
        std::vector<Clip> clips;
        std::vector<Picture> pictures;
        std::vector<Place> places;
        std::vector<CheckRecord> checks;
        std::vector<Person> people;
        std::vector<Point> points;
        std::vector<float> along;           // at every point, the way up to it: pixels across, down the screen twice as many
        std::vector<Turn> turns;
        std::vector<StopRecord> stops;
        std::vector<Leg> legs;
    };

    // Where somebody is and what it does.
    struct Moment
    {
        float x = 0.0f, y = 0.0f, z = 0.0f, yaw = 0.0f;     // z: of the ground there, the models' units
        double a = 0.0, b = 0.0;            // seconds of its clip and of its second one
        float w = 0.0f;                     // how much of the second
        float moves = 0.0f;                 // how much it walks
        float shown = 1.0f;                 // less than 1: in a doorway
        uint16_t gait = kNone;              // a clip that has nothing to do with its own two: how much of it, and its seconds
        float g = 0.0f;
        double c = 0.0;
    };
    struct Seen
    {
        uint32_t person;
        int sum, across;                    // its tile: column and row together, and one less the other
        uint32_t at;                        // it comes before that entry of the list of what stands
        float depth;
        Moment now;
    };
    struct Creature
    {
        uint32_t id;
        float x, y;
    };

    // Over the tiles around the view: how far it is from each to the nearest door of a house, or out of sight, round the walls and well clear of
    // the monsters. Made when somebody runs, and anew while they do.
    class Ways
    {
    public:
        struct Door
        {
            Point front, sill;
        };
        struct Rect
        {
            double left, top, right, bottom;
            bool has(double x, double y, double across, double above, double below) const { return x > left - across && x < right + across && y > top - above && y < bottom + below; }
        };
        void make(const cWorldView* view, const Rect& seen, const std::vector<Point>& dangers, double seconds);
        // Where to go next from there; at a door, into it. False: nowhere, or it is out of sight already.
        bool from(float x, float y, Point& to, const Door*& door) const;
        bool old(double seconds, double than) const { return seconds < m_made || seconds - m_made > than; }

    private:
        static constexpr int kSide = 128, kStraight = 5, kSlant = 7, kOutOfSight = 90;
        static constexpr uint16_t kNever = 0xFFFF;
        static constexpr size_t kBuckets = 128;             // more than the dearest step
        enum Is : uint8_t { Free = 1, Inside = 2, Doorway = 4 };
        static Point middle(int column, int row) { return {48.0f * static_cast<float>(column - row), 24.0f * static_cast<float>(column + row + 1)}; }
        bool open(int i) const { return (m_is[i] & (Free | Inside)) == Free; }
        // The best of its neighbours, none across a corner; -1: it is as good as any.
        int next(int i) const;

        double m_made = -1000.0;
        int m_column = 0, m_row = 0;                        // of its first tile
        std::vector<uint8_t> m_is, m_fear;
        std::vector<uint16_t> m_cost;
        std::vector<int16_t> m_door;                        // whose front it is
        std::vector<Door> m_doors;
        std::vector<uint16_t> m_buckets[kBuckets];
    };

    struct State
    {
        std::atomic<World*> made{nullptr};
        std::atomic<bool> failed{false};
        bool wanted = false, atOnce = false;
        World* world = nullptr;
        IDirect3DDevice7* device = nullptr;     // that the meshes and pictures are of
        IDirectDraw7* draws = nullptr;

        bool ready = false;                     // of this frame: who is seen, and in what order
        WorldLight::Sight sight;
        double last = 0.0, jumped = 0.0;        // the last frame; when the time last was suddenly another: a game was loaded
        float hour = -1.0f;
        std::vector<Seen> seen;
        size_t next = 0;                        // the first of them not drawn yet
        uint32_t entry = 0;                     // of the list of what stands: the next one
        std::vector<Creature> creatures, before;    // that the game drew: this frame's, the last one's
        std::vector<uint32_t> monsters;         // who of them is one, asked now and then
        double asked = -1000.0;
        std::vector<Point> dangers;             // where they stand
        size_t away = 0;                        // how many run from them, or come back
        Ways ways;
        std::unordered_map<uint32_t, int> across;   // of a static object, its tile's column less its row
        uint32_t palettes = 0;
        bool logged = false, refused = false;
        bool burns = false;                     // who was drawn last carries a burning torch: there, of the models' space
        float flame[3] = {};
    } g;

    // The draw lists: cWorldView +0x96AD0, five vectors of 24-byte entries (world_light.cpp). The fourth has what stands, the last the roofs.
    constexpr size_t kStands = 3, kRoofs = 4, kEntryBytes = 24;
    struct List
    {
        const uint8_t* begin;
        const uint8_t* end;
        const uint8_t* capacity;
    };
    const List* lists(const void* view) { return reinterpret_cast<const List*>(static_cast<const uint8_t*>(view) + 0x96AD0); }
    struct Entry
    {
        uint32_t kind, id;
        float x, y;
    };
    Entry entryAt(const List& list, uint32_t i)
    {
        Entry e;
        std::memcpy(&e, list.begin + size_t{i} * kEntryBytes, sizeof(e));
        return e;
    }

    float smooth(float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
    float turned(float from, float to, float part) { return from + std::remainder(to - from, kTau) * part; }

    // ---- reading, on a thread of its own

    class Reader
    {
    public:
        explicit Reader(const std::string& path)
        {
            std::FILE* f = nullptr;
            if (fopen_s(&f, path.c_str(), "rb") || !f)
            {
                return;
            }
            std::fseek(f, 0, SEEK_END);
            const long size = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            m_bytes.resize(size > 0 && size < (64 << 20) ? static_cast<size_t>(size) : 0);
            m_good = !m_bytes.empty() && std::fread(m_bytes.data(), 1, m_bytes.size(), f) == m_bytes.size();
            std::fclose(f);
        }
        bool good() const { return m_good; }
        bool over() const { return m_good && m_at == m_bytes.size(); }
        template <class T>
        bool read(T* to, size_t count)
        {
            m_good = m_good && count <= (m_bytes.size() - m_at) / sizeof(T);
            if (m_good && count)
            {
                std::memcpy(to, m_bytes.data() + m_at, count * sizeof(T));
                m_at += count * sizeof(T);
            }
            return m_good;
        }
        template <class T>
        bool read(std::vector<T>& to, size_t count)
        {
            m_good = m_good && count <= (m_bytes.size() - m_at) / sizeof(T);
            to.resize(m_good ? count : 0);
            return read(to.data(), to.size());
        }

    private:
        std::vector<uint8_t> m_bytes;
        size_t m_at = 0;
        bool m_good = false;
    };

    template <size_t N>
    std::string text(const char (&c)[N]) { return std::string(c, strnlen(c, N)); }

    // A clip of ours has the bones of the skeleton it was made for: put in the order the body as it is here has them.
    bool arrange(const std::vector<uint8_t>& bones, std::vector<CrowdModels::Pose>& poses, const CrowdModels::Body& body, CrowdModels::Clip& clip)
    {
        std::vector<uint8_t> wants(body.bones);
        wants.insert(wants.end(), std::begin(body.marks), std::end(body.marks));
        std::vector<int> from(wants.size(), -1);
        for (size_t i = 0; i < wants.size(); ++i)
        {
            const auto there = std::find(bones.begin(), bones.end(), wants[i]);
            from[i] = there != bones.end() && wants[i] != CrowdModels::Body::kNoBone ? static_cast<int>(there - bones.begin()) : -1;
            if (from[i] < 0 && i < body.bones.size())
            {
                return false;
            }
        }
        clip.poses.resize(clip.frames * wants.size(), {{0, 0, 0, 32767}, {0, 0, 0}});
        for (uint32_t f = 0; f < clip.frames; ++f)
        {
            for (size_t i = 0; i < wants.size(); ++i)
            {
                if (from[i] >= 0)
                {
                    clip.poses[f * wants.size() + i] = poses[f * bones.size() + static_cast<size_t>(from[i])];
                }
            }
        }
        return true;
    }

    constexpr float kRamp = 0.35f, kTurns = 0.6f;      // seconds until it is on its way, and it takes to turn round

    // The way a walker looks at a place of its way when it goes on (`ahead` 1) or back (-1); only what lies between `low` and `high` counts, so
    // where the way turns back at a stop it still knows where it came from. A way that is walked round and round has no ends.
    float headingAt(const World& w, const Person& p, float s, float ahead, float low, float high);
    Point pointAt(const World& w, const Person& p, float s);

    // A walk's legs: there with its stops, a rest, and back; or round and round.
    void plan(World& w, Person& p)
    {
        const float length = w.along[p.first + p.count - 1];
        const std::span<const StopRecord> stops(w.stops.data() + p.firstStop, p.stops);
        const bool rounds = p.kind == PersonRecord::Rounds, on = rounds && stops.empty();
        p.firstLeg = static_cast<uint32_t>(w.legs.size());
        float t = 0.0f, covered = 0.0f;
        float came = rounds ? headingAt(w, p, length, 1.0f, on ? 0.0f : stops.back().at, length) : headingAt(w, p, 0.0f, 1.0f, 0.0f, length);
        const auto walk = [&](float from, float to) {
            const float far_ = std::abs(to - from);
            if (far_ < 1.0f)
            {
                return;
            }
            const bool leaves = w.legs.size() > p.firstLeg && w.legs.back().door & Leg::Inside;
            w.legs.push_back({t, from, to, 0.0f, 0.0f, 0.0f, covered, static_cast<uint8_t>((leaves ? Leg::Leaves : 0) | (on ? Leg::On : 0))});
            t += far_ / p.pace + (on ? 0.0f : kRamp);
            covered += far_;
            came = headingAt(w, p, to, to > from ? 1.0f : -1.0f, std::min(from, to), std::max(from, to));
        };
        const auto stay = [&](float at, float seconds, float yaw, float goes) {
            const float stands = yaw < -100.0f ? came : yaw;
            const bool inside = yaw < -2000.0f;
            if (inside && w.legs.size() > p.firstLeg)
            {
                w.legs.back().door |= Leg::Enters;
            }
            w.legs.push_back({t, at, at, stands, came, goes, covered, static_cast<uint8_t>(inside ? Leg::Inside : 0)});
            const float turns = std::min(std::abs(std::remainder(stands - came, kTau)), 1.2f) + std::min(std::abs(std::remainder(goes - stands, kTau)), 1.2f);
            covered += turns / 1.2f * kTurns * 0.9f * p.stride;
            t += std::max(seconds, 2.2f * kTurns);
            came = goes;
        };
        float at = 0.0f;
        for (size_t i = 0; i < stops.size(); ++i)
        {
            const StopRecord& s = stops[i];
            walk(at, s.at);
            at = s.at;
            const bool further = rounds || at < length - 1.0f;
            stay(at, s.seconds, s.yaw, further ? headingAt(w, p, at, 1.0f, at, i + 1 < stops.size() ? stops[i + 1].at : length) : headingAt(w, p, at, -1.0f, 0.0f, length));
        }
        walk(at, length);
        if (p.kind == PersonRecord::Walks)
        {
            if (!(p.stops && stops.back().at > length - 1.0f))
            {
                stay(length, 1.6f + std::fmod(p.start * 1.7f, 1.2f), -1000.0f, headingAt(w, p, length, -1.0f, 0.0f, length));
            }
            walk(length, 0.0f);
            stay(0.0f, 1.6f + std::fmod(p.start * 2.3f, 1.2f), -1000.0f, headingAt(w, p, 0.0f, 1.0f, 0.0f, length));
        }
        else if (w.legs.size() > p.firstLeg + 1 && w.legs[p.firstLeg].door & Leg::Inside)
        {
            w.legs.back().door |= Leg::Enters;      // its round ends at the door it began at
        }
        p.legs = static_cast<uint32_t>(w.legs.size()) - p.firstLeg;
        p.lasts = t;
        p.covers = covered;
    }

    // How far the game's own people go in a second, walking and running, in the models' units (motore\folla, passo.json). No run: it hurries.
    struct Strides
    {
        std::string_view model;
        float walks, runs;
    };
    constexpr Strides kStrides[] = {{"CITIZEN_FEM", 46.0f, 97.4f}, {"CITIZEN_MAL", 46.3f, 113.1f}, {"CITIZEN_FEM_CHILD", 29.7f, 61.5f}, {"CITIZEN_MAL_CHILD", 34.3f, 75.4f},
        {"FARMER_FEM", 46.4f, 99.9f}, {"FARMER_MAL", 46.1f, 115.8f}, {"NOBLE_FEM", 35.5f, 0.0f}, {"NOBLE_MAL", 43.9f, 109.9f}, {"GAUKLER_MAL", 50.0f, 130.2f},
        {"GAUKLER_MAL_02", 50.6f, 130.2f}, {"GAUKLER_FEM_01", 45.8f, 114.0f}, {"NOVIZIN", 46.5f, 106.1f}, {"NOVIZIN01", 46.5f, 106.1f}, {"NOVIZIN02", 46.5f, 106.1f}};

    // Who has all three can run away. The animals can't, and stay as they are.
    void teach(World& w, const std::vector<std::string>& models, CrowdModels::Pack& pack)
    {
        constexpr uint32_t kSlots[kGaits] = {1, 27, 40};
        for (size_t i = 0; i < models.size(); ++i)
        {
            Body& body = w.bodies[i];
            const Strides* const s = std::find_if(std::begin(kStrides), std::end(kStrides), [&](const Strides& a) { return a.model == models[i]; });
            if (!body.good || s == std::end(kStrides))
            {
                continue;
            }
            const float strides[kGaits] = {1.0f, s->walks * kAcross, s->runs * kAcross};
            for (size_t k = 0; k < kGaits; ++k)
            {
                Clip clip;
                if (strides[k] > 0.0f && w.clips.size() < kNone && pack.clip(models[i], kSlots[k], 20.0f, body.of, clip.of))
                {
                    clip.good = true;
                    body.gaits[k] = static_cast<uint16_t>(w.clips.size());
                    body.strides[k] = strides[k];
                    w.clips.push_back(std::move(clip));
                }
            }
            body.hurries = body.strides[Run];
            if (body.gaits[Run] == kNone)
            {
                body.gaits[Run] = body.gaits[Walk];
                body.strides[Run] = body.strides[Walk];
                body.hurries = 1.9f * body.strides[Walk];
            }
            body.flees = body.gaits[Stand] != kNone && body.gaits[Walk] != kNone;
        }
    }

    // A torch burns at the end that is farthest from the hand.
    void kindle(const CrowdModels::Extra& torch, int hand, Body& body)
    {
        const auto at = std::find(body.of.bones.begin(), body.of.bones.end(), static_cast<uint8_t>(hand));
        if (hand < 0 || at == body.of.bones.end())
        {
            return;
        }
        const size_t bone = static_cast<size_t>(at - body.of.bones.begin());
        const float* const from = body.of.pivots.data() + bone * 3;
        const auto away = [&](const CrowdModels::Extra::Corner& c) {
            return std::hypot(c.position[0] - from[0], c.position[1] - from[1], c.position[2] - from[2]);
        };
        float most = 0.0f, n = 0.0f, sum[3] = {};
        for (const CrowdModels::Extra::Corner& c : torch.corners)
        {
            most = std::max(most, away(c));
        }
        for (const CrowdModels::Extra::Corner& c : torch.corners)
        {
            if (away(c) > 0.9f * most)
            {
                n += 1.0f;
                for (int k = 0; k < 3; ++k)
                {
                    sum[k] += c.position[k];
                }
            }
        }
        if (n > 0.0f)
        {
            body.torch = static_cast<int>(bone);
            std::transform(sum, sum + 3, body.flame, [n](float x) { return x / n; });
        }
    }

    bool read(World& w, Reader& r, CrowdModels::Pack& pack)
    {
        Head h;
        constexpr uint32_t kMost = 1u << 20;
        if (!r.read(&h, 1) || std::memcmp(h.magic, "ABI1", 4) != 0 || h.things > 4096 || h.bodies > 4096 || h.clips > 16384 || h.pictures > 16384 || h.places > 1024 ||
            h.checks > kMost || h.people > 65535 || h.points > kMost || h.turns > kMost || h.stops > kMost)
        {
            return false;
        }
        std::vector<CrowdModels::Extra> things(h.things);
        std::vector<bool> has(h.things);
        for (uint32_t i = 0; i < h.things; ++i)
        {
            ThingRecord t;
            if (!r.read(&t, 1) || t.corners > 100000)
            {
                return false;
            }
            things[i].picture = text(t.picture);
            things[i].bone = text(t.bone);
            has[i] = t.corners ? r.read(things[i].corners, t.corners) : pack.thing(text(t.name), t.place, things[i]);
        }
        w.bodies.resize(h.bodies);
        std::vector<std::string> models(h.bodies);
        for (uint32_t i = 0; i < h.bodies; ++i)
        {
            BodyRecord b;
            if (!r.read(&b, 1))
            {
                return false;
            }
            models[i] = text(b.model);
            w.bodies[i].guard = models[i] == "SOLDIER";
            std::vector<const CrowdModels::Extra*> holds;
            bool all = true;
            for (const uint16_t t : b.things)
            {
                all = all && (t == kNone || (t < h.things && has[t]));
                if (all && t != kNone)
                {
                    holds.push_back(&things[t]);
                }
            }
            w.bodies[i].good = all && pack.body(models[i], holds, w.bodies[i].of);
            for (const CrowdModels::Extra* e : holds)
            {
                if (w.bodies[i].good && e->picture == "TORCH_ON")
                {
                    kindle(*e, pack.bone(models[i], e->bone), w.bodies[i]);
                }
            }
        }
        w.clips.resize(h.clips);
        std::vector<uint32_t> clipOf(h.clips);
        for (uint32_t i = 0; i < h.clips; ++i)
        {
            ClipRecord c;
            if (!r.read(&c, 1) || c.body >= h.bodies || c.frames > 20000 || c.bones > 256)
            {
                return false;
            }
            clipOf[i] = c.body;
            const Body& body = w.bodies[c.body];
            CrowdModels::Clip& clip = w.clips[i].of;
            if (c.slot >= 0)
            {
                w.clips[i].good = body.good && pack.clip(models[c.body], static_cast<uint32_t>(c.slot), c.rate, body.of, clip);
                continue;
            }
            std::vector<uint8_t> bones;
            std::vector<CrowdModels::Pose> poses;
            if (!r.read(bones, c.bones) || !r.read(poses, size_t{c.frames} * c.bones))
            {
                return false;
            }
            clip.seconds = c.seconds;
            clip.unit = c.unit;
            clip.frames = c.frames;
            w.clips[i].good = body.good && c.frames && c.seconds > 0.0f && arrange(bones, poses, body.of, clip);
        }
        for (uint32_t i = 0; i < h.pictures; ++i)
        {
            char name[32];
            r.read(&name, 1);
            w.pictures.push_back({text(name)});
        }
        for (uint32_t i = 0; i < h.places; ++i)
        {
            r.read(static_cast<PlaceRecord*>(&w.places.emplace_back()), 1);
        }
        r.read(w.checks, h.checks);
        for (uint32_t i = 0; i < h.people; ++i)
        {
            r.read(static_cast<PersonRecord*>(&w.people.emplace_back()), 1);
        }
        r.read(w.points, h.points);
        r.read(w.turns, h.turns);
        r.read(w.stops, h.stops);
        if (!r.over())
        {
            return false;
        }
        const auto within = [](uint32_t first, uint32_t count, size_t all) { return first <= all && count <= all - first; };
        for (uint32_t i = 0; i < h.places; ++i)
        {
            const Place& a = w.places[i];
            if (!within(a.firstCheck, a.checks, h.checks) || !within(a.first, a.people, h.people))
            {
                return false;
            }
            for (uint32_t k = 0; k < a.people; ++k)
            {
                w.people[a.first + k].place = i;
            }
        }
        w.along.resize(h.points);
        for (Person& p : w.people)
        {
            const bool walks = p.kind == PersonRecord::Walks || p.kind == PersonRecord::Rounds;
            if (p.kind > PersonRecord::Ring || p.body >= h.bodies || p.clip >= h.clips || clipOf[p.clip] != p.body || (p.second != kNone && (p.second >= h.clips ||
                clipOf[p.second] != p.body)) || !within(p.first, p.count, walks ? h.points : h.turns) || !within(p.firstStop, p.stops, h.stops) ||
                (walks && (p.count < 2 || !(p.pace > 1.0f) || !(p.stride > 1.0f) || p.second == kNone)) || (p.kind == PersonRecord::Ring && !(p.round > 0.1f)))
            {
                return false;
            }
            p.good = !w.bodies[p.body].guard && w.clips[p.clip].good && (p.second == kNone || w.clips[p.second].good) && p.picture + w.bodies[p.body].of.pieces.size() <= h.pictures;
            if (!walks || !p.good)
            {
                continue;
            }
            for (uint32_t k = 1; k < p.count; ++k)
            {
                const Point &a = w.points[p.first + k - 1], &b = w.points[p.first + k];
                w.along[p.first + k] = w.along[p.first + k - 1] + std::hypot(b.x - a.x, 2.0f * (b.y - a.y));
            }
            plan(w, p);
            p.good = p.legs > 0 && p.lasts > 1.0f;
        }
        teach(w, models, pack);
        return true;
    }

    void readAll(std::string people, std::string models)
    {
        LARGE_INTEGER f, began, over;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&began);
        std::unique_ptr<World> w;
        const char* wrong = "there is no memory for them";
        try
        {
            Reader r(people);
            CrowdModels::Pack pack(models);
            auto all = std::make_unique<World>();
            if (!r.good())
            {
                wrong = "their file is not there";
            }
            else if (!pack.good())
            {
                wrong = "the game's models can't be read";
            }
            else if (read(*all, r, pack))
            {
                w = std::move(all);
            }
            else
            {
                wrong = "their file is damaged or of another version";
            }
        }
        catch (const std::bad_alloc&)
        {
        }
        if (!w)
        {
            LOG("Crowd: {}: {}, the towns stay as the game has them", people, wrong);
            g.failed = true;
            return;
        }
        size_t bytes = 0, lost = 0;
        for (const Body& b : w->bodies)
        {
            bytes += b.of.vertices.size() * sizeof(Skin::Vertex) + b.of.order.size() * 2;
        }
        for (const Clip& c : w->clips)
        {
            bytes += c.of.poses.size() * sizeof(CrowdModels::Pose);
        }
        for (const Person& p : w->people)
        {
            lost += p.good || w->bodies[p.body].guard ? 0 : 1;
        }
        QueryPerformanceCounter(&over);
        LOG("Crowd: {} people in {} places, {} bodies, {} movements, {} KB, read in {} ms{}", w->people.size(), w->places.size(), w->bodies.size(), w->clips.size(), bytes >> 10,
            (over.QuadPart - began.QuadPart) * 1000 / f.QuadPart, lost ? std::format("; {} of them left out", lost) : std::string());
        g.made.store(w.release(), std::memory_order_release);
    }

    // ---- where everybody is

    Point pointAt(const World& w, const Person& p, float s)
    {
        const float* const along = w.along.data() + p.first;
        const Point* const points = w.points.data() + p.first;
        const uint32_t i = std::clamp<uint32_t>(static_cast<uint32_t>(std::upper_bound(along, along + p.count, s) - along), 1, p.count - 1);
        const float part = std::clamp((s - along[i - 1]) / std::max(along[i] - along[i - 1], 1e-3f), 0.0f, 1.0f);
        return {points[i - 1].x + (points[i].x - points[i - 1].x) * part, points[i - 1].y + (points[i].y - points[i - 1].y) * part};
    }

    float headingAt(const World& w, const Person& p, float s, float ahead, float low, float high)
    {
        const float length = w.along[p.first + p.count - 1], reach = 14.0f;
        Point a, b;
        if (p.kind == PersonRecord::Rounds && !p.stops)
        {
            a = pointAt(w, p, s < reach ? s - reach + length : s - reach);
            b = pointAt(w, p, s + reach > length ? s + reach - length : s + reach);
        }
        else
        {
            a = pointAt(w, p, std::max(s - reach, low));
            b = pointAt(w, p, std::min(s + reach, high));
        }
        return std::atan2(-(b.y - a.y) * 2.0f * ahead, (b.x - a.x) * ahead);
    }

    Moment momentOf(const World& w, const Person& p, double seconds)
    {
        Moment m;
        const double t = seconds + p.start;
        m.b = seconds * 1.0 + p.start * 1.7;
        if (p.kind == PersonRecord::Ring)
        {
            const float way = p.pace < 0.0f ? -1.0f : 1.0f, far_ = std::abs(p.pace);
            const float angle = p.yaw + way * kTau * static_cast<float>(std::fmod(seconds / p.round, 1.0));
            m.x = p.x + far_ * std::cos(angle);
            m.y = p.y - 0.5f * far_ * std::sin(angle);
            m.yaw = angle + way * kTau / 4.0f;
            m.a = p.start + seconds * (kTau * far_ / p.round / p.stride);
            m.moves = 1.0f;
            return m;
        }
        if (p.kind == PersonRecord::Stands)
        {
            m.x = p.x;
            m.y = p.y;
            m.yaw = p.yaw;
            m.a = t;
            if (p.second != kNone && p.count && p.round > 0.0f)
            {
                constexpr float kChanges = 0.45f;
                const float now = static_cast<float>(std::fmod(seconds, p.round));
                for (uint32_t i = 0; i < p.count; ++i)
                {
                    const Turn& u = w.turns[p.first + i];
                    for (const float at : {now, now - p.round, now + p.round})      // one that goes over the end
                    {
                        m.w = std::max(m.w, smooth((at - u.from) / kChanges) * (1.0f - smooth((at - u.to) / kChanges)));
                    }
                }
            }
            return m;
        }
        const double rounds = std::floor(t / p.lasts);
        const float now = static_cast<float>(t - rounds * p.lasts);
        const Leg* const legs = w.legs.data() + p.firstLeg;
        uint32_t i = 0;
        while (i + 1 < p.legs && legs[i + 1].begins <= now)
        {
            ++i;
        }
        const Leg& l = legs[i];
        float way = 0.0f;
        const float lasts = (i + 1 < p.legs ? legs[i + 1].begins : p.lasts) - l.begins, u = now - l.begins, left = lasts - u;
        const double before = rounds * p.covers + l.covered;
        if (l.from == l.to)
        {
            // It stands; when it comes and when it goes it turns, on its feet.
            const float in = smooth(u / kTurns), out = smooth((left - 0.1f) / kTurns);      // 1 as soon as it has turned; 1 until it turns to go
            m.yaw = left < 0.5f * lasts ? turned(l.after, l.yaw, out) : turned(l.before, l.yaw, in);
            const float first = std::min(std::abs(std::remainder(l.yaw - l.before, kTau)), 1.2f) / 1.2f, last = std::min(std::abs(std::remainder(l.after - l.yaw, kTau)), 1.2f) / 1.2f;
            const float steps = first * std::clamp(u / kTurns, 0.0f, 1.0f) + last * (1.0f - std::clamp((left - 0.1f) / kTurns, 0.0f, 1.0f));
            m.a = (before + steps * kTurns * 0.9 * p.stride) / p.stride;
            m.w = 1.0f - 0.6f * std::max(first * 4.0f * in * (1.0f - in), last * 4.0f * out * (1.0f - out));
            const Point at = pointAt(w, p, l.from);
            m.x = at.x;
            m.y = at.y;
            m.shown = l.door & Leg::Inside ? 0.0f : 1.0f;
            way = turned(l.before, l.after, 1.0f - out);
        }
        else
        {
            const float far_ = std::abs(l.to - l.from);
            const bool on = (l.door & Leg::On) != 0;
            const float gone = on ? p.pace * u : u < kRamp ? p.pace * u * u / (2.0f * kRamp) : left < kRamp ? far_ - p.pace * left * left / (2.0f * kRamp) : p.pace * (u - 0.5f * kRamp);
            const float ahead = l.to > l.from ? 1.0f : -1.0f, s = l.from + ahead * std::clamp(gone, 0.0f, far_);
            const Point at = pointAt(w, p, s);
            m.x = at.x;
            m.y = at.y;
            m.yaw = way = headingAt(w, p, s, ahead, std::min(l.from, l.to), std::max(l.from, l.to));
            m.moves = on ? 1.0f : smooth(std::min(u, left) / kRamp);
            // It is lost in the dark of a doorway, or comes out of it.
            constexpr float kSill = 8.0f, kDark = 34.0f;
            m.shown = (l.door & Leg::Enters ? smooth((far_ - gone - kSill) / kDark) : 1.0f) * (l.door & Leg::Leaves ? smooth((gone - kSill) / kDark) : 1.0f);
            m.w = 1.0f - m.moves;
            m.a = (before + gone) / p.stride;
        }
        // On the right side of the road, or beside the other.
        const float right = p.beside ? static_cast<float>(p.beside) : 9.0f;
        m.x += right * std::sin(way);
        m.y += 0.5f * right * std::cos(way);
        return m;
    }

    // ---- the map under them

    // How high the ground lies: the game puts its creatures on heights of their own, those of a tile's corners (left, top, right, bottom), each
    // worth 2.5 of the models' units. The drawn ground's (Tile::heights) are pixels, and differ where a bridge or a terrace is.
    float heightAt(const cWorldView* view, float x, float y)
    {
        const float u = 0.5f * (x / 48.0f + y / 24.0f), v = 0.5f * (y / 24.0f - x / 48.0f), column = std::floor(u), row = std::floor(v);
        const Tile* const tile = view->tileAt(static_cast<int>(column), static_cast<int>(row));
        if (!tile)
        {
            return 0.0f;
        }
        const int8_t (&h)[4] = tile->floors;
        const float a = u - column, b = v - row;
        return 2.5f * ((1.0f - a) * ((1.0f - b) * h[1] + b * h[0]) + a * ((1.0f - b) * h[2] + b * h[3]));
    }

    bool passable(const Tile* tile)
    {
        const uint8_t n = tile ? tile->nature : 1;
        return (n & 15) != 1 && (n & 15) != 2 && n >> 4 != 9 && n >> 4 != 10;
    }

    // Nobody walks into a wall or into the water to make way.
    bool freeAt(const cWorldView* view, float x, float y)
    {
        const float u = 0.5f * (x / 48.0f + y / 24.0f), v = 0.5f * (y / 24.0f - x / 48.0f);
        const Tile* const tile = view->tileAt(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)));
        return passable(tile);
    }

    // Whether the map here is the one these people were put into: another world, or somebody else's map, has none of them.
    void look(const cWorldView* view, const World& w, Place& place)
    {
        uint32_t there = 0, right = 0;
        for (uint32_t i = 0; i < place.checks; ++i)
        {
            const CheckRecord& c = w.checks[place.firstCheck + i];
            if (const Tile* const tile = view->tileAt(c.column, c.row))
            {
                ++there;
                right += tile->nature == c.type ? 1 : 0;
            }
        }
        if (there < std::min(place.checks, 12u))
        {
            return;         // too little of it is loaded to tell
        }
        place.known = true;
        place.ours = right * 10 >= there * 9;
        LOG("Crowd: {}, {} people{}", text(place.name), place.people, place.ours ? "" : std::format(": not here, only {} of {} tiles are as they should be", right, there));
    }

    // ---- making way

    // Somebody comes too near: it goes around, or a step back if it stands. Pixels across; down the screen counts twice.
    void aside(const World& w, Person& p, Moment& m, float passed)
    {
        constexpr float kRoom = 46.0f;
        float wantX = 0.0f, wantY = 0.0f, most = 0.0f;
        const float goX = std::cos(m.yaw), goY = std::sin(m.yaw);          // the ground's plane, y away from the viewer
        float side = 0.0f;
        for (const Creature& c : g.before)
        {
            const float dx = m.x - c.x, dy = -2.0f * (m.y - c.y);
            if (std::abs(dx) > 3.0f * kRoom || std::abs(dy) > 3.0f * kRoom)
            {
                continue;
            }
            if (p.kind == PersonRecord::Stands)
            {
                const float far_ = std::max(std::hypot(dx, dy), 1.0f), near_ = kRoom - far_;
                if (near_ > most)
                {
                    most = near_;
                    wantX = dx / far_ * near_;
                    wantY = dy / far_ * near_;
                }
                continue;
            }
            const float ahead = dx * goX + dy * goY, beside = -dx * goY + dy * goX;     // of them; to the left of the way
            const float comes = smooth(1.5f - std::abs(ahead) / (1.6f * kRoom));
            const float to = p.side != 0.0f ? p.side : beside >= 0.0f ? 1.0f : -1.0f;
            const float near_ = comes * (kRoom - to * beside);
            if (std::abs(beside) < kRoom && near_ > most)
            {
                most = near_;
                side = to;
                wantX = -goY * to * near_;
                wantY = goX * to * near_;
            }
        }
        p.side = most > 0.0f ? side : std::hypot(p.asideX, p.asideY) < 1.0f ? 0.0f : p.side;
        const auto* const view = static_cast<const cWorldView*>(g.sight.view);
        if (most > 0.0f && !freeAt(view, m.x + wantX, m.y - 0.5f * wantY))
        {
            // The other side then, or it stays where it is.
            p.side = p.kind == PersonRecord::Stands ? 0.0f : -side;
            wantX = wantY = 0.0f;
        }
        const float part = 1.0f - std::exp(-passed / 0.22f), beforeX = p.asideX, beforeY = p.asideY;
        p.asideX += (wantX - p.asideX) * part;
        p.asideY += (wantY - p.asideY) * part;
        if (std::abs(p.asideX) + std::abs(p.asideY) < 0.02f)
        {
            p.asideX = p.asideY = 0.0f;
            return;
        }
        m.x += p.asideX;
        m.y -= 0.5f * p.asideY;
        if (p.kind == PersonRecord::Stands && passed > 0.0f)
        {
            m.moves = std::min(std::hypot(p.asideX - beforeX, p.asideY - beforeY) / passed / 60.0f, 1.0f);
        }
        (void)w;
    }

    // ---- a monster is near

    void Ways::make(const cWorldView* view, const Rect& seen, const std::vector<Point>& dangers, double seconds)
    {
        m_made = seconds;
        const double x = 0.5 * (seen.left + seen.right) / 48.0, y = 0.5 * (seen.top + seen.bottom) / 24.0;
        m_column = static_cast<int>(std::floor(0.5 * (x + y))) - kSide / 2;
        m_row = static_cast<int>(std::floor(0.5 * (y - x))) - kSide / 2;
        constexpr int kAll = kSide * kSide;
        m_is.assign(kAll, 0);
        m_fear.assign(kAll, 0);
        m_cost.assign(kAll, kNever);
        m_door.assign(kAll, -1);
        m_doors.clear();
        for (int r = 0, i = 0; r < kSide; ++r)
        {
            for (int c = 0; c < kSide; ++c, ++i)
            {
                if (const Tile* const tile = view->tileAt(m_column + c, m_row + r))
                {
                    m_is[i] = static_cast<uint8_t>((passable(tile) ? Free : 0) | (tile->marks & 1 ? Inside : 0) | (tile->marks & 4 ? Doorway : 0));
                }
            }
        }
        for (const Point& d : dangers)
        {
            constexpr int kReach = 7;
            const float u = 0.5f * (d.x / 48.0f + d.y / 24.0f) - static_cast<float>(m_column), v = 0.5f * (d.y / 24.0f - d.x / 48.0f) - static_cast<float>(m_row);
            const int c = static_cast<int>(std::floor(u)), r = static_cast<int>(std::floor(v));
            for (int b = std::max(r - kReach, 0); b <= std::min(r + kReach, kSide - 1); ++b)
            {
                for (int a = std::max(c - kReach, 0); a <= std::min(c + kReach, kSide - 1); ++a)
                {
                    const float far_ = std::hypot(static_cast<float>(a) + 0.5f - u, static_cast<float>(b) + 0.5f - v);
                    uint8_t& fear = m_fear[b * kSide + a];
                    fear = std::max<uint8_t>(fear, far_ < 2.5f ? 55 : far_ < 4.5f ? 22 : far_ < 7.0f ? 7 : 0);
                }
            }
        }
        // The doors that can be seen: out of the house on one side only, and that toward the viewer (motore\folla, luogo.py). A passage has two.
        const auto out = [&](int c, int r, int a, int b) {
            for (int k = 1; k <= 3; ++k)
            {
                const int u = c + a * k, v = r + b * k;
                if (u < 0 || v < 0 || u >= kSide || v >= kSide || !(m_is[v * kSide + u] & Free))
                {
                    return 0;
                }
                if (open(v * kSide + u))
                {
                    return k;
                }
            }
            return 0;
        };
        const auto seed = [&](int i, int cost) {
            m_cost[i] = static_cast<uint16_t>(cost);
            m_buckets[cost].push_back(static_cast<uint16_t>(i));
        };
        for (int r = 0, i = 0; r < kSide; ++r)
        {
            for (int c = 0; c < kSide; ++c, ++i)
            {
                if (open(i))
                {
                    const Point at = middle(m_column + c, m_row + r);
                    if (m_cost[i] == kNever && !seen.has(at.x, at.y, 100.0, 70.0, 170.0))
                    {
                        seed(i, kOutOfSight);
                    }
                }
                if (!(m_is[i] & Doorway))
                {
                    continue;
                }
                const int right = out(c, r, 1, 0), left = out(c, r, 0, 1);
                if ((right != 0) == (left != 0) || out(c, r, -1, 0) || out(c, r, 0, -1))
                {
                    continue;
                }
                const int a = right ? 1 : 0, b = right ? 0 : 1, k = right + left, front = (r + b * k) * kSide + c + a * k;
                const Point door = middle(m_column + c, m_row + r);
                if (m_fear[front] >= 55 || m_door[front] >= 0 || std::any_of(m_doors.begin(), m_doors.end(), [&](const Door& d) {
                        return std::hypot(d.sill.x - door.x, 2.0f * (d.sill.y - door.y)) < 2.5f * 67.9f; }))
                {
                    continue;
                }
                m_door[front] = static_cast<int16_t>(m_doors.size());
                m_doors.push_back({middle(m_column + c + a * k, m_row + r + b * k), {door.x + 0.45f * 48.0f * static_cast<float>(a - b), door.y + 0.45f * 24.0f}});
                seed(front, 0);
            }
        }
        // From there over all the tiles, the nearest first (Dial).
        for (size_t now = 0, empty = 0; empty < kBuckets && now < kNever; ++now)
        {
            std::vector<uint16_t>& bucket = m_buckets[now % kBuckets];
            empty = bucket.empty() ? empty + 1 : 0;
            for (size_t n = 0; n < bucket.size(); ++n)
            {
                const int i = bucket[n], c = i % kSide, r = i / kSide;
                if (m_cost[i] != now)
                {
                    continue;       // it has been reached another way since
                }
                for (int b = -1; b <= 1; ++b)
                {
                    for (int a = -1; a <= 1; ++a)
                    {
                        const int u = c + a, v = r + b, j = v * kSide + u;
                        if ((!a && !b) || u < 0 || v < 0 || u >= kSide || v >= kSide || !open(j) || (a && b && (!open(r * kSide + u) || !open(v * kSide + c))))
                        {
                            continue;
                        }
                        const size_t cost = now + (a && b ? kSlant : kStraight) + m_fear[j];
                        if (cost < m_cost[j])
                        {
                            m_cost[j] = static_cast<uint16_t>(cost);
                            m_buckets[cost % kBuckets].push_back(static_cast<uint16_t>(j));
                        }
                    }
                }
            }
            bucket.clear();
        }
        for (std::vector<uint16_t>& bucket : m_buckets)
        {
            bucket.clear();
        }
    }

    int Ways::next(int i) const
    {
        const int c = i % kSide, r = i / kSide;
        int best = -1, least = m_cost[i];
        for (int b = -1; b <= 1; ++b)
        {
            for (int a = -1; a <= 1; ++a)
            {
                const int u = c + a, v = r + b, j = v * kSide + u;
                if ((!a && !b) || u < 0 || v < 0 || u >= kSide || v >= kSide || m_cost[j] == kNever || (a && b && (!open(r * kSide + u) || !open(v * kSide + c))))
                {
                    continue;
                }
                const int cost = m_cost[j] + (a && b ? kSlant : kStraight);
                if (cost <= least)
                {
                    least = cost;
                    best = j;
                }
            }
        }
        return best;
    }

    bool Ways::from(float x, float y, Point& to, const Door*& door) const
    {
        door = nullptr;
        const int c = static_cast<int>(std::floor(0.5f * (x / 48.0f + y / 24.0f))) - m_column, r = static_cast<int>(std::floor(0.5f * (y / 24.0f - x / 48.0f))) - m_row;
        if (m_cost.empty() || c < 0 || r < 0 || c >= kSide || r >= kSide)
        {
            return false;
        }
        int i = r * kSide + c;
        if (m_cost[i] == kNever)
        {
            // On a bench, behind a stall: to the nearest tile a way leads from.
            float least = 1e9f;
            for (int v = std::max(r - 2, 0); v <= std::min(r + 2, kSide - 1); ++v)
            {
                for (int u = std::max(c - 2, 0); u <= std::min(c + 2, kSide - 1); ++u)
                {
                    const Point at = middle(m_column + u, m_row + v);
                    const float far_ = std::hypot(at.x - x, 2.0f * (at.y - y));
                    if (m_cost[v * kSide + u] != kNever && far_ < least)
                    {
                        least = far_;
                        to = at;
                    }
                }
            }
            return least < 1e9f;
        }
        const int began = i;
        for (int step = 0; step < 2 && m_door[i] < 0; ++step)
        {
            const int j = next(i);
            if (j < 0)
            {
                break;
            }
            // Two tiles on, if nothing is in the way there.
            const Point at = middle(m_column + j % kSide, m_row + j / kSide);
            bool clear = true;
            for (int k = 1; step && clear && k < 6; ++k)
            {
                const float part = static_cast<float>(k) / 6.0f, px = x + (at.x - x) * part, py = y + (at.y - y) * part;
                const int u = static_cast<int>(std::floor(0.5f * (px / 48.0f + py / 24.0f))) - m_column, v = static_cast<int>(std::floor(0.5f * (py / 24.0f - px / 48.0f))) - m_row;
                clear = u >= 0 && v >= 0 && u < kSide && v < kSide && open(v * kSide + u);
            }
            if (!clear)
            {
                break;
            }
            i = j;
        }
        if (m_door[began] >= 0)
        {
            door = &m_doors[m_door[began]];
            to = door->sill;
            return true;
        }
        to = middle(m_column + i % kSide, m_row + i / kSide);
        return i != began;
    }

    float apart(float x, float y, const Point& p) { return std::hypot(x - p.x, 2.0f * (y - p.y)); }

    // How near the nearest monster is.
    float danger(float x, float y)
    {
        float least = 1e9f;
        for (const Point& d : g.dangers)
        {
            least = std::min(least, apart(x, y, d));
        }
        return least;
    }

    void lookOut(double seconds)
    {
        cObjectManager* const all = cObjectManager::instance();
        if (seconds < g.asked || seconds - g.asked > 0.25)
        {
            g.asked = seconds;
            g.monsters.clear();
            for (const Creature& c : g.before)
            {
                const cObject* const o = all ? all->object(c.id) : nullptr;
                if (o && !Variety::townsfolk(o->type) && AimAssist::hostile(c.id))
                {
                    g.monsters.push_back(c.id);
                }
            }
        }
        g.dangers.clear();
        for (const Creature& c : g.before)
        {
            if (std::find(g.monsters.begin(), g.monsters.end(), c.id) != g.monsters.end())
            {
                g.dangers.push_back({c.x, c.y});
            }
        }
        const int fright = Config::debug.fright;
        if (const cObject* const hero = fright && all ? all->hero() : nullptr; hero && (fright == 1 || std::fmod(seconds, 60.0) < fright))
        {
            g.dangers.push_back({static_cast<float>(48.0 * (hero->x - hero->y) / 53.66563), static_cast<float>(24.0 * (hero->x + hero->y) / 53.66563)});
        }
    }

    // 0 to 1, always the same for the same person.
    float chance(uint32_t person, uint32_t which)
    {
        uint32_t h = person * 2654435761u + which * 1013904223u + 374761393u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;
    }

    constexpr float kSees = 430.0f, kSafe = 720.0f;     // so near a monster is seen, and so far away it has to be until somebody comes back: pixels across

    // Where somebody who saw a monster is now, and what it does; `m`: where it would be. False: nobody sees it.
    bool flee(const World& w, Person& p, uint32_t number, Moment& m, float passed)
    {
        Flight& f = *p.flight;
        const Body& body = w.bodies[p.body];
        if (f.does == Flight::Starts)
        {
            f.wait -= passed;
            if (f.wait > 0.0f)
            {
                return true;
            }
            if (danger(m.x, m.y) > kSafe)
            {
                p.flight.reset();       // it is over already
                return true;
            }
            f.does = Flight::Runs;
            f.x = m.x;
            f.y = m.y;
            f.yaw = m.yaw;
            f.trail.assign(1, {m.x, m.y});
            p.asideX = p.asideY = p.side = 0.0f;
        }
        const auto turn = [&](float to, float rate) { f.yaw += std::clamp(std::remainder(to - f.yaw, kTau), -rate * passed, rate * passed); };
        const auto blend = [&](float to, float within) { f.weight += std::clamp(to - f.weight, -passed / within, passed / within); };
        // A step to a place; how far it was. It slows down until it looks where it goes.
        const auto go = [&](const Point& to, float pace) {
            const float dx = to.x - f.x, dy = -2.0f * (to.y - f.y), far_ = std::hypot(dx, dy);
            f.pace += std::clamp(pace - f.pace, -900.0f * passed, 600.0f * passed);
            if (far_ > 0.5f)
            {
                const float yaw = std::atan2(dy, dx);
                turn(yaw, 10.0f);
                const float step = std::min(f.pace * passed * std::max(0.2f, std::cos(std::remainder(yaw - f.yaw, kTau))), far_);
                f.x += dx / far_ * step;
                f.y -= 0.5f * dy / far_ * step;
                f.went += step / (body.strides[f.gait] * p.scale);
            }
            return far_;
        };
        const auto hide = [&](bool indoors) {
            f.does = Flight::Hides;
            f.indoors = indoors;
            f.gait = Stand;
            f.pace = 0.0f;
            f.wait = 2.5f + 4.5f * chance(number, 3);
        };
        const bool walker = p.kind == PersonRecord::Walks || p.kind == PersonRecord::Rounds;
        if (walker && f.does != Flight::Settles)
        {
            p.late += passed;
        }
        float moves = 0.0f;
        switch (f.does)
        {
        case Flight::Runs:
        {
            blend(1.0f, 0.18f);
            Point to;
            const Ways::Door* door = nullptr;
            if (g.ways.old(g.sight.seconds, 1.5))
            {
                break;      // it is found out in a moment
            }
            if (!g.ways.from(f.x, f.y, to, door))
            {
                hide(false);
                break;
            }
            f.gait = Run;
            moves = 1.0f;
            const float hurries = body.hurries * p.scale;
            if (door)
            {
                const float far_ = go(to, hurries);
                f.shown = std::min(f.shown, smooth((far_ - 8.0f) / 34.0f));
                if (far_ < 9.0f)
                {
                    f.trail.push_back(door->front);
                    f.sillX = to.x;
                    f.sillY = to.y;
                    hide(true);
                }
                break;
            }
            // Side by side rather than one in the other.
            to.x += 26.0f * (chance(number, 4) - 0.5f);
            to.y += 13.0f * (chance(number, 5) - 0.5f);
            go(to, hurries);
            if (apart(f.x, f.y, f.trail.back()) > 60.0f)
            {
                f.trail.push_back({f.x, f.y});
            }
            break;
        }
        case Flight::Hides:
        {
            const float near_ = danger(f.x, f.y);
            f.went += passed;
            if (!f.indoors)
            {
                blend(1.0f, 0.18f);
                Point to;
                const Ways::Door* door = nullptr;
                if (near_ < kSees && !g.ways.old(g.sight.seconds, 1.5) && g.ways.from(f.x, f.y, to, door))
                {
                    f.does = Flight::Runs;
                    break;
                }
                for (const Point& d : g.dangers)
                {
                    if (near_ < kSafe && apart(f.x, f.y, d) <= near_)
                    {
                        turn(std::atan2(-2.0f * (d.y - f.y), d.x - f.x), 3.0f);     // it doesn't let it out of its sight
                    }
                }
            }
            f.wait = std::min(near_, danger(m.x, m.y)) < kSafe ? 2.5f + 4.5f * chance(number, 3) : f.wait - passed;
            if (f.wait <= 0.0f)
            {
                f.does = Flight::Comes;
                f.gait = Walk;
                f.went = 0.0;
                f.weight = f.indoors ? 1.0f : f.weight;
            }
            break;
        }
        case Flight::Comes:
        {
            if (danger(f.x, f.y) < kSees)
            {
                f.does = Flight::Runs;
                break;
            }
            blend(1.0f, 0.3f);
            moves = 1.0f;
            const float pace = body.strides[Walk] * p.scale;
            if (!f.trail.empty())
            {
                if (go(f.trail.back(), pace) < 12.0f)
                {
                    f.trail.pop_back();
                }
            }
            else if (const float far_ = go({m.x, m.y}, pace); far_ < std::max(4.0f, 2.0f * pace * passed))
            {
                f.does = Flight::Settles;
                f.sillX = f.x - m.x;
                f.sillY = f.y - m.y;
            }
            if (f.indoors)
            {
                const float out = apart(f.x, f.y, {f.sillX, f.sillY});
                f.shown = smooth((out - 8.0f) / 34.0f);
                f.indoors = out < 43.0f && f.does == Flight::Comes;
            }
            break;
        }
        default:        // Settles: it is back at what it did
        {
            blend(0.0f, 0.35f);
            turn(m.yaw, 6.0f);
            f.x = m.x + f.sillX * f.weight;
            f.y = m.y + f.sillY * f.weight;
            moves = m.moves;
            f.shown = m.shown;
            if (f.weight <= 0.0f && std::abs(std::remainder(m.yaw - f.yaw, kTau)) < 0.06f)
            {
                p.flight.reset();
                return true;
            }
            break;
        }
        }
        m.x = f.x;
        m.y = f.y;
        m.yaw = f.yaw;
        m.moves = moves;
        m.shown = f.shown;
        m.gait = body.gaits[f.gait];
        m.g = smooth(f.weight);
        m.c = f.went;
        return f.shown > 0.02f;
    }

    // ---- drawing

    // What it needs on the graphics card; a little of that every frame. False: not all is there yet.
    bool dressed(World& w, const Person& p, int& may)
    {
        Body& body = w.bodies[p.body];
        if (!body.mesh)
        {
            if (may <= 0)
            {
                return false;
            }
            --may;
            body.mesh = Skin::createMesh(g.device, body.of.vertices.data(), static_cast<uint32_t>(body.of.vertices.size()));
            body.pieces.clear();
            for (const CrowdModels::Piece& piece : body.of.pieces)
            {
                body.pieces.push_back(Skin::createIndices(g.device, body.of.order.data() + piece.first, piece.count));
            }
            body.good = body.mesh && std::find(body.pieces.begin(), body.pieces.end(), nullptr) == body.pieces.end();
        }
        bool all = body.good;
        for (size_t i = 0; i < body.of.pieces.size(); ++i)
        {
            Picture& picture = w.pictures[p.picture + i];
            if (picture.surface || picture.missing)
            {
                all = all && !picture.missing;
                continue;
            }
            all = false;
            if (may <= 0)
            {
                continue;
            }
            --may;
            const std::string name = picture.name + ".TGA";
            const DDrawRhi::AncariaPack::Picture* const of = DDrawRhi::AncariaPack::find(name);
            if (of && g.draws)
            {
                DDSURFACEDESC2 desc{};
                desc.dwSize = sizeof(desc);
                desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
                desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
                desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
                desc.dwWidth = of->width / 2;
                desc.dwHeight = of->height / 2;
                desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
                DDrawRhi::TextureStream::Source source;
                source.type = 6;
                source.width = static_cast<uint16_t>(desc.dwWidth);
                source.height = static_cast<uint16_t>(desc.dwHeight);
                source.picture = of;
                source.hints = DDrawRhi::Figures::hintsOf(name);
                IDirectDrawSurface7* surface = nullptr;
                if (SUCCEEDED(g.draws->CreateSurface(&desc, &surface, nullptr)) && DDrawRhi::Surface::from(surface)->stream(source))
                {
                    picture.surface = surface;
                }
                else if (surface)
                {
                    surface->Release();
                }
            }
            if (!picture.surface)
            {
                picture.missing = true;
                LOG("Crowd: no picture {}", name);
            }
        }
        return all;
    }

    // The bones of a clip at a second, times `weight`, put with what is there.
    struct Mix
    {
        float turn[Skin::kMaxBones + CrowdModels::Body::kMarks][4];
        float place[Skin::kMaxBones + CrowdModels::Body::kMarks][3];
        size_t columns = 0;

        void add(const CrowdModels::Clip& c, double second, float weight, bool first)
        {
            const double at = std::fmod(second, static_cast<double>(c.seconds)) / c.seconds, frame = (at < 0.0 ? at + 1.0 : at) * c.frames;
            const uint32_t i = std::min(static_cast<uint32_t>(frame), c.frames - 1), j = i + 1 < c.frames ? i + 1 : 0;
            const float part = static_cast<float>(frame - i);
            for (const auto& [f, w] : {std::pair{i, weight * (1.0f - part)}, std::pair{j, weight * part}})
            {
                const CrowdModels::Pose* const pose = c.poses.data() + f * columns;
                const float move = w * c.unit, turns = w / 32767.0f;
                for (size_t b = 0; b < columns; ++b)
                {
                    float q[4] = {pose[b].turn[0] * turns, pose[b].turn[1] * turns, pose[b].turn[2] * turns, pose[b].turn[3] * turns};
                    if (first)
                    {
                        std::copy_n(q, 4, turn[b]);
                        for (int k = 0; k < 3; ++k)
                        {
                            place[b][k] = pose[b].place[k] * move;
                        }
                        continue;
                    }
                    const float same = q[0] * turn[b][0] + q[1] * turn[b][1] + q[2] * turn[b][2] + q[3] * turn[b][3] < 0.0f ? -1.0f : 1.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        turn[b][k] += same * q[k];
                    }
                    for (int k = 0; k < 3; ++k)
                    {
                        place[b][k] += pose[b].place[k] * move;
                    }
                }
                first = false;
            }
        }
    };

    // The pose, turned and scaled: the model's right, front and up to the world's right, toward the viewer and up. Its feet and its head too;
    // false: it leaves no prints.
    bool pose(const Person& p, const Moment& m, float* palette, float (&marks)[CrowdModels::Body::kMarks][3])
    {
        const World& w = *g.world;
        const CrowdModels::Body& body = w.bodies[p.body].of;
        const size_t bones = body.bones.size();
        static Mix mix;
        mix.columns = body.columns();
        const float third = m.gait != kNone ? m.g : 0.0f, second = p.second != kNone ? (1.0f - third) * m.w : 0.0f;
        const struct { uint16_t clip; double seconds; float weight; } parts[] = {{p.clip, m.a, 1.0f - third - second}, {p.second, m.b, second}, {m.gait, m.c, third}};
        float all = 0.0f;
        for (const auto& part : parts)
        {
            all += part.weight > 0.001f ? part.weight : 0.0f;
        }
        bool first = true;
        for (const auto& part : parts)
        {
            if (part.weight > 0.001f)
            {
                mix.add(w.clips[part.clip].of, part.seconds, part.weight / all, first);
                first = false;
            }
        }
        const float c = std::cos(m.yaw) * p.scale, s = std::sin(m.yaw) * p.scale;
        for (size_t b = 0; b < bones; ++b)
        {
            const float* const q = mix.turn[b];
            const float n = 2.0f / std::max(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], 1e-9f), x = q[0], y = q[1], z = q[2], o = q[3];
            const float r[3][3] = {{1.0f - n * (y * y + z * z), n * (x * y - z * o), n * (x * z + y * o)}, {n * (x * y + z * o), 1.0f - n * (x * x + z * z), n * (y * z - x * o)},
                {n * (x * z - y * o), n * (y * z + x * o), 1.0f - n * (x * x + y * y)}};
            const float* const v = body.pivots.data() + b * 3;
            float t[3];
            for (int k = 0; k < 3; ++k)
            {
                t[k] = mix.place[b][k] - (r[k][0] * v[0] + r[k][1] * v[1] + r[k][2] * v[2]);
            }
            float* const out = palette + b * 12;
            for (int k = 0; k < 3; ++k)
            {
                out[k] = c * r[0][k] - s * r[1][k];
                out[3 + k] = -(s * r[0][k] + c * r[1][k]);
                out[6 + k] = p.scale * r[2][k];
            }
            out[9] = c * t[0] - s * t[1];
            out[10] = -(s * t[0] + c * t[1]);
            out[11] = p.scale * t[2];
        }
        bool has = !(p.flags & PersonRecord::Small);
        for (size_t i = 0; i < CrowdModels::Body::kMarks; ++i)
        {
            const float* const t = mix.place[bones + i];
            marks[i][0] = c * t[0] - s * t[1];
            marks[i][1] = -(s * t[0] + c * t[1]);
            marks[i][2] = p.scale * t[2];
            has = has && body.marks[i] != CrowdModels::Body::kNoBone;
        }
        return has;
    }

    bool drawPiece(IDirect3DDevice7* real, void* draw) { return Skin::draw(real, *static_cast<const Skin::Draw*>(draw)); }

    bool drawPerson(DeviceProxy* proxy, const Seen& s)
    {
        World& w = *g.world;
        const Person& p = w.people[s.person];
        const Body& body = w.bodies[p.body];
        static float palette[Skin::kMaxBones * 12];
        float marks[CrowdModels::Body::kMarks][3];
        const bool walks = pose(p, s.now, palette, marks);
        Skin::Draw draw = {};
        draw.mesh = body.mesh;
        draw.palette = palette;
        draw.bones = static_cast<uint32_t>(body.of.bones.size());
        draw.paletteId = 0x20000000u | (++g.palettes & 0x1FFFFFFFu);
        draw.normals = draw.normalizeSkinned = true;
        for (size_t i = 0; i < body.pieces.size(); ++i)
        {
            proxy->SetTexture(0, w.pictures[p.picture + i].surface);
            draw.indices = body.pieces[i];
            draw.who = 0x43524F5744000000ull + (uint64_t{s.person} << 8) + i;       // no character's of the game has such a number
            if (!proxy->drawDirect(&drawPiece, &draw))
            {
                return false;
            }
        }
        if (walks)
        {
            Footprints::posed(marks);       // on the snow and in the puddles, and its breath in the cold
        }
        g.burns = body.torch >= 0;
        for (int k = 0; g.burns && k < 3; ++k)
        {
            const float* const m = palette + body.torch * 12;
            g.flame[k] = m[3 * k] * body.flame[0] + m[3 * k + 1] * body.flame[1] + m[3 * k + 2] * body.flame[2] + m[9 + k];
        }
        return true;
    }

    // The device as somebody of ours needs it, and as it was again when it goes.
    class States
    {
    public:
        explicit States(IDirect3DDevice7* device) : m_device(device)
        {
            for (State& s : m_states)
            {
                device->GetRenderState(s.what, &s.before);
                device->SetRenderState(s.what, s.value);
            }
            for (Stage& s : m_stages)
            {
                device->GetTextureStageState(s.stage, s.what, &s.before);
                device->SetTextureStageState(s.stage, s.what, s.value);
            }
            for (int i = 0; i < 3; ++i)
            {
                device->GetTransform(kTransforms[i], &m_transforms[i]);
            }
            device->GetMaterial(&m_material);
            device->GetTexture(0, &m_texture);
        }
        ~States()
        {
            m_device->SetTexture(0, m_texture);
            if (m_texture)
            {
                m_texture->Release();
            }
            m_device->SetMaterial(&m_material);
            for (int i = 0; i < 3; ++i)
            {
                m_device->SetTransform(kTransforms[i], &m_transforms[i]);
            }
            for (const Stage& s : m_stages)
            {
                m_device->SetTextureStageState(s.stage, s.what, s.before);
            }
            for (const State& s : m_states)
            {
                m_device->SetRenderState(s.what, s.before);
            }
        }
        States(const States&) = delete;
        States& operator=(const States&) = delete;

    private:
        struct State { D3DRENDERSTATETYPE what; DWORD value, before; };
        struct Stage { DWORD stage; D3DTEXTURESTAGESTATETYPE what; DWORD value, before; };
        static constexpr D3DTRANSFORMSTATETYPE kTransforms[3] = {D3DTRANSFORMSTATE_WORLD, D3DTRANSFORMSTATE_VIEW, D3DTRANSFORMSTATE_PROJECTION};
        IDirect3DDevice7* m_device;
        State m_states[15] = {{D3DRENDERSTATE_ZENABLE, TRUE, 0}, {D3DRENDERSTATE_ZWRITEENABLE, TRUE, 0}, {D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL, 0},
            {D3DRENDERSTATE_LIGHTING, TRUE, 0}, {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE, 0}, {D3DRENDERSTATE_ALPHATESTENABLE, TRUE, 0},
            {D3DRENDERSTATE_ALPHABLENDENABLE, FALSE, 0}, {D3DRENDERSTATE_AMBIENT, 0xFF808080, 0}, {D3DRENDERSTATE_COLORVERTEX, FALSE, 0},
            {D3DRENDERSTATE_FOGENABLE, FALSE, 0}, {D3DRENDERSTATE_SPECULARENABLE, FALSE, 0}, {D3DRENDERSTATE_STENCILENABLE, FALSE, 0},
            {D3DRENDERSTATE_FILLMODE, D3DFILL_SOLID, 0}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA, 0}, {D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA, 0}};
        Stage m_stages[14] = {{0, D3DTSS_COLOROP, D3DTOP_MODULATE, 0}, {0, D3DTSS_COLORARG1, D3DTA_TEXTURE, 0}, {0, D3DTSS_COLORARG2, D3DTA_DIFFUSE, 0},
            {0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1, 0}, {0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE, 0}, {0, D3DTSS_TEXCOORDINDEX, 0, 0},
            {0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE, 0}, {0, D3DTSS_MAGFILTER, D3DTFG_LINEAR, 0}, {0, D3DTSS_MINFILTER, D3DTFN_LINEAR, 0},
            {0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP, 0}, {0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP, 0}, {1, D3DTSS_COLOROP, D3DTOP_DISABLE, 0},
            {1, D3DTSS_ALPHAOP, D3DTOP_DISABLE, 0}, {0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0}};
        D3DMATRIX m_transforms[3] = {};
        D3DMATERIAL7 m_material = {};
        IDirectDrawSurface7* m_texture = nullptr;
    };

    // Everybody who comes before that entry of the list of what stands.
    void drawUpTo(uint32_t entry)
    {
        if (g.next >= g.seen.size() || g.seen[g.next].at > entry)
        {
            return;
        }
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!proxy)
        {
            g.next = g.seen.size();
            return;
        }
        const float w = static_cast<float>(Resolution::width()), h = static_cast<float>(Resolution::height()), zoom = g.sight.zoom;
        WorldStatics::flush(g.sight.view, proxy);      // what the game's own batcher holds comes first
        proxy->syncBatch();
        const States states(proxy);
        // The game's own camera on its models: it looks down on the world along one direction, a unit across is 1.92 of the world's pixels.
        constexpr float sine = kToward / kAcross, cosine = kUp / kAcross;
        const float unit = 2.0f * kAcross / zoom;
        D3DMATRIX view{1, 0, 0, 0, 0, -sine, -cosine, 0, 0, cosine, -sine, 0, 0, 0, 0, 1};
        proxy->SetTransform(D3DTRANSFORMSTATE_VIEW, &view);
        for (; g.next < g.seen.size() && g.seen[g.next].at <= entry; ++g.next)
        {
            const Seen& s = g.seen[g.next];
            const Person& p = g.world->people[s.person];
            const float x = static_cast<float>((s.now.x - g.sight.x) / zoom) - 0.5f * w, y = static_cast<float>((s.now.y - g.sight.y - 24.0) / zoom) - 0.5f * h;
            // Its depth: -600..2500 along a view from 1341.6 units away; the ground that far down the screen is nearer.
            const float down = y * zoom / kAcross;
            D3DMATRIX projection{unit / w, 0, 0, 0, 0, unit / h, 0, 0, 0, 0, 1.0f / 3100.0f, 0, 2.0f * x / w, -2.0f * y / h, (1941.64f - 2.0f * down) / 3100.0f, 1};
            proxy->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection);
            D3DMATRIX world{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, s.now.z, 1};
            proxy->SetTransform(D3DTRANSFORMSTATE_WORLD, &world);
            D3DMATERIAL7 material{};
            material.diffuse = material.ambient = {p.red, p.green, p.blue, s.now.shown};
            proxy->SetMaterial(&material);
            const bool fades = s.now.shown < 0.99f;
            DWORD least = 0, passes = 0;
            if (fades)
            {
                proxy->GetRenderState(D3DRENDERSTATE_ALPHAREF, &least);
                proxy->GetRenderState(D3DRENDERSTATE_ALPHAFUNC, &passes);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHAREF, 6);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATEREQUAL);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
                proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
            }
            const uint32_t id = 0x40000000u + s.person;
            WorldLight::somebody(id, s.now.moves, s.now.z);
            Footprints::begin(id, 0);
            if (!drawPerson(proxy, s) && !g.refused)
            {
                g.refused = true;
                LOG("Crowd: somebody could not be drawn");
            }
            if (fades)
            {
                proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHAREF, least);
                proxy->SetRenderState(D3DRENDERSTATE_ALPHAFUNC, passes);
            }
            if (g.burns)
            {
                const float size = WorldLight::sizeOf(id) / zoom;
                WorldLight::torch(id, x + 0.5f * w + kAcross * size * g.flame[0], y + 0.5f * h + kToward * size * g.flame[1] - kUp * s.now.z / zoom, kUp * size * g.flame[2]);
                g.burns = false;
            }
            if (Footprints::found())
            {
                // A point of the models' space (x to the right, y toward the viewer, z up) to the world's pixels.
                const float size = WorldLight::sizeOf(id);
                Footprints::Place place;
                place.left = s.now.x;
                place.top = s.now.y - 24.0 - s.now.z * kUp;     // its feet and its head are reckoned from the ground
                place.across = kAcross * size;
                place.down = kToward * size;
                place.up = kUp * size;
                place.ground = 0.0f;
                place.x = s.now.x;
                place.y = s.now.y;
                place.roofed = WorldLight::underRoof(s.now.x, s.now.y);
                Smoke::Mouth mouth;
                if (Footprints::mouth(place, mouth))
                {
                    Smoke::breathes(id, mouth);
                }
                Footprints::end(place, g.sight.cover * Snowfall::takes(s.now.x, s.now.y), Snowfall::painted(s.now.x, s.now.y));
            }
        }
        WorldLight::nobody();
    }

    // ---- a frame

    bool about(const Person& p)
    {
        const float h = g.sight.hour;
        const bool now = p.from == p.to || (p.from < p.to ? h >= p.from && h < p.to : h >= p.from || h < p.to);
        return now && !(p.flags & PersonRecord::DryOnly && std::max(g.sight.rain, g.sight.snow) > 0.12f);
    }

    // For the static objects a row of tiles brought into the list: which column each stands in.
    void lookAlong(const cWorldView* view, int sum)
    {
        const float w = static_cast<float>(Resolution::width());
        const WorldLight::Edges& e = WorldLight::edges();
        const int left = static_cast<int>(std::floor((g.sight.x - e.left * g.sight.zoom) / 48.0)) - 16;
        const int right = static_cast<int>(std::ceil((g.sight.x + (w + e.right) * g.sight.zoom) / 48.0)) + 16;
        for (int k = left + ((left + sum) & 1); k <= right; k += 2)
        {
            const Tile* const tile = view->tileAt((sum + k) / 2, (sum - k) / 2);
            uint32_t id = 0;
            if (tile)
            {
                std::memcpy(&id, reinterpret_cast<const uint8_t*>(tile) + 4, 4);
            }
            for (int most = 0; id && most < 256; ++most)
            {
                const uint8_t* const record = WorldStatics::record(view, id);
                if (!record)
                {
                    break;
                }
                g.across[id] = k;
                std::memcpy(&id, record + 0x1F, 4);
            }
        }
    }

    // Who comes before which entry: after what stands on its own tile and to the left of it, as the game puts its creatures.
    void order(const cWorldView* view)
    {
        std::sort(g.seen.begin(), g.seen.end(), [](const Seen& a, const Seen& b) {
            return a.sum != b.sum ? a.sum < b.sum : a.across != b.across ? a.across < b.across : a.depth < b.depth;
        });
        if (g.across.size() > 60000)
        {
            g.across.clear();
        }
        const List& list = lists(view)[kStands];
        const uint32_t all = list.end >= list.begin ? static_cast<uint32_t>((list.end - list.begin) / kEntryBytes) : 0;
        uint32_t last = 0;
        for (size_t i = 0; i < g.seen.size();)
        {
            const int sum = g.seen[i].sum;
            uint32_t first = 0, end = 0;
            WorldLight::entriesOf(kStands, sum, first, end);
            first = std::min(first, all);
            end = std::min(end, all);
            bool looked = false;
            uint32_t at = first;
            for (; i < g.seen.size() && g.seen[i].sum == sum; ++i)
            {
                Seen& s = g.seen[i];
                for (; at < end; ++at)
                {
                    const Entry e = entryAt(list, at);
                    if (e.kind == 0)
                    {
                        // A creature: where it stands is where it is drawn.
                        const double x = g.sight.x + (e.x - 0.5 * Resolution::width()) + 0.5 * Resolution::width() * g.sight.zoom;
                        if (x > s.now.x + 48.0 || (x > s.now.x - 48.0 && e.y > static_cast<float>((s.now.y - 24.0 - g.sight.y) - 0.5 * Resolution::height() * g.sight.zoom + 0.5 * Resolution::height())))
                        {
                            break;
                        }
                        continue;
                    }
                    auto known = g.across.find(e.id);
                    if (known == g.across.end() && !looked)
                    {
                        looked = true;
                        lookAlong(view, sum);
                        known = g.across.find(e.id);
                    }
                    if (known != g.across.end() && known->second > s.across)
                    {
                        break;
                    }
                }
                s.at = last = std::max(at, last);
            }
        }
    }

    void prepare()
    {
        g.ready = true;
        g.seen.clear();
        g.next = 0;
        g.entry = 0;
        if (!Crowd::on() || !WorldLight::sight(g.sight))
        {
            return;
        }
        if (!g.world)
        {
            if (!g.wanted)
            {
                g.wanted = true;
                if (!background(&readAll, "ancaria\\abitanti.dat", GameFiles::opened("PAK\\models.pak")))
                {
                    LOG("Crowd: no thread to read them, the towns stay as the game has them");
                    g.failed = true;
                }
            }
            g.world = g.made.load(std::memory_order_acquire);
            if (!g.world)
            {
                return;
            }
        }
        DeviceProxy* const proxy = DeviceProxy::instance();
        if (!proxy || !Skin::available(proxy->real()))
        {
            return;
        }
        World& w = *g.world;
        if (g.device != proxy->real())
        {
            // Another device: what was made for the last one is gone with it.
            g.device = proxy->real();
            for (Body& b : w.bodies)
            {
                b.mesh = nullptr;
                b.pieces.clear();
            }
            for (Picture& p : w.pictures)
            {
                p.surface = nullptr;
            }
            g.draws = nullptr;
            IDirect3D7* direct = nullptr;
            if (SUCCEEDED(g.device->GetDirect3D(&direct)) && direct)
            {
                direct->QueryInterface(IID_IDirectDraw7, reinterpret_cast<void**>(&g.draws));
                direct->Release();
            }
        }
        const auto* const view = static_cast<const cWorldView*>(g.sight.view);
        const float zoom = g.sight.zoom, width = static_cast<float>(Resolution::width()), height = static_cast<float>(Resolution::height());
        const WorldLight::Edges& e = WorldLight::edges();
        const double left = g.sight.x - e.left * zoom, top = g.sight.y - e.top * zoom + 24.0, right = g.sight.x + (width + e.right) * zoom,
            bottom = g.sight.y + (height + e.bottom) * zoom + 24.0;
        const double gone = g.sight.seconds - g.last;
        const float passed = gone > 0.0 && gone < 0.25 ? static_cast<float>(gone) : 0.0f;
        g.last = g.sight.seconds;
        if (gone < 0.0 || gone > 2.0 || g.hour < 0.0f || std::abs(std::remainder(g.sight.hour - g.hour, 24.0f)) > 0.25f)
        {
            g.jumped = g.sight.seconds;
        }
        g.hour = g.sight.hour;
        lookOut(g.sight.seconds);
        const Ways::Rect frame{left, top, right, bottom};
        if (g.away && g.ways.old(g.sight.seconds, 0.5))
        {
            g.ways.make(view, frame, g.dangers, g.sight.seconds);
        }
        g.away = 0;
        constexpr double kSettles = 0.3;        // that long everybody is chosen anew: the first frame knows nothing of the weather
        int may = g.atOnce ? 10000 : 2;
        for (Place& place : w.places)
        {
            // The rectangle of tiles is a rhombus on the screen: its corners.
            constexpr double kNear = 900.0;
            const double x0 = 48.0 * (place.left - place.bottom), x1 = 48.0 * (place.right - place.top), y0 = 24.0 * (place.left + place.top), y1 = 24.0 * (place.right + place.bottom);
            if (x1 < left - kNear || x0 > right + kNear || y1 < top - kNear || y0 > bottom + kNear)
            {
                for (uint32_t i = place.first; place.close && i < place.first + place.people; ++i)
                {
                    w.people[i].flight.reset();
                    w.people[i].late = 0.0;
                }
                place.close = place.known = false;
                continue;
            }
            if (!place.known)
            {
                look(view, w, place);
            }
            if (!place.known || !place.ours)
            {
                continue;
            }
            if (!place.close)
            {
                place.close = true;
                place.since = g.sight.seconds;
            }
            const bool comes = g.sight.seconds - std::max(place.since, g.jumped) < kSettles;
            for (uint32_t i = place.first; i < place.first + place.people; ++i)
            {
                Person& p = w.people[i];
                if (!p.good)
                {
                    continue;
                }
                if (comes)
                {
                    p.flight.reset();
                    p.late = 0.0;
                }
                Moment m = momentOf(w, p, g.sight.seconds - p.late);
                const auto sees = [&](float x, float y) { return frame.has(x, y, 70.0, 20.0, 150.0); };
                if ((p.flight || p.late != 0.0) && !sees(m.x, m.y) && (!p.flight || (p.flight->does != Flight::Starts && !sees(p.flight->x, p.flight->y))))
                {
                    // Nobody looks: it is where it would be.
                    if (const Moment would = momentOf(w, p, g.sight.seconds); !sees(would.x, would.y))
                    {
                        p.flight.reset();
                        p.late = 0.0;
                        m = would;
                    }
                }
                if (p.flight && p.flight->does != Flight::Starts)
                {
                    g.away += p.flight->indoors && p.flight->does == Flight::Hides ? 0 : 1;
                    if (!flee(w, p, i, m, passed) || !sees(m.x, m.y) || !dressed(w, p, may))
                    {
                        continue;
                    }
                    m.z = heightAt(view, m.x, m.y);
                    const float stands = m.y + p.front * (p.flight ? 1.0f - p.flight->weight : 1.0f), u = 0.5f * (m.x / 48.0f + stands / 24.0f), v = 0.5f * (stands / 24.0f - m.x / 48.0f);
                    const int column = static_cast<int>(std::floor(u)), row = static_cast<int>(std::floor(v));
                    g.seen.push_back({i, column + row, column - row, 0, stands, m});
                    continue;
                }
                const bool inside = sees(m.x, m.y);
                if (comes || !inside || m.shown < 0.02f)
                {
                    p.there = about(p);         // nobody comes out of the ground or is gone all at once; who is at home may stay there
                }
                if (!p.there || m.x < left - kNear || m.x > right + kNear || m.y < top - kNear || m.y > bottom + kNear)
                {
                    p.asideX = p.asideY = 0.0f;
                    continue;
                }
                const bool all = dressed(w, p, may);
                if (!inside || !all || m.shown < 0.02f)
                {
                    p.asideX = p.asideY = 0.0f;
                    p.flight.reset();
                    continue;
                }
                if (!(p.flags & PersonRecord::Stays))
                {
                    aside(w, p, m, passed);
                }
                if (!p.flight && !g.dangers.empty() && w.bodies[p.body].flees && m.shown > 0.9f && danger(m.x, m.y) < kSees + 130.0f * chance(i, 1))
                {
                    p.flight = std::make_unique<Flight>();
                    p.flight->wait = 0.05f + 0.6f * chance(i, 2);
                }
                if (p.flight)
                {
                    ++g.away;
                    flee(w, p, i, m, passed);
                }
                m.z = heightAt(view, m.x, m.y);
                const float stands = m.y + p.front, u = 0.5f * (m.x / 48.0f + stands / 24.0f), v = 0.5f * (stands / 24.0f - m.x / 48.0f);
                const int column = static_cast<int>(std::floor(u)), row = static_cast<int>(std::floor(v));
                g.seen.push_back({i, column + row, column - row, 0, stands, m});
            }
        }
        if (!g.seen.empty())
        {
            order(view);
            if (!g.logged)
            {
                g.logged = true;
                LOG("Crowd: the first {} in sight", g.seen.size());
            }
        }
    }
}

bool Crowd::on()
{
    return Config::render.crowd < 0 ? GameFiles::newAncaria() : Config::render.crowd != 0;
}

void Crowd::before(const void* view, const void* entry)
{
    if (!g.ready)
    {
        prepare();
    }
    if (g.next >= g.seen.size() || view != g.sight.view)
    {
        return;
    }
    const auto* const at = static_cast<const uint8_t*>(entry);
    const List* const l = lists(view);
    if (at >= l[kStands].begin && at < l[kStands].end)
    {
        const uint32_t i = static_cast<uint32_t>((at - l[kStands].begin) / kEntryBytes);
        g.entry = i + 1;
        drawUpTo(i);
    }
    else if (at >= l[kRoofs].begin && at < l[kRoofs].end)
    {
        drawUpTo(std::numeric_limits<uint32_t>::max());
    }
}

void Crowd::before(uint32_t id, double x, double y)
{
    if (!g.ready)
    {
        prepare();
    }
    g.creatures.push_back({id, static_cast<float>(x), static_cast<float>(y)});
    if (g.next >= g.seen.size())
    {
        return;
    }
    const List& l = lists(g.sight.view)[kStands];
    const uint32_t all = l.end >= l.begin ? static_cast<uint32_t>((l.end - l.begin) / kEntryBytes) : 0;
    for (uint32_t i = g.entry; i < all; ++i)
    {
        const Entry e = entryAt(l, i);
        if (e.kind == 0 && e.id == id)
        {
            g.entry = i + 1;
            drawUpTo(i);
            return;
        }
    }
}

void Crowd::rest()
{
    if (g.ready)
    {
        drawUpTo(std::numeric_limits<uint32_t>::max());
    }
    g.ready = false;
    std::swap(g.before, g.creatures);
    g.creatures.clear();
}

void Crowd::from(const char* people, const char* models)
{
    g.atOnce = g.wanted = true;
    readAll(people, models);
}
