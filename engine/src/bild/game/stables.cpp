// The stables of the hero (stables.h).
#include "pch.h"
#include "game/stables.h"
#include "game/creatures.h"
#include "game/language.h"
#include "game/script.h"
#include "game/steeds.h"
#include "log.h"
#include "sacred/engine.h"
#include "sacred/mouse.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "patch.h"
#include "render/world_light.h"
#include "sig.h"
#include "ui/note.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

namespace
{
    using namespace Sacred;
    using Creatures::at;
    using Creatures::put;

    // Those who deal in horses, by the number of the text that is their name: where they stand, the names of the towns, and what the stable costs.
    struct Keeper
    {
        uint32_t name;
        uint32_t town, toward;                      // a second one: it lies on the way there; below 10: there is no name, but for which of the two of Underworld it is
        int price;
    };
    constexpr Keeper kKeepers[] = {
        {17466, 97588940, 0, 4000},                 // Bellevue
        {17325, 1616948326, 0, 5000},               // Silver Creek
        {17621, 1616948326, 450102681, 5000},       // between Silver Creek and Porto Vallum
        {17315, 450102681, 0, 7000},                // Porto Vallum
        {17504, 51550537, 0, 8000},                 // Urkenburgh
        {17316, 2013075207, 0, 8000},               // Florentina
        {17317, 1412022744, 0, 12000},              // Crow's Rock
        {17624, 1410860043, 0, 12000},              // Wolfdale
        {17625, 235109596, 0, 14000},               // Slater's Grave
        {17318, 286514815, 0, 14000},               // Mascarell
        {17520, 411477460, 0, 16000},               // Tyr-Fasul
        {17322, 1766609937, 0, 18000},              // the oasis of Ahil-Tar
        {17319, 94615419, 0, 20000},                // Braverock
        {17622, 455073003, 0, 22000},               // Hedgenton
        {17623, 810313465, 0, 24000},               // Bravewall
        {17321, 432913625, 0, 26000},               // Mystdale
        {19588, 0, 1, 26000},                       // Underworld
        {19592, 0, 2, 26000},
    };

    // The window of the horse dealer (006BE6E0): the horse it shows, and who deals in it, 0 if the horse itself was clicked on. An object's place in the world.
    constexpr size_t kShows = 0x154, kDealer = 0x158, kOther = 0x570, kGold = 0x3EE, kPlace = 0x18, kPlaceSize = 13, kFacing = 0x70;
    constexpr int kReach = 30, kSearch = 16;        // tiles

    struct Spot                                     // where something is, in units of the world
    {
        uint16_t sector = 0, _02 = 0;               // 0: whichever it is
        int32_t x = 0, y = 0;
        uint8_t floor = 0, _0D[3] = {};
    };
    static_assert(sizeof(Spot) == 0x10);

    Thiscall<uint8_t(const cCreature* who, const Spot* where, uint32_t doors)> g_free{};
    Thiscall<uint8_t(cCreature* who, int32_t column, int32_t row, uint32_t floor, uint32_t tells)> g_move{};
    Thiscall<void(cUI_Window2* window, uint32_t horse, uint32_t dealer)> g_show{};      // the horse, if one was clicked on, else 0
    Thiscall<void(const cCreature* rider, uint32_t mount, int32_t* place, float* facing)> g_climb{};    // where somebody has to stand to get on
    Thiscall<void(cCreature* who, float x, float y, float z)> g_face{};                 // the way along the columns and along the rows, of length 1

