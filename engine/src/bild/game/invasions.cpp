// The orcs' attacks (invasions.h). Who goes for whom is the game's own table of sixteen sides (00890A30, docs/RE_NOTES.md, "Objects and creatures"): orcs are 8, people 3; those
// of 4 are people as well, but nobody's foes. What an order is made of stands in src/gear/world/party.cpp.
#include "game/invasions.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/caravan.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/garrison.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/left_out.h"
#include "game/refuge.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;
    using namespace Creatures;
    using Invasions::Stage;

    constexpr double kMinute = 2.5;             // seconds that one of the game's lasts
    // The game's own clock, which its savegame keeps and which stands still while it is paused: a day of it is an hour of play. One every hour, give or take five
    // minutes, so that it is not always the same time of the day; the first one a quarter to three quarters of an hour after the hero is up to it.
    constexpr int kEvery = 1440, kGives = 120, kSoonest = 360, kLatest = 1080;
    constexpr int kWarning = 200, kWaits = 240, kFights = 240;
    constexpr int kPortals = 5;
    constexpr float kThere = 46.0f, kTown = 75.0f;      // tiles from the square: the hero is there; whoever is so near is of the town
    constexpr uint32_t kLeast = 8;              // the hero's level
    constexpr double kShare = 0.20;             // of what his level takes
    constexpr double kLooks = 0.2;              // seconds

    struct Place
    {
        int16_t column, row;
    };
    struct Town
    {
        uint32_t name;                          // the number of the text
        Place square, portals[kPortals];
    };
