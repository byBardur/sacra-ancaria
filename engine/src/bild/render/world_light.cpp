// The game's world as Ancaria's light needs it (world_light.h). Where things are, in the English exe:
//   the draw lists: five vectors of 24-byte entries at cWorldView +0x96AD0, filled row by row by renderTileRow (0x62AE90) and
//   drawn after the last row; a static object is drawn at its place on the flat map whatever the ground's height there
//   (checked on the map: the places don't follow the heights), so the row of its tile is where it stands;
//   the light object (WorldState, 0x417E70): +0x10 flag 0x20 not the full day, +0x9E0C the hero is in a dungeon, +0x12E54 the
//   night's level 0..255, and the frame's lights: their count +0xFE14, {x, y, radius} from +0xCE14 on, filled by night and in
//   dungeons only, as the lists are drawn. Whether the table is there and where it counts from is checked with
//   every light of a static object that goes into it; if it isn't, only the lamps SacredBild draws itself shine;
//   the clock (0x417560): +0x20 hour, +0x22 minute, +0x24 second;
//   the weather (the same light object): +0x1C drops of rain now (600..1200 in a rain), +0x17C the fog's alpha now (40..80),
//   +0x9154 flakes of snow now;
//   an object of the world (cObject3D): +0x14 bit 0x20000000 under the cursor, +0xF0 the ground's height under it, +0x7C and +0x80 its
//   place in the models' space, by whole units of the world along the way it walks.
#include "world_light.h"
#include "angler.h"
#include "steed_figure.h"
#include "footprints.h"
#include "roofs.h"
#include "device_proxy.h"
#include "frame_hooks.h"
#include "glide.h"
#include "glints.h"
#include "granny_async.h"
#include "ground_mesh.h"
#include "light_pace.h"
#include "world_labels.h"
#include "world_statics.h"
#include "ddrawrhi/ancaria_pack.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/luce.h"
#include "diag/layout_check.h"
#include "display/focus.h"
#include "display/monitor.h"
#include "display/resolution.h"
#include "game/caravan.h"
#include "game/language.h"
#include "render/crowd.h"
#include "render/film_clock.h"
#include "render/mounts.h"
#include "render/panes.h"
#include "render/idlers.h"
#include "render/flights.h"
#include "render/saddle.h"
#include "render/shoal.h"
#include "render/smoke.h"
#include "render/arms.h"
#include "render/brush.h"
#include "render/variety.h"
#include "render/snowfall.h"
#include "render/rain_sound.h"
#include "sound/echo.h"
#include "render/storm.h"
#include "render/filter.h"
#include "render/weather.h"
#include "rhi/rhi.h"
#include "engine/sacred_addr.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"
#include "settings/config/display.h"
#include "settings/config/render.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;
    namespace Luce = DDrawRhi::Luce;
    using DDrawRhi::AncariaPack::Drawing;

    constexpr size_t kLists = 5, kEntryBytes = 24;
    struct List
    {
        const uint8_t* begin;
        const uint8_t* end;
        const uint8_t* capacity;
    };
    static_assert(sizeof(List) == 12);
    const List* lists(const void* view) { return reinterpret_cast<const List*>(static_cast<const uint8_t*>(view) + 0x96AD0); }

    // The draw lists' lengths after a row of tiles was walked, and that row's middle in the frame's pixels.
    struct Row
    {
        uint32_t count[kLists];
        float y;
    };

    // A light at a static object, a drawing of a lantern, both in the frame's pixels.
    struct Found
    {
        uint32_t id;
        float x, y, radius, row, size;
        uint8_t room;       // Luce::Lamp::room
    };
    struct Lantern
    {
        float x, y, width, height, row;
    };
    struct Torch
    {
        uint32_t id;
        float x, row, height;
        float radius = 0.0f, color[3] = {};         // of a lantern
    };

    // A light a drawing gives by itself (AncariaPack::Light), in the target's pixels.
    struct Own
    {
        float x, y, row, radius, red, green, blue;
        uint32_t id;
        uint8_t room;       // Luce::Lamp::room
    };

    // A light of the game's table that is no static object's (the hero, spells, fires): its place in the world, to
    // know it again in the next frame; where it has stood still, since when, and how much of the snow there has melted.
    struct Moving
    {
        float x, y;
        int32_t radius;
        float phase;
        float stillX = 0.0f, stillY = 0.0f;
        double since = 0.0;
        float melted = 0.0f;
        float lit = 1.0f;           // it comes and goes within a few frames, not in one
        float share = 0.0f;         // of its light, among the fires close by; 0: not known yet
        float color[3] = {1.0f, 0.42f, 0.11f};  // of its light: fire, or that of the sparks around it (glints.h)
        bool told = false;          // they were seen
        bool taken = false;         // found again in this frame
    };

    // Where one of them has burned for long: a campfire, known again when the hero comes back.
    struct Fire
    {
        float x, y;
    };

    struct State
    {
        bool hooked = false;        // the models come by here
        bool on = false;            // installed
        bool asked = false;         // this frame is to be drawn for the light
        bool active = false;        // ... and is
        bool plain = false;         // it is not, but known where it lies (WorldLight::plain)
        const cWorldView* view = nullptr;
        WorldLight::Edges edges;
        float zoom = 1.0f, scale = 1.0f;
        float shiftX = 0.0f, shiftY = 0.0f;     // GroundMesh's: the ground's part of a unit when zoomed
        bool haveOrigin = false;
        bool placed = false;                    // placeCamera ran
        double worldX = 0.0, worldY = 0.0;      // the view's corner in the world's pixels
        float rowY = 0.0f;
        std::vector<Row> rows;
        std::vector<Found> lights;
        std::vector<Lantern> lanterns;
        std::vector<Torch> torches;
        std::vector<Luce::Cast> casts;          // the trees' shadows (casts())
        std::vector<Own> own;

        // The game's table of lights.
        bool tableWrong = false, tableTold = false, offsetKnown = false;
        double tableAgain = 0.0;                        // when it is looked at again
        bool offsetNow = false, offsetBad = false;      // of this frame: its offset is known; its lights don't agree on it
        uint32_t wrongFrames = 0;
        int32_t countBefore = 0;
        float offsetX = 0.0f, offsetY = 0.0f;   // what the table's places have over the draw lists'
        std::vector<int32_t> fromStatics;
        std::vector<std::string> tableLights;   // the others, for the log
        std::vector<Moving> moving, before;
        struct
        {
            uint32_t id = 0;
            bool under = false;
            float times = 0.0f;         // how many times as wide as the least the game gives; 0: not seen yet
        } hero;
        std::vector<Fire> fires;
        uint32_t phases = 0;
        double meltedAt = 0.0;

        // The models.
        float ground = 0.0f, glow = 0.0f, besideX = 0.0f, besideY = 0.0f;
        bool walks = false;
        DDrawRhi::Device::Look look = DDrawRhi::Device::kPlainLook;
        uint32_t modelsLogged = 0;
        bool underIce = false;
        bool eyeKnown = false;                  // of this frame: from the models' space to the frame's pixels
        float eye[2][4] = {};

        // The hour shown: a script's leap (a night's sleep) runs by quickly instead of jumping.
        double lastFrame = -100.0;
        double motionFrom = 0.0;                // motionSeconds
        float hour = 12.0f;

        // The weather: how wet the world is, and whether the last world was lit here (then the rain and the fog are drawn here).
        float wet = 0.0f;
        double wetHeld = -1.0;
        bool shown = false;
        bool blows = false;         // a wind bends the plants of this frame
        int day = 0;
        double minute = -1e9;       // of the game's calendar, in the last frame (calendarNow)
        double slips = 0.0, drift = 0.0, fell = 0.0;        // Luce::View's
        float windBefore = 0.0f, clockBefore = 0.0f;

        bool logged = false, dungeonLogged = false, eyeLogged = false;
        DWORD nextLog = 0;
        Luce::View light;
    } g;

    uintptr_t g_clock = 0;
    // Its bytes are Sacred Gear's (gear_sigs.inc, "gameClock"); a build without them keeps the hour the night's level tells.
    const Sig::Entry kOwnSigs[] = {
        {"the game's clock (Luce)", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 57 33 FF 3B C7 75 75",
            0, Sig::Take::Match, &g_clock},
    };

    const uint8_t* lightObject()
    {
        return reinterpret_cast<const uint8_t*>(WorldState::instance());
    }

    double g_held = -1.0;       // holdClock
    bool g_readWalls = false;   // readWalls

    double secondsNow()
    {
        if (g_held >= 0.0)
        {
            return g_held;
        }
        static const auto [frequency, start] = [] {
            LARGE_INTEGER f, s;
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&s);
            return std::pair{f.QuadPart, s.QuadPart};
        }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(FilmClock::counter(t.QuadPart) - start) / static_cast<double>(frequency);
    }

    // The seconds the water, the mist and the flames move by. The card counts them in floats, so they can't go on for ever, and where they begin anew everything leaps:
    // after half an hour as soon as the world has been out of sight for half a second (a map, a page, a loading screen), after eight hours in any case.
    float motionSeconds(double now)
    {
        if (g_held >= 0.0)
        {
            return static_cast<float>(std::fmod(g_held, 7200.0));
        }
        const double lasts = now - g.motionFrom;
        if (lasts > 8.0 * 3600.0 || (lasts > 1800.0 && now - g.lastFrame > 0.5))
        {
            g.motionFrom = now;
        }
        return static_cast<float>(now - g.motionFrom);
    }

    int days(int year, int month, int day)
    {
        year -= month < 3 ? 1 : 0;
        return 365 * year + year / 4 - year / 100 + year / 400 + ((month + 9) % 12 * 306 + 5) / 10 + day;
    }

    // The game's clock in minutes, and its day counted from the first of a new game (14 February 1370); false: not found, or
    // nothing sensible there.
    bool readClock(float& minutes, int& day)
    {
        if (!g_clock)
        {
            return false;
        }
        uint16_t time[3] = {}, date[2] = {};
        int32_t year = 0;
        __try
        {
            const uint8_t* object = reinterpret_cast<const uint8_t*(__cdecl*)()>(g_clock)();
            if (!object)
            {
                return false;
            }
            std::memcpy(time, object + 0x20, sizeof(time));
            std::memcpy(date, object + 0x1C, sizeof(date));
            std::memcpy(&year, object + 0x18, sizeof(year));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
        if (time[0] > 23 || time[1] > 59 || time[2] > 59)
        {
            return false;
        }
        minutes = time[0] * 60.0f + time[1] + time[2] / 60.0f;
        day = year > 0 && year < 10000 && date[0] <= 12 && date[1] <= 31 ? days(year, date[0], date[1]) - days(1370, 2, 14) : 0;
        return true;
    }

    // The night's level the game gives a minute of the day.
    float nightLevel(float minutes)
    {
        if (minutes < 200.0f || minutes >= 1340.0f) return 255.0f;
        if (minutes < 320.0f) return (320.0f - minutes) * 2.125f;
        if (minutes >= 1220.0f) return (minutes - 1220.0f) * 2.125f;
        return 0.0f;
    }

    // [Debug] Hour, and as far as HourRuns has brought it since: by whole seconds, as the game's clock.
    double g_hourBegan = -1.0;
    float hourAsked()
    {
        if (Config::debug.hourRuns <= 0.0f)
        {
            return Config::debug.hour;
        }
        g_hourBegan = g_hourBegan < 0.0 ? secondsNow() : g_hourBegan;
        return static_cast<float>(std::fmod(Config::debug.hour + std::floor((secondsNow() - g_hourBegan) * Config::debug.hourRuns * 24.0) / 3600.0, 24.0));
    }

    // The hour the frame is lit for: the clock's, unless a script set the night's level to something else.
    float hourNow(const uint8_t* light)
    {
        float minutes = 750.0f;
        const bool clock = readClock(minutes, g.day);
        g.day = Config::debug.day >= 0 ? Config::debug.day : g.day;
        if (Config::debug.hour >= 0.0f)
        {
            return hourAsked();
        }
        const float level = light[0x10] & 0x20 ? static_cast<float>(std::clamp(*reinterpret_cast<const int32_t*>(light + 0x12E54), 0, 255)) : 0.0f;
        if (clock && std::abs(nightLevel(minutes) - level) <= 24.0f)
        {
            return minutes / 60.0f;
        }
        return level <= 0.0f ? 12.5f : level >= 255.0f ? 0.0f : (1220.0f + level / 2.125f) / 60.0f;
    }

    // The minute of the game's calendar, from the midnight before a new game on. True: it is another one than a frame later, so a game was loaded or a
    // script sent the clock on. One of them lasts 2.5 seconds, and a pause, however long, doesn't move it.
    bool calendarNow(float hour)
    {
        float minutes = hour * 60.0f;
        int day = 0;
        if (Config::debug.hour < 0.0f)
        {
            readClock(minutes, day);        // the hour shown may come from the night's level
        }
        const double minute = g.day * 1440.0 + minutes, gone = minute - g.minute;
        g.minute = minute;
        return !(gone > -1.0 && gone < 10.0);
    }

    int32_t tableCount(const uint8_t* light) { return *reinterpret_cast<const int32_t*>(light + 0xFE14); }
    const int32_t* tableEntry(const uint8_t* light, int32_t i) { return reinterpret_cast<const int32_t*>(light + 0xCE14) + i * 3; }
    bool tableFilled(const uint8_t* light) { return (light[0x10] & 0x20) || light[0x9E0C]; }

    // One of the numbers the game keeps of its weather, 0..1; `most`: as large as it gets.
    // How much of their light the lamps give for what [Render] Lamps says. The picture shows a light of half the strength at more than six tenths of what it
    // showed before; what is set is what is seen.
    float lampsShine() { return std::pow(0.01f * static_cast<float>(Config::render.lamps), 1.4f); }

    float skyNow(const uint8_t* light, size_t at, float most)
    {
        const int32_t whole = *reinterpret_cast<const int32_t*>(light + at);
        const float real = *reinterpret_cast<const float*>(light + at);
        const float x = whole > 0 && whole <= 100000 ? static_cast<float>(whole) : real > 0.5f && real <= 100000.0f ? real : 0.0f;
        return std::min(x / most, 1.0f);
    }

    // Whoever walks, drawn between the game's whole steps (glide.h), and the camera with the one it follows.
    struct Walk
    {
        Glide::Walker walker;
        const void* object = nullptr;
        uint32_t frame = 0;                     // the last one it was in
        double walked = 0.0;                    // the animations' clock then
        double ground = 0.0;                    // how high the ground under it is, without its kinks
        float x = 0.0f, y = 0.0f;               // how far beside the game's place it is drawn, target pixels
    };

    struct Walks
    {
        bool on = false;                        // this frame's are made even
        std::unordered_map<uint32_t, Walk> all; // by the objects' ids
        Glide::Clock clock;
        uint32_t frame = 0;
        double walked = 0.0, now = 0.0, mean = 0.0;     // the animations' clock, ours, the seconds of a frame
        double late = 0.0;                      // Glide::Clock::behind
        uint32_t followed = 0, rider = 0;       // the camera's; the hero on it
        Glide::Look lookX, lookY;
        int32_t aimX = 0, aimY = 0;             // where the game's camera is about to go, before the map's marks hold it
        float shiftX = 0.0f, shiftY = 0.0f;     // how far beside the game's place the world is drawn, target pixels
        float restX = 0.0f, restY = 0.0f;       // what whole ones left of it
        double seenX = 0.0, seenY = 0.0, going = 0.0;   // where the picture's corner was in the last frame, target pixels; since when the view goes on, 0..1
        float glides = 0.0f;                    // ... and how much of the rest the finished picture is moved by (Luce::aside)
        double heldX = 0.0, heldY = 0.0;        // holdCamera
        double fromX = 0.0, fromY = 0.0;        // the picture's corner, seen from the game's camera
        float zoom = 0.0f;                      // the last frame's,
        double rests = 1.0;                     // and for how many seconds it has been that
        WorldLight::Stroll stroll;
    } g_walks;

    struct Pan
    {
        double from[2] = {}, to[2] = {}, at[2] = {};    // the world's pixels
        double time = 0.0, seconds = 0.0;
        bool on = false;

        void go(double passed)
        {
            time += passed;
            const double t = seconds > 0.0 ? std::clamp(time / seconds, 0.0, 1.0) : 1.0;
            // As fast all the way but for its ends, a fifth of it each.
            constexpr double kEnds = 0.2;
            const auto ramp = [](double u) { return u * u * u * (1.0 - 0.5 * u); };     // the way of a speed that grows as 3u^2 - 2u^3
            const double whole = 1.0 - kEnds, way = (t < kEnds ? kEnds * ramp(t / kEnds) : t > 1.0 - kEnds ? whole - kEnds * ramp((1.0 - t) / kEnds) : t - 0.5 * kEnds) / whole;
            for (int k = 0; k < 2; ++k)
            {
                at[k] = from[k] + (to[k] - from[k]) * way;
            }
            on = t < 1.0 || to[0] != 0.0 || to[1] != 0.0;
        }
    } g_pan;

    bool g_alone = false;       // WorldLight::alone

    // The models' space in pixels of the game's art: across, down the screen on the ground; a unit of the world in them.
    constexpr double kAcross = 1024.0 / 534.0, kDown = 1.92 * 0.4472135955, kRises = 1.92 * 0.894427191, kUnitX = 1.2649110641, kUnitY = 0.6324555320;

    struct Stands
    {
        uint32_t id = 0;
        Glide::Point at;                        // in units of the world, across and down
        double ground = 0.0;                    // the height of the ground under it, in the models' units
    };

    bool stands(const void* object, Stands& s)
    {
        __try
        {
            const auto* o = static_cast<const uint8_t*>(object);
            s.id = *reinterpret_cast<const uint32_t*>(o + 0x0C);
            const float x = *reinterpret_cast<const float*>(o + 0x7C), y = *reinterpret_cast<const float*>(o + 0x80);
            if (!s.id || s.id & 0x80000000u || !(std::abs(x) < 1e7f) || !(std::abs(y) < 1e7f))
            {
                return false;
            }
            s.at.x = x * (kAcross / kUnitX);
            s.at.y = y * (kDown / kUnitY);
            const float under = *reinterpret_cast<const float*>(o + 0xF0);
            s.ground = std::abs(under) < 2000.0f ? under : 0.0;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return false;
        }
    }

    // The object's walk, gone on by this frame's time when it is the first to ask; null: it has none.
    Walk* walkOf(const void* object)
    {
        Stands s;
        if (!g_walks.on || !object || !stands(object, s))
        {
            return nullptr;
        }
        Walk& w = g_walks.all[s.id];
        if (w.frame == g_walks.frame)
        {
            return &w;
        }
        if (w.object != object || g_walks.frame - w.frame > 30)
        {
            w.walker.forget();
        }
        const bool known = w.walker.known();
        const double passed = std::max(g_walks.walked - w.walked, 0.0);
        w.walker.step(s.at, g_walks.walked - w.walked);
        w.ground = known && std::abs(s.ground - w.ground) < 40.0 ? w.ground + (s.ground - w.ground) * (1.0 - std::exp(-passed / 0.05)) : s.ground;
        w.object = object;
        w.frame = g_walks.frame;
        w.walked = g_walks.walked;
        const double art = static_cast<double>(g.scale) / g.zoom;
        const Glide::Point beside = w.walker.beside(g_walks.late);
        w.x = static_cast<float>(beside.x * kUnitX * art);
        w.y = static_cast<float>(beside.y * kUnitY * art);
        return &w;
    }

    // Whom the camera follows, and the hero when that is what the hero rides.
    const void* followed(uint32_t& rider)
    {
        rider = 0;
        cEngine* engine = FrameHooks::engine();
        cObjectManager* objects = engine && Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
        if (!objects || !engine->controlled)
        {
            return nullptr;
        }
        const cObject* object = objects->object(engine->controlled);
        const cObject* hero = object ? objects->hero() : nullptr;
        if (hero && hero->id != engine->controlled)
        {
            rider = hero->id;
        }
        return object;
    }

    // The hero, what the hero rides, or something one of the two bears.
    bool leftOut(const cObject* object)
    {
        cObjectManager* objects = g_alone && Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
        const cObject* hero = objects ? objects->hero() : nullptr;
        if (!hero)
        {
            return false;
        }
        const auto* o = reinterpret_cast<const uint8_t*>(object);
        const uint32_t by = *reinterpret_cast<const uint32_t*>(o + 0x14) & 0x400 ? *reinterpret_cast<const uint32_t*>(o + 0x2C) : 0;       // ENG 00449920
        const cEngine* engine = FrameHooks::engine();
        const uint32_t rides = engine ? engine->controlled : 0;
        return object->id == hero->id || object->id == rides || (by && (by == hero->id || by == rides || by == reinterpret_cast<uintptr_t>(hero)));
    }

    struct Aside
    {
        float x = 0.0f, y = 0.0f;
        bool walks = false;
    };

    // How far beside the whole pixels the world is drawn on somebody is who walks that much, 0..1. Whoever walks is drawn where it is; who stands is with
    // the world, which is shown where it is only in the end (Luce::aside).
    Aside asideOf(float moves)
    {
        const bool walks = moves > 0.02f;
        const float much = moves * (1.0f - g_walks.glides) + (walks ? g_walks.glides : 0.0f);
        return {g_walks.restX * much, g_walks.restY * much, walks};
    }

    // The guide's pan, by the game's own scroll. At rest on whom it follows the game's camera takes none (ENG 00624FC0 goes home when nothing would
    // change, and the scroll is added after that): so it is put where the scroll will hold it. The view goes to its target when that is new (bit 0x800
    // of what is at 0x10 is clear).
    void pans(const cWorldView* view, double gone, double heroX, double heroY)
    {
        g_pan.go(std::clamp(gone, 0.0, 0.1));
        auto* const moved = const_cast<cWorldView*>(view);
        moved->scrollX = static_cast<int32_t>(std::lround(g_pan.at[0] / (2.0 * view->zoom)));
        moved->scrollY = static_cast<int32_t>(std::lround(g_pan.at[1] / (2.0 * view->zoom)));
        moved->targetX = static_cast<int32_t>(std::lround(heroX + g_pan.at[0]));
        moved->targetY = static_cast<int32_t>(std::lround(heroY + g_pan.at[1]));
        if (moved->targetX != moved->cameraX || moved->targetY != moved->cameraY)
        {
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(moved) + 0x10) &= ~0x800u;
        }
    }

    // Before anything of the world is drawn: how far beside the game's camera this frame looks. `corner`: the place in the world of the
    // picture's, if it is known already.
    void placeCamera(const cWorldView* view, const double* corner, DDrawRhi::Device* device)
    {
        Walks& w = g_walks;
        ++w.frame;
        w.shiftX = w.shiftY = w.restX = w.restY = 0.0f;
        const double art = static_cast<double>(g.scale) / g.zoom;
        double x = w.heldX, y = w.heldY;        // the world's pixels
        const double now = secondsNow(), walked = GrannyAsync::advanced();
        w.stroll = {static_cast<double>(view->cameraX), static_cast<double>(view->cameraY)};
        w.stroll.now = now;
        w.stroll.walked = walked;
        w.on = Config::render.smoothWalk;
        float moves = 1.0f;
        const double gone = now - w.now;
        w.now = now;
        w.rests = g.zoom == w.zoom ? w.rests + std::clamp(gone, 0.0, 0.1) : w.zoom > 0.0f ? 0.0 : 1.0;
        w.zoom = g.zoom;
        if (corner)
        {
            w.fromX = corner[0] - w.stroll.cameraX;
            w.fromY = corner[1] - w.stroll.cameraY;
        }
        if (w.on)
        {
            const FrameHooks::Held held = FrameHooks::held();
            w.mean += (std::clamp(gone, 0.0, 0.1) - w.mean) * 0.1;
            w.walked = walked >= 0.0 ? walked : now;
            w.late = w.clock.behind(now, w.walked, held.refreshes, held.hz);
            const void* object = followed(w.rider);
            Walk* k = object ? walkOf(object) : nullptr;
            const uint32_t before = w.followed;
            w.followed = k ? static_cast<const cObject*>(object)->id : 0;
            if (w.followed != before)
            {
                w.lookX.other();
                w.lookY.other();
            }
            if (k)
            {
                // The game's camera comes half of the way nearer at every step (ENG 00610380) to where whom it follows stands, the height of the ground there
                // in it (0044D820), and at every step the scroll is added (00624FC0): at rest that is there twice. It is on whole pixels, and where the hero
                // was a moment ago. Without the height the light let go of the hero on every hill and caught it again behind: the world shook (27/12/2026).
                const Glide::Point at = k->walker.place(w.late);
                const double near_ = 8.0 + 2.5 * k->walker.speed() * kUnitX * w.mean;
                double aside[2] = {2.0 * view->scrollX * g.zoom, 2.0 * view->scrollY * g.zoom};
                if (g_pan.on)
                {
                    std::copy_n(g_pan.at, 2, aside);
                }
                const double goalX = at.x * kUnitX + aside[0], goalY = at.y * kUnitY - k->ground * kRises + aside[1];
                x += w.lookX.step(view->cameraX, goalX, near_, std::abs(view->cameraX - w.aimX) > 1, gone) - view->cameraX;
                y += w.lookY.step(view->cameraY, goalY, near_, std::abs(view->cameraY - w.aimY) > 1, gone) - view->cameraY;
                const Glide::Point beside = k->walker.beside(w.late);
                w.stroll.heroX = (at.x - beside.x) * kUnitX;
                w.stroll.heroY = (at.y - beside.y) * kUnitY;
                w.stroll.drawnX = at.x * kUnitX;
                w.stroll.drawnY = at.y * kUnitY;
                moves = static_cast<float>(k->walker.moves());
            }
            else
            {
                w.lookX.forget();
                w.lookY.forget();
            }
            if (w.frame % 2048 == 0)
            {
                std::erase_if(w.all, [&w](const auto& one) { return w.frame - one.second.frame > 4096; });
            }
        }
        // The ground goes by whole target pixels, so what the light puts together from many frames (luce.hlsl's Accumula) lies on the same
        // ones in all of them, and stays as sharp as when nothing moves: brought over by a part of a pixel at every frame it is a blur
        // after twenty. Who walks is where it is. While the zoom changes, and a moment after, the ground is free of them too.
        // Pixels as they are shown: where the world is drawn smaller (LuceSize), a part of one of its own.
        const double most = 80.0, exactX = std::clamp(-x * art, -most, most), exactY = std::clamp(-y * art, -most, most);
        const double settles = std::clamp(1.0 - w.rests / 0.2, 0.0, 1.0), free = Luce::free() * settles * settles * (3.0 - 2.0 * settles);
        const double seenX = (w.stroll.cameraX + w.fromX) * art, seenY = (w.stroll.cameraY + w.fromY) * art;
        const double pixel = std::min(static_cast<double>(g.scale), 1.0);
        const double wholeX = seenX - pixel * std::round((seenX - exactX) / pixel), wholeY = seenY - pixel * std::round((seenY - exactY) / pixel);
        w.shiftX = static_cast<float>(wholeX + (exactX - wholeX) * free);
        w.shiftY = static_cast<float>(wholeY + (exactY - wholeY) * free);
        w.restX = static_cast<float>(exactX) - w.shiftX;
        w.restY = static_cast<float>(exactY) - w.shiftY;
        // While the view goes on the finished picture is moved by that rest: on whole pixels alone the world went one, one, none, and shook (28/12/2026), the more
        // the farther away it was seen. When the view rests it is on whole ones again, as sharp as it is drawn.
        const bool goes = w.on && std::hypot(seenX - exactX - w.seenX, seenY - exactY - w.seenY) > pixel * std::max(gone, 1e-4);     // a pixel a second
        const bool anew = gone < 0.0 || gone > 0.25;    // the first frame of a place
        w.seenX = seenX - exactX;
        w.seenY = seenY - exactY;
        w.going = anew ? 0.0 : std::clamp(w.going + (goes ? 10.0 : -4.0) * gone, 0.0, 1.0);
        w.glides = static_cast<float>(w.going * w.going * (3.0 - 2.0 * w.going));
        Luce::aside(static_cast<float>(w.glides * w.restX / pixel), static_cast<float>(w.glides * w.restY / pixel), w.glides);
        w.stroll.shownX = w.stroll.cameraX - (w.shiftX + w.glides * w.restX) / art;
        w.stroll.shownY = w.stroll.cameraY - (w.shiftY + w.glides * w.restY) / art;
        const Aside aside = asideOf(moves);     // on the screen: whoever walks isn't moved with the world in the end
        w.stroll.drawnX += (aside.x - (aside.walks ? w.glides * w.restX : 0.0f)) / art;
        w.stroll.drawnY += (aside.y - (aside.walks ? w.glides * w.restY : 0.0f)) / art;
        const double at[2] = {corner ? corner[0] * art - w.shiftX : 0.0, corner ? corner[1] * art - w.shiftY : 0.0};        // the picture's corner, as endFrame() has it
        device->shiftWorld(w.shiftX, w.shiftY, corner ? at : nullptr);
    }

    DDrawRhi::Device* deviceNow()
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        return proxy ? DDrawRhi::Device::from(proxy->real()) : nullptr;
    }

    void model(float ground, float glow, float x = 0.0f, float y = 0.0f, const DDrawRhi::Device::Look& look = DDrawRhi::Device::kPlainLook, bool walks = false)
    {
        if (ground == g.ground && glow == g.glow && x == g.besideX && y == g.besideY && look == g.look && walks == g.walks)
        {
            return;
        }
        DeviceProxy* proxy = DeviceProxy::instance();
        DDrawRhi::Device* device = proxy ? DDrawRhi::Device::from(proxy->real()) : nullptr;
        if (!device)
        {
            return;
        }
        proxy->syncBatch();     // the models before this one keep theirs
        device->setModel(ground, glow, x, y, look, walks);
        g.ground = ground;
        g.glow = glow;
        g.besideX = x;
        g.besideY = y;
        g.look = look;
        g.walks = walks;
    }

    // What is drawn from here on swims under the water's surface (Device::setSunk).
    void sunk(bool on)
    {
        DeviceProxy* proxy = DeviceProxy::instance();
        if (DDrawRhi::Device* device = proxy ? DDrawRhi::Device::from(proxy->real()) : nullptr)
        {
            proxy->syncBatch();
            device->setSunk(on);
        }
    }

    // [Render] Eyes: how bright the eyes the game has painted burning (shaders/eyes.hlsl) are now, 0..31. In the dark, as the game's night
    // falls, and not while they blink: everyone does in a time of its own. Veins of embers breathe instead (ff.hlsl's embersGlow).
    uint32_t eyesNow(uint32_t id, bool embers)
    {
        const float dark = !Config::render.eyes ? 0.0f : g.light.dungeon ? 0.8f : nightLevel(g.hour * 60.0f) / 255.0f;
        if (!(dark > 0.0f))
        {
            return 0;
        }
        if (embers)
        {
            constexpr uint32_t kEmbers = 63 * 32;      // the line of eyes.hlsl that stands for them
            const double breath = 0.8 + 0.2 * std::sin(6.283185 * std::fmod(secondsNow() / 4.2 + id * 0.618, 1.0));
            return kEmbers + static_cast<uint32_t>(std::lround(31.0 * dark * breath));
        }
        const double span = 3.0 + 5.0 * std::fmod(id * 0.6180339887, 1.0), since = std::fmod(secondsNow() + id * 1.7, span);
        const double open = since < 0.16 ? std::abs(since / 0.08 - 1.0) : 1.0;
        return static_cast<uint32_t>(std::lround(31.0 * dark * open));
    }

    // ff.hlsl's `veste`: the shade in whole 64ths and how much snow stays on it (sixths; 7: it lies there as on what is painted), the size (on it
    // four times how bright the eyes are), and the spot of the ground it stands on.
    DDrawRhi::Device::Look dressed(const Variety::Look& look, uint32_t eyes, float x, float y)
    {
        const auto part = [](float of, float steps, float most) { return static_cast<uint32_t>(std::clamp(std::round(of * steps), 0.0f, most)); };
        const uint32_t shade = part(look.red, 64.0f, 127.0f) | part(look.green, 64.0f, 127.0f) << 7 | part(look.blue, 64.0f, 127.0f) << 14 |
            (look.still ? 7u : part(look.powder, 6.0f, 6.0f)) << 21;
        return {static_cast<float>(shade), look.scale + 4.0f * static_cast<float>(eyes), x, y};
    }

    decltype(Addr::cObject3D_drawModel)::Ptr g_origDrawModel = nullptr;
    decltype(Addr::groundColor)::Ptr g_origGroundColor = nullptr;

    // [Render] Aura. Who wears enough that resists an element (blows, fire, magic, poison: these bits of drawModel's flags, in this order) has
    // the game run a texture over the whole model, once for each. Without the bits it doesn't; what the shader draws instead (ff.hlsl, aura)
    // rides on the model's glow, twice it: which of them, 4 bits, and where in its eight seconds it is, 10 bits.
    constexpr uint32_t kResists = 0x7800;

    float aura(const cObject* object, uint32_t& flags)
    {
        if (Config::debug.aura)
        {
            cObjectManager* objects = Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
            const cObject* hero = objects ? objects->hero() : nullptr;
            flags |= hero && hero->id == object->id ? static_cast<uint32_t>(Config::debug.aura) << 11 & kResists : 0;
        }
        const uint32_t which = (flags & kResists) >> 11;
        if (!which || !Config::render.aura)
        {
            return 0.0f;
        }
        flags &= ~kResists;
        const uint32_t when = static_cast<uint32_t>(std::fmod(secondsNow(), 8.0) * 128.0) & 1023;
        return 2.0f * static_cast<float>(which | when << 4);
    }

    // [Render] Blades: a weapon that holds an element shines (ff.hlsl, bladeShines). Which (1-6) and where in its 256 seconds it is ride on the glow, where the aura of
    // whoever wears it would: the weapon is a thing of its own, and has none.
    float blade(int which)
    {
        return which > 0 ? 2.0f * static_cast<float>(which << 14 | (static_cast<uint32_t>(std::fmod(secondsNow(), 256.0) * 64.0) & 0x3FFF)) : 0.0f;
    }

    // The battle mage's gust and his whirlwind lift the ground he stands on: the game knows a color for each kind of it, and nothing of the snow of ours
    // that lies there. As much of that as there is it lifts too, in the color the game has for its own.
    uint32_t __fastcall hookGroundColor(void* self, void* edx, uint32_t nature)
    {
        const uint32_t ground = g_origGroundColor(self, edx, nature), snow = g_origGroundColor(self, edx, 0x20);
        cObjectManager* objects = g.shown && Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
        const cObject* hero = objects ? objects->hero() : nullptr;
        if (!hero || !(g.light.cover > 0.0f))
        {
            Flights::rises(ground, Flights::dustOf(nature));
            return ground;
        }
        const double column = hero->x / 53.66563, row = hero->y / 53.66563, x = 48.0 * (column - row), y = 24.0 * (column + row);
        const float lies = WorldLight::underRoof(x, y) ? 0.0f : g.light.cover * Snowfall::takes(static_cast<float>(x), static_cast<float>(y));
        const uint32_t part = static_cast<uint32_t>(256.0f * std::clamp(1.25f * lies, 0.0f, 1.0f));
        const auto snowed = [snow, part](uint32_t of)
        {
            const auto mix = [of, snow, part](int at) { return (((of >> at & 255) * (256 - part) + (snow >> at & 255) * part) >> 8) << at; };
            return (of & 0xFF000000) | mix(16) | mix(8) | mix(0);
        };
        const uint32_t made = snowed(ground);
        Flights::rises(made, snowed(Flights::dustOf(nature)));
        return made;
    }

    // The object stands on a pond the snow has frozen over (the shader's imbiancaTerra does so from the shore on, at half its snow).
    bool onIce(const void* object)
    {
        if (!(g.light.cover > 0.55f))
        {
            return false;
        }
        constexpr double kTile = 53.66563;      // the world's units a tile (ENG 006224E0)
        const auto* o = static_cast<const cObject*>(object);
        const double column = o->x / kTile, row = o->y / kTile;
        if (!(column >= 0.0) || !(row >= 0.0) || column >= 6400.0 || row >= 6400.0 ||
            WorldLight::stillWater(static_cast<int>(column), static_cast<int>(row)) >= 0.5f)
        {
            return false;
        }
        return g.light.cover * Snowfall::takes(static_cast<float>(48.0 * (column - row)), static_cast<float>(24.0 * (column + row))) > 0.55f;
    }

    // Where the hero stands, in the world's pixels from the middle of the picture: the place the game takes for the hero's light (0x41B200).
    struct Feet
    {
        uint32_t id = 0;            // 0: no hero, or it is not known where the picture is
        bool twice = false;         // one of the two heroes whose light is twice as wide under the sky
        float x = 0.0f, y = 0.0f;
    };

    Feet heroFeet()
    {
        constexpr double kTile = 53.66563;
        cObjectManager* objects = FrameHooks::engine() && Addr::g_pObjectManager.address ? cObjectManager::instance() : nullptr;
        const cObject* hero = objects ? objects->hero() : nullptr;
        double x = 0.0, y = 0.0, zoom = 1.0;
        if (!hero || !WorldLight::middle(x, y, zoom))
        {
            return {};
        }
        const double column = hero->x / kTile, row = hero->y / kTile;
        return {hero->id, hero->type == 5 || hero->type == 7, static_cast<float>(48.0 * (column - row) - x), static_cast<float>(24.0 * (column + row) - y - 24.5)};
    }

    // The light of a spell takes the color of the sparks around it, as strong as a fire's. Where they are no more it goes back to a fire's, slowly.
    void dye(Moving& at, float x, float y, float unit, float passed)
    {
        constexpr float kFire[3] = {1.0f, 0.42f, 0.11f};
        float seen[3], color[3];
        const bool now = Glints::around(x, y, unit, seen);
        if (!now && !at.told)
        {
            return;
        }
        if (now)
        {
            // A flame's picture is paler than the light it throws; the exponent makes the one out of the other, and any color richer.
            for (int i = 0; i < 3; ++i)
            {
                color[i] = std::pow(seen[i], 1.9f);
            }
            const float bright = 0.2126f * color[0] + 0.7152f * color[1] + 0.0722f * color[2], as = std::clamp(0.52f / bright, 0.62f, 1.25f);
            for (float& c : color)
            {
                c *= as;
            }
        }
        const float k = now && !at.told ? 1.0f : 1.0f - std::exp(-passed / (now ? 0.15f : 1.5f));
        for (int i = 0; i < 3; ++i)
        {
            at.color[i] += ((now ? color[i] : kFire[i]) - at.color[i]) * k;
        }
        at.told = true;
    }

    // The game's camera on its models, as the frame's pixels: x and y of a point are eye[..] times (x, y, z, 1). It looks straight along one
    // direction, so this holds for all of them.
    bool eye(IDirect3DDevice7* device)
    {
        if (g.eyeKnown)
        {
            return true;
        }
        D3DMATRIX view, projection;
        if (FAILED(device->GetTransform(D3DTRANSFORMSTATE_VIEW, &view)) || FAILED(device->GetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection)))
        {
            return false;
        }
        const float (*v)[4] = reinterpret_cast<const float (*)[4]>(&view);
        const float (*p)[4] = reinterpret_cast<const float (*)[4]>(&projection);
        const float half[2] = {0.5f * Resolution::width(), -0.5f * Resolution::height()};
        float w = 0.0f;
        for (int row = 0; row < 4; ++row)
        {
            for (int axis = 0; axis < 2; ++axis)
            {
                g.eye[axis][row] = half[axis] * (v[row][0] * p[0][axis] + v[row][1] * p[1][axis] + v[row][2] * p[2][axis] + v[row][3] * p[3][axis]);
            }
            w = v[row][0] * p[0][3] + v[row][1] * p[1][3] + v[row][2] * p[2][3] + v[row][3] * p[3][3];
        }
        if (!(std::abs(w) > 1e-6f))
        {
            return false;
        }
        for (int axis = 0; axis < 2; ++axis)
        {
            for (int row = 0; row < 4; ++row)
            {
                g.eye[axis][row] /= w;
            }
            g.eye[axis][3] += std::abs(half[axis]);
        }
        g.eyeKnown = true;
        if (!g.eyeLogged)
        {
            g.eyeLogged = true;
            LOG("Luce: a unit of the models is {:.3f} pixels across ({:.3f} by its depth, {:.3f} by its height), {:.3f} down, {:.3f} up at zoom {:.2f}",
                g.eye[0][0], g.eye[0][1], g.eye[0][2], g.eye[1][1], -g.eye[1][2], g.zoom);
        }
        return true;
    }

    uint32_t __fastcall hookDrawModel(void* self, void* edx, IDirect3DDevice7* device, void* modelOf, void* instance, uint32_t flagsLow,
        uint32_t flagsHigh)
    {
        if (g.active && self)
        {
            const auto* o = static_cast<const uint8_t*>(self);
            const cObject* object = static_cast<const cObject*>(self);
            if (g.haveOrigin)
            {
                Crowd::before(object->id, 48.0 * (object->x - object->y) / 53.66563, 24.0 * (object->x + object->y) / 53.66563);
            }
            const float z = *reinterpret_cast<const float*>(o + 0x84), under = *reinterpret_cast<const float*>(o + 0xF0);
            const bool sound = std::abs(under) < 2000.0f && under - z < 400.0f && z - under < 2000.0f;
            const float glow = WorldLight::pointedAt(self);
            if (g.modelsLogged < 8)
            {
                ++g.modelsLogged;
                LOG("Luce: a model stands at height {} over a ground at {}{}", z, under, sound ? "" : " (not believed)");
            }
            // Between the game's steps. The hero sits as its mount goes; whoever walks is free of the whole pixels the world may stay on.
            const Walk* w = walkOf(self);
            const auto mount = w && g_walks.rider && static_cast<const cObject*>(self)->id == g_walks.rider ? g_walks.all.find(g_walks.followed)
                : g_walks.all.end();
            if (mount != g_walks.all.end() && mount->second.frame == g_walks.frame)
            {
                w = &mount->second;
            }
            const Aside aside = w ? asideOf(static_cast<float>(w->walker.moves())) : Aside{};
            const float x = w ? w->x + aside.x : 0.0f, y = w ? w->y + aside.y : 0.0f;
            const float ground = sound ? under : 0.0f;
            const bool beside = std::abs(x) + std::abs(y) > 0.004f;
            const uint32_t type = *reinterpret_cast<const uint32_t*>(o + 0x10);
            const float standsX = *reinterpret_cast<const float*>(o + 0x7C), standsY = *reinterpret_cast<const float*>(o + 0x80);
            // Its size is about the spot it stands on: not known, it has the game's.
            Variety::Look own = Variety::of(type, object->id);
            own.scale = sound ? own.scale : 1.0f;
            const bool worn = (*reinterpret_cast<const uint32_t*>(o + 0x14) & 0x400) != 0;     // it has a bearer, at +0x2C (ENG 00449920)
            own.powder = type > Variety::kLastCreature && !worn ? 0.0f : own.powder;
            // The game's three fish (FISC_01 to 03). It draws them over the water; the light took them for bodies in the air above it, each with a
            // shadow on the waves that went on as far as the bank, and an image upside down (seen while playing, 28/12/2026). They swim under the
            // surface: darker, as cold as the water, and no snow lies on them.
            const bool fish = type >= 164 && type <= 166 && !worn;
            if (fish)
            {
                own.red *= 0.40f;
                own.green *= 0.52f;
                own.blue *= 0.58f;
                own.powder = 0.0f;
            }
            DeviceProxy* const hides = Crowd::instead(object->id) || leftOut(object) ? DeviceProxy::instance() : nullptr;
            const float held = blade(Arms::drawn(hides ? nullptr : object)), worn_ = aura(object, flagsHigh), shines = glow + (held > 0.0f ? held : worn_);
            const Mounts::Kind* beast = Mounts::of(type);
            model(ground, shines, beside ? x : 0.0f, beside ? y : 0.0f,
                dressed(own, eyesNow(object->id, beast && beast->embers), standsX, standsY), aside.walks);
            g.underIce = fish && onIce(self);
            if (fish)
            {
                sunk(true);
            }
            Footprints::begin(g.haveOrigin ? object->id : 0, type);
            Saddle::drawn(object);
            Idlers::drawn(object);
            Angler::drawn(object, standsX, standsY, ground);
            SteedFigure::drawn(object, standsX, standsY, ground);
            if (hides)
            {
                hides->unseen(true);
            }
            const uint32_t result = g_origDrawModel(self, edx, device, modelOf, instance, flagsLow, flagsHigh);
            if (hides)
            {
                hides->unseen(false);
            }
            Idlers::drawn(nullptr);
            Angler::drawn(nullptr, 0.0f, 0.0f, 0.0f);
            SteedFigure::drawn(nullptr, 0.0f, 0.0f, 0.0f);
            Arms::drawn(nullptr);
            g.underIce = false;
            if (fish)
            {
                sunk(false);
            }
            if (Footprints::found() && eye(device))
            {
                const double art = static_cast<double>(g.scale) / g.zoom;
                Footprints::Place place;
                const float size = own.scale;
                place.across = g.eye[0][0] * g.zoom * size;
                place.down = g.eye[1][1] * g.zoom * size;
                place.up = -g.eye[1][2] * g.zoom * size;
                place.left = g.worldX + static_cast<double>(g.eye[0][3]) * g.zoom + x / art + static_cast<double>(g.eye[0][0] * g.zoom * standsX) * (1.0 - size);
                place.top = g.worldY + static_cast<double>(g.eye[1][3]) * g.zoom + y / art +
                    static_cast<double>((g.eye[1][1] * standsY + g.eye[1][2] * ground) * g.zoom) * (1.0 - size);
                place.ground = sound ? under : z;
                const double column = object->x / 53.66563, row = object->y / 53.66563;
                place.x = 48.0 * (column - row);
                place.y = 24.0 * (column + row);
                place.roofed = WorldLight::underRoof(place.x, place.y);
                place.sand = WorldLight::sandy(place.x, place.y);
                Smoke::Mouth mouth;
                if (Smoke::alive(type) && Footprints::mouth(place, mouth))
                {
                    Smoke::breathes(object->id, mouth);
                }
                Shoal::walker(place.x, place.y);
                const float px = static_cast<float>(place.x), py = static_cast<float>(place.y);
                Footprints::end(place, g.light.cover * Snowfall::takes(px, py), Snowfall::painted(px, py));
            }
            model(ground, glow);        // what comes next has its own place and look
            return result;
        }
        if (g.plain && self)
        {
            const cObject* const object = static_cast<const cObject*>(self);
            if (g.haveOrigin)
            {
                Crowd::before(object->id, 48.0 * (object->x - object->y) / 53.66563, 24.0 * (object->x + object->y) / 53.66563);
            }
            Saddle::drawn(object);
            Idlers::drawn(object);
            const auto* const o = static_cast<const uint8_t*>(self);
            Angler::drawn(object, *reinterpret_cast<const float*>(o + 0x7C), *reinterpret_cast<const float*>(o + 0x80), *reinterpret_cast<const float*>(o + 0xF0));
            SteedFigure::drawn(object, *reinterpret_cast<const float*>(o + 0x7C), *reinterpret_cast<const float*>(o + 0x80), *reinterpret_cast<const float*>(o + 0xF0));
            DeviceProxy* const hides = Crowd::instead(object->id) || leftOut(object) ? DeviceProxy::instance() : nullptr;
            if (hides)
            {
                hides->unseen(true);
            }
            const uint32_t result = g_origDrawModel(self, edx, device, modelOf, instance, flagsLow, flagsHigh);
            if (hides)
            {
                hides->unseen(false);
            }
            Idlers::drawn(nullptr);
            Angler::drawn(nullptr, 0.0f, 0.0f, 0.0f);
            SteedFigure::drawn(nullptr, 0.0f, 0.0f, 0.0f);
            return result;
        }
        return g_origDrawModel(self, edx, device, modelOf, instance, flagsLow, flagsHigh);
    }

    // A light of the frame before the choice of those the light can take.
    struct Candidate
    {
        Luce::Lamp lamp;
        float order;
    };

    // Where the light of two that are taken for one stays (Luce::Lamp::room).
    uint8_t both(uint8_t a, uint8_t b) { return a && b ? std::max(a, b) : Luce::Lamp::Free; }

    void add(std::vector<Candidate>& all, const Luce::Lamp& lamp, bool first)
    {
        const float w = Resolution::width() * g.scale, h = Resolution::height() * g.scale;
        const float y = lamp.row - lamp.height;
        // As far as luce.hlsl's Riquadri has it reach: over the ground half as far, but a wall above it is lit all the way up. Left out too soon, a lamp
        // below the picture lit the house over it all at once (27/12/2026).
        const float dx = std::max({-lamp.x, lamp.x - w, 0.0f}), dy = std::max({-y, y - h, 0.0f});
        if (!(lamp.radius > 1.0f) || dx * dx + 0.857f * dy * dy > lamp.radius * lamp.radius)
        {
            return;         // it doesn't reach the picture
        }
        const float cx = lamp.x - 0.5f * w, cy = 2.0f * (y - 0.5f * h);
        all.push_back({lamp, first ? -1.0f : std::sqrt(cx * cx + cy * cy) / lamp.radius});
    }

    constexpr int32_t kSparkling = 400;     // the light the game has at a crystal's foot, under its sparkles
    constexpr float kSparkles = 0.95f;      // how far such a crystal shines, by the width of that light

    // The candles of a room, under a roof or under the ground. Two are as bright as they are; from the third on they share: every one adds a little
    // less than the last, or five of them turn a room to gold.
    class Candles
    {
    public:
        void begin(double now)
        {
            m_passed = static_cast<float>(std::clamp(now - m_now, 0.0, 0.25));
            m_now = now;
            m_all.clear();
        }
        // All there are, whether their light reaches the picture or not; two at one lantern are one. In the game's pixels.
        void add(float x, float row, float height)
        {
            const One one = {x, row, height};
            if (std::find_if(m_all.begin(), m_all.end(), [&](const One& o) { return beside(o, one); }) == m_all.end())
            {
                m_all.push_back(one);
            }
        }
        float share(uint32_t id, float x, float row, float height)
        {
            const One one = {x, row, height};
            float many = 1.0f;
            for (const One& o : m_all)
            {
                const float t = beside(o, one) ? 0.0f : std::clamp((420.0f - std::hypot(o.x - x, 2.0f * (o.row - row))) / 240.0f, 0.0f, 1.0f);
                many += t * t * (3.0f - 2.0f * t);
            }
            const float due = many > 2.0f ? std::pow(2.0f / many, 0.7f) : 1.0f;
            // One that the picture takes in as it moves doesn't dim the others with a jump.
            Shown& s = m_shown[id];
            s.much = m_now - s.last < 1.0 ? s.much + std::clamp(due - s.much, -0.8f * m_passed, 0.8f * m_passed) : due;
            s.last = m_now;
            if (m_shown.size() > 2048)
            {
                std::erase_if(m_shown, [&](const auto& one) { return m_now - one.second.last > 1.0; });
            }
            return s.much;
        }

    private:
        struct One
        {
            float x, row, height;
        };
        static bool beside(const One& a, const One& b)
        {
            return std::abs(a.x - b.x) < 40.0f && std::abs(a.row - b.row) < 40.0f && std::abs((a.row - a.height) - (b.row - b.height)) < 40.0f;
        }
        struct Shown
        {
            float much = 1.0f;
            double last = -10.0;
        };
        std::vector<One> m_all;
        std::unordered_map<uint32_t, Shown> m_shown;
        double m_now = 0.0;
        float m_passed = 0.0f;
    } g_candles;

    // Luce::Lamp::wall of the map's own lights, read once from every picture of it: a wall comes into the picture together with its torch, and until then
    // the torch stood in it. Where on the map, in the game's pixels; below 0: none of them.
    float wallOf(double x, double y)
    {
        struct Hung
        {
            int32_t x, y;
            uint8_t wall;
        };
        static constexpr Hung kHung[] = {
#include "render/lamp_walls.inc"
        };
        constexpr double kNear = 5.0;       // the game drawn smaller has them on whole pixels of the screen
        double nearest = kNear;
        float wall = -1.0f;
        const Hung* h = std::lower_bound(std::begin(kHung), std::end(kHung), x - kNear, [](const Hung& a, double at) { return a.x < at; });
        for (; h != std::end(kHung) && h->x <= x + kNear; ++h)
        {
            if (const double d = std::max(std::abs(h->x - x), std::abs(h->y - y)); d < nearest)
            {
                nearest = d;
                wall = static_cast<float>(h->wall);
            }
        }
        return wall;
    }

    void gatherLamps(const uint8_t* light, Luce::View& v)
    {
        static std::vector<Candidate> s_all;
        static std::vector<uint32_t> s_ids;     // of the first ones of s_all: whose light they are
        s_all.clear();
        s_ids.clear();
        const float s = g.scale / g.zoom;       // target pixels per pixel of the game
        const float lamps = lampsShine();
        g_candles.begin(secondsNow());

        // The game's lights at static objects. A flame (a miniature) shines where it is drawn, an invisible light from the
        // lantern drawn nearest to it; the lantern also tells where the ground under the light is.
        for (const Found& f : g.lights)
        {
            const bool flame = f.size > 0.0f;
            size_t best = g.lanterns.size();
            float nearest = (flame ? 70.0f : 110.0f) / g.zoom;
            for (size_t i = 0; i < g.lanterns.size(); ++i)
            {
                const Lantern& l = g.lanterns[i];
                const float d = std::abs(l.x + 0.5f * l.width - f.x) + std::abs(l.y + 0.5f * l.height - f.y);
                if (d < nearest)
                {
                    nearest = d;
                    best = i;
                }
            }
            float x = f.x, y = f.y, foot = std::max(f.row, y + 0.3f * f.size);
            const bool hangs = best < g.lanterns.size();
            if (hangs)
            {
                const Lantern& l = g.lanterns[best];
                foot = std::max(l.row + 22.0f / g.zoom, l.y + l.height);
                x = flame ? x : l.x + 0.5f * l.width;
                y = flame ? y : l.y + 0.62f * l.height;
            }
            else if (!flame)
            {
                x += 8.0f / g.zoom;
                foot = y + 90.0f / g.zoom;
                y -= 40.0f / g.zoom;
            }
            Luce::Lamp lamp = {};
            // The flame is drawn by the game, or by the light in its lantern; a light with neither only lights what is there.
            lamp.phase = static_cast<float>(f.id % 911u) * 7.31f + (flame ? Luce::Lamp::Drawn : hangs ? 0.0f : Luce::Lamp::Glow);
            lamp.x = x * g.scale;
            lamp.row = foot * g.scale;
            lamp.height = std::max(foot - y, 10.0f / g.zoom) * g.scale;
            lamp.radius = f.radius * s * (hangs ? 2.1f : 1.9f);
            lamp.room = v.dungeon ? Luce::Lamp::Free : f.room;
            if (!flame && !hangs)
            {
                // Nothing is seen to burn there: a soft light on the place, no pool of fire on the ground.
                lamp.red *= 0.5f;
                lamp.green *= 0.5f;
                lamp.blue *= 0.5f;
            }
            const bool inside = v.dungeon || lamp.room != Luce::Lamp::Free;     // by the map, not by the tile at its foot: a lantern on the wall stands on the threshold
            if (inside)
            {
                g_candles.add(lamp.x / s, lamp.row / s, lamp.height / s);
            }
            else if (hangs && g.haveOrigin)
            {
                const float burns = Crowd::lit((lamp.x + v.originX) / v.art, (lamp.row + v.originY) / v.art);
                if (burns < 0.004f)
                {
                    continue;       // nobody has lit it yet
                }
                lamp.red *= burns;
                lamp.green *= burns;
                lamp.blue *= burns;
            }
            // [Render] Lamps. A flame low over the ground, and wide, is a fire: that one is no lamp.
            const float strong = flame && lamp.radius > 395.0f * s && lamp.height < 60.0f * s ? 1.0f : lamps;
            if (strong < 0.004f)
            {
                continue;
            }
            lamp.red *= strong;
            lamp.green *= strong;
            lamp.blue *= strong;
            // Candles beside each other, two lights at one lantern: one light, as strong as the strongest.
            const auto same = std::find_if(s_all.begin(), s_all.end(), [&](const Candidate& c) {
                return std::abs(c.lamp.x - lamp.x) < 40.0f * s && std::abs(c.lamp.row - lamp.row) < 40.0f * s &&
                    std::abs((c.lamp.row - c.lamp.height) - (lamp.row - lamp.height)) < 40.0f * s;
            });
            if (same != s_all.end())
            {
                same->lamp.radius = std::max(same->lamp.radius, lamp.radius);
                same->lamp.room = both(same->lamp.room, lamp.room);
                continue;
            }
            add(s_all, lamp, false);
            if (s_all.size() > s_ids.size())
            {
                s_ids.push_back(inside ? f.id : 0);
            }
        }
        for (size_t i = 0; i < s_ids.size(); ++i)
        {
            Luce::Lamp& lamp = s_all[i].lamp;
            const float share = s_ids[i] ? g_candles.share(s_ids[i], lamp.x / s, lamp.row / s, lamp.height / s) : 1.0f;
            lamp.red *= share;
            lamp.green *= share;
            lamp.blue *= share;
        }

        // What shines by itself lights what is around it, in its color. Where the game has a light for it, that one takes the
        // color; a flame the game draws there is enough.
        for (const Own& o : g.own)
        {
            const auto same = std::find_if(s_all.begin(), s_all.end(), [&](const Candidate& c) {
                return std::abs(c.lamp.x - o.x) < 90.0f * s && std::abs((c.lamp.row - c.lamp.height) - o.y) < 110.0f * s;
            });
            Luce::Lamp lamp = {};
            lamp.x = o.x;
            lamp.row = o.row;
            lamp.height = o.row - o.y;
            lamp.radius = o.radius;
            lamp.red = o.red;
            lamp.green = o.green;
            lamp.blue = o.blue;
            lamp.phase = Luce::Lamp::Own + static_cast<float>(o.id % 911u) * 7.31f;
            lamp.room = v.dungeon ? Luce::Lamp::Free : o.room;
            if (same == s_all.end())
            {
                add(s_all, lamp, false);
            }
            else if (same->lamp.phase < Luce::Lamp::Drawn || same->lamp.phase >= Luce::Lamp::Glow)
            {
                lamp.radius = std::max(lamp.radius, same->lamp.radius);
                lamp.room = both(lamp.room, same->lamp.room);
                same->lamp = lamp;
            }
        }

        // The torches the crowd carries.
        for (const Torch& t : g.torches)
        {
            if (lamps < 0.004f)
            {
                break;
            }
            Luce::Lamp lamp = {};
            lamp.x = t.x * g.scale;
            lamp.row = t.row * g.scale;
            lamp.height = t.height * g.scale;
            if (t.radius > 0.0f)
            {
                // By day it burns too, but one hardly sees that it lights something.
                const float dark = lamps * (0.25f + 0.75f * nightLevel(g.hour * 60.0f) / 255.0f);
                lamp.radius = t.radius * s;
                lamp.red = t.color[0] * dark;
                lamp.green = t.color[1] * dark;
                lamp.blue = t.color[2] * dark;
                lamp.phase = Luce::Lamp::Drawn + static_cast<float>(t.id % 911u) * 7.31f;
                add(s_all, lamp, false);
                continue;
            }
            lamp.radius = 270.0f * s;
            lamp.red *= 0.75f * lamps;
            lamp.green *= 0.75f * lamps;
            lamp.blue *= 0.75f * lamps;
            lamp.phase = Luce::Lamp::Torch + static_cast<float>(t.id % 397u) * 7.31f;
            add(s_all, lamp, false);
        }

        // The rest of the game's table: the hero, the spells, the fires.
        if (g.offsetBad)
        {
            if (++g.wrongFrames == 120)
            {
                g.tableWrong = true;
                g.tableAgain = secondsNow() + 30.0;
                if (!g.tableTold)
                {
                    g.tableTold = true;
                    LOG("Luce: the game's table of lights is not where it should be; the hero's and the spells' lights stay off, asked again every half minute");
                }
            }
        }
        else if (g.tableWrong && secondsNow() > g.tableAgain)
        {
            g.tableWrong = false;
            g.wrongFrames = 3;      // not told again, one by one
        }
        else if (g.offsetNow)
        {
            g.wrongFrames = 0;
        }
        g.tableLights.clear();
        if (!tableFilled(light))
        {
            g.moving.clear();
        }
        else if (!g.tableWrong && !g.offsetBad)
        {
            g.before.swap(g.moving);
            g.moving.clear();
            const float halfW = 0.5f * Resolution::width(), halfH = 0.5f * Resolution::height();
            const float level = light[0x9E0C] ? 1.0f : std::clamp(*reinterpret_cast<const int32_t*>(light + 0x12E54), 0, 255) / 255.0f;
            const int32_t count = std::min(tableCount(light), 1024);
            // The game gives a light to the hero and to whoever goes along, and says how wide (0x54A7B0): 200 underground; under the sky the
            // hour tells, 1000 at dusk and 300 in the night, twice that for two of the eight heroes; half as much again with a torch, and more
            // with what widens the sight. The hero's is the one of that width at the hero's feet. The place alone doesn't tell: a spell that
            // goes along (a battle mage's Purgatory) is at the feet too, a pixel nearer in one frame and a pixel farther in the next, and
            // each time the hero's own light burnt for a frame like a bonfire three times as wide.
            const bool under = light[0x9E0C] != 0;
            const Feet feet = heroFeet();
            const int32_t least = under ? 200 : static_cast<int32_t>(1000.0f - 700.0f * level), usual = feet.twice && !under ? 2 * least : least;
            const auto about = [](int32_t a, int32_t b) { return std::abs(a - b) <= 4; };
            if (g.hero.id != feet.id || g.hero.under != under)
            {
                g.hero = {feet.id, under, 0.0f};
            }
            const auto fits = [&](int32_t radius) {
                const float r = static_cast<float>(radius);
                return g.hero.times > 0.0f && std::abs(r - g.hero.times * static_cast<float>(least)) <= 4.0f + 0.01f * r ? 3
                    : about(radius, usual) ? 2 : radius >= least - 4 ? 1 : 0;
            };
            int32_t hero = -1;
            float heroX = 0.0f, heroY = 0.0f;
            const auto place = [&](int32_t i, float& x, float& y) {
                const int32_t* e = tableEntry(light, i);
                x = static_cast<float>(e[0]) - g.offsetX - halfW;      // from the middle of the view, in the game's pixels
                y = static_cast<float>(e[1]) - g.offsetY - halfH;
            };
            const auto fromStatic = [&](int32_t i) { return std::binary_search(g.fromStatics.begin(), g.fromStatics.end(), i); };
            // At the feet; where nothing is there, or it isn't known where they are, near the middle of the picture.
            for (int by = feet.id ? 0 : 1, best = -1; by < 2 && hero < 0; ++by)
            {
                float nearest = by ? 170.0f : 60.0f;
                for (int32_t i = 0; i < count; ++i)
                {
                    const int32_t radius = tableEntry(light, i)[2], how = fits(radius);
                    float x, y;
                    place(i, x, y);
                    const float d = by ? std::abs(x) + std::abs(y) : std::abs(x - feet.x) + std::abs(y - feet.y);
                    if (radius < 150 || d >= (by ? 170.0f : 60.0f) || (by && feet.id && how < 2) || how < best || (how == best && d >= nearest) || fromStatic(i))
                    {
                        continue;
                    }
                    best = how;
                    nearest = d;
                    hero = i;
                    heroX = x;
                    heroY = y;
                }
            }
            const int32_t wide = hero >= 0 ? tableEntry(light, hero)[2] : usual;
            if (hero >= 0 && wide >= least - 4)
            {
                g.hero.times = static_cast<float>(wide) / static_cast<float>(least);
            }
            const double now = secondsNow();
            const float passed = static_cast<float>(std::clamp(now - g.meltedAt, 0.0, 1.0));
            // Towards the edges of the picture a crystal's is no wider than its own: none grows all at once as the game takes it in.
            const auto inside = [&](const Luce::Lamp& l) {
                const float edge = std::min({l.x, 2.0f * halfW * g.scale - l.x, l.row - 170.0f * s, 2.0f * halfH * g.scale - l.row});
                return std::clamp(edge / (200.0f * s), 0.0f, 1.0f);
            };
            for (int32_t i = 0; i < count; ++i)
            {
                const int32_t radius = tableEntry(light, i)[2];
                if (radius <= 10 || radius > 6000 || fromStatic(i))
                {
                    continue;
                }
                float x, y;
                place(i, x, y);
                Luce::Lamp lamp = {};
                lamp.x = (x / g.zoom + halfW) * g.scale;
                lamp.row = (y / g.zoom + halfH) * g.scale;
                const float art = g.scale / g.zoom, wx = (lamp.x + v.originX) / art, wy = (lamp.row + v.originY) / art;
                const bool follows = i != hero && (about(radius, least) || about(radius, wide) || (under && about(2 * radius, wide)));
                // A crystal that sparkles has a light of the game too, 400 wide, at its foot; no fire is there. It shines already, in its own
                // color, and the two together burnt the floor white: one light. The same where the crystal is not in the picture yet.
                const auto crystal = i == hero || follows ? g.own.end() : std::find_if(g.own.begin(), g.own.end(), [&](const Own& o) {
                    return o.blue > o.red && std::abs(o.x - lamp.x) < 40.0f * s && lamp.row > o.y - 40.0f * s && lamp.row < o.row + 120.0f * s;
                });
                if (Config::debug.d3dStats && g.tableLights.size() < 40)
                {
                    char text[64];
                    sprintf_s(text, "%s%d at %.0f,%.0f", i == hero ? "the hero's " : follows ? "a companion's " : crystal != g.own.end() ? "a crystal's " : "", radius, wx, wy);
                    g.tableLights.push_back(text);
                }
                if (follows && !under)
                {
                    continue;       // the game lights the way with it; here only the hero does, and who goes along is no lamp
                }
                if (i == hero || follows)
                {
                    if (!Config::render.heroLight || (g_alone && i == hero))
                    {
                        continue;
                    }
                    // The hero's own light: it doesn't come from a flame, so it is still and nearly white, in front of the hero
                    // and over the head, wide and soft: it lights the way, it doesn't burn the hero. It grows as the night
                    // falls; underground, where there is no moon, it is stronger, and a companion has a faint one.
                    const float strength = (under ? 0.26f : 0.20f) * level * (i == hero ? 1.0f : 0.35f);
                    lamp.row += 46.0f * s;
                    lamp.height = 190.0f * s;
                    lamp.radius = static_cast<float>(radius) * s * 1.35f;
                    lamp.red = 0.62f * strength;
                    lamp.green = 0.54f * strength;
                    lamp.blue = 0.44f * strength;
                    lamp.phase = Luce::Lamp::Still;
                    add(s_all, lamp, i == hero);
                    continue;
                }
                if (crystal != g.own.end())
                {
                    const auto its = std::find_if(s_all.begin(), s_all.end(), [&](const Candidate& c) {
                        return c.lamp.phase >= Luce::Lamp::Own && std::abs(c.lamp.x - crystal->x) < 1.0f && std::abs(c.lamp.row - crystal->row) < 1.0f;
                    });
                    if (its != s_all.end())
                    {
                        const float wider = static_cast<float>(radius) * s * kSparkles - its->lamp.radius;
                        its->lamp.radius += std::max(wider, 0.0f) * inside(lamp);
                    }
                    continue;
                }
                Moving at = {wx, wy, radius, 0.0f};
                Moving* was = nullptr;
                float nearest = 60.0f;
                for (Moving& m : g.before)
                {
                    const float d = std::abs(m.x - wx) + std::abs(m.y - wy);
                    if (!m.taken && m.radius == radius && d < nearest)
                    {
                        was = &m;
                        nearest = d;
                    }
                }
                if (was)
                {
                    was->taken = true;
                    at = *was;
                    at.taken = false;
                    at.x = wx;
                    at.y = wy;
                }
                else
                {
                    at.lit = passed > 0.0f && passed < 0.25f ? 0.0f : 1.0f;
                }
                at.lit = std::min(at.lit + passed / 0.08f, 1.0f);
                if (at.phase == 0.0f)
                {
                    at.phase = Luce::Lamp::Glow + static_cast<float>(1 + g.phases++ % 89u) * 7.31f;
                }
                if (at.since == 0.0 || std::abs(at.stillX - wx) + std::abs(at.stillY - wy) > 16.0f)
                {
                    at.stillX = wx;
                    at.stillY = wy;
                    at.since = now;
                }
                // One that stays where it is, away from the hero, is a fire on the ground: the snow melts around it.
                const bool cold = at.told && at.color[0] < std::max(at.color[1], at.color[2]);      // frost and poison burn nothing
                const bool wideEnough = !cold && radius >= 150 && radius <= 700 && (hero < 0 || std::abs(x - heroX) + std::abs(y - heroY) > 90.0f);
                const auto known = std::find_if(g.fires.begin(), g.fires.end(),
                    [&](const Fire& f) { return std::abs(f.x - wx) + std::abs(f.y - wy) < 40.0f; });
                if (known == g.fires.end() && wideEnough && now - at.since > 4.0)
                {
                    if (g.fires.size() >= 128)
                    {
                        g.fires.erase(g.fires.begin());
                    }
                    g.fires.push_back({wx, wy});
                }
                const bool burns = known != g.fires.end() || (wideEnough && now - at.since > 0.8);
                if (Glints::on() && known == g.fires.end())
                {
                    dye(at, lamp.x / g.scale, lamp.row / g.scale, 1.0f / g.zoom, passed);
                }
                at.melted = known != g.fires.end() && at.since == now ? 1.0f
                    : std::clamp(at.melted + std::min(passed, 0.1f) * (burns ? 0.8f : -0.5f), 0.0f, 1.0f);
                g.moving.push_back(at);
            }
            // Those that are gone burn down in a quarter of a second.
            for (Moving& m : g.before)
            {
                m.lit -= passed / 0.25f;
                if (!m.taken && m.lit > 0.0f && passed < 0.25f)
                {
                    g.moving.push_back(m);
                }
            }
            for (Moving& at : g.moving)
            {
                // Two fires beside each other are as bright as they are; from the third on they share, as the candles of a room do: the flames
                // a mage leaves behind at every step burnt the sand white and dyed red whoever stood by.
                float many = 0.0f;
                for (const Moving& m : g.moving)
                {
                    const float t = std::clamp((200.0f - std::hypot(m.x - at.x, 2.0f * (m.y - at.y))) / 100.0f, 0.0f, 1.0f);
                    many += m.lit * t * t * (3.0f - 2.0f * t);
                }
                // What flies or flares up for a moment is no fire that burns there: it lights the ground around it and leaves the night a night. As strong
                // as a fire it made day of it, and the flames themselves were lost in the glare. From the second on they share.
                constexpr float kSpell = 0.42f;
                const float most = 1.0f + at.melted, spell = kSpell + (1.0f - kSpell) * at.melted;
                const float due = many > most ? std::pow(most / many, 0.85f) : 1.0f;
                at.share = at.share > 0.0f ? at.share + std::clamp(due - at.share, -2.0f * passed, 2.0f * passed) : due;
                const float art = g.scale / g.zoom, radius = static_cast<float>(at.radius);
                Luce::Lamp lamp = {};
                lamp.x = at.x * art - v.originX;
                lamp.row = at.y * art - v.originY;
                lamp.burns = at.melted * std::clamp(0.31f * radius, 40.0f, 100.0f) * art;
                lamp.fire = at.melted;
                // The wider, the softer: a glow over a whole square is no bonfire. Sparkles without their crystal are fainter still.
                const float strength = std::min(1.0f, 320.0f / radius) * (at.radius == kSparkling ? 0.4f * inside(lamp) : spell) * at.lit * at.share;
                lamp.height = (75.0f - 35.0f * at.melted) * s;
                lamp.radius = radius * s * 1.6f;
                lamp.red = at.color[0] * strength;
                lamp.green = at.color[1] * strength;
                lamp.blue = at.color[2] * strength;
                lamp.phase = at.phase;
                add(s_all, lamp, false);
            }
            g.meltedAt = now;
        }
        // A night asked for ([Debug] Hour) while it is day in the game: the hero gets the light the game gives at that hour.
        if (Config::debug.hour >= 0.0f && !light[0x9E0C] && !(light[0x10] & 0x20))
        {
            const float level = std::clamp(nightLevel(hourAsked() * 60.0f) / 255.0f, 0.0f, 1.0f), strength = 0.20f * level;
            Luce::Lamp lamp = {};
            lamp.x = 0.5f * Resolution::width() * g.scale;
            lamp.row = 0.5f * Resolution::height() * g.scale + 46.0f * s;
            lamp.height = 190.0f * s;
            lamp.radius = 2.0f * (1000.0f - 700.0f * level) * s * 1.35f;
            lamp.red = 0.62f * strength;
            lamp.green = 0.54f * strength;
            lamp.blue = 0.44f * strength;
            lamp.phase = Luce::Lamp::Still;
            if (level > 0.0f && Config::render.heroLight)
            {
                add(s_all, lamp, true);
            }
        }
        // The nearest to the middle of the picture first: only the first ones cast shadows.
        std::stable_sort(s_all.begin(), s_all.end(), [](const Candidate& a, const Candidate& b) { return a.order < b.order; });
        v.lamps = static_cast<uint32_t>(std::min<size_t>(s_all.size(), Luce::kLamps));
        // The last ones of each count go out little by little as the next comes near: none stops with a jump when their order changes.
        const auto stays = [](size_t i, size_t most, float over) {
            const float next = s_all.size() > most ? s_all[most].order : 0.0f;
            return next > 0.0f ? std::clamp((next - s_all[i].order) / (over * next), 0.0f, 1.0f) : 1.0f;
        };
        for (uint32_t i = 0; i < v.lamps; ++i)
        {
            v.lamp[i] = s_all[i].lamp;
            v.lamp[i].casts = i < Luce::casters() ? stays(i, Luce::casters(), 0.2f) : 0.0f;
            v.lamp[i].wall = g.haveOrigin && !g_readWalls ? wallOf((v.lamp[i].x + v.originX) / v.art, (v.lamp[i].row + v.originY) / v.art) : -1.0f;
            const float k = stays(i, Luce::kLamps, 0.1f);
            v.lamp[i].red *= k;
            v.lamp[i].green *= k;
            v.lamp[i].blue *= k;
        }
    }
}

