// The rooms nobody could enter (doors.h). Where they are and how they were found: docs/RE_NOTES.md, "Rooms without a door".
#include "game/doors.h"
#include "engine/sacred_addr.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/script.h"
#include "game/treasures.h"
#include "log.h"
#include "sacred/object.h"
#include "settings/config/render.h"
#include "ui/note.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>

namespace
{
    using namespace Sacred;

    constexpr float kTile = 53.66563f;          // a tile's edge, in the world's units
    constexpr int kLanguages = 11;

    struct Spot
    {
        int16_t column, row;
        bool operator==(const Spot&) const = default;
    };
    struct End                                  // one side of a door
    {
        Spot arrives;                           // where who comes through stands
        uint16_t looks;                         // and looks to, in degrees
        uint8_t count;
        Spot steps[8];                          // who sets a foot on one of these goes through, from outside who halts there
    };
    struct Area
    {
        int16_t left, top, right, bottom;
    };
    struct Dweller
    {
        uint16_t type;
        Spot at;
    };
    struct Door
    {
        End mouth, room;
        Spot waits;                             // where his mount waits for who comes riding: beside the way from the steps
        Area tiles;                             // the room's
        Spot chest;
        uint8_t count;
        Dweller lives[13];
    };
#include "game/doors_places.inc"
    constexpr int kCount = static_cast<int>(std::size(kDoors));

    // Below the name of the place: it is one of those that came with the mod.
    constexpr const char* kNew[kLanguages] = {
        "A new place, which Ancaria did not have before.",
        "Un luogo nuovo, che ad Ancaria prima non c'era.",
        "Ein neuer Ort, den es in Ancaria bisher nicht gab.",
        "Un lieu nouveau, qui n'existait pas en Ancaria.",
        "Un lugar nuevo, que antes no existía en Ancaria.",
        "Nowe miejsce, którego dotąd nie było w Ancarii.",
        "Új hely, amely eddig nem volt Ancariában.",
        "Новое место, которого раньше не было в Анкарии.",
        "Nové místo, které v Ancarii dosud nebylo.",
        "Um lugar novo, que antes não existia em Ancaria.",
        "アンカリアに新しく加わった場所だ。",
    };
    constexpr const char* kNames[kCount][kLanguages] = {
        {"Forgotten Mine", "Miniera dimenticata", "Vergessene Mine", "Mine oubliée", "Mina olvidada", "Zapomniana kopalnia", "Elfeledett bánya",
            "Забытая шахта", "Zapomenutý důl", "Mina esquecida", "忘れられた鉱山"},
        {"Forgotten Armoury", "Armeria dimenticata", "Vergessene Rüstkammer", "Armurerie oubliée", "Armería olvidada", "Zapomniana zbrojownia",
            "Elfeledett fegyvertár", "Забытая оружейная", "Zapomenutá zbrojnice", "Arsenal esquecido", "忘れられた武器庫"},
        {"Forgotten Dwarven Hall", "Sala dimenticata dei nani", "Vergessene Zwergenhalle", "Salle oubliée des nains", "Sala olvidada de los enanos",
            "Zapomniana sala krasnoludów", "A törpök elfeledett csarnoka", "Забытый зал гномов", "Zapomenutá síň trpaslíků", "Salão esquecido dos anões",
            "忘れられたドワーフの広間"},
        {"Forgotten Shrine", "Santuario dimenticato", "Vergessener Schrein", "Sanctuaire oublié", "Santuario olvidado", "Zapomniane sanktuarium",
            "Elfeledett szentély", "Забытое святилище", "Zapomenutá svatyně", "Santuário esquecido", "忘れられた聖所"},
        {"Grotto of the Falls", "Grotta delle cascate", "Grotte der Wasserfälle", "Grotte des cascades", "Gruta de las cascadas", "Grota wodospadów",
            "A vízesések barlangja", "Грот водопадов", "Jeskyně vodopádů", "Gruta das cascatas", "滝の洞窟"},
        {"Grotto of Lights", "Grotta delle luci", "Grotte der Lichter", "Grotte des lumières", "Gruta de las luces", "Grota świateł", "A fények barlangja",
            "Грот огней", "Jeskyně světel", "Gruta das luzes", "光の洞窟"},
    };
    // Near a mouth, once: it is one of many, and nothing else says that this one leads somewhere.
    constexpr const char* kDraught[kLanguages] = {"A cold draught comes out of the dark.", "Dal buio esce un soffio d'aria fredda.",
        "Aus dem Dunkel weht ein kalter Luftzug.", "Un souffle d'air froid sort de l'obscurité.", "De la oscuridad sale un soplo de aire frío.",
        "Z ciemności wieje chłodem.", "Hideg fuvallat árad a sötétből.", "Из темноты тянет холодом.", "Ze tmy vane studený průvan.",
        "Da escuridão sai um sopro de ar frio.", "暗がりから冷たい風が吹いてくる。"};

