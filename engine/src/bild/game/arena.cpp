// The arena of Bellevue (arena.h).
#include "game/arena.h"
#include "display/resolution.h"
#include "engine/sacred_addr.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/left_out.h"
#include "game/script.h"
#include "game/talk.h"
#include "log.h"
#include "patch.h"
#include "render/world_light.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "sig.h"
#include "ui/note.h"
#include "ui/voices.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;
    using namespace Creatures;
    using Arena::Stage;

    struct Place
    {
        int16_t column, row;
    };
    constexpr float kPitColumn = 3297.5f, kPitRow = 2721.5f, kPit = 9.8f;           // its middle, and from there to the fence
    constexpr float kCorner = 11.2f, kCornerColumn = 3302.0f, kCornerRow = 2725.0f; // in the south-east it is farther: seven tiles there were no longer in the pit for us
    constexpr float kGone = 14.0f;              // from there on he is not in it any more: nobody gets over the fence, a portal takes him much farther
    constexpr Place kMasterAt{Arena::kColumn, Arena::kRow}, kOutside{3290, 2692}, kInside{3299, 2723}, kGallery{3293, 2717};
    // The portal opens in the mouth of the gallery, as large as its arch: anywhere else the bars of the fence are before it. They come out one beside the other.
    constexpr float kArch = 50.0f;
    constexpr Place kComes[] = {{3293, 2717}, {3294, 2718}, {3293, 2718}, {3294, 2717}};
    constexpr uint32_t kMasterType = 690, kBellevue = 97588940;                        // a warrior; the name of the town
    constexpr int kRounds = 3, kRest = 360;                                         // minutes of the game, after a victory
    constexpr double kMinute = 2.5, kTime = 600.0, kLooks = 0.2;                    // seconds
    // How much they stand: as much as this hero's blows ask for. What he takes from them in a second is measured all the while, and those who come out have as much as
    // makes the round last that long; of those who are there as large a part is left as before. In hundredths of what the game gives one of their level; the next
    // challenge begins with what this one ended with. So one who fells them at a stroke meets others a moment later, and one who hardly scratches them is done in time, too.
    constexpr int kLeastForce = 4, kMostForce = 20000, kFirstForce = 100;
    constexpr double kLasts[kRounds] = {14.0, 24.0, 42.0};                          // seconds of blows
    constexpr int kBeginner = 10;                                                   // the hero's level
    // How hard they strike: nobody takes more than that of his health with one blow, in hundredths of all he has. How much they stand follows him, this did not: at
    // level 25 a fight against minotaurs cost him all his health ten times over. The blows are reckoned on threads of the game's own choosing.
    constexpr int kMostOfHim = 4;
    std::atomic<const void*> g_fought{nullptr};                                     // the hero, while they fight him
    std::atomic<int> g_most{0};
    constexpr double kBlow = 2.5, kSure = 4.0;                                      // how long after one he still strikes; after so many seconds of it, it is known how hard
    constexpr double kDarkens = 0.45, kDark = 0.35, kBrightens = 0.6;
    constexpr size_t kGold = 0x3EE;
    constexpr uint32_t kShowsSign = 0x80000;                                        // of kFlags
    constexpr uint8_t kStill = 0x74;                                                // of CreateNPC: stays where he is
    constexpr uint32_t kLanterns = 0x41524E00;

    // Who fights: a kind for every challenge, one after the other and then again from the first. The numbers are types of the game's, and what they may have in
    // their hands is what its own scripts give them.
    struct Fighter
    {
        uint16_t type;
        uint16_t arms[3];
    };
    struct Kind
    {
        Fighter lesser, better, champion;
    };
    constexpr Kind kKinds[] = {
        {{689, {1729, 1712, 1724}}, {690, {1741, 1729, 1720}}, {301, {1726, 1724, 1726}}},          // gladiators
        {{570, {}}, {538, {}}, {600, {}}},                                                          // wolves, bears, the blood bear
        {{76, {1712, 1764, 1723}}, {128, {1728, 1764, 1811}}, {39, {1801, 1801, 1800}}},            // goblins, an ogre
        {{32, {1712, 1724, 1720}}, {36, {1719, 1719, 1719}}, {34, {1712, 1712, 1712}}},             // the undead, a lich
        {{38, {1764, 1722, 1741}}, {84, {1738, 1801, 1778}}, {40, {1770, 1801, 1800}}},             // orcs, a chieftain of the ogres
        {{99, {}}, {109, {}}, {55, {}}},                                                            // spiders
        {{274, {1729, 1729, 1201}}, {278, {1729, 1730, 1731}}, {296, {1729, 1721, 1729}}},          // De Mordrey's men, their captain
        {{41, {}}, {42, {}}, {43, {}}},                                                             // minotaurs
        {{319, {1728, 1726, 1742}}, {105, {3293, 3287, 3305}}, {693, {1874, 1715, 1864}}},          // dark elves, a priestess
        {{118, {1728, 1764, 1811}}, {129, {1876, 1876, 1876}}, {51, {1800, 1802, 1803}}},           // frost goblins, a giant
        {{68, {}}, {366, {1719, 1719, 1719}}, {185, {}}},                                           // demons and their lord
    };

    constexpr int kLanguages = 11;
    constexpr const char* kTitle[kLanguages] = {"Arena", "Arena", "Arena", "Arène", "Arena", "Arena", "Aréna", "Арена", "Aréna", "Arena", "闘技場"};
    constexpr const char* kMastersName[kLanguages] = {"Master of the Arena", "Maestro dell'arena", "Meister der Arena", "Maître de l'arène", "Maestro de la arena", "Mistrz areny",
        "Az aréna mestere", "Хозяин арены", "Pán arény", "Mestre da arena", "闘技場の主"};
    // %1 the town's name.
    constexpr const char* kNews[kLanguages] = {"The arena of %1", "L'arena di %1", "Die Arena von %1", "L'arène de %1", "La arena de %1", "Arena: %1", "Aréna: %1", "Арена: %1",
        "Aréna: %1", "A arena de %1", "%1の闘技場"};
    constexpr const char* kWhere[kLanguages] = {"Its master is looking for challengers, at the small market behind the tower.", "Il suo maestro cerca sfidanti: è al mercatino, dietro la torre.",
        "Ihr Meister sucht Herausforderer, auf dem kleinen Markt hinter dem Turm.", "Son maître cherche des adversaires, au petit marché derrière la tour.",
        "Su maestro busca rivales, en el mercadillo detrás de la torre.", "Jej mistrz szuka śmiałków, na targu za wieżą.", "A mestere kihívókat keres, a torony mögötti kis piacon.",
        "Её хозяин ищет бойцов: он на рынке за башней.", "Její pán hledá vyzyvatele, na tržišti za věží.", "O mestre procura desafiantes, na feira atrás da torre.",
        "塔の裏の市場で、主が挑戦者を待っている。"};
    // %1 the number, %2 the last one's name, %3 the price, %4 the prize.
    constexpr const char* kOffer[kLanguages] = {
        "This is my arena. Challenge %1: three rounds, ten minutes. The last opponent: %2.\n\nIt costs %3 gold to enter. Win, and I pay you %4; lose, and you get nothing. And mind: whoever falls in the pit falls for good.",
        "Questa è la mia arena. Sfida %1: tre turni, dieci minuti. L'ultimo avversario: %2.\n\nL'ingresso costa %3 monete d'oro. Chi vince ne riceve %4, chi perde niente. E bada: chi cade nella fossa cade davvero.",
        "Das ist meine Arena. Kampf %1: drei Runden, zehn Minuten. Der letzte Gegner: %2.\n\nDer Eintritt kostet %3 Gold. Wer siegt, bekommt %4, wer verliert, nichts. Und gib acht: Wer in der Grube fällt, der fällt wirklich.",
        "Voici mon arène. Défi %1 : trois tours, dix minutes. Le dernier adversaire : %2.\n\nL'entrée coûte %3 pièces d'or. Le vainqueur en reçoit %4, le perdant rien. Et prenez garde : qui tombe dans la fosse tombe pour de bon.",
        "Esta es mi arena. Desafío %1: tres asaltos, diez minutos. El último rival: %2.\n\nLa entrada cuesta %3 de oro. Quien gana recibe %4, quien pierde, nada. Y cuidado: quien cae en el foso cae de verdad.",
        "To moja arena. Wyzwanie %1: trzy rundy, dziesięć minut. Ostatni przeciwnik: %2.\n\nWstęp kosztuje %3 złota. Kto wygra, dostanie %4, kto przegra, nic. I uważaj: kto padnie w tym dole, ten padnie naprawdę.",
        "Ez az én arénám. %1. kihívás: három menet, tíz perc. Az utolsó ellenfél: %2.\n\nA belépő %3 arany. Aki győz, %4 aranyat kap, aki veszít, semmit. És vigyázz: aki a veremben elesik, az valóban elesik.",
        "Это моя арена. Испытание %1: три раунда, десять минут. Последний противник: %2.\n\nВход стоит %3 золота. Победитель получит %4, проигравший — ничего. И учтите: кто падёт в яме, падёт по-настоящему.",
        "Tohle je moje aréna. Výzva %1: tři kola, deset minut. Poslední soupeř: %2.\n\nVstup stojí %3 zlaťáků. Kdo vyhraje, dostane %4, kdo prohraje, nic. A pozor: kdo padne v jámě, padne doopravdy.",
        "Esta é a minha arena. Desafio %1: três rounds, dez minutos. O último adversário: %2.\n\nA entrada custa %3 de ouro. Quem vence recebe %4, quem perde, nada. E cuidado: quem cai no fosso cai de verdade.",
        "ここは俺の闘技場だ。第%1戦：三ラウンド、制限時間は十分。最後の相手は「%2」。\n\n参加費は金貨%3枚。勝てば金貨%4枚、負ければ何もなし。気をつけろ、ここで倒れれば本当に死ぬ。"};
    constexpr const char* kFight[kLanguages] = {"Fight", "Combatti", "Kämpfen", "Combattre", "Luchar", "Walcz", "Harcolok", "В бой", "Bojovat", "Lutar", "戦う"};
    constexpr const char* kNotToday[kLanguages] = {"Not today", "Non oggi", "Heute nicht", "Pas aujourd'hui", "Hoy no", "Nie dziś", "Ma nem", "Не сегодня", "Dnes ne", "Hoje não", "今日はやめる"};
    constexpr const char* kPoor[kLanguages] = {"It costs %1 gold to enter, and you do not have it. Come back when your purse is heavier.",
        "L'ingresso costa %1 monete d'oro, e non le hai. Torna quando la borsa peserà di più.", "Der Eintritt kostet %1 Gold, und das hast du nicht. Komm wieder, wenn dein Beutel schwerer ist.",
        "L'entrée coûte %1 pièces d'or, et vous ne les avez pas. Revenez quand votre bourse sera plus lourde.", "La entrada cuesta %1 de oro, y no los tienes. Vuelve cuando tu bolsa pese más.",
        "Wstęp kosztuje %1 złota, a ty tyle nie masz. Wróć, gdy sakiewka będzie cięższa.", "A belépő %1 arany, és neked nincs annyi. Gyere vissza, ha nehezebb lesz az erszényed.",
        "Вход стоит %1 золота, а у вас столько нет. Возвращайтесь, когда кошель станет тяжелее.", "Vstup stojí %1 zlaťáků a ty je nemáš. Vrať se, až ti měšec ztěžkne.",
        "A entrada custa %1 de ouro, e você não tem. Volte quando a bolsa pesar mais.", "参加費は金貨%1枚だ。足りないな。財布が重くなったらまた来い。"};
    constexpr const char* kRests[kLanguages] = {"What a fight that was! The next opponents are on their way. Come back in %1 minutes.",
        "Che spettacolo, l'ultima volta! I prossimi avversari sono in viaggio: torna fra %1 minuti.", "Was für ein Kampf! Die nächsten Gegner sind unterwegs. Komm in %1 Minuten wieder.",
        "Quel combat ! Les prochains adversaires sont en route. Revenez dans %1 minutes.", "¡Menudo combate! Los próximos rivales están en camino. Vuelve dentro de %1 minutos.",
        "Co to była za walka! Następni przeciwnicy są w drodze. Wróć za %1 min.", "Micsoda harc volt! A következő ellenfelek úton vannak. Gyere vissza %1 perc múlva.",
        "Вот это был бой! Новые противники уже в пути. Возвращайтесь через %1 мин.", "To byl ale boj! Další soupeři jsou na cestě. Vrať se za %1 min.",
        "Que luta! Os próximos adversários estão a caminho. Volte em %1 minutos.", "見事な戦いだった！次の相手は移動中だ。あと%1分したら来い。"};
    constexpr const char* kChallenge[kLanguages] = {"Challenge %1", "Sfida %1", "Kampf %1", "Défi %1", "Desafío %1", "Wyzwanie %1", "%1. kihívás", "Испытание %1", "Výzva %1", "Desafio %1", "第%1戦"};
    constexpr const char* kFirst[kLanguages] = {"First round: leave no one standing.", "Primo turno: abbattili tutti.", "Erste Runde: Keiner darf stehen bleiben.", "Premier tour : abattez-les tous.",
        "Primer asalto: abátelos a todos.", "Pierwsza runda: pokonaj wszystkich.", "Első menet: győzd le mindet.", "Первый раунд: победите всех.", "První kolo: poraz všechny.",
        "Primeiro round: derrube todos.", "第一ラウンド：全員倒せ。"};
    constexpr const char* kSecond[kLanguages] = {"Second round", "Secondo turno", "Zweite Runde", "Deuxième tour", "Segundo asalto", "Druga runda", "Második menet", "Второй раунд", "Druhé kolo",
        "Segundo round", "第二ラウンド"};
    constexpr const char* kLast[kLanguages] = {"Last round: %1", "Ultimo turno: %1", "Letzte Runde: %1", "Dernier tour : %1", "Último asalto: %1", "Ostatnia runda: %1", "Utolsó menet: %1",
        "Последний раунд: %1", "Poslední kolo: %1", "Último round: %1", "最終ラウンド：%1"};
    constexpr const char* kWon[kLanguages] = {"Challenge %1 won!", "Hai vinto la sfida %1!", "Kampf %1 gewonnen!", "Défi %1 remporté !", "¡Desafío %1 superado!", "Wyzwanie %1 wygrane!",
        "%1. kihívás: győzelem!", "Испытание %1 пройдено!", "Výzva %1 vyhrána!", "Desafio %1 vencido!", "第%1戦に勝利！"};
    constexpr const char* kPaid[kLanguages] = {"%1 gold for you. The way out is the gallery.", "Per te %1 monete d'oro. Si esce dalla galleria.", "%1 Gold für dich. Hinaus geht es durch den Gang.",
        "%1 pièces d'or pour vous. On sort par la galerie.", "%1 de oro para ti. Se sale por la galería.", "%1 złota dla ciebie. Wyjście prowadzi przez tunel.",
        "%1 arany a tiéd. Kifelé az alagút vezet.", "Вам: %1 золота. Выход через галерею.", "%1 zlaťáků pro tebe. Ven se jde chodbou.", "%1 de ouro para você. A saída é pela galeria.",
        "金貨%1枚を獲得。出口は通路だ。"};
    constexpr const char* kLost[kLanguages] = {"Challenge %1 lost", "Sfida %1 persa", "Kampf %1 verloren", "Défi %1 perdu", "Desafío %1 perdido", "Wyzwanie %1 przegrane", "%1. kihívás: vereség",
        "Испытание %1 провалено", "Výzva %1 prohrána", "Desafio %1 perdido", "第%1戦に敗北"};
    constexpr const char* kRevenge[kLanguages] = {"The master of the arena is waiting for your rematch.", "Il maestro dell'arena ti aspetta per la rivincita.", "Der Meister der Arena wartet auf deine Revanche.",
        "Le maître de l'arène attend votre revanche.", "El maestro de la arena espera tu revancha.", "Mistrz areny czeka na rewanż.", "Az aréna mestere várja a visszavágót.",
        "Хозяин арены ждёт реванша.", "Pán arény čeká na odvetu.", "O mestre da arena espera a revanche.", "闘技場の主が再戦を待っている。"};
    constexpr const char* kOff[kLanguages] = {"Challenge called off", "Sfida annullata", "Kampf abgebrochen", "Défi annulé", "Desafío anulado", "Wyzwanie odwołane", "A kihívás elmaradt",
        "Испытание отменено", "Výzva zrušena", "Desafio cancelado", "挑戦は中止"};
    constexpr const char* kBack[kLanguages] = {"Your %1 gold has been returned.", "Le tue %1 monete d'oro ti sono state rese.", "Deine %1 Gold hast du zurück.", "Vos %1 pièces d'or vous ont été rendues.",
        "Se te han devuelto tus %1 de oro.", "Zwrócono ci %1 złota.", "Visszakaptad a %1 aranyadat.", "Вам вернули %1 золота.", "Dostáváš zpět svých %1 zlaťáků.",
        "Seus %1 de ouro foram devolvidos.", "金貨%1枚が返された。"};
    // On the panel of the quests: %1 the number, %2 of %3.
    constexpr const char* kFallen[kLanguages] = {"Challenge %1: %2 of %3 slain", "Sfida %1: abbattuti %2 su %3", "Kampf %1: %2 von %3 erschlagen", "Défi %1 : %2 abattus sur %3",
        "Desafío %1: %2 de %3 abatidos", "Wyzwanie %1: pokonani %2 z %3", "%1. kihívás: %2 / %3 legyőzve", "Испытание %1: убито %2 из %3", "Výzva %1: poraženo %2 z %3",
        "Desafio %1: %2 de %3 abatidos", "第%1戦：%3体中%2体"};
    constexpr const char* kLeave[kLanguages] = {"Leave by the gallery whenever you like", "Esci dalla galleria quando vuoi", "Geh durch den Gang hinaus, wann du willst",
        "Sortez par la galerie quand vous voudrez", "Sal por la galería cuando quieras", "Wyjdź tunelem, kiedy zechcesz", "Menj ki az alagúton, amikor akarsz",
        "Выходите через галерею, когда захотите", "Odejdi chodbou, až budeš chtít", "Saia pela galeria quando quiser", "好きな時に通路から出る"};

    // On the map of the world: %1 the price, %2 the prize; how many were won; %1 minutes.
    constexpr const char* kEntry[kLanguages] = {"Entry %1 gold, prize %2", "Ingresso %1 monete d'oro, premio %2", "Eintritt %1 Gold, Preis %2", "Entrée %1 pièces d'or, prix %2",
        "Entrada %1 de oro, premio %2", "Wstęp %1 złota, nagroda %2", "Belépő: %1 arany, díj: %2", "Вход %1 золота, награда %2", "Vstup %1 zlaťáků, odměna %2",
        "Entrada %1 de ouro, prêmio %2", "参加費 金貨%1枚、賞金%2枚"};
    constexpr const char* kSoFar[kLanguages] = {"Challenges won: %1", "Sfide vinte: %1", "Gewonnene Kämpfe: %1", "Défis remportés : %1", "Desafíos ganados: %1", "Wygrane wyzwania: %1",
        "Megnyert kihívások: %1", "Испытаний пройдено: %1", "Vyhrané výzvy: %1", "Desafios vencidos: %1", "勝利数：%1"};
    constexpr const char* kReady[kLanguages] = {"The next challenge in %1 min", "La prossima sfida fra %1 min", "Der nächste Kampf in %1 Min.", "Le prochain défi dans %1 min",
        "El próximo desafío en %1 min", "Następne wyzwanie za %1 min", "A következő kihívás %1 perc múlva", "Следующее испытание через %1 мин", "Další výzva za %1 min",
        "O próximo desafio em %1 min", "次の挑戦まであと%1分"};

    constexpr const char* kStands[][kLanguages] = {
#include "game/arena_stands.inc"
    };
    enum Call : int { Watch, Slain, Hurt, Comes, Cheers, Calls };
    constexpr int kCalls[Calls + 1] = {0, 8, 12, 15, 17, static_cast<int>(std::size(kStands))};     // where those for each begin

    // What the savegame keeps: whether a fight goes on or he is still in there after one, whether he knows of the arena, how many were won, and until which minute
    // of the game it rests.
    enum State : int { Nothing, Fighting, Inside };
    struct Kept
    {
        int state = Nothing, won = 0, rest = 0;
        int force = 0;                          // 0: he has not fought yet
        bool told = false;
        bool operator==(const Kept&) const = default;
    };
    constexpr const char *kWhat = "ancaria_arena", *kWins = "ancaria_arena_won", *kUntil = "ancaria_arena_rest", *kForce = "ancaria_arena_force";

    struct One                                  // of those who fight, or of the people on the stands
    {
        uint32_t id = 0, type = 0;
        const cObject* object = nullptr;
        double told = 0.0;                      // when it was last sent at the hero
        bool champion = false;
        int whole = 0;                          // the health it has when nobody has touched it
        int seen = 0;                           // and what it had a frame ago
        double own = 0.0, weighs = 1.0;         // what it would have by the game alone, for what it is in the round
        double since = 0.0;
        bool looks = false;                     // turned towards the pit
    };
    struct News
    {
        std::wstring line;
        std::string aside;
    };
    enum class Way : uint8_t { None, Darkens, Dark, Brightens };

    struct
    {
        bool installed = false;
        Kept kept;
        Arena::Now now;
        One master;
        std::array<Portal, 1> portals;
        std::vector<One> fighters, crowd;
        std::deque<const cObject*> fallen;                  // the last of the fighters who fell: what they carry is not for him
        std::deque<News> news;
        double looked = 0.0, played = 0.0, before = 0.0;    // seconds; `played`: since the world is there
        double left = 0.0, next = 0.0, over = 0.0;          // of the fight; when the next one comes out; since when it is lost (0: it is not)
        double since = 0.0, away = 0.0, ended = 0.0;        // of the way in or out; how long he has been outside the pit; when it was won
        int round = 0, toCome = 0, slain = 0, frames = 0;
        double force = kFirstForce, began = kFirstForce;            // of this challenge, now and when it began
        double struck = 0.0, busy = 0.0, dealt = 0.0;               // when one of them last lost health; for how long he struck, and how much they lost
        double rated = 0.0, told = 0.0;                             // when what they have was last reckoned, and last logged ([Debug] Arena)
        int felled = 0;                                             // in this challenge
        Way way = Way::None;
        bool inward = false, asked = false, free = false;
        struct
        {
            int line = -1, before = -1;
            uint32_t who = 0;
            double since = 0.0, lasts = 0.0, next = 0.0;
            std::wstring text;
        } call;                                             // from the stands
        double clock = 0.0;                                 // the game's minutes
        uint32_t loads = 0;
    } g;

    // What somebody does by what he is (kBehavior), 004EE030: a farmer or a townsman runs from a hero in arms and from every beast. Whoever sits on the
    // stands came for just that: as long as it lasts he thinks of nothing else, and only ends the way he is on.
    constexpr size_t kMoves = 0x150;                                                // 1: he is on his way
    Thiscall<void(cCreature* self)> g_behaves{};
    decltype(g_behaves)::Ptr g_origBehaves = nullptr;
    Thiscall<void(void* creature, float degrees)> g_turn{};
    const Sig::Entry kSigs[] = {
        {"cCreature's direction", "83 EC 18 D9 44 24 1C D8 0D ?? ?? ?? ??", 0, Sig::Take::Match, &g_turn},
        {"cCreature_behaves", "53 8B D9 55 66 8B 83 FE 00 00 00 66 3D 0B 00 74", 0, Sig::Take::Match, &g_behaves},
    };
    void __fastcall hookBehaves(cCreature* self, void* edx)
    {
        const auto one = self ? std::ranges::find_if(g.crowd, [&](const One& s) { return s.object == self && s.id == self->id; }) : g.crowd.end();
        if (one == g.crowd.end())
        {
            g_origBehaves(self, edx);
            return;
        }
        if (at<uint16_t>(self, kMoves))
        {
            return;
        }
        put<uint32_t>(self, kActs, 0);
        if (!one->looks)
        {
            one->looks = true;
            g_turn(self, static_cast<float>(std::atan2(kPitRow - self->y / kTile, kPitColumn - self->x / kTile) * 57.29577951));
        }
    }

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }
    std::string say(const char* const (&line)[kLanguages], const std::vector<std::string>& with = {}) { return Happenings::filled(line[language()], with); }
    std::wstring sayWide(const char* const (&line)[kLanguages], const std::vector<std::string>& with = {}) { return Happenings::wide(say(line, with).c_str()); }

    float smooth(double t)
    {
        const float x = static_cast<float>(std::clamp(t, 0.0, 1.0));
        return x * x * (3.0f - 2.0f * x);
    }

    // ---- The savegame

    Kept read()
    {
        Kept k;
        int32_t what = 0;
        if (GameScript::value(kWhat, what))
        {
            k.state = std::clamp(what & 0xF, 0, static_cast<int>(Inside));
            k.told = what >> 4 & 1;
            GameScript::value(kWins, k.won);
            GameScript::value(kUntil, k.rest);
            GameScript::value(kForce, k.force);
            k.won = std::clamp(k.won, 0, 100000);
        }
        return k;
    }

    void keep(const Kept& k)
    {
        if (!GameScript::keep(kWhat, k.state | (k.told ? 16 : 0)) || !GameScript::keep(kWins, k.won) || !GameScript::keep(kUntil, k.rest) ||
            !GameScript::keep(kForce, k.force))
        {
            LOG("Arena: the savegame does not take it");
        }
        g.kept = k;
    }

    // ---- The challenge

    int number() { return Config::debug.arena > 0 ? Config::debug.arena : g.kept.won + 1; }
    const Kind& kind() { return kKinds[static_cast<size_t>(number() - 1) % std::size(kKinds)]; }
    std::string championName() { return Happenings::narrow(nameOf(kind().champion.type)); }

    // One more of them in the first two rounds for every three that were won, and four at most.
    int more() { return std::min((number() - 1) / 3, 4); }
    int count(int round) { return round == 1 ? 5 + more() : round == 2 ? 6 + more() : 4; }
    int all() { return count(1) + count(2) + count(3); }

    int rests()
    {
        const double left = Config::debug.arena != 0 ? 0.0 : (g.kept.rest - g.clock) * kMinute;
        return left > 0.0 && left < 3600.0 ? std::max(1, static_cast<int>(std::ceil(left / 60.0))) : 0;
    }

    const cCreature* heroNow()
    {
        cObjectManager* const objects = cObjectManager::instance();
        return objects ? objects->hero() : nullptr;
    }

    Talk::Sign sign() { return rests() ? Talk::PaleScroll : Talk::Scroll; }

    Talk::Page page()
    {
        const cCreature* const hero = heroNow();
        std::wstring fine = Language::text("UI_OK");
        fine = fine.empty() ? L"OK" : fine;
        if (const int wait = rests())
        {
            return {sayWide(kRests, {std::to_string(wait)}), fine, L""};
        }
        if (!hero || at<uint32_t>(hero, kGold) < static_cast<uint32_t>(Arena::kPrice))
        {
            return {sayWide(kPoor, {Happenings::large(Arena::kPrice)}), fine, L""};
        }
        return {sayWide(kOffer, {std::to_string(number()), championName(), Happenings::large(Arena::kPrice), Happenings::large(Arena::kPrize)}), sayWide(kFight), sayWide(kNotToday)};
    }

    void answer(bool yes)
    {
        g.asked = yes;
        LOG("Arena: the hero says {}", yes ? "yes" : "no");
    }

    // ---- The world

    bool ours(uint32_t id)
    {
        const auto is = [id](const One& o) { return o.id == id && still(o.id, o.object, o.type); };
        return is(g.master) || std::ranges::any_of(g.fighters, is) ||
            std::ranges::any_of(g.portals, [id](const Portal& p) { return standsIn(p, id); });
    }

    bool inPit(const cObject* o)
    {
        const float far_ = gap(o, kPitColumn, kPitRow);
        return far_ < kPit || (far_ < kCorner && o->x / kTile >= kCornerColumn && o->y / kTile >= kCornerRow);
    }

    // Over somebody's head, in parts of the picture.
    bool over(const WorldLight::Sight& s, const cObject* o, float& x, float& y)
    {
        const double column = o->x / kTile, row = o->y / kTile;
        x = static_cast<float>((48.0 * (column - row) - s.x) / s.zoom) / static_cast<float>(Resolution::width());
        y = static_cast<float>((24.0 * (column + row) - s.y - 92.0) / s.zoom) / static_cast<float>(Resolution::height());
        return x > 0.0f && x < 1.0f && y > 0.0f && y < 1.0f;
    }

    void tell(std::wstring line, std::string aside) { g.news.push_back({std::move(line), std::move(aside)}); }

    void music(const char* name) { GameScript::Line(127).text(GameScript::Name, name).number(GameScript::Number, 1).run(); }

    void show(const char* const (&says)[kLanguages], const std::vector<std::string>& with, double column, double row)
    {
        const std::wstring wide = sayWide(says, with);
        const auto& is = Happenings::all()[static_cast<size_t>(Happenings::Which::Arena)];
        if (!is || (is->end == Happenings::Happening::End::Not && (is->says != wide || std::hypot(is->column - column, is->row - row) > 2.0)))
        {
            Happenings::set(Happenings::Which::Arena, {sayWide(kTitle), wide, true, column, row});
        }
    }

    // He is there whenever the hero is near.
    void master(const cCreature* hero)
    {
        cObject* const is = still(g.master.id, g.master.object, kMasterType);
        const float away = gap(hero, kMasterAt.column, kMasterAt.row);
        if (is)
        {
            if (away > 170.0f)
            {
                take(g.master.id, g.master.object, kMasterType);
                g.master = {};
            }
            return;
        }
        if (away > 110.0f)
        {
            return;
        }
        g.master = {};
        GameScript::Line(GameScript::CreateNpc).text(GameScript::Name, "NON_UNIQUE").number(GameScript::Type, kMasterType).number(GameScript::Type, 1741)
            .tile(GameScript::Position, kMasterAt.column, kMasterAt.row).half(GameScript::Direction, 90).alone(GameScript::Friend).alone(kStill).run();
        cObject* const o = made(kMasterType, kMasterAt.column + 0.5f, kMasterAt.row + 0.5f, &ours);
        cCreature* const c = o ? o->asCreature() : nullptr;
        if (!c)
        {
            LOG("Arena: its master did not come");
            return;
        }
        put<uint32_t>(c, kNameText, Talk::name(0, sayWide(kMastersName)));
        put<int32_t>(c, kSays, Talk::kFirst);
        put<uint32_t>(c, kFlags, at<uint32_t>(c, kFlags) | kShowsSign);
        put<uint8_t>(c, kFlagsToo, at<uint8_t>(c, kFlagsToo) | 8);          // nothing hurts him
        side(c, kUntouched);
        g.master = {c->id, kMasterType, c};
        LOG("Arena: its master is there, at {:.1f} {:.1f}", c->x / kTile, c->y / kTile);
    }

    // The people on the stands are nobody's foe while it lasts; then they are as they were.
    void hush(bool on)
    {
        if (!on)
        {
            for (const One& s : g.crowd)
            {
                if (cObject* const o = still(s.id, s.object, s.type); o && at<uint32_t>(o, kSides) == kUntouched)
                {
                    side(static_cast<cCreature*>(o), kPeople);
                }
            }
            g.crowd.clear();
            return;
        }
        everything([](cObject* o) {
            cCreature* const c = gap(o, kPitColumn, kPitRow) < 45.0f ? o->asCreature() : nullptr;
            if (c && at<uint32_t>(c, kSides) == kPeople && at<int32_t>(c, kMaster) <= 0 && !dead(c))
            {
                side(c, kUntouched);
                g.crowd.push_back({c->id, c->type, c});
            }
        });
    }

    void takeFighters()
    {
        for (const One& f : g.fighters)
        {
            take(f.id, f.object, f.type);
        }
        g.fighters.clear();
    }

    void closeDoors(double now)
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

    // The world is another one: what was in the last is gone with it.
    void forget()
    {
        if (g.way != Way::None)
        {
            Note::veil(0.0f);
        }
        g.way = Way::None;
        g.master = {};
        g.portals = {};
        g.fighters.clear();
        g.fallen.clear();
        g.crowd.clear();
        g.news.clear();
        g.now = {};
        g.kept = {};
        g.over = g.played = g.away = g.ended = 0.0;
        g.round = g.toCome = g.slain = 0;
        g.asked = g.free = false;
        Happenings::clear(Happenings::Which::Arena);
    }

    void drop()
    {
        take(g.master.id, g.master.object, kMasterType);
        takeFighters();
        for (Portal& p : g.portals)
        {
            close(p);
        }
        hush(false);
        forget();
    }

    // Somebody on the stands calls something out: one at a time, and what has just happened goes before the rest.
    void call(Call what, double now)
    {
        if (what != Comes && now < g.call.next && !(what == Cheers && now - g.ended < 1.0) && !(what == Slain && rand() % 2))
        {
            return;
        }
        WorldLight::Sight s;
        if (g.crowd.empty() || (g.call.line >= 0 && what != Comes && what != Cheers) || !WorldLight::sight(s))
        {
            return;
        }
        const One* who = nullptr;
        int seen = 0;
        for (const One& c : g.crowd)
        {
            const cObject* const o = still(c.id, c.object, c.type);
            float x = 0.0f, y = 0.0f;
            if (o && over(s, o, x, y) && x > 0.16f && x < 0.84f && y > 0.12f && y < 0.7f && !inPit(o) && rand() % ++seen == 0)
            {
                who = &c;
            }
        }
        if (!who)
        {
            return;
        }
        const int first = kCalls[what], count = kCalls[what + 1] - first;
        int line = first + rand() % count;
        line = line == g.call.before ? first + (line - first + 1) % count : line;
        g.call.line = g.call.before = line;
        g.call.who = who->id;
        g.call.since = now;
        g.call.text = sayWide(kStands[line]);
        g.call.lasts = 1.7 + 0.05 * static_cast<double>(g.call.text.size());
        g.call.next = now + g.call.lasts + 3.0 + 5.0 * rand() / RAND_MAX;
    }

    void hearStands(double now)
    {
        if (g.call.line < 0)
        {
            return;
        }
        const double age = now - g.call.since;
        const auto it = std::ranges::find(g.crowd, g.call.who, &One::id);
        const cObject* const o = it != g.crowd.end() ? still(it->id, it->object, it->type) : nullptr;
        WorldLight::Sight s;
        float x = 0.0f, y = 0.0f;
        if (age > g.call.lasts || !o || !WorldLight::sight(s) || !over(s, o, x, y))
        {
            g.call.line = -1;
            return;
        }
        Voices::call(g.call.text, x * static_cast<float>(Resolution::width()), y * static_cast<float>(Resolution::height()), std::min(smooth(age / 0.2), smooth((g.call.lasts - age) / 0.4)));
    }

    // ---- The fight

    void go(bool inward, double now)
    {
        g.way = Way::Darkens;
        g.inward = inward;
        g.since = now;
    }

    void pay(cCreature* hero, double now)
    {
        if (g.kept.state != Nothing || g.way != Way::None || dead(hero) || at<uint32_t>(hero, kGold) < static_cast<uint32_t>(Arena::kPrice))
        {
            return;
        }
        reward(hero, -Arena::kPrice, 0);
        Kept k = g.kept;
        k.state = Fighting;
        keep(k);
        g.round = g.toCome = g.slain = 0;
        g.fallen.clear();
        g.left = Config::debug.arenaTime > 0 ? Config::debug.arenaTime : kTime;
        g.over = g.away = g.busy = g.struck = g.dealt = g.rated = 0.0;
        g.felled = 0;
        g.began = g.force = std::clamp(k.force > 0 ? k.force : kFirstForce, kLeastForce, kMostForce);
        LOG("Arena: challenge {} is paid, the hero is of level {}, they have {:.0f} of a hundred", number(), at<uint16_t>(hero, kLevel), g.force);
        go(true, now);
    }

    // What one of them is in the round, beside the lesser ones: the champion comes first in the last one.
    enum class Rank : uint8_t { Lesser, Better, Champion };
    Rank rank(int round, int i) { return round == kRounds ? i == 0 ? Rank::Champion : Rank::Better : round == 2 && i % 2 == 1 ? Rank::Better : Rank::Lesser; }
    double weight(Rank r) { return r == Rank::Champion ? 2.5 : r == Rank::Better ? 1.4 : 1.0; }
    double weights(int round)
    {
        double all = 0.0;
        for (int i = 0; i < count(round); ++i)
        {
            all += weight(rank(round, i));
        }
        return all;
    }
    // So many of them at a time, at most: the next one comes out when one has fallen. One fewer for a hero who has hardly begun, and nobody new comes upon one who is about to fall.
    int together(const cCreature* hero)
    {
        const int most = (g.round == 2 ? 4 : 3) + (number() > 6 ? 1 : 0) - (at<uint16_t>(hero, kLevel) < kBeginner ? 1 : 0);
        return 5 * static_cast<int64_t>(hero->health) < 2 * static_cast<int64_t>(hero->maxHealth) ? 1 : most;
    }

    // The health for one who has `own` by the game and weighs that much in this round. What was known of the hero when the challenge began counts less and less.
    double asks(double own, double weighs)
    {
        double has = own * 0.01 * g.began;
        if (g.busy > 0.5 && !Config::debug.arenaFalls)
        {
            const double wants = std::max(g.dealt / g.busy * kLasts[g.round - 1] * weighs / weights(g.round), 1.0);
            has *= std::pow(wants / has, std::clamp(g.busy / kSure + 0.35 * g.felled, 0.0, 1.0));
        }
        has = std::clamp(has, own * 0.01 * kLeastForce, own * 0.01 * kMostForce);
        g.force = 100.0 * has / own;
        return std::max(has, 1.0);
    }

    // Those who are there: once it is known better how hard he strikes they have more, or less, and as large a part of it as before.
    void reckon(double now)
    {
        if (now - g.rated < 0.7)
        {
            return;
        }
        g.rated = now;
        for (One& f : g.fighters)
        {
            cObject* const is = still(f.id, f.object, f.type);
            cCreature* const c = static_cast<cCreature*>(is);
            if (!c || dead(c) || f.whole <= 0 || c->health <= 0)
            {
                continue;
            }
            const double wants = asks(f.own, f.weighs), times = wants / f.whole;
            if (times < 0.8 || times > 1.25)
            {
                f.whole = c->maxHealth = static_cast<int32_t>(std::min(wants, 5.0e7));
                f.seen = c->health = static_cast<int32_t>(std::clamp(c->health * times, 1.0, static_cast<double>(f.whole)));
            }
        }
    }

    void nextRound(int which, double now)
    {
        if (g.round)
        {
            LOG("Arena: round {} is over after {:.1f} seconds of blows, {:.0f} of health a second; they had {:.0f} of a hundred", g.round, g.busy, g.dealt / std::max(g.busy, 0.1), g.force);
        }
        g.round = which;
        g.toCome = count(which);
        // What he did in the rounds before counts for half: an art that is ready again, another weapon, and he strikes otherwise.
        g.busy *= 0.5;
        g.dealt *= 0.5;
        g.next = now + (which == 1 ? 3.2 : 2.6);
        const std::wstring line = sayWide(kChallenge, {std::to_string(number())});
        if (which == 1)
        {
            tell(line, say(kFirst));
        }
        else
        {
            tell(which == 2 ? sayWide(kSecond) : sayWide(kLast, {championName()}), "");
        }
    }

    void comeOut(const cCreature* hero)
    {
        const int i = count(g.round) - g.toCome;
        const Kind& of = kind();
        const Rank is = rank(g.round, i);
        const bool champion = is == Rank::Champion, better = is == Rank::Better;
        const Fighter& who = champion ? of.champion : better ? of.better : of.lesser;
        // Who stands more strikes harder, too: three levels for every doubling.
        const int won = number() - 1, harder = std::clamp(static_cast<int>(std::lround(3.0 * std::log2(g.force / 100.0))), -5, 12);
        const int level = std::max(at<uint16_t>(hero, kLevel) + harder + (champion ? 5 + won : better ? 2 + won / 2 : won / 3), 1);
        const Place door = kComes[static_cast<size_t>(i) % std::size(kComes)];
        cCreature* const c = foe(who.type, who.arms[rand() % 3], door.column, door.row, static_cast<uint32_t>(level), &ours);
        if (!c)
        {
            LOG("Arena: nobody of type {} came out at {} {}", who.type, door.column, door.row);
            ++g.slain;
            return;
        }
        const double weighs = weight(is), own = std::max(c->maxHealth, 1) * weighs * 0.01 * Config::debug.arenaHealth;
        c->health = c->maxHealth = static_cast<int32_t>(std::min(asks(own, weighs), 5.0e7));
        g.fighters.push_back({.id = c->id, .type = c->type, .object = c, .champion = champion, .whole = c->maxHealth, .seen = c->maxHealth, .own = own, .weighs = weighs, .since = seconds()});
        LOG("Arena: round {}, type {} of level {} with {} of health", g.round, c->type, at<uint16_t>(c, kLevel), c->maxHealth);
    }

    void lose(const char* why, double now)
    {
        LOG("Arena: challenge {} is lost: {}; {} of {} slain", number(), why, g.slain, all());
        Kept k = g.kept;
        k.state = Nothing;
        k.force = std::max(static_cast<int>(0.75 * g.force), kLeastForce);      // the rematch is a little easier
        keep(k);
        g.over = now;
        g.toCome = 0;
        g.news.clear();
        Happenings::end(Happenings::Which::Arena, false);
        tell(sayWide(kLost, {std::to_string(number())}), say(kRevenge));
        closeDoors(now);
    }

    void win(cCreature* hero, double now)
    {
        LOG("Arena: challenge {} is won, {:.0f} seconds were left; {:.0f} of health a second at the end, they had {:.0f} of a hundred", number(), g.left, g.dealt / std::max(g.busy, 0.1), g.force);
        g.news.clear();
        tell(sayWide(kWon, {std::to_string(number())}), say(kPaid, {Happenings::large(Arena::kPrize)}));
        Kept k = g.kept;
        k.state = Inside;
        ++k.won;
        k.force = static_cast<int>(g.force);
        k.rest = static_cast<int>(g.clock) + kRest;
        keep(k);
        reward(hero, Arena::kPrize, 0);
        g.ended = now;
        g.free = false;
        Happenings::end(Happenings::Which::Arena, true);
        closeDoors(now);
        call(Call::Cheers, now);
        music("JINGLE_FANFARE03");
    }

    // For tests alone ([Debug] ArenaFalls): that one falls, as if it were slain.
    void fells(cCreature* c)
    {
        static Sacred::Thiscall<void(cCreature*, int, int)> s_dies{};
        static const Sig::Entry kDies[] = {{"cCreature dies", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC A0 00 00 00 53 55 56", 0,
            Sig::Take::Match, &s_dies}};                                                                                                             // 004E8DA0
        static const bool s_there = Sig::resolve(kDies) == 0;
        if (s_there)
        {
            s_dies(c, 1, 2);
        }
    }

    void fight(cCreature* hero, double passed, double now)
    {
        g.left -= passed;
        float hurt = 0.0f;
        std::erase_if(g.fighters, [&](One& f) {
            cObject* const is = still(f.id, f.object, f.type);
            cCreature* const c = static_cast<cCreature*>(is);
            if (const int has = !c || dead(c) ? 0 : std::max(c->health, 0); has != f.seen)
            {
                if (has < f.seen)
                {
                    g.struck = now;
                    g.dealt += f.seen - has;
                    f.seen = has;
                }
                else            // the game heals him by his level, not by what he has: faster than a weak hero strikes. Nobody recovers down here
                {
                    c->health = f.seen;
                }
            }
            if (!c || dead(c))
            {
                ++g.slain;
                ++g.felled;
                g.next = std::max(g.next, now + 0.9);
                g.fallen.push_back(f.object);
                if (g.fallen.size() > 24)
                {
                    g.fallen.pop_front();
                }
                call(Call::Slain, now);
                return true;
            }
            if (c->maxHealth != f.whole)            // the game reckons it anew when something it wears or that lasts on it changes
            {
                LOG("Arena: type {} has {} of {}, it came with {}", c->type, c->health, c->maxHealth, f.whole);
                c->maxHealth = f.whole;
            }
            if (Config::debug.arenaFalls && now - f.since > Config::debug.arenaFalls)
            {
                fells(c);
            }
            hurt += 1.0f - std::clamp(static_cast<float>(c->health) / static_cast<float>(std::max(f.whole, 1)), 0.0f, 1.0f);
            if (now - f.told > 3.5 && !dead(hero))
            {
                strike(c, hero);
                f.told = now;
            }
            return false;
        });
        g.busy += g.struck > 0.0 && now - g.struck < kBlow ? passed : 0.0;
        reckon(now);
        if (Config::debug.arena && now - g.told > 2.0)
        {
            g.told = now;
            int64_t have = 0, had = 0;
            for (const One& f : g.fighters)
            {
                have += f.seen;
                had += f.whole;
            }
            LOG("Arena: the hero has {} of {}; {} of them are there with {} of {}, {} to come; {:.1f} seconds of blows, {:.0f} a second, {:.0f} of a hundred", hero->health, hero->maxHealth,
                g.fighters.size(), have, had, g.toCome, g.busy, g.dealt / std::max(g.busy, 0.1), g.force);
        }
        g.now.done = (static_cast<float>(g.slain) + hurt) / static_cast<float>(all());
        call(hero->maxHealth > 0 && hero->health < hero->maxHealth / 3 ? Call::Hurt : Call::Watch, now);
        if (dead(hero))
        {
            lose("the hero fell", now);
            return;
        }
        g.away = gap(hero, kPitColumn, kPitRow) < kGone ? 0.0 : g.away + passed;
        if (g.away > 0.8)
        {
            lose("the hero is not in the pit any more", now);
            takeFighters();
            return;
        }
        if (g.left <= 0.0)
        {
            lose("the time is over", now);
            go(false, now);
            return;
        }
        if (g.toCome > 0)
        {
            if (now >= g.next && static_cast<int>(g.fighters.size()) < together(hero))
            {
                comeOut(hero);
                if (g.round == kRounds)
                {
                    call(Call::Comes, now);
                }
                --g.toCome;
                g.next = now + 0.7;
            }
        }
        else if (g.fighters.empty() && g.away <= 0.0)         // he may have left just now, and they are out of sight
        {
            g.round < kRounds ? nextRound(g.round + 1, now) : win(hero, now);
        }
    }

    // Lost: those who are still there go when the hero does, or a little later.
    void leave(const cCreature* hero, double now)
    {
        if (!g.fighters.empty() && (now - g.over > 9.0 || gap(hero, kPitColumn, kPitRow) > 30.0f))
        {
            takeFighters();
        }
        if (g.fighters.empty() && g.way == Way::None && std::ranges::none_of(g.portals, [](const Portal& p) { return static_cast<bool>(p); }))
        {
            hush(false);
            g.over = 0.0;
        }
    }

    // Into the pit or out of it, in a moment of darkness.
    void walk(cCreature* hero, double now)
    {
        switch (g.way)
        {
        case Way::Darkens:
            Note::veil(smooth((now - g.since) / kDarkens));
            if (now - g.since >= kDarkens)
            {
                if (rides(hero))
                {
                    getOff(hero);
                    LOG("Arena: the hero gets off, the mount waits at {:.0f} {:.0f}", hero->x / kTile, hero->y / kTile);
                }
                if (!g.inward)
                {
                    takeFighters();
                }
                if (g.inward && g.kept.state == Fighting)
                {
                    hush(true);                         // before he is there: they would run from him
                }
                const Place to = g.inward ? kInside : kOutside;
                const bool went = GameScript::Line(GameScript::Teleport).tile(GameScript::Position, to.column, to.row).half(GameScript::Direction, g.inward ? 270 : 225).run();
                LOG("Arena: the hero goes {}{}", g.inward ? "into the pit" : "back to the market", went ? "" : ", which the game refused");
                g.way = Way::Dark;
                g.since = seconds();
                g.frames = 0;
            }
            break;
        case Way::Dark:
            if (++g.frames < 3 || now - g.since < kDark)
            {
                break;
            }
            g.way = Way::Brightens;
            g.since = now;
            if (g.inward && g.kept.state == Fighting)
            {
                g.portals[0] = openAt(kGallery.column, kGallery.row, now + 0.35, kArch);
                music("MUSIC_ARENA01");
                nextRound(1, now);
            }
            else if (g.kept.state == Inside)
            {
                Kept k = g.kept;
                k.state = Nothing;
                keep(k);
                Happenings::clear(Happenings::Which::Arena);
                hush(false);
            }
            break;
        case Way::Brightens:
            Note::veil(1.0f - smooth((now - g.since) / kBrightens));
            if (now - g.since >= kBrightens)
            {
                Note::veil(0.0f);
                g.way = Way::None;
            }
            break;
        case Way::None:
            break;
        }
    }

    // The last one stands in a light of his own.
    void glow(double now)
    {
        WorldLight::Sight s;
        if (g.fighters.empty() || !WorldLight::sight(s))
        {
            return;
        }
        for (const One& f : g.fighters)
        {
            const cObject* const o = f.champion ? still(f.id, f.object, f.type) : nullptr;
            if (o)
            {
                const double column = o->x / kTile, row = o->y / kTile;
                const float lit = 0.62f + 0.10f * static_cast<float>(std::sin(now * 5.3)) + 0.05f * static_cast<float>(std::sin(now * 13.1));
                const float color[3] = {1.0f * lit, 0.36f * lit, 0.12f * lit};
                WorldLight::lantern(kLanterns + 0x40, static_cast<float>((48.0 * (column - row) - s.x) / s.zoom), static_cast<float>((24.0 * (column + row) - s.y) / s.zoom), 60.0f / s.zoom,
                    300.0f, color);
            }
        }
    }
}