namespace
{
    std::atomic<bool> s_off{false};
    std::atomic<bool> s_tooMuch{false};     // ... by keepPace()
    std::atomic<bool> s_wanted{false};      // the player turned it on again after that
    LightPace g_pace;
    double g_paced = 0.0;
    LightStart g_starts;
    std::atomic<int> s_gently{0};
    bool g_unlit = false;                   // the world was drawn without the light since its last lit frame, or behind another window

    // How many frames a second the game is to show: its limit, or the monitor's where presenting waits for it; 0: as many as it can.
    int pace()
    {
        const int hz = Monitor::chosen().hz > 1 ? Monitor::chosen().hz : 60, limit = Config::display.fpsLimit;
        const int own = limit < 0 ? hz / ((hz + 164) / 165) : limit;
        return own > 0 && Config::display.vsync ? std::min(own, hz) : own > 0 ? own : Config::display.vsync ? hz : 0;
    }

    // [Render] LuceKey, the keys it stands for (0: none). As it comes (F10, or F11 as the files of before have it) it is F10 for everybody, a key that
    // neither the game nor Sacred Gear's mods use, and F11 too for who is used to it, unless Sacred Gear is there and opens its mods with it.
    std::array<int, 2> luceKeys()
    {
        static const bool s_gear = GetModuleHandleW(L"SacredGear.dll") || GetModuleHandleW(L"SacredGear.asi");
        const int key = Config::render.luceKey;
        if (key == VK_F10 || key == VK_F11)
        {
            return {VK_F10, s_gear ? 0 : VK_F11};
        }
        return {key, 0};
    }

