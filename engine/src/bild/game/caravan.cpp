// The merchant with the wagon (caravan.h). What is known of the game's side stands in docs/RE_NOTES.md, "Merchants".
#include "game/caravan.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/left_out.h"
#include "game/fishing.h"
#include "game/texts.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "render/crowd.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "sacred/text.h"
#include "sacred/world.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"
#include "ui/panels/words.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr float kTile = 53.66563f;          // a tile's edge, in the world's units
    constexpr uint32_t kType = 692;             // the body of most of the game's merchants
    constexpr uint32_t kName = 9580;            // the number of his name: none of the game's texts has it
    constexpr int kLanguages = 11;

    constexpr const char* kNames[kLanguages] = {"Travelling Merchant", "Mercante ambulante", "Fahrender Händler", "Marchand ambulant", "Mercader ambulante",
        "Wędrowny kupiec", "Vándorkereskedő", "Странствующий торговец", "Potulný obchodník", "Mercador ambulante", "行商人"};
    // The town's name follows.
    constexpr const char* kCome[kLanguages] = {"The travelling merchant has come to ", "È arrivato il mercante col carro: ", "Der fahrende Händler ist da: ",
        "Le marchand ambulant est arrivé : ", "Ha llegado el mercader ambulante: ", "Przybył wędrowny kupiec: ", "Megérkezett a vándorkereskedő: ",
        "Прибыл странствующий торговец: ", "Přijel potulný obchodník: ", "Chegou o mercador ambulante: ", "行商人がやって来た："};
    constexpr const char* kAsides[kLanguages] = {"Rare goods at a steep price. He won't stay long.", "Merce rara a caro prezzo. Non resterà a lungo.",
        "Seltene Ware, gesalzene Preise. Er bleibt nicht lange.", "Marchandises rares au prix fort. Il ne restera pas longtemps.",
        "Mercancía rara a precio de oro. No se quedará mucho.", "Rzadkie towary, słone ceny. Nie zostanie długo.", "Ritka áru, borsos ár. Nem marad sokáig.",
        "Редкий товар, высокая цена. Он здесь ненадолго.", "Vzácné zboží, mastné ceny. Nezdrží se dlouho.", "Mercadoria rara a preço de ouro. Não ficará muito tempo.",
        "珍しい品だが、値は張る。長居はしない。"};

    // Where he may stand: the number of the town's name among the game's texts, his tile, where he looks, his wagon's tile from there.
    struct Place
    {
        uint32_t name;
        float column, row, degrees;
        float wagonColumn, wagonRow;
        int kind;
    };
#include "game/caravan_places.inc"

    // How often: the clock of the game in minutes, one of which is two and a half seconds.
    constexpr double kEvery = 16.0 * 60.0, kStays = 4.0 * 60.0, kMinute = 2.5;
    constexpr int64_t kFirst = 1;               // a new game begins in the stretch before: whoever has just woken up has nothing to pay him with, either
    constexpr double kComesInSight = 25.0;      // seconds: so long he waits for the hero to look elsewhere
    constexpr float kFades = 1.6f;              // and his wagon takes so long to be there, or not
    constexpr uint32_t kDearer = 4;

    // Nothing of his is cheap, not even a rune, which the game sells for ten: what he takes at least, from a hero of that level.
    constexpr uint32_t atLeast(uint32_t level) { return 600 + 100 * level + 6 * level * level; }

#pragma pack(push, 1)
    struct Spot                                 // a place in the world as the game keeps it
    {
        uint16_t sector;
        uint16_t _02;
        int32_t x, y;
        uint8_t layer;
        uint8_t _0d[3];
    };
