// Walking on keys and fighting with the mouse's buttons (key_play.h; RE_NOTES.md "Orders of the mouse").
#include "controller/key_play.h"
#include "controller/aim_assist.h"
#include "controller/controller.h"
#include "controller/inject.h"
#include "controller/ui_nav.h"
#include "display/focus.h"
#include "display/resolution.h"
#include "game/fishing.h"
#include "game/things.h"
#include "log.h"
#include "overlay/overlay.h"
#include "patch.h"
#include "render/frame_hooks.h"
#include "render/target_glow.h"
#include "sacred/engine.h"
#include "sacred/mouse.h"
#include "sacred/object.h"
#include "sacred/ui.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/input.h"
#include "sig.h"
#include "ui/ui_canvas.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string_view>
#include <vector>

namespace
{
    using namespace Sacred;

    // Of a creature: what it is about, for whom, and what it does right now.
    constexpr size_t kIntends = 0xFC, kFor = 0x104, kDoes = 0x150;
    enum : uint16_t { Idle = 0, Walks = 1 };
    constexpr uint32_t kUse = 7;                    // cOrder::type: to somebody or something, whose number goes where a walk has its x; for an enemy that is a fight

    constexpr double kReach = 130.0;                // world units, if the game's own answer is not there
    constexpr double kGive = 25.0;                  // what is a little too far is reached with the swing
    constexpr double kStep = 190.0;                 // three tiles and a half: so near the hero steps up to him, if no key has him
    constexpr double kShot = 1500.0;
    constexpr float kMeleeCone = 50.0f, kShotCone = 8.0f, kArtCone = 16.0f;     // degrees on the screen to either side of the line through the pointer
    constexpr float kTouch = 0.022f;                // of the screen's height: so near the pointer one is as good as under it
    constexpr DWORD kAgain = 50, kStuck = 700, kStall = 90, kArtAgain = 150;    // milliseconds

    // How near two creatures stand when one strikes the other (thiscall on the one, the other -> world units).
    Thiscall<int32_t(cCreature* self, cCreature* other)> g_reachOf{};
    Thiscall<uint32_t(cCreature* self)> g_shootsWith{};             // a bow, a crossbow, a gun in his hands
    // Whether nothing stands between two places (thiscall on who looks; both places, whose number does not count, 1 for a shot: it passes over what is low).
    struct Place { uint32_t sector; int32_t x, y; uint32_t floor; };    // cObject +18
    Thiscall<uint32_t(cCreature* self, Place from, Place to, uint32_t except, uint32_t shot)> g_clear{};
    uintptr_t g_heldCall = 0;                                       // the walk's question whether the button is still down
    uintptr_t g_actionPicture = 0;                                  // where the pointer over the world becomes the hand

    const Sig::Entry kSigs[] = {
        {"reach of a creature", "83 EC 0C 55 8B 6C 24 14 56 B8 82 00 00 00 57 89 4C 24 0C 89 44 24 10 89 44 24 14", 0, Sig::Take::Match, &g_reachOf},                     // 004DBC60
        {"shoots", "56 57 8B F9 8B 87 D4 01 00 00 85 C0 74 3D 8B 0D ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 8B F0 85 F6 74 2B", 0, Sig::Take::Match, &g_shootsWith},                 // 0054A2A0
        {"clear way", "81 EC A4 00 00 00 53 55 56 8B E9 8D 84 24 B4 00 00 00 57 33 F6 50 8D 4C 24 58", 0, Sig::Take::Match, &g_clear},                                       // 004FCC80
        {"walk's held button", "8B C8 E8 ?? ?? ?? ?? 84 C0 75 0E 66 C7 85 52 01 00 00 02 00", 2, Sig::Take::Match, &g_heldCall},                                          // 004F681A
        {"pointer's hand", "68 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B C8 E8 ?? ?? ?? ?? 89 44 24 10 8B 74 24 34 8B 6C 24 18", 0, Sig::Take::Match, &g_actionPicture},               // 00612CBC
    };

    std::atomic<bool> g_down[4] = {};               // up, left, down, right: the window's thread writes them, the rest is the presenting one's, where the game has its events too
    bool g_walks = false;
    int32_t g_lastX = 0, g_lastY = 0;
    DWORD g_checked = 0;
    bool g_strikes = false, g_casts = false;        // a button is ours
    bool g_fishes = false;                          // the left one has thrown the line, or pulled it in (game/fishing.h)
    uint32_t g_struck = 0;                          // whom the last order was for
    DWORD g_ordered = 0;