    // For the log: "F10 or ", nothing without a key.
    std::string orItsKey()
    {
        const int key = luceKeys()[0];
        return key <= 0 ? std::string() : key >= VK_F1 && key <= VK_F24 ? std::format("F{} or ", key - VK_F1 + 1) : std::format("key {} or ", key);
    }

    // [DDraw] Careful or [Debug] GentleStart, once per lit frame.
    void startGently(double now)
    {
        if (!Config::ddraw.careful && !Config::debug.gentleStart)
        {
            return;
        }
        if (!Focus::foreground())
        {
            g_unlit = true;         // in a window with a frame it goes on behind others, by [Display] FpsLimitInactive
            return;
        }
        static int s_before = 0, s_frames = 0;
        static double s_from = 0.0;
        const int fps = g_starts.step(now, std::exchange(g_unlit, false));
        if (fps != s_before)
        {
            if (fps == 30)
            {
                LOG("Luce: a gentle start, up to 30 frames a second, then 60, then all there are");
            }
            else
            {
                LOG("Luce: gentle start: {} frames in {:.2f} s, now {}", s_frames, now - s_from, fps ? "up to 60 a second" : "all there are");
            }
            s_before = fps;
            s_frames = 0;
            s_from = now;
        }
        ++s_frames;
        s_gently = fps;
    }

