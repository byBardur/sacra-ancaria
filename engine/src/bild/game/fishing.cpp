// Fishing (fishing.h).
#include "pch.h"
#include "game/fishing.h"
#include "game/fishing_moves.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/script.h"
#include "game/things.h"
#include "log.h"
#include "render/angler.h"
#include "render/shoal.h"
#include "render/sounds.h"
#include "render/world_light.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"
#include "ui/note.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <random>
#include <string>
#include <utility>

namespace
{
    using namespace Sacred;

    constexpr int kLanguages = 11;
    constexpr double kTile = 53.66563;              // a tile's edge, in the world's units
    constexpr double kReach = 7.0, kNearest = 1.6;  // tiles: how far the line goes
    constexpr double kFresh = 0.30;                 // seconds without an order before the next one is a click, and no button held down
    // Seconds: the line flies, the float lies there until something bites, it stays down so long, the catch comes in, and he looks at it.
    using FishingMoves::kCasts, FishingMoves::kPulls, FishingMoves::kLooks;
    constexpr double kSoonest = 4.0, kLatest = 14.0, kBites = 1.6;

    // By what he has caught in his life: from so many on he is a level better, and a fish bites that much more often than at first.
    constexpr int kLevels = 10;
    constexpr int kFrom[kLevels] = {0, 21, 51, 101, 151, 201, 251, 301, 401, 551};
    constexpr float kOften[kLevels] = {1.0f, 1.0f, 1.5f, 1.5f, 1.7f, 1.75f, 1.85f, 2.0f, 2.5f, 3.0f};
    constexpr float kFishBites = 0.60f, kGold[3] = {0.05f, 0.02f, 0.008f};
    constexpr const char* kCaught = "sa_fish";      // among the variables of the game's scripts, in the savegame

    constexpr uint32_t kThrow = 2103, kPlop = 7015, kNibble = 7016, kSplash = 3000;     // sound.pak

    // For every sector of the map, 64 tiles each way: which of its liquids are water, and whether that is the sea's (agenti/pesca/tavola.py).
    constexpr const char* kWaters[] = {
#include "game/fishing_waters.inc"
    };
    static_assert(std::size(kWaters) == 100);
    constexpr int kLearns = 6;                      // so many catches he is told when to pull

    enum Text { Full, FullWhy, Level, Better, Escaped, Biting, Pull, kTexts };
    constexpr const char* kSays[kLanguages][kTexts] = {
        {"There is no room in your backpack.", "It goes back into the water.", "Fishing level", "The fish bite more often now.", "It got away.", "A bite!", "Click to pull it in."},
        {"Lo zaino è pieno.", "Torna in acqua.", "Livello di pesca", "Ora i pesci abboccano più spesso.", "È scappato.", "Abbocca!", "Clicca per tirarlo su."},
        {"Der Rucksack ist voll.", "Es geht zurück ins Wasser.", "Angelstufe", "Die Fische beißen jetzt öfter.", "Entwischt.", "Ein Biss!", "Klicken, um ihn einzuholen."},
        {"Le sac à dos est plein.", "La prise retourne à l'eau.", "Niveau de pêche", "Les poissons mordent plus souvent.", "Il s'est échappé.", "Ça mord !", "Cliquez pour le ramener."},
        {"La mochila está llena.", "Vuelve al agua.", "Nivel de pesca", "Ahora los peces pican más a menudo.", "Se ha escapado.", "¡Ha picado!", "Haz clic para sacarlo."},
        {"Plecak jest pełny.", "Zdobycz wraca do wody.", "Poziom wędkowania", "Ryby biorą teraz częściej.", "Uciekła.", "Bierze!", "Kliknij, by wyciągnąć."},
        {"Megtelt a hátizsák.", "Visszakerül a vízbe.", "Horgászszint", "A halak most gyakrabban harapnak.", "Elúszott.", "Kapás!", "Kattints, hogy kihúzd."},
        {"Рюкзак полон.", "Улов возвращается в воду.", "Уровень рыбалки", "Теперь рыба клюёт чаще.", "Сорвалась.", "Клюёт!", "Щёлкните, чтобы вытащить."},
        {"Batoh je plný.", "Úlovek se vrací do vody.", "Úroveň rybaření", "Ryby teď berou častěji.", "Utekla.", "Zabírá!", "Klikni a vytáhni ji."},
        {"A mochila está cheia.", "Volta para a água.", "Nível de pesca", "Agora os peixes mordem mais vezes.", "Escapou.", "Mordeu!", "Clique para puxar."},
        {"バックパックがいっぱいだ。", "獲物は水に戻った。", "釣りレベル", "魚がかかりやすくなった。", "逃げられた。", "かかった！", "クリックで引き上げる。"},
    };

