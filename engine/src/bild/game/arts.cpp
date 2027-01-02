// The heroes' arts (arts.h).
#include "game/arts.h"
#include "engine/sacred_addr.h"
#include "fmt.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/language.h"
#include "game/script.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "sacred/mouse.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/game.h"
#include "sig.h"
#include "ui/note.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;

    // What of a level's recharge is left: of what hurts, of everything else, and of the three that would never go out any more, each as strong as a second hero: the
    // wood elf's arrows in a fan, the seraph's balls of energy and her discharges. And what of a level's strength: of a blow; of several at one foe, which was hardly
    // worth its rune; of a spell; and of those of them that are ready again before they are cast, to which a shorter recharge gives nothing.
    constexpr float kHurtingWaits = 1.0f / 6.0f, kOthersWait = 1.0f / 3.0f, kLastingWaits = 2.0f / 3.0f;
    constexpr float kBlowsGrow = 0.3f, kAttacksGrow = 0.7f, kSpellsGrow = 0.5f, kReadyGrow = 0.75f;
    constexpr uint16_t kLasting[] = {1005, 1018, 1019}, kAttacks[] = {1059, 1063, 1067, 1075, 1080, 1092}, kReady[] = {5, 13, 29, 33, 34, 38};

    // The game's tables (docs/RE_NOTES.md, "The tables of the arts"): 94 arts of 0x78 bytes, numbered from 1000 on, and 70 spells of 0x94 bytes.
    constexpr size_t kArtSize = 0x78, kSpellSize = 0x94;
    constexpr size_t kArtRecharge = 0x40, kArtHero = 0x70;          // two floats; whose it is, a bit for a hero
    constexpr size_t kSpellRecharge = 0x3E, kSpellHero = 0x8C;      // two words
    constexpr size_t kSpellDamage = 0x42;                           // four kinds of it, two words each: at first, and with every level
    constexpr bool isSpell(int art) { return art < 1000; }

    // What hurts, and where its strength stands: in its own record or in that of a spell nobody learns, which it casts. Of an art's record one or two pairs of floats;
    // of a spell's always the four kinds of damage. 0: it has none of its own.
    struct Hurts
    {
        uint16_t art, record;
        uint8_t first = 0, second = 0;
    };
    constexpr Hurts kHurts[] = {
        // every hero's four blows: at many, hard, several at one, the kick
        {1057, 1057, 0x50}, {1058, 1058, 0x50}, {1059, 1059, 0x50}, {1060, 1060, 0x50}, {1069, 1069, 0x50}, {1070, 1070, 0x50}, {1071, 1071, 0x50}, {1072, 1072, 0x50},
        {1061, 1061, 0x50}, {1062, 1062, 0x50}, {1063, 1063, 0x50}, {1064, 1064, 0x50}, {1065, 1065, 0x50}, {1066, 1066, 0x50}, {1067, 1067, 0x50}, {1068, 1068, 0x50},
        {1073, 1073, 0x50}, {1074, 1074, 0x50}, {1075, 1075, 0x50}, {1076, 1076, 0x50}, {1038, 1038, 0x50}, {1039, 1039, 0x50}, {1040, 1040, 0x50}, {1041, 1041, 0x50},
        {1078, 1078, 0x50}, {1079, 1079, 0x50}, {1080, 1080, 0x50}, {1083, 1083, 0x58}, {1084, 1084, 0x50}, {1091, 1091, 0x50}, {1092, 1092, 0x50},
        // the gladiator: the jump, the thrown blade, the broken back, the fist of the gods
        {1003, 1003, 0x58}, {1013, 1013, 0x50}, {1010, 1010, 0x58}, {1012, 1012, 0x50},
        // the seraph: the seeking blade, the jump, the whirl
        {1054, 1054, 0x50}, {1017, 1017, 0x50}, {1020, 1020, 0x50},
        // the wood elf's arrows: through many, exploding, blunt
        {1008, 1008, 0x58}, {1004, 1004, 0x50}, {1007, 1007},
        // the vampiress: the leap behind a foe, by day and by night, the bite, the claws from above
        {1028, 1028}, {1029, 1029}, {1030, 1030, 0x50}, {1032, 1032, 0x58},
        // the dark elf's traps: the charge, the pit, the poison
        {1049, 45}, {1050, 6}, {1052, 12},
        // the dwarf: flames, grenades, the cannon, mines
        {1085, 1085, 0x58}, {1086, 1086, 0x50, 0x58}, {1087, 1087, 0x50}, {56, 56},
        // the daemon: the ring of poison, the wall of fire, the bolts, the choir
        {1101, 1101, 0x50}, {1102, 1102, 0x50}, {1103, 1103, 0x58}, {66, 66},
        // spells: fire (ball, spiral, purgatory), lightning, celestial light, meteors, wind, lightning, ice (shards, ring), thorns, tendrils
        {5, 5}, {11, 11}, {23, 23}, {13, 13}, {15, 15}, {26, 26}, {29, 29}, {33, 33}, {34, 34}, {35, 35}, {38, 38}, {39, 39},
    };

    // What strengthens the hero for a while, or heals him. What calls a companion, binds a foe or takes him elsewhere is none of them, nor is a weapon made of light.
    constexpr uint16_t kStrengthen[] = {
        1015, 1016,                                                         // gladiator: courage, the stare
        20, 21, 22,                                                         // seraph: light, faith, the shield
        2, 4, 7, 24, 27, 28, 30, 31, 32,                                    // battle mage: stone, water, healing, flames, agility, whirlwind, wall, meadow, reiki
        37, 42, 1005,                                                       // wood elf: quick, healing, arrows in a fan
        1044, 1045, 1046, 1047, 1048,                                       // dark elf: souls, the two Pak, testosterone, adrenaline
        1022, 1023, 1037,                                                   // vampiress: her other shape and back, the bats that guard
        1082, 1089, 55, 57, 58, 59,                                         // dwarf: rage, the cry, greed, entrenched, armour, steel
        1094, 1097, 1098, 1099, 1100, 62, 63,                               // daemon: her five shapes, the dead, the burning weapon
    };

    // What the hero knows and his combos, in cStats: vectors.
    constexpr size_t kKnown = 0x102, kKnownSize = 0x16, kKnownArt = 0x04, kKnownLevel = 0x06, kKnownMore = 0x07, kKnownWaits = 0x0A;
    constexpr size_t kCombos = 0x10E, kComboSize = 0x26, kComboArts = 0x02, kComboLevels = 0x12, kComboWaits = 0x1A, kComboDone = 0x22;

    // The page of the combo master on which one is made (cUI_MasterCombo): its state, and the four rings.
    constexpr size_t kPageState = 0x10, kPageOpen = 0x818, kRings = 0x154, kRingSize = 0x188;
    constexpr int kMouse = 2, kLeft = 0;                    // kinds of a message, and of a click

    Global<const uint8_t> g_arts{}, g_artsEnd{}, g_spells{}, g_spellsEnd{};
    uintptr_t g_artWaits = 0, g_spellWaits = 0, g_page = 0;
    const Sig::Entry kSigs[] = {
        {"first art", "B8 ?? ?? ?? ?? 66 39 10 74 0E 83 C0 78 41 3D ?? ?? ?? ?? 72 F0", 1, Sig::Take::Abs32, &g_arts},                              // 0094FE28
        {"last art", "3D ?? ?? ?? ?? 72 F0 33 C0 C3 8D 04 49 8D 04 80", 1, Sig::Take::Abs32, &g_artsEnd},                                           // 00952A38
        {"first spell", "B8 ?? ?? ?? ?? 66 39 10 74 10 05 94 00 00 00 41", 1, Sig::Take::Abs32, &g_spells},                                         // 00952ACC
        {"last spell", "3D ?? ?? ?? ?? 72 EE 33 C0 C3 8D 04 C9 8D 0C 81", 1, Sig::Take::Abs32, &g_spellsEnd},                                       // 00955344
        {"an art's recharge", "8B 44 24 04 25 FF FF 00 00 89 44 24 04", 0, Sig::Take::Match, &g_artWaits},                                          // 004D1C00
        {"a spell's recharge", "8B 54 24 04 33 C0 66 8B 41 40", 0, Sig::Take::Match, &g_spellWaits},                                                // 004D25C0
        {"cUI_MasterCombo's messages", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC A8 00 00 00 53 55 8B AC 24 C0 00 00 00", 0,
            Sig::Take::Match, &g_page},                                                                                                             // 006D26D0
    };

    using Waits = float(__thiscall*)(const uint8_t* self, uint32_t level);
    using Page = bool(__thiscall*)(uint8_t* self, const uint32_t* message);
    Waits g_origArtWaits = nullptr, g_origSpellWaits = nullptr;
    Page g_origPage = nullptr;

    // A few bytes of the tables: as the game has them, and as they are here.
    struct Piece
    {
        uintptr_t at = 0;
        size_t size = 0;
        std::array<uint8_t, 16> was{}, is{};
    };
    std::vector<Piece> g_pieces;
    bool g_installed = false, g_now = false;
    bool g_stale = false;                                   // the tables have changed since the hero's values were last worked out for it
    uint32_t g_frames = 0;

    template <class T>
    T get(uintptr_t at)
    {
        T value;
        std::memcpy(&value, reinterpret_cast<const void*>(at), sizeof(T));
        return value;
    }

    uintptr_t record(int art)
    {
        const size_t size = isSpell(art) ? kSpellSize : kArtSize;
        const uintptr_t from = isSpell(art) ? g_spells.address : g_arts.address, to = isSpell(art) ? g_spellsEnd.address : g_artsEnd.address;
        for (uintptr_t at = from; from && at + size <= to && at < from + size * 512; at += size)
        {
            if (get<int16_t>(at) == art)
            {
                return at;
            }
        }
        return 0;
    }

    bool hurts(int art)
    {
        return std::any_of(std::begin(kHurts), std::end(kHurts), [&](const Hurts& h) { return h.art == art; });
    }

    bool among(std::span<const uint16_t> these, int art) { return std::ranges::find(these, art) != these.end(); }

    // Two floats, at first and with every level: at level 1 it is what it was.
    void blow(uintptr_t at, float grows)
    {
        const std::array<float, 2> was = {get<float>(at), get<float>(at + 4)};
        if (!(was[1] > 0.0f) || !(was[1] < 10000.0f) || !(std::fabs(was[0]) < 100000.0f))
        {
            return;
        }
        const float step = was[1] * grows;
        const std::array<float, 2> is = {was[0] + was[1] - step, step};
        Piece p{at, sizeof(was)};
        std::memcpy(p.was.data(), was.data(), sizeof(was));
        std::memcpy(p.is.data(), is.data(), sizeof(is));
        g_pieces.push_back(p);
    }

    // The same of a spell's four kinds of damage, in whole numbers: together they grow by that part of what they did, rounded up, and each by its own as far as it goes.
    void spell(uintptr_t at, float grows)
    {
        std::array<int16_t, 8> was, is;
        std::memcpy(was.data(), reinterpret_cast<const void*>(at), sizeof(was));
        is = was;
        std::array<size_t, 4> order{0, 1, 2, 3};
        std::array<float, 4> over{};                        // what rounding takes from each
        int all = 0, given = 0;
        for (size_t i = 0; i < 4; ++i)
        {
            const int16_t step = was[i * 2 + 1];
            if (step < 0 || step > 1000)
            {
                return;
            }
            const float part = static_cast<float>(step) * grows;
            is[i * 2 + 1] = static_cast<int16_t>(part);
            over[i] = part - static_cast<float>(is[i * 2 + 1]);
            all += step;
            given += is[i * 2 + 1];
        }
        std::ranges::stable_sort(order, [&](size_t a, size_t b) { return over[a] != over[b] ? over[a] > over[b] : was[a * 2 + 1] > was[b * 2 + 1]; });
        for (size_t k = 0, more = static_cast<size_t>(std::ceil(static_cast<float>(all) * grows)) - static_cast<size_t>(given); k < std::min<size_t>(more, 4); ++k)
        {
            ++is[order[k] * 2 + 1];
        }
        for (size_t i = 0; i < 4; ++i)
        {
            is[i * 2] = static_cast<int16_t>(was[i * 2] + was[i * 2 + 1] - is[i * 2 + 1]);
        }
        if (is == was)
        {
            return;
        }
        Piece p{at, sizeof(was)};
        std::memcpy(p.was.data(), was.data(), sizeof(was));
        std::memcpy(p.is.data(), is.data(), sizeof(is));
        g_pieces.push_back(p);
    }

    bool holds() { return g_installed && Arts::wanted() && GameScript::alone(); }

    // The tables as they are to be now. Before every recharge that is asked for, and every frame.
    void settle()
    {
        if (const bool is = holds(); is != g_now)
        {
            size_t written = 0;
            for (const Piece& p : g_pieces)
            {
                written += Patch::write(p.at, (is ? p.is : p.was).data(), p.size);
            }
            g_now = is;
            g_stale = true;
            LOG("Arts: {}, {} of {} numbers of the tables", is ? "they recharge sooner and hurt less with every level" : "as the game has them", written, g_pieces.size());
        }
    }

    Arts::Recharge tabled(uintptr_t at, bool spells)
    {
        return spells ? Arts::Recharge{static_cast<float>(get<uint16_t>(at + kSpellRecharge)), static_cast<float>(get<uint16_t>(at + kSpellRecharge + 2))} :
            Arts::Recharge{get<float>(at + kArtRecharge), get<float>(at + kArtRecharge + 4)};
    }

    float waits(uintptr_t at, bool spells, uint32_t level)
    {
        const Arts::Recharge r = Arts::recharge(get<uint16_t>(at), tabled(at, spells));
        return r.first + r.step * static_cast<float>(level & 0xFFFF);
    }

    float __fastcall artWaits(const uint8_t* self, void*, uint32_t level)
    {
        settle();
        return g_now ? waits(reinterpret_cast<uintptr_t>(self), false, level) : g_origArtWaits(self, level);
    }

    float __fastcall spellWaits(const uint8_t* self, void*, uint32_t level)
    {
        settle();
        return g_now ? waits(reinterpret_cast<uintptr_t>(self), true, level) : g_origSpellWaits(self, level);
    }

    constexpr int kLanguages = 11;
    constexpr const char* kOnly[kLanguages] = {"Only arts that strengthen you can go into a combo", "Nelle combo vanno solo le arti che ti rafforzano",
        "In eine Combo kommen nur Künste, die dich stärken", "Seuls les arts qui te renforcent entrent dans un combo", "En un combo solo entran las artes que te fortalecen",
        "W układzie mieszczą się tylko sztuki, które cię wzmacniają", "Kombóba csak erősítő fogás kerülhet", "В комбо входят только приёмы, которые усиливают тебя",
        "Do kombinace patří jen umění, která tě posilují", "Numa combinação só entram as artes que te fortalecem", "コンボに入れられるのは自分を強化する戦技だけ"};
    constexpr const char* kAlone[kLanguages] = {"Blows, attack spells and summons are used on their own, and now recharge much sooner.",
        "Colpi, magie d'attacco ed evocazioni si usano da soli, e ora si ricaricano molto prima.",
        "Schläge, Angriffszauber und Beschwörungen setzt man einzeln ein; dafür laden sie jetzt viel schneller auf.",
        "Coups, sorts d'attaque et invocations s'emploient seuls, et se rechargent maintenant bien plus vite.",
        "Los golpes, los hechizos de ataque y las invocaciones se usan solos, y ahora se recargan mucho antes.",
        "Ciosów, czarów ataku i przywołań używa się osobno, za to odnawiają się teraz znacznie szybciej.",
        "A csapásokat, támadó varázslatokat és idézéseket külön kell használni, de most sokkal hamarabb töltődnek.",
        "Удары, боевые заклинания и призывы применяются сами по себе, зато теперь восстанавливаются гораздо быстрее.",
        "Údery, útočná kouzla a vyvolávání se používají samostatně, zato se teď obnovují mnohem dřív.",
        "Golpes, feitiços de ataque e invocações usam-se sozinhos, e agora recarregam muito mais depressa.", "打撃・攻撃魔法・召喚は単独で使う。その代わり、再使用までがずっと短くなった。"};

    // The ring under that point of the picture, on the page where a combo is made.
    bool onRing(uint8_t* page, int x, int y)
    {
        for (size_t i = 0; i < 4; ++i)
        {
            uint8_t* const ring = page + kRings + i * kRingSize;
            if (reinterpret_cast<bool(__thiscall*)(void*, int, int)>((*reinterpret_cast<void***>(ring))[7])(ring, x, y))
            {
                return true;
            }
        }
        return false;
    }

    // Whoever lays an art of the others into a ring keeps it in his hand, and is told why.
    bool __fastcall pageHears(uint8_t* self, void*, const uint32_t* message)
    {
        if (g_now && message && (self[kPageState] & 1) && (self[kPageOpen] & 1))
        {
            const auto kind = reinterpret_cast<int(__thiscall*)(const void*)>((*reinterpret_cast<void** const*>(message))[1]);
            if (kind(message) == kMouse && message[1] == kLeft)
            {
                const auto held = reinterpret_cast<uintptr_t>(cMouse::instance()->heldItem);
                const uint16_t what = held ? get<uint16_t>(held) : uint16_t{0};
                if ((what == 2 || what == 3) && !Arts::inCombos(get<uint16_t>(held + 4)) && onRing(self, static_cast<int>(message[2]), static_cast<int>(message[3])))
                {
                    const int l = std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1);
                    Note::show(kOnly[l], kAlone[l], 4.5f);
                    LOG("Arts: {} doesn't go into a combo", get<uint16_t>(held + 4));
                    return true;
                }
            }
        }
        return g_origPage(self, message);
    }

    // Once for each number: the game may work out the old one again, and then this comes twice a second.
    bool news(size_t of, float is)
    {
        static std::unordered_map<size_t, float> s_said;
        float& said = s_said[of];
        return std::fabs(std::exchange(said, is) - is) > 0.02f;
    }

    // His combos, whose recharge the game adds up once, when one is made: out of the table alone, as here. That of the arts is never written here: the game divides it by
    // what he has learned (concentration and its like), and works it out again with all his values (Arts::frame).
    void mend(cCreature* hero)
    {
        const uintptr_t stats = reinterpret_cast<uintptr_t>(hero) + Creatures::kStats;
        const auto put = [](uintptr_t at, float value) { std::memcpy(reinterpret_cast<void*>(at), &value, sizeof(value)); };
        const uintptr_t from = get<uintptr_t>(stats + kCombos), to = get<uintptr_t>(stats + kCombos + 4);
        for (uintptr_t at = from; from && at + kComboSize <= to && at < from + kComboSize * 16; at += kComboSize)
        {
            float is = 1.0f;                    // the game begins with one second
            int steps = 0;
            for (size_t i = 0; i < 4; ++i)
            {
                const int art = get<uint16_t>(at + kComboArts + i * 4);
                if (const uintptr_t row = art ? record(art) : 0)
                {
                    is += waits(row, isSpell(art), get<uint16_t>(at + kComboLevels + i * 2));
                    ++steps;
                }
            }
            if (const float was = get<float>(at + kComboWaits); steps && std::fabs(was - is) > 0.02f && was > 0.0f)
            {
                put(at + kComboWaits, is);
                put(at + kComboDone, get<float>(at + kComboDone) * is / was);
                if (news((at - from) / kComboSize, is))
                {
                    LOG("Arts: combo {} of {} arts recharges in {:.2f} s and not in {:.2f}", (at - from) / kComboSize + 1, steps, is, was);
                }
            }
        }
    }

    // For a test: what the table says of each of his arts, and what the game has made of it.
    void told(cCreature* hero)
    {
        if (!Config::debug.uiTrace)
        {
            return;
        }
        const uintptr_t stats = reinterpret_cast<uintptr_t>(hero) + Creatures::kStats, first = get<uintptr_t>(stats + kKnown), last = get<uintptr_t>(stats + kKnown + 4);
        std::string all;
        for (uintptr_t at = first; first && at + kKnownSize <= last && at < first + kKnownSize * 256; at += kKnownSize)
        {
            const int art = get<uint16_t>(at + kKnownArt);
            const uint32_t level = get<uint8_t>(at + kKnownLevel), more = get<uint8_t>(at + kKnownMore);
            if (const uintptr_t row = art ? record(art) : 0)
            {
                const float own = waits(row, isSpell(art), level), whole = waits(row, isSpell(art), level + more);
                all += Fmt::format(" {}:{}+{} {:.2f}>{:.2f}", art, level, more, own + (whole - own) * 0.5f, get<float>(at + kKnownWaits));
            }
        }
        static std::string s_told;
        if (std::exchange(s_told, all) != all)
        {
            LOG("Arts: by the table > as he has them:{}", all);
        }
    }
}

