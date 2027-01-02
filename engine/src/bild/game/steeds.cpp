// The hero's mounts (steeds.h).
#include "pch.h"
#include "game/steeds.h"
#include "fmt.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/saddlebags.h"
#include "game/script.h"
#include "game/stables.h"
#include "game/texts.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "render/frame_hooks.h"
#include "sacred/engine.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"
#include "ui/note.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

namespace
{
    using namespace Sacred;
    using Creatures::at;
    using Creatures::put;

    // Beyond what game/creatures.h knows: whose mount it is, or of a hero which one he has; the pace among a creature's values, 100 is a person's.
    constexpr size_t kOther = 0x570, kRider = 0x1EC, kTarget = 0x104, kPaceOf = 0x40, kSells = 0x245, kClass = 0x400;
    constexpr uint32_t kThrowsAway = 0x90000000u;       // of kFlags: gone as soon as nobody is near (004954C0)
    constexpr uint16_t kUnhurt = 0x0008, kOfTheLand = 0x8000;       // of kFlagsToo: nothing is taken from it; it comes again with its part of the world
    constexpr uint32_t kHealth = 2;

    constexpr int kInTwo = 2, kNumbers = Steeds::kLetters / kInTwo;         // letters in one variable
    constexpr double kFirstSteps = 1800.0, kMoreSteps = 90.0;               // tiles from one level to the next: that many, and as many more for each level it has
    constexpr double kStretch = 4.0;                                        // tiles, the least the way is counted by
    constexpr double kFasterAtTop = 0.30;
    // Seconds, and the part of its health it has then. What kills the hero on its back brings it down instead: once in a fight, and not every 45 seconds of it.
    constexpr double kRests = 180.0, kRested = 0.30;
    constexpr double kComesBack = 0.7;                                      // seconds after he got up again
    constexpr double kWrites = 5.0;                                         // seconds between two times the way is written down

    Thiscall<uint8_t(const void* types, uint32_t type)> g_carries{};                                        // such a creature is a mount
    Thiscall<uint8_t(const void* types, uint32_t skill, uint32_t type, uint32_t whose)> g_mayRide{};
    Thiscall<uint32_t(cCreature* who, uint32_t id, uint32_t tells)> g_own{};                                // gives a hero a mount, or a mount its master
    Thiscall<void(cCreature* who, int32_t value, uint32_t which)> g_set{};
    Thiscall<void(cCreature* who, int32_t by, uint32_t which)> g_change{};
    Thiscall<void(cObjectManager* objects, uint32_t id, uint32_t tells, uint32_t frees, uint32_t whole)> g_gone{};   // an object is no more
    Global<uint8_t*> g_types{};
    uintptr_t g_under = 0;                                                  // where the blow that would kill a rider looks for what he sits on