    Thiscall<void(void* creature, float degrees)> g_turn{};
    const Sig::Entry kSigs[] = {
        {"cCreature's direction", "83 EC 18 D9 44 24 1C D8 0D ?? ?? ?? ??", 0, Sig::Take::Match, &g_turn},      // 0044DDC0
    };

    enum class State { Idle, Walks, Casts, Waits, Bites, Pulls, Looks };

    struct
    {
        bool installed = false;
        cCreature* hero = nullptr;
        uint32_t loads = 0;                      // he may stand at the same address in the next world
        cEngine* engine = nullptr;
        State state = State::Idle;
        FishingMoves::Moves moves;
        double since = 0.0, until = 0.0;            // of the state
        double ordered = 0.0;                       // when the last order to walk came
        double column = 0.0, row = 0.0;             // where he goes to fish, or the float lies
        int32_t x = 0, y = 0;                       // where he stood, and since when
        double stood = 0.0;
        int32_t health = 0;
        int kind = -1, second = -1;                 // what hangs on the hook
        int caught = -1;                            // in his life; -1: not asked for yet
        double ring = 0.0;
        bool seen = false;
    } g;

    bool g_sends = false;                           // the order that comes in is our own

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    float chance()
    {
        static std::mt19937 s_random{std::random_device{}()};
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(s_random);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }
    const char* say(Text text) { return kSays[language()][text]; }

    float smooth(double x)
    {
        const float t = static_cast<float>(std::clamp(x, 0.0, 1.0));
        return t * t * (3.0f - 2.0f * t);
    }

    int levelOf(int caught)
    {
        int level = 0;
        while (level + 1 < kLevels && caught >= kFrom[level + 1])
        {
            ++level;
        }
        return level;
    }

    // Water, not lava, mud, nor what flows in the caves; `sea`: that of the sea.
    bool water(double column, double row, bool& sea)
    {
        const int c = static_cast<int>(std::floor(column)), r = static_cast<int>(std::floor(row));
        const cEngine* const engine = cEngine::instance();      // a click comes between two frames, when WorldLight::sight sees nothing
        const cWorldView* const view = engine ? engine->worldView() : nullptr;
        const Tile* const tile = view && c >= 0 && r >= 0 && c < 6400 && r < 6400 ? view->tileAt(c, r) : nullptr;
        const int nature = tile ? tile->nature >> 4 : 0;
        const int here = tile ? kWaters[r / 64][c / 64] - '0' : 0;
        sea = (here & 4) != 0;
        return (nature == 9 && here & 1) || (nature == 10 && here & 2);
    }

    void place(double& column, double& row)
    {
        column = g.hero->x / kTile;
        row = g.hero->y / kTile;
    }

    // The farthest water the line reaches on the way to that place.
    bool reaches(double column, double row, double most, double& toColumn, double& toRow)
    {
        double fromColumn, fromRow;
        place(fromColumn, fromRow);
        const double dc = column - fromColumn, dr = row - fromRow, away = std::hypot(dc, dr);
        bool sea = false;
        for (double d = std::min(away, most); away > 0.01 && d >= kNearest; d -= 0.25)
        {
            toColumn = fromColumn + dc / away * d;
            toRow = fromRow + dr / away * d;
            if (water(toColumn, toRow, sea))
            {
                return true;
            }
        }
        return false;
    }

    void go(State state, double now, double lasts = 0.0)
    {
        g.state = state;
        g.since = now;
        g.until = now + lasts;
    }

    void stop(const char* why)
    {
        if (g.state > State::Walks)
        {
            LOG("Fishing: over, {}", why);
        }
        g.state = State::Idle;
        g.kind = g.second = -1;
    }