    const Sig::Entry kSigs[] = {
        {"a creature can stand there", "A1 ?? ?? ?? ?? 83 EC 10 85 C0 56 57 8B F9 75 0D", 0, Sig::Take::Match, &g_free},                        // 004EBC40
        {"a creature is moved", "81 EC 9C 00 00 00 53 8B 9C 24 A8 00 00 00 55 8B E9 56 57 83 7D 0C 10", 0, Sig::Take::Match, &g_move},          // 0054D9D0
        {"where a rider gets on", "83 EC 3C 8B 44 24 40 53 56 57 6A 00 68 ?? ?? ?? ?? 8B D9", 0, Sig::Take::Match, &g_climb},                    // 0059A3E0
        {"a creature turns to", "83 EC 0C 8B 54 24 14 8B 44 24 10 89 54 24 04 89 44 24 00 8B 44 24 18 8D 54 24 00 6A 01 52", 0, Sig::Take::Match, &g_face},   // 0044DD90
        {"the horse dealer's window", "83 EC 08 53 55 56 8B F1 8B 0D ?? ?? ?? ?? 57 E8", 0, Sig::Take::Match, &g_show},                         // 006BE6E0
    };

    bool g_installed = false;

    const Keeper* keeperNamed(uint32_t name)
    {
        const auto k = std::ranges::find(kKeepers, name, &Keeper::name);
        return name && k != std::end(kKeepers) ? k : nullptr;
    }

    cCreature* heroNow()
    {
        cObjectManager* const objects = g_installed && Steeds::wanted() && GameScript::alone() ? cObjectManager::instance() : nullptr;
        return objects ? objects->hero() : nullptr;
    }

    cUI_Window2* window() { return UiState::shown(cUI_Manager::Window::horse) ? UiState::window(cUI_Manager::Window::horse) : nullptr; }

    // Whose window is open; null: nobody's.
    cObject* dealer()
    {
        const cUI_Window2* const w = window();
        cObjectManager* const objects = w && heroNow() ? cObjectManager::instance() : nullptr;
        if (!objects)
        {
            return nullptr;
        }
        uint32_t id = at<uint32_t>(w, kDealer);
        if (!id)
        {
            const cCreature* const horse = objects->creature(at<uint32_t>(w, kShows));
            id = horse ? at<uint32_t>(horse, kOther) : 0;
        }
        cObject* const o = id > 16 ? objects->object(id) : nullptr;
        return o && keeperNamed(at<uint32_t>(o, Creatures::kNameText)) ? o : nullptr;
    }

    std::string bought(uint32_t keeper) { return "stable_" + std::to_string(keeper); }
    std::string coming(int place) { return "stable_comes_" + std::to_string(place); }

    int tile(int32_t units) { return static_cast<int>(std::floor(static_cast<float>(units) / Creatures::kTile)); }

    // Nobody gets on in a doorway, nor where one passes to somewhere else: the game forgets such a click at once (0053B02A).
    bool doorway(int column, int row)
    {
        WorldLight::Sight s;
        const Tile* const t = WorldLight::sight(s) && s.view ? static_cast<const cWorldView*>(s.view)->tileAt(column, row) : nullptr;
        const int kind = t ? t->nature & 15 : 0;
        return kind == 3 || (kind >= 5 && kind <= 10);
    }

    // It would be in the way there.
    bool beforeDoor(int column, int row)
    {
        for (int k = 0; k < 9; ++k)
        {
            if (doorway(column + k % 3 - 1, row + k / 3 - 1))
            {
                return true;
            }
        }
        return false;
    }