bool Arts::wanted()
{
    return GameFiles::adds(Config::game.arts);
}

bool Arts::on() { return g_now; }

Arts::Recharge Arts::recharge(int art, Recharge was)
{
    if (!g_now)
    {
        return was;
    }
    const float step = was.step * (hurts(art) ? kHurtingWaits : among(kLasting, art) ? kLastingWaits : kOthersWait);
    return {was.first + was.step - step, step};
}

bool Arts::inCombos(int art)
{
    return !g_now || std::find(std::begin(kStrengthen), std::end(kStrengthen), art) != std::end(kStrengthen);
}

void Arts::install()
{
    if (Sig::resolve(kSigs) != 0 || !Creatures::install())
    {
        LOG("Arts: what is needed was not found in this build, they stay as they are");
        return;
    }
    size_t missing = 0;
    for (const Hurts& h : kHurts)
    {
        const uintptr_t at = record(h.record);
        missing += !at;
        if (at && isSpell(h.record))
        {
            spell(at + kSpellDamage, among(kReady, h.art) ? kReadyGrow : kSpellsGrow);
        }
        else if (at)
        {
            for (const uint8_t field : {h.first, h.second})
            {
                if (field)
                {
                    blow(at + field, among(kAttacks, h.art) ? kAttacksGrow : kBlowsGrow);
                }
            }
        }
    }
    if (missing)
    {
        LOG("Arts: {} of them are not in the tables, they stay as they are", missing);
        g_pieces.clear();
        return;
    }
    // An address set before the hook, so that it calls the right one from the first moment on.
    g_installed = Patch::hook(g_origArtWaits, g_artWaits, &artWaits, "an art's recharge") & Patch::hook(g_origSpellWaits, g_spellWaits, &spellWaits, "a spell's recharge") &
        Patch::hook(g_origPage, g_page, &pageHears, "cUI_MasterCombo's messages");
}

void Arts::frame()
{
    if (!g_installed)
    {
        return;
    }
    settle();
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!hero)
    {
        return;
    }
    if (std::exchange(g_stale, false))
    {
        Things::anew(reinterpret_cast<uint8_t*>(hero) + Creatures::kStats);
    }
    if (++g_frames % 30 == 0)
    {
        mend(hero);
        told(hero);
    }
}
