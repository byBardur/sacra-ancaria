// Drawings of places where something lies buried (treasures.h).
#include "pch.h"
#include "game/treasures.h"
#include "ddrawrhi/mappa.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/caravan.h"
#include "game/doors.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/script.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "render/sounds.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "settings/config/ui.h"
#include "sig.h"
#include "ui/sheets.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <random>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr float kTile = 53.66563f;          // a tile's edge, in the world's units
    constexpr int kLanguages = 11;
    constexpr int kMost = 3;                    // so many he has at a time
    constexpr float kFirst = 0.005f, kChance = 0.001f;  // of a drawing, for each he beats: until the first, and from then on. What helps him find things has no part in it
    constexpr float kAnother = 0.35f;           // of one more on a chest's lid
    constexpr int kBagsDrawn = 40, kBagsHidden = 20;        // of a hundred such chests: how many have saddlebags as well
    constexpr float kNear = 900.0f, kNotHere = 70.0f;                       // tiles: how far the place is from where he is
    constexpr size_t kAmong = 5;                // one of the nearest so many
    constexpr float kOnIt = 2.6f;               // tiles from the cross
    constexpr double kDigs = 0.9;               // seconds until the chest is there
    constexpr uint32_t kChest = 5201;
    constexpr size_t kLevel = 0x3FE;            // of the hero
    constexpr size_t kSpot = 0x18;              // of a thing: where it lies
    constexpr size_t kItsLevel = 0x12C;         // of a piece: who may use it
    constexpr int kPieces = 2;                  // rare ones in what he digs up, beside the best of all
    constexpr const char* kGiven = "sa_maps_a";
    constexpr const char* kDug = "sa_maps_b";
    constexpr uint32_t kPaper = 7107, kEarth = 2112;        // sound.pak: a page is turned; a dwarf digs himself in

    constexpr const char* kFound[kLanguages][2] = {
        {"A treasure map!", "It was among the spoils. You find it beside your map of the world."},
        {"Una mappa del tesoro!", "Era nel bottino: la trovi accanto alla mappa del mondo."},
        {"Eine Schatzkarte!", "Sie lag bei der Beute. Du findest sie neben deiner Weltkarte."},
        {"Une carte au trésor !", "Elle était dans le butin : elle est à côté de votre carte du monde."},
        {"¡Un mapa del tesoro!", "Estaba en el botín: lo encuentras junto al mapa del mundo."},
        {"Mapa skarbu!", "Była wśród łupów. Znajdziesz ją obok mapy świata."},
        {"Egy kincses térkép!", "A zsákmány között volt, a világtérkép mellett találod."},
        {"Карта сокровищ!", "Она была среди добычи. Ищите её рядом с картой мира."},
        {"Mapa pokladu!", "Byla mezi kořistí. Najdeš ji vedle mapy světa."},
        {"Um mapa do tesouro!", "Estava no meio do saque. Você o encontra ao lado do mapa do mundo."},
        {"宝の地図だ！", "戦利品の中にあった。世界地図のそばに置かれている。"},
    };
    constexpr const char* kPlace[kLanguages][3] = {
        {"This is the place on the drawing.", "There is a chest under the loose earth.", "There is a chest under the loose earth, and another drawing on its lid."},
        {"È il posto del disegno.", "Sotto la terra smossa c'è un forziere.", "Sotto la terra smossa c'è un forziere, e sul coperchio un altro disegno."},
        {"Das ist der Ort auf der Zeichnung.", "Unter der lockeren Erde liegt eine Truhe.", "Unter der lockeren Erde liegt eine Truhe, und auf dem Deckel noch eine Zeichnung."},
        {"C'est l'endroit du dessin.", "Un coffre est enfoui sous la terre meuble.", "Un coffre est enfoui sous la terre meuble, avec un autre dessin sur le couvercle."},
        {"Este es el lugar del dibujo.", "Bajo la tierra suelta hay un cofre.", "Bajo la tierra suelta hay un cofre, y en la tapa otro dibujo."},
        {"To miejsce z rysunku.", "Pod spulchnioną ziemią jest skrzynia.", "Pod spulchnioną ziemią jest skrzynia, a na wieku kolejny rysunek."},
        {"Ez a hely van a rajzon.", "A laza föld alatt egy láda rejtőzik.", "A laza föld alatt egy láda rejtőzik, a fedelén még egy rajz."},
        {"Это место с рисунка.", "Под рыхлой землёй лежит сундук.", "Под рыхлой землёй лежит сундук, а на крышке ещё один рисунок."},
        {"To je místo z kresby.", "Pod kyprou zemí je truhla.", "Pod kyprou zemí je truhla a na víku další kresba."},
        {"É este o lugar do desenho.", "Debaixo da terra solta há um baú.", "Debaixo da terra solta há um baú, e na tampa outro desenho."},
        {"絵に描かれた場所だ。", "柔らかい土の下に宝箱が埋まっている。", "柔らかい土の下に宝箱が埋まっている。ふたにはもう一枚の絵がある。"},
    };

    struct
    {
        bool installed = false;
        const void* hero = nullptr;             // whose marks these are
        uint32_t loads = 0;                  // he may stand at the same address in the next world
        int at = 0;                             // the mark that is asked for next
        bool all = false;                       // each of them was asked for since he came
        uint32_t given = 0, dug = 0, held = 0;
        uint32_t beaten = 0;                    // how many he had when they were last counted
        double counted = 0.0;
        int digs = -1;                          // the place where he digs
        double since = 0.0;
    } g;

    // The game's FILLCHEST: a chest was opened, and this lays out what is in it. Then, out of one of these, a piece more.
    Thiscall<void(void* scripts, const void* line, cObject* chest)> g_fill{};
    Cdecl<uint32_t(uint32_t type, const void* spot, int32_t quality)> g_make{};         // a piece with what is on it; its id
    Cdecl<void(uint32_t seed)> g_seed{};
    uintptr_t g_event = 0;                                                              // what a chest is told of that falls out of it
    void(__fastcall* g_origFill)(void*, void*, const void*, cObject*) = nullptr;

    // The game gives a piece the level of the land it lies in where the hero has a higher one (0x5D57C0): what he dug up in a land of beginners was of no use to
    // him. While this isn't 0 it has this one.
    uint32_t g_level = 0;
    uintptr_t g_leveled = 0;
    constexpr uintptr_t kLeveled = 0x21A;       // from the start of the function

    __declspec(naked) void levelStub()
    {
        __asm
        {
            cmp g_level, 0
            je its
            mov esi, g_level
            mov dword ptr [esp + 20h], esi
        its:
            mov eax, dword ptr [esp + 10h]
            mov edi, dword ptr [esp + 0D4h]
            jmp dword ptr [g_leveled]
        }
    }

    const Sig::Entry kSigs[] = {
        {"cScripts fills a chest", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC FC 02 00 00 A0", 0, Sig::Take::Match, &g_fill},     // 004A02A0
        {"a piece is made", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC AC 00 00 00 8B 0D ?? ?? ?? ?? 53 55 56 33 DB 57 8B BC 24 CC 00 00 00",
            0, Sig::Take::Match, &g_make},                                                                                                                 // 005D57C0
        {"a chest is told", "C7 44 24 38 ?? ?? ?? ?? 89 4C 24 48 89 74 24 4C 89 5C 24 50", 4, Sig::Take::Abs32, &g_event},                                 // 008908AC
        {"srand", "E8 ?? ?? ?? ?? 8B 4C 24 04 89 48 14 C3", 0, Sig::Take::Match, &g_seed},                                                                 // 00849B33
    };

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    float chance()
    {
        static std::mt19937 s_random{std::random_device{}()};
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(s_random);
    }

    // Everything the hero has beaten in his life, by the game's own count.
    uint32_t beaten()
    {
        uint32_t all = 0;
        __try
        {
            const auto* const block = reinterpret_cast<const uint8_t*>(Addr::killStatistics);
            for (uint32_t type = 0; block && type < 0x300; ++type)
            {
                const uint32_t killed = *reinterpret_cast<const uint32_t*>(block + 16 * type + 4);
                all += killed < 10000000 ? killed : 0;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            return 0;
        }
        return all;
    }

    void hold()
    {
        const uint32_t held = (Config::debug.sheets > 0 ? g.given | static_cast<uint32_t>(Config::debug.sheets) : g.given) & ~g.dug;
        if (held != g.held)
        {
            g.held = held;
            Sheets::hold(held);
        }
    }

    // One of the places near him he knows nothing of yet; -1: there is none.
    int another(float column, float row)
    {
        const std::vector<Sheets::Place>& places = Sheets::places();
        std::vector<std::pair<float, int>> close;
        for (int i = 0; i < static_cast<int>(places.size()); ++i)
        {
            const float away = std::hypot(places[i].column + 0.5f - column, places[i].row + 0.5f - row);
            if (!((g.given | g.dug) >> i & 1u) && away > kNotHere && away < kNear)
            {
                close.push_back({away, i});
            }
        }
        if (close.empty() || std::popcount(g.held) >= kMost)
        {
            return -1;
        }
        std::sort(close.begin(), close.end());
        const size_t among = std::min(close.size(), kAmong);
        return close[std::min(static_cast<size_t>(chance() * static_cast<float>(among)), among - 1)].second;
    }

    bool give(int i)
    {
        if (i < 0 || !GameScript::mark(kGiven, i))
        {
            return false;
        }
        g.given |= 1u << i;
        hold();
        LOG("Treasures: drawing {}, of {} {}; {} given, {} dug up", i, Sheets::places()[i].column, Sheets::places()[i].row, std::popcount(g.given), std::popcount(g.dug));
        return true;
    }

    // One of these, by where it stands; -1: another.
    int ofOurs(const cObject* chest)
    {
        const std::vector<Sheets::Place>& places = Sheets::places();
        const int column = static_cast<int>(std::floor(chest->x / kTile)), row = static_cast<int>(std::floor(chest->y / kTile));
        for (int i = 0; i < static_cast<int>(places.size()); ++i)
        {
            if (std::abs(places[i].column - column) <= 1 && std::abs(places[i].row - row) <= 1 && GameScript::marked(kDug, i))
            {
                return i;
            }
        }
        return -1;
    }

    // As FILLCHEST does: 3, something falls out of the one with this id; and what.
    void fall(cObject* chest, uint32_t item)
    {
        if (item)
        {
            uint32_t event[18] = {static_cast<uint32_t>(g_event), 3, 0, chest->id, 3, item};
            const auto* const functions = *reinterpret_cast<const uintptr_t* const*>(chest);
            reinterpret_cast<uint32_t(__thiscall*)(void*, void*)>(functions[6])(chest, event);
        }
    }

    void lay(cObject* chest, uint32_t type, uint32_t quality, uint32_t level)
    {
        g_level = level;
        const uint32_t item = type ? g_make(type, reinterpret_cast<const uint8_t*>(chest) + kSpot, static_cast<int32_t>(quality)) : 0;
        g_level = 0;
        fall(chest, item);
        const cObject* const made = item ? cObjectManager::instance()->object(item) : nullptr;
        LOG("Treasures: out of it falls {} of quality {}, made for level {}: {}, for level {}", type, quality, level, item, made ? reinterpret_cast<const uint8_t*>(made)[kItsLevel] : 0);
    }

    // A pair of saddlebags for his mount (saddlebags.h). Better ones than the merchants have where a drawing led him, and of the best only the wagon has some, too.
    void layBags(cObject* chest, bool drawn, int level)
    {
        const int chance = rand() % 100;
        if (!Steeds::wanted() || chance >= (drawn ? kBagsDrawn : kBagsHidden))
        {
            return;
        }
        const int grade = std::min(Things::gradeFor(level, false, rand() % 100) + (drawn ? 1 : 0), Things::kGrades), kind = Things::Sacks + grade - 1;
        const uint32_t item = g_make(Things::typeOf(kind), reinterpret_cast<const uint8_t*>(chest) + kSpot, 0);
        Things::make(item ? cObjectManager::instance()->object(item) : nullptr, kind);
        fall(chest, item);
        LOG("Treasures: out of it fall saddlebags of grade {}: {}", grade, item);
    }

    // On top of what the game's own chests have: where a drawing led him one of the best things there are for him and two rare ones, at the far end of a hidden
    // room (doors.h) a rare one, all of his own level; and now and then saddlebags. As in the game's chests they are the same if the savegame is loaded again.
    void __fastcall hookFill(void* scripts, void* edx, const void* line, cObject* chest)
    {
        g_origFill(scripts, edx, line, chest);
        cObjectManager* const objects = cObjectManager::instance();
        const cCreature* const hero = objects ? objects->hero() : nullptr;
        const bool ours = chest && hero && GameScript::alone();
        const int place = ours ? ofOurs(chest) : -1;
        const bool room = ours && place < 0 && Doors::endsAt(static_cast<int>(std::floor(chest->x / kTile)), static_cast<int>(std::floor(chest->y / kTile)));
        if (place < 0 && !room)
        {
            return;
        }
        const double since = seconds();
        const uint32_t his = std::max<uint32_t>(*reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kLevel), 1);
        const uint32_t seed = chest->id * 2654435761u ^ hero->id ^ static_cast<uint32_t>(place) << 8;
        g_seed(seed);
        srand(seed);
        LOG("Treasures: the chest {} is open", room ? std::string("of a hidden room") : Fmt::format("of place {}", place));
        uint32_t quality = 0, level = his;
        int rares = room ? 1 : kPieces;
        if (place >= 0)
        {
            const uint32_t best = Caravan::finest(hero, quality, level);
            rares += best ? 0 : 1;
            lay(chest, best, quality, level);
        }
        for (int i = 0; i < rares; ++i)
        {
            const uint32_t type = Caravan::rare(hero, quality);
            lay(chest, type, quality, his);
        }
        layBags(chest, place >= 0, static_cast<int>(his));
        g_seed(GetTickCount());
        LOG("Treasures: that took {:.1f} ms", (seconds() - since) * 1000.0);
    }

    // Where the cross is; if he stands on it, the tile beside it that is farthest from him. All around it is free (scegli.py).
    void unearth(int i, const cCreature* hero, float column, float row)
    {
        const Sheets::Place at = Sheets::places()[i];
        int c = at.column, r = at.row;
        float most = std::hypot(c + 0.5f - column, r + 0.5f - row);
        for (int k = 0; most < 1.3f && k < 9; ++k)
        {
            const int x = at.column + k % 3 - 1, y = at.row + k / 3 - 1;
            if (const float away = std::hypot(x + 0.5f - column, y + 0.5f - row); away > most + 0.01f)
            {
                c = x;
                r = y;
                most = away;
            }
        }
        char name[20];
        std::snprintf(name, sizeof(name), "sa_trove_%d", i);
        Treasures::chest(name, c, r, hero);
    }
}