    uint32_t g_target = 0;                          // for the glow
    // Where the hero walks to, in the screen's pixels: x << 32 | y; -1: after the pointer.
    std::atomic<int64_t> g_point{-1};

    template <class T>
    T& at(void* object, size_t offset)
    {
        return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
    }

    // The world takes the keys and the mouse: no menu, no message, nobody types, no window over all of it.
    bool world()
    {
        return Config::input.walk != KeyPlay::Mouse && Focus::foreground() && !Controller::drives() && UiState::mode() == UiState::Mode::Game && !UiState::inputBlocked() &&
            !UiState::typing() && !Overlay::isOpen() && !UiState::messageBox() && !UiState::escapeMenu() && !UiState::exclusiveWindow() && !UiNav::npcDialogOpen() && !UiNav::logBook();
    }

    // Whom the mouse commands: the hero, or what he rides.
    cCreature* commanded(cEngine*& engine)
    {
        engine = FrameHooks::engine();
        cObjectManager* const manager = cObjectManager::instance();
        if (!engine || !manager || (engine->flags & (cEngine::noWorldInput | cEngine::loading)) || (*Addr::g_worldInputFlags & 2))
        {
            return nullptr;
        }
        cCreature* const hero = manager->hero();
        return hero && hero->health > 0 ? manager->creature(engine->controlled) : nullptr;
    }

    // Where the hero stands on the screen (cEngine::viewOffset).
    void ground(cEngine* engine, float& x, float& y)
    {
        int ox = 0, oy = 0;
        engine->viewOffset(ox, oy);
        x = Resolution::width() * 0.5f - 2.0f * ox;
        y = Resolution::height() * 0.5f - 2.0f * oy;
    }

    void pointer(int& x, int& y)
    {
        const cMouse* const mouse = cMouse::instance();
        x = UiCanvas::toPhysicalX(mouse->x);
        y = UiCanvas::toPhysicalY(mouse->y);
    }

    // The creature's own order handler, past cEngine::sendOrder, which moves a walk's goal to where one can stand.
    void give(cCreature* creature, cOrder& order)
    {
        using Fn = void(__fastcall*)(cCreature*, void*, cOrder*);
        (*reinterpret_cast<Fn* const*>(creature))[6](creature, nullptr, &order);
    }

    // ---- Walking ----

    void walkOrder(cEngine* engine, cCreature* creature, bool stop)
    {
        cOrder order;
        order.type = cOrder::move;
        if (!stop)
        {
            const int64_t p = g_point;
            cWorldView* const view = engine->worldView();
            if (!view)
            {
                return;
            }
            WorldPoint to{};
            view->vtable->screenToWorld(view, nullptr, static_cast<int>(p >> 32), static_cast<int>(static_cast<int32_t>(p)), &to);
            order.mode = cOrder::walk;
            order.x = to.x;
            order.y = to.y;
            order.follow = 1;
        }
        engine->sendOrder(creature, order);
    }

    void stopWalking(cEngine* engine, cCreature* creature, bool order)
    {
        if (!g_walks)
        {
            return;
        }
        g_walks = false;
        g_point = -1;
        if (order && engine && creature)
        {
            walkOrder(engine, creature, true);
        }
    }

    void walk(cEngine* engine, cCreature* creature)
    {
        float dx = static_cast<float>(g_down[3]) - static_cast<float>(g_down[1]), dy = static_cast<float>(g_down[2]) - static_cast<float>(g_down[0]);
        if (dx == 0.0f && dy == 0.0f)
        {
            stopWalking(engine, creature, true);
            return;
        }
        // On the slant he goes along the map's own axes, as the walls, the roads and the corridors do: two to the side, one up.
        if (dx != 0.0f && dy != 0.0f)
        {
            dy *= 0.5f;
        }
        const float ahead = Resolution::height() * 0.16f / std::sqrt(dx * dx + dy * dy);
        float x, y;
        ground(engine, x, y);
        g_point = static_cast<int64_t>(std::lround(x + dx * ahead)) << 32 | static_cast<uint32_t>(std::lround(y + dy * ahead));
        const DWORD now = GetTickCount();
        if (g_walks && now - g_checked < kStall)
        {
            return;
        }
        const bool stands = creature->x == g_lastX && creature->y == g_lastY;
        if (!g_walks || stands)
        {
            g_walks = true;
            walkOrder(engine, creature, false);
        }
        g_lastX = creature->x;
        g_lastY = creature->y;
        g_checked = now;
    }