    constexpr double kDarkens = 0.22, kDark = 0.12, kBrightens = 0.40;      // seconds
    constexpr float kFeels = 8.0f;              // tiles: so near the draught is felt
    constexpr double kReturn = 900.0;           // seconds after which an empty room fills again
    constexpr const char* kMarks = "sa_doors";
    constexpr int kArmoury = 1;
    constexpr size_t kLevel = 0x3FE;            // of the hero
    constexpr float kJump = 12.0f;              // more tiles than that from one frame to the next is no walk
    constexpr double kNewsAgain = 300.0;        // seconds after which the name of a room is news again
    constexpr double kHalts = 0.15;             // seconds: who halts on the steps of a mouth goes in, and not who crosses them on his way

    enum class Phase
    {
        Walks,
        Darkens,
        Dark,
        Brightens
    };

    struct
    {
        bool installed = false;
        Phase phase = Phase::Walks;
        double since = 0.0;
        int frames = 0;
        const Door* door = nullptr;
        bool inward = false;
        bool free = false;                      // the hero stood beside the steps since he came or got on or off his mount: he may go through
        bool rides = false;
        double moved = 0.0;                     // when he last did
        float column = 0.0f, row = 0.0f;        // where he was in the last frame
        bool felt[kCount] = {};
        double told[kCount] = {};               // when its name was among the news
        double peopled[kCount] = {-1.0e9, -1.0e9, -1.0e9, -1.0e9, -1.0e9, -1.0e9};
    } g;

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    float smooth(double t)
    {
        const float x = static_cast<float>(std::clamp(t, 0.0, 1.0));
        return x * x * (3.0f - 2.0f * x);
    }

    bool on(const End& end, Spot at) { return std::find(end.steps, end.steps + end.count, at) != end.steps + end.count; }

    uint16_t levelOf(const cCreature* hero) { return *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(hero) + kLevel); }

    // Who lives there, made as the game's scripts make theirs: their level, their arms and what they leave behind are the game's own. If nobody is left the
    // room fills again after a while, as the rest of the world does.
    void people(int i, cObjectManager* objects, cCreature* hero)
    {
        const Door& d = kDoors[i];
        const auto* const slots = reinterpret_cast<const uintptr_t*>(objects) + 1;      // the begin and the end of its vector of objects
        const uint32_t count = static_cast<uint32_t>((slots[1] - slots[0]) / 4);
        int living = 0;
        for (uint32_t id = 1; id < count; ++id)
        {
            cObject* const o = objects->object(id);
            const float column = o ? o->x / kTile : -1.0f, row = o ? o->y / kTile : -1.0f;
            if (!o || column < d.tiles.left || column > d.tiles.right + 1 || row < d.tiles.top || row > d.tiles.bottom + 1)
            {
                continue;
            }
            cCreature* const c = o->asCreature();
            living += c && c != hero && c->health > 0 && hero->isEnemy(c);
        }
        const int32_t level = std::max<int32_t>(levelOf(hero), 1);      // his own: without it they'd be of 30 and more, whoever comes in
        int made = 0;
        if (living <= d.count / 4 && seconds() - g.peopled[i] > kReturn)
        {
            for (int k = 0; k < d.count; ++k)
            {
                const Dweller& w = d.lives[k];
                made += GameScript::Line(GameScript::CreateNpc).text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, w.type).number(GameScript::Level, level).alone(GameScript::Enemy)
                    .alone(GameScript::Attack).tile(GameScript::Position, w.at.column, w.at.row).run();
            }
            g.peopled[i] = seconds();
        }
        LOG("Doors: {} live there, {} more came, of level {}", living, made, level);
    }

    // The chest at its far end, once in a hero's life. What falls out is told by functions of the game's own scripts, which all of its heroes have.
    void treasure(int i, const cCreature* hero)
    {
        if (GameScript::marked(kMarks, i))
        {
            return;
        }
        if (!GameScript::mark(kMarks, i))
        {
            LOG("Doors: no chest: the game keeps no mark of it");
            return;
        }
        char lid[16];
        std::snprintf(lid, sizeof(lid), "sa_chest_%d", i);
        const Spot at = kDoors[i].chest;
        Treasures::chest(lid, at.column, at.row, hero, i == kArmoury ? "fillchest_chestR1_19" : nullptr);
    }

    bool go(cCreature* hero)
    {
        const End& to = g.inward ? g.door->room : g.door->mouth;
        if (Creatures::rides(hero))
        {
            if (!Creatures::install())
            {
                LOG("Doors: the hero stays outside: he rides, and what gets him off was not found in this build");
                return false;
            }
            // Both a few steps aside first: on the steps it would stand in his way later, and he'd be inside again before he reached it.
            GameScript::Line(GameScript::Teleport).tile(GameScript::Position, g.door->waits.column, g.door->waits.row).run();
            Creatures::getOff(hero);
            LOG("Doors: the hero gets off, his mount waits at {:.0f} {:.0f}", hero->x / kTile, hero->y / kTile);
        }
        const bool went = GameScript::Line(GameScript::Teleport).tile(GameScript::Position, to.arrives.column, to.arrives.row).half(GameScript::Direction, to.looks).run();
        LOG("Doors: the hero goes {} the {} ({} {}){}", g.inward ? "into" : "out of", kNames[g.door - kDoors][0], to.arrives.column, to.arrives.row,
            went ? "" : ", which the game refused");
        return went;
    }

    void stop()
    {
        if (g.phase != Phase::Walks)
        {
            Note::veil(0.0f);
        }
        g.phase = Phase::Walks;
        g.free = false;
    }
}