    // What g_pace gives the card from here on. The next start begins from there: a weak card need not show again, a picture at a time, that it
    // is one.
    void give(int step)
    {
        const LightPace::Step& s = LightPace::kSteps[std::min(step, LightPace::kLast)];
        Luce::lighter(s.lighter);
        const auto keep = [](const wchar_t* key, auto& now, auto to) {
            if (now != to)
            {
                now = to;
                WritePrivateProfileStringW(L"Render", key, std::to_wstring(static_cast<int>(to)).c_str(), ConfigFile::path().c_str());
            }
        };
        keep(L"LuceLighter", Config::render.luceLighter, s.lighter);
        keep(L"LuceSize", Config::render.luceSize, std::min(s.size, 100));
        if (const float larger = static_cast<float>(std::max(s.size, 100)) * 0.01f; larger != Config::render.worldScale)
        {
            Config::render.worldScale = larger;
            WritePrivateProfileStringW(L"Render", L"WorldScale", larger > 1.9f ? L"2" : larger > 1.4f ? L"1.5" : L"1", ConfigFile::path().c_str());
        }
    }

    // How much of its light the card gets, for the log.
    std::string given()
    {
        return std::format("the world at {}%{}", Config::render.worldScale > 1.0f ? std::lround(100.0f * Config::render.worldScale) : static_cast<long>(Config::render.luceSize),
            Config::render.luceLighter ? " and its lighter passes" : "");
    }