    // ---- Fighting ----

    double turn(double ax, double ay, double bx, double by)
    {
        return std::atan2(ax * by - ay * bx, ax * bx + ay * by) * 57.29578;
    }

    // Degrees between the line one sees, from the hero's body along d, and somebody at c from it; 0 when it goes through the middle of his picture.
    double beside(double dx, double dy, double cx, double cy, const AimAssist::Target& t)
    {
        if (std::hypot(dx, dy) < 8.0 || std::hypot(cx, cy) < 4.0)
        {
            return 0.0;
        }
        const double w = t.width * 0.25, h = t.height * 0.25;
        double half = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            half = std::max(half, std::abs(turn(cx, cy, cx + (i & 1 ? w : -w), cy + (i & 2 ? h : -h))));
        }
        return std::max(0.0, std::abs(turn(dx, dy, cx, cy)) - std::min(half, 30.0));
    }

    bool clear(cCreature* hero, cCreature* other, bool shoots)
    {
        const Place &from = at<Place>(hero, 0x18), &to = at<Place>(other, 0x18);
        return !g_clear.address || (g_clear(hero, from, to, shoots ? hero->id : other->id, shoots) & 0xFF);
    }

    // The ground a strike at nobody goes to: as far below the pointer as the hero's feet are below his middle, so he strikes where the pointer seems to be.
    WorldPoint aimed(cEngine* engine, int px, int py)
    {
        float hx, hy, gx, gy;
        AimAssist::hero(hx, hy);
        ground(engine, gx, gy);
        WorldPoint to{};
        engine->worldView()->vtable->screenToWorld(engine->worldView(), nullptr, px, py + std::lround(std::clamp(gy - hy, 0.0f, Resolution::height() * 0.12f)), &to);
        return to;
    }

    // Whom a strike toward the pointer is for: who stands under it, else the nearest that way whom the weapon reaches. 0: nobody.
    uint32_t aim(cEngine* engine, cCreature* hero, int px, int py, bool art)
    {
        cObjectManager* const manager = cObjectManager::instance();
        float hx, hy;
        if (!engine->worldView() || !manager || !AimAssist::hero(hx, hy))
        {
            return 0;
        }
        const bool shoots = art || (g_shootsWith.address && (g_shootsWith(hero) & 0xFF));
        const bool steps = !g_down[0] && !g_down[1] && !g_down[2] && !g_down[3];
        const auto reaches = [&](cCreature* c, double more) {
            return std::hypot(static_cast<double>(c->x) - hero->x, static_cast<double>(c->y) - hero->y) <= (g_reachOf.address ? g_reachOf(hero, c) : kReach) + more;
        };
        if (const uint32_t under = AimAssist::at(px, py); under && AimAssist::hostile(under))
        {
            if (cCreature* const c = manager->creature(under); c && (shoots || steps || reaches(c, kGive)))
            {
                return under;
            }
        }
        const double cone = art ? kArtCone : shoots ? kShotCone : kMeleeCone;
        std::vector<AimAssist::Target> all;
        AimAssist::list(AimAssist::Kind::Enemy, static_cast<float>(Resolution::width()), all);
        struct Candidate
        {
            cCreature* who;
            double score;
        };
        std::vector<Candidate> found;
        for (const AimAssist::Target& t : all)
        {
            cCreature* const c = manager->creature(t.id);
            if (!c || c->floor != hero->floor)
            {
                continue;
            }
            const double away = std::hypot(static_cast<double>(c->x) - hero->x, static_cast<double>(c->y) - hero->y), off = beside(px - hx, py - hy, t.x - hx, t.y - hy, t);
            const double miss = std::hypot(std::max(0.0f, std::abs(px - t.x) - t.width * 0.5f), std::max(0.0f, std::abs(py - t.y) - t.height * 0.5f));
            const bool touched = miss < Resolution::height() * kTouch;
            if ((off > cone && !touched) || (shoots ? away > kShot : !reaches(c, steps ? kStep : kGive)))
            {
                continue;
            }
            // Whom the pointer all but touches comes first; of two as good he stays with the one he is at.
            found.push_back({c, touched ? miss - 1e6 : (away + 60.0) * (1.0 + 1.5 * off / cone) * (t.id == g_struck ? 0.7 : 1.0)});
        }
        std::sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
        for (size_t i = 0; i < found.size() && i < 4; ++i)
        {
            if (clear(hero, found[i].who, shoots))
            {
                return found[i].who->id;
            }
        }
        return 0;
    }

    void strike(cEngine* engine, cCreature* creature)
    {
        cCreature* const hero = cObjectManager::instance()->hero();
        int px, py;
        pointer(px, py);
        const uint32_t target = aim(engine, hero, px, py, false);
        g_target = target;
        // At the end of a swing the game itself goes on, while the button is down, with whom it finds under the pointer.
        target ? AimAssist::pickTarget(target) : AimAssist::pickNothing();
        const uint16_t does = at<uint16_t>(hero, kDoes), intends = at<uint16_t>(hero, kIntends);
        const DWORD now = GetTickCount(), since = now - g_ordered;
        // An order he is still at would begin from the start again: he turns first, and only then swings.
        const bool rests = does == Idle && (intends == 0 || since > kStuck), elsewhere = (does == Idle || does == Walks) && target != g_struck;
        if (g_ordered && !(since >= kAgain && (rests || elsewhere)))
        {
            return;
        }
        cOrder order;
        if (target)
        {
            WorldPoint to{};
            engine->worldView()->vtable->screenToWorld(engine->worldView(), nullptr, px, py, &to);
            order.type = kUse;
            order.x = static_cast<int32_t>(target);
            order.y = to.x;
            order.follow = static_cast<uint32_t>(to.y);
            give(hero, order);
        }
        else if (creature == hero)
        {
            // A walk with Ctrl down is a blow where he stands.
            const WorldPoint to = aimed(engine, px, py);
            order.type = cOrder::move;
            order.mode = cOrder::walk;
            order.x = to.x;
            order.y = to.y;
            const bool held = Inject::held(VK_CONTROL);
            Inject::hold(VK_CONTROL, true);
            // A swing keeps whom the last one was for, and at somebody dead he does not swing. (A shot has its x there: 0x4DD064.)
            at<uint32_t>(hero, kFor) = 0;
            give(hero, order);
            Inject::hold(VK_CONTROL, held);
        }
        g_struck = target;
        g_ordered = now ? now : 1;
        if (Config::debug.uiTrace)
        {
            LOG("Key play: strike at {} from doing {} about {}, phase {}", target, does, intends, at<uint16_t>(hero, kIntends + 2));
        }
    }

    // The art again and again while the right button is down and there is somebody that way.
    void cast(cEngine* engine)
    {
        cCreature* const hero = cObjectManager::instance()->hero();
        int px, py;
        pointer(px, py);
        const uint32_t target = aim(engine, hero, px, py, true);
        g_target = target;
        target ? AimAssist::pickTarget(target) : AimAssist::pickGame();
        const uint16_t does = at<uint16_t>(hero, kDoes);
        const DWORD now = GetTickCount();
        if (!target || now - g_ordered < kArtAgain || (does != Idle && does != Walks))
        {
            return;
        }
        g_ordered = now;
        struct
        {
            uintptr_t vtable = Addr::cEventMouseDown_vtable;
            uint32_t button = 2;
            int32_t x = 0, y = 0;
            uint32_t rest[4] = {};
        } event;
        event.x = cMouse::instance()->x;
        event.y = cMouse::instance()->y;
        Addr::cEngine_worldMouse(engine, reinterpret_cast<cEvent*>(&event), 0);
    }

    void letGo()
    {
        if (g_strikes || g_casts)
        {
            g_strikes = g_casts = false;
            g_target = 0;
            g_struck = 0;
            AimAssist::pickGame();
        }
    }

    void tick()
    {
        cEngine* engine = nullptr;
        cCreature* const creature = world() ? commanded(engine) : nullptr;
        if (!creature)
        {
            letGo();
            stopWalking(engine, nullptr, false);
            if (!world())
            {
                for (std::atomic<bool>& down : g_down)
                {
                    down = false;
                }
            }
        }
        else
        {
            const uint16_t buttons = cMouse::instance()->flags;
            if ((g_strikes && !(buttons & cMouse::leftHeld)) || (g_casts && !(buttons & cMouse::rightHeld)))
            {
                letGo();
            }
            if (g_strikes || g_casts)
            {
                if (Config::debug.uiTrace)
                {
                    static uint64_t s_was = 0;
                    cCreature* const hero = cObjectManager::instance()->hero();
                    const uint64_t is = at<uint32_t>(hero, kIntends) | static_cast<uint64_t>(at<uint32_t>(hero, kDoes)) << 32;
                    if (is != s_was)
                    {
                        s_was = is;
                        LOG("Key play: about {}.{}, does {}.{}, whom {}", is & 0xFFFF, is >> 16 & 0xFFFF, is >> 32 & 0xFFFF, is >> 48, g_target);
                    }
                }
                stopWalking(engine, creature, false);
                g_strikes ? strike(engine, creature) : cast(engine);
            }
            else
            {
                walk(engine, creature);
            }
        }
    }

    // For looking at it: what he is about, what he does and how far he is with it, and the button, whenever one of them changes. How long a click
    // takes to become a blow is in the times of these lines.
    void watch()
    {
        static uint64_t s_was = 0;
        static bool s_down = false;
        cObjectManager* const manager = UiState::mode() == UiState::Mode::Game ? cObjectManager::instance() : nullptr;
        cCreature* const hero = manager ? manager->hero() : nullptr;
        if (!hero)
        {
            return;
        }
        const bool down = (cMouse::instance()->flags & cMouse::leftHeld) != 0;
        const uint64_t is = at<uint32_t>(hero, kIntends) | static_cast<uint64_t>(at<uint32_t>(hero, kDoes)) << 32;
        if (is != s_was || down != s_down)
        {
            LOG("Hero: about {}.{}, does {}.{}, button {}", is & 0xFFFF, is >> 16 & 0xFFFF, is >> 32 & 0xFFFF, is >> 48, down ? "down" : "up");
            s_was = is;
            s_down = down;
        }
    }

    // The walk after the pointer goes on while the button is down; one on the keys while they are.
    uint32_t __fastcall held(cMouse* mouse)
    {
        return g_point != -1 || (mouse->flags & cMouse::leftHeld) ? 1 : 0;
    }

    // Stand-in cMouse for the two places that walk after the pointer: they read +4 and +8.
    void* __cdecl followed()
    {
        thread_local int shadow[4];
        const int64_t p = g_point;
        if (p != -1)
        {
            shadow[1] = static_cast<int>(p >> 32);
            shadow[2] = static_cast<int32_t>(p);
        }
        else
        {
            pointer(shadow[1], shadow[2]);
        }
        return shadow;
    }

    // Over a door, stairs, a way out the pointer is the hand, though there is nothing to pick.
    bool handOverGround()
    {
        if (!g_actionPicture)
        {
            return false;
        }
        const auto* const code = reinterpret_cast<const uint8_t*>(g_actionPicture);
        const auto target = [&](size_t call) { return g_actionPicture + call + 5 + *reinterpret_cast<const int32_t*>(code + call + 1); };
        using Manager = void*(__cdecl*)();
        using Find = uint32_t(__fastcall*)(void*, void*, const char*);
        const char* const name = *reinterpret_cast<const char* const*>(code + 1);
        const auto* const image = static_cast<const uint8_t*>(cMouse::instance()->cursorImage);
        const uint32_t hand = reinterpret_cast<Find>(target(12))(reinterpret_cast<Manager>(target(5))(), nullptr, name);
        return image && hand && *reinterpret_cast<const uint32_t*>(image + 0x0C) == hand;
    }

    // What the game has keys for (the rows of the options' second page).
    constexpr std::string_view kGames = "1234567890 QWERBAIFCLM\tNHOSP";

    bool games(uint8_t key)
    {
        return kGames.find(static_cast<char>(key)) != std::string_view::npos || key == VK_F8 || key == VK_F9;
    }
}