bool Treasures::chest(const char* name, int column, int row, const cCreature* hero, const char* falls)
{
    const uint16_t level = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kLevel);
    if (!falls)
    {
        falls = level < 10 ? "fillchest_chestR1_54" : level < 20 ? "fillchest_chestR1_51" : level < 40 ? "fillchest_chestR10_43" : "fillchest_chestR1_96";
    }
    const bool there = GameScript::Line(GameScript::CreateTrigger).text(GameScript::Name, name).byte(GameScript::TriggerType, 0).alone(GameScript::TriggerCloses).run() &&
        GameScript::Line(GameScript::TriggerPatch).text(GameScript::Name, name).tile(GameScript::PatchTile, column, row).run() &&
        GameScript::Line(GameScript::CreateObject).number(GameScript::Type, kChest).tile(GameScript::Position, column, row).text(GameScript::UseTrigger, name)
            .text(GameScript::OnTake, falls).run();
    LOG("Treasures: a chest at {} {}, {}{}", column, row, falls, there ? "" : ", could not be made");
    return there;
}

bool Treasures::wanted()
{
    return GameFiles::adds(Config::render.treasures) && Config::ui.worldMap && DDrawRhi::Mappa::available() && !Sheets::places().empty();
}

uint32_t Treasures::given()
{
    return g.hero && g.all ? g.given : 0;
}

