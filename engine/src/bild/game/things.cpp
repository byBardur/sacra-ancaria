// What fishing puts into the game (things.h).
#include "pch.h"
#include "game/things.h"
#include "engine/sacred_addr.h"
#include "fmt.h"
#include "game/fishing.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/saddlebags.h"
#include "game/steeds.h"
#include "game/texts.h"
#include "log.h"
#include "patch.h"
#include "render/sounds.h"
#include "render/world_light.h"
#include "sacred/mouse.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

std::wstring (*Things::g_rodSays)() = nullptr;

namespace
{
    using namespace Sacred;
    using namespace Things;

    constexpr int kLanguages = 11;
    // The game's types they are made of: bars, a head, a scale, a lock of hair, that no script and no chest of the game's hands out. Most take two cells by two. The
    // rod and the bags share theirs with others: which they are is the number of their name.
    constexpr uint32_t kTypes[kKinds] = {5121, 5122, 5123, 5124, 5125, 5127, 5128, 5129, 5130, 5131, 6000, 6003, 6004, 6018, 6007, 6006, 1876, 6007, 6007, 6007, 6007, 6007};
    constexpr uint32_t kTexts = 9590;                   // the numbers of their names, Texts::kFirst and on
    static_assert(kTexts >= Texts::kFirst && kTexts + kKinds <= Texts::kEnd);
    // What the game's rule makes a price of: a fish is worth what a strong potion is, and what hung on the hook instead of one nothing. The gold has a price of its
    // own (price below): these are as near to it as the rule comes, should somebody sell it without us, and no other thing is worth just so much.
    constexpr uint32_t kFishWorth = 300, kNothing = 1, kRodWorth = 400;
    // What a nugget brings: to a hero below that level less, in proportion. At level 3 an hour at the water made him richer than an hour of fighting, twice over.
    constexpr uint32_t kGold[] = {30011, 75011, 150011}, kGives[] = {3000, 7500, 15000}, kGivesAll = 30;
    constexpr uint32_t kBags[kGrades] = {1513, 6013, 20013, 50013, 120013}, kBagsCost[kGrades] = {800, 3000, 10000, 26000, 60000};    // a merchant gives a fifth
    constexpr double kLasts = 72.0;                     // of the game's minutes: three of ours
    constexpr float kHeals = 0.005f;                    // of his health, a second
    constexpr uint32_t kGulp = 7001;                    // sound.pak

    // cObject, beyond what sacred/object.h knows, and a creature's values.
    constexpr size_t kNameText = 0x3C, kFor = 0x11C, kWorth = 0x120, kStats = 0x3A8;
    // A container: its cells, and the places where a hero has what he holds, two of them each, the right hand's first.
    constexpr size_t kContainer = 0x1180, kCells = 0x18, kCell = 12, kHands = 0xC18, kHandsEach = 0x18, kHandsNow = 0xD58, kColumns = 0x115C, kRows = 0x115E;
    // cUI_Merchandise (game/caravan.cpp).
    constexpr size_t kPageCategories = 0x3F0, kPageContainer = 0x154;
    constexpr int kCategories = 16;
    constexpr uint32_t kWeapons = 5;