    void ring(double strength)
    {
        Shoal::ring(48.0 * (g.column - g.row), 24.0 * (g.column + g.row), static_cast<float>(strength));
    }

    void cast(double column, double row, double now)
    {
        cOrder halt;
        halt.type = cOrder::move;
        halt.mode = 0;
        halt.x = g.hero->x;
        halt.y = g.hero->y;
        if (g.engine && g.state != State::Looks)
        {
            Addr::cEngine_sendOrder(g.engine, g.hero, &halt);
        }
        double fromColumn, fromRow;
        place(fromColumn, fromRow);
        g_turn(g.hero, static_cast<float>(std::atan2(row - fromRow, column - fromColumn) * 57.29577951));
        g.column = column;
        g.row = row;
        g.kind = g.second = -1;
        g.x = g.hero->x;
        g.y = g.hero->y;
        g.health = g.hero->health;
        go(State::Casts, now, kCasts);
        g.seen = false;
        Sounds::play(kThrow, 1.15f, 0.45f);
        LOG("Fishing: the line goes to {:.1f} {:.1f}, from {:.1f} {:.1f}", column, row, fromColumn, fromRow);
    }

    // What is on the hook. Gold first; then a fish, the likelier the better he is at it, and what is over makes a second one; else what others threw away.
    void bites()
    {
        bool sea = false;
        water(g.column, g.row, sea);
        const float roll = chance(), often = kFishBites * kOften[levelOf(std::max(g.caught, 0))];
        const auto fish = [&] { return (sea ? Things::kFresh : 0) + std::min(static_cast<int>(chance() * 5.0f), 4); };
        g.second = -1;
        if (roll < kGold[2])
        {
            g.kind = Things::HugeNugget;
        }
        else if (roll < kGold[2] + kGold[1])
        {
            g.kind = Things::LargeNugget;
        }
        else if (roll < kGold[2] + kGold[1] + kGold[0])
        {
            g.kind = Things::Nugget;
        }
        else if (chance() < often)
        {
            g.kind = fish();
            g.second = chance() < often - 1.0f ? fish() : -1;
        }
        else
        {
            g.kind = Things::Boot + std::min(static_cast<int>(chance() * 3.0f), 2);
        }
    }

    void land(double now)
    {
        const std::string name = Happenings::narrow(Things::name(g.kind));
        if (!Things::give(g.kind))
        {
            Note::show(say(Full), say(FullWhy), 3.0f);
            stop("there is no room");
            return;
        }
        std::string title = name;
        if (g.second >= 0 && Things::give(g.second))
        {
            title += " + " + Happenings::narrow(Things::name(g.second));
        }
        else
        {
            g.second = -1;
        }
        const int was = levelOf(std::max(g.caught, 0));
        g.caught = std::max(g.caught, 0) + (g.second >= 0 ? 2 : 1);
        const int level = levelOf(g.caught);
        if (!GameScript::keep(kCaught, g.caught))
        {
            LOG("Fishing: the savegame doesn't keep how many he caught");
        }
        if (level > was)
        {
            const std::string better = title + "   " + say(Level) + " " + std::to_string(level + 1);
            Note::show(better.c_str(), kOften[level] > kOften[was] ? say(Better) : "", 4.0f);
        }
        else
        {
            Note::show(title.c_str(), Things::does(g.kind).c_str(), 2.6f);
        }
        LOG("Fishing: {}, number {}, level {}", title, g.caught, level + 1);
        go(State::Looks, now, kLooks);
    }

    std::wstring rodSays()
    {
        if (!Fishing::wanted())
        {
            return {};
        }
        const int caught = std::max(g.caught, 0), level = levelOf(caught);
        std::string line = std::string(say(Level)) + ": " + std::to_string(level + 1) + " (" + std::to_string(caught);
        line += level + 1 < kLevels ? " / " + std::to_string(kFrom[level + 1]) + ")" : ")";
        return Happenings::wide(line.c_str());
    }

