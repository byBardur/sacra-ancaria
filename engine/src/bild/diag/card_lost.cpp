#include "diag/card_lost.h"
#include "crash_dump.h"
#include "diag/power.h"
#include "diag/rescue.h"
#include "ddrawrhi/context.h"
#include "game/language.h"
#include "instance.h"
#include "log.h"
#include "rhi/pipeline_cache.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

namespace
{
    // In the order of Language::ofOurs. What happened; the first time what the game does about it, after that what the player can do.
    constexpr const wchar_t* kStopped[] = {
        L"The graphics card stopped responding and the picture froze. The game has to close: next time you continue from your "
        L"last save.",
        L"La scheda video ha smesso di rispondere e l'immagine si \u00E8 fermata. Il gioco deve chiudersi: la prossima volta si "
        L"riparte dall'ultimo salvataggio.",
        L"Die Grafikkarte antwortet nicht mehr, und das Bild ist stehen geblieben. Das Spiel muss beendet werden; beim "
        L"n\u00E4chsten Mal geht es beim letzten Speicherstand weiter.",
        L"La carte graphique ne r\u00E9pond plus et l'image s'est fig\u00E9e. Le jeu doit se fermer\u00A0; la prochaine fois, "
        L"vous reprendrez \u00E0 votre derni\u00E8re sauvegarde.",
        L"La tarjeta gr\u00E1fica ha dejado de responder y la imagen se ha quedado parada. El juego tiene que cerrarse; la "
        L"pr\u00F3xima vez se contin\u00FAa desde la \u00FAltima partida guardada.",
        L"Karta graficzna przesta\u0142a odpowiada\u0107 i obraz si\u0119 zatrzyma\u0142. Gra musi si\u0119 "
        L"zamkn\u0105\u0107: nast\u0119pnym razem zaczniesz od ostatniego zapisu.",
        L"A videok\u00E1rtya nem v\u00E1laszol, \u00E9s a k\u00E9p meg\u00E1llt. A j\u00E1t\u00E9knak be kell "
        L"z\u00E1rulnia: legk\u00F6zelebb az utols\u00F3 ment\u00E9st\u0151l folytathatod.",
        L"\u0412\u0438\u0434\u0435\u043E\u043A\u0430\u0440\u0442\u0430 "
        L"\u043F\u0435\u0440\u0435\u0441\u0442\u0430\u043B\u0430 \u043E\u0442\u0432\u0435\u0447\u0430\u0442\u044C, \u0438 "
        L"\u0438\u0437\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0437\u0430\u0441\u0442\u044B\u043B\u043E. "
        L"\u0418\u0433\u0440\u0430 \u0434\u043E\u043B\u0436\u043D\u0430 "
        L"\u0437\u0430\u043A\u0440\u044B\u0442\u044C\u0441\u044F: \u0432 "
        L"\u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0438\u0439 \u0440\u0430\u0437 \u0432\u044B "
        L"\u043F\u0440\u043E\u0434\u043E\u043B\u0436\u0438\u0442\u0435 \u0441 "
        L"\u043F\u043E\u0441\u043B\u0435\u0434\u043D\u0435\u0433\u043E "
        L"\u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F.",
        L"Grafick\u00E1 karta p\u0159estala odpov\u00EDdat a obraz zamrzl. Hra se mus\u00ED ukon\u010Dit: "
        L"p\u0159\u00ED\u0161t\u011B budete pokra\u010Dovat od posledn\u00ED ulo\u017Een\u00E9 pozice.",
        L"A placa de v\u00EDdeo parou de responder e a imagem congelou. O jogo precisa fechar: da pr\u00F3xima vez "
        L"voc\u00EA continua do \u00FAltimo jogo salvo.",
        L"\u30B0\u30E9\u30D5\u30A3\u30C3\u30AF\u30AB\u30FC\u30C9\u304C\u5FDC\u7B54\u3057\u306A\u304F\u306A\u308A\u3001"
        L"\u753B\u9762\u304C\u6B62\u307E\u308A\u307E\u3057\u305F\u3002\u30B2\u30FC\u30E0\u3092\u7D42\u4E86\u3059\u308B"
        L"\u5FC5\u8981\u304C\u3042\u308A\u307E\u3059\u3002\u6B21\u306F\u6700\u5F8C\u306E\u30BB\u30FC\u30D6\u304B\u3089"
        L"\u7D9A\u3051\u3089\u308C\u307E\u3059\u3002",
    };
    // The same, when the game could still save.
    constexpr const wchar_t* kSaved[] = {
        L"The graphics card stopped responding and the picture froze. The game has to close, but it could still save: "
        L"next time load \u201CSacra Ancaria\u201D, the newest of your saves.",
        L"La scheda video ha smesso di rispondere e l'immagine si \u00E8 fermata. Il gioco deve chiudersi, ma ha fatto in "
        L"tempo a salvare: la prossima volta carica \u00ABSacra Ancaria\u00BB, il pi\u00F9 recente dei tuoi salvataggi.",
        L"Die Grafikkarte antwortet nicht mehr, und das Bild ist stehen geblieben. Das Spiel muss beendet werden, konnte "
        L"aber noch speichern: Beim n\u00E4chsten Mal geht es mit \u201ESacra Ancaria\u201C weiter, dem neuesten "
        L"Speicherstand.",
        L"La carte graphique ne r\u00E9pond plus et l'image s'est fig\u00E9e. Le jeu doit se fermer, mais il a eu le "
        L"temps de sauvegarder : la prochaine fois, chargez \u00AB Sacra Ancaria \u00BB, la plus r\u00E9cente de vos "
        L"sauvegardes.",
        L"La tarjeta gr\u00E1fica ha dejado de responder y la imagen se ha quedado parada. El juego tiene que cerrarse, "
        L"pero ha tenido tiempo de guardar: la pr\u00F3xima vez carga \u00ABSacra Ancaria\u00BB, la m\u00E1s reciente de "
        L"tus partidas guardadas.",
        L"Karta graficzna przesta\u0142a odpowiada\u0107 i obraz si\u0119 zatrzyma\u0142. Gra musi si\u0119 "
        L"zamkn\u0105\u0107, ale zd\u0105\u017Cy\u0142a jeszcze zapisa\u0107 stan: nast\u0119pnym razem wczytaj "
        L"\u201ESacra Ancaria\u201D, najnowszy z twoich zapis\u00F3w.",
        L"A videok\u00E1rtya nem v\u00E1laszol, \u00E9s a k\u00E9p meg\u00E1llt. A j\u00E1t\u00E9knak be kell "
        L"z\u00E1rulnia, de m\u00E9g siker\u00FClt mentenie: legk\u00F6zelebb t\u00F6ltsd be a \u201ESacra Ancaria\u201D "
        L"nev\u0171 ment\u00E9st, ez a leg\u00FAjabb.",
        L"\u0412\u0438\u0434\u0435\u043E\u043A\u0430\u0440\u0442\u0430 "
        L"\u043F\u0435\u0440\u0435\u0441\u0442\u0430\u043B\u0430 \u043E\u0442\u0432\u0435\u0447\u0430\u0442\u044C, \u0438 "
        L"\u0438\u0437\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0437\u0430\u0441\u0442\u044B\u043B\u043E. "
        L"\u0418\u0433\u0440\u0430 \u0434\u043E\u043B\u0436\u043D\u0430 "
        L"\u0437\u0430\u043A\u0440\u044B\u0442\u044C\u0441\u044F, \u043D\u043E \u043E\u043D\u0430 "
        L"\u0443\u0441\u043F\u0435\u043B\u0430 \u0441\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C\u0441\u044F: \u0432 "
        L"\u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0438\u0439 \u0440\u0430\u0437 "
        L"\u0437\u0430\u0433\u0440\u0443\u0437\u0438\u0442\u0435 \u00ABSacra Ancaria\u00BB, "
        L"\u0441\u0430\u043C\u043E\u0435 \u043D\u043E\u0432\u043E\u0435 \u0438\u0437 \u0432\u0430\u0448\u0438\u0445 "
        L"\u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u0439.",
        L"Grafick\u00E1 karta p\u0159estala odpov\u00EDdat a obraz zamrzl. Hra se mus\u00ED ukon\u010Dit, ale "
        L"je\u0161t\u011B stihla ulo\u017Eit pozici: p\u0159\u00ED\u0161t\u011B na\u010Dt\u011Bte \u201ESacra "
        L"Ancaria\u201C, nejnov\u011Bj\u0161\u00ED z va\u0161ich ulo\u017Een\u00FDch pozic.",
        L"A placa de v\u00EDdeo parou de responder e a imagem congelou. O jogo precisa fechar, mas ainda conseguiu "
        L"salvar: da pr\u00F3xima vez carregue \u201CSacra Ancaria\u201D, o mais recente dos seus jogos salvos.",
        L"\u30B0\u30E9\u30D5\u30A3\u30C3\u30AF\u30AB\u30FC\u30C9\u304C\u5FDC\u7B54\u3057\u306A\u304F\u306A\u308A\u3001"
        L"\u753B\u9762\u304C\u6B62\u307E\u308A\u307E\u3057\u305F\u3002\u30B2\u30FC\u30E0\u3092\u7D42\u4E86\u3059\u308B"
        L"\u5FC5\u8981\u304C\u3042\u308A\u307E\u3059\u304C\u3001\u305D\u306E\u524D\u306B\u30BB\u30FC\u30D6\u3067\u304D"
        L"\u307E\u3057\u305F\u3002\u6B21\u56DE\u306F\u4E00\u756A\u65B0\u3057\u3044\u30BB\u30FC\u30D6\u300CSacra "
        L"Ancaria\u300D\u3092\u30ED\u30FC\u30C9\u3057\u3066\u304F\u3060\u3055\u3044\u3002",
    };
    constexpr const wchar_t* kDriver[] = {
        L"A newer driver for the graphics card can help.",
        L"Pu\u00F2 aiutare un driver pi\u00F9 recente della scheda video.",
        L"Ein neuerer Treiber f\u00FCr die Grafikkarte kann helfen.",
        L"Un pilote plus r\u00E9cent pour la carte graphique peut aider.",
        L"Puede ayudar un controlador m\u00E1s reciente de la tarjeta gr\u00E1fica.",
        L"Pom\u00F3c mo\u017Ce nowszy sterownik karty graficznej.",
        L"Egy \u00FAjabb videok\u00E1rtya-illeszt\u0151program seg\u00EDthet.",
        L"\u041C\u043E\u0436\u0435\u0442 \u043F\u043E\u043C\u043E\u0447\u044C \u0431\u043E\u043B\u0435\u0435 "
        L"\u043D\u043E\u0432\u044B\u0439 \u0434\u0440\u0430\u0439\u0432\u0435\u0440 "
        L"\u0432\u0438\u0434\u0435\u043E\u043A\u0430\u0440\u0442\u044B.",
        L"Pomoci m\u016F\u017Ee nov\u011Bj\u0161\u00ED ovlada\u010D grafick\u00E9 karty.",
        L"Um driver mais recente da placa de v\u00EDdeo pode ajudar.",
        L"\u30B0\u30E9\u30D5\u30A3\u30C3\u30AF\u30AB\u30FC\u30C9\u306E\u30C9\u30E9\u30A4\u30D0\u30FC\u3092\u65B0\u3057"
        L"\u304F\u3059\u308B\u3068\u76F4\u308B\u3053\u3068\u304C\u3042\u308A\u307E\u3059\u3002",
    };
    constexpr const wchar_t* kCareful[] = {
        L"From the next start on the game uses the card more carefully. If it happens again, this message will offer you "
        L"another way out.",
        L"Dal prossimo avvio il gioco user\u00E0 la scheda con pi\u00F9 prudenza. Se dovesse succedere ancora, questo messaggio "
        L"ti proporr\u00E0 un'altra soluzione.",
        L"Ab dem n\u00E4chsten Start geht das Spiel vorsichtiger mit der Karte um. Falls es noch einmal passiert, bietet diese "
        L"Meldung einen anderen Ausweg an.",
        L"D\u00E8s le prochain d\u00E9marrage, le jeu utilisera la carte avec plus de prudence. Si cela se reproduit, ce "
        L"message vous proposera une autre solution.",
        L"A partir del pr\u00F3ximo inicio el juego usar\u00E1 la tarjeta con m\u00E1s cuidado. Si vuelve a ocurrir, este "
        L"mensaje te ofrecer\u00E1 otra soluci\u00F3n.",
        L"Od nast\u0119pnego uruchomienia gra b\u0119dzie ostro\u017Cniej korzysta\u0107 z karty. Je\u015Bli to si\u0119 "
        L"powt\u00F3rzy, ten komunikat zaproponuje inne rozwi\u0105zanie.",
        L"A k\u00F6vetkez\u0151 ind\u00EDt\u00E1st\u00F3l a j\u00E1t\u00E9k \u00F3vatosabban haszn\u00E1lja a "
        L"k\u00E1rty\u00E1t. Ha \u00FAjra el\u0151fordul, ez az \u00FCzenet m\u00E1s megold\u00E1st k\u00EDn\u00E1l.",
        L"\u0421\u043E \u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0435\u0433\u043E "
        L"\u0437\u0430\u043F\u0443\u0441\u043A\u0430 \u0438\u0433\u0440\u0430 \u0431\u0443\u0434\u0435\u0442 "
        L"\u043E\u0431\u0440\u0430\u0449\u0430\u0442\u044C\u0441\u044F \u0441 \u043A\u0430\u0440\u0442\u043E\u0439 "
        L"\u043E\u0441\u0442\u043E\u0440\u043E\u0436\u043D\u0435\u0435. \u0415\u0441\u043B\u0438 \u044D\u0442\u043E "
        L"\u043F\u043E\u0432\u0442\u043E\u0440\u0438\u0442\u0441\u044F, \u044D\u0442\u043E "
        L"\u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435 \u043F\u0440\u0435\u0434\u043B\u043E\u0436\u0438\u0442 "
        L"\u0434\u0440\u0443\u0433\u043E\u0439 \u0432\u044B\u0445\u043E\u0434.",
        L"Od p\u0159\u00ED\u0161t\u00EDho spu\u0161t\u011Bn\u00ED bude hra s kartou zach\u00E1zet opatrn\u011Bji. Pokud "
        L"se to stane znovu, tato zpr\u00E1va nab\u00EDdne jin\u00E9 \u0159e\u0161en\u00ED.",
        L"A partir do pr\u00F3ximo in\u00EDcio o jogo vai usar a placa com mais cuidado. Se acontecer de novo, esta "
        L"mensagem vai oferecer outra sa\u00EDda.",
        L"\u6B21\u306E\u8D77\u52D5\u304B\u3089\u3001\u30B2\u30FC\u30E0\u306F\u30B0\u30E9\u30D5\u30A3\u30C3\u30AF\u30AB"
        L"\u30FC\u30C9\u3092\u3088\u308A\u614E\u91CD\u306B\u4F7F\u3044\u307E\u3059\u3002\u3082\u3046\u4E00\u5EA6\u8D77"
        L"\u304D\u305F\u5834\u5408\u306F\u3001\u3053\u306E\u30E1\u30C3\u30BB\u30FC\u30B8\u3067\u5225\u306E\u65B9\u6CD5"
        L"\u3092\u3054\u6848\u5185\u3057\u307E\u3059\u3002",
    };
    constexpr const wchar_t* kAgain[] = {
        L"If this keeps happening, the game can use Direct3D 9 from the next start on. It then looks like the original, without "
        L"the new light and the new pictures; \u201CRepair\u201D in the launcher brings them back.\n\nUse Direct3D 9 from the "
        L"next start on?",
        L"Se continua a succedere, dal prossimo avvio il gioco pu\u00F2 usare Direct3D 9. Ha allora l'aspetto dell'originale, "
        L"senza la luce e le immagini nuove; per riaverle basta \u00ABRipara\u00BB nel launcher.\n\nUsare Direct3D 9 dal "
        L"prossimo avvio?",
        L"Passiert das immer wieder, kann das Spiel ab dem n\u00E4chsten Start Direct3D 9 verwenden. Es sieht dann aus wie das "
        L"Original, ohne das neue Licht und die neuen Bilder; \u201EReparieren\u201C im Launcher bringt sie zur\u00FCck.\n\nAb "
        L"dem n\u00E4chsten Start Direct3D 9 verwenden?",
        L"Si cela se reproduit, le jeu peut utiliser Direct3D 9 d\u00E8s le prochain d\u00E9marrage. Il a alors l'aspect de "
        L"l'original, sans la nouvelle lumi\u00E8re ni les nouvelles images\u00A0; \u00AB\u00A0R\u00E9parer\u00A0\u00BB dans le "
        L"launcher les r\u00E9tablit.\n\nUtiliser Direct3D 9 d\u00E8s le prochain d\u00E9marrage\u00A0?",
        L"Si sigue ocurriendo, el juego puede usar Direct3D 9 a partir del pr\u00F3ximo inicio. Se ve entonces como el "
        L"original, sin la luz ni las im\u00E1genes nuevas; \u00ABReparar\u00BB en el launcher las devuelve.\n\n\u00BFUsar "
        L"Direct3D 9 a partir del pr\u00F3ximo inicio?",
        L"Je\u015Bli b\u0119dzie si\u0119 to powtarza\u0107, gra mo\u017Ce od nast\u0119pnego uruchomienia "
        L"u\u017Cywa\u0107 Direct3D 9. Wygl\u0105da wtedy jak orygina\u0142, bez nowego \u015Bwiat\u0142a i nowych "
        L"obraz\u00F3w; przywr\u00F3ci je \u201ENapraw\u201D w launcherze.\n\nU\u017Cywa\u0107 Direct3D 9 od "
        L"nast\u0119pnego uruchomienia?",
        L"Ha ez ism\u00E9tl\u0151dik, a j\u00E1t\u00E9k a k\u00F6vetkez\u0151 ind\u00EDt\u00E1st\u00F3l Direct3D 9-et "
        L"haszn\u00E1lhat. Ilyenkor \u00FAgy n\u00E9z ki, mint az eredeti, az \u00FAj f\u00E9nyek \u00E9s az \u00FAj "
        L"k\u00E9pek n\u00E9lk\u00FCl; a launcher \u201EJav\u00EDt\u00E1s\u201D gombja visszahozza \u0151ket.\n\n"
        L"Haszn\u00E1ljon Direct3D 9-et a k\u00F6vetkez\u0151 ind\u00EDt\u00E1st\u00F3l?",
        L"\u0415\u0441\u043B\u0438 \u044D\u0442\u043E \u0431\u0443\u0434\u0435\u0442 "
        L"\u043F\u043E\u0432\u0442\u043E\u0440\u044F\u0442\u044C\u0441\u044F, \u0441\u043E "
        L"\u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0435\u0433\u043E \u0437\u0430\u043F\u0443\u0441\u043A\u0430 "
        L"\u0438\u0433\u0440\u0430 \u043C\u043E\u0436\u0435\u0442 "
        L"\u0438\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C Direct3D 9. "
        L"\u0422\u043E\u0433\u0434\u0430 \u043E\u043D\u0430 \u0432\u044B\u0433\u043B\u044F\u0434\u0438\u0442 "
        L"\u043A\u0430\u043A \u043E\u0440\u0438\u0433\u0438\u043D\u0430\u043B, \u0431\u0435\u0437 "
        L"\u043D\u043E\u0432\u043E\u0433\u043E \u0441\u0432\u0435\u0442\u0430 \u0438 \u043D\u043E\u0432\u044B\u0445 "
        L"\u0438\u0437\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0439; \u0432\u0435\u0440\u043D\u0443\u0442\u044C "
        L"\u0438\u0445 \u043C\u043E\u0436\u043D\u043E \u043A\u043D\u043E\u043F\u043A\u043E\u0439 "
        L"\u00AB\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C\u00BB \u0432 "
        L"\u043B\u0430\u0443\u043D\u0447\u0435\u0440\u0435.\n\n"
        L"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C Direct3D 9 \u0441\u043E "
        L"\u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0435\u0433\u043E \u0437\u0430\u043F\u0443\u0441\u043A\u0430?",
        L"Pokud se to bude opakovat, m\u016F\u017Ee hra od p\u0159\u00ED\u0161t\u00EDho spu\u0161t\u011Bn\u00ED "
        L"pou\u017E\u00EDvat Direct3D 9. Vypad\u00E1 pak jako origin\u00E1l, bez nov\u00E9ho sv\u011Btla a nov\u00FDch "
        L"obraz\u016F; vr\u00E1t\u00ED je \u201EOpravit\u201C v launcheru.\n\nPou\u017E\u00EDvat Direct3D 9 od "
        L"p\u0159\u00ED\u0161t\u00EDho spu\u0161t\u011Bn\u00ED?",
        L"Se isso continuar acontecendo, o jogo pode usar Direct3D 9 a partir do pr\u00F3ximo in\u00EDcio. Ele fica "
        L"ent\u00E3o como o original, sem a nova luz e as novas imagens; \u201CReparar\u201D no launcher traz tudo de "
        L"volta.\n\nUsar Direct3D 9 a partir do pr\u00F3ximo in\u00EDcio?",
        L"\u3053\u306E\u554F\u984C\u304C\u7D9A\u304F\u3088\u3046\u306A\u3089\u3001\u6B21\u306E\u8D77\u52D5\u304B\u3089Dire"
        L"ct3D 9\u3092\u4F7F\u3046\u3053\u3068\u304C\u3067\u304D\u307E\u3059\u3002\u305D\u306E\u3068\u304D\u306F\u65B0"
        L"\u3057\u3044\u5149\u3082\u65B0\u3057\u3044\u753B\u50CF\u3082\u306A\u3044\u3001\u30AA\u30EA\u30B8\u30CA\u30EB"
        L"\u306E\u898B\u305F\u76EE\u306B\u306A\u308A\u307E\u3059\u3002\u30E9\u30F3\u30C1\u30E3\u30FC\u306E\u300C\u4FEE"
        L"\u5FA9\u300D\u3067\u5143\u306B\u623B\u305B\u307E\u3059\u3002\n\n\u6B21\u306E\u8D77\u52D5\u304B\u3089Direct3D 9"
        L"\u3092\u4F7F\u3044\u307E\u3059\u304B\uFF1F",
    };