    // Tiles one can walk to from where somebody stands, the nearest first.
    std::vector<std::pair<int, int>> around(const cCreature* walker, const cObject* from)
    {
        constexpr int kSide = 2 * kSearch + 1;
        std::array<bool, kSide * kSide> seen{};
        std::vector<std::pair<int, int>> out;
        const int column = tile(from->x), row = tile(from->y);
        std::deque<std::pair<int, int>> next{{0, 0}};
        seen[static_cast<size_t>(kSearch * kSide + kSearch)] = true;
        while (!next.empty())
        {
            const auto [dx, dy] = next.front();
            next.pop_front();
            out.emplace_back(column + dx, row + dy);
            for (const auto& [ax, ay] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
            {
                const int x = dx + ax, y = dy + ay;
                if (std::abs(x) > kSearch || std::abs(y) > kSearch || std::exchange(seen[static_cast<size_t>((y + kSearch) * kSide + x + kSearch)], true))
                {
                    continue;
                }
                Spot spot;
                spot.x = static_cast<int32_t>((static_cast<float>(column + x) + 0.5f) * Creatures::kTile);
                spot.y = static_cast<int32_t>((static_cast<float>(row + y) + 0.5f) * Creatures::kTile);
                spot.floor = from->floor;
                if (g_free(walker, &spot, 1))
                {
                    next.emplace_back(x, y);
                }
            }
        }
        return out;
    }

    // Which way it faces is of length 1, or nearly. Of one that was read from a hero's file it may be the length of a whole step, and the place to get on lay far away then.
    void straighten(cCreature* mount)
    {
        const float x = at<float>(mount, kFacing), y = at<float>(mount, kFacing + 4), length = std::hypot(x, y);
        if (length > 1.5f || length < 0.5f)
        {
            g_face(mount, length > 0.001f ? x / length : 0.70710678f, length > 0.001f ? y / length : 0.70710678f, 0.0f);
        }
    }

    // The game leads whoever gets on to one place, at a side of the mount's own. With a wall or a doorway there, or no way to it, a click on the mount did nothing at
    // all: this is by how much it has to turn, as little as can be, so that he gets there.
    struct Climb
    {
        const cCreature* hero;
        bool elsewhere;                             // in a house and it outside: nobody knows how he gets to it
        std::vector<std::pair<int, int>> walks;     // the tiles he gets to
        float x = 0.0f, y = 0.0f;                   // where that place is from the mount's own, as it faces now

        Climb(const cCreature* who, const cCreature* mount) : hero(who), elsewhere(who->floor != mount->floor)
        {
            if (!elsewhere)
            {
                walks = around(who, who);
            }
            int32_t place[4]{};
            float facing[4]{};
            g_climb(who, mount->id, place, facing);
            x = static_cast<float>(place[0] - mount->x);
            y = static_cast<float>(place[1] - mount->y);
        }

        // In parts of a whole turn; -1: whichever way it faces there, he does not get on. `anybody`: whether or not he gets to that place.
        float turn(float column, float row, uint8_t floor, bool anybody = false) const
        {
            for (const float part : {0.0f, 0.125f, -0.125f, 0.25f, -0.25f, 0.375f, -0.375f, 0.5f})
            {
                const float a = part * 6.2831853f, c = std::cos(a), s = std::sin(a);
                Spot spot;
                spot.x = static_cast<int32_t>(column * Creatures::kTile + x * c - y * s);
                spot.y = static_cast<int32_t>(row * Creatures::kTile + x * s + y * c);
                spot.floor = floor;
                if (g_free(hero, &spot, 1) && !doorway(tile(spot.x), tile(spot.y)) &&
                    (anybody || elsewhere || std::ranges::find(walks, std::pair{tile(spot.x), tile(spot.y)}) != walks.end()))
                {
                    return part;
                }
            }
            return -1.0f;
        }
    };

    void turnBy(cCreature* mount, float part)
    {
        const float x = at<float>(mount, kFacing), y = at<float>(mount, kFacing + 4), a = part * 6.2831853f, c = std::cos(a), s = std::sin(a);
        g_face(mount, x * c - y * s, x * s + y * c, at<float>(mount, kFacing + 8));
    }

    // To the best of those: `near` tiles from somebody, with room around it. False: there is none, it stays where it is.
    bool stand(cCreature* mount, const cObject* beside, const cObject* from, float least, float most)
    {
        std::vector<const cObject*> others;
        Creatures::everything([&](cObject* o) {
            if (o != mount && o->floor == beside->floor && std::abs(o->x - beside->x) < 24 * Creatures::kTile && std::abs(o->y - beside->y) < 24 * Creatures::kTile && o->asCreature())
            {
                others.push_back(o);
            }
        });
        std::vector<std::pair<float, std::pair<int, int>>> spots;
        for (const auto& [column, row] : around(mount, from))
        {
            const float c = static_cast<float>(column) + 0.5f, r = static_cast<float>(row) + 0.5f, away = Creatures::gap(beside, c, r);
            if (away < least || away > most || beforeDoor(column, row))
            {
                continue;
            }
            float room = 5.0f;
            for (const cObject* o : others)
            {
                room = std::min(room, Creatures::gap(o, c, r));
            }
            if (room >= 1.8f)
            {
                spots.push_back({away - 1.4f * room, {column, row}});
            }
        }
        std::ranges::sort(spots, {}, &std::pair<float, std::pair<int, int>>::first);
        const cCreature* const hero = heroNow();
        straighten(mount);
        const Climb climb(hero, mount);
        // Where he can get on; if there is no such place, wherever there is room.
        for (const bool any : {false, true})
        {
            for (size_t i = 0, tried = 0; i < spots.size() && tried < 24; ++i)
            {
                const auto [column, row] = spots[i].second;
                const float turn = climb.turn(static_cast<float>(column) + 0.5f, static_cast<float>(row) + 0.5f, beside->floor);
                if ((turn == -1.0f && !any) || (++tried, !g_move(mount, column, row, beside->floor, 1)))
                {
                    continue;
                }
                if (turn != 0.0f && turn != -1.0f)
                {
                    turnBy(mount, turn);
                }
                std::memcpy(reinterpret_cast<uint8_t*>(mount) + Creatures::kHome, reinterpret_cast<const uint8_t*>(mount) + kPlace, kPlaceSize);
                LOG("Stables: creature {} stands at {},{} now, turned by {:.0f}, place {} of {}{}", mount->id, column, row, turn == -1.0f ? 0.0f : turn * 360.0f, i + 1, spots.size(),
                    any ? ", and nobody gets on there" : "");
                return true;
            }
        }
        LOG("Stables: there is no room for creature {}, of {} places", mount->id, spots.size());
        return false;
    }

    uint32_t g_asked = 0;                           // the mount he has clicked on while nobody could get on
    ULONGLONG g_askedAt = 0;

    // It walks to the nearest place where he can get on, rather to an open one than between walls.
    bool stepOut(cCreature* mount, const Climb& climb)
    {
        std::vector<const cObject*> others;
        Creatures::everything([&](cObject* o) {
            if (o != mount && o->floor == mount->floor && std::abs(o->x - mount->x) < 20 * Creatures::kTile && std::abs(o->y - mount->y) < 20 * Creatures::kTile && o->asCreature())
            {
                others.push_back(o);
            }
        });
        const std::vector<std::pair<int, int>> walks = around(mount, mount);
        float best = 1e9f, x = 0.0f, y = 0.0f;
        for (const auto& [column, row] : walks)
        {
            const float c = static_cast<float>(column) + 0.5f, r = static_cast<float>(row) + 0.5f;
            float cost = Creatures::gap(mount, c, r);
            if (cost > 9.0f || cost >= best || beforeDoor(column, row) || std::ranges::any_of(others, [&](const cObject* o) { return Creatures::gap(o, c, r) < 1.6f; }))
            {
                continue;
            }
            for (int k = 0; k < 9; ++k)
            {
                cost += std::ranges::find(walks, std::pair{column + k % 3 - 1, row + k / 3 - 1}) == walks.end() ? 0.6f : 0.0f;
            }
            if (cost < best && climb.turn(c, r, mount->floor) != -1.0f)
            {
                best = cost, x = c, y = r;
            }
        }
        if (x == 0.0f)
        {
            LOG("Stables: nobody gets on creature {} where it is, at {},{}, and there is no better place", mount->id, tile(mount->x), tile(mount->y));
            return false;
        }
        LOG("Stables: nobody gets on creature {} where it is, at {},{}: it walks to {:.1f},{:.1f}", mount->id, tile(mount->x), tile(mount->y), x, y);
        Creatures::sendTo(mount, static_cast<int32_t>(x * Creatures::kTile), static_cast<int32_t>(y * Creatures::kTile));
        return true;
    }

    // His own that stands still where nobody gets on turns round by itself, or walks out of there: the game leaves it as it is, and a click on it does nothing.
    void turnRound()
    {
        static ULONGLONG s_next = 0;
        static uint32_t s_who = 0;
        static float s_left = 0.0f;                 // of the turn that is still to come
        static std::array<float, 4> s_seen{}, s_well{};     // where it stood and faced when it was last looked at, and when all was well
        const ULONGLONG now = GetTickCount64();
        if (now < s_next && s_left == 0.0f)
        {
            return;
        }
        if (g_asked && now - g_askedAt > 9000)
        {
            g_asked = 0;
        }
        const ULONGLONG soon = g_asked ? 150 : 500;
        Steeds::Steed mine;
        cCreature* const hero = heroNow();
        cCreature* const mount = hero && !Creatures::rides(hero) && Steeds::his(mine) ? Steeds::body(mine.place) : nullptr;
        if (!mount || Creatures::gap(mount, static_cast<float>(hero->x) / Creatures::kTile, static_cast<float>(hero->y) / Creatures::kTile) > 14.0f)
        {
            s_left = 0.0f;
            s_next = now + 500;
            g_asked = 0;
            return;
        }
        if (std::exchange(s_who, mount->id) != mount->id)
        {
            s_left = 0.0f;
        }
        if (s_left != 0.0f)
        {
            // Half a second for a quarter.
            static ULONGLONG s_last = 0;
            const float step = std::min(static_cast<float>(std::min<ULONGLONG>(now - std::exchange(s_last, now), 50)) * 0.0005f, std::abs(s_left));
            turnBy(mount, std::copysign(step, s_left));
            s_left = step >= std::abs(s_left) ? 0.0f : s_left - std::copysign(step, s_left);
            s_next = now + soon;
            return;
        }
        constexpr size_t kOrder = 0xFC, kMoves = 0x150;
        if (at<uint16_t>(hero, kOrder) == 1)
        {
            s_next = now + 100;                     // he is just getting on or off
            return;
        }
        s_next = now + soon;
        const std::array<float, 4> here{static_cast<float>(mount->x), static_cast<float>(mount->y), at<float>(mount, kFacing), at<float>(mount, kFacing + 4)};
        if (std::exchange(s_seen, here) != here || (here == s_well && !g_asked))
        {
            return;
        }
        straighten(mount);
        const Climb climb(hero, mount);
        const float column = here[0] / Creatures::kTile, row = here[1] / Creatures::kTile, turn = climb.turn(column, row, mount->floor);
        if (turn == 0.0f)
        {
            s_well = here;
            // What his click was for, if he has nothing else to do.
            if (std::exchange(g_asked, 0) == mount->id && at<uint16_t>(hero, kOrder) == 0 && at<uint16_t>(hero, kMoves) == 0)
            {
                LOG("Stables: he gets on creature {} now", mount->id);
                Creatures::use(hero, mount);
            }
        }
        else if (turn != -1.0f)
        {
            LOG("Stables: nobody gets on creature {} as it stands, it turns by {:.0f}", mount->id, turn * 360.0f);
            s_left = turn;
        }
        else if (climb.turn(column, row, mount->floor, true) == -1.0f)
        {
            // Twice the same before it goes, unless he is waiting: as a world begins the game says of no place at all that it is free. Once from there, it is not
            // led round and round; if it did not go, and he wants it, it is put there.
            static std::array<float, 4> s_from{};
            static bool s_again = false, s_led = false;
            if (std::exchange(s_from, here) != here)
            {
                s_again = s_led = false;
            }
            s_next = now + 600;
            if (s_led)
            {
                s_next = now + 2000;
                if (g_asked)
                {
                    stand(mount, mount, mount, 1.0f, 8.0f);
                }
            }
            else if (std::exchange(s_again, true) || g_asked)
            {
                s_led = true;
                stepOut(mount, climb);
            }
        }
        else
        {
            s_next = now + 2000;                    // he has a longer way to it: the game finds that one
        }
    }

    // Those of comes(), once their dealer is there.
    void arrive()
    {
        static ULONGLONG s_next = 0;
        const ULONGLONG now = GetTickCount64();
        if (now < s_next || !heroNow())
        {
            return;
        }
        s_next = now + 500;
        for (int place = 0; place < Steeds::kPlaces; ++place)
        {
            int32_t still = 0;
            if (!GameScript::value(coming(place).c_str(), still) || still <= 0)
            {
                continue;
            }
            const std::vector<Steeds::Steed> all = Steeds::all();
            const auto it = std::ranges::find(all, place, &Steeds::Steed::place);
            const uint32_t stable = it != all.end() ? it->stable : 0;
            cCreature* const mount = stable ? Steeds::body(place) : nullptr;
            const cObject* keeper = nullptr;
            if (mount)
            {
                Creatures::everything([&](cObject* o) {
                    if (o->id > 16 && at<uint32_t>(o, Creatures::kNameText) == stable && o->asCreature() && (at<uint32_t>(o, Creatures::kFlags) & (Creatures::kLives | Creatures::kNowhere)) == Creatures::kLives)
                    {
                        keeper = o;
                    }
                });
            }
            if (!mount || (keeper && stand(mount, keeper, keeper, 2.5f, 12.0f)))
            {
                LOG("Stables: number {} has {}", place, mount ? "come into its stable" : "no stable to come to any more");
                GameScript::keep(coming(place).c_str(), 0);
            }
        }
    }

    // The mount he has goes in. `for_`: the one that has just come out of there, and where it stood.
    bool putIn(cCreature* hero, cObject* keeper)
    {
        Steeds::Steed mine;
        cCreature* const mount = Steeds::his(mine) ? Steeds::body(mine.place) : nullptr;
        if (!mount)
        {
            return false;
        }
        if (Creatures::rides(hero))
        {
            Creatures::getOff(hero);
        }
        Steeds::own(hero, 0);
        Steeds::stand(mine.place, at<uint32_t>(keeper, Creatures::kNameText));
        stand(mount, keeper, hero, 2.5f, 12.0f);
        LOG("Stables: number {} is left at {}", mine.place, at<uint32_t>(keeper, Creatures::kNameText));
        return true;
    }

    void showAgain(const cObject* keeper)
    {
        if (cUI_Window2* const w = window())
        {
            g_show(w, 0, keeper->id);
        }
    }

    // Whoever rides and clicks on a dealer or a mount for sale hears nothing of it: the game gives no such order. He is told what to do.
    constexpr const char* kSaddle[11][2] = {
        {"You are in the saddle", "Get off first: click the horseshoe next to your portrait."},
        {"Sei in sella", "Prima scendi: fai clic sul ferro di cavallo accanto al tuo ritratto."},
        {"Du sitzt im Sattel", "Steig erst ab: Klick auf das Hufeisen neben deinem Porträt."},
        {"Tu es en selle", "Descends d'abord : clique sur le fer à cheval à côté de ton portrait."},
        {"Vas en tu montura", "Desmonta primero: haz clic en la herradura junto a tu retrato."},
        {"Siedzisz w siodle", "Najpierw zsiądź: kliknij podkowę obok swojego portretu."},
        {"Nyeregben ülsz", "Előbb szállj le: kattints a patkóra az arcképed mellett."},
        {"Ты в седле", "Сначала спешься: щёлкни по подкове рядом со своим портретом."},
        {"Sedíš v sedle", "Nejdřív sesedni: klikni na podkovu vedle svého portrétu."},
        {"Estás na sela", "Desmonta primeiro: clica na ferradura ao lado do teu retrato."},
        {"騎乗中", "先に降りよう。肖像の横にある蹄鉄をクリック。"},
    };

    // What stands in it, by the numbers of the mounts.
    std::array<int, Stables::kStalls> inside(uint32_t keeper)
    {
        std::array<int, Stables::kStalls> in{-1, -1};
        size_t n = 0;
        for (const Steeds::Steed& s : Steeds::all())
        {
            if (s.stable == keeper && !s.his && n < in.size())
            {
                in[n++] = s.place;
            }
        }
        std::ranges::sort(in, [](int a, int b) { return static_cast<unsigned>(a) < static_cast<unsigned>(b); });
        return in;
    }
}

void Stables::install()
{
    g_installed = GameScript::there() && Creatures::install() && Sig::resolve(kSigs) == 0;
    if (!g_installed)
    {
        LOG("Stables: off");
    }
}

void Stables::pressed()
{
    cCreature* const hero = g_installed && Steeds::wanted() ? heroNow() : nullptr;
    Sacred::cMouse* const mouse = hero ? Sacred::cMouse::instance() : nullptr;
    const cObject* const to = mouse ? cObjectManager::instance()->object(mouse->pointed) : nullptr;
    if (hero && !Creatures::rides(hero))
    {
        // His own, where nobody gets on: it goes to where one does (turnRound), and then he gets on. Any other click is another wish.
        Steeds::Steed mine;
        cCreature* const mount = to && Steeds::his(mine) ? Steeds::body(mine.place) : nullptr;
        g_asked = 0;
        if (mount && mount == to &&
            Climb(hero, mount).turn(static_cast<float>(mount->x) / Creatures::kTile, static_cast<float>(mount->y) / Creatures::kTile, mount->floor) != 0.0f)
        {
            g_asked = mount->id;
            g_askedAt = GetTickCount64();
        }
        return;
    }
    if (to && to->id > 16 && (keeperNamed(::at<uint32_t>(to, Creatures::kNameText)) || ::at<uint32_t>(to, kOther)))
    {
        const auto& words = kSaddle[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10)];
        Note::show(words[0], words[1], 3.2f);
    }
}