    Angler::Scene scene(double now)
    {
        Angler::Scene s;
        if (g.state < State::Casts || !g.hero)
        {
            return s;
        }
        s.hero = g.hero->id;
        s.column = g.column;
        s.row = g.row;
        place(s.fromColumn, s.fromRow);
        using FishingMoves::Does;
        if (now - g.moves.last > 0.5)
        {
            g.moves.begin(now, FishingMoves::aside(s));
        }
        const float t = static_cast<float>(now - g.since);
        const Does does = g.state == State::Casts ? Does::Casts : g.state == State::Waits ? Does::Waits : g.state == State::Bites ? Does::Bites : g.state == State::Pulls ? Does::Pulls : Does::Looks;
        g.moves.step(s, does, t, now);
        s.hooked = does == Does::Pulls || (does == Does::Looks && t < FishingMoves::kPutAway) ? g.kind : -1;       // until he has put it away
        return s;
    }
}

bool Fishing::wanted()
{
    return GameFiles::adds(Config::render.fishing);
}

void Fishing::install()
{
    g.installed = GameScript::there() && Sig::resolve(kSigs) == 0 && Things::install();
    Things::g_rodSays = &rodSays;
    if (!g.installed)
    {
        LOG("Fishing: off");
    }
}

void Fishing::ordered()
{
    stop("he does something else");
}

bool Fishing::clicked(cEngine* engine, cCreature* hero, int32_t x, int32_t y)
{
    if (g_sends)
    {
        return false;
    }
    if (!g.installed || !g.hero || hero != g.hero || !Things::inHand())
    {
        stop("without a rod");
        return false;
    }
    const double now = seconds(), column = x / kTile, row = y / kTile;
    const bool fresh = now - g.ordered > kFresh;
    g.ordered = now;
    g.engine = engine;
    bool sea = false;
    const bool wet = water(column, row, sea);
    if (Config::debug.uiTrace && fresh)
    {
        LOG("Fishing: a click at {:.1f} {:.1f}, {}", column, row, wet ? sea ? "the sea" : "water" : "land");
    }
    if (g.state >= State::Casts)
    {
        if (!fresh)
        {
            return true;                                // the button that has cast the line is still down
        }
        if (g.state == State::Bites)
        {
            go(State::Pulls, now, kPulls);
            Sounds::play(kSplash, 1.25f, 0.35f);
            ring(1.0);
            return true;
        }
        if (!wet)
        {
            stop("he walks away");
            return false;
        }
        double c = 0.0, r = 0.0;
        if (g.state == State::Waits && reaches(column, row, kReach, c, r))
        {
            cast(c, r, now);
        }
        return true;
    }
    // While the button is down the same order comes again and again.
    if (!wet || (!fresh && g.state != State::Walks))
    {
        g.state = State::Idle;
        return false;
    }
    double c = 0.0, r = 0.0;
    if (fresh && reaches(column, row, kReach, c, r))
    {
        cast(c, r, now);
        return true;
    }
    g.column = column;
    g.row = row;
    g.stood = now;
    go(State::Walks, now, 12.0);
    return false;
}

bool Fishing::pointed(cEngine* engine, cCreature* hero, int32_t x, int32_t y)
{
    if (clicked(engine, hero, x, y))
    {
        return true;
    }
    if (g.state != State::Walks)
    {
        return false;
    }
    cOrder order;
    order.type = cOrder::move;
    order.mode = cOrder::walk;
    order.x = x;
    order.y = y;
    g_sends = true;
    Addr::cEngine_sendOrder(engine, hero, &order);
    g_sends = false;
    return true;
}

bool Fishing::ahead(cEngine* engine, cCreature* hero, float x, float y)
{
    if (!g.installed || !g.hero || hero != g.hero || !Things::inHand())
    {
        return false;
    }
    if (g.state >= State::Casts)
    {
        g.ordered = 0.0;
        return clicked(engine, hero, static_cast<int32_t>(g.column * kTile), static_cast<int32_t>(g.row * kTile));
    }
    double fromColumn, fromRow;
    place(fromColumn, fromRow);
    const double way = std::atan2(y / 24.0 - x / 48.0, x / 48.0 + y / 24.0);
    for (const double aside : {0.0, 20.0, -20.0, 40.0, -40.0, 60.0, -60.0, 85.0, -85.0})
    {
        const double a = way + aside * 0.01745329252;
        double c = 0.0, r = 0.0;
        if (reaches(fromColumn + std::cos(a) * kReach, fromRow + std::sin(a) * kReach, kReach, c, r))
        {
            g.engine = engine;
            g.ordered = seconds();
            cast(c, r, g.ordered);
            return true;
        }
    }
    return false;
}