    constexpr const char* kNames[kLanguages][kKinds] = {
        {"Brook Trout", "Mirror Carp", "Pike", "Catfish", "Eel", "Mackerel", "Cod", "Gilthead Bream", "Scorpionfish", "Ray", "Worn Boot", "Rusty Belt", "Broken Glasses",
            "Gold Nugget, 2 g", "Gold Nugget, 5 g", "Gold Nugget, 10 g", "Fishing Rod",
            "Patched Sacks", "Leather Saddlebags", "Ironbound Saddlebags", "Noble Saddlebags", "Dragonhide Saddlebags"},
        {"Trota di Torrente", "Carpa a Specchi", "Luccio", "Pesce Gatto", "Anguilla", "Sgombro", "Merluzzo", "Orata", "Scorfano", "Razza", "Scarpone Usato", "Cintura Arruginita",
            "Occhiali Rotti", "Pepita d'Oro da 2 g", "Pepita d'Oro da 5 g", "Pepita d'Oro da 10 g", "Canna da Pesca",
            "Bisacce Rattoppate", "Borse da Sella in Cuoio", "Borse da Sella Ferrate", "Borse da Sella Nobiliari", "Borse da Sella di Drago"},
        {"Bachforelle", "Spiegelkarpfen", "Hecht", "Wels", "Aal", "Makrele", "Dorsch", "Goldbrasse", "Drachenkopf", "Rochen", "Ausgetretener Stiefel", "Rostiger Gürtel",
            "Zerbrochene Brille", "Goldnugget, 2 g", "Goldnugget, 5 g", "Goldnugget, 10 g", "Angelrute",
            "Geflickte Säcke", "Lederne Satteltaschen", "Beschlagene Satteltaschen", "Edle Satteltaschen", "Satteltaschen aus Drachenhaut"},
        {"Truite de rivière", "Carpe miroir", "Brochet", "Poisson-chat", "Anguille", "Maquereau", "Morue", "Daurade", "Rascasse", "Raie", "Botte usée", "Ceinture rouillée",
            "Lunettes cassées", "Pépite d'or de 2 g", "Pépite d'or de 5 g", "Pépite d'or de 10 g", "Canne à pêche",
            "Sacs rapiécés", "Sacoches de selle en cuir", "Sacoches de selle ferrées", "Sacoches de selle nobles", "Sacoches en peau de dragon"},
        {"Trucha de río", "Carpa de espejos", "Lucio", "Pez gato", "Anguila", "Caballa", "Bacalao", "Dorada", "Cabracho", "Raya", "Bota usada", "Cinturón oxidado",
            "Gafas rotas", "Pepita de oro de 2 g", "Pepita de oro de 5 g", "Pepita de oro de 10 g", "Caña de pescar",
            "Sacos remendados", "Alforjas de cuero", "Alforjas reforzadas", "Alforjas nobles", "Alforjas de piel de dragón"},
        {"Pstrąg potokowy", "Karp królewski", "Szczupak", "Sum", "Węgorz", "Makrela", "Dorsz", "Dorada", "Skorpena", "Płaszczka", "Znoszony but", "Zardzewiały pas",
            "Stłuczone okulary", "Samorodek złota, 2 g", "Samorodek złota, 5 g", "Samorodek złota, 10 g", "Wędka",
            "Łatane worki", "Skórzane sakwy", "Okute sakwy", "Szlacheckie sakwy", "Sakwy ze smoczej skóry"},
        {"Sebes pisztráng", "Tükörponty", "Csuka", "Harcsa", "Angolna", "Makréla", "Tőkehal", "Aranydurbincs", "Skorpióhal", "Rája", "Viseltes bakancs", "Rozsdás öv",
            "Törött szemüveg", "Aranyrög, 2 g", "Aranyrög, 5 g", "Aranyrög, 10 g", "Horgászbot",
            "Foltozott zsákok", "Bőr nyeregtáskák", "Vasalt nyeregtáskák", "Nemesi nyeregtáskák", "Sárkánybőr nyeregtáskák"},
        {"Ручьевая форель", "Зеркальный карп", "Щука", "Сом", "Угорь", "Скумбрия", "Треска", "Дорада", "Скорпена", "Скат", "Поношенный сапог", "Ржавый пояс", "Разбитые очки",
            "Золотой самородок, 2 г", "Золотой самородок, 5 г", "Золотой самородок, 10 г", "Удочка",
            "Залатанные мешки", "Кожаные седельные сумки", "Окованные седельные сумки", "Дворянские седельные сумки", "Сумки из драконьей кожи"},
        {"Pstruh potoční", "Kapr lysec", "Štika", "Sumec", "Úhoř", "Makrela", "Treska", "Pražma zlatá", "Ropušnice", "Rejnok", "Obnošená bota", "Zrezivělý opasek",
            "Rozbité brýle", "Zlatý valoun, 2 g", "Zlatý valoun, 5 g", "Zlatý valoun, 10 g", "Rybářský prut",
            "Záplatované vaky", "Kožené sedlové brašny", "Okované sedlové brašny", "Šlechtické sedlové brašny", "Brašny z dračí kůže"},
        {"Truta do ribeiro", "Carpa-espelho", "Lúcio", "Peixe-gato", "Enguia", "Cavala", "Bacalhau", "Dourada", "Rascasso", "Raia", "Bota usada", "Cinto enferrujado",
            "Óculos partidos", "Pepita de ouro de 2 g", "Pepita de ouro de 5 g", "Pepita de ouro de 10 g", "Cana de pesca",
            "Sacos remendados", "Alforges de couro", "Alforges reforçados", "Alforges nobres", "Alforges de pele de dragão"},
        {"カワマス", "カガミゴイ", "カワカマス", "ナマズ", "ウナギ", "サバ", "タラ", "タイ", "カサゴ", "エイ", "履き古した靴", "錆びたベルト", "壊れた眼鏡", "金塊(2グラム)", "金塊(5グラム)",
            "金塊(10グラム)", "釣り竿",
            "つぎはぎの袋", "革の鞍袋", "鉄張りの鞍袋", "貴族の鞍袋", "竜皮の鞍袋"},
    };
    // What a fish does for whoever eats it, and below that how and for how long.
    constexpr const char* kDoes[kLanguages][kFish + 1] = {
        {"Your health grows back", "+20% armour", "+15% damage", "+40% resistance to poison", "+15 attack speed", "+15 walking speed", "Combat arts and spells recover 20% faster",
            "+15 speed of the arts", "+40% resistance to fire", "+20% to all resistances", "Right-click to eat it: it lasts for 3 minutes, one fish at a time."},
        {"La vita ricresce da sola", "+20% armatura", "+15% danno", "+40% resistenza al veleno", "+15 velocità d'attacco", "+15 velocità di corsa",
            "Arti e magie si ricaricano il 20% più in fretta", "+15 velocità delle arti", "+40% resistenza al fuoco", "+20% a tutte le resistenze",
            "Clic destro per mangiarlo: dura 3 minuti, un pesce alla volta."},
        {"Die Gesundheit wächst nach", "+20% Rüstung", "+15% Schaden", "+40% Widerstand gegen Gift", "+15 Angriffsgeschwindigkeit", "+15 Laufgeschwindigkeit",
            "Künste und Zauber regenerieren 20% schneller", "+15 Geschwindigkeit der Künste", "+40% Widerstand gegen Feuer", "+20% auf alle Widerstände",
            "Rechtsklick zum Essen: wirkt 3 Minuten, immer nur ein Fisch."},
        {"La vie se régénère", "+20% d'armure", "+15% de dégâts", "+40% de résistance au poison", "+15 en vitesse d'attaque", "+15 en vitesse de course",
            "Arts et sorts se rechargent 20% plus vite", "+15 en vitesse des arts", "+40% de résistance au feu", "+20% à toutes les résistances",
            "Clic droit pour le manger : l'effet dure 3 minutes, un poisson à la fois."},
        {"La vida se regenera", "+20% de armadura", "+15% de daño", "+40% de resistencia al veneno", "+15 de velocidad de ataque", "+15 de velocidad al correr",
            "Las artes y los hechizos se recargan un 20% antes", "+15 de velocidad de las artes", "+40% de resistencia al fuego", "+20% a todas las resistencias",
            "Clic derecho para comerlo: dura 3 minutos, un pez a la vez."},
        {"Zdrowie samo się odnawia", "+20% pancerza", "+15% obrażeń", "+40% odporności na truciznę", "+15 szybkości ataku", "+15 szybkości biegu",
            "Sztuki i zaklęcia odnawiają się o 20% szybciej", "+15 szybkości sztuk", "+40% odporności na ogień", "+20% wszystkich odporności",
            "Kliknij prawym przyciskiem, aby zjeść: działa 3 minuty, jedna ryba naraz."},
        {"Az életerőd magától visszatér", "+20% páncél", "+15% sebzés", "+40% méregellenállás", "+15 támadási sebesség", "+15 futási sebesség",
            "A művészetek és varázslatok 20%-kal gyorsabban töltődnek", "+15 a művészetek sebessége", "+40% tűzellenállás", "+20% minden ellenállás",
            "Jobb kattintással eheted meg: 3 percig hat, egyszerre csak egy hal."},
        {"Здоровье восстанавливается само", "+20% к броне", "+15% к урону", "+40% к защите от яда", "+15 к скорости атаки", "+15 к скорости бега",
            "Приёмы и заклинания восстанавливаются на 20% быстрее", "+15 к скорости приёмов", "+40% к защите от огня", "+20% ко всем видам защиты",
            "Щёлкните правой кнопкой, чтобы съесть: действует 3 минуты, одна рыба за раз."},
        {"Zdraví se samo obnovuje", "+20% zbroje", "+15% poškození", "+40% odolnosti proti jedu", "+15 rychlosti útoku", "+15 rychlosti běhu",
            "Umění a kouzla se obnovují o 20% rychleji", "+15 rychlosti umění", "+40% odolnosti proti ohni", "+20% ke všem odolnostem",
            "Sníte ji pravým tlačítkem: účinkuje 3 minuty, vždy jen jedna ryba."},
        {"A vida regenera-se", "+20% de armadura", "+15% de dano", "+40% de resistência ao veneno", "+15 de velocidade de ataque", "+15 de velocidade a correr",
            "As artes e os feitiços recarregam 20% mais depressa", "+15 de velocidade das artes", "+40% de resistência ao fogo", "+20% a todas as resistências",
            "Clique direito para o comer: dura 3 minutos, um peixe de cada vez."},
        {"体力が少しずつ回復する", "防具 +20%", "ダメージ +15%", "毒への耐性 +40%", "攻撃速度 +15", "移動速度 +15", "コンバットアーツと魔法の回復が20%速くなる", "アーツの速度 +15", "炎への耐性 +40%",
            "すべての耐性 +20%", "右クリックで食べる。効果は3分間、一度に一匹だけ。"},
    };
    constexpr const char* kUse[kLanguages] = {
        "With the rod in your hand, click on water close by: a river, a lake, the sea.",
        "Con la canna in mano, clicca sull'acqua vicina: un fiume, un lago, il mare.",
        "Mit der Rute in der Hand auf nahes Wasser klicken: Fluss, See oder Meer.",
        "La canne en main, cliquez sur l'eau toute proche : rivière, lac ou mer.",
        "Con la caña en la mano, haz clic en el agua cercana: un río, un lago, el mar.",
        "Z wędką w ręku kliknij pobliską wodę: rzekę, jezioro lub morze.",
        "A bottal a kezedben kattints a közeli vízre: folyóra, tóra vagy tengerre.",
        "С удочкой в руке щёлкните по воде рядом: река, озеро или море.",
        "S prutem v ruce klikněte na vodu poblíž: řeku, jezero nebo moře.",
        "Com a cana na mão, clique na água por perto: um rio, um lago, o mar.",
        "釣り竿を手に持ち、近くの水面（川、湖、海）をクリックする。",
    };

