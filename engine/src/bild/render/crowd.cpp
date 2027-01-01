#include "pch.h"
#include "background.h"
#include "controller/aim_assist.h"
#include "render/crowd.h"
#include "ui/voices.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/figures.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/texture_stream.h"
#include "display/resolution.h"
#include "game/caravan.h"
#include "game/invasions.h"
#include "game/files.h"
#include "game/language.h"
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
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
#include "render/crowd_names.inc"

    namespace Skin = DDraw9::Skin;
    using namespace Sacred;

    constexpr float kAcross = 1.92f, kToward = 0.86f, kUp = 1.72f;     // a unit of the models in the world's pixels: across, toward the viewer, up
    constexpr float kTau = 6.2831853f;
    constexpr uint16_t kNone = 0xFFFF;

    // abitanti.dat, as motore\folla writes it: the head, then all things (each with its corners), all bodies, clips (each with its bones and
    // poses), pictures, places, checks, people, points, turns and stops. Then, if there is more, the wagons (motore\carovana, porta.py): "CAR1", how
    // many, and of each its head, corners, triangles and lamps. Then their merchant (porta_viandante.py): "VIA1", his head, corners, triangles, where
    // his bones rest, and their poses, frame by frame. Then the lamps somebody lights in the evening (mestieri.py): "LAM1", how many, and each. Then what
    // everybody does and how it is where they are (voci.py): "VOC1", how many, and two bytes for each. Then what Alt shows over their heads (also voci.py): "ATT1", how many, three bytes for each.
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
        // Goes in when it rains; steps aside for nobody; leaves no prints; its round is a day of the game's, from midnight on; what it does where it
        // stops, it does once.
        enum Flag : uint8_t { DryOnly = 1, Stays = 2, Small = 4, Daily = 8, Once = 16 };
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
        // Along the way; less than 0 (Daily): until that hour; less than -100: it looks ahead, less than -2000: there is a door, and it is behind it so long.
        float at, seconds, yaw;
    };
    struct LampRecord
    {
        float x, y;                         // where it stands: the world's pixels
        uint32_t on, off;                   // of the stops: where it is lit, and put out in the morning
    };
    // The merchant's (caravan.h): the shape that is seen of it from where the game looks, its picture taken from there.
    struct WagonRecord
    {
        char picture[32];
        uint32_t corners, order, lamps;
        float unit;                         // of the corners' places
        float left, above, right, below;    // so far it goes from where it stands: the world's pixels
        float front;                        // as PersonRecord's
    };
    struct WagonCorner
    {
        int16_t place[3];                   // the models' space: to the right, toward the viewer, up
        int8_t normal[3];
        uint8_t none;
        uint16_t uv[2];
    };
    struct WagonLamp
    {
        float place[3], radius, color[3];
    };
    // He: a body of ours with bones of its own, its picture taken from where the game looks, too.
    struct StrangerRecord
    {
        char picture[32];
        uint32_t corners, order, bones, frames;
        float seconds, unit, moves;         // of his movement; of the corners' places, and of his bones'
        uint32_t head, lantern;             // of the bones
        float flame[3], radius, color[3];   // in the lantern, as he rests
        float faces;                        // where he looks: radians, 0 to the right, up the screen a quarter turn
    };
    struct StrangerCorner
    {
        int16_t place[3];                   // as the game's models: to the right, away from the viewer, up
        int8_t normal[3];
        uint8_t none;
        uint16_t uv[2];
        uint8_t bones[4], weights[4];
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
        float longer = 0.0f;                // an animal: so many pixels it reaches farther to the front and to the back than people are wide
        int torch = -1;                     // of its palette: the bone a burning torch hangs on; and where that burns, as the body rests
        float flame[3] = {};
    };
    struct Clip
    {
        CrowdModels::Clip of;
        bool good = false;
        bool known = false;
        float head[3] = {};                 // ... where that is, taken over all of its time (headIn)
    };
    struct Picture
    {
        std::string name;
        IDirectDrawSurface7* surface = nullptr;
        bool missing = false;
    };
    struct Wagon : WagonRecord
    {
        std::vector<Skin::Vertex> vertices;
        std::vector<uint16_t> triangles;
        std::vector<WagonLamp> lights;
        Picture paint;
        Skin::Mesh* mesh = nullptr;
        Skin::Indices* indices = nullptr;
        bool made = false;
    };
    constexpr uint32_t kWagons = 0xFFFF0000u;      // Seen::person from there on: one of the wagons
    constexpr uint32_t kNobody = 0xFFFFFFFFu;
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
    // A monster is near, or it rains: how somebody gets out of its way, and back when it is over.
    struct Flight
    {
        enum Does : uint8_t { Starts, Runs, Hides, Comes, Settles } does = Starts;
        enum Why : uint8_t { Fear, Rain, Home } why = Fear;     // a monster; it gets wet; its hours are over, and it doesn't come back
        bool indoors = false;               // where it hides is behind a door
        Gait gait = Run;
        float x = 0.0f, y = 0.0f, yaw = 0.0f;       // as Moment's
        float pace = 0.0f, weight = 0.0f;   // pixels a second; how much of its pose is its gait's
        float wait = 0.0f, shown = 1.0f;    // seconds until it runs, or comes back; in a doorway
        float sillX = 0.0f, sillY = 0.0f;   // of the door it goes to, or comes from
        float sill = -1.0f;                 // so far it is to there; less than 0: it isn't near one
        float slide = 0.0f;                 // pixels a second to the left of its way: it passes somebody
        bool aims = false;                  // it stays outside, and goes to where it will stand
        Point spot{};                       // ... there
        double went = 0.0;                  // seconds of its gait's clip
        std::vector<Point> trail;           // where it came through, the first is where it was
    };
    // What somebody does in a doorway, for whoever goes through it as well.
    struct Threshold
    {
        enum Does : uint8_t { None, Enters, Leaves, Waits } does = None;    // Waits: it is behind it, and comes out after a while
        float left = 0.0f;                  // the pixels it still has to go to it, or has come from it; Waits: the seconds until it comes
        Point at{};
    };
    struct Person : PersonRecord
    {
        uint32_t firstLeg = 0, legs = 0, place = 0;
        float lasts = 0.0f, covers = 0.0f;  // a round of its walk: seconds, and the pixels its clip goes
        bool good = false, there = false;
        uint8_t trade = 255, where = 0;     // for what it says (ui/voices.h)
        enum How : uint8_t { Always = 1, Converses = 2 };   // it does so on its way, too; its second movement is talk: in its turns it does, and else it listens
        uint8_t name = 255, does = 0, how = 0;              // what Alt shows over its head (Crowd::named): of kNames; the sign of what it does, 0: none
        float asideX = 0.0f, asideY = 0.0f;                 // it makes way: pixels of the ground's plane, y away from the viewer
        float slideX = 0.0f, slideY = 0.0f;                 // ... so fast
        float restX = 0.0f, restY = 0.0f;                   // ... so far from its place it stands, or will
        bool rests = false, placed = false;                 // it stands; it has looked for that place
        float side = 0.0f;                                  // 1: it passes them on the left of its way, -1: on the right
        uint32_t braves = 0;                                // the rain in which it had nowhere to go: it goes on with what it does
        double steps = 0.0;                 // of its walk's clip, more than its way alone would take
        // Where it will be if nobody is in its way: every kTrack seconds of its own time, from `foreseen` times that on.
        int64_t foreseen = -1'000'000'000;
        Point track[8];
        float holds = 0.0f, held = 0.0f;    // 1: it stands to let somebody pass; since then, or less than 0: it has done so long enough
        bool minds = false;                 // it would, for its own part
        uint32_t yields = kNobody, mate = kNobody;          // whom it lets pass; who goes with it, side by side
        double late = 0.0;                  // a walk: the seconds it was away from its way; it goes on where it left it
        std::unique_ptr<Flight> flight;
    };

    // A lamp somebody lights in the evening and puts out in the morning: the seconds of the day, and how long it burns.
    struct StreetLamp
    {
        float x, y, on, burns;
        uint32_t place;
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
        std::vector<float> reached;         // at every stop: when in its round
        std::vector<StreetLamp> lamps;
        std::vector<Wagon> wagons;
        StrangerRecord him = {};
        uint32_t stranger = kNobody;        // the merchant with the wagon: which of the people, none of a place's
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
        float looks = 0.0f, minds = 0.0f;   // the merchant: how far his hood is turned to the hero, radians, and how much he cares, 0..1
        float glow = 0.0f;                  // ... under the cursor
        bool home = false;                  // in the house the hero is in (Home)
        float way = 0.0f;                   // where it goes, as yaw
        float soon = -1.0f;                 // the seconds until it stands; less than 0: it goes on
        float goes = 1e9f;                  // the seconds until it goes on from where it stands
        Point goal{};                       // ... where it stands, or will
        float goalX = 1.0f, goalY = 0.0f;   // ... and the way it goes there
        Threshold door;
    };
    constexpr float kShoulders = 34.0f;     // two of ours are no nearer to each other than that, from the middle of one to that of the other

    // The ground one of them needs, pixels to either side of its middle: as much as people everywhere, but along (x, y), the way an animal looks, that much more.
    struct Reach
    {
        float x = 0.0f, y = 0.0f;

        // Seen across (toX, toY), a direction.
        float along(float toX, float toY) const { return 0.5f * kShoulders + std::abs(x * toX + y * toY); }
        float most() const { return 0.5f * kShoulders + std::hypot(x, y); }
    };
    // One of ours as the others see it, a frame later.
    struct Passer
    {
        uint32_t who;
        float x, y;
        float goesX, goesY;                 // pixels a second, in the ground's plane
        bool still, fixed;                  // it stands where it wants to be; and never makes way
        bool runs;                          // ... away or back, and not by its own way
        float soon;                         // the seconds until it stands (0: it does); less than 0: it goes on
        Point spot;                         // ... and where
        float shown;
        Threshold door;
        uint32_t yields;
        Reach reach, rests;                 // ... as it goes, and as it will stand there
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

    // The house the hero is in: it is open, so who goes into it isn't lost in its doorway. It walks on, a few steps, and stands there until it leaves.
    class Home
    {
    public:
        struct Way
        {
            Point door{};
            std::vector<Point> points;                      // from the door on; none: it isn't a door of this house, or there is no room
            std::vector<float> along;                       // the way up to each, as World::along
        };
        // Where the hero is, and on which floor.
        void look(const cWorldView* view, float x, float y, int floor, float passed);
        void shut() { *this = Home(); }
        const Way* way(uint32_t person, const Point& door);
        float open() const { return m_open; }

    private:
        static constexpr size_t kMost = 2500;               // of a house's tiles: a cave has more
        static uint32_t key(int column, int row) { return static_cast<uint32_t>(column) << 16 | static_cast<uint16_t>(row); }

        std::unordered_set<uint32_t> m_tiles;               // its ground floor, as far as one can walk
        std::unordered_map<uint32_t, Way> m_ways;           // of the people
        uint32_t m_hero = 0;                                // his tile
        int m_floor = 0;
        float m_open = 0.0f;                                // 0..1, for a moment after he came in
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
        double day = 0.0;                       // the seconds of the game's day, as even as those that pass here
        bool wet = false;                       // it rains or snows, enough to go in
        uint32_t rains = 0;                     // how many times it has begun to
        std::vector<Seen> seen;
        size_t next = 0;                        // the first of them not drawn yet
        uint32_t entry = 0;                     // of the list of what stands: the next one
        std::vector<Creature> creatures, before;    // that the game drew: this frame's, the last one's
        std::vector<Passer> passing, passers;       // ours in and around the view: this frame's, the last one's
        const WorldLight::Sight* rehearsal = nullptr;       // Crowd::rehearse
        bool everywhere = false;                            // ... not only what the camera sees
        std::vector<uint32_t> monsters;         // who of them is one, asked now and then
        double asked = -1000.0;
        std::vector<Point> dangers;             // where they stand
        bool raid = false;                      // orcs are in the town (invasions.h): nobody stays out, wherever they are
        size_t away = 0;                        // how many run from them, or come back
        Ways ways;
        Home home;
        std::unordered_map<uint32_t, int> across;   // of a static object, its tile's column less its row
        uint32_t palettes = 0;
        bool logged = false, refused = false;
        bool burns = false;                     // who was drawn last carries a burning torch: there, of the models' space
        float flame[3] = {};
        float looks = 0.0f, minds = 0.0f;       // the merchant's (Moment)
        uint32_t instead = 0;                   // the creature he is drawn for, in this frame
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
    float chance(uint32_t person, uint32_t which);      // 0 to 1, always the same for the same person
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
    constexpr float kHour = 150.0f, kDay = 24.0f * kHour;   // of the game's, in seconds: its clock goes 24 times as fast as ours

    // The way a walker looks at a place of its way when it goes on (`ahead` 1) or back (-1); only what lies between `low` and `high` counts, so
    // where the way turns back at a stop it still knows where it came from. A way that is walked round and round has no ends.
    float headingAt(const World& w, const Person& p, float s, float ahead, float low, float high);
    Point pointAt(const World& w, const Person& p, float s);

    // Where its way turns back on itself and nothing is written down for it: it stands there for a moment and turns on its feet, as it does at a stop.
    void turnBacks(const World& w, const Person& p, std::vector<StopRecord>& stops)
    {
        constexpr float kReach = 14.0f, kSharp = 1.8f;
        const float* const along = w.along.data() + p.first;
        const float length = along[p.count - 1];
        const auto sharp = [&](float s) {
            const Point a = pointAt(w, p, s - kReach), b = pointAt(w, p, s), c = pointAt(w, p, s + kReach);
            return std::abs(std::remainder(std::atan2(-2.0f * (c.y - b.y), c.x - b.x) - std::atan2(-2.0f * (b.y - a.y), b.x - a.x), kTau));
        };
        for (uint32_t i = 1; i + 1 < p.count; ++i)
        {
            const float at = along[i], turns = at < kReach || at > length - kReach ? 0.0f : sharp(at);
            if (turns < kSharp || std::any_of(stops.begin(), stops.end(), [&](const StopRecord& s) { return std::abs(s.at - at) < 1.5f * kReach; }))
            {
                continue;
            }
            // Of the points of one such turn the sharpest.
            float best = at, most = turns;
            for (uint32_t k = i + 1; k + 1 < p.count && along[k] < at + 1.5f * kReach && along[k] <= length - kReach; ++k)
            {
                if (const float more = sharp(along[k]); more > most)
                {
                    most = more;
                    best = along[k];
                }
            }
            if (std::none_of(stops.begin(), stops.end(), [&](const StopRecord& s) { return std::abs(s.at - best) < 1.5f * kReach; }))
            {
                StopRecord turn{};
                turn.at = best;
                turn.seconds = 0.0f;
                turn.yaw = -1000.0f;
                stops.insert(std::upper_bound(stops.begin(), stops.end(), best, [](float at_, const StopRecord& s) { return at_ < s.at; }), turn);
            }
        }
    }

    // A walk's legs: there with its stops, a rest, and back; or round and round.
    void plan(World& w, Person& p)
    {
        const float length = w.along[p.first + p.count - 1];
        const std::span<const StopRecord> told(w.stops.data() + p.firstStop, p.stops);
        std::vector<StopRecord> stops(told.begin(), told.end());
        if (!stops.empty())
        {
            turnBacks(w, p, stops);
        }
        const bool rounds = p.kind == PersonRecord::Rounds, on = rounds && stops.empty(), daily = rounds && (p.flags & PersonRecord::Daily) != 0;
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
            if (seconds < 0.0f)
            {
                const float left = std::fmod(-seconds * kHour + p.start - t + 2.0f * kDay, kDay);
                seconds = left > kDay - 3.0f * kHour ? 0.0f : left;     // the hour is over already
            }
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
        size_t known = 0;                   // of the stops that are written down
        for (size_t i = 0; i < stops.size(); ++i)
        {
            const StopRecord& s = stops[i];
            walk(at, s.at);
            at = s.at;
            if (known < told.size() && told[known].at == s.at)
            {
                w.reached[p.firstStop + known++] = t;
            }
            const bool further = rounds || at < length - 1.0f;
            stay(at, s.seconds, s.yaw, further ? headingAt(w, p, at, 1.0f, at, i + 1 < stops.size() ? stops[i + 1].at : length) : headingAt(w, p, at, -1.0f, 0.0f, length));
        }
        walk(at, length);
        if (daily && !on)
        {
            stay(length, std::max(kDay - t, 0.0f), stops.front().yaw, headingAt(w, p, 0.0f, 1.0f, 0.0f, stops.size() > 1 ? stops[1].at : length));
            t = std::abs(t - kDay) < 0.5f ? kDay : 0.0f;        // 0: its day is too full
        }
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

    // An animal is longer than people are wide. (As its body rests it may look along either axis; people rest with their arms spread, or hold a halberd: not they.)
    void measure(const std::string& model, Body& body)
    {
        constexpr std::string_view kBeasts[] = {"SHEEP", "CHICKEN"};
        float half = 0.0f;
        for (const DDraw9::Skin::Vertex& v : body.of.vertices)
        {
            half = std::max({half, std::abs(v.position[0]), std::abs(v.position[1])});
        }
        body.longer = std::find(std::begin(kBeasts), std::end(kBeasts), model) != std::end(kBeasts) ? std::max(kAcross * half - 0.5f * kShoulders, 0.0f) : 0.0f;
    }

    Reach reachOf(const Body& body, float scale, float toX, float toY)
    {
        const float more = body.longer > 0.0f ? std::max(scale * (body.longer + 0.5f * kShoulders) - 0.5f * kShoulders, 0.0f) : 0.0f;
        return {more * toX, more * toY};
    }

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

    bool readWagons(World& w, Reader& r)
    {
        struct { char magic[4]; uint32_t count; } h;
        if (!r.read(&h, 1) || std::memcmp(h.magic, "CAR1", 4) != 0 || h.count > 16)
        {
            return false;
        }
        for (uint32_t i = 0; i < h.count; ++i)
        {
            Wagon& a = w.wagons.emplace_back();
            std::vector<WagonCorner> corners;
            if (!r.read(static_cast<WagonRecord*>(&a), 1) || a.corners > 65535 || a.order > 300000 || a.lamps > 8 || !r.read(corners, a.corners) ||
                !r.read(a.triangles, a.order + (a.order & 1)) || !r.read(a.lights, a.lamps))
            {
                return false;
            }
            a.triangles.resize(a.order);
            a.vertices.reserve(a.corners);
            for (const WagonCorner& c : corners)
            {
                Skin::Vertex& v = a.vertices.emplace_back();
                v = {};
                for (int k = 0; k < 3; ++k)
                {
                    v.position[k] = c.place[k] * a.unit;
                    v.normal[k] = c.normal[k] / 127.0f;
                }
                v.uv[0] = c.uv[0] / 65535.0f;
                v.uv[1] = c.uv[1] / 65535.0f;
                v.weights[0] = 1.0f;
            }
            if (std::any_of(a.triangles.begin(), a.triangles.end(), [&a](uint16_t k) { return k >= a.corners; }))
            {
                return false;
            }
            a.paint.name = text(a.picture);
        }
        return true;
    }

    bool readStranger(World& w, Reader& r, Body& body, Clip& clip)
    {
        char magic[4];
        StrangerRecord& h = w.him;
        std::vector<StrangerCorner> corners;
        std::vector<CrowdModels::Pose> poses;
        if (!r.read(&magic, 1) || std::memcmp(magic, "VIA1", 4) != 0 || !r.read(&h, 1) || !h.corners || h.corners > 65535 || !h.order || h.order > 300000 || h.order % 3 ||
            !h.bones || h.bones > 32 || !h.frames || h.frames > 4096 || !(h.seconds > 0.1f) || h.head >= h.bones || h.lantern >= h.bones || !r.read(corners, h.corners) ||
            !r.read(body.of.order, h.order + (h.order & 1)) || !r.read(body.of.pivots, h.bones * 3) || !r.read(poses, size_t{h.bones} * h.frames))
        {
            return false;
        }
        body.of.order.resize(h.order);
        body.of.pieces.push_back({0, h.order, text(h.picture)});
        for (uint32_t i = 0; i < h.bones; ++i)
        {
            body.of.bones.push_back(static_cast<uint8_t>(i));
        }
        body.of.vertices.reserve(h.corners);
        for (const StrangerCorner& c : corners)
        {
            Skin::Vertex& v = body.of.vertices.emplace_back();
            v = {};
            for (int k = 0; k < 3; ++k)
            {
                v.position[k] = c.place[k] * h.unit;
                v.normal[k] = c.normal[k] / 127.0f;
            }
            v.uv[0] = c.uv[0] / 65535.0f;
            v.uv[1] = c.uv[1] / 65535.0f;
            for (int k = 0; k < 4; ++k)
            {
                if (c.bones[k] >= h.bones)
                {
                    return false;
                }
                v.bones[k] = c.bones[k];
                v.weights[k] = c.weights[k] / 255.0f;
            }
        }
        if (std::any_of(body.of.order.begin(), body.of.order.end(), [&h](uint16_t k) { return k >= h.corners; }))
        {
            return false;
        }
        clip.of.seconds = h.seconds;
        clip.of.unit = h.moves;
        clip.of.frames = h.frames;
        const size_t columns = body.of.columns();
        clip.of.poses.resize(h.frames * columns, {{0, 0, 0, 32767}, {0, 0, 0}});        // the marks: none
        for (uint32_t f = 0; f < h.frames; ++f)
        {
            std::copy_n(poses.data() + size_t{f} * h.bones, h.bones, clip.of.poses.data() + f * columns);
        }
        body.good = clip.good = true;
        return true;
    }

    // He is one of the people, but of no place: where he stands says caravan.h.
    bool readLamps(World& w, Reader& r, std::vector<LampRecord>& lamps)
    {
        struct { char magic[4]; uint32_t count; } h;
        return r.read(&h, 1) && std::memcmp(h.magic, "LAM1", 4) == 0 && h.count <= 4096 && r.read(lamps, h.count) &&
            std::all_of(lamps.begin(), lamps.end(), [&w](const LampRecord& l) { return l.on < w.stops.size() && l.off < w.stops.size(); });
    }

    bool readTrades(World& w, Reader& r)
    {
        struct { char magic[4]; uint32_t count; } h;
        std::vector<uint8_t> all;
        if (!r.read(&h, 1) || std::memcmp(h.magic, "VOC1", 4) != 0 || h.count > w.people.size() || !r.read(all, size_t{h.count} * 2))
        {
            return false;
        }
        for (uint32_t i = 0; i < h.count; ++i)
        {
            w.people[i].trade = all[2 * i];
            w.people[i].where = all[2 * i + 1];
        }
        return true;
    }

    // Whoever has no names yet, in files of before, goes without.
    bool readNames(World& w, Reader& r)
    {
        struct { char magic[4]; uint32_t count; } h;
        std::vector<uint8_t> all;
        if (!r.read(&h, 1) || std::memcmp(h.magic, "ATT1", 4) != 0 || h.count > w.people.size() || !r.read(all, size_t{h.count} * 3))
        {
            return false;
        }
        for (uint32_t i = 0; i < h.count; ++i)
        {
            w.people[i].name = all[3 * i];
            w.people[i].does = all[3 * i + 1];
            w.people[i].how = all[3 * i + 2];
        }
        return true;
    }

    // When whoever lights them comes by. Who has no time for it, or is not there at all, leaves them as they always were: burning by themselves.
    void hang(World& w, const std::vector<LampRecord>& lamps)
    {
        std::vector<uint32_t> whose(w.stops.size(), kNobody);
        for (uint32_t i = 0; i < w.people.size(); ++i)
        {
            const Person& p = w.people[i];
            for (uint32_t k = 0; p.good && p.flags & PersonRecord::Daily && k < p.stops; ++k)
            {
                whose[p.firstStop + k] = i;
            }
        }
        for (const LampRecord& l : lamps)
        {
            if (whose[l.on] == kNobody || whose[l.off] != whose[l.on])
            {
                continue;
            }
            const Person& p = w.people[whose[l.on]];
            constexpr float kReaches = 1.9f;        // seconds from when it stops there
            const auto at = [&](uint32_t stop) { return std::fmod(w.reached[stop] + kReaches - p.start + 2.0f * kDay, kDay); };
            const float on = at(l.on);
            w.lamps.push_back({l.x, l.y, on, std::fmod(at(l.off) - on + kDay, kDay), p.place});
        }
    }

    void seat(World& w, Body&& body, Clip&& clip)
    {
        if (w.bodies.size() >= kNone || w.clips.size() >= kNone || w.pictures.size() >= kNone)
        {
            return;
        }
        Person& p = w.people.emplace_back();
        static_cast<PersonRecord&>(p) = {};
        p.body = static_cast<uint16_t>(w.bodies.size());
        p.picture = static_cast<uint16_t>(w.pictures.size());
        p.clip = static_cast<uint16_t>(w.clips.size());
        p.second = kNone;
        p.flags = PersonRecord::Stays | PersonRecord::Small;
        p.scale = p.red = p.green = p.blue = 1.0f;
        p.good = true;
        w.stranger = static_cast<uint32_t>(w.people.size() - 1);
        w.pictures.push_back({body.of.pieces[0].picture});
        w.bodies.push_back(std::move(body));
        w.clips.push_back(std::move(clip));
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
            measure(models[i], w.bodies[i]);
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
        Body his;
        Clip moves;
        std::vector<LampRecord> lamps;
        if ((!r.over() && !readWagons(w, r)) || (!r.over() && !readStranger(w, r, his, moves)) || (!r.over() && !readLamps(w, r, lamps)) || (!r.over() && !readTrades(w, r)) ||
            (!r.over() && !readNames(w, r)) || !r.over())
        {
            return false;
        }
        w.reached.assign(w.stops.size(), 0.0f);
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
        // Who goes side by side with somebody: the same way at the same time.
        for (const Place& place : w.places)
        {
            for (uint32_t i = place.first; i < place.first + place.people; ++i)
            {
                Person& a = w.people[i];
                for (uint32_t k = i + 1; a.beside && a.good && a.mate == kNobody && k < place.first + place.people; ++k)
                {
                    Person& b = w.people[k];
                    if (b.good && b.mate == kNobody && b.beside == -a.beside && b.kind == a.kind && b.count == a.count && b.count && std::abs(b.start - a.start) < 0.001f && std::abs(b.pace - a.pace) < 0.001f &&
                        std::equal(w.points.begin() + a.first, w.points.begin() + a.first + a.count, w.points.begin() + b.first, [](const Point& x, const Point& y) { return x.x == y.x && x.y == y.y; }))
                    {
                        a.mate = k;
                        b.mate = i;
                    }
                }
            }
        }
        hang(w, lamps);
        teach(w, models, pack);
        if (his.good)
        {
            seat(w, std::move(his), std::move(moves));
        }
        return true;
    }

    void readAll(std::string people, std::string models)
    {
        Voices::read();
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
        const float length = w.along[p.first + p.count - 1];
        float reach = 14.0f;
        Point a, b;
        if (p.kind == PersonRecord::Rounds && !p.stops)
        {
            reach = std::max(reach, std::min(0.28f * p.pace, 0.2f * length));       // who runs leans into a bend early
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

    // Behind a door of the house the hero is in, `u` seconds after it came through and `left` before it is there again: in, a while there, and back. Returns its way,
    // for the side of it that it keeps to.
    float indoors(Moment& m, const Person& p, uint32_t person, const Home::Way& in, const Leg& l, float u, float left, double before)
    {
        const auto at = [&in](float s) {
            const size_t i = std::clamp<size_t>(static_cast<size_t>(std::upper_bound(in.along.begin(), in.along.end(), s) - in.along.begin()), 1, in.points.size() - 1);
            const float part = std::clamp((s - in.along[i - 1]) / std::max(in.along[i] - in.along[i - 1], 1e-3f), 0.0f, 1.0f);
            const Point a = in.points[i - 1], b = in.points[i];
            return Point{a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part};
        };
        const auto heading = [&](float s) {
            const Point a = at(std::max(s - 14.0f, 0.0f)), b = at(std::min(s + 14.0f, in.along.back()));
            return std::atan2(-(b.y - a.y) * 2.0f, b.x - a.x);
        };
        const float far_ = std::min(in.along.back(), p.pace * std::max(0.5f * (u + left) - kRamp - 1.0f, 0.0f)), takes = far_ / p.pace + kRamp;
        const auto walked = [&](float t) {
            return t <= 0.0f ? 0.0f : t >= takes ? far_ : t < kRamp ? p.pace * t * t / (2.0f * kRamp) : takes - t < kRamp ? far_ - p.pace * (takes - t) * (takes - t) / (2.0f * kRamp)
                : p.pace * (t - 0.5f * kRamp);
        };
        const float back = takes - left, there = walked(u), gone = walked(back), s = there - gone;
        const Point where = at(s);
        m.x = where.x;
        m.y = where.y;
        // There it looks round to the door, or a little beside it.
        const float inward = heading(s), faces = heading(far_) + 0.5f * kTau + 1.6f * (chance(person, 21) - 0.5f);
        const float turns = back > 0.0f ? smooth(back / kTurns) : smooth((u - takes - 0.3f) / 1.1f), t = back > 0.0f ? back : u;
        const float walks = smooth(std::min(t, takes - t) / kRamp);
        const float yaw = back > 0.0f ? turned(faces, inward + 0.5f * kTau, turns) : turned(inward, faces, turns), way = back > 0.0f ? inward + 0.5f * kTau : inward;
        const float came = smooth(u / 0.4f), goes = smooth((0.4f - left) / 0.4f);
        m.yaw = turned(turned(l.before, yaw, came), l.after, goes);
        m.moves = walks;
        m.w = 1.0f - std::max(walks, 2.4f * turns * (1.0f - turns));
        m.a = (before + there + gone + (back > 0.0f ? 1.0f + turns : turns) * kTurns * 0.9 * p.stride) / p.stride;
        m.home = true;
        return turned(turned(l.before, way, came), l.after, goes);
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
            m.way = m.yaw;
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
        if (p.flags & PersonRecord::Daily)
        {
            // What it does where it stops begins there, and is not cut short as it goes on.
            const auto done = [&](double u) { return p.flags & PersonRecord::Once ? std::min<double>(u, w.clips[p.second].of.seconds) : u; };
            const float before = i ? l.begins - legs[i - 1].begins - kTurns : 0.0f, here = now - l.begins;
            m.b = l.from == l.to ? done(std::max(here - kTurns, 0.0f)) : i && legs[i - 1].from == legs[i - 1].to && here < 2.0f * kRamp ? done(std::max(before, 0.0f) + here) : 0.0;
        }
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
            const uint32_t person = static_cast<uint32_t>(&p - w.people.data());
            if (l.door & Leg::Inside)
            {
                m.door = {Threshold::Waits, left, at};
            }
            if (const Home::Way* const home = l.door & Leg::Inside ? g.home.way(person, at) : nullptr)
            {
                m.shown = g.home.open();
                way = indoors(m, p, person, *home, l, u, left, before);
            }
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
            // It is lost in the dark of a doorway, or comes out of it. Not where the house is open.
            constexpr float kSill = 8.0f, kDark = 34.0f;
            const auto lit = [&](float door, float from) {
                const float dark = smooth((from - kSill) / kDark);
                return dark < 1.0f && g.home.way(static_cast<uint32_t>(&p - w.people.data()), pointAt(w, p, door)) ? std::max(dark, g.home.open()) : dark;
            };
            m.shown = (l.door & Leg::Enters ? lit(l.to, far_ - gone) : 1.0f) * (l.door & Leg::Leaves ? lit(l.from, gone) : 1.0f);
            if (!on && !(l.door & Leg::Enters) && i + 1 < p.legs)
            {
                m.soon = left;
                m.goal = pointAt(w, p, l.to);
                m.goalX = std::cos(legs[i + 1].before);
                m.goalY = std::sin(legs[i + 1].before);
                m.goal.x += (p.beside ? static_cast<float>(p.beside) : 9.0f) * std::sin(legs[i + 1].before);
                m.goal.y += 0.5f * (p.beside ? static_cast<float>(p.beside) : 9.0f) * std::cos(legs[i + 1].before);
            }
            m.w = 1.0f - m.moves;
            m.a = (before + gone) / p.stride;
            if (l.door & Leg::Enters && (!(l.door & Leg::Leaves) || far_ - gone < gone))
            {
                m.door = {Threshold::Enters, std::max(far_ - gone, 0.0f), pointAt(w, p, l.to)};
            }
            else if (l.door & Leg::Leaves)
            {
                m.door = {Threshold::Leaves, std::max(gone, 0.0f), pointAt(w, p, l.from)};
            }
        }
        // On the right side of the road, or beside the other.
        const float right = p.beside ? static_cast<float>(p.beside) : 9.0f;
        m.x += right * std::sin(way);
        m.y += 0.5f * right * std::cos(way);
        m.way = way;
        if (l.from == l.to)
        {
            m.soon = 0.0f;
            m.goes = l.door & Leg::Inside ? 1e9f : left;
            m.goal = {m.x, m.y};
        }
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

    // To `want` in about four times `takes` seconds, and no faster than `fastest`: it sets off and comes to rest softly, however long the frames are.
    void glide(float (&at)[2], float (&goes)[2], const float (&want)[2], float takes, float fastest, float passed)
    {
        const float most = 2.0f * fastest * takes, still = std::exp(-passed / takes);
        float off[2] = {at[0] - want[0], at[1] - want[1]};
        const float far_ = std::hypot(off[0], off[1]), part = far_ > most ? most / far_ : 1.0f;
        for (int k = 0; k < 2; ++k)
        {
            const float to = at[k] - off[k] * part, pull = (goes[k] + off[k] * part / takes) * passed;
            goes[k] = (goes[k] - pull / takes) * still;
            at[k] = to + (off[k] * part + pull) * still;
        }
    }

    // Who goes side by side with it, as long as they do. The rain and the fear part them.
    const Person* partner(const World& w, const Person& p, float passed)
    {
        const Person* const mate = p.mate != kNobody ? &w.people[p.mate] : nullptr;
        return mate && !mate->flight && std::abs(mate->late - p.late) < 0.05 + passed ? mate : nullptr;
    }

    constexpr float kTrack = 0.35f;

    double timeOf(const Person& p) { return (p.flags & PersonRecord::Daily ? g.day : g.sight.seconds) - p.late; }

    void foresee(const World& w, Person& p)
    {
        const int64_t now = static_cast<int64_t>(std::floor(timeOf(p) / double{kTrack})), on = now - p.foreseen;
        if (on == 0)
        {
            return;
        }
        const int kept = on > 0 && on < 8 ? 8 - static_cast<int>(on) : 0;
        std::copy(p.track + 8 - kept, p.track + 8, p.track);
        for (int i = kept; i < 8; ++i)
        {
            const Moment m = momentOf(w, p, static_cast<double>(now + i) * double{kTrack});
            p.track[i] = {m.x, m.y};
        }
        p.foreseen = now;
    }

    // Where it will be, `in` seconds from now (6 kTrack at most).
    Point futureOf(const Person& p, float in)
    {
        const double at = (timeOf(p) + in * (1.0f - smooth(p.holds))) / double{kTrack} - static_cast<double>(p.foreseen);
        const int i = std::clamp(static_cast<int>(at), 0, 6);
        const float part = std::clamp(static_cast<float>(at - i), 0.0f, 1.0f);
        const Point a = p.track[i], b = p.track[i + 1];
        return {a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part};
    }

    // A place to stand for it, and for who goes beside it (`half`: from the middle of the two to it): not where somebody stands already or will before it is
    // there. As near as there is one, on the side it comes from. `at`: the middle, where it would stand; (goX, goY): the way it looks there.
    void findRoom(Person& p, uint32_t number, uint32_t mate, Point at, float half, float goX, float goY, Point from, float soon, float part)
    {
        const Reach mine = reachOf(g.world->bodies[p.body], p.scale, goX, goY);
        const auto taken = [&](float x, float y, float part_) -> const Passer* {
            for (const Passer& o : g.passers)
            {
                if (o.who == number || o.who == mate || o.soon < 0.0f || o.shown < 0.15f || !(o.fixed || o.soon < soon - 0.1f || (o.soon < soon + 0.1f && o.who < number)))
                {
                    continue;
                }
                for (const float k : {half, -half})
                {
                    const float dx = x + k * goY - o.spot.x, dy = -2.0f * (y + 0.5f * k * goX - o.spot.y), far_ = std::hypot(dx, dy), n = std::max(far_, 0.01f);
                    if (far_ < part_ * (mine.along(dx / n, dy / n) + o.rests.along(dx / n, dy / n)))
                    {
                        return &o;
                    }
                }
            }
            return nullptr;
        };
        const Passer* const o = taken(at.x + p.restX, at.y - 0.5f * p.restY, part);
        if (!o)
        {
            return;
        }
        const auto* const view = static_cast<const cWorldView*>(g.sight.view);
        const float fromX = from.x - o->spot.x, fromY = -2.0f * (from.y - o->spot.y), away = std::hypot(fromX, fromY) > 1.0f ? std::atan2(fromY, fromX) : kTau * chance(number, 31);
        for (int turn = 0; turn < 12; ++turn)
        {
            const float angle = away + (turn & 1 ? 0.52f : -0.52f) * static_cast<float>((turn + 1) / 2), x = std::cos(angle), y = std::sin(angle);
            const float across = x * goY - y * goX, needs = mine.along(x, y) + o->rests.along(x, y);
            const float far_ = std::abs(half * across) + std::sqrt(needs * needs - half * half * (1.0f - across * across)) + 1.0f;
            const Point there{o->spot.x + far_ * x, o->spot.y - 0.5f * far_ * y};
            if (freeAt(view, there.x + half * goY, there.y + 0.5f * half * goX) && freeAt(view, there.x - half * goY, there.y - 0.5f * half * goX) && !taken(there.x, there.y, 0.95f))
            {
                p.restX = there.x - at.x;
                p.restY = -2.0f * (there.y - at.y);
                p.placed = true;
                return;
            }
        }
    }

    // Somebody comes too near, of the game's or of ours: it goes around, or a step back if it stands. Pixels across; down the screen counts twice.
    // `two`: it does so for who goes beside it as well.
    void makeWay(World& w, Person& p, uint32_t number, const Moment& m, bool two, bool still, float passed, bool fresh)
    {
        constexpr float kRoom = 46.0f, kTakes = 0.2f, kSees = 1.7f;
        const bool walker = p.kind != PersonRecord::Stands;
        const float goX = std::cos(m.way), goY = std::sin(m.way);          // the ground's plane, y away from the viewer
        const float half = two ? static_cast<float>(p.beside) : 0.0f;
        const bool arrives = walker && !still && m.soon >= 0.0f && m.soon < kSees;
        if (walker && still != p.rests)
        {
            // It stands where its last step takes it, and goes on by its way.
            p.rests = still;
            if (still && !p.placed)
            {
                p.restX = p.asideX + kTakes * p.slideX;
                p.restY = p.asideY + kTakes * p.slideY;
            }
        }
        if (!still && !arrives)
        {
            p.restX = p.restY = 0.0f;
            p.placed = false;
        }
        if (walker && (still ? p.holds <= 0.0f : arrives))
        {
            const float lookX = still ? goX : m.goalX, lookY = still ? goY : m.goalY;
            const Point goal{m.goal.x - half * lookY, m.goal.y - 0.5f * half * lookX};
            findRoom(p, number, two ? p.mate : kNobody, goal, half, lookX, lookY, still ? Point{goal.x + p.restX, goal.y - 0.5f * p.restY} : Point{m.x, m.y}, m.soon, still ? 0.7f : 0.95f);
        }
        const Reach reach = reachOf(w.bodies[p.body], p.scale, std::cos(m.yaw), std::sin(m.yaw));
        const float part = still ? 1.0f : arrives ? smooth((kSees - m.soon) / 1.2f) : 0.0f;
        const float midX = m.x + (still ? p.restX : 0.0f) - half * goY, midY = m.y - 0.5f * ((still ? p.restY : 0.0f) + half * goX);
        const auto* const view = static_cast<const cWorldView*>(g.sight.view);
        const auto free = [&](float x, float y) {
            return freeAt(view, midX + half * goY + x, midY + 0.5f * (half * goX - y)) && (!two || freeAt(view, midX - half * goY + x, midY - 0.5f * (half * goX + y)));
        };
        float wantX = 0.0f, wantY = 0.0f;
        bool creature = false;
        if (still)
        {
            float most = 0.0f;
            for (const Creature& c : g.before)
            {
                for (const float k : {half, -half})
                {
                    const float dx = midX + k * goY - c.x, dy = -2.0f * (midY + 0.5f * k * goX - c.y), far_ = std::max(std::hypot(dx, dy), 1.0f), near_ = kRoom - 0.5f * kShoulders + reach.along(dx / far_, dy / far_) - far_;
                    if (near_ > most)
                    {
                        most = near_;
                        creature = true;
                        wantX = dx / far_ * near_;
                        wantY = dy / far_ * near_;
                    }
                }
            }
            if (creature && !free(wantX, wantY))
            {
                wantX = wantY = 0.0f;
            }
        }
        // Before it goes on it looks who is in its way, and is beside them already.
        const float leaves = walker && still && !creature && p.holds <= 0.0f ? smooth((1.3f - m.goes) / 1.0f) : 0.0f;
        if (!still || leaves > 0.0f)
        {
            // Who will come too near before long, or has just been: across the way they come at each other (x, y: to the left of it), so far it will be beside
            // them, and so much there has to be.
            struct Meeting
            {
                float x, y, beside, room, comes, tie;
                int at;
                bool creature;
            } meetings[16];
            constexpr int kSteps = 6;
            size_t count = 0, first = 0;
            float most = 0.0f;
            const auto meets = [&](const Meeting& o) {
                if (o.comes <= 0.0f || count == std::size(meetings))
                {
                    return;
                }
                if (const float need = o.comes * (o.room - std::abs(o.beside)); need > most)
                {
                    most = need;
                    first = count;
                }
                meetings[count++] = o;
            };
            for (const Creature& c : g.before)
            {
                const float dx = midX - c.x, dy = -2.0f * (midY - c.y);
                meets({-goY, goX, -dx * goY + dy * goX, kRoom + std::abs(half), smooth(1.5f - std::abs(dx * goX + dy * goY) / (1.6f * kRoom)), 1.0f, 0, true});
            }
            Point mine[kSteps + 1];
            bool foreseen = false;
            for (const Passer& o : g.passers)
            {
                if (o.who == number || (two && o.who == p.mate) || o.shown < 0.15f || std::abs(midX - o.x) > 420.0f || std::abs(midY - o.y) > 210.0f)
                {
                    continue;
                }
                const float both = reach.most() + o.reach.most();
                if (arrives && o.soon >= 0.0f && std::hypot(m.goal.x - o.spot.x, 2.0f * (m.goal.y - o.spot.y)) < both + std::abs(half) + 2.0f)
                {
                    continue;       // it doesn't go past them: it will stand beside them
                }
                if (!foreseen)
                {
                    foreseen = true;
                    Person* const mate = two ? &w.people[p.mate] : nullptr;
                    foresee(w, p);
                    if (mate)
                    {
                        foresee(w, *mate);
                    }
                    for (int k = 0; k <= kSteps; ++k)
                    {
                        const Point a = futureOf(p, kTrack * static_cast<float>(k)), b = mate ? futureOf(*mate, kTrack * static_cast<float>(k)) : a;
                        mine[k] = {0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
                    }
                }
                Person& other = w.people[o.who];
                const bool by = !o.runs && other.kind != PersonRecord::Stands;
                if (by)
                {
                    foresee(w, other);
                }
                const auto its = [&](int k) {
                    const float in = kTrack * static_cast<float>(k);
                    const Point a = by ? futureOf(other, in) : Point{};
                    return by ? Point{a.x + other.asideX, a.y - 0.5f * other.asideY} : Point{o.x + o.goesX * in, o.y - 0.5f * o.goesY * in};
                };
                // The first time they come near to each other: when, and where it is from them then.
                float near_ = 1e9f, x = 0.0f, y = 0.0f, goesX = 0.0f, goesY = 0.0f, in = 0.0f;
                int at = 0;
                Point there = its(0);
                float ax = mine[0].x - there.x, ay = -2.0f * (mine[0].y - there.y);
                for (int k = 0; k < kSteps; ++k)
                {
                    there = its(k + 1);
                    const float bx = mine[k + 1].x - there.x, by_ = -2.0f * (mine[k + 1].y - there.y), vx = bx - ax, vy = by_ - ay;
                    const float when = std::clamp(-(ax * vx + ay * vy) / std::max(vx * vx + vy * vy, 1e-3f), 0.0f, 1.0f), px = ax + vx * when, py = ay + vy * when, far_ = std::hypot(px, py);
                    if (far_ < near_ - 0.01f)
                    {
                        near_ = far_;
                        x = px;
                        y = py;
                        goesX = vx / kTrack;
                        goesY = vy / kTrack;
                        in = kTrack * (static_cast<float>(k) + when);
                        at = k;
                    }
                    else if (near_ < both)
                    {
                        break;
                    }
                    ax = bx;
                    ay = by_;
                }
                if (near_ > 3.0f * both)
                {
                    continue;
                }
                const float speed = std::hypot(goesX, goesY);
                Meeting q{-goY, goX, 0.0f, 0.0f, 0.0f, number > o.who ? 1.0f : -1.0f, at, false};
                if (speed < 12.0f)
                {
                    // The same way, and as fast.
                    q.beside = x * q.x + y * q.y;
                    q.comes = smooth((1.3f * both - std::abs(x * goX + y * goY)) / (0.5f * both));
                }
                else
                {
                    // Early enough to be beside it when they meet; and back again as soon as it is past.
                    q.x = -goesY / speed;
                    q.y = goesX / speed;
                    q.beside = x * q.x + y * q.y;
                    if (near_ > 4.0f)
                    {
                        const float side = std::copysign(1.0f, q.beside);
                        q.x = side * x / near_;
                        q.y = side * y / near_;
                        q.beside = side * near_;
                    }
                    q.comes = in > 0.0f ? smooth((2.05f - in) / 1.2f) : smooth((1.5f * both - (x * goesX + y * goesY) / speed) / (0.9f * both));
                    // Straight at each other: both to the right. Round somebody who stands: on the inner side of a bend.
                    const Point a = mine[std::max(at - 1, 0)], b = mine[at], c = mine[at + 1], d = mine[std::min(at + 2, kSteps)];
                    const float bends = (b.x - a.x + c.x - b.x) * -2.0f * (d.y - b.y) + 2.0f * (c.y - a.y) * (d.x - b.x);
                    q.tie = o.still && bends > 200.0f ? 1.0f : -1.0f;
                }
                q.room = reach.along(q.x, q.y) + o.reach.along(q.x, q.y) + std::abs(half * (goY * q.x - goX * q.y));
                meets(q);
            }
            if (most > 0.0f)
            {
                // What of the breadth is taken by all of them: so far to the left of it (less than 0: to the right) it can't go. `whole`: as it will be, not yet.
                const Meeting& o = meetings[first];
                creature = o.creature;
                const auto breadth = [&](bool whole, float& left, float& right) {
                    left = right = 0.0f;
                    for (int turn = 0; turn < 3; ++turn)
                    {
                        for (size_t i = 0; i < count; ++i)
                        {
                            const Meeting& c = meetings[i];
                            const float same = c.x * o.x + c.y * o.y, beside = same > 0.0f ? c.beside : -c.beside, comes = whole ? 1.0f : c.comes;
                            float low = -c.room - beside, high = c.room - beside;
                            if (std::abs(same) < 0.7f)
                            {
                                continue;
                            }
                            if (low < 0.0f && high > 0.0f)
                            {
                                low *= comes;
                                high *= comes;
                            }
                            else if (low >= 0.0f)
                            {
                                high = low + comes * (high - low);
                            }
                            else
                            {
                                low = high - comes * (high - low);
                            }
                            left = left > low && left < high ? high : left;
                            right = right > low && right < high ? low : right;
                        }
                    }
                };
                float left, right, allLeft, allRight;
                breadth(false, left, right);
                breadth(true, allLeft, allRight);
                // On the side that is nearer from where it is now. Not into a wall.
                constexpr float kWall = 8.0f;
                const auto can = [&](float to) {
                    const float x = to * o.x, y = to * o.y;
                    if (!foreseen)
                    {
                        return free(x, y);
                    }
                    for (const Point& a : {mine[o.at], mine[o.at + 1]})
                    {
                        if (!free(a.x - midX + x, -2.0f * (a.y - midY) + y))
                        {
                            return false;
                        }
                    }
                    return true;
                };
                const auto fits = [&](float to) {
                    for (const float part_ : {1.0f, 0.75f, 0.5f, 0.25f})
                    {
                        if (can(part_ * to + std::copysign(kWall, to)))
                        {
                            return part_ * to;
                        }
                    }
                    return 0.0f;
                };
                const float now = p.asideX * o.x + p.asideY * o.y, was = p.side * std::copysign(1.0f, goX * o.y - goY * o.x);
                const float nearer = std::abs(allRight - now) - std::abs(allLeft - now) + 14.0f * was;                                       // more than 0: the left
                const float lacks = (fits(allRight) - allRight) - (allLeft - fits(allLeft)) + 6.0f * was;                                     // ... there is more room there
                const float side = std::abs(lacks) > 7.0f ? lacks : std::abs(nearer) > 4.0f ? nearer : o.tie, to = fits(side > 0.0f ? left : right);
                p.side = std::copysign(1.0f, side) * std::copysign(1.0f, goX * o.y - goY * o.x);
                wantX = o.x * to;
                wantY = o.y * to;
            }
        }
        p.side = still || (wantX == 0.0f && wantY == 0.0f) ? 0.0f : p.side;
        float at[2] = {p.asideX, p.asideY}, goes[2] = {p.slideX, p.slideY};
        const float rest = part * (1.0f - leaves), more = still && !creature ? leaves : 1.0f;
        const float want[2] = {rest * p.restX + more * wantX, rest * p.restY + more * wantY};
        if (fresh)
        {
            // Nobody has seen them yet. By halves: the other one does the same.
            for (int k = 0; k < 2; ++k)
            {
                at[k] += 0.5f * (want[k] - at[k]);
                goes[k] = 0.0f;
            }
        }
        else
        {
            glide(at, goes, want, creature ? 0.12f : kTakes, creature ? 190.0f : still ? 40.0f : std::max(0.5f * p.pace, 30.0f), passed);
        }
        p.asideX = at[0];
        p.asideY = at[1];
        p.slideX = goes[0];
        p.slideY = goes[1];
        if (std::abs(p.asideX) + std::abs(p.asideY) < 0.02f && std::abs(p.slideX) + std::abs(p.slideY) < 0.2f)
        {
            p.asideX = p.asideY = p.slideX = p.slideY = 0.0f;
        }
    }

    void aside(World& w, Person& p, uint32_t number, Moment& m, float passed, bool fresh)
    {
        const bool still = p.kind == PersonRecord::Stands || m.moves < 0.05f;
        const Person* const mate = partner(w, p, passed);
        if (mate && p.mate < number)
        {
            // As the other of the two did just now.
            p.asideX = mate->asideX;
            p.asideY = mate->asideY;
            p.slideX = mate->slideX;
            p.slideY = mate->slideY;
            p.restX = mate->restX;
            p.restY = mate->restY;
            p.rests = mate->rests;
            p.placed = mate->placed;
            p.side = mate->side;
        }
        else
        {
            makeWay(w, p, number, m, mate != nullptr, still, passed, fresh);
        }
        if (p.asideX == 0.0f && p.asideY == 0.0f)
        {
            m.a += p.steps;
            return;
        }
        m.x += p.asideX;
        m.y -= 0.5f * p.asideY;
        const float slides = std::hypot(p.slideX, p.slideY);
        if (!still)
        {
            // It looks where it goes, and takes as many steps as that needs.
            const float x = p.pace * std::cos(m.way) + p.slideX, y = p.pace * std::sin(m.way) + p.slideY;
            m.yaw += std::clamp(std::remainder(std::atan2(y, x) - m.way, kTau), -0.7f, 0.7f) * m.moves;
            p.steps += (std::hypot(x, y) - p.pace) * passed / p.stride;
        }
        else if (slides > 1.0f)
        {
            // On its feet, not as if it stood on ice.
            const Body& body = w.bodies[p.body];
            m.moves = std::max(m.moves, std::min(slides / 60.0f, 1.0f));
            if (body.gaits[Walk] != kNone && !(p.flags & PersonRecord::Stays))
            {
                p.steps += slides * passed / (body.strides[Walk] * p.scale);
                m.gait = body.gaits[Walk];
                m.g = smooth((slides - 4.0f) / 26.0f);
                m.c = p.steps;
            }
        }
        m.a += p.steps;
    }

    // Whether it had better stand for a moment: somebody is in the door it goes to.
    bool waits(uint32_t number, const Moment& m, uint32_t mate, uint32_t& whom)
    {
        for (const Passer& o : g.passers)
        {
            if (o.who == number || o.who == mate)
            {
                continue;
            }
            if (m.door.does != Threshold::None && o.door.does != Threshold::None && std::hypot(m.door.at.x - o.door.at.x, 2.0f * (m.door.at.y - o.door.at.y)) < 30.0f)
            {
                // Who is in the doorway goes on; who comes out goes before who goes in; one after the other.
                constexpr float kSill = 45.0f, kFront = 108.0f;
                const float mine = m.door.left, its = o.door.left;
                const bool first = std::abs(mine - its) < 1.0f ? number < o.who : mine < its;
                if (m.door.does == Threshold::Enters && mine > kSill && mine < kFront &&
                    ((o.door.does == Threshold::Leaves && its < 66.0f) || (o.door.does == Threshold::Waits && its < 0.7f) ||
                        (o.door.does == Threshold::Enters && !first && std::abs(mine - its) < 40.0f)))
                {
                    whom = o.who;
                    return true;
                }
                if (m.door.does == Threshold::Waits && mine < 0.12f &&
                    ((o.door.does == Threshold::Enters && its <= kSill + 1.0f) || (o.door.does == Threshold::Leaves && its < 42.0f) ||
                        (o.door.does == Threshold::Waits && its < 0.12f && !first)))
                {
                    whom = o.who;
                    return true;
                }
            }
        }
        whom = kNobody;
        return false;
    }

    // Lets somebody pass, or goes on: how much it stands. Two that go together do the same.
    void yield(const World& w, Person& p, uint32_t number, Moment& m, float passed)
    {
        constexpr float kPatience = 4.0f, kThen = 3.0f;
        const Person* const mate = partner(w, p, passed);
        p.minds = waits(number, m, mate ? p.mate : kNobody, p.yields);
        if (mate && p.mate < number)
        {
            p.holds = mate->holds;
            p.held = mate->held;
        }
        else
        {
            const bool stands = p.held >= 0.0f && (p.minds || (mate && mate->minds));
            p.held = stands ? p.held + passed : p.held < 0.0f ? std::min(p.held + passed, 0.0f) : 0.0f;
            p.held = p.held > kPatience ? -kThen : p.held;
            p.holds = m.door.does == Threshold::Waits ? stands ? 1.0f : 0.0f : std::clamp(p.holds + (stands ? passed : -passed) / 0.35f, 0.0f, 1.0f);
        }
        const float goes = 1.0f - smooth(p.holds);
        m.moves *= goes;
        m.w = p.second != kNone && !(p.kind == PersonRecord::Ring) ? 1.0f - (1.0f - m.w) * goes : m.w;
    }

    // Nobody is in its way any more, or nobody sees it.
    void settle(Person& p)
    {
        p.asideX = p.asideY = p.slideX = p.slideY = p.restX = p.restY = p.side = 0.0f;
        p.rests = p.placed = false;
    }

    // One that runs, or comes back.
    Passer passer(uint32_t who, const Person& p, const Flight& f, const Moment& m)
    {
        Passer o{who, m.x, m.y, f.pace * std::cos(m.yaw), f.pace * std::sin(m.yaw), f.does == Flight::Hides, false, true, f.does == Flight::Hides ? 0.0f : -1.0f, {m.x, m.y}, f.shown, {}, p.yields};
        if (f.sill > 0.0f && f.does != Flight::Hides)
        {
            o.door = {f.does == Flight::Comes ? Threshold::Leaves : Threshold::Enters, f.sill, {f.sillX, f.sillY}};
        }
        else if (f.does == Flight::Hides && f.indoors && f.wait < 1.9f)
        {
            o.door = {Threshold::Waits, std::max(f.wait, 0.0f), {f.sillX, f.sillY}};
        }
        return o;
    }

    void see(uint32_t who, const Person& p, const Moment& m)
    {
        const bool still = p.kind == PersonRecord::Stands || (m.moves < 0.05f && p.holds <= 0.0f);
        const float pace = p.kind == PersonRecord::Ring ? kTau * std::abs(p.pace) / p.round : p.pace, goes = still ? 0.0f : pace * std::min(m.moves, 1.0f);
        g.passing.push_back({who, m.x, m.y, goes * std::cos(m.way), goes * std::sin(m.way), still, p.kind == PersonRecord::Stands || (p.flags & PersonRecord::Stays), false,
            still ? 0.0f : m.soon, still ? Point{m.x, m.y} : p.placed ? Point{m.goal.x + p.restX, m.goal.y - 0.5f * p.restY} : Point{m.goal.x + p.asideX, m.goal.y - 0.5f * p.asideY}, m.shown, m.door, p.yields,
            reachOf(g.world->bodies[p.body], p.scale, std::cos(m.yaw), std::sin(m.yaw)), still ? reachOf(g.world->bodies[p.body], p.scale, std::cos(m.yaw), std::sin(m.yaw)) : reachOf(g.world->bodies[p.body], p.scale, m.goalX, m.goalY)});
    }

    // ---- at home

    // The lowest floor of the house over that tile of the map. It has tiles of its own: on those of the map under the house nobody gets through.
    struct Ground
    {
        const Sector::Floor* floor = nullptr;
        const Tile* tiles = nullptr;

        const Tile* at(int column, int row) const
        {
            const int c = floor ? column - floor->originX : -1, r = floor ? row - floor->originY : -1;
            return c >= 0 && r >= 0 && c < floor->columns && r < floor->rows ? &tiles[r * floor->columns + c] : nullptr;
        }
    };

    Ground groundOf(const cWorldView* view, int column, int row)
    {
        const auto number = [](const uint8_t* record, size_t at) { uint32_t v; std::memcpy(&v, record + at, sizeof(v)); return v; };
        const Tile* const tile = view->tileAt(column, row);
        const Tile* const stands = tile && tile->marks & 1 ? view->tileAt(column + tile->houseColumn, row + tile->houseRow) : nullptr;
        cMapData* const map = view->mapData;
        if (!stands || !(stands->marks & 1) || !map || !map->sectors || !Addr::recordCache)
        {
            return {};
        }
        // Of the objects there one is the house (flag 0x10): it names its floors' first (+0x17), and that its sector (+0x0C) and which of its floors it is (+0x2D).
        uint32_t id = stands->statics;
        for (int i = 0; id && i < 256; ++i)
        {
            const uint8_t* const object = Addr::recordCache(map, id);
            if (!object)
            {
                return {};
            }
            if (!(number(object, 0x08) & 0x10))
            {
                id = number(object, 0x1F);
                continue;
            }
            const uint32_t lowest = number(object, 0x17);
            const uint8_t* const record = lowest ? Addr::recordCache(map, lowest) : nullptr;
            const uint32_t at = record ? number(record, 0x0C) & 0xFFFF : 0, which = record ? record[0x2D] : 0;
            const Sector* const sector = at && at < map->sectorCount ? map->sectors[at] : nullptr;
            if (!sector || !(sector->flags & Sector::kLoaded) || which > sector->lastFloor || !sector->floors || !sector->floorTiles[which])
            {
                return {};
            }
            return {&sector->floors[which], sector->floorTiles[which]};
        }
        return {};
    }

    void Home::look(const cWorldView* view, float x, float y, int floor, float passed)
    {
        const int c = static_cast<int>(std::floor(0.5f * (x / 48.0f + y / 24.0f))), r = static_cast<int>(std::floor(0.5f * (y / 24.0f - x / 48.0f)));
        if (m_floor == floor && (m_hero == key(c, r) || m_tiles.contains(key(c, r))))
        {
            m_hero = key(c, r);
            m_open = m_tiles.empty() ? 0.0f : std::min(m_open + passed / 0.35f, 1.0f);
            return;
        }
        shut();
        m_hero = key(c, r);
        m_floor = floor;
        // Of the houses that have more than one only the hero's is seen.
        const Ground ground = floor == 1 ? groundOf(view, c, r) : Ground{};
        const auto floor_ = [&](int a, int b) {
            const Tile* const tile = ground.at(a, b);
            return tile && tile->nature && (tile->nature & 15) != 10 && passable(tile);      // 0: outside the house; 10: its doorstep
        };
        if (!floor_(c, r))
        {
            return;
        }
        std::vector<std::pair<int, int>> next = {{c, r}};
        m_tiles.insert(m_hero);
        for (size_t i = 0; i < next.size() && next.size() < kMost; ++i)
        {
            for (const auto& [a, b] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
            {
                const int u = next[i].first + a, v = next[i].second + b;
                if (floor_(u, v) && m_tiles.insert(key(u, v)).second)
                {
                    next.push_back({u, v});
                }
            }
        }
        if (next.size() >= kMost)
        {
            m_tiles.clear();
        }
        if (Config::debug.uiTrace)
        {
            LOG("Crowd: the hero is at {},{} in a house of {} tiles", c, r, m_tiles.size());
        }
    }

    const Home::Way* Home::way(uint32_t person, const Point& door)
    {
        if (m_tiles.empty())
        {
            return nullptr;
        }
        const auto found = m_ways.find(person);
        if (found != m_ways.end() && std::abs(found->second.door.x - door.x) + std::abs(found->second.door.y - door.y) < 1.0f)
        {
            return found->second.points.empty() ? nullptr : &found->second;
        }
        Way& way = m_ways[person];
        way = {door};
        const auto middle = [](int column, int row) { return Point{48.0f * static_cast<float>(column - row), 24.0f * static_cast<float>(column + row + 1)}; };
        const auto apart = [](const Point& a, const Point& b) { return std::hypot(a.x - b.x, 2.0f * (a.y - b.y)); };
        // The tile of the house next to the door, and from there over its floor, the nearest first.
        struct Step
        {
            int column, row, steps;
            size_t from;
        };
        std::vector<Step> all;
        const int c = static_cast<int>(std::floor(0.5f * (door.x / 48.0f + door.y / 24.0f))), r = static_cast<int>(std::floor(0.5f * (door.y / 24.0f - door.x / 48.0f)));
        float least = 2.8f * 67.9f;
        for (int b = -3; b <= 3; ++b)
        {
            for (int a = -3; a <= 3; ++a)
            {
                if (const float far_ = apart(middle(c + a, r + b), door); far_ < least && m_tiles.contains(key(c + a, r + b)))
                {
                    least = far_;
                    all = {{c + a, r + b, 0, 0}};
                }
            }
        }
        if (all.empty())
        {
            return nullptr;
        }
        std::unordered_set<uint32_t> been = {key(all[0].column, all[0].row)};
        size_t best = 0;
        float most = 0.0f;
        for (size_t i = 0; i < all.size() && all[i].steps <= 7; ++i)
        {
            const Step s = all[i];
            const Point at = middle(s.column, s.row);
            // Three to seven steps from the door, where nobody stands.
            const float likes = (s.steps >= 3 ? 1.0f : 0.1f * static_cast<float>(s.steps)) + 0.8f * chance(person * 131u + static_cast<uint32_t>(i), 22);
            if (s.steps > 0 && likes > most && std::none_of(g.before.begin(), g.before.end(), [&](const Creature& o) { return apart(at, {o.x, o.y}) < 80.0f; }) &&
                std::none_of(m_ways.begin(), m_ways.end(), [&](const auto& o) { return !o.second.points.empty() && apart(at, o.second.points.back()) < 80.0f; }))
            {
                most = likes;
                best = i;
            }
            for (const auto& [a, b] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
            {
                const uint32_t k = key(s.column + a, s.row + b);
                if (m_tiles.contains(k) && been.insert(k).second)
                {
                    all.push_back({s.column + a, s.row + b, s.steps + 1, i});
                }
            }
        }
        if (!best)
        {
            return nullptr;
        }
        std::vector<Point> steps;
        for (size_t i = best;; i = all[i].from)
        {
            steps.push_back(middle(all[i].column, all[i].row));
            if (!i)
            {
                break;
            }
        }
        std::reverse(steps.begin(), steps.end());
        // Straight on wherever there is floor all the way.
        const auto straight = [&](const Point& a, const Point& b) {
            const int parts = static_cast<int>(apart(a, b) / 12.0f) + 1;
            for (int i = 0; i <= parts; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(parts), x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
                if (!m_tiles.contains(key(static_cast<int>(std::floor(0.5f * (x / 48.0f + y / 24.0f))), static_cast<int>(std::floor(0.5f * (y / 24.0f - x / 48.0f))))))
                {
                    return false;
                }
            }
            return true;
        };
        way.points = {door, steps[0]};
        for (size_t i = 0; i + 1 < steps.size();)
        {
            size_t to = steps.size() - 1;
            while (to > i + 1 && !straight(steps[i], steps[to]))
            {
                --to;
            }
            way.points.push_back(steps[to]);
            i = to;
        }
        way.along = {0.0f};
        for (size_t i = 1; i < way.points.size(); ++i)
        {
            way.along.push_back(way.along.back() + apart(way.points[i - 1], way.points[i]));
        }
        if (Config::debug.uiTrace)
        {
            LOG("Crowd: {} comes in at {:.0f} {:.0f}, as far as {:.0f} {:.0f}, {:.0f} pixels", person, door.x, door.y, way.points.back().x, way.points.back().y, way.along.back());
        }
        return &way;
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
                // The tiles from the doorway to there are the door's as well: who has set foot on one goes on, not back.
                for (int n = 0; n <= k; ++n)
                {
                    m_door[(r + b * n) * kSide + c + a * n] = static_cast<int16_t>(m_doors.size());
                }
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
        if (m_door[i] >= 0)
        {
            door = &m_doors[m_door[i]];
            to = door->sill;
            return true;
        }
        if (m_cost[i] == kNever)
        {
            // On a bench, behind a stall: to the nearest tile a way leads from. At a corner two are as near: to the one farther on, not where it came from.
            float least = 1e9f;
            int cost = kNever;
            for (const bool nearest : {true, false})
            {
                for (int v = std::max(r - 2, 0); v <= std::min(r + 2, kSide - 1); ++v)
                {
                    for (int u = std::max(c - 2, 0); u <= std::min(c + 2, kSide - 1); ++u)
                    {
                        const Point at = middle(m_column + u, m_row + v);
                        const float far_ = std::hypot(at.x - x, 2.0f * (at.y - y));
                        const int from_ = m_cost[v * kSide + u];
                        if (from_ == kNever)
                        {
                            continue;
                        }
                        if (nearest)
                        {
                            least = std::min(least, far_);
                        }
                        else if (far_ < least + 24.0f && from_ < cost)
                        {
                            cost = from_;
                            to = at;
                        }
                    }
                }
            }
            return cost < kNever;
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
        to = middle(m_column + i % kSide, m_row + i / kSide);
        return i != began;
    }

    float apart(float x, float y, const Point& p) { return std::hypot(x - p.x, 2.0f * (y - p.y)); }

    // How near the nearest monster is.
    float danger(float x, float y)
    {
        float least = g.raid ? 300.0f : 1e9f;
        for (const Point& d : g.dangers)
        {
            least = std::min(least, apart(x, y, d));
        }
        return least;
    }

    void lookOut(double seconds)
    {
        g.raid = Invasions::now().stage == Invasions::Stage::Fight;
        if (g.before.empty() && !Config::debug.fright)
        {
            g.monsters.clear();     // nobody of the game's about, so no monster (and Esplora has no creatures to ask for)
            g.dangers.clear();
            return;
        }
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

    float chance(uint32_t person, uint32_t which)
    {
        uint32_t h = person * 2654435761u + which * 1013904223u + 374761393u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) >> 8) / 16777216.0f;
    }

    bool inHours(const Person& p)
    {
        const float h = g.sight.hour;
        return p.from == p.to || (p.from < p.to ? h >= p.from && h < p.to : h >= p.from || h < p.to);
    }

    bool about(const Person& p) { return inHours(p) && !(p.flags & PersonRecord::DryOnly && g.wet); }

    constexpr float kSees = 430.0f, kSafe = 720.0f;     // so near a monster is seen, and so far away it has to be until somebody comes back: pixels across

    // Where somebody who saw a monster, or gets wet, or goes home is now, and what it does; `m`: where it would be. False: nobody sees it.
    bool flee(const World& w, Person& p, uint32_t number, Moment& m, float passed)
    {
        Flight& f = *p.flight;
        const Body& body = w.bodies[p.body];
        // Whether what it went for is still there; a monster: that near.
        const auto still = [&](float near_) { return f.why == Flight::Fear ? near_ < kSafe : f.why == Flight::Rain ? inHours(p) && !about(p) : !inHours(p); };
        if (f.does == Flight::Starts)
        {
            f.wait -= passed;
            if (f.wait > 0.0f)
            {
                return true;
            }
            if (!still(danger(m.x, m.y)))
            {
                p.flight.reset();       // it is over already
                return true;
            }
            f.does = Flight::Runs;
            f.x = m.x;
            f.y = m.y;
            f.yaw = m.yaw;
            f.trail.assign(1, {m.x, m.y});
            settle(p);
            p.holds = p.held = 0.0f;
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
        // Past the others of ours rather than through them: to the left or to the right of its way and early enough, never back. `how`: less and less where it
        // goes in, or stops.
        const auto passBy = [&](float how) {
            constexpr float kLooks = 0.9f;
            const float goX = std::cos(f.yaw), goY = std::sin(f.yaw), most = 0.8f * std::max(f.pace, 30.0f);
            float want = 0.0f;
            for (const Passer& o : g.passers)
            {
                const float dx = f.x - o.x, dy = -2.0f * (f.y - o.y);
                if (o.who == number || o.shown < 0.15f || std::abs(dx) > 300.0f || std::abs(dy) > 300.0f)
                {
                    continue;
                }
                // When they are nearest to each other, and where it is from them then.
                const float vx = f.pace * goX - o.goesX, vy = f.pace * goY - o.goesY, speed = vx * vx + vy * vy;
                const float when = speed > 100.0f ? std::clamp(-(dx * vx + dy * vy) / speed, 0.0f, kLooks) : 0.0f, x = dx + vx * when, y = dy + vy * when;
                const float room = 0.5f * kShoulders + o.reach.most();
                if (x * x + y * y >= room * room)
                {
                    continue;
                }
                const float beside = y * goX - x * goY;
                const bool meets = o.still || o.goesX * goX + o.goesY * goY < -20.0f;
                const float side = std::abs(beside) > 3.0f ? std::copysign(1.0f, beside) : meets || number < o.who ? -1.0f : 1.0f;
                const float goes = side * (o.still ? 1.0f : 0.5f) * (room - std::abs(beside)) / std::max(when, 0.25f);
                want = std::abs(goes) > std::abs(want) ? goes : want;
            }
            f.slide += (how * std::clamp(want, -most, most) - f.slide) * (1.0f - std::exp(-passed / 0.12f));
            const float step = f.slide * passed, x = f.x - goY * step, y = f.y - 0.5f * goX * step;
            if (std::abs(f.slide) > 0.5f && freeAt(static_cast<const cWorldView*>(g.sight.view), x, y))
            {
                f.x = x;
                f.y = y;
            }
        };
        // One after the other through a door: how fast it goes to it behind somebody.
        const auto behind = [&](const Point& door, float far_) {
            float part = 1.0f;
            for (const Passer& o : g.passers)
            {
                if (o.who == number || o.door.does != Threshold::Enters || std::hypot(door.x - o.door.at.x, 2.0f * (door.y - o.door.at.y)) > 30.0f)
                {
                    continue;
                }
                if (const float gap = far_ - o.door.left; gap > 0.5f || (gap > -0.5f && number > o.who))
                {
                    part = std::min(part, std::clamp(gap / 40.0f, 0.2f, 1.0f));
                }
            }
            return part;
        };
        // Where it stays outside: here, or as near as nobody stands. False: it is there.
        const auto standsAt = [&](float pace) {
            const auto taken = [&](const Point& at) {
                return std::any_of(g.passers.begin(), g.passers.end(), [&](const Passer& o) {
                    return o.who != number && o.shown >= 0.15f && (o.still || o.who < number) && apart(at.x, at.y, {o.x, o.y}) < 0.5f * kShoulders + o.reach.most(); });
            };
            const float left = f.aims ? apart(f.x, f.y, f.spot) : 0.0f;
            if (!f.aims || (left < 3.0f * kShoulders && taken(f.spot)))
            {
                f.aims = true;
                f.spot = {f.x, f.y};
                for (int n = 0; n < 24 && taken(f.spot); ++n)
                {
                    const float angle = kTau * (chance(number, 8) + 0.125f * static_cast<float>(n)), far_ = 1.1f * kShoulders * static_cast<float>(1 + n / 8);
                    const Point at{f.x + far_ * std::cos(angle), f.y - 0.5f * far_ * std::sin(angle)};
                    f.spot = freeAt(static_cast<const cWorldView*>(g.sight.view), at.x, at.y) ? at : f.spot;
                }
            }
            return go(f.spot, pace) > 3.0f;
        };
        const auto hide = [&](bool indoors) {
            f.does = Flight::Hides;
            f.aims = false;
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
                if (f.why == Flight::Rain && !f.aims && f.trail.size() == 1 && apart(f.x, f.y, f.trail.front()) < 12.0f)
                {
                    p.braves = g.rains;
                    f.does = Flight::Settles;
                    f.sillX = f.x - m.x;
                    f.sillY = f.y - m.y;
                    break;
                }
                f.gait = Walk;
                f.sill = -1.0f;
                if (moves = 1.0f; !standsAt(body.strides[Walk] * p.scale))
                {
                    moves = 0.0f;
                    hide(false);
                }
                break;
            }
            f.aims = false;
            f.why = danger(f.x, f.y) < kSees ? Flight::Fear : f.why;
            const bool runs = f.why == Flight::Fear || (f.why == Flight::Rain && chance(number, 6) < 0.6f);
            f.gait = runs ? Run : Walk;
            moves = 1.0f;
            const float hurries = (runs ? body.hurries : (f.why == Flight::Rain ? 1.15f : 1.0f) * body.strides[Walk]) * p.scale;
            passBy(door ? smooth((apart(f.x, f.y, to) - 20.0f) / 60.0f) : 1.0f);
            if (door)
            {
                const float far_ = go(to, hurries * behind(to, apart(f.x, f.y, to)));
                f.sill = far_;
                f.sillX = to.x;
                f.sillY = to.y;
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
            f.sill = -1.0f;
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
                if ((near_ < kSees || (f.why != Flight::Fear && still(near_))) && !g.ways.old(g.sight.seconds, 1.5) && g.ways.from(f.x, f.y, to, door))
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
            const bool again = still(std::min(near_, danger(m.x, m.y)));
            f.wait = again ? f.why == Flight::Rain ? 2.0f + 25.0f * chance(number, 3) : 2.5f + 4.5f * chance(number, 3) : f.wait - passed;
            if (f.wait <= 0.0f && f.indoors && std::any_of(g.passers.begin(), g.passers.end(), [&](const Passer& o) {
                    return o.who != number && o.door.does != Threshold::None && (o.door.does != Threshold::Waits ? o.door.left < 50.0f : o.who < number && o.door.left <= passed) &&
                        std::hypot(f.sillX - o.door.at.x, 2.0f * (f.sillY - o.door.at.y)) < 30.0f; }))
            {
                f.wait = 0.3f + 0.4f * chance(number, 7);       // somebody is in the doorway
            }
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
            if (danger(f.x, f.y) < kSees || (f.why == Flight::Rain && still(0.0f)))
            {
                f.does = Flight::Runs;
                break;
            }
            blend(1.0f, 0.3f);
            moves = 1.0f;
            if (!f.indoors)
            {
                passBy(smooth((apart(f.x, f.y, {m.x, m.y}) - 10.0f) / 60.0f));
            }
            // A place in a ring goes round: to where it will be, from outside, and quickly.
            const bool ring = p.kind == PersonRecord::Ring;
            const float pace = (ring ? 1.6f : 1.0f) * body.strides[Walk] * p.scale;
            Point goal{m.x, m.y};
            if (ring && f.trail.empty())
            {
                const float far_ = std::abs(p.pace), turns = (p.pace < 0.0f ? -1.0f : 1.0f) * kTau / p.round, left = apart(f.x, f.y, goal);
                const float ahead = std::min(left / pace, 0.25f * p.round), now = std::atan2(-2.0f * (m.y - p.y), m.x - p.x) + turns * ahead, out = far_ + std::min(0.35f * left, 60.0f);
                goal = {p.x + out * std::cos(now), p.y - 0.5f * out * std::sin(now)};
            }
            if (!f.trail.empty())
            {
                if (go(f.trail.back(), pace) < 12.0f)
                {
                    f.trail.pop_back();
                }
            }
            else if (go(goal, pace); apart(f.x, f.y, {m.x, m.y}) < (ring ? 9.0f : std::max(4.0f, 2.0f * pace * passed)))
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
                f.sill = f.indoors ? out : -1.0f;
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

    // A picture of ours on the graphics card. False: not yet, or never.
    bool painted(Picture& picture, int& may)
    {
        if (picture.surface || picture.missing || may <= 0)
        {
            return picture.surface != nullptr;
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
        return false;       // it comes with the next frame
    }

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
            all = painted(w.pictures[p.picture + i], may) && all;
        }
        return all;
    }

    bool built(Wagon& a, int& may)
    {
        if (!a.made)
        {
            if (may <= 0)
            {
                return false;
            }
            --may;
            a.made = true;
            a.mesh = Skin::createMesh(g.device, a.vertices.data(), static_cast<uint32_t>(a.vertices.size()));
            a.indices = Skin::createIndices(g.device, a.triangles.data(), static_cast<uint32_t>(a.triangles.size()));
        }
        return painted(a.paint, may) && a.mesh && a.indices;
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
        if (m.minds > 0.001f)
        {
            // He looks at the hero, not where he would by himself: the turn of his hood goes over into one about the upright.
            float (&q)[4] = mix.turn[w.him.head];
            const float half = 0.5f * m.looks, z = std::sin(half), o = std::cos(half), same = q[2] * z + q[3] * o < 0.0f ? -1.0f : 1.0f;
            const float to[4] = {0.0f, 0.0f, same * z, same * o};
            for (int k = 0; k < 4; ++k)
            {
                q[k] += m.minds * (to[k] - q[k]);
            }
            const float length = std::max(std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), 1e-6f);
            std::transform(q, q + 4, q, [length](float v) { return v / length; });
        }
        const float c = std::cos(m.yaw) * p.scale, s = std::sin(m.yaw) * p.scale;
        for (size_t b = 0; b < bones; ++b)
        {
            const float* const q = mix.turn[b];
            const float length = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], n = 2.0f / std::max(length, 1e-9f), x = q[0], y = q[1], z = q[2], o = q[3];
            // A bone without a turn is drawn in to its place, so that nothing of it shows: the lower legs of somebody who sits with the back to us, which
            // hang behind the seat (motore\folla, sedili.py). They grow again while it gets up to run. Two ordinary poses mixed never come as low as that.
            const float size = std::min(4.0f * length, 1.0f);
            const float r[3][3] = {{size * (1.0f - n * (y * y + z * z)), size * n * (x * y - z * o), size * n * (x * z + y * o)},
                {size * n * (x * y + z * o), size * (1.0f - n * (x * x + z * z)), size * n * (y * z - x * o)},
                {size * n * (x * z - y * o), size * n * (y * z + x * o), size * (1.0f - n * (x * x + y * y))}};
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

    // Some of the device's states for a while, and what they were again.
    struct RenderState { D3DRENDERSTATETYPE what; DWORD value, before = 0; };
    class With
    {
    public:
        With(IDirect3DDevice7* device, std::initializer_list<RenderState> states) : m_device(device)
        {
            for (const RenderState& state : states)
            {
                RenderState& kept = m_states[m_count++];
                kept = state;
                m_device->GetRenderState(kept.what, &kept.before);
                m_device->SetRenderState(kept.what, kept.value);
            }
        }
        ~With()
        {
            while (m_count)
            {
                const RenderState& state = m_states[--m_count];
                m_device->SetRenderState(state.what, state.before);
            }
        }
        With(const With&) = delete;
        With& operator=(const With&) = delete;

    private:
        IDirect3DDevice7* m_device;
        RenderState m_states[12] = {};
        size_t m_count = 0;
    };

    // While it is there whoever is drawn is the shadow the game gives its creatures where Ancaria's light isn't: the body laid flat on the ground, away
    // from their one lamp (Lamp), and no pixel twice, however many of them fall on it.
    class Flat
    {
    public:
        Flat(DeviceProxy* device, const Seen& s) : m_device(device),
            m_states(device, {{D3DRENDERSTATE_LIGHTING, FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE}, {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}, {D3DRENDERSTATE_ALPHAREF, 1},
                {D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATEREQUAL}, {D3DRENDERSTATE_STENCILENABLE, TRUE}, {D3DRENDERSTATE_STENCILFUNC, D3DCMP_NOTEQUAL},
                {D3DRENDERSTATE_STENCILREF, 1}, {D3DRENDERSTATE_STENCILPASS, D3DSTENCILOP_REPLACE}, {D3DRENDERSTATE_STENCILFAIL, D3DSTENCILOP_KEEP},
                {D3DRENDERSTATE_STENCILZFAIL, D3DSTENCILOP_KEEP}, {D3DRENDERSTATE_STENCILMASK, 1}})
        {
            color = static_cast<DWORD>(181.0f * std::clamp(s.now.shown, 0.0f, 1.0f)) << 24;      // as dark as the game's (black through a texture of its own)
            m_device->GetTextureStageState(0, D3DTSS_ALPHAOP, &m_alpha);
            m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
            m_device->GetTransform(D3DTRANSFORMSTATE_WORLD, &m_world);
            constexpr float kLeans = 0.5f;      // the game's: half as far as it is high to the right, and as far away from the viewer
            D3DMATRIX flat = m_world;
            flat._31 = kLeans * m_world._11;
            flat._32 = -kLeans * m_world._11;
            flat._33 = 0.0f;
            m_device->SetTransform(D3DTRANSFORMSTATE_WORLD, &flat);
        }
        ~Flat()
        {
            m_device->SetTransform(D3DTRANSFORMSTATE_WORLD, &m_world);
            m_device->SetTextureStageState(0, D3DTSS_ALPHAOP, m_alpha);
        }
        Flat(const Flat&) = delete;
        Flat& operator=(const Flat&) = delete;

        DWORD color;

    private:
        DeviceProxy* m_device;
        const With m_states;
        DWORD m_alpha = D3DTOP_SELECTARG1;
        D3DMATRIX m_world = {};
    };

    // The pieces of one of ours: its shadow first where the game's light is the one there is.
    template <class Draws>
    bool drawPieces(DeviceProxy* proxy, const Seen& s, Skin::Draw& draw, Draws&& draws)
    {
        if (WorldLight::plain())
        {
            const Flat flat(proxy, s);
            Skin::Draw shadow = draw;
            shadow.normals = shadow.normalizeSkinned = false;
            shadow.vertexColor = true;
            shadow.color = flat.color;
            if (flat.color >> 24 && !draws(shadow))
            {
                return false;
            }
        }
        return draws(draw);
    }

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
        if (!drawPieces(proxy, s, draw, [&](Skin::Draw& all) {
                for (size_t i = 0; i < body.pieces.size(); ++i)
                {
                    proxy->SetTexture(0, w.pictures[p.picture + i].surface);
                    all.indices = body.pieces[i];
                    all.who = 0x43524F5744000000ull + (uint64_t{s.person} << 8) + i;       // no character's of the game has such a number
                    if (!proxy->drawDirect(&drawPiece, &all))
                    {
                        return false;
                    }
                }
                return true;
            }))
        {
            return false;
        }
        if (walks && !WorldLight::plain())
        {
            Footprints::posed(marks);       // on the snow and in the puddles, and its breath in the cold
        }
        g.burns = body.torch >= 0;
        const bool lantern = s.person == w.stranger;
        const float* const at = lantern ? w.him.flame : body.flame;
        for (int k = 0; (g.burns || lantern) && k < 3; ++k)
        {
            const float* const m = palette + (lantern ? static_cast<int>(w.him.lantern) : body.torch) * 12;
            g.flame[k] = m[3 * k] * at[0] + m[3 * k + 1] * at[1] + m[3 * k + 2] * at[2] + m[9 + k];
        }
        return true;
    }

    // Where Ancaria's light isn't: the glow of a lamp of ours, its middle there in the frame. `fire`: it burns openly, and nothing else draws its flame.
    void halo(DeviceProxy* proxy, float x, float y, float strong, bool fire)
    {
        if (!WorldLight::plain())
        {
            return;
        }
        const With states(proxy, {{D3DRENDERSTATE_ZENABLE, FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE}, {D3DRENDERSTATE_ALPHATESTENABLE, FALSE}, {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}});
        DWORD alpha = D3DTOP_SELECTARG1;
        proxy->GetTextureStageState(0, D3DTSS_ALPHAOP, &alpha);
        proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        WorldStatics::glow(proxy, x, y, (fire ? 52.0f : 40.0f) / g.sight.zoom, 0.5f * strong);
        if (fire)
        {
            WorldStatics::glow(proxy, x, y, 11.0f / g.sight.zoom, strong);
        }
        proxy->SetTextureStageState(0, D3DTSS_ALPHAOP, alpha);
    }

    // `id`: its own among the crowd's, x and y: where it stands in the frame.
    bool drawWagon(DeviceProxy* proxy, const Seen& s, uint32_t id, float x, float y)
    {
        const Wagon& a = g.world->wagons[s.person - kWagons];
        constexpr float kAsItIs[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
        Skin::Draw draw = {};
        draw.mesh = a.mesh;
        draw.indices = a.indices;
        draw.palette = kAsItIs;
        draw.bones = 1;
        draw.paletteId = 0x20000000u | (++g.palettes & 0x1FFFFFFFu);
        draw.normals = draw.normalizeSkinned = true;
        draw.who = 0x4341525200000000ull + s.person;
        proxy->SetTexture(0, a.paint.surface);
        if (!drawPieces(proxy, s, draw, [proxy](Skin::Draw& all) { return proxy->drawDirect(&drawPiece, &all); }))
        {
            return false;
        }
        for (size_t i = 0; i < a.lights.size(); ++i)
        {
            const WagonLamp& l = a.lights[i];
            const float c[3] = {l.color[0] * s.now.shown, l.color[1] * s.now.shown, l.color[2] * s.now.shown};
            const float row = y + (kToward * l.place[1] - kUp * s.now.z) / g.sight.zoom, height = kUp * l.place[2] / g.sight.zoom;
            WorldLight::lantern(id * 8 + static_cast<uint32_t>(i), x + kAcross * l.place[0] / g.sight.zoom, row, height, l.radius, c);
            halo(proxy, x + kAcross * l.place[0] / g.sight.zoom, row - height, s.now.shown, false);
        }
        return true;
    }

    // The one lamp the game's creatures have (00642FD0): over the viewer's left shoulder, as bright as the place where they stand. Its own again when it goes.
    class Lamp
    {
    public:
        explicit Lamp(IDirect3DDevice7* device) : m_device(device)
        {
            for (DWORD i = 0; i < kLights; ++i)
            {
                BOOL on = FALSE;
                if (SUCCEEDED(m_device->GetLightEnable(i, &on)) && on)
                {
                    m_on |= 1u << i;
                    m_device->LightEnable(i, FALSE);
                }
            }
            m_had = SUCCEEDED(m_device->GetLight(kOurs, &m_before));
        }
        ~Lamp()
        {
            m_device->LightEnable(kOurs, FALSE);
            if (m_had)
            {
                m_device->SetLight(kOurs, &m_before);
            }
            for (DWORD i = 0; i < kLights; ++i)
            {
                if (m_on >> i & 1u)
                {
                    m_device->LightEnable(i, TRUE);
                }
            }
        }
        Lamp(const Lamp&) = delete;
        Lamp& operator=(const Lamp&) = delete;

        void shines(uint32_t color, float glow)
        {
            const float red = static_cast<float>(color >> 16 & 0xFFu) / 255.0f, green = static_cast<float>(color >> 8 & 0xFFu) / 255.0f, blue = static_cast<float>(color & 0xFFu) / 255.0f;
            const float around = 0.3f + 0.5f * glow;
            D3DLIGHT7 light{};
            light.dltType = D3DLIGHT_DIRECTIONAL;
            light.dcvDiffuse = {red, green, blue, 1.0f};
            light.dcvAmbient = {around * red, around * green, around * blue, 1.0f};
            light.dvDirection = {0.30151f, -0.30151f, -0.90453f};
            m_device->SetLight(kOurs, &light);
            m_device->LightEnable(kOurs, TRUE);
        }

    private:
        static constexpr DWORD kLights = 8, kOurs = 7;
        IDirect3DDevice7* m_device;
        D3DLIGHT7 m_before = {};
        uint32_t m_on = 0;
        bool m_had = false;
    };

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
        const bool plain = WorldLight::plain();
        std::optional<Lamp> lamp;
        if (plain)
        {
            lamp.emplace(proxy);
            proxy->SetRenderState(D3DRENDERSTATE_AMBIENT, 0);
        }
        // The game's own camera on its models: it looks down on the world along one direction, a unit across is 1.92 of the world's pixels.
        constexpr float sine = kToward / kAcross, cosine = kUp / kAcross;
        const float unit = 2.0f * kAcross / zoom;
        D3DMATRIX view{1, 0, 0, 0, 0, -sine, -cosine, 0, 0, cosine, -sine, 0, 0, 0, 0, 1};
        proxy->SetTransform(D3DTRANSFORMSTATE_VIEW, &view);
        for (; g.next < g.seen.size() && g.seen[g.next].at <= entry; ++g.next)
        {
            const Seen& s = g.seen[g.next];
            const bool wagon = s.person >= kWagons;
            const Person* const p = wagon ? nullptr : &g.world->people[s.person];
            const float x = static_cast<float>((s.now.x - g.sight.x) / zoom) - 0.5f * w, y = static_cast<float>((s.now.y - g.sight.y - 24.0) / zoom) - 0.5f * h;
            // Its depth, as deep as the game's own models are there: the ground that far down the screen is nearer. (With the game's old range, -600 to
            // 2500, whoever stood below the middle of a taller screen was drawn over a gate in front of him: seen in Porto Vallum, 30/12/2026.)
            const float down = y * zoom / kAcross, nearest = Resolution::nearest(), deep = Resolution::farthest() - nearest;
            D3DMATRIX projection{unit / w, 0, 0, 0, 0, unit / h, 0, 0, 0, 0, 1.0f / deep, 0, 2.0f * x / w, -2.0f * y / h, (Resolution::kCamera - nearest - 2.0f * down) / deep, 1};
            proxy->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection);
            const uint32_t id = 0x40000000u + s.person;
            const bool stranger = s.person == g.world->stranger;
            const float tall = plain && p && !stranger ? WorldLight::sizeOf(id) : 1.0f;     // (in Ancaria's light `somebody` sees to it)
            D3DMATRIX world{tall, 0, 0, 0, 0, tall, 0, 0, 0, 0, tall, 0, 0, 0, s.now.z, 1};
            proxy->SetTransform(D3DTRANSFORMSTATE_WORLD, &world);
            D3DMATERIAL7 material{};
            material.diffuse = material.ambient = p ? D3DCOLORVALUE{p->red, p->green, p->blue, s.now.shown} : D3DCOLORVALUE{1.0f, 1.0f, 1.0f, s.now.shown};
            if (plain)
            {
                for (float* part : {&material.ambient.r, &material.ambient.g, &material.ambient.b})
                {
                    *part *= 0.7f;      // the game's
                }
                lamp->shines(WorldStatics::lightAt(x * zoom + 0.5f * w, y * zoom + 0.5f * h), s.now.glow);
            }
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
            if (plain)
            {
            }
            else if (wagon)
            {
                WorldLight::something(s.now.z);
            }
            else if (stranger)
            {
                WorldLight::stranger(s.now.z, s.now.glow);
            }
            else
            {
                WorldLight::somebody(id, s.now.moves, s.now.z);
                Footprints::begin(id, 0);
            }
            if (!(wagon ? drawWagon(proxy, s, id, x + 0.5f * w, y + 0.5f * h) : drawPerson(proxy, s)) && !g.refused)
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
            if (stranger)
            {
                const StrangerRecord& of = g.world->him;
                const float lit[3] = {of.color[0] * s.now.shown, of.color[1] * s.now.shown, of.color[2] * s.now.shown};
                const float middle = x + 0.5f * w + kAcross * g.flame[0] / zoom, row = y + 0.5f * h + (kToward * g.flame[1] - kUp * s.now.z) / zoom, height = kUp * g.flame[2] / zoom;
                WorldLight::lantern(id * 8, middle, row, height, of.radius, lit);
                halo(proxy, middle, row - height, s.now.shown, false);
            }
            if (g.burns)
            {
                const float size = WorldLight::sizeOf(id) / zoom;
                const float middle = x + 0.5f * w + kAcross * size * g.flame[0], row = y + 0.5f * h + kToward * size * g.flame[1] - kUp * s.now.z / zoom, height = kUp * size * g.flame[2];
                WorldLight::torch(id, middle, row, height);
                halo(proxy, middle, row - height, s.now.shown, true);
                g.burns = false;
            }
            if (!wagon && !stranger && !plain && Footprints::found())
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
                place.sand = WorldLight::sandy(s.now.x, s.now.y);
                Smoke::Mouth mouth;
                if (Footprints::mouth(place, mouth))
                {
                    Smoke::breathes(id, mouth);
                }
                Footprints::end(place, g.sight.cover * Snowfall::takes(s.now.x, s.now.y), Snowfall::painted(s.now.x, s.now.y));
            }
        }
        if (!plain)
        {
            WorldLight::nobody();
        }
    }

    // ---- a frame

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

    // Whoever comes near has his eye: his hood follows the hero, slowly, as far as a neck goes, and lets go of one who walks off or round behind him.
    void turnTo(const World& w, const Caravan::Stranger& him, float passed)
    {
        constexpr float kNear = 330.0f, kFar = 620.0f, kMost = 0.70f, kBehind = 2.0f;       // the world's pixels, those down twice as many; radians
        const float x = static_cast<float>(him.heroX - him.x), y = static_cast<float>(2.0 * (him.heroY - him.y)), far_ = std::hypot(x, y);
        const float side = std::remainder(std::atan2(-y, x) - w.him.faces, kTau);
        const bool cares = him.hero && far_ > 20.0f && far_ < (g.minds > 0.5f ? kFar : kNear) && std::abs(side) < kBehind;
        g.minds = std::clamp(g.minds + (cares ? passed : -passed) / 1.3f, 0.0f, 1.0f);
        if (cares)
        {
            const float to = std::clamp(side, -kMost, kMost);
            g.looks += (to - g.looks) * (g.minds > 0.01f ? 1.0f - std::exp(-2.4f * passed) : 1.0f);
        }
    }

    // Where somebody's head is while it does that, from its feet as it looks to the right: the middle of the whole clip, for what is written over it must not
    // nod along. False: the body has none.
    bool headIn(World& w, const Person& p, const float*& out)
    {
        Clip& c = w.clips[p.clip];
        const CrowdModels::Body& body = w.bodies[p.body].of;
        if (body.marks[CrowdModels::Body::kMarks - 1] == CrowdModels::Body::kNoBone || !c.good)
        {
            return false;
        }
        if (!c.known)
        {
            const size_t columns = body.columns();
            double sum[3] = {};
            for (uint32_t f = 0; f < c.of.frames; ++f)
            {
                for (int k = 0; k < 3; ++k)
                {
                    sum[k] += c.of.poses[f * columns + columns - 1].place[k];
                }
            }
            for (int k = 0; k < 3; ++k)
            {
                c.head[k] = static_cast<float>(sum[k] / c.of.frames) * c.of.unit;
            }
            c.known = true;
        }
        out = c.head;
        return true;
    }

    // Over its head, the frame's pixels. False: nobody knows where that is.
    bool overHead(World& w, const Seen& s, float& x, float& y)
    {
        const Person& p = w.people[s.person];
        const float* head = nullptr;
        if (!headIn(w, p, head))
        {
            return false;
        }
        constexpr float kOver = 15.0f;          // so much higher is the top of a hat
        const float c = p.scale * std::cos(s.now.yaw), n = p.scale * std::sin(s.now.yaw);
        const float aside = c * head[0] - n * head[1], toward = -(n * head[0] + c * head[1]), up = p.scale * (head[2] + kOver) + s.now.z;
        x = static_cast<float>((s.now.x - g.sight.x + kAcross * aside) / g.sight.zoom);
        y = static_cast<float>((s.now.y - g.sight.y - 24.0 + kToward * toward - kUp * up) / g.sight.zoom);
        return true;
    }

    // Who could say something (ui/voices.h): whoever is wholly to be seen and goes about its business.
    void speak(World& w)
    {
        static std::vector<Voices::Somebody> s_there;
        s_there.clear();
        for (const Seen& s : g.seen)
        {
            if (s.person >= kWagons || s.person == w.stranger || s.now.shown < 0.97f || !g.dangers.empty() || g.raid)
            {
                continue;
            }
            const Person& p = w.people[s.person];
            float x = 0.0f, y = 0.0f;
            if (p.trade == 255 || p.flight || !overHead(w, s, x, y))
            {
                continue;
            }
            const float across = x / static_cast<float>(Resolution::width()), down = y / static_cast<float>(Resolution::height());
            s_there.push_back({s.person, p.trade, p.where, x, y, s.now.x, s.now.y, across > 0.08f && across < 0.9f && down > 0.06f && down < 0.78f});
        }
        if (static double s_said = 0.0; Config::debug.voices > 0.0f && std::abs(g.sight.seconds - s_said) > 5.0)
        {
            s_said = g.sight.seconds;
            LOG("Voices: {} seen, {} could speak, {} dangers", g.seen.size(), s_there.size(), g.dangers.size());
        }
        float minutes = 0.0f;
        Voices::Sky sky{g.sight.seconds, g.sight.hour, g.sight.rain, g.sight.snow, g.sight.fog, 0};
        WorldLight::clock(minutes, sky.day);
        Voices::frame(s_there, sky);
    }

    void prepare()
    {
        g.ready = true;
        g.seen.clear();
        g.next = 0;
        g.entry = 0;
        const bool people = Crowd::on();
        Caravan::Wagon comes;
        const bool wagon = Caravan::wagon(comes);
        if (g.rehearsal)
        {
            g.sight = *g.rehearsal;
        }
        else if ((!people && !wagon) || !WorldLight::sight(g.sight))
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
            for (Wagon& a : w.wagons)
            {
                a.mesh = nullptr;
                a.indices = nullptr;
                a.made = false;
                a.paint.surface = nullptr;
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
        const double more = g.everywhere ? 12000.0 : 0.0;
        const double left = g.sight.x - e.left * zoom - more, top = g.sight.y - e.top * zoom + 24.0 - more, right = g.sight.x + (width + e.right) * zoom + more,
            bottom = g.sight.y + (height + e.bottom) * zoom + 24.0 + more;
        const double gone = g.sight.seconds - g.last;
        const float passed = gone > 0.0 && gone < 0.25 ? static_cast<float>(gone) : 0.0f;
        g.last = g.sight.seconds;
        if (gone < 0.0 || gone > 2.0 || g.hour < 0.0f || std::abs(std::remainder(g.sight.hour - g.hour, 24.0f)) > 0.25f)
        {
            g.jumped = g.sight.seconds;
        }
        g.hour = g.sight.hour;
        {
            // The game's clock shows whole seconds, and 24 of them pass in one of ours: too coarse to walk by. So its day goes on by itself, drawn to it.
            const double told = double{g.hour} * kHour, off = std::remainder(told - g.day, double{kDay});
            g.day = g.jumped == g.sight.seconds || std::abs(off) > 4.0 ? told : std::fmod(g.day + passed + off * std::min(0.5 * passed, 1.0) + kDay, double{kDay});
        }
        const bool wet = std::max(g.sight.rain, g.sight.snow) > (g.wet ? 0.06f : 0.12f);
        g.rains += wet && !g.wet;
        g.wet = wet;
        lookOut(g.sight.seconds);
        cObjectManager* const objects = Addr::g_pObjectManager ? cObjectManager::instance() : nullptr;      // the explorer has none
        if (const cObject* const hero = people && objects ? objects->hero() : nullptr)
        {
            g.home.look(view, static_cast<float>(48.0 * (hero->x - hero->y) / 53.66563), static_cast<float>(24.0 * (hero->x + hero->y) / 53.66563), hero->floor, passed);
        }
        else
        {
            g.home.shut();
        }
        const Ways::Rect frame{left, top, right, bottom};
        if (g.away && g.ways.old(g.sight.seconds, 0.5))
        {
            g.ways.make(view, frame, g.dangers, g.sight.seconds);
        }
        g.away = 0;
        constexpr double kSettles = 0.3;        // that long everybody is chosen anew: the first frame knows nothing of the weather
        int may = g.atOnce ? 10000 : 2;
        if (wagon && comes.kind >= 0 && static_cast<size_t>(comes.kind) < w.wagons.size())
        {
            Wagon& a = w.wagons[static_cast<size_t>(comes.kind)];
            constexpr double kShadow = 260.0;       // of the world's pixels: its own may still fall into the picture
            if (comes.x + a.right > left - kShadow && comes.x - a.left < right + kShadow && comes.y + a.below > top && comes.y - a.above < bottom && built(a, may) && comes.shown > 0.02f)
            {
                Moment m;
                m.x = static_cast<float>(comes.x);
                m.y = static_cast<float>(comes.y);
                m.z = heightAt(view, m.x, m.y);
                m.shown = smooth(comes.shown);
                const float stands = m.y + a.front;
                const int column = static_cast<int>(std::floor(0.5f * (m.x / 48.0f + stands / 24.0f))), row = static_cast<int>(std::floor(0.5f * (stands / 24.0f - m.x / 48.0f)));
                g.seen.push_back({kWagons + static_cast<uint32_t>(comes.kind), column + row, column - row, 0, stands, m});
            }
        }
        g.instead = 0;
        Caravan::Stranger him;
        if (w.stranger != kNobody && Caravan::stranger(him))
        {
            const Person& p = w.people[w.stranger];
            const bool there = dressed(w, p, may);
            const Picture& paint = w.pictures[p.picture];
            // While his picture comes in nobody stands there, rather than another one for a moment.
            g.instead = there || (!paint.missing && w.bodies[p.body].good) ? him.id : 0;
            if (there && him.shown > 0.02f && frame.has(him.x, him.y, 200.0, 60.0, 260.0))
            {
                Moment m;
                m.x = static_cast<float>(him.x);
                m.y = static_cast<float>(him.y);
                m.z = heightAt(view, m.x, m.y);
                m.a = g.sight.seconds;
                m.shown = smooth(him.shown);
                m.glow = him.object ? WorldLight::pointedAt(him.object) : 0.0f;
                turnTo(w, him, passed);
                m.looks = g.looks;
                m.minds = smooth(g.minds);
                const int column = static_cast<int>(std::floor(0.5f * (m.x / 48.0f + m.y / 24.0f))), row = static_cast<int>(std::floor(0.5f * (m.y / 24.0f - m.x / 48.0f)));
                g.seen.push_back({w.stranger, column + row, column - row, 0, m.y, m});
            }
        }
        g.passers.swap(g.passing);
        g.passing.clear();
        for (Place& place : w.places)
        {
            if (!people)
            {
                break;
            }
            // The rectangle of tiles is a rhombus on the screen: its corners.
            constexpr double kNear = 900.0;
            const double x0 = 48.0 * (place.left - place.bottom), x1 = 48.0 * (place.right - place.top), y0 = 24.0 * (place.left + place.top), y1 = 24.0 * (place.right + place.bottom);
            if (x1 < left - kNear || x0 > right + kNear || y1 < top - kNear || y0 > bottom + kNear)
            {
                for (uint32_t i = place.first; place.close && i < place.first + place.people; ++i)
                {
                    w.people[i].flight.reset();
                    w.people[i].late = 0.0;
                    settle(w.people[i]);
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
            const bool fresh = g.sight.seconds - std::max(place.since, g.jumped) < kSettles;
            for (uint32_t i = place.first; i < place.first + place.people; ++i)
            {
                Person& p = w.people[i];
                if (!p.good)
                {
                    continue;
                }
                if (fresh)
                {
                    p.flight.reset();
                    p.late = 0.0;
                    p.holds = p.held = 0.0f;
                }
                const bool walks = p.kind == PersonRecord::Walks || p.kind == PersonRecord::Rounds;
                if (walks && p.holds > 0.0f && !p.flight)
                {
                    // It stands, and so does its time. Two that go together have the same.
                    const Person* const mate = p.mate < i ? partner(w, p, passed) : nullptr;
                    p.late = mate ? mate->late : p.late + passed * smooth(p.holds);
                }
                const double time = p.flags & PersonRecord::Daily ? g.day : g.sight.seconds;
                Moment m = momentOf(w, p, time - p.late);
                const auto sees = [&](float x, float y) { return frame.has(x, y, 70.0, 20.0, 150.0); };
                const auto nearly = [&](float x, float y) { return frame.has(x, y, 230.0, 180.0, 310.0); };     // it may meet somebody who is seen
                if ((p.flight || p.late != 0.0) && !sees(m.x, m.y) && (!p.flight || (p.flight->does != Flight::Starts && !sees(p.flight->x, p.flight->y))))
                {
                    // Nobody looks: it is where it would be.
                    if (const Moment would = momentOf(w, p, time); !sees(would.x, would.y))
                    {
                        p.flight.reset();
                        p.late = 0.0;
                        m = would;
                    }
                }
                if (p.flight && p.flight->does == Flight::Hides && p.flight->indoors && !inHours(p))
                {
                    p.flight.reset();       // it is at home, for today
                    p.late = 0.0;
                    p.there = false;
                    continue;
                }
                if (p.flight && p.flight->does != Flight::Starts)
                {
                    g.away += p.flight->indoors && p.flight->does == Flight::Hides ? 0 : 1;
                    const bool shows = flee(w, p, i, m, passed);
                    if (p.flight && nearly(m.x, m.y))
                    {
                        g.passing.push_back(passer(i, p, *p.flight, m));
                    }
                    if (!shows || !sees(m.x, m.y) || !dressed(w, p, may))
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
                if (fresh || !inside || m.shown < 0.02f)
                {
                    p.there = about(p) || (m.home && inHours(p));       // nobody comes out of the ground or is gone all at once; who is at home may stay there
                }
                if (!p.there || !nearly(m.x, m.y) || !dressed(w, p, may))
                {
                    settle(p);
                    p.flight.reset();
                    continue;
                }
                if (walks)
                {
                    yield(w, p, i, m, passed);
                }
                if (m.shown < 0.02f)
                {
                    settle(p);
                    p.flight.reset();
                    see(i, p, m);
                    continue;
                }
                if (!(p.flags & PersonRecord::Stays))
                {
                    aside(w, p, i, m, passed, fresh);
                }
                see(i, p, m);
                if (!inside)
                {
                    p.flight.reset();
                    continue;
                }
                if ((!p.flight || p.flight->why != Flight::Fear) && (g.raid || !g.dangers.empty()) && w.bodies[p.body].flees && m.shown > 0.9f && !m.home &&
                    danger(m.x, m.y) < kSees + 130.0f * chance(i, 1))
                {
                    p.flight = std::make_unique<Flight>();
                    p.flight->wait = 0.05f + 0.6f * chance(i, 2);
                }
                if (!p.flight && w.bodies[p.body].flees && m.shown > 0.9f && !m.home && !about(p) && (p.braves != g.rains || !inHours(p)))
                {
                    // Not all of them at once: some look at the sky first, and the last to go home does so when the others have long gone.
                    p.flight = std::make_unique<Flight>();
                    p.flight->why = inHours(p) ? Flight::Rain : Flight::Home;
                    p.flight->wait = inHours(p) ? 0.4f + 10.0f * chance(i, 7) * chance(i, 7) : 2.0f + 90.0f * chance(i, 7);
                }
                if (p.flight)
                {
                    g.away += p.flight->does != Flight::Starts || p.flight->wait < 1.0f ? 1 : 0;
                    flee(w, p, i, m, passed);
                }
                m.z = heightAt(view, m.x, m.y);
                const float stands = m.y + p.front, u = 0.5f * (m.x / 48.0f + stands / 24.0f), v = 0.5f * (stands / 24.0f - m.x / 48.0f);
                const int column = static_cast<int>(std::floor(u)), row = static_cast<int>(std::floor(v));
                g.seen.push_back({i, column + row, column - row, 0, stands, m});
            }
        }
        if (people && Voices::on())
        {
            speak(w);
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

float Crowd::lit(double x, double y)
{
    if (!g.world || g.world->lamps.empty() || !on())
    {
        return 1.0f;
    }
    for (const StreetLamp& l : g.world->lamps)
    {
        if (std::abs(l.x - x) < 60.0 && std::abs(l.y - y) < 60.0)
        {
            const Place& place = g.world->places[l.place];
            if (place.known && !place.ours)
            {
                return 1.0f;
            }
            const float since = static_cast<float>(std::fmod(g.day - l.on + 2.0 * kDay, double{kDay}));
            return since < l.burns ? smooth(since / 0.9f) : 1.0f - smooth((since - l.burns) / 0.5f);
        }
    }
    return 1.0f;
}

bool Crowd::on()
{
    return GameFiles::adds(Config::render.crowd) && !Config::debug.original;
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

bool Crowd::instead(uint32_t id)
{
    return id && id == g.instead;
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

void Crowd::named(std::vector<Named>& out)
{
    out.clear();
    if (!g.world || g.rehearsal)
    {
        return;
    }
    constexpr uint16_t kListens = 72, kPanics = 77, kWalks = 80, kGoesHome = 85;        // the game's own signs (docs/RE_NOTES.md, "What people do")
    const int language = std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10);
    for (const Seen& s : g.seen)
    {
        if (s.person >= kWagons || s.person == g.world->stranger || s.now.shown < 0.6f)
        {
            continue;
        }
        const Person& p = g.world->people[s.person];
        float x = 0.0f, y = 0.0f;
        if (p.name >= std::size(kNames) || !overHead(*g.world, s, x, y))
        {
            continue;
        }
        const bool walks = std::max(s.now.moves, s.now.g) > 0.5f;
        const uint16_t sign = p.flight && p.flight->does != Flight::Starts ? p.flight->why == Flight::Fear ? kPanics : kGoesHome :
            walks && !(p.how & Person::Always) ? kWalks : (p.how & Person::Converses) && s.now.w < 0.4f ? (p.kind == PersonRecord::Stands ? kListens : uint16_t{0}) : p.does;
        out.push_back({x, y, static_cast<float>(1.0 / g.sight.zoom), kNames[p.name][language], sign});
    }
}

void Crowd::rehearse(double seconds, float hour, float rain, bool everywhere, bool heedless, std::vector<There>& out)
{
    out.clear();
    static WorldLight::Sight s_sight;
    if (seconds < 0.0)
    {
        g.rehearsal = nullptr;
        g.everywhere = false;
        return;
    }
    if (!g.rehearsal)
    {
        s_sight = g.sight;      // of the last frame that was drawn
    }
    if (!s_sight.view || !g.world)
    {
        return;
    }
    s_sight.seconds = seconds;
    s_sight.hour = hour;
    s_sight.rain = rain;
    g.rehearsal = &s_sight;
    g.everywhere = everywhere;
    prepare();
    g.ready = false;
    if (heedless)
    {
        g.passing.clear();
    }
    for (const Seen& s : g.seen)
    {
        if (s.person >= kWagons || s.person == g.world->stranger)
        {
            continue;
        }
        const Person& p = g.world->people[s.person];
        const auto* const view = static_cast<const cWorldView*>(g.sight.view);
        const float u = 0.5f * (s.now.x / 48.0f + s.now.y / 24.0f), v = 0.5f * (s.now.y / 24.0f - s.now.x / 48.0f);
        const Tile* const tile = view->tileAt(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)));
        out.push_back({s.person, s.now.x, s.now.y, s.now.yaw, std::max(s.now.moves, 1.0f - s.now.w), s.now.shown, p.holds, static_cast<float>(p.late), std::hypot(p.asideX, p.asideY), static_cast<uint8_t>(p.kind), p.flags,
            static_cast<uint8_t>(p.flight ? 1 + p.flight->does : 0), !tile ? uint8_t{2} : passable(tile) ? uint8_t{0} : uint8_t{1}});
    }
}

void Crowd::from(const char* people, const char* models)
{
    g.atOnce = g.wanted = true;
    readAll(people, models);
}