void KeyPlay::install()
{
    Sig::resolve(kSigs);
    if (!possible())
    {
        LOG("Key play: not with this game");
        Config::input.walk = Mouse;
        return;
    }
    Patch::redirectCall(g_heldCall, reinterpret_cast<void*>(&held));
    for (int i : {0, 1})
    {
        if (const uintptr_t site = Addr::worldMouseReads[i])
        {
            Patch::redirectCall(site, reinterpret_cast<void*>(&followed));
        }
    }
    if (Config::input.walk != Mouse)
    {
        // Set by hand in the file: nothing of the game's stays on the keys he walks with.
        Keys::Map map = Keys::now();
        rearrange(map, Mouse, Config::input.walk);
        if (map != Keys::now())
        {
            Keys::write(map);
        }
    }
    LOG("Key play: {}", Config::input.walk == Letters ? "W A S D" : Config::input.walk == Arrows ? "the arrows" : "off, the mouse walks");
}

bool KeyPlay::possible()
{
    return g_heldCall && AimAssist::ready();
}

bool KeyPlay::on()
{
    return Config::input.walk != Mouse;
}

std::array<uint8_t, 4> KeyPlay::keys(int walk)
{
    if (walk == Arrows)
    {
        return {VK_UP, VK_LEFT, VK_DOWN, VK_RIGHT};
    }
    if (walk != Letters)
    {
        return {};
    }
    std::array<uint8_t, 4> keys = {'W', 'A', 'S', 'D'};
    constexpr UINT kPlaces[] = {0x11, 0x1E, 0x1F, 0x20};
    for (size_t i = 0; i < keys.size(); ++i)
    {
        if (const UINT key = MapVirtualKeyW(kPlaces[i], MAPVK_VSC_TO_VK); key >= 'A' && key <= 'Z')
        {
            keys[i] = static_cast<uint8_t>(key);
        }
    }
    return keys;
}