    const Sig::Entry kSigs[] = {
        {"a type carries a rider", "8B 54 24 04 85 D2 7E 3A 81 FA 60 7E 00 00 7D 32 C1 E2 07 33 C0 53 66 8B 44 0A 1A 8B 89 ?? ?? ?? ?? 8D 14 C5 00 00 00 00 2B D0 8D 14 52 8D 04 50 33 D2 8A 5C 41 04 80 FB 04",
            0, Sig::Take::Match, &g_carries},                                                                                                   // 004266F0
        {"a skill is enough to ride", "8B 44 24 0C 83 EC 40 83 F8 08", 0, Sig::Take::Match, &g_mayRide},                                        // 004267D0
        {"cCreature's mount", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 70 53 55 8B AC 24 88 00 00 00", 0, Sig::Take::Match, &g_own},   // 0055C640
        {"cCreature's health set", "8B 44 24 08 83 F8 02 77 0B 8B 54 24 04", 0, Sig::Take::Match, &g_set},                                      // 00549480
        {"cCreature's health changed", "8B 44 24 08 83 F8 02 77 47 8B 54 24 04", 0, Sig::Take::Match, &g_change},                               // 005494A0
        {"an object is thrown away", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 A0 ?? ?? ?? ?? 64 89 25 00 00 00 00 81 EC 88 00 00 00 53 33 DB 55", 0, Sig::Take::Match, &g_gone},      // 005FBDB0
        {"the blow that kills a rider", "89 B5 30 01 00 00 F6 40 14 02 0F 84 ?? ?? ?? ?? 8B 80 EC 01 00 00 3B C6", 16, Sig::Take::Match, &g_under},           // 0056F8F0
        {"the types, for mounts", "8B 0D ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? 84 C0 75 09 81 7D 10 57 07 00 00 75 30 8B CD", 2, Sig::Take::Abs32, &g_types},       // 004957E9
    };

    struct Kept                         // of one of the sixteen
    {
        bool read = false;
        double road = 0.0;              // tiles since its last level
        int32_t written = 0;            // of that, as the savegame has it
        int bags = 0;
        uint32_t stable = 0;
        std::wstring name;
    };

    struct
    {
        bool installed = false;
        cCreature* hero = nullptr;
        std::array<Kept, Steeds::kPlaces> kept;
        std::array<uint32_t, Steeds::kPlaces> ids{};        // whose they are
        std::array<double, Steeds::kPlaces> up{};           // brought down: when it is up again; 0: it stands
        std::array<int, Steeds::kPlaces> alone{};           // so often in a row nobody was found who carries the saddlebags of that place
        double looks = 0.0, writes = 0.0;
        std::array<int32_t, 2> last{}, counted{};           // where he rode last, and up to where the way is counted
        uint32_t rode = 0;
        int fell = -1;                                      // it was brought down since the last frame
        int lost = -1;                                      // he died, and this one is to come to where he gets up again
        double back = 0.0;                                  // when it does
        std::array<std::wstring, Steeds::kPlaces> said;     // what the game writes over its head
    } g;

    double seconds()
    {
        static const double s_each = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart) * s_each;
    }

    enum Text { Level, Faster, Down, DownWhy, StillRests, kTexts };
    constexpr const char* kSays[11][kTexts] = {
        {"Level", "+%1% speed", "%1 is down", "It gets up again in %1 seconds: nobody can finish it off.", "It can be ridden again in %1 seconds."},
        {"Livello", "+%1% velocità", "%1 è a terra", "Si rialza fra %1 secondi: nessuno può finirla.", "Si può montare di nuovo fra %1 secondi."},
        {"Stufe", "+%1% Tempo", "%1 ist zu Boden gegangen", "Steht in %1 Sekunden wieder auf: Niemand kann es töten.", "In %1 Sekunden wieder zu reiten."},
        {"Niveau", "+%1% de vitesse", "%1 est à terre", "Elle se relève dans %1 secondes : personne ne peut l'achever.", "On peut la monter dans %1 secondes."},
        {"Nivel", "+%1% de velocidad", "%1 ha caído", "Se levanta en %1 segundos: nadie puede rematarla.", "Se podrá montar en %1 segundos."},
        {"Poziom", "+%1% szybkości", "%1 leży na ziemi", "Wstanie za %1 s: nikt nie może go dobić.", "Będzie można go dosiąść za %1 s."},
        {"Szint", "+%1% sebesség", "%1 a földön van", "%1 másodperc múlva feláll: senki sem végezhet vele.", "%1 másodperc múlva újra megülhető."},
        {"Уровень", "+%1% к скорости", "%1: повержен", "Поднимется через %1 с: добить его никто не сможет.", "Снова можно сесть в седло через %1 с."},
        {"Úroveň", "+%1% rychlosti", "%1 leží na zemi", "Vstane za %1 s: nikdo ho nemůže dorazit.", "Znovu nasednout lze za %1 s."},
        {"Nível", "+%1% de velocidade", "%1 caiu", "Levanta-se daqui a %1 segundos: ninguém a pode abater.", "Pode voltar a montar daqui a %1 segundos."},
        {"レベル", "速度 +%1%", "%1が倒れた", "%1秒後に起き上がる。とどめを刺されることはない。", "あと%1秒で再び乗れる。"},
    };

    // Once sixteen are his: what is said then, that one was let go, that none could be.
    constexpr const char* kMany[11][3] = {
        {"Sixteen mounts", "That is as many as you can keep: %1 was set free.",
            "That is as many as you can keep, and each has a name, saddlebags or a stable. Sell one, or this one will not gain levels."},
        {"Sedici cavalcature", "Di più non puoi tenerne: %1 torna in libertà.",
            "Di più non puoi tenerne, e ognuna ha un nome, le borse o una stalla. Vendine una, altrimenti questa non impara niente."},
        {"Sechzehn Reittiere", "Mehr kannst du nicht halten: %1 wurde freigelassen.",
            "Mehr kannst du nicht halten, und jedes hat einen Namen, Satteltaschen oder einen Stall. Verkaufe eins, sonst lernt dieses nichts dazu."},
        {"Seize montures", "Tu ne peux pas en garder plus : %1 retrouve la liberté.",
            "Tu ne peux pas en garder plus, et chacune a un nom, des sacoches ou une écurie. Vends-en une, sinon celle-ci n'apprendra rien."},
        {"Dieciséis monturas", "No puedes tener más: %1 ha quedado en libertad.",
            "No puedes tener más, y todas tienen nombre, alforjas o establo. Vende una; si no, esta no aprenderá nada."},
        {"Szesnaście wierzchowców", "Więcej nie możesz trzymać: %1 wraca na wolność.",
            "Więcej nie możesz trzymać, a każdy ma imię, sakwy albo stajnię. Sprzedaj jednego, inaczej ten niczego się nie nauczy."},
        {"Tizenhat hátas", "Többet nem tarthatsz: %1 szabadon lett engedve.",
            "Többet nem tarthatsz, és mindegyiknek neve, nyeregtáskája vagy istállója van. Adj el egyet, különben ez semmit sem tanul."},
        {"Шестнадцать скакунов", "Больше держать нельзя: %1 снова на воле.",
            "Больше держать нельзя, и у каждого есть имя, сумки или конюшня. Продай одного, иначе этот ничему не научится."},
        {"Šestnáct jízdních zvířat", "Víc jich mít nemůžeš: %1 je zase na svobodě.",
            "Víc jich mít nemůžeš a každé má jméno, brašny nebo stáj. Jedno prodej, jinak se tohle nic nenaučí."},
        {"Dezasseis montadas", "Não podes ter mais: %1 ficou em liberdade.",
            "Não podes ter mais, e todas têm nome, alforges ou estábulo. Vende uma, senão esta não aprende nada."},
        {"乗騎は16頭まで", "これ以上は持てない。%1を野に放った。", "これ以上は持てず、どの乗騎にも名前か鞍袋か厩舎がある。1頭売らないと、この乗騎は成長しない。"},
    };

    void sayMany(int which, const std::string& name)
    {
        const char* const* const says = kMany[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10)];
        Note::show(says[0], Happenings::filled(says[which], {name}).c_str(), 6.0f);
    }