void Fishing::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects && GameScript::alone() ? objects->hero() : nullptr;
    Things::frame(hero);
    if (!hero || !wanted())
    {
        g.hero = nullptr;
        stop("nobody is there");
        Angler::set({});
        return;
    }
    const double now = seconds();
    if (const uint32_t loads = Resolution::loads(); g.hero != hero || g.loads != loads)
    {
        g.hero = hero;
        g.loads = loads;
        g.caught = -1;
        stop("somebody else came");
    }
    if (static bool s_given = false; Config::debug.fish > 0 && !std::exchange(s_given, true))
    {
        LOG("Fishing: a rod for a look at it: {}", Things::give(Things::Rod));
        for (int kind = 0; kind < Things::Rod && Config::debug.fish == 90; ++kind)
        {
            Things::give(kind);
        }
    }
    if (g.caught < 0)
    {
        int32_t caught = 0;
        g.caught = GameScript::value(kCaught, caught) ? std::max(caught, 0) : 0;
    }
    if (g.state != State::Idle && (!Things::inHand() || hero->health <= 0))
    {
        stop("without a rod");
    }
    if (hero->x != g.x || hero->y != g.y)
    {
        const bool moved = std::hypot(hero->x - g.x, hero->y - g.y) > 0.6 * kTile;
        if (g.state >= State::Casts && moved)
        {
            stop("he was moved");
        }
        if (g.state <= State::Walks)
        {
            g.x = hero->x;
            g.y = hero->y;
            g.stood = now;
        }
    }
    if (g.state >= State::Casts && hero->health < g.health)
    {
        stop("somebody hurts him");
    }
    g.health = hero->health;
    switch (g.state)
    {
    case State::Walks:
    {
        // As soon as the line reaches the water he goes to, and at the latest where he can't go on.
        double c = 0.0, r = 0.0;
        if (reaches(g.column, g.row, now - g.stood > 0.5 ? kReach : kReach - 1.5, c, r))
        {
            cast(c, r, now);
        }
        else if (now > g.until || now - g.stood > 1.2)
        {
            stop("he doesn't get there");
        }
        break;
    }
    case State::Casts:
        if (now >= g.until)
        {
            go(State::Waits, now, Config::debug.fish > 0 ? 2.0 : kSoonest + (kLatest - kSoonest) * chance());
            Sounds::play(kPlop, 1.0f, 0.6f);
            ring(0.75);
            g.ring = now + 2.0;
        }
        break;
    case State::Waits:
        if (now >= g.until)
        {
            bites();
            if (Config::debug.fish > 1 && Config::debug.fish < 90)
            {
                g.kind = std::min(Config::debug.fish - 2, static_cast<int>(Things::HugeNugget));
            }
            go(State::Bites, now, Config::debug.fish > 0 ? 2.5 : kBites + 0.04 * levelOf(std::max(g.caught, 0)));
            Sounds::play(kNibble, 1.1f, 0.7f);
            if (g.caught < kLearns)
            {
                Note::show(say(Biting), say(Pull), 1.4f);
            }
            ring(0.6);
            g.ring = now + 0.45;
        }
        else if (now >= g.ring)
        {
            ring(0.22);
            g.ring = now + 2.2 + 1.6 * chance();
        }
        break;
    case State::Bites:
        if (now >= g.until)
        {
            Note::show(say(Escaped), "", 1.8f);
            g.kind = g.second = -1;
            go(State::Waits, now, kSoonest + (kLatest - kSoonest) * chance());
        }
        else if (now >= g.ring)
        {
            ring(0.5);
            g.ring = now + 0.45;
        }
        break;
    case State::Pulls:
        if (now >= g.until)
        {
            land(now);
        }
        break;
    case State::Looks:
        if (now >= g.until)
        {
            cast(g.column, g.row, now);
        }
        break;
    default:
        break;
    }
    Angler::set(scene(now));
}