    // There was no memory for the light's textures: a smaller world needs less. When that is no help either, again every ten seconds, not
    // every frame.
    int g_failed = 0;
    double g_again = 0.0;

    void couldNot()
    {
        if (++g_failed < 3)
        {
            return;
        }
        g_failed = 0;
        if (Config::render.luceAuto && g_pace.less())
        {
            give(g_pace.now());
            LOG("Luce: no textures for it: from now on {}", given());
            return;
        }
        g_again = secondsNow() + 10.0;
        LOG("Luce: no textures for it: without the light, again in ten seconds");
    }

    // [Render] LuceAuto, once per lit frame.
    void keepPace(double now)
    {
        if (!Config::render.luceAuto)
        {
            return;
        }
        const float frame = static_cast<float>((now - g_paced) * 1000.0), light = Luce::milliseconds();
        g_paced = now;
        if (s_wanted.exchange(false))
        {
            g_pace.keep();
        }
        if (!Focus::foreground() || s_gently)       // held back on purpose, the frames say nothing about the card
        {
            g_pace.pause();
            return;
        }
        static const bool s_weak = Rhi::unifiedMemory() || (Rhi::videoMemory() && Rhi::videoMemory() < (2ull << 30));
        const int before = g_pace.now(), step = g_pace.step(frame, light, pace(), s_weak && Config::render.luceAuto == 1);
        if (step == before)
        {
            return;
        }
        give(step);
        if (step == LightPace::kOff)
        {
            s_tooMuch = true;
            s_off = true;
        }
        LOG("Luce: {:.1f} ms of a frame of {:.1f} ms on this graphics card: {}", light, frame, step == LightPace::kOff ? std::format("too much, off ({}the options turn it on again)", orItsKey())
            : "from now on " + given());
    }

    // GroundMesh's: the ground's part of a unit when zoomed.
    void shifts()
    {
        const auto fraction = [](float half) {
            const double shift = static_cast<double>(half) * static_cast<double>(g.zoom);
            return static_cast<float>(shift - std::floor(shift));
        };
        g.shiftX = fraction(Resolution::width() * 0.5f);
        g.shiftY = fraction(Resolution::height() * 0.5f);
    }

    // The frame is drawn without the light: where it lies, all the same.
    void plainly(const cWorldView* view)
    {
        g.plain = true;
        g.view = view;
        g.zoom = view->zoom;
        g.scale = 1.0f;
        g.haveOrigin = false;
        g.rows.clear();
        shifts();
    }

    // The player turns it on or off: on after it was too much, it stays.
    void choose(bool on)
    {
        if (on && s_tooMuch.exchange(false))
        {
            s_wanted = true;
        }
        s_off = !on;
    }

    // [Render] LuceKey: each press turns the light off and on again, the picture before and after; with Shift the weather goes on to the next (weather.h),
    // with Ctrl the look the world is given (filter.h), which there is without the light too.
    bool offByKey()
    {
        static bool s_down = false;
        static uint64_t s_looked = 0;
        const std::array<int, 2> keys = luceKeys();
        if (keys[0] <= 0)
        {
            return s_off;
        }
        // Held, or tapped between two frames (the low bit: pressed since the last look). A tap from before a pause in the frames
        // (the menus, a load) or made in another program is not for the light.
        bool tapped = false, held = false;
        for (const int key : keys)
        {
            tapped |= key > 0 && (GetAsyncKeyState(key) & 1) != 0;
            held |= key > 0 && Focus::keyDown(key);
        }
        const uint64_t now = GetTickCount64();
        const bool fresh = now - s_looked < 300;
        s_looked = now;
        if (static uint64_t s_blinked = now; Config::debug.lightBlink && now - s_blinked >= static_cast<uint64_t>(Config::debug.lightBlink))
        {
            s_blinked = now;
            choose(s_off);
            LOG("Luce: {} by [Debug] LightBlink", s_off ? "off" : "on");
        }
        const bool down = Focus::window() && Focus::foreground() && (held || (tapped && fresh));
        if (down && !s_down)
        {
            if (Focus::keyDown(VK_CONTROL))
            {
                Filter::next(Language::ofOurs(Language::code()));
            }
            else if (g.on && Focus::keyDown(VK_SHIFT))
            {
                Weather::next(!s_off, Language::ofOurs(Language::code()));
            }
            else if (g.on)
            {
                choose(s_off);
                LOG("Luce: {} by its key", s_off ? "off" : "on");
            }
        }
        s_down = down;
        if (static uint64_t s_went = now; Config::debug.weatherRound && now - s_went >= static_cast<uint64_t>(Config::debug.weatherRound) * 1000)
        {
            s_went = now;
            Weather::next(!s_off, Language::ofOurs(Language::code()));
        }
        return s_off;
    }
}

bool WorldLight::ready()
{
    return g.on;
}

bool WorldLight::on()
{
    return g.on && !s_off;
}

void WorldLight::turn(bool on)
{
    choose(on);
}

bool WorldLight::tooMuch()
{
    return s_tooMuch;
}

int WorldLight::gently()
{
    return s_gently.exchange(0);
}

void WorldLight::install()
{
    // Without it there still are those of ours who walk about in the world (plain()).
    const bool ours = Config::ddraw.nvrhi && (Crowd::on() || Caravan::wanted() || Config::render.idlers);
    bool lit = Config::render.luce;
    if (lit && (!Config::ddraw.nvrhi || Config::ddraw.vulkan || !Config::render.bindless))
    {
        LOG("Luce: off, it needs [DDraw] Backend=nvrhi, [Render] Api=d3d12 and Bindless=1");
        lit = false;
    }
    if (!lit && !ours)
    {
        return;
    }
    if (!GroundMesh::enabled() || !WorldStatics::ready() || !Addr::worldState_instance || !Addr::cObject3D_drawModel)
    {
        LOG("Luce: off, the ground, the static objects or the water are not SacredBild's to draw");
        return;
    }
    if (!Layout::light())
    {
        LOG("Luce: off, this build of the game keeps its light in other places");
        return;
    }
    if (Sig::resolve(kOwnSigs) != 0)
    {
        LOG("Luce: the game's clock was not found; the hour comes from the night's level");
    }
    Arms::install();
    Patch::begin();
    const bool hooked = Patch::hook(g_origDrawModel, Addr::cObject3D_drawModel, &hookDrawModel, "cObject3D::drawModel (Luce)");
    if (lit && Addr::groundColor)
    {
        Patch::hook(g_origGroundColor, Addr::groundColor, &hookGroundColor, "groundColor");
    }
    if (Patch::commit() && hooked)
    {
        g.hooked = true;
        if (!lit)
        {
            LOG("Luce: off, but whoever of ours walks about is there");
            return;
        }
        g.on = true;
        Luce::measure(Config::debug.d3dStats || Config::render.luceAuto);
        if (Config::render.luceAuto)
        {
            g_pace.begin(Config::render.luceSize, Config::render.luceLighter, static_cast<int>(std::lround(100.0f * Config::render.worldScale)));
            give(g_pace.now());
        }
        else
        {
            Luce::lighter(Config::render.luceLighter);
        }
        if (Config::render.luceSize < 100 || Config::render.luceLighter)
        {
            LOG("Luce: begins with the world at {}%{}{}", Config::render.luceSize, Config::render.luceLighter ? " and its lighter passes" : "",
                Config::render.luceAuto ? ", the graphics card needed it the last time" : "");
        }
        LOG("Luce: on, the world is lit by Ancaria's light");
    }
}