    const char* say(Text which) { return kSays[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10)][which]; }

    std::string variable(int place, const char* what, int number = -1)
    {
        return "steed_" + std::to_string(place) + "_" + what + (number >= 0 ? std::to_string(number) : std::string());
    }

    int32_t valueOf(int place, const char* what, int number = -1)
    {
        int32_t v = 0;
        return GameScript::value(variable(place, what, number).c_str(), v) ? v : 0;
    }

    void keep(int place, const char* what, int32_t value, int number = -1)
    {
        const std::string name = variable(place, what, number);
        int32_t now = 0;
        const bool there = GameScript::value(name.c_str(), now);
        if (there ? now != value : value != 0)
        {
            if (!GameScript::keep(name.c_str(), value))
            {
                LOG("Steeds: the savegame doesn't keep {}", name);
            }
        }
    }

    Kept& kept(int place)
    {
        Kept& k = g.kept[static_cast<size_t>(place)];
        if (!k.read)
        {
            k = {};
            k.read = true;
            k.written = std::max(valueOf(place, "road"), 0);
            k.road = k.written;
            k.bags = std::clamp(valueOf(place, "bags"), 0, 5);
            k.stable = static_cast<uint32_t>(std::max(valueOf(place, "stable"), 0));
            for (int i = 0; i < kNumbers; ++i)
            {
                const auto two = static_cast<uint32_t>(valueOf(place, "n", i));
                for (const uint32_t letter : {two & 0xFFFFu, two >> 16})
                {
                    if (letter)
                    {
                        k.name.push_back(static_cast<wchar_t>(letter));
                    }
                }
            }
        }
        return k;
    }

    void writeRoad(int place)
    {
        Kept& k = kept(place);
        k.written = static_cast<int32_t>(k.road);
        keep(place, "road", k.written);
    }

    void writeName(int place)
    {
        const std::wstring& name = kept(place).name;
        for (int i = 0; i < kNumbers; ++i)
        {
            uint32_t two = 0;
            for (int j = 0; j < kInTwo; ++j)
            {
                const auto l = static_cast<size_t>(i * kInTwo + j);
                two |= l < name.size() ? static_cast<uint32_t>(static_cast<uint16_t>(name[l])) << (16 * j) : 0u;
            }
            keep(place, "n", static_cast<int32_t>(two), i);
        }
    }

    cCreature* creature(uint32_t id)
    {
        cObjectManager* const objects = id ? cObjectManager::instance() : nullptr;
        cObject* const o = objects ? objects->object(id) : nullptr;
        return o && o->id == id && !(at<uint32_t>(o, Creatures::kFlags) & Creatures::kGone) ? o->asCreature() : nullptr;
    }

    bool carries(const cObject* o) { return o && *g_types && g_carries(*g_types, o->type) != 0; }

    int numbered(const void* creature)
    {
        const uint32_t name = at<uint32_t>(creature, Creatures::kNameText);
        return name >= Steeds::kNames && name < Steeds::kNames + Steeds::kPlaces ? static_cast<int>(name - Steeds::kNames) : -1;
    }

    // One of his, whatever becomes of it: told by its own word, as the game may ask before the first frame of a savegame.
    bool ours(const cCreature* c) { return c && Steeds::wanted() && GameScript::alone() && numbered(c) >= 0 && carries(c); }

    int fasterAt(int level) { return static_cast<int>(std::lround(100.0 * kFasterAtTop * static_cast<double>(std::clamp(level, 1, Steeds::kTop) - 1) / (Steeds::kTop - 1))); }
    double wayFrom(int level) { return kFirstSteps + kMoreSteps * level; }
    int levelOf(const cCreature* c) { return at<uint16_t>(c, Creatures::kLevel); }

    // By the class the game gives a mount, 1 to 9 for the horses of its stables, 10 and on for the beasts; the horse of the dead and those nobody sells are rare too.
    int rankOf(const cCreature* c)
    {
        const int kind = at<uint8_t>(c, kClass);
        return kind >= 10 || c->type == 557 || c->type < 550 || c->type > 558 ? Steeds::kRanks - 1 : kind >= 7 ? 2 : kind >= 4 ? 1 : 0;
    }

    std::wstring calledIt(int place, uint32_t type)
    {
        const std::wstring& name = kept(place).name;
        return name.empty() ? Creatures::nameOf(type) : name;
    }

    void reckon(cCreature* c) { Things::anew(reinterpret_cast<uint8_t*>(c) + Creatures::kStats); }

    // Who has which place, by what the creatures say themselves. Of two with the same number the hero's keeps it.
    void look()
    {
        std::array<uint32_t, Steeds::kPlaces> found{};
        const uint32_t mine = at<uint32_t>(g.hero, kOther);
        Creatures::everything([&](cObject* o) {
            const int place = o->id > 16 && carries(o) && o->asCreature() ? numbered(o) : -1;
            if (place < 0)
            {
                return;
            }
            // Sold: it is the keeper's again, and has no name of ours.
            if (at<uint32_t>(o, kSells) && o->id != mine)
            {
                LOG("Steeds: number {} was sold", place);
                put<uint32_t>(o, Creatures::kNameText, 0);
                if (kept(place).bags)
                {
                    Saddlebags::wait(kept(place).bags);
                }
                return;
            }
            uint32_t& whose = found[static_cast<size_t>(place)];
            if (whose)
            {
                cObject* const other = o->id == mine ? creature(whose) : o;
                LOG("Steeds: two with number {}: {} and {}", place, whose, o->id);
                if (other)
                {
                    put<uint32_t>(other, Creatures::kNameText, 0);
                }
                if (other == o)
                {
                    return;
                }
            }
            whose = o->id;
        });
        g.ids = found;
        for (int i = 0; i < Steeds::kPlaces; ++i)
        {
            int& alone = g.alone[static_cast<size_t>(i)];
            alone = found[static_cast<size_t>(i)] || !kept(i).bags ? 0 : alone + 1;
        }
    }

    // The saddlebags of one he has sold go to the next he has with him that has none: it gets the place where they wait.
    int passOn(cCreature* c, int place)
    {
        const auto waits = std::ranges::find_if(g.alone, [](int looks) { return looks >= 3; });
        if (waits == g.alone.end())
        {
            return place;
        }
        const int to = static_cast<int>(waits - g.alone.begin());
        Kept &k = kept(to), &was = kept(place);
        k.name = std::exchange(was.name, {});
        k.road = std::exchange(was.road, 0.0);
        k.stable = 0;
        for (const int each : {to, place})
        {
            writeName(each);
            writeRoad(each);
            keep(each, "stable", 0);
        }
        g.ids[static_cast<size_t>(to)] = c->id;
        g.ids[static_cast<size_t>(place)] = 0;
        g.up[static_cast<size_t>(to)] = std::exchange(g.up[static_cast<size_t>(place)], 0.0);
        g.alone[static_cast<size_t>(to)] = 0;
        put<uint32_t>(c, Creatures::kNameText, Steeds::kNames + static_cast<uint32_t>(to));
        LOG("Steeds: number {} is number {} now, for the saddlebags that wait there", place, to);
        return to;
    }

    // A place for a mount that has none: one where the saddlebags of another wait, or the first that is free.
    std::wstring called(const cCreature* c);

    int take(cCreature* c)
    {
        look();
        int place = -1;
        for (int i = 0; i < Steeds::kPlaces; ++i)
        {
            if (!g.ids[static_cast<size_t>(i)] && (place < 0 || (!kept(place).bags && kept(i).bags)))
            {
                place = i;
            }
        }
        if (place < 0)
        {
            // All sixteen are taken: the one with the lowest level that carries nothing and stands in no stable is let go, as the game lets go of every mount.
            int least = Steeds::kTop + 100;
            for (int i = 0; i < Steeds::kPlaces; ++i)
            {
                const cCreature* const other = creature(g.ids[static_cast<size_t>(i)]);
                if (other && !kept(i).bags && !kept(i).stable && kept(i).name.empty() && levelOf(other) < least)
                {
                    least = levelOf(other);
                    place = i;
                }
            }
            if (place < 0)
            {
                static uint32_t s_told = 0;
                if (std::exchange(s_told, c->id) != c->id)
                {
                    LOG("Steeds: there is no place for creature {}", c->id);
                    sayMany(2, {});
                }
                return -1;
            }
            cCreature* const other = creature(g.ids[static_cast<size_t>(place)]);
            LOG("Steeds: number {}, creature {}, of level {}, is let go", place, other->id, least);
            sayMany(1, Happenings::narrow(called(other)));
            put<uint32_t>(other, Creatures::kNameText, 0);
            put<uint32_t>(other, Creatures::kFlags, at<uint32_t>(other, Creatures::kFlags) | 0x10000000u);
        }
        Kept& k = kept(place);
        k.name.clear();
        k.road = 0.0;
        k.stable = 0;
        writeName(place);
        writeRoad(place);
        keep(place, "stable", 0);
        g.ids[static_cast<size_t>(place)] = c->id;
        g.up[static_cast<size_t>(place)] = 0.0;
        put<uint32_t>(c, Creatures::kNameText, Steeds::kNames + static_cast<uint32_t>(place));
        reckon(c);
        LOG("Steeds: creature {} of type {}, class {}, level {}, is number {}", c->id, c->type, at<uint8_t>(c, kClass), levelOf(c), place);
        return place;
    }

    // --- What the game does with them

    void goesDown(cCreature* c)
    {
        const int place = numbered(c);
        c->health = 1;
        g.up[static_cast<size_t>(place)] = seconds() + kRests;
        g.fell = place;
        LOG("Steeds: number {} is down", place);
    }

    // The game lets what he rides die in the place of a rider, whom one point of health is left. Ours goes down for it, and gets up again.
    uint32_t __fastcall underHim(cCreature* rider)
    {
        const uint32_t id = at<uint32_t>(rider, kRider);
        cCreature* const c = creature(id);
        if (!c || !ours(c))
        {
            return id;
        }
        goesDown(c);
        rider->health = 1;
        return 0;
    }

    __declspec(naked) void underStub()          // mov eax, [eax+1ECh]
    {
        __asm
        {
            push ecx
            push edx
            mov ecx, eax
            call underHim
            pop edx
            pop ecx
            ret
        }
    }

    // True: it was brought down, or lies there already, and that is all there is to it.
    bool spared(cCreature* c, int32_t health)
    {
        if (!ours(c) || health >= c->health)
        {
            return false;
        }
        const int place = numbered(c);
        if (g.up[static_cast<size_t>(place)] > 0.0 || kept(place).stable)
        {
            return true;
        }
        if (health > 0)
        {
            return false;
        }
        goesDown(c);
        return true;
    }

    decltype(g_set)::Ptr g_origSet = nullptr;
    void __fastcall hookSet(cCreature* who, void* edx, int32_t value, uint32_t which)
    {
        if (which != kHealth || !spared(who, value))
        {
            g_origSet(who, edx, value, which);
        }
    }

    decltype(g_change)::Ptr g_origChange = nullptr;
    void __fastcall hookChange(cCreature* who, void* edx, int32_t by, uint32_t which)
    {
        if (which != kHealth || by >= 0 || !spared(who, who->health + by))
        {
            g_origChange(who, edx, by, which);
        }
    }

    // He gets on: not on one that lies on the ground.
    decltype(g_mayRide)::Ptr g_origMayRide = nullptr;
    uint8_t __fastcall hookMayRide(const void* types, void* edx, uint32_t skill, uint32_t type, uint32_t whose)
    {
        if (g.hero)
        {
            const cCreature* const c = creature(at<uint32_t>(g.hero, kTarget));
            const int place = c && ours(c) ? numbered(c) : -1;
            const double left = place >= 0 ? g.up[static_cast<size_t>(place)] - seconds() : 0.0;
            if (left > 0.0)
            {
                Note::show(Happenings::narrow(calledIt(place, c->type)).c_str(), Happenings::filled(say(StillRests), {std::to_string(static_cast<int>(std::ceil(left)))}).c_str(), 2.4f);
                return 0;
            }
        }
        return g_origMayRide(types, edx, skill, type, whose);
    }

    // Another one: the game takes the armour off the first and has it vanish as soon as he is gone (0055C640). It stays as it is, where it is.
    decltype(g_own)::Ptr g_origOwn = nullptr;
    uint32_t __fastcall hookOwn(cCreature* who, void* edx, uint32_t id, uint32_t tells)
    {
        cCreature* const first = who && who == g.hero && at<uint32_t>(who, kOther) != id ? creature(at<uint32_t>(who, kOther)) : nullptr;
        if (!first || !ours(first))
        {
            return g_origOwn(who, edx, id, tells);
        }
        // He falls from it and dies: the game would take it from him, and forget it with the land where that was. It stays his.
        if (!id && Creatures::dead(who))
        {
            g.lost = numbered(first);
            LOG("Steeds: he died on number {}", g.lost);
            return 0;
        }
        const uint16_t flags = at<uint16_t>(first, Creatures::kFlagsToo);
        put<uint16_t>(first, Creatures::kFlagsToo, flags | kUnhurt);
        const uint32_t result = g_origOwn(who, edx, id, tells);
        put<uint16_t>(first, Creatures::kFlagsToo, static_cast<uint16_t>(flags & ~kOfTheLand));
        put<uint32_t>(first, Creatures::kFlags, at<uint32_t>(first, Creatures::kFlags) & ~kThrowsAway);
        LOG("Steeds: number {} is left at {:.0f},{:.0f} for creature {}", numbered(first), static_cast<double>(first->x) / Creatures::kTile, static_cast<double>(first->y) / Creatures::kTile, id);
        return result;
    }

    decltype(g_gone)::Ptr g_origGone = nullptr;
    void __fastcall hookGone(cObjectManager* objects, void* edx, uint32_t id, uint32_t tells, uint32_t frees, uint32_t whole)
    {
        if (const cCreature* const c = g.hero && id > 16 ? creature(id) : nullptr; c && ours(c))
        {
            LOG("Steeds: number {}, creature {}, is thrown away by {:08X}; marked {:08X} and {:04X}, of {}", numbered(c), id, reinterpret_cast<uintptr_t>(_ReturnAddress()),
                at<uint32_t>(c, Creatures::kFlags), at<uint16_t>(c, Creatures::kFlagsToo), at<uint32_t>(c, kOther));
        }
        g_origGone(objects, edx, id, tells, frees, whole);
    }

    const std::wstring* ourText(uint32_t number)
    {
        const int place = number >= Steeds::kNames && number < Steeds::kNames + Steeds::kPlaces ? static_cast<int>(number - Steeds::kNames) : -1;
        if (place < 0)
        {
            return nullptr;
        }
        const cCreature* const c = creature(g.ids[static_cast<size_t>(place)]);
        std::wstring& said = g.said[static_cast<size_t>(place)];
        said = GameScript::there() ? kept(place).name : std::wstring();
        if (said.empty() && c)
        {
            said = Creatures::nameOf(c->type);
        }
        return &said;
    }

    // What the dealers call it: a horse by its class ("Horse Class" is the text 9069, the nine classes come after it), any other mount by what it is.
    std::wstring called(const cCreature* c)
    {
        const int kind = at<uint8_t>(c, kClass);
        const bool horse = (c->type >= 550 && c->type <= 558) || c->type == 261;
        std::wstring name = horse && kind ? Creatures::nameOf(9069u + static_cast<uint32_t>(std::min(kind, 9))) : std::wstring();
        return name.empty() ? Creatures::nameOf(c->type) : name;
    }

    Steeds::Steed told(int place, const cCreature* c)
    {
        const Kept& k = kept(place);
        Steeds::Steed s;
        s.place = place;
        s.id = c->id;
        s.type = c->type;
        s.name = k.name;
        s.kind = called(c);
        s.rank = rankOf(c);
        s.level = levelOf(c);
        s.part = s.level >= Steeds::kTop ? 1.0f : static_cast<float>(std::clamp(k.road / wayFrom(s.level), 0.0, 1.0));
        s.steps = s.level >= Steeds::kTop ? 0 : std::max(1, static_cast<int>(std::ceil(wayFrom(s.level) - k.road)));
        s.faster = fasterAt(s.level);
        s.health = c->health;
        s.maxHealth = c->maxHealth;
        s.rests = g.up[static_cast<size_t>(place)] > 0.0 ? std::max(0, static_cast<int>(std::ceil(g.up[static_cast<size_t>(place)] - seconds()))) : 0;
        s.gear = at<uint32_t>(c, Creatures::kWorn);
        s.bags = k.bags;
        s.stable = k.stable;
        s.town = k.stable ? Stables::townOf(k.stable) : std::wstring();
        s.his = g.hero && at<uint32_t>(g.hero, kOther) == c->id;
        s.ridden = s.his && Creatures::rides(g.hero);
        s.away = g.hero ? static_cast<int>(std::lround(std::hypot(static_cast<double>(c->x - g.hero->x), static_cast<double>(c->y - g.hero->y)) / Creatures::kTile)) : 0;
        return s;
    }
}