void Stables::comes(int place)
{
    if (!GameScript::keep(coming(place).c_str(), 1))
    {
        LOG("Stables: the savegame doesn't keep that number {} is to come", place);
    }
}

void Stables::frame()
{
    arrive();
    turnRound();
    // [Debug] UiTrace: where the dealers stand, for whoever plays the game from outside.
    static ULONGLONG s_next = 0;
    const cCreature* const hero = Config::debug.uiTrace && GetTickCount64() >= s_next ? heroNow() : nullptr;
    if (!hero)
    {
        return;
    }
    s_next = GetTickCount64() + 1000;
    Creatures::everything([&](cObject* o) {
        const uint32_t whose = o->id > 16 && o->asCreature() ? ::at<uint32_t>(o, kOther) : 0;
        const cObject* const seller = whose > 16 ? cObjectManager::instance()->object(whose) : nullptr;
        if (seller && keeperNamed(::at<uint32_t>(seller, Creatures::kNameText)))
        {
            LOG("Stables: {} sells creature {} at {:.1f},{:.1f}", ::at<uint32_t>(seller, Creatures::kNameText), o->id, static_cast<float>(o->x) / Creatures::kTile,
                static_cast<float>(o->y) / Creatures::kTile);
        }
        if (keeperNamed(::at<uint32_t>(o, Creatures::kNameText)) && Creatures::gap(o, static_cast<float>(hero->x) / Creatures::kTile, static_cast<float>(hero->y) / Creatures::kTile) < 40.0f)
        {
            LOG("Stables: {} deals at {:.1f},{:.1f}, the hero is at {:.1f},{:.1f}", ::at<uint32_t>(o, Creatures::kNameText), static_cast<float>(o->x) / Creatures::kTile,
                static_cast<float>(o->y) / Creatures::kTile, static_cast<float>(hero->x) / Creatures::kTile, static_cast<float>(hero->y) / Creatures::kTile);
        }
    });
}