void WorldLight::holdClock(double seconds)
{
    g_held = seconds;
}

const WorldLight::Stroll& WorldLight::stroll()
{
    return g_walks.stroll;
}

void WorldLight::readWalls()
{
    g_readWalls = true;
}

void WorldLight::pan(double x, double y, double seconds)
{
    std::copy_n(g_pan.at, 2, g_pan.from);
    g_pan.to[0] = x;
    g_pan.to[1] = y;
    g_pan.time = 0.0;
    g_pan.seconds = seconds;
    g_pan.on = true;
}

void WorldLight::alone(bool on) { g_alone = on; }
bool WorldLight::isAlone() { return g_alone; }

void WorldLight::hour(double hour, double runs)
{
    Config::debug.hour = static_cast<float>(hour);
    Config::debug.hourRuns = static_cast<float>(runs);
    g_hourBegan = -1.0;
}

void WorldLight::holdCamera(double x, double y)
{
    g_walks.heldX = x;
    g_walks.heldY = y;
}

void WorldLight::holdWet(double wet)
{
    g.wetHeld = wet;
}

bool WorldLight::weather()
{
    return g.shown;
}

bool WorldLight::underRoof(double x, double y)
{
    const Tile* const tile = g.view ? g.view->tileAt(static_cast<int>(std::floor(0.5 * (x / 48.0 + y / 24.0))), static_cast<int>(std::floor(0.5 * (y / 24.0 - x / 48.0)))) : nullptr;
    return tile && (tile->marks & 1) != 0;
}

float WorldLight::sandy(double x, double y)
{
    const Tile* const tile = g.view ? g.view->tileAt(static_cast<int>(std::floor(0.5 * (x / 48.0 + y / 24.0))), static_cast<int>(std::floor(0.5 * (y / 24.0 - x / 48.0)))) : nullptr;
    const int lies = tile && !(tile->marks & 1) ? tile->nature >> 4 : 0;
    return lies == 1 ? 1.0f : lies == 15 ? 0.55f : 0.0f;
}

float WorldLight::beginFrame(cWorldView* view, IDirect3DDevice7* device, float worldScale)
{
    g.asked = g.active = g.plain = g.shown = false;
    WorldLabels::beside(0.0f, 0.0f);
    DeviceProxy* proxy = DeviceProxy::instance();
    const bool off = offByKey(), known = g.hooked && view && proxy && device == proxy && GroundMesh::enabled() && view->zoom > 0.05f && lightObject();
    if (g_pan.on && view)       // before the game chooses what it draws, with the light and without it ([Debug] Original)
    {
        static double s_then = 0.0;
        const double now = secondsNow(), gone = now - std::exchange(s_then, now);
        uint32_t rider = 0;
        Stands s;
        if (const void* object = followed(rider); object && stands(object, s))
        {
            pans(view, gone, s.at.x * kUnitX, s.at.y * kUnitY - s.ground * kRises);
        }
    }
    if (!known || !g.on || off || !Config::render.luce || (g_again > 0.0 && secondsNow() < g_again))
    {
        g_unlit = true;
        if (known)
        {
            plainly(view);
        }
        return 0.0f;
    }
    g.asked = true;
    g.view = view;
    Mounts::begin(view);
    g.zoom = view->zoom;
    const int32_t odd = view->zoom > 1.0f ? 1 : 0;      // even pixels beyond a zoom of 1, as the game makes them
    g_walks.aimX = view->targetX + (view->targetX & odd);
    g_walks.aimY = view->targetY + (view->targetY & odd);
    if (worldScale < Config::render.worldScale - 0.01f)     // as large as that it can't be on this screen
    {
        enlarge(worldScale);
    }
    g.scale = worldScale > 1.02f ? worldScale : Luce::steady() ? static_cast<float>(Config::render.luceSize) * 0.01f : 1.0f;
    const float sharpness = static_cast<float>(Config::render.sharpness) * 0.01f;
    Luce::sharpness(sharpness, sharpness * static_cast<float>(Config::render.groundSharpness) * 0.01f);
    Luce::bounce(static_cast<float>(Config::render.bounce) * 0.01f);
    Luce::skyShade(static_cast<float>(Config::render.skyShade) * 0.01f);
    Luce::shadesOn(Config::render.figureShadows);
    float parts[4];
    const bool spare = !Config::render.luceAuto || g_pace.now() < LightPace::kLast;     // the last step leaves it out: the card has nothing to give
    for (int i = 0; i < 4; ++i)
    {
        parts[i] = spare ? Config::render.figureParts[i] * static_cast<float>(Config::render.figureLight) * 0.01f : 0.0f;
    }
    Luce::figureLight(parts);
    Luce::colours(static_cast<float>(Config::render.dayColours) * 0.01f);
    Luce::night(0.2f + 0.008f * static_cast<float>(Config::render.night));      // at 0 there still is a night to see
    shifts();
    return g.scale / g.zoom;
}

float WorldLight::scale()
{
    return g.scale;
}

// Not more than a 4K world: its textures take the game's address space as well as the card's memory.
float WorldLight::larger(float wanted)
{
    const float shown = static_cast<float>(Resolution::width()) * static_cast<float>(Resolution::height());
    const float scale = std::min(wanted, std::sqrt(3840.0f * 2400.0f / std::max(shown, 1.0f))) + 0.001f;
    return scale >= 2.0f ? 2.0f : scale >= 1.5f ? 1.5f : 1.0f;
}

void WorldLight::enlarge(float wanted)
{
    wanted = larger(wanted);
    Config::render.worldScale = wanted;
    if (Config::render.luceAuto)
    {
        g_pace.begin(Config::render.luceSize, Config::render.luceLighter, static_cast<int>(std::lround(100.0f * wanted)));
        give(g_pace.now());
    }
}

void WorldLight::began(bool lit, bool starved)
{
    g.active = g.asked && lit;
    g.edges = {};
    if (!g.active)
    {
        if (g.asked && starved)
        {
            couldNot();
        }
        if (g.asked)
        {
            plainly(g.view);
        }
        if (!g.asked)
        {
            Luce::snowLies(0.0f);
        }
        return;
    }
    g_failed = 0;
    const auto size = [](int x) { return g.scale < 1.0f ? Luce::inner(x, g.scale) : static_cast<int>(std::lround(static_cast<float>(x) * g.scale)); };
    const Luce::Box picture = {0, 0, size(Resolution::width()), size(Resolution::height())}, all = Luce::drawn(picture, g.scale / g.zoom, std::min(g.scale, 1.0f));
    constexpr int kMore = Luce::kSettle - 1;        // the picture may begin that much further in its target
    g.edges = {static_cast<float>(kMore - all.left) / g.scale, static_cast<float>(kMore - all.top) / g.scale,
        static_cast<float>(all.right - picture.right + kMore) / g.scale, static_cast<float>(all.bottom - picture.bottom + kMore) / g.scale};
    g.haveOrigin = false;
    g.placed = false;
    g.eyeKnown = false;
    if (Glints::on())
    {
        Glints::newFrame();
    }
    g.rows.clear();
    g.lights.clear();
    g.lanterns.clear();
    g.torches.clear();
    g.own.clear();
    g.fromStatics.clear();
    g.offsetNow = g.offsetBad = false;
    g.light.lamps = g.light.roots = g.light.doorways = 0;
    g.light.inTent = false;
    g.casts.clear();
    static int s_look = 0;
    if (s_look != Config::debug.look)
    {
        Luce::look(s_look = Config::debug.look);
    }
    g.light.shines = false;
    model(0.0f, 0.0f);
    Smoke::begin();
    Arms::begin();
    // The wind of the last frame (weatherNow), harder in rain and snow, none under the ground. No harder than a tree has room for (kBend).
    g.blows = Config::render.wind && !g.light.dungeon;
    const double t = secondsNow();
    Brush::frame(t);
    const auto wave = [t](double lasts) { return static_cast<float>(6.283185307179586 * std::fmod(t / lasts, 1.0)); };
    const float hard = std::min((0.55f + 1.1f * std::abs(g.light.wind)) * (1.0f + 0.5f * std::max(g.light.rain, g.light.snow)), 1.32f);
    Luce::wind({hard * std::clamp(g.light.wind / 0.07f, -1.0f, 1.0f), wave(4.3), wave(2.7), wave(14.0)});
}

bool WorldLight::active()
{
    return g.active;
}

bool WorldLight::plain()
{
    return g.plain;
}

void WorldLight::rest()
{
    if (g.plain)
    {
        Echo::now(lightObject()[0x9E0C] != 0);
    }
    g.plain = false;
}

const WorldLight::Edges& WorldLight::edges()
{
    static const Edges s_none;
    return g.active ? g.edges : s_none;
}

int WorldLight::rowsAbove()
{
    // The game's own first row lies 5 of them above the view (cWorldView_initRowWalk); a row more for what hangs lower than its tile.
    return g.active ? std::max(0, static_cast<int>(std::ceil(g.edges.top * g.zoom / 48.0f)) + 1 - 5) : 0;
}

float WorldLight::rowAt(double y)
{
    return static_cast<float>((y - g.worldY) / g.zoom);
}

void WorldLight::inTent(int32_t x, int32_t y)
{
    g.light.inTent = true;
    g.light.tentX = x;
    g.light.tentY = y;
}

int WorldLight::tilesLeft()
{
    // The game's own begin 6 of them to the left. The biggest trees reach over five to the right of theirs: with one more only, their shadows lay in
    // the picture still when they were no longer drawn, and went out at once (27/12/2026).
    return g.active ? std::max(0, static_cast<int>(std::ceil(g.edges.left * g.zoom / 96.0f)) + 6 - 6) : 0;
}

int WorldLight::liquidRight()
{
    return g.active ? static_cast<int>(std::ceil(g.edges.right * g.zoom / 96.0f)) : 0;
}

int WorldLight::detailed(float y, int detail)
{
    // A lamp asks how bright the ground around it is, below the view as well: where nobody had walked yet it was black, then there at once, and the lamp
    // dimmed (27/12/2026). Hills rise up to 128 of the game's pixels.
    return detail || (g.active && y < (static_cast<float>(Resolution::height()) + g.edges.bottom) * g.zoom + 128.0f) ? 1 : 0;
}

void WorldLight::beforeRow(const cWorldView* view, const RowPos& pos)
{
    if (!(g.active || g.plain) || view != g.view)
    {
        return;
    }
    g.rowY = (pos.y + g.shiftY) / g.zoom;
    // Where the world ends the row begins beside it, in a sector that isn't there: any other of the nine says where that is. Without an origin the waves
    // of the sea went along with the picture (27/12/2026).
    const Sector* sector = nullptr;
    int slot = pos.sector;
    for (int i = 0; i < 9 && !sector && pos.sector >= 0 && pos.sector <= 8 && pos.tile >= 0 && pos.tile <= 0xFFF; ++i)
    {
        slot = (pos.sector + i) % 9;
        sector = view->sectors[slot];
    }
    if (sector && !g.haveOrigin)
    {
        const int column = sector->originX + (pos.sector % 3 - slot % 3) * Sector::size + pos.tile % Sector::size;
        const int row = sector->originY + (pos.sector / 3 - slot / 3) * Sector::size + pos.tile / Sector::size;
        g.worldX = 48.0 * (column - row) - pos.x - g.shiftX;
        g.worldY = 24.0 * (column + row) - pos.y - g.shiftY;
    }
    if (g.active && !g.placed)
    {
        g.placed = true;
        if (DDrawRhi::Device* device = deviceNow())
        {
            const double corner[2] = {g.worldX, g.worldY};
            placeCamera(view, sector ? corner : nullptr, device);
        }
    }
    if (!sector || g.haveOrigin)
    {
        return;
    }
    if (g.plain)
    {
        g.haveOrigin = true;
        return;
    }
    const double art = static_cast<double>(g.scale) / g.zoom;
    g.light.originX = static_cast<float>(g.worldX * art);
    g.light.originY = static_cast<float>(g.worldY * art);
    g.light.cornerX = g.worldX;
    g.light.cornerY = g.worldY;
    g.haveOrigin = true;
    Luce::shore({g.light.originX, g.light.originY, motionSeconds(secondsNow())});
}

bool WorldLight::middle(double& x, double& y, double& zoom)
{
    x = g.worldX + 0.5 * Resolution::width() * static_cast<double>(g.zoom);
    y = g.worldY + 0.5 * Resolution::height() * static_cast<double>(g.zoom);
    zoom = g.zoom;
    return g.haveOrigin;
}

const float (*WorldLight::camera(IDirect3DDevice7* device))[4]
{
    return g.active && eye(device) ? g.eye : nullptr;
}

bool WorldLight::corner(double& x, double& y, double& zoom)
{
    x = g.worldX;
    y = g.worldY;
    zoom = g.zoom;
    return g.haveOrigin;
}

void WorldLight::afterRow(const cWorldView* view)
{
    if (!(g.active || g.plain) || view != g.view)
    {
        return;
    }
    Row r;
    r.y = g.rowY;
    const List* l = lists(view);
    for (size_t i = 0; i < kLists; ++i)
    {
        const size_t bytes = l[i].end >= l[i].begin ? static_cast<size_t>(l[i].end - l[i].begin) : 0;
        r.count[i] = static_cast<uint32_t>(bytes / kEntryBytes);
    }
    g.rows.push_back(r);
}

float WorldLight::rowOf(const void* view, const void* entry)
{
    const auto* at = static_cast<const uint8_t*>(entry);
    const List* l = lists(view);
    for (size_t i = 0; i < kLists; ++i)
    {
        if (at < l[i].begin || at >= l[i].end)
        {
            continue;
        }
        const uint32_t index = static_cast<uint32_t>((at - l[i].begin) / kEntryBytes);
        const auto row = std::upper_bound(g.rows.begin(), g.rows.end(), index, [i](uint32_t n, const Row& r) { return n < r.count[i]; });
        return row != g.rows.end() ? row->y : g.rows.empty() ? -std::numeric_limits<float>::infinity() : g.rows.back().y;
    }
    return -std::numeric_limits<float>::infinity();     // an entry of the liquid cells: flat pictures only
}

namespace
{
    constexpr uint32_t kTownsman = 652;     // Creature.pak
}

float WorldLight::sizeOf(uint32_t id)
{
    return Variety::of(kTownsman, id).scale;
}

bool WorldLight::sight(Sight& out)
{
    if (!(g.active || g.plain) || !g.haveOrigin || !g.view || lightObject()[0x9E0C])
    {
        return false;
    }
    if (g.plain)
    {
        // The camera goes as the game has it, and so does the time of who walks; it snows only in the light.
        const double walked = GrannyAsync::advanced();
        out = {g.view, g.worldX, g.worldY, g_held >= 0.0 ? g_held : walked >= 0.0 ? walked : secondsNow(), g.zoom, hourNow(lightObject()), 
            Config::debug.rain >= 0 ? 0.01f * static_cast<float>(Config::debug.rain) : skyNow(lightObject(), 0x1C, 1200.0f), 0.0f, 0.0f};
        return true;
    }
    const WorldLight::Stroll& s = g_walks.stroll;
    const double seconds = g_held >= 0.0 ? g_held : (s.walked >= 0.0 ? s.walked : s.now) + (g_walks.on ? g_walks.late : 0.0);
    out = {g.view, g.worldX, g.worldY, seconds, g.zoom, hourNow(lightObject()), g.light.rain, g.light.snow, g.light.cover, g.light.fog};
    return true;
}

bool WorldLight::clock(float& minutes, int& day)
{
    return readClock(minutes, day);
}

void WorldLight::entriesOf(size_t list, int sum, uint32_t& first, uint32_t& end)
{
    const float y = static_cast<float>((24.0 * sum - g.worldY) / g.zoom);
    const auto row = std::lower_bound(g.rows.begin(), g.rows.end(), y - 6.0f / g.zoom, [](const Row& r, float at) { return r.y < at; });
    auto last = row;                    // a row of its own for every tile that is drawn beside the walk (FarTiles)
    while (last != g.rows.end() && last->y < y + 6.0f / g.zoom)
    {
        ++last;
    }
    first = row != g.rows.begin() ? row[-1].count[list] : 0;
    end = last != row ? last[-1].count[list] : first;
}