void KeyPlay::rearrange(Keys::Map& map, int from, int to)
{
    for (uint8_t key : keys(from))
    {
        if (key)
        {
            Keys::assign(map, key, key);
        }
    }
    const auto walks = keys(to);
    for (uint8_t key : walks)
    {
        if (!key || !games(map[key]))
        {
            continue;
        }
        for (uint8_t free : {'T', 'G', 'X', 'Z', 'V', 'Y', 'K', 'J', 'U'})
        {
            if (!games(map[free]) && std::find(walks.begin(), walks.end(), free) == walks.end())
            {
                Keys::assign(map, map[key], free);
                break;
            }
        }
    }
}

bool KeyPlay::key(uint8_t key, bool down)
{
    if (!key || Config::input.walk == Mouse)
    {
        return false;
    }
    const auto all = keys(Config::input.walk);
    const auto i = std::find(all.begin(), all.end(), key) - all.begin();
    if (i == 4 || (down ? !world() : !g_down[i]))
    {
        return false;
    }
    g_down[i] = down;
    return true;
}

bool KeyPlay::press(uint32_t button, bool down, int x, int y)
{
    if (Config::input.walk == Mouse || (button != 0 && button != 2))
    {
        return false;
    }
    if (!down)
    {
        const bool ours = button == 0 && (g_strikes || g_fishes);       // the game would send him walking to the pointer after a long one
        g_fishes = g_fishes && button != 0;
        if (button == 0 ? g_strikes : g_casts)
        {
            letGo();
        }
        return ours;
    }
    cEngine* engine = nullptr;
    cCreature* const creature = world() ? commanded(engine) : nullptr;
    const cMouse* const mouse = cMouse::instance();
    if (!creature || !engine->worldView() || mouse->heldItem || g_strikes || g_casts || Focus::keyDown(VK_MENU) || (button == 0 && Focus::keyDown(VK_SHIFT) && !g_walks))
    {
        return false;
    }
    if (button == 2)
    {
        const uint32_t target = aim(engine, cObjectManager::instance()->hero(), x, y, true);
        if (target)
        {
            AimAssist::pickTarget(target);
        }
        g_casts = true;
        g_ordered = GetTickCount();
        return false;
    }
    // With the rod in his hand a click on water casts the line.
    if (creature == cObjectManager::instance()->hero() && Things::inHand() && !AimAssist::at(x, y))
    {
        WorldPoint to{};
        engine->worldView()->screenToWorld(x, y, to);
        if (Fishing::pointed(engine, creature, to.x, to.y))
        {
            g_fishes = true;
            return true;
        }
    }
    if (const uint32_t under = AimAssist::at(x, y); under ? !AimAssist::hostile(under) : handOverGround())
    {
        return false;
    }
    g_strikes = true;
    g_ordered = 0;
    stopWalking(engine, creature, false);
    strike(engine, creature);
    return true;
}

void KeyPlay::onFrame()
{
    static bool s_glowed = false;
    if (Config::debug.uiTrace)
    {
        watch();
    }
    if (on() || g_walks || g_strikes || g_casts)
    {
        tick();
    }
    const uint32_t target = on() ? g_target : 0;
    if (target || s_glowed)
    {
        TargetGlow::target = target;
        s_glowed = target != 0;
    }
}