#pragma pack(pop)
    static_assert(sizeof(Spot) == 0x10);

    Thiscall<uint32_t(void* objects, uint32_t type, const Spot* at, int want, int tell, int more)> g_create{};
    Thiscall<void(void* creature, int a, int side)> g_side{};
    Thiscall<void(void* creature, float degrees)> g_turn{};
    Thiscall<uint32_t(void* page, uint32_t all)> g_clear{};
    Thiscall<void(void* page, uint32_t count)> g_restock{};
    struct Opens;
    Thiscall<uint32_t(void* page, Opens* event)> g_receive{};
    Thiscall<uint32_t(void* page, uint32_t type, uint32_t quality, uint32_t zero)> g_add{};
    Thiscall<uint32_t(void* types, uint32_t category, uint32_t level, uint32_t most, uint32_t mask, uint32_t hero, uint32_t a, uint32_t b, uint32_t quality)> g_pick{};
    Thiscall<uint32_t(void* types, uint32_t value, uint32_t level, uint32_t trade, float factor, uint32_t more, uint32_t buys)> g_price{};
    uintptr_t g_told = 0;                                                       // where a label asks if the hero trades well enough to be told what a thing is worth
    Thiscall<uint32_t(void* stats, uint32_t skill, uint32_t zero)> g_skill{};
    Cdecl<void(uint32_t seed)> g_seed{};
    Global<uint8_t*> g_types{};
    Global<uint8_t> g_net{};

    const Sig::Entry kSigs[] = {
        {"cObjectManager::create", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 98 00 00 00 53 55 56 8B B4 24 B4 00 00 00 57 8B F9 8B 0D ?? ?? ?? ??",
            0, Sig::Take::Match, &g_create},                                                                                                    // 005FBA40
        {"cCreature's side", "8B 44 24 04 56 85 C0 8B F1 75 19 8B 46 10", 0, Sig::Take::Match, &g_side},                                       // 0052E420
        {"cCreature's direction", "83 EC 18 D9 44 24 1C D8 0D ?? ?? ?? ??", 0, Sig::Take::Match, &g_turn},                                     // 0044DDC0
        {"cUI_Merchandise clears", "51 8A 44 24 08 53 55 56 33 F6 57 84 C0", 0, Sig::Take::Match, &g_clear},                                   // 006D9B90
        {"cUI_Merchandise stocks", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 60 53", 0, Sig::Take::Match, &g_restock},  // 006DA320
        {"cUI_Merchandise::receiveEvent", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC FC 00 00 00 53 55 56 57 8B BC 24 1C 01 00 00 8B F1 57",
            0, Sig::Take::Match, &g_receive},                                                                                                   // 006DAD90
        {"cUI_Merchandise adds", "83 EC 14 53 56 8B 74 24 20 57 85 F6", 0, Sig::Take::Match, &g_add},                                          // 006D9DE0
        {"cTypeManager picks", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 18 02 00 00", 0, Sig::Take::Match, &g_pick},  // 005C7FA0
        {"cTypeManager's price", "83 EC 08 8B 44 24 0C 53 33 DB 89 44 24 04", 0, Sig::Take::Match, &g_price},                                  // 0043C350
        {"g_pTypeManager", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_types},                                  // 00AAB5E4
        {"g_pNetPlayers", "A1 ?? ?? ?? ?? 55 3B C3 56 75 47 68 D0 3A 00 00", 1, Sig::Take::Abs32, &g_net},                                     // 0182EBE8
    };
    const Sig::Entry kToldSigs[] = {
        {"what a thing is worth is told", "6A 00 6A 15 8B CF E8 ?? ?? ?? ?? 8B 4C 24 38 68 1F 04 00 00 84 C0", 6, Sig::Take::Match, &g_told},  // 005C5803
        {"cStats' skill", "6A 00 6A 15 8B CF E8 ?? ?? ?? ?? 8B 4C 24 38 68 1F 04 00 00 84 C0", 7, Sig::Take::Rel32, &g_skill},                 // 00582450
    };
    const Sig::Entry kSeedSigs[] = {
        {"srand", "E8 ?? ?? ?? ?? 8B 4C 24 04 89 48 14 C3", 0, Sig::Take::Match, &g_seed},                                                     // 00849B33
    };

    // cObject and cCreature, beyond what sacred/object.h knows.
    constexpr size_t kFlags = 0x14, kSpot = 0x18, kNameText = 0x3C, kBehavior = 0x1F4, kTrades = 0x200, kHome = 0x2B9, kLevel = 0x3FE;
    constexpr uint32_t kMerchant = 0x2000, kOfTheScripts = 0x80000;
    // cUI_Merchandise: one page of the merchant's window.
    constexpr size_t kPageMerchant = 0x3E8, kPageCategories = 0x3F0;
    constexpr int kCategories = 16;

    struct
    {
        bool installed = false;
        int64_t visit = -1;             // the number of the visit that is on, -1: none
        const Place* place = nullptr;
        bool told = false;
        int left = 0;                   // what was last said of him: so many minutes more
        double seen = 0.0;              // seconds of the world on the screen since he came
        double since = 0.0;             // seconds, since when it is so
        float shown = 0.0f;             // of the wagon
        const cObject* him = nullptr;
        double last = 0.0;
    } g;
    std::atomic<uint32_t> g_id{0};      // his; 0: he is not in the world
    std::atomic<bool> g_stocks{false};
    Caravan::Wagon g_only;
    bool g_onlyThere = false;

    template <class T>
    T& at(void* object, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset); }

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    using Happenings::narrow;
    using Happenings::wide;

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    // In the game's language, as it is now.
    const std::wstring& nameNow()
    {
        static std::wstring s_names[kLanguages];
        const int l = language();
        if (s_names[l].empty())
        {
            s_names[l] = wide(kNames[l]);
        }
        return s_names[l];
    }

    // Always the same number for the same visit: a load finds him where he was.
    uint32_t chance(int64_t visit, uint32_t which)
    {
        uint64_t h = static_cast<uint64_t>(visit) * 0x9E3779B97F4A7C15ull + which * 0xC2B2AE3D27D4EB4Full + 0x165667B19E3779F9ull;
        h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
        return static_cast<uint32_t>((h ^ (h >> 31)) >> 16);
    }

    void* g_page = nullptr;             // the last page of a merchant's window that was filled for him
    std::vector<void*> g_pages;         // all that were, since he came

    // ---- him

    // Whoever has his number is he: a load clears the world and may give the number, and even the memory, to somebody else.
    cObject* him()
    {
        const uint32_t id = g_id.load();
        cObjectManager* const objects = cObjectManager::instance();
        cObject* const o = id && objects ? objects->object(id) : nullptr;
        return o && o == g.him && o->type == kType && o->id == id && g.place && at<uint32_t>(o, kNameText) == kName ? o : nullptr;
    }

    bool create(const Place& place)
    {
        Spot spot = {};
        spot.x = static_cast<int32_t>(place.column * kTile);
        spot.y = static_cast<int32_t>(place.row * kTile);
        cObjectManager* const objects = cObjectManager::instance();
        const uint32_t id = g_create(objects, kType, &spot, 0, 0, 0);
        cCreature* const c = id ? objects->creature(id) : nullptr;
        if (!c)
        {
            return false;
        }
        // As the scripts make theirs (00482510, CreateNPC).
        std::memcpy(&at<uint8_t>(c, kHome), &at<uint8_t>(c, kSpot), 13);
        g_turn(c, place.degrees);
        at<uint32_t>(c, kBehavior) = 0;
        g_side(c, 1, 3);
        at<uint32_t>(c, kTrades) |= kMerchant;
        at<uint32_t>(c, kFlags) |= kOfTheScripts;
        at<uint32_t>(c, kNameText) = kName;
        g_pages.clear();
        g_page = nullptr;
        g.him = c;
        g_id = id;
        return true;
    }

    // Not in a savegame: whether that is his number.
    bool isHis(uint32_t id) { return id == g_id.load() && him(); }

    // ---- his wares

    decltype(g_clear)::Ptr g_origClear = nullptr;
    decltype(g_restock)::Ptr g_origRestock = nullptr;
    decltype(g_receive)::Ptr g_origPage = nullptr;
    decltype(g_add)::Ptr g_origAdd = nullptr;
    decltype(g_price)::Ptr g_origPrice = nullptr;
    bool his(void* page) { return page && g_id.load() && at<uint32_t>(page, kPageMerchant) == g_id.load(); }

    // What the merchant's window tells its pages when it opens: whose they are now. The game has a page stocked when it was another merchant's before.
    struct Opens
    {
        const void* const* vtable;          // [1]: the kind, 5 a message
        uint32_t to, what, level, merchant, stock;
    };
    static_assert(offsetof(Opens, stock) == 0x14);

    // Who comes after a load, or to the next town, often has the number of the last one: his pages are stocked once in every visit, whatever they hold.
    uint32_t __fastcall hookPage(void* page, void* edx, Opens* e)
    {
        const uint32_t id = g_id.load();
        if (id && e && reinterpret_cast<int(__thiscall*)(void*)>(e->vtable[1])(e) == 5 && e->to == 0x2E && e->what == 8 && e->merchant == id &&
            std::find(g_pages.begin(), g_pages.end(), page) == g_pages.end())
        {
            at<uint32_t>(page, kPageMerchant) = 0;
            e->stock = 1;
        }
        return g_origPage(page, edx, e);
    }

    enum Category : uint32_t { Weapon = 5, Ring = 8, Potion = 9, Amulet = 20, Rune = 28 };
    constexpr uint32_t kPotions[] = {5138, 5138, 5143, 5137, 5141};      // of the mentor, twice the strong one; of undead death; of concentration
    constexpr uint32_t kTypes = 0x7E60;

    uint32_t pick(uint32_t category, uint32_t quality, const cCreature* hero, bool forHero)
    {
        const uint32_t level = at<uint16_t>(const_cast<cCreature*>(hero), kLevel);
        const uint32_t upTo = level + level / 3 + 6;
        return g_pick(*g_types, category, level + static_cast<uint32_t>(rand()) % (upTo - level), level * 2 + 100, 0xF, forHero ? hero->type : 0, 0, 1, quality);
    }

    std::string g_laid;                 // for the log: what lies there

    void put(void* page, uint32_t type, uint32_t quality)
    {
        g_origAdd(page, nullptr, type, quality, 0);
        const wchar_t* const* const name = cTextResources::instance()->text(type);
        g_laid += " " + std::to_string(type) + ":" + narrow({name[0], name[1]}) + ";";
    }

    uint32_t rarePiece(uint32_t category, const cCreature* hero, bool forHero, uint32_t& quality)
    {
        for (int tries = 0; tries < 12; ++tries)
        {
            quality = 12 + static_cast<uint32_t>(rand()) % 3;       // rare, never the one above it: unique
            const uint32_t type = pick(category, quality, hero, forHero);
            const uint8_t* const record = type && type < kTypes ? *g_types + type * 0x80 : nullptr;
            // Nor a piece of a set.
            if (record && record[0x2E] == category && !record[0x23])
            {
                return type;
            }
        }
        return 0;
    }

    bool lay(void* page, uint32_t category, const cCreature* hero, bool forHero)
    {
        uint32_t quality = 0;
        const uint32_t type = rarePiece(category, hero, forHero, quality);
        if (type)
        {
            put(page, type, quality);
        }
        return type != 0;
    }

    // The runes of the hero's own arts: the game keeps them out of what it picks by chance. An art's number, and whose it is.
    std::vector<uint32_t> runes(uint32_t hero)
    {
        constexpr uint16_t kWhose[] = {0, 1153, 1151, 1152, 1150, 1155, 1154, 1154, 1159, 1158};     // Seraphim, Gladiator, Mage, Dark and Wood Elf, ...
        std::vector<uint32_t> all;
        for (uint32_t type = 1; hero < std::size(kWhose) && type < kTypes; ++type)
        {
            const uint8_t* const record = *g_types + type * 0x80;
            uint16_t art, whose, picture;
            std::memcpy(&art, record + 0x6A, 2);
            std::memcpy(&whose, record + 0x70, 2);
            std::memcpy(&picture, record + 0x08, 2);
            if (record[0x2E] == Rune && art && picture && whose == kWhose[hero])
            {
                all.push_back(type);
            }
        }
        return all;
    }

    void stock(void* page)
    {
        cObjectManager* const objects = cObjectManager::instance();
        const cCreature* const hero = objects ? objects->hero() : nullptr;
        if (!hero || !g_types.address || !*g_types)
        {
            return;
        }
        struct Share { uint32_t category; uint16_t weight, _06; };
        Share shares[kCategories];
        std::memcpy(shares, &at<uint8_t>(page, kPageCategories), sizeof(shares));
        uint32_t all = 0;
        bool rings = false;
        std::string text;
        for (const Share& s : shares)
        {
            all += s.category ? s.weight : 0;
            rings = rings || s.category == Potion || s.category == Ring;
            if (s.category)
            {
                text += " " + std::to_string(s.category) + ":" + std::to_string(s.weight);
            }
        }
        const uint32_t seed = chance(g.visit, 100 + (rings ? 1 : shares[0].category));
        if (g_seed.address)
        {
            g_seed(seed);
        }
        srand(seed);
        g_stocks = true;
        g_laid.clear();
        int laid = 0;
        if (rings)
        {
            std::vector<uint32_t> mine = runes(hero->type);
            for (int i = 0; i < 10 && !mine.empty(); ++i)
            {
                const size_t which = static_cast<size_t>(rand()) % mine.size();
                put(page, mine[which], 0);
                mine.erase(mine.begin() + static_cast<std::ptrdiff_t>(which));
                ++laid;
            }
            for (int i = 0; i < 8; ++i)
            {
                laid += lay(page, i % 2 ? Ring : Amulet, hero, true);
            }
            for (const uint32_t potion : kPotions)
            {
                put(page, potion, 0);
                ++laid;
            }
        }
        else if (all)
        {
            Things::stock(page, true);
            for (int i = 0; i < 12; ++i)
            {
                uint32_t which = static_cast<uint32_t>(rand()) % all;
                const Share* s = shares;
                while (s->category == 0 || which >= s->weight)
                {
                    which -= s->category ? s->weight : 0;
                    ++s;
                }
                laid += lay(page, s->category, hero, i % 4 != 3);
            }
        }
        g_stocks = false;
        if (g_seed.address)
        {
            g_seed(GetTickCount());
        }
        LOG("Caravan: {} things on a page of{}, for {}:{}", laid, text, hero->type, g_laid);
    }

    uint32_t __fastcall hookClear(void* page, void* edx, uint32_t all)
    {
        return his(page) && !(all & 0xFF) ? 0 : g_origClear(page, edx, all);        // nobody else buys from him, and what is sold is sold
    }

    void __fastcall hookRestock(void* page, void* edx, uint32_t count)
    {
        if (!his(page))
        {
            Things::stock(page);
            g_origRestock(page, edx, count);
        }
        else if (!(count & 0xFFFF))
        {
            g_page = page;
            g_pages.push_back(page);
            stock(page);
        }
    }

    uint32_t __fastcall hookAdd(void* page, void* edx, uint32_t type, uint32_t quality, uint32_t zero)
    {
        return his(page) && !g_stocks ? 0 : g_origAdd(page, edx, type, quality, zero);      // the potions every merchant has
    }

    bool g_raised = false;              // the last price was one of his

    uint32_t __fastcall hookPrice(void* types, void* edx, uint32_t value, uint32_t level, uint32_t trade, float factor, uint32_t more, uint32_t buys)
    {
        const uint32_t price = Things::price(value, (buys & 0xFF) != 0, g_origPrice(types, edx, value, level, trade, factor, more, buys));
        g_raised = (buys & 0xFF) && !Things::areBags(value) && his(g_page) && UiState::shown(cUI_Manager::Window::merchant);
        if (!g_raised)
        {
            return price;
        }
        return std::max(atLeast(level & 0xFFFF), static_cast<uint32_t>(std::min<uint64_t>(uint64_t{price} * kDearer, 999999999u)));
    }

    // Who trades well reads behind a price, in brackets, what the thing is worth: about what the merchants of the towns ask of him. This one asks four times as much, and
    // it looked like a price that he couldn't have (a player, 1/1/2027).
    uint32_t __fastcall hookTold(void* stats, void*, uint32_t skill, uint32_t zero)
    {
        return g_raised ? 0 : g_skill(stats, skill, zero);
    }

    const std::wstring* ourText(uint32_t number) { return number == kName ? &nameNow() : nullptr; }

    // ---- where his wagon stands

    // Nobody gets through these tiles while it is there, as if the map had it. Only in the game's memory: a savegame has nothing of the map, and tiles
    // that are loaded again are as the map has them.
    struct Under
    {
        int column = 0, row = 0;
        uint8_t was = 0;
        bool taken = false;
    };
    Under g_under[13];

    Tile* tile(int column, int row)
    {
        WorldLight::Sight s;
        return WorldLight::sight(s) && s.view ? const_cast<Tile*>(static_cast<const cWorldView*>(s.view)->tileAt(column, row)) : nullptr;
    }

    void giveBack()
    {
        for (Under& u : g_under)
        {
            Tile* const t = u.taken ? tile(u.column, u.row) : nullptr;
            if (t && t->nature == (u.was | 1))
            {
                t->nature = u.was;
            }
            u.taken = false;
        }
    }

    void take(const Place& place)
    {
        // Four long, three wide, and its shafts.
        const int column = static_cast<int>(std::floor(place.column + place.wagonColumn)), row = static_cast<int>(std::floor(place.row + place.wagonRow));
        for (int i = 0; i < 13; ++i)
        {
            Under& u = g_under[i];
            u.column = i < 12 ? column - 2 + i % 4 : column - 3;
            u.row = i < 12 ? row - 1 + i / 4 : row;
            Tile* const t = tile(u.column, u.row);
            if (t && !(t->nature & 15))
            {
                u.was = t->nature;
                u.taken = true;
                t->nature |= 1;
            }
        }
    }

    // It may not come down on the hero.
    bool inTheWay(const Place& place, const cCreature* hero)
    {
        return std::hypot(hero->x / kTile - place.column - place.wagonColumn, hero->y / kTile - place.row - place.wagonRow) < 5.0f;
    }

    // ---- when and where

    bool alone()
    {
        return g_net.address && !*reinterpret_cast<const uint8_t*>(g_net.address + 4);      // 0182EBEC: a network game
    }

    void leave(const char* why)
    {
        if (cObject* const o = him())
        {
            LeftOut::take(o);
            LOG("Caravan: he is gone ({})", why);
        }
        giveBack();
        g_id = 0;
        g.him = nullptr;
        g.visit = -1;
        g.place = nullptr;
        g.told = false;
        Happenings::clear(Happenings::Which::Caravan);
    }

    // Whether the hero has him or his wagon before the eyes. Without the light nobody knows what is on the screen: near enough, then.
    bool inSight(const Place& place, const cCreature* hero)
    {
        WorldLight::Sight s;
        if (!WorldLight::sight(s))
        {
            return std::hypot(hero->x / kTile - place.column, hero->y / kTile - place.row) < 34.0f;
        }
        const double x = 48.0 * (place.column - place.row), y = 24.0 * (place.column + place.row);
        const double left = (x - s.x) / s.zoom, top = (y - s.y) / s.zoom, reach = 260.0 / s.zoom;
        return left > -reach && top > -reach && left < Resolution::width() + reach && top < Resolution::height() + reach;
    }

    const Place* choose(int64_t visit, const cCreature* hero)
    {
        if (Config::debug.caravan)
        {
            const Place* place = &kPlaces[std::clamp(Config::debug.caravan - 1, 0, static_cast<int>(std::size(kPlaces)) - 1)];
            if (Config::debug.caravan > static_cast<int>(std::size(kPlaces)))       // where the hero is
            {
                const auto gap = [hero](const Place& p) { return std::hypot(hero->x / kTile - p.column, hero->y / kTile - p.row); };
                place = std::min_element(kPlaces, kPlaces + std::size(kPlaces), [&gap](const Place& a, const Place& b) { return gap(a) < gap(b); });
            }
            return place;
        }
        // One of the five towns nearest to the hero.
        constexpr size_t kNear = 5;
        const Place* close[kNear] = {};
        float gap[kNear];
        std::fill(gap, gap + kNear, 1e9f);
        for (const Place& p : kPlaces)
        {
            if (!p.name)
            {
                continue;
            }
            const float d = std::hypot(hero->x / kTile - p.column, hero->y / kTile - p.row);
            size_t i = kNear;
            while (i > 0 && d < gap[i - 1])
            {
                --i;
            }
            for (size_t k = kNear; k-- > i + 1;)
            {
                close[k] = close[k - 1];
                gap[k] = gap[k - 1];
            }
            if (i < kNear)
            {
                close[i] = &p;
                gap[i] = d;
            }
        }
        const Place* best = nullptr;
        uint32_t most = 0;
        for (const Place* p : close)
        {
            const uint32_t c = p ? chance(visit, p->name) | 1 : 0;
            if (c > most)
            {
                most = c;
                best = p;
            }
        }
        return best;
    }

    void tell(const Place& place)
    {
        const int l = language();
        const std::wstring town = Language::text(place.name);
        std::wstring text = wide(kCome[l]) + town;
        while (town.empty() && !text.empty() && (text.back() == L' ' || text.back() == L':' || text.back() == L'\xFF1A'))
        {
            text.pop_back();
        }
        Happenings::announce(text, kAsides[l]);
    }

    // For the panel of the quests and the maps: where he is, and how much longer. Real minutes of play; what the hour will be then tells nobody anything.
    void keepTold(const Place& place, double left)
    {
        const int minutes = std::max(static_cast<int>(std::ceil(left * kMinute / 60.0)), 1);
        if (minutes == g.left)
        {
            return;
        }
        g.left = minutes;
        Panels::Words::use(Language::ofOurs(Language::ofTheWords()));
        const std::wstring town = Language::text(place.name), says = Panels::Words::with(Panels::Word::QuestUntil, Panels::Words::span(minutes));
        Happenings::set(Happenings::Which::Caravan, {nameNow(), town.empty() ? says : town + L", " + says, true, place.column, place.row});
    }
}