    enum BagsSay { Room, RoomFrom, PutOn, kBagsSays };
    constexpr const char* kSaddle[kLanguages][kBagsSays] = {
        {"%1 slots on your mount", "%1 to %2 slots: the rarer the mount, the more", "Right-click with your mount nearby: it will carry them, and what you put in stays with it."},
        {"%1 caselle sulla tua cavalcatura", "Da %1 a %2 caselle: più è rara la cavalcatura, più ce ne stanno",
            "Clic destro con la cavalcatura vicina: le porta lei, e quello che ci metti resta con lei."},
        {"%1 Felder Platz auf deinem Reittier", "%1 bis %2 Felder Platz, je seltener das Reittier, desto mehr",
            "Rechtsklick, wenn dein Reittier in der Nähe ist: Es trägt sie, und was du hineinlegst, bleibt bei ihm."},
        {"%1 cases sur ta monture", "De %1 à %2 cases : plus la monture est rare, plus il y en a", "Clic droit près de ta monture : elle les porte, et ce que tu y mets reste avec elle."},
        {"%1 casillas en tu montura", "De %1 a %2 casillas: cuanto más rara la montura, más caben", "Clic derecho cerca de tu montura: ella las lleva, y lo que metas se queda con ella."},
        {"Pól na twoim wierzchowcu: %1", "Od %1 do %2 pól: im rzadszy wierzchowiec, tym więcej", "Kliknij prawym przyciskiem przy wierzchowcu: poniesie je, a zawartość zostanie przy nim."},
        {"%1 mező a hátasodon", "%1–%2 mező: minél ritkább a hátas, annál több", "Jobb kattintás a hátasod közelében: ő viszi, és amit beleteszel, nála marad."},
        {"Ячеек на твоём скакуне: %1", "От %1 до %2 ячеек: чем реже скакун, тем больше", "Правый щелчок рядом со скакуном: он их понесёт, а всё сложенное останется при нём."},
        {"Políček na tvém zvířeti: %1", "%1 až %2 políček: čím vzácnější zvíře, tím víc", "Klikni pravým tlačítkem poblíž zvířete: ponese je a obsah zůstane u něj."},
        {"%1 casas na tua montada", "De %1 a %2 casas: quanto mais rara a montada, mais cabem", "Clique direito perto da montada: ela leva-os, e o que lá puseres fica com ela."},
        {"乗騎に%1マス分入る", "%1～%2マス。乗騎が珍しいほど多く入る", "乗騎の近くで右クリックすると載せられる。中身は乗騎とともに残る。"},
    };