const Arena::Now& Arena::now()
{
    return g.now;
}

bool Arena::fights(const void* creature)
{
    return std::ranges::any_of(g.fighters, [creature](const One& f) { return f.object == creature; }) ||
        (g.kept.state != Nothing && std::ranges::find(g.fallen, creature) != g.fallen.end());
}

int Arena::blow(const void* striker, const void* struck, int does)
{
    return striker && struck && struck == g_fought.load(std::memory_order_relaxed) ? std::min(does, g_most.load(std::memory_order_relaxed)) : does;
}

Arena::Words Arena::onTheMap()
{
    const int wait = rests();
    return {sayWide(kNews, {Happenings::narrow(Language::text(kBellevue))}),
        wait ? sayWide(kReady, {std::to_string(wait)}) : sayWide(kEntry, {Happenings::large(kPrice), Happenings::large(kPrize)}), sayWide(kSoFar, {std::to_string(g.kept.won)})};
}

bool Arena::wanted()
{
    return GameFiles::adds(Config::render.arena);
}

void Arena::install()
{
    if (!Creatures::install() || !LeftOut::install() || !Talk::install())
    {
        LOG("Arena: what is needed was not found in this build, it stays closed");
        return;
    }
    LeftOut::ask(&ours);
    Talk::add({Talk::kFirst, &sign, &page, &answer});
    if (Sig::resolve(kSigs) != 0 || !Patch::hook(g_origBehaves, g_behaves.address, &hookBehaves, "what a creature does by what it is"))
    {
        LOG("Arena: the people on the stands do as they like");
    }
    g.installed = true;
}