uint32_t Treasures::dug()
{
    return g.hero && g.all ? g.dug : 0;
}

void Treasures::install()
{
    g.installed = GameScript::there();
    if (!g.installed || Sig::resolve(kSigs) != 0)
    {
        LOG("Treasures: {}", g.installed ? "the game's chests were not found in this build, nothing is added to them" : "off, without the game's scripts");
        return;
    }
    if (const uintptr_t at = g_make.address + kLeveled; Patch::verify(at, {0x8B, 0x44, 0x24, 0x10, 0x8B, 0xBC, 0x24, 0xD4, 0x00, 0x00, 0x00}))
    {
        uint8_t jump[11] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
        const int32_t distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&levelStub) - (at + 5));
        std::memcpy(jump + 1, &distance, sizeof(distance));
        g_leveled = at + sizeof(jump);
        Patch::write(at, jump, sizeof(jump));
    }
    Patch::begin();
    const bool ok = Patch::hook(g_origFill, g_fill.address, &hookFill, "cScripts fills a chest");
    if (!Patch::commit() || !ok)
    {
        LOG("Treasures: nothing is added to the chests");
    }
}

void Treasures::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!hero || !GameScript::alone() || !wanted())
    {
        g.hero = nullptr;
        g.digs = -1;
        if (g.held)
        {
            g.held = 0;
            Sheets::hold(0);
        }
        return;
    }
    if (const uint32_t loads = Resolution::loads(); g.hero != hero || g.loads != loads)
    {
        g.hero = hero;
        g.loads = loads;
        g.at = 0;
        g.all = false;
        g.given = g.dug = g.beaten = 0;
        g.digs = -1;
    }
    const double now = seconds();
    const float column = hero->x / kTile, row = hero->y / kTile;
    const int count = static_cast<int>(Sheets::places().size());
    // One of the marks a frame: a savegame that is loaded has its own.
    uint32_t& marks = g.at < count ? g.given : g.dug;
    const uint32_t bit = 1u << g.at % count;
    marks = GameScript::marked(g.at < count ? kGiven : kDug, g.at % count) ? marks | bit : marks & ~bit;
    if (++g.at >= 2 * count)
    {
        g.at = 0;
        if (!std::exchange(g.all, true))
        {
            LOG("Treasures: this savegame knows of {} drawings, {} of them dug up", std::popcount(g.given), std::popcount(g.dug));
        }
    }
    if (!g.all)
    {
        return;
    }
    hold();
    if (g.digs >= 0)
    {
        if (now - g.since >= kDigs)
        {
            unearth(g.digs, hero, column, row);
            const bool more = chance() < kAnother && give(another(column, row));
            Happenings::announce(Happenings::wide(kPlace[language()][0]), kPlace[language()][more ? 2 : 1]);
            g.digs = -1;
        }
        return;
    }
    if (hero->health <= 0)
    {
        return;
    }
    for (int i = 0; i < count; ++i)
    {
        const Sheets::Place at = Sheets::places()[i];
        if (g.held >> i & 1u && std::hypot(at.column + 0.5f - column, at.row + 0.5f - row) < kOnIt && !GameScript::marked(kDug, i))
        {
            if (!GameScript::mark(kDug, i))
            {
                LOG("Treasures: nothing is dug up: the game keeps no mark of it");
                g.installed = false;
                return;
            }
            g.dug |= 1u << i;
            hold();
            Sounds::play(kEarth, 0.92f, 0.8f);
            g.digs = i;
            g.since = now;
            return;
        }
    }
    if (now - g.counted > 0.25)
    {
        g.counted = now;
        const uint32_t all = beaten();
        const uint32_t more = g.beaten && all > g.beaten ? all - g.beaten : 0;
        g.beaten = all;
        for (uint32_t k = 0; k < more && more < 40; ++k)
        {
            if (chance() < (Config::debug.sheets < 0 ? 1.0f : g.given ? kChance : kFirst) && give(another(column, row)))
            {
                Sounds::play(kPaper, 1.0f, 0.7f);
                // Among the news, one after the other: a note would be gone with the next one, and a fight has many.
                Happenings::announce(Happenings::wide(kFound[language()][0]), kFound[language()][1]);
                break;
            }
        }
    }
}