bool Doors::wanted()
{
    return GameFiles::adds(Config::render.doors);
}

bool Doors::endsAt(int column, int row)
{
    return std::any_of(std::begin(kDoors), std::end(kDoors), [&](const Door& d) { return std::abs(d.chest.column - column) <= 1 && std::abs(d.chest.row - row) <= 1; });
}

void Doors::install()
{
    g.installed = GameScript::there();
}

void Doors::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!hero || !GameScript::alone())
    {
        stop();
        return;
    }
    const double now = seconds();
    switch (g.phase)
    {
    case Phase::Darkens:
        Note::veil(smooth((now - g.since) / kDarkens));
        if (now - g.since >= kDarkens)
        {
            if (!go(hero))
            {
                stop();
                return;
            }
            g.phase = Phase::Dark;
            g.since = seconds();
            g.frames = 0;
        }
        return;
    case Phase::Dark:
        // The first pictures of a place come with what is still being read.
        if (++g.frames < 3 || now - g.since < kDark)
        {
            return;
        }
        if (const Spot to = (g.inward ? g.door->room : g.door->mouth).arrives; std::hypot(hero->x / kTile - to.column, hero->y / kTile - to.row) > kJump)
        {
            LOG("Doors: the hero is still at {:.0f} {:.0f}", hero->x / kTile, hero->y / kTile);
            stop();
            return;
        }
        g.phase = Phase::Brightens;
        g.since = now;
        if (g.inward)
        {
            people(static_cast<int>(g.door - kDoors), objects, hero);
            treasure(static_cast<int>(g.door - kDoors), hero);
            // In and out again is no news.
            if (double& told = g.told[g.door - kDoors]; told <= 0.0 || now - told > kNewsAgain)
            {
                told = now;
                Happenings::announce(Happenings::wide(kNames[g.door - kDoors][language()]), kNew[language()]);
            }
            else
            {
                Note::show(kNames[g.door - kDoors][language()]);
            }
        }
        break;
    case Phase::Brightens:
        Note::veil(1.0f - smooth((now - g.since) / kBrightens));
        if (now - g.since >= kBrightens)
        {
            Note::veil(0.0f);
            g.phase = Phase::Walks;
        }
        break;
    case Phase::Walks:
        break;
    }
    const float column = hero->x / kTile, row = hero->y / kTile;
    const Spot at = {static_cast<int16_t>(std::floor(column)), static_cast<int16_t>(std::floor(row))};
    const bool riding = Creatures::rides(hero);
    if (std::hypot(column - g.column, row - g.row) > kJump || riding != g.rides)
    {
        g.free = false;             // a savegame was loaded, or he came another way; or his mount stood on the steps
    }
    if (column != g.column || row != g.row)
    {
        g.moved = now;
    }
    g.rides = riding;
    g.column = column;
    g.row = row;
    const Door* door = nullptr;
    bool inward = false;
    for (const Door& d : kDoors)
    {
        if (on(d.mouth, at) || on(d.room, at))
        {
            door = &d;
            inward = on(d.mouth, at);
        }
    }
    if (!door)
    {
        g.free = true;
    }
    if (g.phase != Phase::Walks || hero->health <= 0)
    {
        return;
    }
    if (door && g.free && (!inward || (wanted() && now - g.moved > kHalts)))
    {
        g.door = door;
        g.inward = inward;
        g.free = false;
        g.felt[door - kDoors] = true;
        g.phase = Phase::Darkens;
        g.since = now;
        return;
    }
    for (int i = 0; i < kCount && wanted(); ++i)
    {
        const Spot m = kDoors[i].mouth.steps[0];
        if (!g.felt[i] && std::hypot(column - m.column, row - m.row) < kFeels)
        {
            g.felt[i] = true;
            Note::show(kDraught[language()]);
        }
    }
}