std::wstring Stables::townOf(uint32_t keeper)
{
    const Keeper* const k = keeperNamed(keeper);
    if (!k)
    {
        return {};
    }
    if (!k->town)
    {
        return std::wstring(L"Underworld ") + (k->toward == 1 ? L"I" : L"II");
    }
    const std::wstring town = Language::text(k->town);
    return k->toward ? town + L" \u2013 " + Language::text(k->toward) : town;
}

Stables::Stable Stables::at()
{
    Stable s;
    const cObject* const o = dealer();
    const Keeper* const k = o ? keeperNamed(::at<uint32_t>(o, Creatures::kNameText)) : nullptr;
    if (!k)
    {
        return s;
    }
    s.keeper = k->name;
    s.town = townOf(k->name);
    s.price = k->price;
    int32_t paid = 0;
    s.bought = GameScript::value(bought(k->name).c_str(), paid) && paid > 0;
    Steeds::Steed mine;
    const cCreature* const mount = Steeds::his(mine) ? Steeds::body(mine.place) : nullptr;
    s.reach = mount && Creatures::gap(mount, static_cast<float>(o->x) / Creatures::kTile, static_cast<float>(o->y) / Creatures::kTile) <= kReach;
    s.in = inside(k->name);
    return s;
}

std::vector<std::string> Stables::variables()
{
    std::vector<std::string> names;
    for (const Keeper& k : kKeepers)
    {
        names.push_back(::bought(k.name));
    }
    return names;
}