#include "game/invasion_places.inc"

    constexpr int kLanguages = 11;
    constexpr const char* kTitle[kLanguages] = {"Orc invasion", "Invasione degli orchi", "Orküberfall", "Invasion des orques", "Invasión de orcos", "Najazd orków", "Orktámadás",
        "Нашествие орков", "Nájezd skřetů", "Invasão dos orcs", "オークの襲来"};
    constexpr const char* kSoon[kLanguages] = {"They will be there in %1 minutes. Defend the town!", "Arriveranno fra %1 minuti. Difendi la città!",
        "Sie kommen in %1 Minuten. Verteidige die Stadt!", "Ils arrivent dans %1 minutes. Défendez la ville !", "Llegarán en %1 minutos. ¡Defiende la ciudad!",
        "Nadejdą za %1 min. Broń miasta!", "%1 perc múlva itt vannak. Védd meg a várost!", "Они придут через %1 мин. Защитите город!", "Dorazí za %1 min. Braň město!",
        "Chegarão em %1 minutos. Defenda a cidade!", "あと%1分で現れる。町を守れ！"};
    // The town's name follows.
    constexpr const char* kHere[kLanguages] = {"The orcs are here: ", "Gli orchi sono arrivati: ", "Die Orks sind da: ", "Les orques sont là : ", "Han llegado los orcos: ",
        "Orkowie już tu są: ", "Megjöttek az orkok: ", "Орки уже здесь: ", "Skřeti jsou tady: ", "Os orcs chegaram: ", "オークが現れた："};
    constexpr const char* kTask[kLanguages] = {"Slay %1 of %2 within ten minutes.", "Abbattine %1 su %2 entro dieci minuti.", "Erschlage %1 von %2 in zehn Minuten.",
        "Abattez-en %1 sur %2 en dix minutes.", "Abate a %1 de %2 en diez minutos.", "Pokonaj %1 z %2 w dziesięć minut.", "Tíz perc alatt győzz le %1 orkot a(z) %2 közül.",
        "Убейте %1 из %2 за десять минут.", "Poraz %1 z %2 do deseti minut.", "Abata %1 de %2 em dez minutos.", "10分以内に%2体のうち%1体を倒せ。"};
    constexpr const char* kSaved[kLanguages] = {"The town is saved: ", "La città è salva: ", "Die Stadt ist gerettet: ", "La ville est sauvée : ", "La ciudad está a salvo: ",
        "Miasto ocalone: ", "A város megmenekült: ", "Город спасён: ", "Město je zachráněno: ", "A cidade está salva: ", "町は救われた："};
    constexpr const char* kThanks[kLanguages] = {"%1 gold and %2 experience for you.", "Per te %1 monete d'oro e %2 punti esperienza.", "%1 Gold und %2 Erfahrung für dich.",
        "%1 pièces d'or et %2 points d'expérience pour vous.", "%1 de oro y %2 de experiencia para ti.", "%1 złota i %2 doświadczenia dla ciebie.",
        "%1 arany és %2 tapasztalat a tiéd.", "Вам: %1 золота и %2 опыта.", "Pro tebe %1 zlaťáků a %2 zkušeností.", "%1 de ouro e %2 de experiência para você.",
        "報酬：金貨%1枚、経験値%2。"};
    constexpr const char* kSacked[kLanguages] = {"The orcs have sacked the town: ", "Gli orchi hanno saccheggiato la città: ", "Die Orks haben die Stadt geplündert: ",
        "Les orques ont pillé la ville : ", "Los orcos han saqueado la ciudad: ", "Orkowie splądrowali miasto: ", "Az orkok kifosztották a várost: ",
        "Орки разграбили город: ", "Skřeti vyplenili město: ", "Os orcs saquearam a cidade: ", "オークに町を荒らされた："};
    constexpr const char* kAgain[kLanguages] = {"They will come again, to another town.", "Torneranno, in un'altra città.", "Sie kommen wieder, in eine andere Stadt.",
        "Ils reviendront, dans une autre ville.", "Volverán, a otra ciudad.", "Wrócą, do innego miasta.", "Visszajönnek, egy másik városba.", "Они вернутся, в другой город.",
        "Vrátí se, do jiného města.", "Voltarão, a outra cidade.", "やつらはまた別の町に現れる。"};
    // On the panel of the quests: %1 the town.
    constexpr const char* kIn[kLanguages] = {"%1, in %2 min", "%1, fra %2 min", "%1, in %2 Min.", "%1, dans %2 min", "%1, en %2 min", "%1, za %2 min", "%1, %2 perc múlva",
        "%1, через %2 мин", "%1, za %2 min", "%1, em %2 min", "%1、あと%2分"};
    constexpr const char* kLoose[kLanguages] = {"%1: the orcs are in the town", "%1: gli orchi sono in città", "%1: Die Orks sind in der Stadt", "%1 : les orques sont en ville",
        "%1: los orcos están en la ciudad", "%1: orkowie są w mieście", "%1: az orkok a városban vannak", "%1: орки в городе", "%1: skřeti jsou ve městě",
        "%1: os orcs estão na cidade", "%1：オークが町にいる"};
    constexpr const char* kFallen[kLanguages] = {"%1: %2 of %3 slain", "%1: abbattuti %2 su %3", "%1: %2 von %3 erschlagen", "%1 : %2 abattus sur %3", "%1: %2 de %3 abatidos",
        "%1: pokonani %2 z %3", "%1: %2 / %3 legyőzve", "%1: убито %2 из %3", "%1: poraženo %2 z %3", "%1: %2 de %3 abatidos", "%1：%3体中%2体"};

    // Who comes, how many of a hundred, and what they may have in their hands: what the game's own scripts give them.
    struct Kind
    {
        uint16_t type, share;
        uint16_t arms[5];
    };
    constexpr uint16_t kLarge = 39;
    constexpr Kind kKinds[] = {
        {38, 36, {1764, 1722, 1741, 1720, 1712}},       // warriors
        {85, 24, {1722, 1741, 1764, 1720, 1713}},
        {86, 13, {1733, 1732, 1743, 1733, 1731}},       // hunters
        {87, 7, {1733, 1732, 1764, 1741, 1733}},        // breeders
        {67, 11, {1878, 1715, 1716, 1878, 1715}},       // shamans
        {kLarge, 9, {1801, 1801, 1800, 1801, 1800}},        // the large ones: ogres
    };
    constexpr Kind kChief{37, 0, {1726, 1738, 1766, 1800, 1726}}, kChampion{84, 0, {1738, 1801, 1778, 1738, 1778}}, kGreat{40, 0, {1770, 1801, 1770, 1800, 1770}};

    constexpr uint32_t kDeals = 0x1000 | 0x2000 | 0x4000 | 0x4000000;      // smith, merchant, master, stable
    constexpr uint32_t kSoldier = 0x4000, kFarmer = 0x8;
    constexpr int kOnOne = 3;                   // orcs that go for the same one of the town
    constexpr float kStrikes = 25.0f;           // tiles from the hero: some way beyond it the game lets nobody strike, who meets there only stands and looks
    // ... and for the hero; the others look for something else to do. Six of them at level 20, seven from 40 on: they are a match for him, one by one.
    int onHero(uint32_t level) { return 5 + std::min(static_cast<int>(level) / 20, 2); }
    // There are so many of them: each falls after as much as half the blows that another of his level takes.
    constexpr float kLife = 0.6f;
    constexpr double kStuck = 9.0;              // seconds without a step or a blow, and far from whom it wants
    bool child(uint32_t type) { return (type >= 702 && type <= 705) || (type >= 229 && type <= 231); }

    // What the savegame keeps: the day it was told, when the next one is told (the game's minutes), how far it is, which town, how many have fallen, until when that lasts (the game's minutes), and the hero's level when
    // they came: that says how many they are and what it is worth, to the end.
    enum State : int { Nothing, Told, Loose, Fighting, Won, Lost };
    struct Kept
    {
        int day = -1, state = Nothing, town = 0, slain = 0, until = 0, level = 0, next = 0;
        int theirs = 0;                         // of the slain: by the soldiers
        bool operator==(const Kept&) const = default;
    };
    constexpr const char *kWhat = "ancaria_invasion", *kCount = "ancaria_invasion_n", *kUntil = "ancaria_invasion_t", *kHeros = "ancaria_invasion_l", *kNext = "ancaria_invasion_w";

    struct Orc
    {
        uint32_t id = 0, type = 0;
        const cObject* object = nullptr;
        double thinks = 0.0, told = 0.0;        // seconds: when it looks round next, when it was last given an order
        uint32_t target = 0;
        bool hunts = false;                     // the hero, before all others
        bool on = false;                        // on the way to the target, not yet at blows
        float column = 0.0f, row = 0.0f;        // where it got on last, and when
        double moved = 0.0;
    };
    struct Local                                // somebody of the town who may fall
    {
        uint32_t id = 0, type = 0, name = 0;
        const cObject* object = nullptr;
        int column = 0, row = 0, layer = 0;
        uint32_t behavior = 0, hands[2] = {};
        uint32_t target = 0;                    // of a soldier: whom he goes for
        uint32_t level = 0;                     // ... and what he was before they came
        uint32_t lost = 0;                      // ... and who ran away from him
        double thinks = 0.0, told = 0.0, close = 0.0;   // seconds; `close`: when he last had him before his sword
        float onColumn = 0.0f, onRow = 0.0f;    // where he got on last, and when
        double moved = 0.0;
        int32_t toX = 0, toY = 0;               // where he is led to, units of the world; 0: nowhere
        double sent = 0.0;                      // ... and since when
    };
    struct Spared                               // somebody of the town whom nobody attacks meanwhile
    {
        uint32_t id = 0, type = 0;
        const cObject* object = nullptr;
        uint32_t side = 0;                      // it was theirs
    };
    struct News
    {
        std::wstring line;
        std::string aside;
    };

    struct
    {
        bool installed = false;
        bool off = false;                       // they were not wanted a moment ago
        bool still = false;                     // ... or there is no savegame to ask, or it is a network game: what was there is taken away
        Kept kept;
        Invasions::Now now;
        std::array<Portal, kPortals> portals;
        std::vector<Orc> orcs;
        std::vector<Local> locals;
        std::vector<Spared> spared;
        std::deque<News> news;
        double looked = 0.0, played = 0.0, before = 0.0;    // seconds; `played`: since the world is there
        uint32_t loads = 0;
        double next = 0.0, round = 0.0, over = 0.0;         // when the next one comes, when the town was last looked round, since when it is over (0: it is not)
        double ways = 0.0;                                  // when the ways were last looked for
        bool tested = false;
        int led = 0;                                        // how often a soldier was led on, for the log
        double said = 0.0;                                  // ... and when it told last how it goes
    } g;

    std::atomic<uint32_t> g_saved{0};           // the square of the town that was last saved, 0: of none

    // The soldiers who got the orcs' level for the time of the fight still have the swords of their own: their blows are worth as much more. Read on any thread.
    // The dead leave the world, and the game may put the next orc where one of them was: each is known by his kind as well.
    struct Strong
    {
        std::atomic<const void*> who{nullptr};
        std::atomic<uint32_t> type{0};
        std::atomic<float> by{1.0f};            // as many times his own
    };
    std::array<Strong, 48> g_strong;
    std::atomic<const void*> g_hero{nullptr};                       // whoever turns on him strikes as he always did
    // ... and of that so much. All of them together would win alone, thirty orcs in a minute and a half: the town is the hero's to save. They slay one for two of his, and the
    // first few anyway; whoever is ahead of that only wounds.
    constexpr float kFirst = 3.0f, kForOne = 0.5f, kMost = 0.6f, kLeastOf = 0.1f, kEach = 0.17f;
    std::atomic<float> g_share{kMost};
    std::atomic<bool> g_struck{false};                              // blows are watched
    std::array<std::atomic<const void*>, 64> g_theirs;              // the orcs whom a soldier struck last

    void strike(const void* orc, bool soldier)
    {
        const auto it = std::ranges::find_if(g_theirs, [orc](const auto& o) { return o.load(std::memory_order_relaxed) == orc; });
        if (it != g_theirs.end())
        {
            if (!soldier)
            {
                *it = nullptr;
            }
            return;
        }
        for (auto& free : g_theirs)
        {
            const void* none = nullptr;
            if (!soldier || free.compare_exchange_strong(none, orc))
            {
                return;
            }
        }
    }

    void strengthen(const cCreature* c, uint32_t from, uint32_t to)
    {
        g_struck = true;
        for (auto& free : g_strong)
        {
            const void* none = nullptr;
            if (free.who.load() == c || free.who.compare_exchange_strong(none, c))
            {
                free.type = c->type;
                free.by = 1.0f + 0.30f * (static_cast<float>(to) - static_cast<float>(from));
                return;
            }
        }
    }

    // Whoever fell makes room for the one who comes in his place.
    void forgetStrength(const void* c)
    {
        for (auto& s : g_strong)
        {
            const void* is = c;
            s.who.compare_exchange_strong(is, nullptr);
        }
    }

    void weaken()
    {
        for (auto& s : g_strong)
        {
            s.who = nullptr;
        }
        for (auto& o : g_theirs)
        {
            o = nullptr;
        }
        g_share = kMost;
        g_struck = false;
    }

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    // ---- How much of it: 28 of them out of three portals and 500 gold at level 8, a hundred out of five from 44 on, and 25000 from 57 on

    int level() { return std::max(g.kept.level, static_cast<int>(kLeast)); }
    int all() { return Config::debug.invasionOrcs > 0 ? std::min(Config::debug.invasionOrcs, 250) : std::min(12 + 2 * level(), 100); }
    int atOnce() { return std::min(8 + level() / 2, 24); }
    int gates() { return level() < 20 ? 3 : level() < 32 ? 4 : kPortals; }
    int gold()
    {
        const double is = 7.8 * level() * level(), step = is < 9950.0 ? 100.0 : 500.0;
        return std::min(static_cast<int>(std::lround(is / step) * step), 25000);
    }
    int needed() { return (all() * 85 + 99) / 100; }
    // The town pays him for what he did: all of it if at least half of those that had to fall fell by his hand or his companions', and less, down to a tenth, if the soldiers did it.
    float part() { return std::clamp(static_cast<float>(g.kept.slain - g.kept.theirs) / (0.5f * static_cast<float>(needed())), 0.1f, 1.0f); }
    // Their level, as bronze knows it; their leaders have three more. Below 0.85 of the hero's, from 92 on fifteen levels below it, the game gives a twenty-fifth of
    // the experience and writes their names in grey (00551530): they were there, all of them (a player, 1/1/2027). Like this it is a third to a half.
    int orcs() { return std::max(1, level() - 2 - std::min(level() / 15, 9)); }

    // ---- The savegame

    Kept read()
    {
        Kept k;
        int32_t what = 0;
        if (GameScript::value(kWhat, what))
        {
            k.day = (what & 0xFFFF) == 0xFFFF ? -1 : what & 0xFFFF;
            k.state = what >> 16 & 0xF;
            k.town = std::min(what >> 20 & 0xFF, static_cast<int>(std::size(kTowns)) - 1);
            int32_t count = 0;
            GameScript::value(kCount, count);
            k.slain = count & 0xFFFF;
            k.theirs = count >> 16 & 0xFFFF;
            GameScript::value(kUntil, k.until);
            GameScript::value(kHeros, k.level);
        }
        GameScript::value(kNext, k.next);
        return k;
    }

    void keep(const Kept& k)
    {
        if (!GameScript::keep(kWhat, (k.day & 0xFFFF) | k.state << 16 | k.town << 20) || !GameScript::keep(kCount, k.slain | k.theirs << 16) || !GameScript::keep(kUntil, k.until) ||
            !GameScript::keep(kHeros, k.level) || !GameScript::keep(kNext, k.next))
        {
            LOG("Invasions: the savegame does not take it");
        }
        g.kept = k;
    }

    // Who fell and has nobody in his place yet: four numbers each. Without a type it is free.
    constexpr int kGraves = 40;
    std::string grave(int i, char field) { return "ancaria_fallen" + std::to_string(i / 10) + std::to_string(i % 10) + field; }

    void bury(const Local& l)
    {
        if (Garrison::knows(l.type, l.column, l.row))
        {
            return;                             // garrison.h sees to him
        }
        for (int i = 0; i < kGraves; ++i)
        {
            int32_t who = 0;
            if (GameScript::value(grave(i, 'a').c_str(), who) && who)
            {
                continue;
            }
            const int kind = l.behavior & kSoldier ? 2 : l.behavior & kFarmer ? 1 : 0;
            GameScript::keep(grave(i, 'b').c_str(), l.column | l.row << 13 | l.layer << 26);
            GameScript::keep(grave(i, 'c').c_str(), static_cast<int32_t>(l.hands[0] | l.hands[1] << 15));
            GameScript::keep(grave(i, 'a').c_str(), static_cast<int32_t>(l.type | static_cast<uint32_t>(kind) << 15));
            return;
        }
    }

    // ---- The world

    bool ours(uint32_t id)
    {
        return std::ranges::any_of(g.portals, [id](const Portal& p) { return standsIn(p, id); }) ||
            std::ranges::any_of(g.orcs, [id](const Orc& o) { return o.id == id && still(o.id, o.object, o.type); });
    }

    // ---- The ways

    // How many steps it is from every tile around the town to where they want to go. The game finds the way of a creature for some thirty tiles only, and hardly
    // around a house: whoever is farther away gets it from here, a stretch at a time.
    class Ways
    {
    public:
        static constexpr uint16_t kNone = 0xFFFF;

        // `from`: where they want to go. False: nobody knows the tiles (without the lit world).
        bool look(const Place& middle, std::span<const Place> from, double now)
        {
            if (now - m_read > 8.0 || middle.column != m_column + kReach || middle.row != m_row + kReach)
            {
                WorldLight::Sight s;
                const cWorldView* const view = WorldLight::sight(s) ? static_cast<const cWorldView*>(s.view) : nullptr;
                if (!view)
                {
                    m_steps.clear();
                    return false;
                }
                m_read = now;
                m_column = middle.column - kReach;
                m_row = middle.row - kReach;
                m_free.assign(kSide * kSide, 0);
                for (int r = 0; r < kSide; ++r)
                {
                    for (int c = 0; c < kSide; ++c)
                    {
                        const Tile* const tile = view->tileAt(m_column + c, m_row + r);
                        const int low = tile ? tile->nature & 15 : 1;       // a bridge is water that lets them through
                        m_free[static_cast<size_t>(r * kSide + c)] = low != 1 && low != 2 && !(tile->marks & 8);     // the last: nobody gets on it (004EBCEB)
                    }
                }
            }
            m_steps.assign(kSide * kSide, kNone);
            m_queue.clear();
            for (const Place& p : from)
            {
                if (const int i = index(p.column, p.row); i >= 0)
                {
                    m_steps[static_cast<size_t>(i)] = 0;
                    m_queue.push_back(i);
                }
            }
            for (size_t at = 0; at < m_queue.size(); ++at)
            {
                const int i = m_queue[at], c = i % kSide, r = i / kSide;
                for (int d = 0; d < 4; ++d)
                {
                    const int x = c + kColumn[d], y = r + kRow[d], n = y * kSide + x;
                    if (x >= 0 && x < kSide && y >= 0 && y < kSide && m_free[static_cast<size_t>(n)] && m_steps[static_cast<size_t>(n)] == kNone)
                    {
                        m_steps[static_cast<size_t>(n)] = static_cast<uint16_t>(m_steps[static_cast<size_t>(i)] + 1);
                        m_queue.push_back(n);
                    }
                }
            }
            return true;
        }

        uint16_t steps(int column, int row) const
        {
            const int i = m_steps.empty() ? -1 : index(column, row);
            return i < 0 ? kNone : m_steps[static_cast<size_t>(i)];
        }

        // The same for whoever stands at the edge of something.
        uint16_t around(int column, int row) const
        {
            uint16_t least = kNone;
            for (int i = 0; i < 25; ++i)
            {
                least = std::min(least, steps(column + i % 5 - 2, row + i / 5 - 2));
            }
            return least;
        }

        // So many steps on from there; false: there is no way.
        bool on(int column, int row, int many, Place& to) const
        {
            int c = column, r = row;
            uint16_t least = kNone;
            for (int i = 0; i < 25; ++i)        // whoever stands at the edge of something
            {
                const int x = column + i % 5 - 2, y = row + i / 5 - 2;
                if (const uint16_t s = steps(x, y); s < least)
                {
                    least = s;
                    c = x;
                    r = y;
                }
            }
            if (least == kNone)
            {
                return false;
            }
            while (many-- > 0 && steps(c, r))
            {
                const uint16_t here = steps(c, r);
                const int turn = rand() % 4;
                for (int k = 0; k < 4; ++k)
                {
                    const int d = (turn + k) % 4;
                    if (steps(c + kColumn[d], r + kRow[d]) < here)
                    {
                        c += kColumn[d];
                        r += kRow[d];
                        break;
                    }
                }
            }
            to = {static_cast<int16_t>(c), static_cast<int16_t>(r)};
            return true;
        }

    private:
        static constexpr int kReach = 64, kSide = 2 * kReach + 1, kColumn[] = {1, 0, -1, 0}, kRow[] = {0, 1, 0, -1};
        int m_column = 0, m_row = 0;            // of the first tile
        double m_read = -100.0;
        std::vector<uint8_t> m_free;
        std::vector<uint16_t> m_steps;
        std::vector<int> m_queue;

        int index(int column, int row) const
        {
            const int c = column - m_column, r = row - m_row;
            return c >= 0 && c < kSide && r >= 0 && r < kSide ? r * kSide + c : -1;
        }
    };
    Ways g_ways, g_front;                       // to the hero, and for the soldiers to the nearest orc

    Place tileOf(const cObject* o) { return {static_cast<int16_t>(static_cast<float>(o->x) / kTile), static_cast<int16_t>(static_cast<float>(o->y) / kTile)}; }

    float apart(const cObject* a, const cObject* b) { return gap(a, static_cast<float>(b->x) / kTile, static_cast<float>(b->y) / kTile); }

    void go(cCreature* c, const Place& to) { sendTo(c, static_cast<int32_t>((to.column + 0.5f) * kTile), static_cast<int32_t>((to.row + 0.5f) * kTile)); }

    // ---- The portals

    // The town's are in no order: the few of a small invasion lie as far apart as they can.
    const Place& door(int number)
    {
        const Place (&all)[kPortals] = kTowns[g.kept.town].portals;
        std::array<int, kPortals> order{};
        for (int n = 1; n < kPortals; ++n)
        {
            float most = -1.0f;
            for (int i = 1; i < kPortals; ++i)
            {
                float least = 1e9f;
                for (int k = 0; k < n; ++k)
                {
                    const Place& o = all[order[static_cast<size_t>(k)]];
                    least = std::min(least, std::hypot(static_cast<float>(all[i].column - o.column), static_cast<float>(all[i].row - o.row)));
                }
                if (least > most)
                {
                    most = least;
                    order[static_cast<size_t>(n)] = i;
                }
            }
        }
        return all[order[static_cast<size_t>(number)]];
    }

    void open(double now)
    {
        for (int i = 0; i < gates(); ++i)
        {
            if (Portal& p = g.portals[static_cast<size_t>(i)]; !p)
            {
                p = openAt(door(i).column, door(i).row, now + 0.35 * i);
            }
        }
    }

    // ---- The orcs

    const Kind& whoComes(int number)
    {
        // Their leaders, the same ones every time: seven of a hundred, two of twenty-eight.
        constexpr struct { int of100; const Kind* who; } kLeaders[] = {{94, &kChampion}, {52, &kChief}, {74, &kChief}, {80, &kGreat}, {28, &kChief}, {60, &kChampion}, {90, &kChief}};
        const int many = std::min((7 * all() + 50) / 100, static_cast<int>(std::size(kLeaders)));
        for (int i = 0; i < many; ++i)
        {
            if (number == kLeaders[i].of100 * all() / 100)
            {
                return *kLeaders[i].who;
            }
        }
        int k = rand() % 100;
        for (const Kind& kind : kKinds)
        {
            if ((k -= kind.share) < 0)
            {
                return kind.type == kLarge && level() < 16 && rand() % 3 ? kKinds[0] : kind;
            }
        }
        return kKinds[0];
    }

    void comeOut(int number, double now)
    {
        const Place out = door(number % gates());
        const Kind& kind = whoComes(number);
        int column = out.column + rand() % 2, row = out.row + rand() % 2;
        for (int tries = 0; tries < 12 && g_ways.steps(column, row) == Ways::kNone; ++tries)
        {
            column = out.column - 1 + rand() % 5;
            row = out.row - 1 + rand() % 5;
        }
        cCreature* const c = foe(kind.type, kind.arms[rand() % 5], column, row, static_cast<uint32_t>(orcs() + (kind.share ? 0 : 3)), &ours);
        if (!c)
        {
            LOG("Invasions: nobody of type {} came out at {} {}", kind.type, column, row);
            return;
        }
        if (kind.share)
        {
            c->health = c->maxHealth = std::max(1, static_cast<int>(kLife * static_cast<float>(c->maxHealth)));
        }
        Orc orc{c->id, c->type, c, now + 0.3};
        orc.hunts = rand() % 100 < 55;
        orc.moved = now;
        g.orcs.push_back(orc);
    }

    // `last`: nobody comes after them, they go for the hero wherever he is.
    void command(Orc& orc, cCreature* c, const cCreature* hero, bool last, double now)
    {
        if (!(at<uint32_t>(c, kFlags) & kLives))
        {
            orc.moved = now;                    // the hero is far away: nobody moves there
            return;
        }
        if (now < orc.thinks)
        {
            return;
        }
        orc.thinks = now + 1.3 + 0.09 * (orc.id % 11);
        const float column = static_cast<float>(c->x) / kTile, row = static_cast<float>(c->y) / kTile;
        const auto on = [&orc](uint32_t id) { return static_cast<int>(std::ranges::count(g.orcs, id, &Orc::target)) - (orc.target == id); };
        const cObject* best = nullptr;
        float least = 24.0f;
        orc.hunts = orc.hunts || last;
        const bool with = !dead(hero) && hero->floor == c->floor, out = with && gap(hero, column, row) > kStrikes;     // on to where he is, whoever stands in its way
        if (with && (out || g.orcs.size() < 8 || on(hero->id) < onHero(at<uint16_t>(hero, kLevel))))
        {
            best = hero;
            least = out ? 0.0f : std::min(24.0f, last ? 1.0f : gap(hero, column, row) * (orc.hunts ? 0.35f : 1.0f));
        }
        for (const Local& l : g.locals)
        {
            const cObject* const o = still(l.id, l.object, l.type);
            if (!o || o->floor != c->floor || Refuge::hides(l.id) || (with && apart(hero, o) > kStrikes + 2.0f))
            {
                continue;
            }
            // Whoever has a soldier at his throat turns round, wherever he was going, and has it out with him.
            const bool struck = l.target == orc.id && gap(o, column, row) < 5.0f;
            const float away = gap(o, column, row) * (struck ? 0.2f : 1.0f) * (l.id == orc.target ? 0.7f : 1.0f);
            if (away < least && (struck || on(l.id) < kOnOne))
            {
                least = away;
                best = o;
            }
        }
        if (at<uint16_t>(c, kDoes) > kHalts || std::hypot(column - orc.column, row - orc.row) > 1.2f || (best && gap(best, column, row) < 7.0f))
        {
            orc.column = column;
            orc.row = row;
            orc.moved = now;
        }
        else if (now - orc.moved > kStuck)
        {
            // It does not get there. Another one comes out of a portal for it, but not while the hero looks.
            if (!inSight(column, row, hero, 120.0))
            {
                LOG("Invasions: one was stuck at {:.0f} {:.0f}, type {}", column, row, orc.type);
                take(orc.id, orc.object, orc.type);
                orc.id = 0;
                return;
            }
            orc.moved = now - 0.5 * kStuck;
            best = nullptr;
        }
        const Place here = tileOf(c);
        Place way;
        if (best == hero && g_ways.steps(here.column, here.row) > 15 && g_ways.on(here.column, here.row, 14, way))
        {
            go(c, way);
            orc.target = out ? 0 : hero->id;    // whoever is still on the way keeps nobody from him
            orc.on = true;
        }
        else if (best)
        {
            if (best->id != orc.target || orc.on || now - orc.told > 5.0)
            {
                strike(c, best);
                orc.target = best->id;
                orc.on = false;
                orc.told = now;
            }
        }
        else
        {
            // Nothing to do for it here: through the town, nearer to the hero as a rule.
            const Place square = kTowns[g.kept.town].square;
            if (!g_ways.on(here.column + rand() % 13 - 6, here.row + rand() % 13 - 6, rand() % 12, way))
            {
                way = {static_cast<int16_t>(square.column + rand() % 9 - 4), static_cast<int16_t>(square.row + rand() % 9 - 4)};
            }
            go(c, way);
            orc.target = 0;
            orc.thinks += 1.5;
        }
    }

    // ---- The town

    // Children and whoever trades, teaches or has something to say are nobody's foe from now on; the others may fall, and are noted. Who is no soldier and has
    // nothing to sell or to tell runs home, the children too.
    void lookRound(double now)
    {
        g.round = now;
        const Place square = kTowns[g.kept.town].square;
        everything([&](cObject* o) {
            if (gap(o, square.column, square.row) > kTown)
            {
                return;
            }
            cCreature* const c = o->asCreature();
            if (!c || at<int32_t>(c, kMaster) > 0 || dead(c))
            {
                return;
            }
            const uint32_t behavior = at<uint32_t>(c, kBehavior), of = at<uint32_t>(c, kSides);
            if (of != kPeople && !(of == kGuards && behavior & kSoldier))
            {
                return;
            }
            if (child(c->type) || at<uint32_t>(c, kTrades) & kDeals || at<int32_t>(c, kSays) > 0 || at<uint8_t>(c, kFlagsToo) & 8 || (at<int32_t>(c, kGroup) > 0 && !(behavior & kSoldier)))
            {
                side(c, kUntouched);
                g.spared.push_back({c->id, c->type, c, of});
                if (child(c->type) && at<int32_t>(c, kSays) <= 0)
                {
                    Refuge::flee(c);
                }
                return;
            }
            if (std::ranges::any_of(g.locals, [c](const Local& l) { return l.id == c->id && l.object == c; }))
            {
                return;
            }
            Local l{c->id, c->type, at<uint32_t>(c, kNameText), c};
            l.column = static_cast<int>(static_cast<float>(at<int32_t>(c, kHome + 4)) / kTile);
            l.row = static_cast<int>(static_cast<float>(at<int32_t>(c, kHome + 8)) / kTile);
            l.layer = at<uint8_t>(c, kHome + 12) & 0xF;
            l.behavior = behavior;
            if (behavior & kSoldier)
            {
                const uint32_t own = at<uint16_t>(c, kLevel), wants = inDifficulty(orcs());
                strengthen(c, std::min(own, wants), wants);
                if (own < wants)
                {
                    l.level = own;              // the towns of the first hours have guards of the first hours: a match for them as long as it lasts
                    grow(c, wants);
                }
            }
            for (int i = 0; i < 2; ++i)
            {
                const cObject* const held = cObjectManager::instance()->object(at<uint32_t>(c, kWorn + 4 * (12 + static_cast<size_t>(i))));
                l.hands[i] = held && held->type < 0x7FFF ? held->type : 0;
            }
            g.locals.push_back(l);
            if (!(behavior & kSoldier))
            {
                Refuge::flee(c);
            }
        });
    }

    // The soldiers go for the orcs wherever in the town they are, and not only for the one before them.
    void defend(const cCreature* hero, double now)
    {
        const bool with = !dead(hero) && !hero->floor;
        for (Local& l : g.locals)
        {
            cObject* const is = l.behavior & kSoldier ? still(l.id, l.object, l.type) : nullptr;
            cCreature* const c = static_cast<cCreature*>(is);
            if (!c || dead(c) || c->floor || !(at<uint32_t>(c, kFlags) & kLives))
            {
                l.moved = now;                  // far from the hero nobody moves
                continue;
            }
            press(c);
            const float column = static_cast<float>(c->x) / kTile, row = static_cast<float>(c->y) / kTile;
            const uint16_t acts = at<uint16_t>(c, kActs), does = at<uint16_t>(c, kDoes);
            if (does > kHalts || std::hypot(column - l.onColumn, row - l.onRow) > 0.7f)
            {
                l.onColumn = column;
                l.onRow = row;
                l.moved = now;
            }
            // Every few seconds a guard's own life looks round, finds nobody near and sends him back to his post (0054440F): not while he is led.
            if (l.toX && !fights(acts))
            {
                put<uint16_t>(c, kActs, 0);
                put<uint16_t>(c, kActs + 2, kIdles);
                if (at<int32_t>(c, kToX) != l.toX || at<int32_t>(c, kToY) != l.toY)
                {
                    walk(c, l.toX, l.toY, 0, 2);
                }
                else if (does != 1 && now - l.sent > 0.4)
                {
                    l.thinks = now;             // he is there: on at once
                }
            }
            if (now < l.thinks)
            {
                continue;
            }
            l.thinks = now + 1.0 + 0.07 * (l.id % 13);
            const cObject* best = nullptr;
            float least = 34.0f;
            for (const Orc& o : g.orcs)
            {
                const cObject* const foe = still(o.id, o.object, o.type);
                if (!foe || dead(static_cast<const cCreature*>(foe)) || foe->floor || (with && apart(hero, foe) > kStrikes + 2.0f))
                {
                    continue;
                }
                // Three on one are enough as long as there are others; whoever strikes at him comes first, whom he fights already he does not leave for one a step
                // nearer, and whoever only runs past him he lets run.
                const auto on = std::ranges::count(g.locals, o.id, &Local::target) - (l.target == o.id);
                const float is_ = gap(foe, column, row);
                if (l.target == o.id && is_ < 2.6f)
                {
                    l.close = now;
                }
                l.lost = l.target == o.id && now - l.close > 4.0 ? o.id : l.lost;
                const float away = is_ * (l.target == o.id ? 0.6f : 1.0f) * (o.target == l.id && is_ < 5.0f ? 0.4f : 1.0f) + (on >= 3 ? 12.0f : 0.0f) +
                    (l.lost == o.id && is_ > 2.6f ? 14.0f : 0.0f);
                if (away < least)
                {
                    least = away;
                    best = foe;
                }
            }
            // The game finds his way for some thirty tiles, and hardly around a house: an order to strike from farther off leaves him where he stands. So he is led
            // to where they are, and out of wherever he does not get on; and he walks, for an order to go there is one to stand guard to him.
            const Place here = tileOf(c);
            const uint16_t steps = g_front.around(here.column, here.row);
            const bool led = steps != Ways::kNone && (steps > 15 || (steps > 3 && (now - l.moved > 2.5 || (with && gap(hero, column, row) > kStrikes))));
            if (Place way{}; led && g_front.on(here.column, here.row, 16, way) && (way.column != here.column || way.row != here.row))
            {
                put<uint16_t>(c, kActs, 0);
                put<uint16_t>(c, kActs + 2, kIdles);
                put<uint32_t>(c, kActs + 8, 0);
                if (!l.toX || does != 1 || now - l.moved > 1.5 || gap(c, static_cast<float>(l.toX) / kTile, static_cast<float>(l.toY) / kTile) < 9.0f)
                {
                    l.toX = static_cast<int32_t>((way.column + 0.5f) * kTile);
                    l.toY = static_cast<int32_t>((way.row + 0.5f) * kTile);
                    walk(c, l.toX, l.toY, 0, 2);
                    l.sent = now;
                    ++g.led;
                }
                l.target = 0;
                continue;
            }
            l.toX = 0;
            if (best && (best->id != l.target || !at<uint16_t>(c, kActs) || now - l.told > 5.0))
            {
                put<uint32_t>(c, kPace, 2);
                strike(c, best);
                l.close = best->id != l.target ? now : l.close;
                l.told = now;
            }
            l.target = best ? best->id : 0;
        }
    }

    // It is won or lost, and the last orc is gone: back to their posts.
    void standDown()
    {
        weaken();
        for (const Local& l : g.locals)
        {
            cObject* const is = l.behavior & kSoldier ? still(l.id, l.object, l.type) : nullptr;
            if (cCreature* const c = static_cast<cCreature*>(is); c && !dead(c) && !c->floor)
            {
                put<uint32_t>(c, kActs, 0);
                put<uint32_t>(c, kActs + 8, 0);
                put<uint32_t>(c, kPace, 1);
                if (l.level)
                {
                    grow(c, l.level);
                }
                if (gap(c, l.column + 0.5f, l.row + 0.5f) > 2.0f && !l.layer)
                {
                    go(c, {static_cast<int16_t>(l.column), static_cast<int16_t>(l.row)});
                }
            }
        }
    }

    // The town is as it was.
    void quiet()
    {
        if (g.locals.empty() && g.spared.empty())
        {
            return;
        }
        standDown();
        Refuge::over();
        for (const Spared& s : g.spared)
        {
            if (cObject* const o = still(s.id, s.object, s.type); o && at<uint32_t>(o, kSides) == kUntouched)
            {
                side(static_cast<cCreature*>(o), s.side);
            }
        }
        LOG("Invasions: all is quiet again, {} of the town as they were", g.spared.size());
        g.locals.clear();
        g.spared.clear();
    }

    void countTheFallen()
    {
        std::erase_if(g.locals, [](const Local& l) {
            const cObject* const o = still(l.id, l.object, l.type);
            if (!o)
            {
                return true;                    // far away, and put aside by the game
            }
            if (!dead(static_cast<const cCreature*>(o)))
            {
                return false;
            }
            LOG("Invasions: one of the town fell, type {} at {} {}", l.type, l.column, l.row);
            forgetStrength(o);
            bury(l);
            return true;
        });
    }

    // Somebody else lives where they lived: one at a time, and never before the hero's eyes.
    void replace(const cCreature* hero)
    {
        for (int i = 0; i < kGraves; ++i)
        {
            int32_t who = 0, where = 0, hands = 0;
            if (!GameScript::value(grave(i, 'a').c_str(), who) || !who || !GameScript::value(grave(i, 'b').c_str(), where))
            {
                continue;
            }
            const int column = where & 0x1FFF, row = where >> 13 & 0x1FFF, layer = where >> 26 & 0xF;
            if (Garrison::knows(who & 0x7FFF, column, row))
            {
                GameScript::keep(grave(i, 'a').c_str(), 0);
                continue;
            }
            if (inSight(static_cast<float>(column), static_cast<float>(row), hero, 500.0) || gap(hero, static_cast<float>(column), static_cast<float>(row)) > 400.0f)
            {
                continue;
            }
            GameScript::value(grave(i, 'c').c_str(), hands);
            GameScript::Line line(GameScript::CreateNpc);
            line.text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, who & 0x7FFF);
            for (const int32_t held : {hands & 0x7FFF, hands >> 15 & 0x7FFF})
            {
                if (held)
                {
                    line.number(GameScript::Type, held);
                }
            }
            const int kind = who >> 15 & 3;
            line.tile(GameScript::Position, column, row, layer).alone(GameScript::Friend).alone(kind == 2 ? GameScript::Soldier : kind == 1 ? GameScript::Farmer : GameScript::Townsman).run();
            GameScript::keep(grave(i, 'a').c_str(), 0);
            LOG("Invasions: somebody new, type {} at {} {}", who & 0x7FFF, column, row);
            return;
        }
    }

    // ---- When and where

    bool onTheMap(const cCreature* hero)
    {
        const float column = static_cast<float>(hero->x) / kTile, row = static_cast<float>(hero->y) / kTile;
        const float x = 0.35741f * (column - row) + 1018.75f, y = 0.35794f * (column + row) - 186.947f;
        return x > 40.0f && x < 2008.0f && y > 40.0f && y < 2776.0f;
    }

    // One of the five towns nearest to him, as he has to get there; not where the merchant with the wagon is, nor where the last one was.
    int choose(int minute, const cCreature* hero)
    {
        std::vector<std::pair<float, int>> near_;
        for (int i = 0; i < static_cast<int>(std::size(kTowns)); ++i)
        {
            const float away = gap(hero, kTowns[i].square.column, kTowns[i].square.row);
            if (away < 1500.0f && kTowns[i].name != Caravan::town() && (Config::debug.invasion || g.kept.day < 0 || i != g.kept.town))
            {
                near_.emplace_back(away, i);
            }
        }
        std::ranges::sort(near_);
        const size_t n = Config::debug.invasion ? std::min<size_t>(near_.size(), 1) : std::min<size_t>(near_.size(), 5);
        return n ? near_[static_cast<size_t>(Happenings::chance(minute, 2) * static_cast<double>(n)) % n].second : -1;
    }

    std::wstring townName() { return Language::text(kTowns[g.kept.town].name); }

    void tell(const char* const (&line)[kLanguages], std::string aside)
    {
        g.news.push_back({Happenings::wide(line[language()]) + townName(), std::move(aside)});
    }

    // `there`: where the arrow of the panel points to; none: the square.
    void show(const char* const (&says)[kLanguages], std::initializer_list<std::string> more, const cObject* there = nullptr)
    {
        std::vector<std::string> with = {Happenings::narrow(townName())};
        with.insert(with.end(), more);
        const std::wstring wide = Happenings::wide(Happenings::filled(says[language()], with).c_str());
        const auto& is = Happenings::all()[static_cast<size_t>(Happenings::Which::Invasion)];
        const Place square = kTowns[g.kept.town].square;
        const double column = there ? there->x / kTile : square.column + 0.5, row = there ? there->y / kTile : square.row + 0.5;
        if (!is || is->says != wide || is->end != Happenings::Happening::End::Not || std::hypot(is->column - column, is->row - row) > 2.0)
        {
            Happenings::set(Happenings::Which::Invasion, {Happenings::wide(kTitle[language()]), wide, true, column, row});
        }
    }

    // Of the last few: the nearest one.
    const cObject* lastOne(const cCreature* hero)
    {
        if (g.orcs.size() > 8 || g.kept.slain + static_cast<int>(g.orcs.size()) < all())
        {
            return nullptr;
        }
        const cObject* best = nullptr;
        for (const Orc& o : g.orcs)
        {
            const cObject* const is = still(o.id, o.object, o.type);
            const float column = static_cast<float>(hero->x) / kTile, row = static_cast<float>(hero->y) / kTile;
            best = is && (!best || gap(is, column, row) < gap(best, column, row)) ? is : best;
        }
        return best;
    }

    // The world is another one: what was in the last is gone with it.
    void forget()
    {
        weaken();
        g.portals = {};
        g.orcs.clear();
        g.locals.clear();
        g.spared.clear();
        g.news.clear();
        Refuge::forget();
        g.over = 0.0;
        g.now = {};
        g.kept = {};
        g.played = 0.0;
        Happenings::clear(Happenings::Which::Invasion);
    }

    void drop()
    {
        for (const Orc& o : g.orcs)
        {
            take(o.id, o.object, o.type);
        }
        for (Portal& p : g.portals)
        {
            close(p);
        }
        forget();
    }

    void end(cCreature* hero, bool won, double now)
    {
        Kept k = g.kept;
        k.state = won ? Won : Lost;
        keep(k);
        g.over = now;
        Happenings::end(Happenings::Which::Invasion, won);
        if (won)
        {
            const uint32_t learned = share(hero, kShare * part());
            const int step = gold() < 5000 ? 10 : 100, pays = static_cast<int>(std::lround(static_cast<float>(gold()) * part() / static_cast<float>(step))) * step;
            reward(hero, pays, learned);
            tell(kSaved, Happenings::filled(kThanks[language()], {Happenings::large(pays), Happenings::large(learned)}));
        }
        else
        {
            tell(kSacked, kAgain[language()]);
        }
        LOG("Invasions: {} at town {}, {} of {} slain, {} of them by the soldiers, {} still there; he gets {:.2f} of it; soldiers were led to them {} times", won ? "won" : "lost", k.town,
            k.slain, all(), k.theirs, g.orcs.size(), won ? part() : 0.0f, g.led);
        g.led = 0;
    }

    void fight(cCreature* hero, double clock, double now)
    {
        open(now);
        // Whoever fell counts, by whatever hand.
        const int before = g.kept.slain;
        int slain = before, theirs = g.kept.theirs;
        std::erase_if(g.orcs, [&](const Orc& o) {
            const cObject* const is = still(o.id, o.object, o.type);
            if (is && dead(static_cast<const cCreature*>(is)))
            {
                ++slain;
                if (const auto it = std::ranges::find_if(g_theirs, [is](const auto& s) { return s.load(std::memory_order_relaxed) == is; }); it != g_theirs.end())
                {
                    ++theirs;
                    *it = nullptr;
                }
                return true;
            }
            return !is;
        });
        countTheFallen();
        if (slain != before)
        {
            Kept k = g.kept;
            k.slain = std::min(slain, all());
            k.theirs = std::min(theirs, k.slain);
            keep(k);
        }
        const float theirsToo = static_cast<float>(g.kept.theirs), his = static_cast<float>(g.kept.slain) - theirsToo;
        g_share = std::clamp(kLeastOf + kEach * (kFirst + kForOne * his - theirsToo), kLeastOf, kMost);
        if (now - g.said > 30.0)
        {
            g.said = now;
            const auto soldiers = std::ranges::count_if(g.locals, [](const Local& l) { return (l.behavior & kSoldier) != 0; });
            LOG("Invasions: {} of {} slain, {} by the soldiers, who strike with {:.2f} of it; {} orcs and {} soldiers there", g.kept.slain, all(), g.kept.theirs, g_share.load(), g.orcs.size(), soldiers);
        }
        if (g.kept.slain >= needed() || clock >= g.kept.until)
        {
            end(hero, g.kept.slain >= needed(), now);
            return;
        }
        if (now - g.round > 2.0)
        {
            lookRound(now);
        }
        defend(hero, now);
        const int there = static_cast<int>(g.orcs.size()), number = g.kept.slain + there;
        const Place square = kTowns[g.kept.town].square;
        if (now - g.ways > 1.0)
        {
            g.ways = now;
            const Place goal[] = {!dead(hero) && gap(hero, square.column, square.row) < 60.0f ? tileOf(hero) : square};
            g_ways.look(square, goal, now);
            std::vector<Place> front;
            const bool with = !dead(hero) && !hero->floor;
            for (const Orc& o : g.orcs)
            {
                if (const cObject* const is = still(o.id, o.object, o.type); is && !is->floor && !dead(static_cast<const cCreature*>(is)) && (!with || apart(hero, is) < kStrikes))
                {
                    front.push_back(tileOf(is));
                }
            }
            if (front.empty() && with)
            {
                front.push_back(tileOf(hero));  // none of them is there yet: they will be
            }
            g_front.look(square, front, now);
        }
        if (there < atOnce() && number < all() && now >= g.next && gap(hero, square.column, square.row) < kTown)
        {
            comeOut(number, now);
            g.next = now + (there < atOnce() * 5 / 8 ? 0.28 : 1.1);
        }
        for (Orc& o : g.orcs)
        {
            if (cObject* const is = still(o.id, o.object, o.type))
            {
                command(o, static_cast<cCreature*>(is), hero, number >= all(), now);
            }
        }
    }

    // It is over: back where they came from, and the portals close behind them.
    void leave(const cCreature* hero, double now)
    {
        const bool late = now - g.over > 30.0;
        if (g.ways != -1.0)
        {
            std::vector<Place> doors;
            for (const Portal& p : g.portals)
            {
                if (p)
                {
                    doors.push_back({static_cast<int16_t>(p.x / kTile), static_cast<int16_t>(p.y / kTile)});
                }
            }
            g_ways.look(kTowns[g.kept.town].square, doors, now);
            g.ways = -1.0;                      // once
        }
        std::erase_if(g.orcs, [&](Orc& o) {
            cObject* const is = still(o.id, o.object, o.type);
            cCreature* const c = static_cast<cCreature*>(is);
            if (!c || dead(c))
            {
                return true;
            }
            const float column = static_cast<float>(c->x) / kTile, row = static_cast<float>(c->y) / kTile;
            const Portal* way = nullptr;
            const auto away = [&](const Portal& p) { return std::hypot(p.x / kTile - column, p.y / kTile - row); };
            for (const Portal& p : g.portals)
            {
                way = p && (!way || away(p) < away(*way)) ? &p : way;
            }
            if ((way && away(*way) < 1.3f) || (late && !inSight(column, row, hero, 200.0)))
            {
                take(o.id, o.object, o.type);
                return true;
            }
            if (now >= o.thinks)
            {
                o.thinks = now + 1.6;
                if (way)
                {
                    put<uint32_t>(c, kBehavior, 0);
                    const Place here = tileOf(c);
                    Place to;
                    g_ways.steps(here.column, here.row) > 12 && g_ways.on(here.column, here.row, 14, to) ? go(c, to) : sendTo(c, static_cast<int32_t>(way->x), static_cast<int32_t>(way->y));
                }
                else
                {
                    put<uint32_t>(c, kBehavior, 1);     // the last ones did not make it: they fight on
                    strike(c, hero);
                }
            }
            return false;
        });
        if (late || g.orcs.empty())
        {
            double when = now + 0.6;
            for (Portal& p : g.portals)
            {
                if (p && !p.ends)
                {
                    p.ends = when;
                    when += 0.45;
                }
            }
        }
        if (g.orcs.empty() && std::ranges::none_of(g.portals, [](const Portal& p) { return static_cast<bool>(p); }))
        {
            g.over = 0.0;
            quiet();
        }
    }
}