bool Steeds::wanted()
{
    return GameFiles::adds(Config::render.steeds);
}

void Steeds::install()
{
    if (!GameScript::there() || !Creatures::install() || Sig::resolve(kSigs) != 0)
    {
        LOG("Steeds: off");
        return;
    }
    Patch::begin();
    bool ok = Texts::install();
    ok = Patch::hook(g_origSet, g_set.address, &hookSet, "cCreature's health set") && ok;
    ok = Patch::hook(g_origChange, g_change.address, &hookChange, "cCreature's health changed") && ok;
    ok = Patch::hook(g_origMayRide, g_mayRide.address, &hookMayRide, "a skill is enough to ride") && ok;
    ok = Patch::hook(g_origOwn, g_own.address, &hookOwn, "cCreature's mount") && ok;
    ok = Patch::hook(g_origGone, g_gone.address, &hookGone, "an object is thrown away") && ok;
    g.installed = Patch::commit() && ok;
    if (!g.installed)
    {
        LOG("Steeds: the game can't be told of them");
        return;
    }
    uint8_t call[6] = {0xE8, 0, 0, 0, 0, 0x90};
    const int32_t distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&underStub) - (g_under + 5));
    std::memcpy(call + 1, &distance, sizeof(distance));
    if (!Patch::verify(g_under, {0x8B, 0x80, 0xEC, 0x01, 0x00, 0x00}) || !Patch::write(g_under, call, sizeof(call)))
    {
        LOG("Steeds: they still die for who rides them");
    }
    Texts::add(&ourText);
}