void WorldLight::somebody(uint32_t id, float moves, float ground)
{
    const Aside aside = asideOf(moves);
    const bool beside = std::abs(aside.x) + std::abs(aside.y) > 0.004f;
    model(ground, 0.0f, beside ? aside.x : 0.0f, beside ? aside.y : 0.0f, dressed(Variety::of(kTownsman, id), 0, 0.0f, 0.0f), aside.walks);
}

void WorldLight::something(float ground)
{
    model(ground, 0.0f);
}

void WorldLight::nextHolds(int element)
{
    model(g.ground, blade(element), g.besideX, g.besideY, g.look, g.walks);
}

float WorldLight::pointedAt(const void* object)
{
    // Under the cursor the game lets a model's light beat, 0.4 seconds a beat; here it glows in that beat.
    if (!(*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(object) + 0x14) & 0x20000000))
    {
        return 0.0f;
    }
    const double beat = std::fmod(secondsNow(), 0.4) * 1000.0;
    return 0.30f * static_cast<float>(std::abs(0.8 - beat * 0.004) + 0.2);
}

void WorldLight::stranger(float ground, float glow)
{
    // What is painted in the color of his lantern's flame shines (ff.hlsl's coldGlow), the more the darker it is, and it is never quite still.
    constexpr uint32_t kCold = 62 * 32;
    const double t = secondsNow();
    const float dark = g.light.dungeon ? 0.8f : nightLevel(g.hour * 60.0f) / 255.0f;
    const double flicker = 0.93 + 0.04 * std::sin(t * 7.3) + 0.03 * std::sin(t * 17.9 + 1.0);
    Variety::Look look;
    look.powder = 1.0f;
    model(ground, glow, 0.0f, 0.0f, dressed(look, kCold + static_cast<uint32_t>(std::lround(31.0 * (0.35 + 0.65 * std::clamp(dark, 0.0f, 1.0f)) * flicker)), 0.0f, 0.0f));
}

void WorldLight::nobody()
{
    model(0.0f, 0.0f);
}

namespace
{
    // std::lround, for the marks and pieces of every quad: that one is a call with two more inside. The same number for every float that fits.
    int32_t nearest(float x)
    {
        const double wide = x;
        return static_cast<int32_t>(wide + (wide < 0.0 ? -0.5 : 0.5));
    }
}

uint32_t WorldLight::mark(Kind kind, float row, float lowest, float lower, uint32_t volume)
{
    g.light.shines = g.light.shines || kind == Kind::Lava;
    if (!(row > -8000.0f) || !(row < 24000.0f))
    {
        return (kind == Kind::Water || kind == Kind::Lava ? static_cast<uint32_t>(kind) : static_cast<uint32_t>(Kind::Flat)) << 24 | 0x4000;
    }
    if (lowest < 1e8f)
    {
        const int32_t zero = kind > Kind::Inside && kind != Kind::Cliff ? 2048 : 0;     // ff.hlsl's INDOORS_ZERO
        const bool house = kind == Kind::House;
        return (static_cast<uint32_t>(kind) | 0x40u) << 24 | (volume & 0x3FF) << 14 | (volume >> 10 & 3) << 28 | (volume >> 12 & 1) << 31 | (volume & kRocks) |
            static_cast<uint32_t>(std::clamp(nearest(std::max(row - lowest, 0.0f) + lower) + zero, 0, house ? 0xFFF : 0x1FFF)) | (house && volume & kFoot ? 0x1000u : 0u);
    }
    return static_cast<uint32_t>(kind) << 24 | static_cast<uint32_t>(std::clamp(nearest(row * 2.0f) + 0x4000, 0, 0xFFFF));
}

uint32_t WorldLight::lean(uint32_t mark, float lower, bool shaped)
{
    return (mark & ~0x1FFFu) | kRocks | (shaped ? 0x1000u : 0u) | static_cast<uint32_t>(std::clamp(nearest(lower) + 1024, 0, 0xFFF));       // ff.hlsl's LEANS_ZERO
}

uint32_t WorldLight::piece(float u0, float v0, float u1, float v1)
{
    const int32_t left = nearest(u0 * 256.0f), top = nearest(v0 * 256.0f);
    const int32_t width = nearest((u1 - u0) * 256.0f), height = nearest((v1 - v0) * 256.0f);
    if (left < 0 || top < 0 || width < 1 || height < 1 || left + width > 256 || top + height > 256 ||
        !std::has_single_bit(static_cast<unsigned>(width)) || !std::has_single_bit(static_cast<unsigned>(height)))
    {
        return 0xFF000088;      // no piece as the game cuts them: the whole sheet
    }
    return 0xFF000000u | static_cast<uint32_t>(left) << 16 | static_cast<uint32_t>(top) << 8 |
        static_cast<uint32_t>(std::countr_zero(static_cast<unsigned>(width))) << 4 |
        static_cast<uint32_t>(std::countr_zero(static_cast<unsigned>(height)));
}

const Drawing* WorldLight::drawing(uint32_t number)
{
    return g.active ? DDrawRhi::AncariaPack::drawing(number) : nullptr;
}

uint32_t WorldLight::volume(uint32_t number, const Drawing& what)
{
    static constexpr uint16_t kBastions[] = {
#include "render/bastions.inc"
    };
    static constexpr uint16_t kSteps[] = {
#include "render/steps.inc"
    };
    static constexpr uint16_t kFeet[] = {
#include "render/feet.inc"
    };
    if (!(what.what & Drawing::Building) && std::binary_search(std::begin(kSteps), std::end(kSteps), number))
    {
        return kStep;
    }
    // The big fir is cut straight like the others, 244 of the game's pixels wide, but a stub of its trunk shows under the cut and the pack
    // doesn't know it for one (motore/luce/rilievi.py, taglio_radici).
    const uint32_t code = number == 461 ? 244 : what.volume();
    if (!(what.what & Drawing::Building))
    {
        return code;
    }
    return code | (std::binary_search(std::begin(kBastions), std::end(kBastions), number) ? kRocks : 0) |
        (std::binary_search(std::begin(kFeet), std::end(kFeet), number) ? kFoot : 0);
}

bool WorldLight::underIce()
{
    return g.underIce;
}

float WorldLight::stillWater(int column, int row)
{
    struct Still
    {
        uint16_t sector;
        uint8_t left, top, right, bottom, depth;
    };
    static constexpr Still kStill[] = {
#include "render/still_water.inc"
    };
    const int sector = (row >> 6) * 100 + (column >> 6), x = column & 63, y = row & 63;
    const Still* s = std::lower_bound(std::begin(kStill), std::end(kStill), sector, [](const Still& a, int n) { return a.sector < n; });
    for (; s != std::end(kStill) && s->sector == sector; ++s)
    {
        if (x >= s->left && x <= s->right && y >= s->top && y <= s->bottom)
        {
            return static_cast<float>(s->depth) * 0.05f;
        }
    }
    return 1.0f;
}

int WorldLight::film(int column, int row)
{
    struct Film
    {
        uint16_t sector;
        uint8_t left, top, right, bottom, much;
    };
    static constexpr Film kFilms[] = {
#include "render/veils.inc"
    };
    // Every tile of shallow water asks for nine: the sectors asked last are kept whole.
    struct Sector
    {
        int number = -1;
        uint8_t much[64 * 64] = {};
    };
    static Sector s_kept[16];
    if (column < 0 || row < 0 || column >= 6400 || row >= 6400)
    {
        return 0;
    }
    const int sector = (row >> 6) * 100 + (column >> 6);
    Sector& s = s_kept[((row >> 6) & 3) * 4 + ((column >> 6) & 3)];
    if (s.number != sector)
    {
        s.number = sector;
        std::fill(std::begin(s.much), std::end(s.much), static_cast<uint8_t>(0));
        const Film* f = std::lower_bound(std::begin(kFilms), std::end(kFilms), sector, [](const Film& a, int n) { return a.sector < n; });
        for (; f != std::end(kFilms) && f->sector == sector; ++f)
        {
            for (int y = f->top; y <= f->bottom; ++y)
            {
                std::fill(s.much + y * 64 + f->left, s.much + y * 64 + f->right + 1, f->much);
            }
        }
    }
    return s.much[(row & 63) * 64 + (column & 63)];
}

uint32_t WorldLight::bends(uint32_t number)
{
    struct Plant
    {
        uint16_t number;
        uint8_t what;
    };
    static constexpr Plant kPlants[] = {
#include "render/plants.inc"
    };
    if (!g.blows)
    {
        return 0;
    }
    const Plant* p = std::lower_bound(std::begin(kPlants), std::end(kPlants), number, [](const Plant& a, uint32_t n) { return a.number < n; });
    return p != std::end(kPlants) && p->number == number ? p->what : 0;
}

float WorldLight::bent(uint32_t what, float row, int32_t x, int32_t y)
{
    // A gust goes over the land, and no two trees next to each other move alike.
    const uint32_t own = (static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u) >> 7;
    const uint32_t when = static_cast<uint32_t>((x * 3 + y * 2) / 64) + own % 11;
    const uint32_t foot = static_cast<uint32_t>(std::clamp(nearest(row * 2.0f) + 2048, 0, 8191));
    return static_cast<float>(2u + (foot | (when & 63) << 13 | what << 19));
}

float WorldLight::middle(float at, float half, float wide, float row, int32_t x, int32_t y)
{
    const float push = g.haveOrigin ? Brush::pushed(x, y, g.worldX + (at + half) * static_cast<double>(g.zoom), g.worldY + row * static_cast<double>(g.zoom), 0.5 * wide) : 0.0f;
    return push == 0.0f ? at : at + 16384.0f * (64.0f + std::round(60.0f * push));
}

void WorldLight::drawn(const Drawing& what, float left, float top, float right, float bottom, float row, bool flat, float lit, uint8_t stays)
{
    g.light.shines = g.light.shines || (what.what & Drawing::Shines) != 0;
    if (!(row > -8000.0f))
    {
        return;
    }
    const bool room = (what.what & (Drawing::Shines | Drawing::Doorway)) == Drawing::Doorway, lights = (what.what & (Drawing::Shines | Drawing::Doorway)) != 0;
    for (size_t i = 0; i < std::size(what.light) && lights && !(what.what & Drawing::Trunk); ++i)
    {
        const DDrawRhi::AncariaPack::Light& l = what.light[i];
        if (!l.radius || g.own.size() >= 256 || (room && lit < 0.02f))
        {
            break;
        }
        const float s = g.scale / g.zoom, y = top * g.scale + 0.5f * l.y * s, strength = (room ? 1.4f * lit : 0.55f) / 255.0f;
        // On what is painted lying down (Floor) it stands a little over the spot it is painted at; in a room behind an open door (Doorway)
        // over the floor seen through it, behind the wall's own line.
        const float foot = room ? y + 40.0f * s : what.what & Drawing::Floor ? y + 64.0f * s : flat ? y + 14.0f * s : std::max(row * g.scale, y + 14.0f * s);
        g.own.push_back({left * g.scale + 0.5f * l.x * s, y, foot, l.radius * s,
            l.red * strength, l.green * strength, l.blue * strength, what.number + static_cast<uint32_t>(i) * 37u, room ? Luce::Lamp::Free : stays});
    }
    if (g.haveOrigin && Smoke::burns(what.number))
    {
        const double z = g.zoom;
        Smoke::over(what.number, g.worldX + left * z, g.worldY + top * z, g.worldY + row * z);
    }
    if (g.haveOrigin && Smoke::sheds(what.number))
    {
        const double z = g.zoom;
        Smoke::tree(what.number, g.worldX + left * z, g.worldY + top * z, (right - left) * z, (bottom - top) * z, g.worldY + row * z);
    }
    if (what.what & Drawing::Lantern && right - left < 60.0f / g.zoom)
    {
        g.lanterns.push_back({left, top, right - left, bottom - top, row});
    }
    Luce::Root root;
    if (what.what & Drawing::Trunk && g.light.roots < Luce::kRoots &&
        Luce::root(root, what.trunk, left * g.scale, top * g.scale, 0.5f * g.scale / g.zoom, row * g.scale) &&
        root.x + root.halfWidth > 0.0f && root.x - root.halfWidth < Resolution::width() * g.scale &&
        root.row + root.depth > 0.0f && root.row < Resolution::height() * g.scale + 68.0f * g.scale / g.zoom)     // snow keeps clear of roots that far below it (luce.hlsl)
    {
        g.light.root[g.light.roots++] = root;
    }
}

namespace
{
    std::vector<uint16_t> g_tall;       // by the number of the drawing, the game's pixels; 0: not seen yet
}

void WorldLight::stood(uint32_t number, float height)
{
    if (number < 0x10000 && height > 1.0f && height < 4096.0f)
    {
        if (number >= g_tall.size())
        {
            g_tall.resize(size_t(number) + 1024);
        }
        g_tall[number] = static_cast<uint16_t>(height);
    }
}

void WorldLight::casts(IDirectDrawSurface7* sheet, float x, float y, float size, uint32_t cell, uint32_t number, float there)
{
    static int s_tries = 0;
    if (!Luce::outlined() && sheet && s_tries < 8)
    {
        ++s_tries;
        DDSURFACEDESC2 d = {};
        d.dwSize = sizeof(d);
        const HRESULT got = sheet->Lock(nullptr, &d, DDLOCK_READONLY | DDLOCK_WAIT, nullptr);
        if (FAILED(got))
        {
            LOG("Luce: the outlines of the trees' shadows can't be read ({:#x})", static_cast<uint32_t>(got));
        }
        else
        {
            const DWORD mask = d.ddpfPixelFormat.dwRGBAlphaBitMask, bits = d.ddpfPixelFormat.dwRGBBitCount;
            std::vector<uint8_t> dark(size_t(d.dwWidth) * d.dwHeight);
            unsigned long low = 0;
            if ((bits == 16 || bits == 32) && _BitScanForward(&low, mask))
            {
                for (DWORD row = 0; row < d.dwHeight; ++row)
                {
                    const uint8_t* line = static_cast<const uint8_t*>(d.lpSurface) + size_t(row) * d.lPitch;
                    for (DWORD i = 0; i < d.dwWidth; ++i)
                    {
                        const uint32_t p = bits == 16 ? reinterpret_cast<const uint16_t*>(line)[i] : reinterpret_cast<const uint32_t*>(line)[i];
                        dark[size_t(row) * d.dwWidth + i] = static_cast<uint8_t>((p & mask) / (mask >> 8 ? mask / 255.0 : 1.0));
                    }
                }
            }
            sheet->Unlock(nullptr);
            Luce::outlines(dark, d.dwWidth, d.dwHeight);
            if (Luce::outlined() || s_tries == 8)
            {
                LOG("Luce: the outlines of the trees' shadows ({}x{}, {} bits) {}", d.dwWidth, d.dwHeight, bits, Luce::outlined() ? "are there: they turn with the sun" : "are empty: the trees keep the light's own");
            }
        }
    }
    if (g.casts.size() < Luce::kCasts && cell < Luce::kOutlines)
    {
        const float drawn = 2.0f * size * g.zoom * Luce::outlineHeight(cell);
        if (number < g_tall.size() && g_tall[number] && drawn > 1.0f)
        {
            size *= std::clamp(g_tall[number] / drawn, 0.6f, 1.6f);
        }
        // After the point: how much of its shadow is missing (luce.hlsl, ombraChiome).
        g.casts.push_back({x * g.scale, y * g.scale, size * g.scale, static_cast<float>(cell) + 0.49f * (1.0f - std::clamp(there, 0.0f, 1.0f))});
    }
}

void WorldLight::doorway(float x0, float y0, float x1, float y1, float height, float sill, float wall, float lit)
{
    const float k = g.scale, width = Resolution::width() * k, tall = Resolution::height() * k;
    const Luce::Doorway door = {x0 * k, y0 * k, x1 * k, y1 * k, height * k, sill * k, wall * k, lit};
    const auto away = [&](const Luce::Doorway& d, float x, float y) { return std::abs(0.5f * (d.x0 + d.x1) - x) + std::abs(d.row0 + d.row1 - 2.0f * y); };
    const float reach = Luce::Doorway::kReach * door.height;
    if (std::abs(lit) < 0.01f || door.x1 < -reach || door.x0 > width + reach || std::max(door.row0, door.row1) + door.sill < -reach
        || std::min(door.row0, door.row1) > tall + reach)
    {
        return;
    }
    Luce::Doorway* last = nullptr;          // of a crowd of doors the ones farthest from the middle go
    for (uint32_t i = 0; i < g.light.doorways; ++i)
    {
        Luce::Doorway& d = g.light.doorway[i];
        if (away(d, 0.5f * (door.x0 + door.x1), 0.5f * (door.row0 + door.row1)) < 10.0f * k / g.zoom)
        {
            return;
        }
        last = !last || away(d, 0.5f * width, 0.5f * tall) > away(*last, 0.5f * width, 0.5f * tall) ? &d : last;
    }
    if (g.light.doorways < Luce::kDoorways)
    {
        g.light.doorway[g.light.doorways++] = door;
    }
    else if (away(door, 0.5f * width, 0.5f * tall) < away(*last, 0.5f * width, 0.5f * tall))
    {
        *last = door;
    }
}