namespace
{
    // What the game makes the chance of a blow of: how well he strikes, against how well the other one parries (0043EEE0).
    uintptr_t g_chances = 0;        // the call to it, for a blow with what is in the hand
    const void* g_chance = nullptr;

    float __cdecl aim(const void* striker) { return 0.6f + 0.4f * Invasions::blow(striker); }

    // ebx: who strikes. On the stack: how well, and the rest of what the other one wants; ecx is its own.
    __declspec(naked) void chanceStub()
    {
        __asm
        {
            push ecx
            push ebx
            call aim
            add esp, 4
            pop ecx
            fmul dword ptr [esp + 4]
            fstp dword ptr [esp + 4]
            jmp dword ptr [g_chance]
        }
    }

    const Sig::Entry kSigs[] = {
        {"a blow's chance", "D8 4C 24 1C 50 68 00 00 00 3F 68 00 00 80 3F 51 51 8B 0D ?? ?? ?? ?? D9 1C 24 E8", 26, Sig::Take::Match, &g_chances},      // 0056C103
    };
}

bool Invasions::wayIn(const cCreature* hero, int& column, int& row)
{
    const Place from = tileOf(hero);
    uint16_t least = Ways::kNone;
    for (int tries = 0; g.now.stage == Stage::Fight && tries < 240; ++tries)
    {
        const int c = from.column + rand() % 121 - 60, r = from.row + rand() % 121 - 60;
        if (const uint16_t steps = g_front.steps(c, r); steps < least && steps > 12 && !inSight(static_cast<float>(c) + 0.5f, static_cast<float>(r) + 0.5f, hero, 250.0))
        {
            least = steps;
            column = c;
            row = r;
        }
    }
    return least < 120;
}