int Steeds::placeOf(const cObject* object)
{
    return object && g.installed && carries(object) ? numbered(object) : -1;
}

void Steeds::reckoned(uint8_t* stats)
{
    cCreature* const c = reinterpret_cast<cCreature*>(stats - Creatures::kStats);
    if (g.installed && ours(c))
    {
        put<int16_t>(stats, kPaceOf, static_cast<int16_t>(std::lround(at<int16_t>(stats, kPaceOf) * (1.0 + 0.01 * fasterAt(levelOf(c))))));
    }
}

bool Steeds::his(Steed& to)
{
    const cCreature* const c = g.hero ? creature(at<uint32_t>(g.hero, kOther)) : nullptr;
    const int place = placeOf(c);
    if (place < 0)
    {
        return false;
    }
    to = told(place, c);
    return true;
}

bool Steeds::any()
{
    return g.hero && std::ranges::any_of(g.ids, [](uint32_t id) { return creature(id) != nullptr; });
}

bool Steeds::wears(uint32_t thing)
{
    return thing && g.hero && std::ranges::any_of(g.ids, [&](uint32_t id) { const cCreature* const c = creature(id); return c && at<uint32_t>(c, Creatures::kWorn) == thing; });
}

std::vector<Steeds::Steed> Steeds::all()
{
    std::vector<Steed> out;
    if (g.hero)
    {
        for (int i = 0; i < kPlaces; ++i)
        {
            if (const cCreature* const c = creature(g.ids[static_cast<size_t>(i)]); c && placeOf(c) == i)
            {
                out.push_back(told(i, c));
            }
        }
        std::ranges::stable_partition(out, &Steed::his);
    }
    return out;
}