    // What other programs put into this one (overlays, recorders): the names alone, their folders can carry the player's.
    std::string guests()
    {
        HMODULE modules[1024] = {};
        DWORD bytes = 0;
        K32EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes);
        const auto folder = [](std::wstring path, bool file) {
            path = file ? path.substr(0, path.find_last_of(L'\\') + 1) : path + L"\\";
            CharLowerBuffW(path.data(), static_cast<DWORD>(path.size()));
            return path;
        };
        wchar_t path[MAX_PATH] = {};
        GetWindowsDirectoryW(path, MAX_PATH);
        const std::wstring windows = folder(path, false);
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        const std::wstring game = folder(path, true);
        std::string names;
        for (size_t i = 0; i < std::min<size_t>(bytes / sizeof(HMODULE), std::size(modules)); ++i)
        {
            const std::wstring_view file(path, GetModuleFileNameW(modules[i], path, MAX_PATH));
            const std::wstring at = folder(std::wstring(file), true);
            if (!file.empty() && !at.starts_with(windows) && !at.starts_with(game))
            {
                names += names.empty() ? "" : ", ";
                for (const wchar_t c : file.substr(file.find_last_of(L'\\') + 1))
                {
                    names += c < 0x80 ? static_cast<char>(c) : '?';
                }
            }
        }
        return names.empty() ? "none" : names;
    }

    // The box opens in the middle of the monitor the game is on.
    HMONITOR g_monitor = nullptr;

    LRESULT CALLBACK placeBox(int code, WPARAM window, LPARAM lParam)
    {
        const LRESULT result = CallNextHookEx(nullptr, code, window, lParam);
        RECT box = {};
        MONITORINFO on = {sizeof(on)};
        if (code == HCBT_ACTIVATE && GetWindowRect(reinterpret_cast<HWND>(window), &box) && GetMonitorInfoW(g_monitor, &on))
        {
            g_monitor = nullptr;    // once: then it is where the player pulls it
            SetWindowPos(reinterpret_cast<HWND>(window), nullptr, (on.rcWork.left + on.rcWork.right - (box.right - box.left)) / 2,
                (on.rcWork.top + on.rcWork.bottom - (box.bottom - box.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return result;
    }

    // The second sentence only when it is true: the third time the box offers something, not the second.
    std::wstring carefully(int language)
    {
        const std::wstring all = kCareful[language];
        const size_t full = all.find(L'\u3002'), end = full != std::wstring::npos ? full : all.find(L". ");
        return Config::ddraw.careful > 0 || end == std::wstring::npos ? all : all.substr(0, end + 1);
    }

    // On the game's thread, which stands still meanwhile: nobody hurts a hero whose player sees nothing.
    void end(HWND game, bool saved)
    {
        LOG("Graphics card lost: the game ends");
        // From the second time on: carefully, more carefully, and then the way without the new light.
        const bool again = Config::ddraw.careful > 1;
        bool direct3d9 = false;
        if (!Instance::automation())
        {
            g_monitor = MonitorFromWindow(game, MONITOR_DEFAULTTOPRIMARY);
            ClipCursor(nullptr);
            const int language = Language::ofOurs(Language::code());
            const std::wstring text = std::wstring((saved ? kSaved : kStopped)[language]) + L"\n\n" +
                (again ? std::wstring(kDriver[language]) + L" " + kAgain[language] : carefully(language) + L"\n\n" + kDriver[language]);
            const auto ask = [&direct3d9, again, &text] {
                const HHOOK hook = SetWindowsHookExW(WH_CBT, &placeBox, nullptr, GetCurrentThreadId());
                direct3d9 = MessageBoxW(nullptr, text.c_str(), L"Sacra Ancaria",
                    (again ? MB_YESNO | MB_DEFBUTTON2 : MB_OK) | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND) == IDYES;
                UnhookWindowsHookEx(hook);
            };
            try
            {
                std::thread box(ask);
                HANDLE answered = box.native_handle();
                // What Windows tells the game's window directly still gets through, and its keyboard hook doesn't hold up everybody's keys.
                while (MsgWaitForMultipleObjects(1, &answered, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
                {
                    MSG message;
                    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
                }
                box.join();
            }
            catch (const std::system_error&)    // no room for one more thread
            {
                ask();
            }
        }
        if (direct3d9)
        {
            const bool written = WritePrivateProfileStringW(L"DDraw", L"Backend", L"d3d9", ConfigFile::path().c_str()) != 0;
            LOG("Graphics card lost: Direct3D 9 from the next start on{}", written ? "" : ", but SacredBild.ini could not be written");
        }
        // Not ExitProcess: the driver's own end can wait for the card that is gone.
        TerminateProcess(GetCurrentProcess(), 0);
    }

    // The loss is seen when a frame is to be shown, on the game's thread. What it still can do is save, to a new number (Rescue): that takes the
    // game a frame or two, which nobody sees, and comes to `lost` again.
    HWND g_game = nullptr;
    ULONGLONG g_since = 0;
    std::atomic<bool> g_ending{false};

    void endOnce(bool saved)
    {
        if (!g_ending.exchange(true))
        {
            end(g_game, saved);
        }
        Sleep(INFINITE);        // another thread shows the box
    }

    // The game fell while it saved: the player hears of the card all the same.
    void fell()
    {
        Rescue::giveUp();
        endOnce(false);
    }

    void lost(HWND game)
    {
        constexpr ULONGLONG kPatience = 8000;
        if (g_ending)
        {
            return;     // its own box draws nothing, but the game's window may be asked to
        }
        if (!g_since)
        {
            g_game = game;
            g_since = GetTickCount64();
            LOG("Graphics card lost. Other programs' modules in the game: {}", guests());
            Power::note("when the card was lost");
            CrashDump::then(&fell);
            if (Rescue::ask())
            {
                return;
            }
        }
        const Rescue::State state = Rescue::state();
        if (state == Rescue::State::Writing && GetTickCount64() - g_since < kPatience)
        {
            return;
        }
        if (state == Rescue::State::Writing)
        {
            Rescue::giveUp();
        }
        endOnce(state == Rescue::State::Written);
    }

    // The beginning and the end of a log.
    std::string read(const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        constexpr DWORD kStart = 64 * 1024, kEnd = 1024 * 1024;
        std::string text(kStart + kEnd, '\0');
        DWORD start = 0, end = 0;
        LARGE_INTEGER size = {}, at = {};
        ReadFile(file, text.data(), kStart, &start, nullptr);
        if (GetFileSizeEx(file, &size) && size.QuadPart > start)
        {
            at.QuadPart = std::max<LONGLONG>(size.QuadPart - kEnd, start);
            if (SetFilePointerEx(file, at, nullptr, FILE_BEGIN))
            {
                ReadFile(file, text.data() + start, kEnd, &end, nullptr);
            }
        }
        CloseHandle(file);
        text.resize(start + end);
        return text;
    }

    // The second of the day a line of a log begins with; -1: it has none.
    int secondAt(const std::string& log, size_t line)
    {
        int h = 0, m = 0, s = 0;
        return sscanf_s(log.c_str() + line, "%d:%d:%d", &h, &m, &s) == 3 ? h * 3600 + m * 60 + s : -1;
    }

    // Whether the run of this log fell inside the graphics driver, or inside Direct3D on its way there, in its first moments.
    bool fellInDriver(const std::string& log)
    {
        constexpr int kFirstMoments = 90, kDay = 24 * 3600;
        constexpr std::string_view kDrivers[] = {"igd", "igc", "igvk", "nvwgf2um", "nvd3dum", "nvldumd", "nvgpucomp", "amdxc", "amdxn", "amdxx",
            "atidxx", "atiumd", "qcdx", "d3d12", "d3dscache", "dxgi", "dxcore"};
        const size_t crash = log.find("CRASH: exception ");
        const size_t at = crash == std::string::npos ? crash : log.find(" at ", crash);
        if (at == std::string::npos)
        {
            return false;
        }
        std::string where = log.substr(at + 4, 24);
        std::transform(where.begin(), where.end(), where.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (std::none_of(std::begin(kDrivers), std::end(kDrivers), [&where](std::string_view driver) { return where.starts_with(driver); }))
        {
            return false;
        }
        const int began = secondAt(log, 0), fell = secondAt(log, log.rfind('\n', crash) + 1);
        return began >= 0 && fell >= 0 && (fell - began + kDay) % kDay < kFirstMoments;
    }

    constexpr char kAfterFall[] = "The run before fell inside the graphics driver";

    // How carefully the card is used is in SacredBild.ini ([DDraw] Careful), and here too: who clears the mods of others away deletes that file with them, the launcher
    // writes a new one, and a card that had gone on for hours stopped again within two minutes.
    std::wstring g_known;

    void remember(const std::string& log)
    {
        constexpr std::string_view kAdapter = "adapter ";
        const size_t at = log.find(kAdapter);
        const size_t end = at == std::string::npos ? at : log.find(" (", at);
        if (end != std::string::npos && end - at < 120)
        {
            const std::string name = log.substr(at + kAdapter.size(), end - at - kAdapter.size());
            WritePrivateProfileStringW(L"Card", L"Name", std::wstring(name.begin(), name.end()).c_str(), g_known.c_str());
        }
        WritePrivateProfileStringW(L"Card", L"Careful", std::to_wstring(Config::ddraw.careful).c_str(), g_known.c_str());
    }

    // A SacredBild.ini that says nothing of it is a new one; a 0 in it is somebody's own wish.
    void asBefore()
    {
        const std::wstring& ini = ConfigFile::path();
        wchar_t said[8] = {};
        GetPrivateProfileStringW(L"DDraw", L"Careful", L"", said, static_cast<DWORD>(std::size(said)), ini.c_str());
        const int known = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Card", L"Careful", 0, g_known.c_str())), 0, 2);
        if (!said[0] && known)
        {
            Config::ddraw.careful = known;
            WritePrivateProfileStringW(L"DDraw", L"Careful", std::to_wstring(known).c_str(), ini.c_str());
            LOG("This graphics card has stopped before: it is used carefully, step {}, although SacredBild.ini is a new one", known);
        }
        else if (Config::ddraw.careful > known)     // from a version that did not keep it here
        {
            WritePrivateProfileStringW(L"Card", L"Careful", std::to_wstring(Config::ddraw.careful).c_str(), g_known.c_str());
        }
    }

    // At once to the next way: a game that does not open is not opened a third and a fourth time.
    void afterFall(const std::wstring& gameDir)
    {
        const std::wstring& ini = ConfigFile::path();
        const int falls = GetPrivateProfileIntW(L"DDraw", L"Falls", 0, ini.c_str()) + 1;
        WritePrivateProfileStringW(L"DDraw", L"Falls", std::to_wstring(falls).c_str(), ini.c_str());
        Rhi::PipelineCache::forget();
        if (falls > 1)
        {
            WritePrivateProfileStringW(L"DDraw", L"Backend", L"d3d9", ini.c_str());
            LOG("{} again, although the card was used carefully: Direct3D 9 from now on ([DDraw] Backend)", kAfterFall);
            ConfigFile::load(gameDir);
            return;
        }
        Config::ddraw.careful = std::max(Config::ddraw.careful, 1);
        WritePrivateProfileStringW(L"DDraw", L"Careful", std::to_wstring(Config::ddraw.careful).c_str(), ini.c_str());
        LOG("{}: from now on the card is used carefully ([DDraw] Careful), and its pipelines are made anew", kAfterFall);
    }
}

bool CardLost::driverFell(const std::wstring& gameDir)
{
    return fellInDriver(read(Instance::logPath(gameDir, L"SacredBild.log")));
}

void CardLost::startAfter(const std::wstring& gameDir)
{
    if (!Config::ddraw.nvrhi)
    {
        return;
    }
    g_known = gameDir + L"\\remaster\\scheda.ini";
    asBefore();
    DDrawRhi::Context::whenLost(&lost);
    // A run that never got to drawing says nothing: Steam starts the exe twice, and the settings window can be closed.
    for (const wchar_t* name : {L"SacredBild.prev.log", L"SacredBild.prev2.log"})
    {
        const std::string log = read(Instance::logPath(gameDir, name));
        if (log.find("Direct3D 12: removed reason") != std::string::npos)
        {
            // One step further than the run that lost it. Until 0.9.5 there was one alone, which did less than the first does now.
            const size_t at = log.find("carefully, step ");
            const int before = at == std::string::npos ? 0 : std::atoi(log.c_str() + at + 16);
            const int step = std::clamp(before + 1, 1, 2);
            LOG("The run before lost the graphics card: from now on it is used carefully, step {}; what it does is noted this time (as with [Debug] RhiDred), and its pipelines are made anew", step);
            Config::debug.rhiDred = true;
            if (Config::ddraw.careful < step)
            {
                Config::ddraw.careful = step;
                WritePrivateProfileStringW(L"DDraw", L"Careful", std::to_wstring(step).c_str(), ConfigFile::path().c_str());
            }
            remember(log);
            Rhi::PipelineCache::forget();
            return;
        }
        if (fellInDriver(log))
        {
            afterFall(gameDir);
            remember(log);
            return;
        }
        if (log.find("RHI: Direct3D 12 on ") != std::string::npos)
        {
            if (GetPrivateProfileIntW(L"DDraw", L"Falls", 0, ConfigFile::path().c_str()))      // this way it stands
            {
                WritePrivateProfileStringW(L"DDraw", L"Falls", L"0", ConfigFile::path().c_str());
            }
            return;
        }
        if (log.find(kAfterFall) != std::string::npos)
        {
            return;     // it has counted the fall before it, and never got to drawing
        }
    }
}