bool Caravan::wanted()
{
    return GameFiles::adds(Config::render.caravan) && (Config::render.caravan > 0 || Crowd::on());
}

bool Caravan::on()
{
    return g.installed && wanted();
}

uint32_t Caravan::rare(const cCreature* hero, uint32_t& quality)
{
    if (!hero || !g_pick.address || !g_types.address || !*g_types)
    {
        return 0;
    }
    // Weapons and jewels as often as everything that is worn together: what of that there is for him, the game knows.
    constexpr uint32_t kWorn[] = {6, 13, 17, 18, 19, 21, 22, 23, 24, 25};
    for (int tries = 0; tries < 6; ++tries)
    {
        const int kind = rand() % 100;
        const uint32_t category = kind < 40 ? Weapon : kind < 50 ? Ring : kind < 60 ? Amulet : kWorn[static_cast<size_t>(rand()) % std::size(kWorn)];
        if (const uint32_t type = rarePiece(category, hero, true, quality))
        {
            return type;
        }
    }
    return 0;
}

uint32_t Caravan::finest(const cCreature* hero, uint32_t& quality, uint32_t& level)
{
    constexpr uint32_t kUnique = 15, kNever = 0x00100040, kEveryClass = 0x00C0003F, kOneOfAKind = 0x000F0000;
    constexpr uint32_t kFor[] = {Weapon, 6, Ring, 13, 17, 18, 19, Amulet, 21, 22, 23, 24, 25};
    constexpr size_t kLists = 0x563014, kRecords = 0x563000, kRecord = 0x102;
    if (!hero || !g_pick.address || !g_types.address || !*g_types)
    {
        return 0;
    }
    const uint8_t* const types = *g_types;
    const uint32_t his = std::max<uint32_t>(at<uint16_t>(const_cast<cCreature*>(hero), kLevel), 1), kind = hero->type,
        bit = kind >= 1 && kind <= 6 ? 1u << (kind - 1) : kind == 7 ? 0x20u : kind == 8 ? 0x400000u : kind == 9 ? 0x800000u : 0u;
    struct Choice
    {
        uint32_t type, level;
    };
    std::vector<Choice> all;
    uint32_t most = 0;
    for (const uint32_t category : kFor)
    {
        // What the game may let fall at all, by category (0x5C7FA0): it writes the list down when it first looks for something of the kind.
        const auto& list = *reinterpret_cast<const uint32_t* const (*)[2]>(types + kLists + category * 12);
        if (list[0] == list[1])
        {
            pick(category, kUnique, hero, true);
        }
        for (const uint32_t* type = list[0]; type && type < list[1]; ++type)
        {
            const uint32_t number = *type < kTypes ? *reinterpret_cast<const uint16_t*>(types + *type * 0x80 + 0x18) : 0xFFFFFFFF;
            const uint8_t* const records = *reinterpret_cast<const uint8_t* const*>(types + kRecords + 4);
            if (!records || number >= *reinterpret_cast<const uint32_t*>(types + kRecords))
            {
                continue;
            }
            const uint8_t* const record = records + number * kRecord;
            const uint32_t flags = *reinterpret_cast<const uint32_t*>(record + 0x84), least = record[0x99];
            const bool unique = (flags & kOneOfAKind) == kOneOfAKind;
            if ((!unique && !record[0x23]) || flags & kNever || (flags & kEveryClass && !(flags & bit)) || least > his)
            {
                continue;
            }
            // A unique thing goes up from its own level in steps, half of that or fifteen (0x5D5A03).
            const float step = std::max(static_cast<float>(least) * 0.5f, 15.0f);
            const uint32_t reaches = unique ? least + static_cast<uint32_t>(std::floor(static_cast<float>(his - least) / step) * step) : his;
            all.push_back({*type, reaches});
            most = std::max(most, reaches);
        }
    }
    std::erase_if(all, [&](const Choice& c) { return c.level + 1 + his / 10 < most; });
    if (all.empty())
    {
        return 0;
    }
    const Choice& chosen = all[static_cast<size_t>(rand()) % all.size()];
    LOG("Caravan: {} unique things and pieces of sets near level {} for a hero of kind {}, level {}: {} of {}", all.size(), most, kind, his, chosen.type, chosen.level);
    quality = kUnique;
    level = chosen.level;
    return chosen.type;
}