bool Stables::bring(int place)
{
    cCreature* const hero = heroNow();
    cCreature* const mount = Steeds::body(place);
    return hero && mount && stand(mount, hero, hero, 1.8f, 9.0f);
}

bool Stables::buy()
{
    cCreature* const hero = heroNow();
    const Stable s = at();
    if (!hero || !s.keeper || s.bought || ::at<uint32_t>(hero, kGold) < static_cast<uint32_t>(s.price))
    {
        return false;
    }
    if (!GameScript::keep(bought(s.keeper).c_str(), 1))
    {
        LOG("Stables: the savegame doesn't keep the one of {}", s.keeper);
        return false;
    }
    Creatures::reward(hero, -s.price, 0);
    LOG("Stables: the one of {} is bought for {}", s.keeper, s.price);
    return true;
}

bool Stables::leave()
{
    cCreature* const hero = heroNow();
    cObject* const keeper = dealer();
    const Stable s = at();
    if (!hero || !keeper || !s.bought || !s.reach || std::ranges::find(s.in, -1) == s.in.end() || !putIn(hero, keeper))
    {
        return false;
    }
    showAgain(keeper);
    return true;
}

bool Stables::fetch(int place)
{
    cCreature* const hero = heroNow();
    cObject* const keeper = dealer();
    const Stable s = at();
    cCreature* const mount = Steeds::body(place);
    if (!hero || !keeper || !s.bought || !mount || place < 0 || std::ranges::find(s.in, place) == s.in.end())
    {
        return false;
    }
    Steeds::Steed mine;
    if (Steeds::his(mine) && (!s.reach || !putIn(hero, keeper)))
    {
        return false;
    }
    Steeds::stand(place, 0);
    stand(mount, hero, hero, 1.8f, 7.0f);
    Steeds::own(hero, mount->id);
    LOG("Stables: number {} is fetched from {}", place, s.keeper);
    showAgain(keeper);
    return true;
}