bool Invasions::saved(int column, int row)
{
    const uint32_t square = g_saved.load(std::memory_order_relaxed);
    return square && std::hypot(static_cast<float>(column) - static_cast<float>(square >> 16), static_cast<float>(row) - static_cast<float>(square & 0xFFFF)) < kTown;
}

const Invasions::Now& Invasions::now()
{
    return g.now;
}

float Invasions::blow(const void* striker, const void* struck)
{
    if (!striker || !g_struck.load(std::memory_order_relaxed))      // nobody: a trap, a poison
    {
        return 1.0f;
    }
    const auto soldier = std::ranges::find_if(g_strong, [striker, type = static_cast<const cObject*>(striker)->type](const Strong& s)
        { return s.who.load(std::memory_order_relaxed) == striker && s.type.load(std::memory_order_relaxed) == type; });
    const bool is = soldier != g_strong.end();
    if (struck)
    {
        strike(struck, is);
    }
    if (!is || struck == g_hero.load(std::memory_order_relaxed))
    {
        return 1.0f;
    }
    const float by = soldier->by.load(std::memory_order_relaxed);
    return struck ? by * g_share.load(std::memory_order_relaxed) : by;     // without: how well he aims
}

bool Invasions::wanted()
{
    return GameFiles::adds(Config::render.invasions);
}