void Caravan::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Caravan: the game's merchants were not found in this build, he stays away");
        return;
    }
    Sig::resolve(kSeedSigs);
    if (!LeftOut::install())
    {
        LOG("Caravan: the savegames would keep him, he stays away");
        return;
    }
    LeftOut::ask(&isHis);
    bool ok = Patch::hook(g_origClear, g_clear.address, &hookClear, "cUI_Merchandise clears");
    ok = Patch::hook(g_origRestock, g_restock.address, &hookRestock, "cUI_Merchandise stocks") && ok;
    ok = Patch::hook(g_origPage, g_receive.address, &hookPage, "cUI_Merchandise::receiveEvent") && ok;
    ok = Patch::hook(g_origAdd, g_add.address, &hookAdd, "cUI_Merchandise adds") && ok;
    ok = Patch::hook(g_origPrice, g_price.address, &hookPrice, "cTypeManager's price") && ok;
    if (Sig::resolve(kToldSigs) != 0 || !Patch::redirectCall(g_told, reinterpret_cast<const void*>(&hookTold)))
    {
        LOG("Caravan: what his things are worth stays behind their prices");
    }
    ok = Texts::install() && ok;
    Texts::add(&ourText);
    g.installed = ok;
}

void Caravan::frame()
{
    if (!g.installed)
    {
        return;
    }
    const double now = seconds(), passed = std::clamp(now - g.last, 0.0, 0.25);
    g.last = now;
    cObjectManager* const objects = cObjectManager::instance();
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    if (!on() || !hero || !alone())
    {
        if (g.visit >= 0)
        {
            leave("switched off");
        }
        g.shown = 0.0f;
        return;
    }
    float minutes = 0.0f;
    int day = 0;
    if (!WorldLight::clock(minutes, day))
    {
        return;
    }
    const double clock = day * 1440.0 + minutes;
    const int64_t number = static_cast<int64_t>(std::floor(clock / kEvery));
    const double comes = number * kEvery + chance(number, 1) / 4294967296.0 * (kEvery - kStays - 60.0);
    const bool here = Config::debug.caravan || (number >= kFirst && clock >= comes && clock < comes + kStays);
    if (g_id.load() && !him())
    {
        // Another game was loaded, and he went with the world.
        giveBack();
        g_id = 0;
        g.him = nullptr;
        g.visit = -1;
        g.place = nullptr;
        g.told = false;
        g.shown = 0.0f;
    }
    const bool elsewhere = Config::debug.caravan > static_cast<int>(std::size(kPlaces)) && g.place && choose(number, hero) != g.place;
    if (g.visit >= 0 && (!here || g.visit != number || elsewhere) && !(g.place && inSight(*g.place, hero)))
    {
        leave(elsewhere ? "a test: where the hero is" : "his time is over");
        g.shown = 0.0f;
    }
    if (g.visit < 0 && here)
    {
        g.place = choose(number, hero);
        g.visit = g.place ? number : -1;
        g.since = now;
        g.seen = 0.0;
        g.told = false;
    }
    if (g.visit < 0 || !g.place)
    {
        Happenings::clear(Happenings::Which::Caravan);
        return;
    }
    if (!him())
    {
        if (inTheWay(*g.place, hero) || (inSight(*g.place, hero) && now - g.since < (Config::debug.caravan ? 2.0 : kComesInSight)))
        {
            return;
        }
        if (!create(*g.place))
        {
            LOG("Caravan: he could not be made at {:.0f} {:.0f}", g.place->column, g.place->row);
            g.visit = -1;
            g.installed = false;
            return;
        }
        LOG("Caravan: he is at {:.1f} {:.1f}, number {}", g.place->column, g.place->row, g_id.load());
        g.shown = inSight(*g.place, hero) ? 0.0f : 1.0f;
    }
    take(*g.place);
    g.shown = std::min(1.0f, g.shown + static_cast<float>(passed) / kFades);
    if (!g.told && Happenings::heard() && (g.seen += passed) > 3.0)     // not while the screen still opens
    {
        g.told = true;
        tell(*g.place);
        g.left = 0;
    }
    if (g.told)
    {
        keepTold(*g.place, comes + kStays - clock);
    }
}