    struct Letters { uint16_t *first, *last, *end; };       // the game's text while it is being made
    using Label = uint32_t(__fastcall*)(cObject* self, void* edx, Letters* out, void* record, uint32_t a, uint32_t parts);

    Global<uint8_t*> g_containers{};                                                            // 0x1180 bytes each
    Thiscall<void(void* types, uint32_t type, uint16_t* w, uint16_t* h)> g_size{};
    Thiscall<uint32_t(uint8_t* pack, uint32_t w, uint32_t h, uint16_t* cell, uint32_t)> g_room{};
    Thiscall<uint32_t(uint8_t* pack, uint32_t cell, uint32_t id, uint32_t w, uint32_t h, uint32_t)> g_lay{};
    Thiscall<uint32_t(uint8_t* pack, uint32_t id, uint32_t)> g_take{};
    Thiscall<uint32_t(void* objects, uint32_t type, uint32_t, uint32_t, uint32_t)> g_make{};    // its id
    Thiscall<void(void* objects, uint32_t id, uint32_t, uint32_t, uint32_t)> g_destroy{};
    Thiscall<uint32_t(cCreature* who, uint32_t id)> g_use{};                                    // a click with the right button on something in the backpack
    Thiscall<uint32_t(uint8_t* stats, uint32_t, uint32_t)> g_reckon{};                          // cStats: all of a creature's values anew
    Thiscall<void(Letters* text, const uint16_t* first, const uint16_t* last, uint32_t)> g_append{};
    Global<uint8_t*> g_typeManager{};
    Thiscall<uint32_t(cObject*, Letters*, void*, uint32_t, uint32_t)> g_specialLabel{};         // of what is neither worn nor drunk: bars, heads, scales, runes
    Thiscall<uint32_t(cObject*, Letters*, void*, uint32_t, uint32_t)> g_weaponLabel{};