void WorldLight::lamp(uint32_t id, float x, float y, float radius, float row, float size, uint8_t stays)
{
    if (radius > 10.0f)
    {
        g.lights.push_back({id, x, y, radius, row > -8000.0f ? row : y, size, stays});
    }
}

namespace
{
    // In a world without this light a lamp of ours goes into the game's own table, from which it falls on the next frame, as its lamps do (0041B170).
    void recordPlain(float x, float row, float radius)
    {
        auto* const light = const_cast<uint8_t*>(lightObject());
        if (!light || !tableFilled(light) || !(radius > 10.0f) || tableCount(light) < 0 || tableCount(light) >= 0x400)
        {
            return;
        }
        const float w = 0.5f * static_cast<float>(Resolution::width()), h = 0.5f * static_cast<float>(Resolution::height());
        const int32_t entry[3] = {static_cast<int32_t>(std::lround((x - w) * g.zoom + w)), static_cast<int32_t>(std::lround((row - h) * g.zoom + h)), static_cast<int32_t>(radius)};
        std::memcpy(const_cast<int32_t*>(tableEntry(light, tableCount(light))), entry, sizeof(entry));
        ++*reinterpret_cast<int32_t*>(light + 0xFE14);
    }
}

void WorldLight::torch(uint32_t id, float x, float row, float height)
{
    if (g.plain)
    {
        recordPlain(x, row, 270.0f);
        return;
    }
    if (height > 0.0f && g.torches.size() < 32)
    {
        g.torches.push_back({id, x, row, height});
    }
}

void WorldLight::lantern(uint32_t id, float x, float row, float height, float radius, const float (&color)[3])
{
    if (g.plain)
    {
        recordPlain(x, row, radius);
        return;
    }
    if (height > 0.0f && radius > 0.0f && g.torches.size() < 32)
    {
        g.torches.push_back({id, x, row, height, radius, {color[0], color[1], color[2]}});
    }
}

void WorldLight::beforeRecord()
{
    g.countBefore = tableCount(lightObject());
}

void WorldLight::afterRecord(float entryX, float entryY)
{
    const uint8_t* light = lightObject();
    const int32_t count = tableCount(light);
    if (g.tableWrong || !tableFilled(light) || count == g.countBefore)
    {
        return;
    }
    // Whatever came in while this object was drawn is the object's.
    const bool more = g.countBefore >= 0 && count > g.countBefore && count <= 1024;
    for (int32_t i = g.countBefore; more && i < count; ++i)
    {
        g.fromStatics.push_back(i);
    }
    const int32_t* e = more ? tableEntry(light, g.countBefore) : nullptr;
    const float dx = e ? static_cast<float>(e[0]) - entryX : 0.0f, dy = e ? static_cast<float>(e[1]) - entryY : 0.0f;
    // The table counts from the corner the view had at the world's last step: the draw lists' while the hero stands, some pixels
    // beside it on the way, the same for all the lights of a frame.
    if (!e || std::abs(dx) > 400.0f || std::abs(dy) > 400.0f || (g.offsetNow && std::abs(dx - g.offsetX) + std::abs(dy - g.offsetY) > 8.0f))
    {
        if (!g.offsetBad && g.wrongFrames < 3)
        {
            LOG("Luce: a light of the game's table is not where it should be (count {} after {}, offset {}, {} against {}, {})", count,
                g.countBefore, dx, dy, g.offsetX, g.offsetY);
        }
        g.offsetBad = true;
        return;
    }
    if (g.offsetNow)
    {
        return;
    }
    if (!g.offsetKnown)
    {
        g.offsetKnown = true;
        LOG("Luce: the game's table of lights counts from ({}, {}) of the draw lists", dx, dy);
    }
    g.offsetNow = true;
    g.offsetX = dx;
    g.offsetY = dy;
}

namespace
{
    // The wind the game bends its flames with turns once a day: strong to the left at midnight, hardly any at noon; the rain never falls quite straight.
    float windOf(float hour)
    {
        const float minutes = hour * 60.0f, blows = (2.0f * std::abs(minutes / 1439.0f - 0.5f) + 0.2f) * std::cos(0.0043641417f * minutes), wind = -0.26f * std::tanh(blows * 1.5f);
        // Where it turns, at six in the morning and in the evening, it dies down for half a minute before and after.
        const float calm = std::min(std::abs(wind) / 0.0105f, 1.0f);
        return std::copysign(std::max(std::abs(wind), 0.07f * calm * (2.0f - calm)), wind);
    }

    // What the sky does. The game moves its numbers slowly (a rain takes half a minute to fall in full); the ground gets wet in
    // about as long and takes a little more than a minute to dry. `anew`: the calendar has leapt (a game loaded, the light off for long): what lies on the ground
    // is what this weather would have left there by now.
    void weatherNow(const uint8_t* light, Luce::View& v, float passed, bool anew)
    {
        const auto now = [light](size_t at, float most) { return skyNow(light, at, most); };
        const float w = static_cast<float>(Resolution::width()) * g.scale, h = static_cast<float>(Resolution::height()) * g.scale;
        const auto takes = [&v](float x, float y) { return Snowfall::takes((x + v.originX) / v.art, (y + v.originY) / v.art); };
        const bool placed = !v.dungeon && g.haveOrigin;
        const float here = placed ? takes(w * 0.5f, h * 0.5f) : 0.0f;
        v.painted = placed ? Snowfall::painted((w * 0.5f + v.originX) / v.art, (h * 0.5f + v.originY) / v.art) : 0.0f;
        // The game's weather, or what a key asked for.
        const Weather::Sky sky = Weather::now({Config::debug.rain >= 0 ? 0.01f * static_cast<float>(Config::debug.rain) : now(0x1C, 1200.0f), now(0x17C, 80.0f),
            now(0x9154, 1200.0f), windOf(v.hour)},
            {placed ? here : 1.0f, v.painted, placed ? Snowfall::rains((w * 0.5f + v.originX) / v.art, (h * 0.5f + v.originY) / v.art) : 1.0f, v.dungeon}, g.minute, passed, anew,
            Config::render.weather && Config::debug.rain < 0);
        v.rain = v.dungeon ? 0.0f : sky.rain;
        v.fog = v.dungeon ? 0.0f : sky.fog;
        v.snow = v.dungeon ? 0.0f : sky.snow;
        v.wind = sky.wind;
        // Where snow lies what comes down is snow: no rain on white ground. `v.cover` is still the last frame's.
        if (const float lies = placed && !anew ? std::clamp((v.cover * here - 0.20f) / 0.25f, 0.0f, 1.0f) : 0.0f; lies > 0.0f)
        {
            v.snow = std::max(v.snow, v.rain * lies);
            v.rain *= 1.0f - lies;
        }
        if (static DWORD s_told = 0; Config::debug.d3dStats && GetTickCount() - s_told > 5000)
        {
            s_told = GetTickCount();
            LOG("Sky: day {}, {:.2f} h, rain {:.2f} (the game's {:.2f}), fog {:.2f} ({:.2f}), snow {:.2f} ({:.2f}), wind {:.2f}", g.day, std::fmod(g.minute / 60.0, 24.0), v.rain,
                now(0x1C, 1200.0f), v.fog, now(0x17C, 80.0f), v.snow, now(0x9154, 1200.0f), v.wind);
        }
        // Ancaria's own snowfalls. Where one comes down the game's rain is snow too.
        const Weather::Kind asked = Weather::asked();
        const Snowfall::Wish wish = asked == Weather::Natural ? Snowfall::Wish::Calendar : asked == Weather::Snow ? Snowfall::Wish::Snow
            : asked == Weather::Blizzard ? Snowfall::Wish::Blizzard : asked == Weather::Fog ? Snowfall::Wish::Lies : Snowfall::Wish::None;
        const float step = std::clamp(passed, 0.0f, 5.0f);      // the world stood still for the rest of it
        const Snowfall::Sky& snow = Snowfall::now(static_cast<Snowfall::Mode>(Config::render.snow), g.minute, step, anew, wish, v.snow);
        const float snows = snow.falls * here;
        v.cover = placed ? snow.cover : 0.0f;
        for (int i = 0; v.cover > 0.0f && i < 4; ++i)
        {
            v.climate[i] = takes(i & 1 ? w : 0.0f, i & 2 ? h : 0.0f);
        }
        const float turned = std::min(3.0f * snows, 1.0f);
        v.snow = std::max({v.snow, snows, v.rain * turned});
        v.rain *= 1.0f - turned;
        v.overcast = std::max(std::min(v.rain * 2.5f, 1.0f), 0.8f * std::min(v.snow * 2.5f, 1.0f));
        // A downpour, the kind that brings lightning (storm.cpp), comes out of black clouds.
        const float pours = std::clamp((v.rain - 0.62f) / 0.30f, 0.0f, 1.0f);
        v.gloom = pours * pours * (3.0f - 2.0f * pours);
        // Under the ground it goes on raining, or drying, up there.
        const float drops = v.dungeon ? sky.rain : v.rain;
        const bool falls = drops > 0.02f;
        g.wet = anew ? (falls ? 1.0f : 0.0f) : std::clamp(g.wet + step * (falls ? (0.4f + drops) / 25.0f : -1.0f / 75.0f), 0.0f, 1.0f);
        v.wet = v.dungeon ? 0.0f : g.wetHeld >= 0.0 ? static_cast<float>(g.wetHeld) : g.wet;
        // The drops lean from the world's origin on, thousands of pixels from here, and the flakes drift as long as their clock goes (luce.hlsl): with a
        // wind that changes all of them would fly off to the side. What it changes is made up for in the middle of the picture; and harder than the
        // game ever has it, it carries the flakes along, and hurls them down.
        const float clock = std::fmod(v.seconds, 1021.0f);
        g.slips = anew || v.rain <= 0.0f ? 0.0 : g.slips + (v.originY + 0.5 * h) / (0.5 * v.art) * (v.wind - g.windBefore);
        const float harder = std::max(std::abs(v.wind) - 0.26f, 0.0f), moment = std::clamp(passed, 0.0f, 0.25f);
        const bool begins = anew || v.snow <= 0.0f || clock < g.clockBefore;
        v.driftPace = v.wind * (1.0f + 10.0f * harder);
        v.fallPace = 5.0f * harder;
        g.drift = begins ? static_cast<double>(v.wind) * clock : g.drift + moment * v.driftPace;
        g.fell = begins ? 0.0 : g.fell + moment * v.fallPace;
        g.windBefore = v.wind;
        g.clockBefore = clock;
        v.slips = static_cast<float>(g.slips);
        v.drift = static_cast<float>(g.drift);
        v.fell = static_cast<float>(g.fell);
        RainSound::now(v.rain);
        const Storm::Flash flash = Storm::now(v.rain, passed, asked == Weather::Thunder && !v.dungeon);
        v.flash = v.dungeon ? 0.0f : flash.bright;
        v.flashAzimuth = flash.azimuth;
        v.flashSlope = flash.slope;
    }
}

const Luce::View* WorldLight::endFrame()
{
    if (!g.active)
    {
        return nullptr;
    }
    g.active = false;
    const uint8_t* light = lightObject();
    Luce::View& v = g.light;
    v.art = g.scale / g.zoom;
    v.dungeon = light[0x9E0C] != 0;
    Echo::now(v.dungeon);
    const double now = secondsNow();
    v.seconds = motionSeconds(now);
    const float target = hourNow(light);
    const float passed = static_cast<float>(now - g.lastFrame);
    g.lastFrame = now;
    startGently(now);
    keepPace(now);
    float ahead = std::fmod(target - g.hour + 36.0f, 24.0f) - 12.0f;       // the short way round the clock
    if (passed < 0.5f && !v.dungeon)
    {
        ahead = std::clamp(ahead, -3.0f * passed, 3.0f * passed);
    }
    g.hour = std::fmod(g.hour + ahead + 24.0f, 24.0f);
    v.hour = g.hour;
    // Around midnight the clock can be a day ahead of the hour shown.
    Panes::at(g.day + (target - g.hour > 12.0f ? 1 : target - g.hour < -12.0f ? -1 : 0), v.hour, v.dungeon, lampsShine());
    v.wildlife = Config::render.wildlife;
    const bool anew = calendarNow(target);
    weatherNow(light, v, passed, anew);
    if (v.dungeon || g.haveOrigin)
    {
        Luce::snowLies(v.cover);
    }
    g.shown = true;
    v.placed = g.haveOrigin;
    if (!g.haveOrigin)
    {
        v.originX = v.originY = 0.0f;
    }
    gatherLamps(light, v);
    // All of it was drawn beside its place: so are the lamps and the roots, and the picture looks at another corner.
    const float sx = g_walks.shiftX, sy = g_walks.shiftY;
    for (uint32_t i = 0; i < v.lamps; ++i)
    {
        v.lamp[i].x += sx;
        v.lamp[i].row += sy;
    }
    for (uint32_t i = 0; i < v.roots; ++i)
    {
        v.root[i].x += sx;
        v.root[i].row += sy;
        v.root[i].ground += sy;
    }
    for (Luce::Cast& c : g.casts)
    {
        c.x += sx;
        c.row += sy;
    }
    v.casts = static_cast<uint32_t>(g.casts.size());
    v.cast = g.casts.data();
    for (uint32_t i = 0; i < v.doorways; ++i)
    {
        v.doorway[i].x0 += sx;
        v.doorway[i].x1 += sx;
        v.doorway[i].row0 += sy;
        v.doorway[i].row1 += sy;
    }
    if (g.haveOrigin)
    {
        g.worldX -= static_cast<double>(sx) / v.art;
        g.worldY -= static_cast<double>(sy) / v.art;
        v.cornerX = g.worldX;
        v.cornerY = g.worldY;
        v.originX = static_cast<float>(g.worldX * v.art);
        v.originY = static_cast<float>(g.worldY * v.art);
    }
    // The names over things go along: on whole pixels while the view rests, as sharp as they are, and where the world is while it goes on.
    const auto along = [](float shift, float rest) {
        const float whole = std::round(shift / g.scale);
        return whole + g_walks.glides * ((shift + rest) / g.scale - whole);
    };
    WorldLabels::beside(along(sx, g_walks.restX), along(sy, g_walks.restY));
    // The trails fill in some eighty seconds of thick snow, in seven minutes of wind alone. The next frame's models tread on this one's snow.
    Footprints::gather(v, static_cast<float>(Resolution::width()) * g.scale, static_cast<float>(Resolution::height()) * g.scale);
    // On the snow the game has painted, in the north, too.
    const bool cold = v.cover > 0.12f || v.painted > 0.1f;
    Footprints::frame(cold, cold && Config::render.smoke, Config::render.dust && !v.dungeon && g.haveOrigin, !v.dungeon && g.haveOrigin, v.wet, passed, v.snow / 80.0f + 1.0f / 420.0f, anew);
    Mounts::frame(g_walks.rider ? g_walks.followed : 0, g_walks.rider, static_cast<float>(v.cornerX + 0.5 * Resolution::width() * g.scale / v.art),
        static_cast<float>(v.cornerY + 0.5 * Resolution::height() * g.scale / v.art));
    Smoke::gather(v, static_cast<float>(Resolution::width()) * g.scale, static_cast<float>(Resolution::height()) * g.scale, now);
    Shoal::gather(v, static_cast<float>(Resolution::width()) * g.scale, static_cast<float>(Resolution::height()) * g.scale, now);
    Roofs::gather(v, static_cast<float>(Resolution::width()) * g.scale, static_cast<float>(Resolution::height()) * g.scale);
    if (!g.logged || v.dungeon != g.dungeonLogged)
    {
        g.logged = true;
        g.dungeonLogged = v.dungeon;
        LOG("Luce: first frame {} at {:.2f} h, {} rows of tiles, {} lights of static objects, {} lanterns, {} lamps, {} roots, {:.2f} "
            "pixels per pixel of the art", v.dungeon ? "in a dungeon" : "under the sky", v.hour, g.rows.size(), g.lights.size(),
            g.lanterns.size(), v.lamps, v.roots, v.art);
    }
    if (Config::debug.d3dStats)
    {
        const DWORD tick = GetTickCount();
        if (static_cast<int>(tick - g.nextLog) >= 0)
        {
            g.nextLog = tick + 5000;
            std::string others;
            for (const std::string& one : g.tableLights)
            {
                others += (others.empty() ? "; the game's: " : ", ") + one;
            }
            const auto known = std::count_if(v.lamp, v.lamp + v.lamps, [](const Luce::Lamp& l) { return l.wall >= 0.0f; });
            LOG("Luce: {:.2f} h, {} lamps ({} of the map's list), {} roots, {} prints in the snow, {} smokes, {:.3f} ms on the graphics card{}", v.hour, v.lamps, known, v.roots,
                v.prints, v.puffs, Luce::milliseconds(), others);
            if (Config::debug.passes)
            {
                Luce::profile(true);
                DDrawRhi::Context::timeParts(true);
                std::string costs;
                for (const auto& [name, ms] : DDrawRhi::Context::parts())
                {
                    costs += std::format("{} {:.3f}, ", name, ms);
                }
                for (const auto& [name, ms] : Luce::profiled())
                {
                    costs += ms > 0.0f ? std::format("; {} {:.3f}", name, ms) : "";
                }
                LOG("Luce: passes: {}", costs);
            }
        }
    }
    return &v;
}