std::wstring Caravan::townNear(int column, int row)
{
    const Place* best = nullptr;
    float least = 700.0f;       // tiles: farther away it says nothing of the place
    for (const Place& p : kPlaces)
    {
        const float away = std::hypot(p.column - static_cast<float>(column), p.row - static_cast<float>(row));
        if (p.name && away < least)
        {
            least = away;
            best = &p;
        }
    }
    return best ? Language::text(best->name) : std::wstring();
}

uint32_t Caravan::town()
{
    return g.visit >= 0 && g.place ? g.place->name : 0;
}

const std::wstring* Caravan::trades()
{
    return his(g_page) ? &nameNow() : nullptr;
}

void Caravan::only(double column, double row, int kind)
{
    g_only = {48.0 * (column - row), 24.0 * (column + row), 1.0f, kind};
    g_onlyThere = true;
}

bool Caravan::stranger(Stranger& out)
{
    const auto across = [](double column, double row) { return 48.0 * (column - row); };
    const auto down = [](double column, double row) { return 24.0 * (column + row); };
    if (g_onlyThere)
    {
        const double column = kPlaces[0].wagonColumn, row = kPlaces[0].wagonRow;
        out = {1, nullptr, g_only.x - across(column, row), g_only.y - down(column, row), 1.0f, false, 0.0, 0.0};
        return true;
    }
    const cObject* const o = g_id.load() ? him() : nullptr;
    if (!o)
    {
        return false;
    }
    out = {o->id, o, across(o->x / kTile, o->y / kTile), down(o->x / kTile, o->y / kTile), g.shown, false, 0.0, 0.0};
    if (const cCreature* const hero = cObjectManager::instance()->hero())
    {
        out.hero = true;
        out.heroX = across(hero->x / kTile, hero->y / kTile);
        out.heroY = down(hero->x / kTile, hero->y / kTile);
    }
    return true;
}

bool Caravan::wagon(Wagon& out)
{
    if (g_onlyThere)
    {
        out = g_only;
        return true;
    }
    if (g.visit < 0 || !g.place || !g_id.load())
    {
        return false;
    }
    const double column = g.place->column + g.place->wagonColumn, row = g.place->row + g.place->wagonRow;
    out = {48.0 * (column - row), 24.0 * (column + row), g.shown, g.place->kind};
    return true;
}