void Arena::frame()
{
    if (!g.installed)
    {
        return;
    }
    const double now = seconds(), passed = std::clamp(now - g.before, 0.0, 0.25);
    g.before = now;
    if (const uint32_t loads = Resolution::loads(); std::exchange(g.loads, loads) != loads)
    {
        forget();                       // those who went with the last world did not fall: nobody wins a fight by loading a savegame
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects ? objects->hero() : nullptr;
    float minutes = 0.0f;
    int day = 0;
    if (!hero || !WorldLight::clock(minutes, day))
    {
        g_fought = nullptr;
        forget();
        return;
    }
    if (!wanted() || !GameScript::there() || !GameScript::alone())
    {
        g_fought = nullptr;
        drop();
        return;
    }
    g_most = std::max(hero->maxHealth * kMostOfHim / 100, 1);
    g_fought = g.kept.state == Fighting && g.round ? hero : nullptr;
    shine(g.portals, now, kLanterns, &ours);
    glow(now);
    hearStands(now);
    if (Addr::getPauseState.address && *Addr::getPauseState())
    {
        return;
    }
    g.clock = day * 1440.0 + minutes;
    g.played += passed;
    walk(hero, now);
    if (g.kept.state == Fighting && g.round && g.way != Way::Dark && !g.over)
    {
        fight(hero, passed, now);
    }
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
    if (const Kept is = read(); !(is == g.kept))
    {
        forget();
        g.kept = is;
        LOG("Arena: this savegame has won {}, state {}, rests until {}", is.won, is.state, is.rest);
        if (is.state == Fighting)
        {
            Kept k = is;
            k.state = Nothing;
            keep(k);
            reward(hero, kPrice, 0);
            tell(sayWide(kOff), say(kBack, {Happenings::large(kPrice)}));
            if (inPit(hero))
            {
                go(false, now);
            }
        }
    }
    master(hero);
    if (g.over)
    {
        leave(hero, now);
    }
    if (g.asked)
    {
        g.asked = false;
        pay(hero, now);
    }
    if (g.kept.state == Inside && g.way == Way::None)
    {
        const float way = gap(hero, kGallery.column + 0.5f, kGallery.row + 0.5f);
        g.free = g.free || way > 3.0f || now - g.ended > 8.0;
        if (!inPit(hero))
        {
            Kept k = g.kept;
            k.state = Nothing;
            keep(k);
            Happenings::clear(Happenings::Which::Arena);
        }
        else if (g.free && way < 1.6f)
        {
            go(false, now);
        }
        if (!g.crowd.empty() && now - g.ended > 6.0)
        {
            if (now - g.ended < 25.0)
            {
                call(Call::Cheers, now);
            }
            else
            {
                hush(false);
            }
        }
    }
    if (!g.kept.told && g.played > 4.0 && !dead(hero) && gap(hero, kMasterAt.column, kMasterAt.row) < 60.0f && Happenings::heard() && g.news.empty())
    {
        Kept k = g.kept;
        k.told = true;
        keep(k);
        tell(sayWide(kNews, {Happenings::narrow(Language::text(kBellevue))}), say(kWhere));
    }

    const float done = g.now.done;
    g.now = {g.kept.state == Fighting && g.round ? Stage::Fight : g.kept.state == Inside ? Stage::Over : Stage::None, g.kept.told, g.kept.won, rests(), g.slain, all(), done,
        static_cast<int>(std::ceil(std::max(0.0, g.left))), sayWide(kChallenge, {std::to_string(number())})};
    if (g.now.stage == Stage::Fight && g.round == kRounds)
    {
        g.now.title = nameOf(kind().champion.type);
    }
    if (g.now.stage == Stage::Fight)
    {
        show(kFallen, {std::to_string(number()), std::to_string(g.slain), std::to_string(all())}, kPitColumn, kPitRow);
    }
    else if (g.now.stage == Stage::Over)
    {
        show(kLeave, {}, kGallery.column + 0.5, kGallery.row + 0.5);
    }
}