bool Steeds::call(int place, std::wstring_view name)
{
    if (!g.hero || place < 0 || place >= kPlaces || !creature(g.ids[static_cast<size_t>(place)]))
    {
        return false;
    }
    std::wstring clean;
    for (const wchar_t c : name.substr(0, kLetters))
    {
        if (c >= L' ' && (c != L' ' || (!clean.empty() && clean.back() != L' ')))
        {
            clean.push_back(c);
        }
    }
    while (!clean.empty() && clean.back() == L' ')
    {
        clean.pop_back();
    }
    kept(place).name = std::move(clean);
    writeName(place);
    LOG("Steeds: number {} has a name of {} letters", place, kept(place).name.size());
    return true;
}

cCreature* Steeds::body(int place)
{
    cCreature* const c = g.hero && place >= 0 && place < kPlaces ? creature(g.ids[static_cast<size_t>(place)]) : nullptr;
    return c && placeOf(c) == place ? c : nullptr;
}

void Steeds::stand(int place, uint32_t stable)
{
    cCreature* const c = body(place);
    if (!c)
    {
        return;
    }
    kept(place).stable = stable;
    keep(place, "stable", static_cast<int32_t>(stable));
    const uint16_t flags = at<uint16_t>(c, Creatures::kFlagsToo);
    put<uint16_t>(c, Creatures::kFlagsToo, static_cast<uint16_t>(stable ? (flags | kUnhurt) & ~kOfTheLand : flags & ~kUnhurt));
    put<uint32_t>(c, Creatures::kFlags, at<uint32_t>(c, Creatures::kFlags) & ~kThrowsAway);
    if (stable)
    {
        g.up[static_cast<size_t>(place)] = 0.0;
        c->health = c->maxHealth;               // it is looked after
    }
}