void Invasions::install()
{
    if (!Creatures::install())
    {
        LOG("Invasions: what is needed was not found in this build, the orcs stay at home");
        return;
    }
    if (!LeftOut::install())
    {
        LOG("Invasions: the savegames would keep them, they stay at home");
        return;
    }
    LeftOut::ask(&ours);
    if (!Refuge::install())
    {
        LOG("Invasions: how a door opens was not found in this build, nobody runs home");
    }
    if (Sig::resolve(kSigs) == 0)
    {
        g_chance = reinterpret_cast<const void*>(g_chances + 5 + *reinterpret_cast<const int32_t*>(g_chances + 1));
        if (!Patch::redirectCall(g_chances, reinterpret_cast<const void*>(&chanceStub)))
        {
            LOG("Invasions: the chance of a blow could not be reached, the soldiers strike as they always do");
        }
    }
    g.installed = true;
}

void Invasions::frame()
{
    if (!g.installed)
    {
        return;
    }
    const double now = seconds(), passed = std::clamp(now - g.before, 0.0, 0.25);
    g.before = now;
    if (const uint32_t loads = Resolution::loads(); std::exchange(g.loads, loads) != loads)
    {
        g_saved = 0;
        forget();
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects ? objects->hero() : nullptr;
    g_hero = hero;
    float minutes = 0.0f;
    int day = 0;
    if (!hero || !WorldLight::clock(minutes, day))
    {
        g_saved = 0;
        forget();
        return;
    }
    if (!wanted() || !GameScript::there() || !GameScript::alone())
    {
        g_saved = 0;
        if (!g.still)
        {
            // Switched off in the middle of one: it is over, and nobody has won or lost.
            if (Kept k = g.kept; !wanted() && k.state != Nothing && GameScript::there())
            {
                k.state = Nothing;
                keep(k);
                LOG("Invasions: switched off");
            }
            quiet();
            drop();
        }
        g.still = true;
        g.off = g.off || !wanted();
        return;
    }
    g.still = false;
    shine(g.portals, now, 0x494E5600u, &ours);
    if (Addr::getPauseState.address && *Addr::getPauseState())
    {
        return;
    }
    g.played += passed;
    if (Config::debug.invasionWhole)
    {
        hero->health = hero->maxHealth;
    }
    Refuge::frame(now);
    if (now - g.looked < kLooks)
    {
        return;
    }
    g.looked = now;
    if (!g.news.empty() && Happenings::heard())
    {
        Happenings::announce(g.news.front().line, g.news.front().aside.c_str());
        g.news.pop_front();
    }

    // Whatever stands there and was not written here comes from another savegame.
    const double clock = day * 1440.0 + minutes;
    bool away = g.off;
    if (const Kept is = read(); !(is == g.kept))
    {
        forget();
        g.kept = is;
        away = away || (is.next > 0 && is.next + kSoonest < clock);
        LOG("Invasions: day {} of this savegame, state {}, town {}, {} slain, until {}, for level {}, the next one in {}", is.day, is.state, is.town, is.slain, is.until, is.level,
            is.next - static_cast<int>(clock));
    }
    // The hour of play goes on whether they are wanted or not, and without the mod too: one that fell due meanwhile is gone by, and the next one keeps the time.
    // So nobody calls them by switching them off and on.
    if (Kept k = g.kept; away && !Config::debug.invasion)
    {
        k.state = k.state == Won || k.state == Lost ? k.state : Nothing;
        while (k.next > 0 && k.next <= clock)
        {
            k.next += kEvery;
        }
        if (!(k == g.kept))
        {
            keep(k);
        }
        LOG("Invasions: here again, the next one in {} of the game's minutes", k.next - static_cast<int>(clock));
    }
    g.off = false;
    const Town& town = kTowns[g.kept.town];
    g_saved = g.kept.state == Won ? static_cast<uint32_t>(town.square.column) << 16 | static_cast<uint32_t>(town.square.row) : 0;
    const auto left = [&] { return static_cast<int>(std::ceil(std::max(0.0, g.kept.until - clock) * kMinute)); };
    const auto status = [&](Stage stage) {
        g.now = {stage, kTowns[g.kept.town].name, kTowns[g.kept.town].square.column, kTowns[g.kept.town].square.row, g.kept.slain, needed(), all(), left()};
    };
    switch (g.kept.state)
    {
    case Told:
        if (clock < g.kept.until)
        {
            status(Stage::Coming);
            show(kIn, {std::to_string(std::max(1, (left() + 59) / 60))});
            break;
        }
        keep({g.kept.day, Loose, g.kept.town, 0, static_cast<int>(clock) + kWaits, at<uint16_t>(hero, kLevel), g.kept.next});
        tell(kHere, Happenings::filled(kTask[language()], {std::to_string(needed()), std::to_string(all())}));
        [[fallthrough]];
    case Loose:
        status(Stage::Waits);
        show(kLoose, {});
        if (gap(hero, town.square.column, town.square.row) < kThere)
        {
            keep({g.kept.day, Fighting, g.kept.town, 0, static_cast<int>(clock) + (Config::debug.invasionTime > 0 ? Config::debug.invasionTime : kFights), g.kept.level, g.kept.next});
            g.next = now + 1.5;
            Refuge::begin(town.square.column, town.square.row);
            g.round = 0.0;
            g.ways = 0.0;
            LOG("Invasions: the fight begins at town {}, {} orcs out of {} portals, {} at once, {} gold", g.kept.town, all(), gates(), atOnce(), gold());
        }
        else if (clock >= g.kept.until)
        {
            end(hero, false, now);
        }
        break;
    case Fighting:
        status(Stage::Fight);
        show(kFallen, {std::to_string(g.kept.slain), std::to_string(needed())}, lastOne(hero));
        fight(hero, clock, now);
        break;
    default:
    {
        g.now = {};
        if (g.over)
        {
            leave(hero, now);
            break;
        }
        replace(hero);
        const bool test = Config::debug.invasion && !g.tested;
        const int minute = static_cast<int>(clock);
        if (!test && at<uint16_t>(hero, kLevel) < kLeast)
        {
            break;
        }
        // Not known yet, or from a clock that went back (another game with the same hero).
        if (!test && (g.kept.next <= 0 || g.kept.next > minute + kEvery + kGives))
        {
            Kept k = g.kept;
            k.next = minute + kSoonest + static_cast<int>(Happenings::chance(minute, 1) * (kLatest - kSoonest));
            keep(k);
            LOG("Invasions: the next one in {} of the game's minutes", k.next - minute);
        }
        if (g.played < (test ? std::max(4.0, static_cast<double>(Config::debug.invasion)) : 40.0) || (!test && minute < g.kept.next) || !onTheMap(hero) || dead(hero) || !Happenings::heard())
        {
            break;
        }
        const int which = choose(minute, hero);
        if (which < 0)
        {
            break;
        }
        g.tested = true;
        keep({day, Told, which, 0, minute + (test ? 6 : kWarning), 0, minute + kEvery - kGives + static_cast<int>(Happenings::chance(minute, 3) * 2 * kGives)});
        const std::string wait = std::to_string(static_cast<int>(std::lround(kWarning * kMinute / 60.0)));
        g.news.push_back({Happenings::wide(kTitle[language()]) + (language() == 10 ? L"\xFF1A" : language() == 3 ? L" : " : L": ") + townName(), Happenings::filled(kSoon[language()], {wait})});
        LOG("Invasions: they come to town {} on day {}, at {}", which, day, g.kept.until);
        break;
    }
    }
}