    const Sig::Entry kSigs[] = {
        {"the containers", "64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 65", 9, Sig::Take::Abs32, &g_containers},                                       // 00AD4448
        {"a type's cells", "8B 44 24 04 53 56 3D 60 7E 00 00 57 7D 36", 0, Sig::Take::Match, &g_size},                                                      // 00428D60
        {"a container's room", "8A 44 24 10 53 55 56 57 8B F9", 0, Sig::Take::Match, &g_room},                                                              // 005DABA0
        {"a container takes in", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 78 53 8B 9C 24 94 00 00 00", 0, Sig::Take::Match, &g_lay},   // 005D9F00
        {"a container gives", "83 EC 08 53 55 56 57 8B F9 33 D2", 0, Sig::Take::Match, &g_take},                                                            // 005DA630
        {"cObjectManager makes", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC BC 00 00 00", 0, Sig::Take::Match, &g_make},         // 005FB530
        {"cObjectManager destroys", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 A0 ?? ?? ?? ?? 64 89 25 00 00 00 00 81 EC 88 00 00 00 53 33 DB 55", 0, Sig::Take::Match,
            &g_destroy},                                                                                                                                    // 005FBDB0
        {"cCreature uses", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 48 53 8B 5C 24 5C", 0, Sig::Take::Match, &g_use},          // 0054AA80
        {"cStats reckons", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 28 02 00 00", 0, Sig::Take::Match, &g_reckon},             // 005796A0
        {"a text grows", "55 8B EC 6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 0C 8B 45 0C", 0, Sig::Take::Match, &g_append},      // 004D2BA0
        {"g_pTypeManager", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_typeManager},                                         // 00AAB5E4
        {"a special thing's label", "6A FF 64 A1 00 00 00 00 68 ?? ?? ?? ?? 50 B8 30 10 00 00 64 89 25 00 00 00 00 E8 ?? ?? ?? ?? 53 55 56 8B F1 57 B9 00 04 00 00 33 C0", 0, Sig::Take::Match,
            &g_specialLabel},                                                                                                                               // 005CC780
        {"a weapon's label", "6A FF 64 A1 00 00 00 00 68 ?? ?? ?? ?? 50 B8 3C 10 00 00 64 89 25 00 00 00 00 E8 ?? ?? ?? ?? 53 55 56 57 8B E9", 0, Sig::Take::Match,
            &g_weaponLabel},                                                                                                                                // 005CED90
    };

    struct
    {
        bool installed = false;
        std::array<std::array<std::wstring, kKinds>, kLanguages> names;
        cCreature* hero = nullptr;
        int kind = -1;                                  // the fish that does him good
        double until = 0.0;                             // the game's minutes
        double clock = 0.0;
        float owes = 0.0f;                              // health, less than one
        ULONGLONG frame = 0;
        uint32_t frames = 0;
    } g;

    template <class T>
    T& at(void* object, size_t offset)
    {
        return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
    }
    template <class T>
    const T& at(const void* object, size_t offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    cObject* object(uint32_t id)
    {
        cObjectManager* const objects = cObjectManager::instance();
        return objects && id ? objects->object(id) : nullptr;
    }

    // The hero's is the one with his number.
    uint8_t* pack()
    {
        return g.hero && g.hero->id < 32 && *g_containers ? *g_containers + g.hero->id * kContainer : nullptr;
    }

    uint32_t worth(int kind) { return kind < kFish ? kFishWorth : kind < Nugget ? kNothing : gradeOf(kind) ? kBags[gradeOf(kind) - 1] : kind == Rod ? kRodWorth : kGold[kind - Nugget]; }

    // Of the staff it was made from the rod has the shape alone: it hurts nobody much, and adds nothing to who holds it. For anybody, of any level.
    void plain(cObject* rod)
    {
        // The record of a thing (at +0x118, 0x82 bytes): a byte each for the level, strength, dexterity, charisma and endurance it asks for (ENG 005C64C3; the staff's
        // third level kept the rod from heroes of the first two); a word each for the least of the four kinds of damage and for the most; what it adds, its kinds and
        // its values.
        constexpr size_t kRecord = 0x118, kAsks = 0x14, kAsksFor = 5, kLevel = 0x19, kLeast = 0x1C, kMost = 0x24, kMore = 0x2C, kAdds = 0x48, kEnd = 0x80, kFirst = 0x100, kLast = 0x104;
        uint8_t* const record = &at<uint8_t>(rod, kRecord);
        at<uint32_t>(rod, kFor) = 0;
        at<uint32_t>(rod, kWorth) = kRodWorth;
        std::memset(record + kAsks, 0, kAsksFor);
        record[kLevel] = 1;
        std::memset(record + kLeast, 0, kMore + 4 - kLeast);
        at<uint16_t>(record, kLeast) = 1;
        at<uint16_t>(record, kMost) = 2;
        std::memset(record + kAdds, 0, kEnd - kAdds);
        at<uint8_t*>(rod, kLast) = at<uint8_t*>(rod, kFirst);
    }

    // A savegame has neither whom the rod is for nor, for all we know, what our things are worth.
    void adopt(cObject* thing)
    {
        const int kind = kindOf(thing);
        if (kind == Rod)
        {
            plain(thing);
        }
        else if (kind >= 0)
        {
            at<uint32_t>(thing, kWorth) = worth(kind);
        }
    }

    // Into a container that has room for it. Its number; 0: none is made.
    uint32_t lay(uint8_t* container, int kind)
    {
        uint16_t w = 0, h = 0, cell = 0;
        g_size(*g_typeManager, kTypes[kind], &w, &h);
        if (!w || !h || !(g_room(container, w, h, &cell, 0) & 0xFF))
        {
            return 0;
        }
        const uint32_t id = g_make(cObjectManager::instance(), kTypes[kind], 0, 0, 0);
        cObject* const thing = object(id);
        if (!thing)
        {
            return 0;
        }
        if (kind >= Rod)
        {
            at<uint32_t>(thing, kNameText) = kTexts + static_cast<uint32_t>(kind);
            if (kind == Rod && Config::debug.fish > 0)
            {
                const auto hex = [](const uint8_t* p, size_t n) {
                    std::string s;
                    for (size_t i = 0; i < n; ++i)
                    {
                        s += (i % 4 ? "" : " ") + Fmt::format("{:02X}", p[i]);
                    }
                    return s;
                };
                const uint8_t* const first = at<uint8_t*>(thing, 0x100);
                const size_t n = (at<uint8_t*>(thing, 0x104) - first) / 0x82;
                LOG("Things: a rod: {} entries, record{}", n, hex(&at<uint8_t>(thing, 0x118), 0x82));
                std::string cells;
                for (const uint32_t type : kTypes)
                {
                    uint16_t cw = 0, ch = 0;
                    g_size(*g_typeManager, type, &cw, &ch);
                    cells += Fmt::format(" {}:{}x{}", type, cw, ch);
                }
                LOG("Things: cells{}", cells);
                for (size_t i = 0; i < std::min<size_t>(n, 4); ++i)
                {
                    LOG("Things: entry {}{}", i, hex(first + i * 0x82, 0x82));
                }
                LOG("Things: and as a weapon{}", hex(&at<uint8_t>(thing, 0x19C), 0x30));
            }
        }
        g_lay(container, cell, id, w, h, 1);
        adopt(thing);
        return id;
    }

    const std::wstring* ourText(uint32_t number)
    {
        return g.installed && number >= kTexts && number < kTexts + kKinds ? &g.names[static_cast<size_t>(language())][number - kTexts] : nullptr;
    }

    uint32_t instead(uint32_t number)
    {
        const int kind = g.installed ? of(number) : -1;
        return kind < 0 ? number : kTexts + static_cast<uint32_t>(kind);
    }

    // ---- what a label says of them

    void say(Letters* out, const std::wstring& line)
    {
        // The text ends with its line or without.
        std::wstring s = out->last > out->first && out->last[-1] != L'\n' ? L"\n" + line : line;
        g_append(out, reinterpret_cast<const uint16_t*>(s.data()), reinterpret_cast<const uint16_t*>(s.data() + s.size()), 0);
    }

    constexpr uint32_t kWhole = 2;                      // of `parts`: with its name, so all of it

    Label g_origSpecial = nullptr, g_origWeapon = nullptr;

    // The game writes the name of a bar in white: that of the bags has the colour of its grade, as the names of armour have.
    void paintName(Letters* out, const std::wstring& name, const wchar_t (&color)[9])
    {
        const std::wstring_view all(reinterpret_cast<const wchar_t*>(out->first), static_cast<size_t>(out->last - out->first));
        const size_t at = all.find(name);
        const size_t code = at == std::wstring_view::npos ? at : all.rfind(L"\\c", at);
        if (code != std::wstring_view::npos && code + 10 <= at && at - code < 16)
        {
            std::memcpy(out->first + code + 2, color, 8 * sizeof(wchar_t));
        }
    }

    uint32_t __fastcall hookSpecial(cObject* self, void* edx, Letters* out, void* record, uint32_t a, uint32_t parts)
    {
        const int kind = kindOf(self), grade = gradeOf(kind);
        if (kind >= 0)
        {
            adopt(self);
        }
        const uint32_t result = g_origSpecial(self, edx, out, record, a, parts);
        if (kind >= 0 && kind < kFish && parts & kWhole)
        {
            const auto& says = kDoes[language()];
            // What it is good for in the blue the game gives a bonus, how to eat it like the rest.
            say(out, L"\\cff80a0ff" + Happenings::wide(says[kind]) + L"\\cffffffff");
            say(out, Happenings::wide(says[kFish]));
        }
        if (grade && parts & kWhole)
        {
            constexpr wchar_t kColors[kGrades][9] = {L"ffffffff", L"ff8fc7e8", L"fff0e45a", L"fff0a050", L"ff8fd07a"};
            const auto& says = kSaddle[language()];
            paintName(out, name(kind), kColors[grade - 1]);
            Steeds::Steed steed;
            const std::string room = Steeds::his(steed) ? Happenings::filled(says[Room], {std::to_string(Saddlebags::cells(grade, steed.rank))}) :
                Happenings::filled(says[RoomFrom], {std::to_string(Saddlebags::cells(grade, 0)), std::to_string(Saddlebags::cells(grade, Steeds::kRanks - 1))});
            say(out, L"\\cff80a0ff" + Happenings::wide(room.c_str()) + L"\\cffffffff");
            say(out, Happenings::wide(says[PutOn]));
        }
        return result;
    }

    uint32_t __fastcall hookWeapon(cObject* self, void* edx, Letters* out, void* record, uint32_t a, uint32_t parts)
    {
        const bool rod = isRod(self);
        if (rod)
        {
            adopt(self);
        }
        const uint32_t result = g_origWeapon(self, edx, out, record, a, parts);
        if (rod && parts & kWhole)
        {
            // Where nobody fishes the rod says nothing of water.
            if (const std::wstring line = g_rodSays ? g_rodSays() : std::wstring(); !line.empty())
            {
                say(out, line);
                say(out, Happenings::wide(kUse[language()]));
            }
        }
        return result;
    }

    // ---- what they are good for

    decltype(g_use)::Ptr g_origUse = nullptr;
    decltype(g_reckon)::Ptr g_origReckon = nullptr;

    // What the fish adds to what the game has just reckoned from everything he wears, knows and drank.
    void good(uint8_t* stats, int kind)
    {
        const auto times = [&](size_t offset, float by) { at<float>(stats, offset) *= by; };
        const auto faster = [&](size_t offset, int by) { at<int16_t>(stats, offset) = static_cast<int16_t>(at<int16_t>(stats, offset) + by); };
        constexpr size_t kAttackSpeed = 0x3C, kArtSpeed = 0x3E, kWalk = 0x40, kPhysical = 0x66, kFire = 0x6A, kMagic = 0x6E, kPoison = 0x72, kLeast = 0x76, kMost = 0x86,
            kArmour = 0xEA, kArts = 0xEE, kSpells = 0xF2;
        switch (kind)
        {
        case Carp: times(kArmour, 1.2f); break;
        case Pike:
            for (size_t i = 0; i < 4; ++i)
            {
                times(kLeast + 4 * i, 1.15f);
                times(kMost + 4 * i, 1.15f);
            }
            break;
        case Catfish: times(kPoison, 1.4f); break;
        case Eel: faster(kAttackSpeed, 15); break;
        case Mackerel: faster(kWalk, 15); break;
        case Cod:
            times(kArts, 1.2f);
            times(kSpells, 1.2f);
            break;
        case Bream: faster(kArtSpeed, 15); break;
        case Scorpionfish: times(kFire, 1.4f); break;
        case Ray:
            for (const size_t each : {kPhysical, kFire, kMagic, kPoison})
            {
                times(each, 1.2f);
            }
            break;
        default: break;
        }
    }

    void told(const uint8_t* stats, const char* when)
    {
        if (!Config::debug.uiTrace)
        {
            return;
        }
        std::string floats, shorts;
        for (size_t offset = 0x66; offset <= 0xF2; offset += 4)
        {
            floats += Fmt::format(" {:x}:{:.2f}", offset, at<float>(stats, offset));
        }
        for (size_t offset = 0x30; offset <= 0x44; offset += 2)
        {
            shorts += Fmt::format(" {:x}:{}", offset, at<int16_t>(stats, offset));
        }
        LOG("Things: his values {}:{};{}", when, shorts, floats);
    }

    uint32_t __fastcall hookReckon(uint8_t* stats, void* edx, uint32_t a, uint32_t b)
    {
        const uint32_t result = g_origReckon(stats, edx, a, b);
        if (g.kind >= 0 && g.hero && stats == reinterpret_cast<const uint8_t*>(g.hero) + kStats)
        {
            good(stats, g.kind);
        }
        Steeds::reckoned(stats);
        return result;
    }

    void reckon()
    {
        if (g.hero)
        {
            uint8_t* const stats = reinterpret_cast<uint8_t*>(g.hero) + kStats;
            g_reckon(stats, 0, 1);
            told(stats, "now");
        }
    }

    uint32_t __fastcall hookUse(cCreature* who, void* edx, uint32_t id)
    {
        const cObject* const thing = who && who == g.hero ? object(id) : nullptr;
        const int kind = kindOf(thing);
        if (const int grade = gradeOf(kind); grade && who->health > 0 && pack())
        {
            return Saddlebags::use(id, grade) ? 1 : 0;
        }
        if (kind < 0 || kind >= kFish || who->health <= 0 || !pack())
        {
            return g_origUse(who, edx, id);
        }
        told(reinterpret_cast<const uint8_t*>(who) + kStats, "before");
        g.kind = kind;
        g.until = g.clock + kLasts;
        g.owes = 0.0f;
        reckon();
        remove(id);
        Sounds::play(kGulp, 1.0f, 0.8f);
        LOG("Things: he ate {}", kNames[0][kind]);
        return 1;
    }
}

bool Things::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Things: something of the game was not found in this build: nobody fishes");
        return false;
    }
    for (int l = 0; l < kLanguages; ++l)
    {
        for (int k = 0; k < kKinds; ++k)
        {
            g.names[static_cast<size_t>(l)][static_cast<size_t>(k)] = Happenings::wide(kNames[l][k]);
        }
    }
    Patch::begin();
    bool ok = Texts::install();
    ok = Patch::hook(g_origSpecial, g_specialLabel.address, &hookSpecial, "a special thing's label") && ok;
    ok = Patch::hook(g_origWeapon, g_weaponLabel.address, &hookWeapon, "a weapon's label") && ok;
    ok = Patch::hook(g_origUse, g_use.address, &hookUse, "cCreature uses") && ok;
    ok = Patch::hook(g_origReckon, g_reckon.address, &hookReckon, "cStats reckons") && ok;
    g.installed = Patch::commit() && ok;
    if (!g.installed)
    {
        LOG("Things: the game can't be told of them: nobody fishes");
        return false;
    }
    Texts::add(&ourText);
    Texts::add(&instead);
    return true;
}

void Things::anew(uint8_t* stats)
{
    if (g.installed)
    {
        g_reckon(stats, 0, 1);
    }
}

int Things::of(uint32_t type)
{
    if (type < 5121 || type > 6018)
    {
        return -1;
    }
    const auto* const found = std::find(std::begin(kTypes), std::begin(kTypes) + Rod, type);
    return found == std::begin(kTypes) + Rod ? -1 : static_cast<int>(found - std::begin(kTypes));
}

bool Things::isRod(const cObject* thing)
{
    return kindOf(thing) == Rod;
}

int Things::kindOf(const cObject* thing)
{
    if (!thing)
    {
        return -1;
    }
    const uint32_t kind = at<uint32_t>(thing, kNameText) - kTexts;
    return kind >= Rod && kind < kKinds && thing->type == kTypes[kind] ? static_cast<int>(kind) : of(thing->type);
}

uint32_t Things::typeOf(int kind)
{
    return kTypes[kind];
}

void Things::make(cObject* thing, int kind)
{
    if (thing && kind >= Rod && kind < kKinds && thing->type == kTypes[kind])
    {
        at<uint32_t>(thing, kNameText) = kTexts + static_cast<uint32_t>(kind);
    }
    adopt(thing);
}

int Things::shown(uint32_t type, uint32_t model0, uint32_t model1)
{
    const int kind = of(type);
    if (!g.installed || (type != kTypes[Rod] && type != kTypes[Sacks]))
    {
        return kind;
    }
    // A small staff, or the rod? Gold, or bags? Whoever draws one of them has models of its own for it, so these say which it is: the mouse for what hangs from it, the
    // bar below for each of the ten places of his hands, and every thing for itself where it lies in a backpack or a chest.
    const auto which = [&](const cObject* o) { return o && o->type == type ? kindOf(o) : kind; };
    const auto has = [&](const void* of, size_t offset) { return at<uint32_t>(of, offset) == model0 && at<uint32_t>(of, offset + 4) == model1; };
    cMouse* const mouse = cMouse::instance();
    auto* const lock = reinterpret_cast<CRITICAL_SECTION*>(mouse->lock);
    EnterCriticalSection(lock);
    const cMouseImage* const image = mouse->cursorImage;
    const bool hangs = image && image->flags & cMouseImage::Item && has(image, offsetof(cMouseImage, models));
    LeaveCriticalSection(lock);
    if (hangs)
    {
        const cMouseItem* const held = mouse->heldItem;
        return which(held ? object(held->id) : nullptr);
    }
    const uint8_t* const mine = pack();
    for (size_t i = 0; mine && i < 10; ++i)
    {
        if (const uint8_t* const cell = mine + kHands + i * kCell; has(cell, 4))
        {
            return which(object(at<uint32_t>(cell, 0)));
        }
    }
    constexpr size_t kModels = 0x40;
    struct Seen
    {
        uint32_t models[2];
        uint32_t id;                // 0: they are no thing's
        ULONGLONG until;
    };
    static std::vector<Seen> s_seen;
    const ULONGLONG now = GetTickCount64();
    std::erase_if(s_seen, [&](const Seen& s) {
        const cObject* const o = s.id ? object(s.id) : nullptr;
        return now > s.until || (s.id && s.models[0] == model0 && s.models[1] == model1 && !(o && o->type == type && has(o, kModels)));
    });
    auto seen = std::find_if(s_seen.begin(), s_seen.end(), [&](const Seen& s) { return s.models[0] == model0 && s.models[1] == model1; });
    if (seen == s_seen.end())
    {
        cObjectManager* const objects = cObjectManager::instance();
        const auto* const slots = objects ? reinterpret_cast<const uintptr_t*>(objects) + 1 : nullptr;     // the begin and the end of its vector of objects
        const uint32_t count = slots ? static_cast<uint32_t>((slots[1] - slots[0]) / 4) : 0;
        uint32_t found = 0;
        for (uint32_t id = 1; id < count && !found; ++id)
        {
            const cObject* const o = objects->object(id);
            found = o && o->type == type && has(o, kModels) ? id : 0;
        }
        s_seen.push_back({{model0, model1}, found, now + 1000});
        seen = s_seen.end() - 1;
    }
    // The window with what he wears has its own, too, and shows what he holds now.
    return seen->id ? which(object(seen->id)) : type == kTypes[Rod] && inHand() ? static_cast<int>(Rod) : kind;
}

const std::wstring& Things::name(int kind)
{
    return g.names[static_cast<size_t>(language())][static_cast<size_t>(kind)];
}

float Things::large(int kind)
{
    uint16_t w = 0, h = 0;
    if (g.installed && kind >= 0 && kind < Rod)
    {
        g_size(*g_typeManager, kTypes[kind], &w, &h);
    }
    // One cell by two: a boot stands in them, and the belt goes across.
    return w == h ? std::max(0.95f * static_cast<float>(w), 1.0f) : w && w < h ? kind == Boot ? 1.4f : 1.08f : 1.0f;
}

std::string Things::does(int kind)
{
    return kind >= 0 && kind < kFish ? kDoes[language()][kind] : "";
}

bool Things::give(int kind)
{
    uint8_t* const mine = g.installed ? pack() : nullptr;
    return mine && lay(mine, kind) != 0;
}

void Things::remove(uint32_t id)
{
    if (uint8_t* const mine = g.installed && object(id) ? pack() : nullptr)
    {
        g_take(mine, id, 1);
        g_destroy(cObjectManager::instance(), id, 1, 0, 0);
    }
}

int Things::gradeFor(int level, bool fine, int chance)
{
    chance = chance < 0 ? static_cast<int>(GetTickCount() / 7 % 100) : chance;
    if (fine)
    {
        return chance < 25 + level / 2 ? 5 : 4;
    }
    // The best ones nobody has on his table.
    const int least = level < 15 ? 1 : level < 40 ? 2 : 3;
    return std::min(least + (chance >= 55 ? 1 : 0) + (chance >= 92 ? 1 : 0), 4);
}

void Things::stock(void* page, bool fine)
{
    uint8_t* const container = g.installed && g.hero && page ? at<uint8_t*>(page, kPageContainer) : nullptr;
    if (!container)
    {
        return;
    }
    struct Share { uint32_t category; uint16_t weight, _06; };
    Share shares[kCategories];
    std::memcpy(shares, &at<uint8_t>(page, kPageCategories), sizeof(shares));
    const size_t cells = size_t{at<uint16_t>(container, kColumns)} * at<uint16_t>(container, kRows);
    if (cells > 400 || (!fine && std::none_of(std::begin(shares), std::end(shares), [](const Share& s) { return s.category == kWeapons && s.weight; })))
    {
        return;
    }
    bool rod = fine || !Fishing::wanted(), bags = !Steeds::wanted();
    for (size_t i = 0; i < cells; ++i)
    {
        const uint8_t* const cell = container + kCells + i * kCell;
        const int kind = cell[4] & 1 ? kindOf(object(at<uint32_t>(cell, 0))) : -1;
        rod = rod || kind == Rod;
        bags = bags || gradeOf(kind) != 0;
    }
    if (!rod)
    {
        LOG("Things: a rod on a merchant's table: {}", lay(container, Rod));
    }
    if (!bags)
    {
        const int grade = gradeFor(at<uint16_t>(g.hero, kStats + 0x56), fine);
        LOG("Things: saddlebags of grade {} on a merchant's table: {}", grade, lay(container, Sacks + grade - 1));
    }
}

bool Things::areBags(uint32_t worth)
{
    return std::ranges::find(kBags, worth) != std::end(kBags);
}

uint32_t Things::price(uint32_t worth, bool buys, uint32_t price)
{
    for (size_t i = 0; i < std::size(kGold); ++i)
    {
        if (worth == kGold[i])
        {
            const uint32_t gives = kGives[i] * std::clamp<uint32_t>(g.hero ? at<uint16_t>(g.hero, kStats + 0x56) : kGivesAll, 1, kGivesAll) / kGivesAll;
            return buys ? gives * 2 : gives;
        }
    }
    for (size_t i = 0; i < std::size(kBags); ++i)
    {
        if (worth == kBags[i])
        {
            return buys ? kBagsCost[i] : kBagsCost[i] / 5;
        }
    }
    return price;
}

const cObject* Things::inHand()
{
    const uint8_t* const mine = g.installed ? pack() : nullptr;
    if (!mine)
    {
        return nullptr;
    }
    const uint32_t now = at<uint16_t>(mine, kHandsNow);
    for (size_t i = 0; i < 2 && now < 5; ++i)
    {
        const cObject* const thing = object(at<uint32_t>(mine, kHands + now * kHandsEach + i * kCell));
        if (isRod(thing))
        {
            return thing;
        }
    }
    return nullptr;
}

bool Things::eaten(int& kind, float& left)
{
    kind = g.kind;
    left = static_cast<float>((g.until - g.clock) * 2.5);
    return g.kind >= 0 && left > 0.0f;
}

void Things::frame(cCreature* hero)
{
    if (!g.installed)
    {
        return;
    }
    float minutes = 0.0f;
    int day = 0;
    const bool clock = hero && WorldLight::clock(minutes, day);
    const ULONGLONG now = GetTickCount64();
    const float seconds = std::min(static_cast<float>(now - g.frame) * 0.001f, 0.1f);
    const double was = g.clock;
    g.frame = now;
    g.clock = clock ? day * 1440.0 + minutes : 0.0;
    if (g.hero != hero)
    {
        g.hero = hero;
        g.kind = -1;
        g.frames = 0;
    }
    if (!hero || !clock)
    {
        return;
    }
    if (g.kind >= 0)
    {
        if (g.clock >= g.until || g.clock + kLasts < g.until || hero->health <= 0)
        {
            LOG("Things: {} is over", kNames[0][g.kind]);
            g.kind = -1;
            reckon();
        }
        else if (g.kind == Trout && g.clock > was && hero->health < hero->maxHealth)
        {
            g.owes += static_cast<float>(hero->maxHealth) * kHeals * seconds;
            const int32_t whole = static_cast<int32_t>(g.owes);
            g.owes -= static_cast<float>(whole);
            hero->health = std::min(hero->maxHealth, hero->health + whole);
        }
    }
    // Now and then, for what came with a savegame or out of a chest.
    if (g.frames++ % 32 == 0)
    {
        uint8_t* const mine = pack();
        const size_t cells = mine ? size_t{at<uint16_t>(mine, kColumns)} * at<uint16_t>(mine, kRows) : 0;
        for (size_t i = 0; i < cells && cells <= 400; ++i)
        {
            const uint8_t* const cell = mine + kCells + i * kCell;
            if (cell[4] & 1)
            {
                adopt(object(at<uint32_t>(cell, 0)));
            }
        }
    }
}