void Steeds::own(cCreature* hero, uint32_t id)
{
    if (hero && hero == g.hero)
    {
        g_own(hero, id, 1);
    }
}

std::vector<std::string> Steeds::variables(int place)
{
    if (g.kept[static_cast<size_t>(place)].read)
    {
        writeRoad(place);
    }
    std::vector<std::string> names = {variable(place, "road"), variable(place, "bags"), variable(place, "stable")};
    for (int i = 0; i < kNumbers; ++i)
    {
        names.push_back(variable(place, "n", i));
    }
    return names;
}

void Steeds::anew()
{
    cObjectManager* const objects = g.installed ? cObjectManager::instance() : nullptr;
    g.hero = objects && GameScript::alone() && wanted() ? objects->hero() : nullptr;
    g.kept = {};
    g.ids = {};
    g.up = {};
    g.looks = 0.0;
    g.rode = 0;
    g.fell = -1;
    g.lost = -1;
    if (g.hero)
    {
        look();
    }
}

void Steeds::carry(int place, int bags)
{
    if (g.hero && place >= 0 && place < kPlaces)
    {
        kept(place).bags = std::clamp(bags, 0, 5);
        keep(place, "bags", kept(place).bags);
    }
}

void Steeds::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects && GameScript::alone() && wanted() ? objects->hero() : nullptr;
    if (hero != g.hero)
    {
        g.hero = hero;
        g.kept = {};
        g.ids = {};
        g.up = {};
        g.alone = {};
        g.looks = 0.0;
        g.rode = 0;
        g.fell = -1;
        g.lost = -1;
    }
    if (!hero)
    {
        return;
    }
    const double now = seconds();
    const uint32_t mine = at<uint32_t>(hero, kOther);
    cCreature* const steed = creature(mine);
    int place = steed && steed->id > 16 && carries(steed) ? numbered(steed) : -1;
    if (now >= g.looks)
    {
        g.looks = now + 1.0;
        // Another savegame, of a hero who came to lie where the last one did: it has other values.
        for (int i = 0; i < kPlaces; ++i)
        {
            if (g.kept[static_cast<size_t>(i)].read && std::max(valueOf(i, "road"), 0) != g.kept[static_cast<size_t>(i)].written)
            {
                LOG("Steeds: another savegame");
                g.kept = {};
                g.up = {};
                g.alone = {};
                g.lost = -1;
                break;
            }
        }
        look();
    }
    if (steed && steed->id > 16 && carries(steed) && !Creatures::dead(steed))
    {
        const int before = place;
        place = place < 0 ? take(steed) : kept(place).bags ? place : passOn(steed, place);
        if (place != before && place >= 0 && kept(place).bags)
        {
            Saddlebags::passed(place);
        }
    }
    // He died. Where he gets up again it is with him.
    if (Creatures::dead(hero))
    {
        g.lost = place >= 0 && !kept(place).stable ? place : g.lost;
        g.back = now + kComesBack;
    }
    else if (g.lost >= 0 && now >= g.back)
    {
        const int lost = std::exchange(g.lost, -1);
        cCreature* const c = body(lost);
        if (c && !kept(lost).stable && (place < 0 ? mine <= 16 : place == lost))
        {
            Stables::bring(lost);
            if (place < 0)
            {
                own(hero, c->id);
                place = lost;
            }
            LOG("Steeds: number {} is with him again", lost);
        }
        else
        {
            LOG("Steeds: number {} doesn't come: {}", lost, c ? "he has another one" : "it is no more");
        }
    }
    if (place < 0)
    {
        g.rode = 0;
        return;
    }
    if (Kept& k = kept(place); k.stable)
    {
        stand(place, 0);            // he took it out himself, with a click on it
    }

    // It is down, and gets up again.
    if (std::exchange(g.fell, -1) == place)
    {
        if (Creatures::rides(hero))
        {
            Creatures::getOff(hero);
        }
        Note::show(Happenings::filled(say(Down), {Happenings::narrow(calledIt(place, steed->type))}).c_str(), Happenings::filled(say(DownWhy), {std::to_string(static_cast<int>(kRests))}).c_str(), 4.5f);
    }
    for (int i = 0; i < kPlaces; ++i)
    {
        double& up = g.up[static_cast<size_t>(i)];
        cCreature* const c = up > 0.0 ? creature(g.ids[static_cast<size_t>(i)]) : nullptr;
        if (up > 0.0 && c)
        {
            c->health = std::max(c->health, static_cast<int32_t>(c->maxHealth * kRested * std::clamp(1.0 - (up - now) / kRests, 0.0, 1.0)));
        }
        if (up > 0.0 && now >= up)
        {
            up = 0.0;
        }
    }

    // The way they go together.
    const cEngine* const engine = FrameHooks::engine();
    const bool riding = engine && engine->controlled == steed->id;
    const std::array<int32_t, 2> here = {steed->x, steed->y};
    const auto from = [&](const std::array<int32_t, 2>& at) { return std::hypot(static_cast<double>(here[0] - at[0]), static_cast<double>(here[1] - at[1])) / Creatures::kTile; };
    if (!riding || g.rode != steed->id || from(g.last) >= 3.0)
    {
        g.counted = here;           // he has only just got on, or a gate has brought them here
    }
    // Whole stretches only: held up at a wall it treads to and fro, and learns nothing by it.
    else if (const double way = from(g.counted); way >= kStretch)
    {
        g.counted = here;
        Kept& k = kept(place);
        int level = levelOf(steed);
        if (level < kTop)
        {
            k.road += way * std::max(Config::debug.steeds, 1);
            const int was = level;
            while (level < kTop && k.road >= wayFrom(level))
            {
                k.road -= wayFrom(level);
                ++level;
            }
            if (level > was)
            {
                Creatures::grow(steed, static_cast<uint32_t>(level));
                reckon(steed);
                writeRoad(place);
                const std::string title = Happenings::narrow(calledIt(place, steed->type)) + "   " + say(Level) + " " + std::to_string(level);
                Note::show(title.c_str(), Happenings::filled(say(Faster), {std::to_string(fasterAt(level))}).c_str(), 4.0f);
                LOG("Steeds: number {} has level {}, pace {}", place, levelOf(steed), at<int16_t>(steed, Creatures::kStats + kPaceOf));
            }
        }
    }
    g.rode = riding ? steed->id : 0;
    g.last = here;
    if (now >= g.writes)
    {
        g.writes = now + kWrites;
        if (static_cast<int32_t>(kept(place).road) != kept(place).written)
        {
            writeRoad(place);
        }
    }
}
