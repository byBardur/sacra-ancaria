#include "ui/options_page.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "ddrawrhi/pagine.h"
#include "display/monitor.h"
#include "display/resolution.h"
#include "display/window_mode.h"
#include "game/film.h"
#include "game/language.h"
#include "log.h"
#include "render/crowd.h"
#include "render/filter.h"
#include "render/world_light.h"
#include "rhi/rhi.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/display.h"
#include "settings/config/render.h"
#include "settings/config/ui.h"

#include <imgui.h>

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
#include "ui/options_pieces.inc"

    using OptionsPage::Answer;
    using OptionsPage::Slider;

    // ---- Words ----

    enum Text
    {
        Light, LightTip, Night, NightTip, Hero, HeroTip, Snow, SnowTip, SnowGame, SnowSometimes, SnowAlways, Living, LivingTip, Crowds, CrowdsTip, WithLight, Sharp, SharpTip, Edges, EdgesTip, Look, LookKey, Off, Size, SizeTip, Large, Middle, Small, Windows, WindowsTip, WindowsNew, WindowsOld,
        Screen, Screens, ScreensTip,
        Automatic, Primary, Mode, ModeFull, ModeBorderless, ModeWindow, ModeResizable, FullTip, BorderlessTip, WindowTip, ResizableTip, Picture, PictureTip, Frames, FramesTip, AsMonitor, NoLimit, Sync, SyncTip, Films, FilmsTip, NextStart, AnimTip, By, textCount
    };
    // English, Italian, German, French, Spanish.
    constexpr const char* kTexts[textCount][5] = {
        {"New light", "Luce nuova", "Neues Licht", "Nouvelle lumière", "Luz nueva"},
        {"Sun, moon, lamps and spells light the world and cast real shadows. While you play, F10 turns it off and on, Shift+F10 changes the weather.",
            "Sole, luna, lampade e incantesimi illuminano il mondo e fanno ombre vere. In partita F10 la spegne e la riaccende, Maiusc+F10 cambia il tempo.",
            "Sonne, Mond, Lampen und Zauber beleuchten die Welt und werfen echte Schatten. Im Spiel schaltet F10 es aus und ein, Umschalt+F10 wechselt das Wetter.",
            "Le soleil, la lune, les lampes et les sorts éclairent le monde et font de vraies ombres. En jeu, F10 l'éteint et la rallume, Maj+F10 change le temps.",
            "El sol, la luna, las lámparas y los hechizos iluminan el mundo y dan sombras reales. En la partida, F10 la apaga y la enciende, Mayús+F10 cambia el tiempo."},
        {"Night light", "Luce della notte", "Helligkeit der Nacht", "Clarté de la nuit", "Claridad de la noche"},
        {"How light the nights are: darker to the left, lighter to the right. Lamps and fires stay as they are.",
            "Quanto sono chiare le notti: più buie verso sinistra, più chiare verso destra. Lampade e fuochi restano come sono.",
            "Wie hell die Nächte sind: nach links dunkler, nach rechts heller. Lampen und Feuer bleiben, wie sie sind.",
            "La clarté des nuits : plus sombres vers la gauche, plus claires vers la droite. Les lampes et les feux ne changent pas.",
            "Lo claras que son las noches: más oscuras hacia la izquierda, más claras hacia la derecha. Las lámparas y las hogueras no cambian."},
        {"Hero's light", "Luce dell'eroe", "Licht des Helden", "Lumière du héros", "Luz del héroe"},
        {"By night and underground a soft light goes with the hero. Off: only the moon, the lamps and the fires.",
            "Di notte e nei sotterranei una luce morbida accompagna l'eroe. Spenta: restano solo la luna, le lampade e i fuochi.",
            "Nachts und unter der Erde begleitet den Helden ein sanftes Licht. Aus: nur Mond, Lampen und Feuer.",
            "La nuit et sous terre, une douce lumière accompagne le héros. Sinon : seulement la lune, les lampes et les feux.",
            "De noche y bajo tierra, una luz suave acompaña al héroe. Si no: solo la luna, las lámparas y las hogueras."},
        {"Snow", "Neve", "Schnee", "Neige", "Nieve"},
        {"Now and then: about one night in four, even where the adventure begins. Never in deserts, jungles, on volcanoes or indoors.",
            "Ogni tanto: circa una notte su quattro, anche dove comincia l'avventura. Mai nei deserti, nella giungla, sui vulcani e al chiuso.",
            "Ab und zu: etwa jede vierte Nacht, auch dort, wo das Abenteuer beginnt. Nie in Wüsten, im Dschungel, auf Vulkanen und drinnen.",
            "De temps en temps : environ une nuit sur quatre, même là où l'aventure commence. Jamais dans les déserts, la jungle, sur les volcans et à l'intérieur.",
            "De vez en cuando: una noche de cada cuatro, también donde empieza la aventura. Nunca en desiertos, selvas, volcanes ni interiores."},
        {"As in the game", "Come nel gioco", "Wie im Spiel", "Comme dans le jeu", "Como en el juego"},
        {"Now and then", "Ogni tanto", "Ab und zu", "De temps en temps", "De vez en cuando"},
        {"Always", "Sempre", "Immer", "Toujours", "Siempre"},
        {"Living world", "Mondo vivo", "Lebendige Welt", "Monde vivant", "Mundo vivo"},
        {"Wind, falling leaves, smoking chimneys, footprints in the snow, dust, butterflies, thunderstorms, and no two beasts alike.",
            "Vento, foglie che cadono, camini che fumano, orme nella neve, polvere, farfalle, temporali, e mai due bestie uguali.",
            "Wind, fallende Blätter, rauchende Kamine, Spuren im Schnee, Staub, Schmetterlinge, Gewitter, und kein Tier gleicht dem anderen.",
            "Vent, feuilles qui tombent, cheminées qui fument, traces dans la neige, poussière, papillons, orages, et pas deux bêtes pareilles.",
            "Viento, hojas que caen, chimeneas que humean, huellas en la nieve, polvo, mariposas, tormentas, y nunca dos bestias iguales."},
        {"Crowded towns", "Città popolose", "Belebte Städte", "Villes animées", "Ciudades con vida"},
        {"More people in towns and villages: at the market, at the well, on the benches, on their way home. Only to look at: nobody talks to them or fights them.",
            "Più gente in città e villaggi: al mercato, al pozzo, sulle panchine, per strada. Si guarda e basta: non ci si parla e non si combatte.",
            "Mehr Leute in Städten und Dörfern: auf dem Markt, am Brunnen, auf den Bänken, unterwegs. Nur zum Ansehen: Man kann sie weder ansprechen noch angreifen.",
            "Plus de monde dans les villes et les villages : au marché, au puits, sur les bancs, en chemin. Pour le plaisir des yeux : on ne peut ni leur parler ni les attaquer.",
            "Más gente en ciudades y pueblos: en el mercado, en el pozo, en los bancos, por la calle. Solo para verla: no se puede hablar ni luchar con ella."},
        {"Only with the new light on.", "Solo con la luce nuova accesa.", "Nur mit dem neuen Licht.", "Seulement avec la nouvelle lumière.", "Solo con la luz nueva encendida."},
        {"Sharpness", "Nitidezza", "Schärfe", "Netteté", "Nitidez"},
        {"How crisp the world looks: softer to the left, sharper to the right.", "Quanto è inciso il mondo: più morbido verso sinistra, più nitido verso destra.",
            "Wie scharf die Welt aussieht: nach links weicher, nach rechts schärfer.", "La netteté du monde : plus doux vers la gauche, plus net vers la droite.",
            "La nitidez del mundo: más suave hacia la izquierda, más nítido hacia la derecha."},
        {"Smooth edges", "Bordi lisci", "Kantenglättung", "Bords lisses", "Bordes suaves"},
        {"Takes the steps off the outlines of people and things.", "Toglie gli scalini dai contorni di personaggi e oggetti.",
            "Glättet die Umrisse von Figuren und Gegenständen.", "Adoucit les contours des personnages et des objets.",
            "Suaviza los contornos de personajes y objetos."},
        {"Filter", "Filtro", "Filter", "Filtre", "Filtro"},
        {"While you play, Ctrl+F10 goes on to the next one.", "In partita Ctrl+F10 passa al successivo.", "Im Spiel schaltet Strg+F10 zum nächsten weiter.",
            "En jeu, Ctrl+F10 passe au suivant.", "En la partida, Ctrl+F10 pasa al siguiente."},
        {"Off", "No", "Aus", "Non", "No"},
        {"Interface size", "Interfaccia", "Oberfläche", "Interface", "Interfaz"},
        {"The bar, the bag and the windows while you play: the smaller they are, the more of the world you see.",
            "Barra, inventario e finestre in partita: più sono piccole, più mondo si vede.",
            "Leiste, Inventar und Fenster im Spiel: je kleiner, desto mehr sieht man von der Welt.",
            "La barre, l'inventaire et les fenêtres en jeu : plus ils sont petits, plus on voit le monde.",
            "La barra, el inventario y las ventanas en la partida: cuanto más pequeños, más mundo se ve."},
        {"Large", "Grande", "Groß", "Grande", "Grande"},
        {"Medium", "Media", "Mittel", "Moyenne", "Mediana"},
        {"Small", "Piccola", "Klein", "Petite", "Pequeña"},
        {"Windows", "Finestre", "Fenster", "Fenêtres", "Ventanas"},
        {"The backpack, the hero's sheet, the arts, the book, the merchant and the chest, drawn anew and with more to read; or the game's own, as they always were.",
            "Zaino, scheda dell'eroe, arti, libro, mercante e baule ridisegnati, con più cose da leggere; oppure quelli del gioco, come sono sempre stati.",
            "Rucksack, Heldenblatt, Künste, Buch, Händler und Truhe neu gezeichnet, mit mehr zu lesen; oder die des Spiels, wie sie immer waren.",
            "Le sac, la fiche du héros, les arts, le livre, le marchand et le coffre redessinés, avec plus à lire ; ou ceux du jeu, comme toujours.",
            "La mochila, la ficha del héroe, las artes, el libro, el mercader y el cofre dibujados de nuevo, con más que leer; o los del juego, como siempre."},
        {"New", "Nuove", "Neu", "Nouvelles", "Nuevas"},
        {"As ever", "Di sempre", "Wie immer", "Comme toujours", "Las de siempre"},
        {"Screen", "Schermo", "Bildschirm", "Écran", "Pantalla"},
        {"Monitor", "Monitor", "Monitor", "Moniteur", "Monitor"},
        {"Automatic: the fastest one that is switched on.", "Automatico: il più veloce fra quelli accesi.", "Automatisch: der schnellste, der eingeschaltet ist.",
            "Automatique : le plus rapide parmi ceux qui sont allumés.", "Automático: el más rápido de los encendidos."},
        {"Automatic", "Automatico", "Automatisch", "Automatique", "Automático"},
        {"The main one", "Il principale", "Hauptmonitor", "Le principal", "El principal"},
        {"Display mode", "Modalità", "Anzeige", "Affichage", "Modo"},
        {"Full screen", "Schermo intero", "Vollbild", "Plein écran", "Pantalla completa"},
        {"Borderless full screen", "Intero senza bordi", "Vollbild, randlos", "Plein écran sans bordure", "Completa sin bordes"},
        {"Window", "Finestra", "Fenster", "Fenêtre", "Ventana"},
        {"Resizable window", "Finestra ridimensionabile", "Fenster, Größe frei", "Fenêtre redimensionnable", "Ventana ajustable"},
        {"The monitor goes over to the game's resolution. With Alt+Tab the game steps aside and the desktop is as it was.",
            "Il monitor passa alla risoluzione del gioco. Con Alt+Tab il gioco si mette da parte e il desktop torna com'era.",
            "Der Monitor wechselt zur Auflösung des Spiels. Mit Alt+Tab macht es Platz, und der Desktop ist wie zuvor.",
            "L'écran passe à la résolution du jeu. Avec Alt+Tab, le jeu s'efface et le bureau redevient comme avant.",
            "El monitor pasa a la resolución del juego. Con Alt+Tab el juego se aparta y el escritorio vuelve a ser como antes."},
        {"Fills the screen and leaves the monitor as it is: with Alt+Tab the other windows open over the game, at once.",
            "Riempie lo schermo e lascia il monitor com'è: con Alt+Tab le altre finestre si aprono sopra il gioco, all'istante.",
            "Füllt den Bildschirm und lässt den Monitor, wie er ist: Mit Alt+Tab öffnen sich die anderen Fenster sofort über dem Spiel.",
            "Remplit l'écran sans en changer le réglage : avec Alt+Tab, les autres fenêtres s'ouvrent aussitôt par-dessus le jeu.",
            "Llena la pantalla sin tocar el monitor: con Alt+Tab las otras ventanas se abren sobre el juego al instante."},
        {"As large as the resolution. Alt+Enter: full screen and back.", "Grande quanto la risoluzione. Alt+Invio: schermo intero e ritorno.",
            "So groß wie die Auflösung. Alt+Eingabe: Vollbild und zurück.", "À la taille de la résolution. Alt+Entrée : plein écran et retour.",
            "Del tamaño de la resolución. Alt+Intro: pantalla completa y vuelta."},
        {"Pull its edges and the picture follows. Alt+Enter: full screen and back.", "Si tira dai bordi e l'immagine la segue. Alt+Invio: schermo intero e ritorno.",
            "An den Rändern ziehen, das Bild folgt. Alt+Eingabe: Vollbild und zurück.", "Tirez sur ses bords, l'image suit. Alt+Entrée : plein écran et retour.",
            "Se estira por los bordes y la imagen la sigue. Alt+Intro: pantalla completa y vuelta."},
        {"Resolution", "Risoluzione", "Auflösung", "Résolution", "Resolución"},
        {"Automatic is the sharpest: the monitor's own. The higher it is, the more of the world you see.",
            "Automatica è la più nitida: quella del monitor. Più è alta, più mondo si vede.",
            "Automatisch ist am schärfsten: die des Monitors. Je höher sie ist, desto mehr sieht man von der Welt.",
            "Automatique est la plus nette : celle de l'écran. Plus elle est haute, plus on voit le monde.",
            "Automática es la más nítida: la del monitor. Cuanto más alta, más mundo se ve."},
        {"Frames per second", "Fotogrammi", "Bilder pro Sekunde", "Images / seconde", "Imágenes / segundo"},
        {"How many pictures a second. More of them are smoother; the game's own speed never changes. The original has 60.",
            "Quanti al secondo: di più è più fluido, la velocità del gioco non cambia mai. L'originale ne ha 60.",
            "Mehr Bilder wirken flüssiger; die Geschwindigkeit des Spiels bleibt immer gleich. Das Original hat 60.",
            "Plus il y en a, plus c'est fluide ; la vitesse du jeu ne change jamais. L'original en a 60.",
            "Cuantas más, más fluido; la velocidad del juego no cambia nunca. El original tiene 60."},
        {"As the monitor", "Come il monitor", "Wie der Monitor", "Comme l'écran", "Como el monitor"},
        {"No limit", "Senza limite", "Ohne Grenze", "Sans limite", "Sin límite"},
        {"Vertical sync", "Sincronia verticale", "Vertikale Synchronisation", "Synchronisation verticale", "Sincronía vertical"},
        {"No torn pictures when the view moves.", "Niente immagini spezzate quando la vista scorre.", "Keine zerrissenen Bilder, wenn sich die Sicht bewegt.",
            "Pas d'images coupées quand la vue bouge.", "Sin imágenes cortadas cuando la vista se mueve."},
        {"Remade films", "Filmati rifatti", "Neue Filme", "Films refaits", "Vídeos rehechos"},
        {"The logos, the intro and the films between the acts in 4K, 60 pictures a second. Off: the originals.",
            "I marchi, l'introduzione e i filmati fra un atto e l'altro in 4K, 60 fotogrammi al secondo. Spento: gli originali.",
            "Die Logos, das Intro und die Filme zwischen den Akten in 4K, 60 Bilder pro Sekunde. Aus: die Originale.",
            "Les logos, l'introduction et les films entre les actes en 4K, 60 images par seconde. Sinon : les originaux.",
            "Los logotipos, la introducción y los vídeos entre los actos en 4K, 60 imágenes por segundo. Si no: los originales."},
        {"From the next start of the game.", "Dal prossimo avvio del gioco.", "Ab dem nächsten Start des Spiels.", "Au prochain démarrage du jeu.",
            "Desde el próximo inicio del juego."},
        {"The hero bends down for what is picked up.", "L'eroe si china per raccogliere.", "Der Held bückt sich beim Aufheben.", "Le héros se penche pour ramasser.",
            "El héroe se agacha para recoger."},
        {"by", "di", "von", "par", "de"},
    };
    // Polish, Hungarian, Russian, Czech, Portuguese, in the same order.
    constexpr const char* kTextsMore[textCount][5] = {
        {"Nowe światło", "Új fények", "Новый свет", "Nové světlo", "Nova luz"},
        {"Słońce, księżyc, lampy i czary oświetlają świat i rzucają prawdziwe cienie. W grze F10 wyłącza je i włącza, a Shift+F10 zmienia pogodę.",
            "A nap, a hold, a lámpák és a varázslatok megvilágítják a világot, és valódi árnyékot vetnek. Játék közben az F10 ki- és bekapcsolja, a Shift+F10 az időjárást váltja.",
            "Солнце, луна, лампы и магия освещают мир и дают настоящие тени. F10 в игре выключает и включает свет, Shift+F10 меняет погоду.",
            "Slunce, měsíc, lampy a kouzla osvětlují svět a vrhají skutečné stíny. Ve hře ho F10 vypne a zase zapne, Shift+F10 mění počasí.",
            "Sol, lua, lâmpadas e magias iluminam o mundo e projetam sombras reais. Durante o jogo, F10 desliga e liga de novo, Shift+F10 muda o tempo."},
        {"Światło nocy", "Az éjszaka fénye", "Свет ночи", "Světlo noci", "Luz da noite"},
        {"Jak jasne są noce: w lewo ciemniejsze, w prawo jaśniejsze. Lampy i ogniska się nie zmieniają.",
            "Milyen világosak az éjszakák: balra sötétebbek, jobbra világosabbak. A lámpák és a tüzek nem változnak.",
            "Насколько светлы ночи: влево темнее, вправо светлее. Лампы и костры не меняются.",
            "Jak světlé jsou noci: doleva tmavší, doprava světlejší. Lampy a ohně se nemění.",
            "Quão claras são as noites: mais escuras para a esquerda, mais claras para a direita. As lâmpadas e as fogueiras não mudam."},
        {"Światło bohatera", "A hős fénye", "Свет героя", "Světlo hrdiny", "Luz do herói"},
        {"Nocą i pod ziemią bohaterowi towarzyszy łagodne światło. Wyłączone: tylko księżyc, lampy i ogniska.",
            "Éjjel és a föld alatt lágy fény kíséri a hőst. Kikapcsolva: csak a hold, a lámpák és a tüzek.",
            "Ночью и под землёй героя сопровождает мягкий свет. Выключено: только луна, лампы и костры.",
            "V noci a pod zemí hrdinu provází jemné světlo. Vypnuto: jen měsíc, lampy a ohně.",
            "À noite e debaixo da terra, uma luz suave acompanha o herói. Desligada: só a lua, as lâmpadas e as fogueiras."},
        {"Śnieg", "Hó", "Снег", "Sníh", "Neve"},
        {"Czasami: mniej więcej co czwartą noc, także tam, gdzie zaczyna się przygoda. Nigdy na pustyniach, w dżungli, na wulkanach ani we wnętrzach.",
            "Néha: nagyjából minden negyedik éjjel, ott is, ahol a kaland kezdődik. Soha sivatagban, dzsungelben, vulkánon vagy zárt térben.",
            "Иногда: примерно раз в четыре ночи, даже в начале приключения. Никогда в пустынях, джунглях, на вулканах и в помещениях.",
            "Občas: asi každou čtvrtou noc, i tam, kde dobrodružství začíná. Nikdy v pouštích, v džungli, na sopkách ani uvnitř.",
            "Às vezes: cerca de uma noite em cada quatro, mesmo onde a aventura começa. Nunca em desertos, selvas, vulcões ou interiores."},
        {"Jak w grze", "Mint a játékban", "Как в игре", "Jako ve hře", "Como no jogo"},
        {"Czasami", "Néha", "Иногда", "Občas", "Às vezes"},
        {"Zawsze", "Mindig", "Всегда", "Vždy", "Sempre"},
        {"Żywy świat", "Élő világ", "Живой мир", "Živý svět", "Mundo vivo"},
        {"Wiatr, spadające liście, dymiące kominy, ślady na śniegu, kurz, motyle, burze i żadnych dwóch takich samych bestii.",
            "Szél, hulló levelek, füstölő kémények, lábnyomok a hóban, por, lepkék, zivatarok, és nincs két egyforma fenevad.",
            "Ветер, падающие листья, дымящие трубы, следы на снегу, пыль, бабочки, грозы, и нет двух одинаковых зверей.",
            "Vítr, padající listí, kouřící komíny, stopy ve sněhu, prach, motýli, bouřky a žádné dvě stejné bestie.",
            "Vento, folhas que caem, chaminés fumegantes, pegadas na neve, poeira, borboletas, tempestades, e não há duas feras iguais."},
        {"Ludne miasta", "Nyüzsgő városok", "Людные города", "Rušná města", "Cidades movimentadas"},
        {"Więcej ludzi w miastach i wioskach: na targu, przy studni, na ławkach, w drodze do domu. Tylko do oglądania: nie można z nimi rozmawiać ani walczyć.",
            "Több ember a városokban és a falvakban: a piacon, a kútnál, a padokon, úton hazafelé. Csak látvány: nem lehet velük beszélni vagy harcolni.",
            "Больше людей в городах и деревнях: на рынке, у колодца, на скамейках, по дороге домой. Только для вида: с ними нельзя говорить и сражаться.",
            "Víc lidí ve městech a vesnicích: na trhu, u studny, na lavičkách, cestou domů. Jen na pohled: nedá se s nimi mluvit ani bojovat.",
            "Mais gente em cidades e aldeias: no mercado, no poço, nos bancos, a caminho de casa. Só para ver: não dá para falar nem lutar com ela."},
        {"Tylko z nowym światłem.", "Csak bekapcsolt új fényekkel.", "Только с новым светом.", "Jen s novým světlem.", "Só com a nova luz ligada."},
        {"Ostrość", "Élesség", "Чёткость", "Ostrost", "Nitidez"},
        {"Jak wyraźnie wygląda świat: w lewo łagodniej, w prawo ostrzej.",
            "Milyen éles a világ képe: balra lágyabb, jobbra élesebb.",
            "Насколько чётким выглядит мир: влево мягче, вправо резче.",
            "Jak ostře svět vypadá: doleva jemněji, doprava ostřeji.",
            "Quão nítido é o mundo: mais suave para a esquerda, mais nítido para a direita."},
        {"Gładkie krawędzie", "Sima élek", "Сглаживание", "Hladké okraje", "Bordas suaves"},
        {"Usuwa schodki z konturów postaci i przedmiotów.",
            "Eltünteti a lépcsőket az alakok és a tárgyak körvonaláról.",
            "Убирает «лесенку» с контуров персонажей и предметов.",
            "Odstraní schodky z obrysů postav a předmětů.",
            "Tira os degraus dos contornos de personagens e objetos."},
        {"Filtr", "Szűrő", "Фильтр", "Filtr", "Filtro"},
        {"W grze Ctrl+F10 włącza następny.", "Játék közben a Ctrl+F10 a következőre vált.", "В игре Ctrl+F10 включает следующий.",
            "Ve hře Ctrl+F10 přepne na další.", "Durante o jogo, Ctrl+F10 passa para o próximo."},
        {"Wył.", "Ki", "Выкл.", "Vyp.", "Não"},
        {"Interfejs", "Kezelőfelület", "Интерфейс", "Rozhraní", "Interface"},
        {"Pasek, ekwipunek i okna w grze: im są mniejsze, tym więcej widać świata.",
            "A sáv, a táska és az ablakok játék közben: minél kisebbek, annál több látszik a világból.",
            "Панель, инвентарь и окна в игре: чем они меньше, тем больше видно мира.",
            "Lišta, inventář a okna ve hře: čím jsou menší, tím víc je vidět ze světa.",
            "A barra, o inventário e as janelas durante o jogo: quanto menores, mais se vê do mundo."},
        {"Duży", "Nagy", "Крупный", "Velké", "Grande"},
        {"Średni", "Közepes", "Средний", "Střední", "Média"},
        {"Mały", "Kicsi", "Мелкий", "Malé", "Pequena"},
        {"Okna", "Ablakok", "Окна", "Okna", "Janelas"},
        {"Plecak, karta bohatera, sztuki walki, księga, kupiec i skrzynia narysowane na nowo, z większą liczbą informacji; albo te z gry, jak zawsze.",
            "A hátizsák, a hős lapja, a harci fortélyok, a könyv, a kereskedő és a láda újrarajzolva, több olvasnivalóval; vagy a játékéi, ahogy mindig voltak.",
            "Рюкзак, лист героя, боевые искусства, книга, торговец и сундук, нарисованные заново и с большим числом сведений; или те, что в игре, как всегда.",
            "Batoh, list hrdiny, bojová umění, kniha, obchodník a truhla nakreslené znovu, s více údaji; nebo ty ze hry, jako vždy.",
            "Mochila, ficha do herói, artes, livro, mercador e baú redesenhados, com mais para ler; ou os do jogo, como sempre foram."},
        {"Nowe", "Újak", "Новые", "Nová", "Novas"},
        {"Jak zawsze", "Mint mindig", "Как всегда", "Jako vždy", "Como sempre"},
        {"Ekran", "Képernyő", "Экран", "Obrazovka", "Tela"},
        {"Monitor", "Monitor", "Монитор", "Monitor", "Monitor"},
        {"Automatycznie: najszybszy z włączonych.",
            "Automatikus: a bekapcsoltak közül a leggyorsabb.",
            "Автоматически: самый быстрый из включённых.",
            "Automaticky: nejrychlejší ze zapnutých.",
            "Automático: o mais rápido dos que estão ligados."},
        {"Automatycznie", "Automatikus", "Автоматически", "Automaticky", "Automático"},
        {"Główny", "Az elsődleges", "Основной", "Hlavní", "O principal"},
        {"Tryb ekranu", "Megjelenítés", "Режим экрана", "Režim zobrazení", "Modo de exibição"},
        {"Pełny ekran", "Teljes képernyő", "Полный экран", "Celá obrazovka", "Tela cheia"},
        {"Pełny ekran bez ramki", "Teljes, keret nélkül", "Полный без рамки", "Celá bez okrajů", "Tela cheia sem bordas"},
        {"Okno", "Ablak", "Окно", "Okno", "Janela"},
        {"Okno skalowalne", "Méretezhető ablak", "Растягиваемое окно", "Okno volné velikosti", "Janela redimensionável"},
        {"Monitor przechodzi na rozdzielczość gry. Po Alt+Tab gra ustępuje miejsca, a pulpit jest taki jak przedtem.",
            "A monitor átvált a játék felbontására. Alt+Tab esetén a játék félreáll, és az asztal olyan, mint előtte.",
            "Монитор переходит на разрешение игры. По Alt+Tab игра уступает место, а рабочий стол остаётся прежним.",
            "Monitor přejde na rozlišení hry. Po Alt+Tab hra ustoupí a plocha je jako předtím.",
            "O monitor passa para a resolução do jogo. Com Alt+Tab o jogo sai da frente e a área de trabalho volta a ser como antes."},
        {"Wypełnia ekran i nie zmienia ustawień monitora: po Alt+Tab inne okna otwierają się od razu nad grą.",
            "Kitölti a képernyőt, és nem állítja át a monitort: Alt+Tab esetén a többi ablak azonnal a játék fölött nyílik meg.",
            "Заполняет экран и не меняет настройки монитора: по Alt+Tab другие окна сразу открываются поверх игры.",
            "Vyplní obrazovku a monitor nechá, jak je: po Alt+Tab se ostatní okna otevřou hned nad hrou.",
            "Preenche a tela e deixa o monitor como está: com Alt+Tab as outras janelas abrem na hora por cima do jogo."},
        {"Tak duże jak rozdzielczość. Alt+Enter: pełny ekran i z powrotem.",
            "Akkora, mint a felbontás. Alt+Enter: teljes képernyő és vissza.",
            "Размером с выбранное разрешение. Alt+Enter: полный экран и обратно.",
            "Velké jako rozlišení. Alt+Enter: celá obrazovka a zpět.",
            "Do tamanho da resolução. Alt+Enter: tela cheia e de volta."},
        {"Pociągnij za krawędzie, a obraz się dopasuje. Alt+Enter: pełny ekran i z powrotem.",
            "Húzd a széleit, és a kép követi. Alt+Enter: teljes képernyő és vissza.",
            "Потяните за края, и изображение подстроится. Alt+Enter: полный экран и обратно.",
            "Táhněte za okraje a obraz se přizpůsobí. Alt+Enter: celá obrazovka a zpět.",
            "Puxe as bordas e a imagem acompanha. Alt+Enter: tela cheia e de volta."},
        {"Rozdzielczość", "Felbontás", "Разрешение", "Rozlišení", "Resolução"},
        {"Automatycznie jest najostrzej: rozdzielczość samego monitora. Im wyższa, tym więcej widać świata.",
            "Az automatikus a legélesebb: a monitor sajátja. Minél nagyobb, annál több látszik a világból.",
            "Автоматическое самое чёткое: родное для монитора. Чем оно выше, тем больше видно мира.",
            "Automatické je nejostřejší: vlastní rozlišení monitoru. Čím je vyšší, tím víc je vidět ze světa.",
            "A automática é a mais nítida: a do próprio monitor. Quanto mais alta, mais se vê do mundo."},
        {"Klatki na sekundę", "Képkocka / mp", "Кадры в секунду", "Snímky za sekundu", "Quadros / segundo"},
        {"Im więcej, tym płynniej; szybkość gry nigdy się nie zmienia. Oryginał ma 60.",
            "Minél több, annál simább; a játék sebessége sosem változik. Az eredetiben 60 van.",
            "Чем больше, тем плавнее; скорость самой игры не меняется никогда. В оригинале 60.",
            "Čím víc, tím plynulejší; rychlost hry se nikdy nemění. Originál má 60.",
            "Quanto mais, mais fluido; a velocidade do jogo nunca muda. O original tem 60."},
        {"Jak monitor", "Mint a monitor", "Как у монитора", "Jako monitor", "Como o monitor"},
        {"Bez limitu", "Korlátlan", "Без ограничений", "Bez omezení", "Sem limite"},
        {"Synchronizacja pionowa", "Függőleges szinkron", "Верт. синхронизация", "Vertikální synchronizace", "Sincronização vertical"},
        {"Obraz nie rozrywa się, gdy widok się przesuwa.",
            "Nem törik szét a kép, amikor a nézet mozog.",
            "Изображение не рвётся, когда камера движется.",
            "Obraz se netrhá, když se pohled posouvá.",
            "Nada de imagens cortadas quando a vista se move."},
        {"Odnowione filmy", "Felújított filmek", "Обновлённые ролики", "Předělané filmy", "Filmes refeitos"},
        {"Logotypy, intro i filmy między aktami w 4K, 60 klatek na sekundę. Wyłączone: oryginały.",
            "A logók, a bevezető és a felvonások közti filmek 4K-ban, 60 képkockával. Kikapcsolva: az eredetiek.",
            "Логотипы, вступление и ролики между актами в 4K, 60 кадров в секунду. Выключено: оригиналы.",
            "Loga, intro a filmy mezi akty ve 4K, 60 snímků za sekundu. Vypnuto: originály.",
            "Os logotipos, a introdução e os filmes entre os atos em 4K, 60 quadros por segundo. Desligado: os originais."},
        {"Od następnego uruchomienia gry.",
            "A játék következő indításától.",
            "Со следующего запуска игры.",
            "Od příštího spuštění hry.",
            "A partir do próximo início do jogo."},
        {"Bohater schyla się, by podnieść przedmiot.",
            "A hős lehajol, amikor felvesz valamit.",
            "Герой наклоняется, когда что-то поднимает.",
            "Hrdina se sehne, když něco zvedá.",
            "O herói se abaixa para pegar as coisas."},
        {"autor:", "készítette:", "автор:", "autor:", "por"},
    };
    // Japanese, in the same order.
    constexpr const char* kTextsJapanese[textCount] = {
        "新しい光",
        "太陽、月、ランプ、魔法が世界を照らし、本物の影を落とします。プレイ中はF10で消したりつけたりでき、Shift+F10で天気が変わります。",
        "夜の明るさ",
        "夜の明るさです。左ほど暗く、右ほど明るくなります。ランプや火の明るさは変わりません。",
        "主人公の光",
        "夜や地下で主人公のまわりを照らす、やわらかな光です。オフにすると、月とランプと火の明かりだけになります。",
        "雪",
        "ときどき：およそ四晩に一度、冒険の始まりの地でも降ります。砂漠、ジャングル、火山、屋内では降りません。",
        "ゲームのまま",
        "ときどき",
        "いつも",
        "生きた世界",
        "風、舞い落ちる葉、煙突の煙、雪の足跡、土ぼこり、蝶、雷雨。まったく同じ姿の獣は二頭といません。",
        "にぎやかな町",
        "町や村に人が増えます。市場、井戸、ベンチ、家路につく人々。眺めるだけで、話しかけたり戦ったりはできません。",
        "「新しい光」がオンのときだけです。",
        "シャープネス",
        "世界がどれだけくっきり見えるか：左へ行くほど柔らかく、右へ行くほど鮮明になります。",
        "アンチエイリアス",
        "人物や物の輪郭のギザギザをなくします。",
        "フィルター",
        "プレイ中はCtrl+F10で次に切り替わります。",
        "オフ",
        "UIサイズ",
        "プレイ中のバー、持ち物、ウィンドウの大きさです。小さいほど世界が広く見えます。",
        "大",
        "中",
        "小",
        "ウィンドウ",
        "バックパック、主人公の情報、戦闘技、本、商人、宝箱を描き直し、読める情報を増やしました。オリジナルを選ぶと、ゲーム本来の画面になります。",
        "新しいもの",
        "オリジナル",
        "画面",
        "モニター",
        "自動：電源の入っているモニターのうち、いちばん速いもの。",
        "自動",
        "メインモニター",
        "表示モード",
        "フルスクリーン",
        "ボーダーレス",
        "ウィンドウ",
        "可変ウィンドウ",
        "モニターがゲームの解像度に切り替わります。Alt+Tabでゲームは退き、デスクトップは元どおりになります。",
        "画面いっぱいに表示し、モニターの設定は変えません。Alt+Tabを押すと、ほかのウィンドウがすぐにゲームの上に開きます。",
        "解像度と同じ大きさです。Alt+Enterでフルスクリーンと切り替わります。",
        "端を引っぱると、映像もそれに合わせて変わります。Alt+Enterでフルスクリーンと切り替わります。",
        "解像度",
        "「自動」がいちばん鮮明で、モニター本来の解像度になります。高いほど世界が広く見えます。",
        "フレームレート",
        "1秒間に表示する枚数です。多いほど滑らかになり、ゲームの速さは変わりません。オリジナルは60です。",
        "モニターに合わせる",
        "無制限",
        "垂直同期",
        "視点が動くときに映像が途切れるのを防ぎます。",
        "新しいムービー",
        "ロゴ、イントロ、幕間のムービーを4K、毎秒60フレームで再生します。オフにするとオリジナルになります。",
        "次にゲームを起動したときから有効になります。",
        "拾うときに主人公がかがみます。",
        "制作：",
    };
    int g_language = 0;     // Language::ofOurs
    constexpr int kJapanese = 10;
    const char* text(Text t) { return g_language < 5 ? kTexts[t][g_language] : g_language < kJapanese ? kTextsMore[t][g_language - 5] : kTextsJapanese[t]; }

    std::string utf8(const std::wstring& w)
    {
        std::string s(static_cast<size_t>(std::max(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
        return s;
    }

    // ---- The remaster's settings ----

    struct Ours
    {
        bool light = false, hero = false, living = false, crowd = false;
        int night = 0, snow = 0, sharpness = 0, edges = 0, size = 0;
        Filter::Kind look = Filter::None;
        size_t monitor = 0;     // in g_monitors
        WindowMode::Kind mode = WindowMode::Kind::Borderless;
        int width = 0, height = 0;      // 0: automatic
        int frames = 0;         // in g_frames
        bool sync = false, films = false, windows = false;
        bool operator==(const Ours&) const = default;
    };
    Ours g_ours, g_before;
    std::vector<std::pair<std::wstring, std::string>> g_monitors;      // what the setting says, what the page says
    std::vector<Monitor::Info> g_plugged;
    std::vector<SIZE> g_sizes;          // of the picture, for that monitor and mode; the first is automatic (0 x 0)
    std::vector<int> g_frames;
    bool g_films = false;               // whether there are any
    bool g_windows = false;             // the same for the windows' pictures (ui/panels)
    constexpr float kSizes[] = {1.0f, 0.8f, 0.62f};

    float fullSize(int width, int height) { return std::min(width / 1024.0f, height / 768.0f); }
    float fullSize() { return fullSize(Resolution::width(), Resolution::height()); }

    bool framed(WindowMode::Kind mode) { return mode == WindowMode::Kind::Window || mode == WindowMode::Kind::Resizable; }

    // What the page's monitor and mode make of "automatic".
    SIZE automatic(const Ours& o)
    {
        const int i = Monitor::pick(g_plugged, g_monitors[o.monitor].first);
        return i < 0 ? SIZE{Resolution::width(), Resolution::height()} : Monitor::automatic(g_plugged[static_cast<size_t>(i)], framed(o.mode));
    }

    // Those to choose from; one that isn't among them any more becomes automatic.
    void listSizes(Ours& o, bool keep)
    {
        const int i = Monitor::pick(g_plugged, g_monitors[o.monitor].first);
        g_sizes = {{0, 0}};
        if (i >= 0)
        {
            const std::vector<SIZE> sizes = Monitor::sizes(g_plugged[static_cast<size_t>(i)], framed(o.mode));
            g_sizes.insert(g_sizes.end(), sizes.begin(), sizes.end());
        }
        const auto is = [&](const SIZE& s) { return s.cx == o.width && s.cy == o.height; };
        if (std::ranges::none_of(g_sizes, is))
        {
            if (keep)
            {
                g_sizes.push_back({o.width, o.height});
            }
            else
            {
                o.width = o.height = 0;
            }
        }
    }

    // The small things that make the world live (docs/Configuration.md): one choice here, a setting each in SacredBild.ini.
    struct Alive
    {
        const wchar_t* key;
        bool& on;
    };
    const Alive kLiving[] = {{L"Wind", Config::render.wind}, {L"Smoke", Config::render.smoke}, {L"Footprints", Config::render.footprints},
        {L"Dust", Config::render.dust}, {L"Wildlife", Config::render.wildlife}, {L"Leaves", Config::render.leaves}, {L"Storms", Config::render.storms},
        {L"Eyes", Config::render.eyes}, {L"Variety", Config::render.variety}};

    void readOurs()
    {
        Ours o;
        o.light = WorldLight::ready() ? WorldLight::on() : Config::render.luce;
        o.snow = std::clamp(Config::render.snow, 0, 2);
        o.living = std::ranges::any_of(kLiving, [](const Alive& l) { return l.on; });
        o.crowd = Crowd::on();
        o.sharpness = Config::render.sharpness;
        o.night = Config::render.night;
        o.hero = Config::render.heroLight;
        o.edges = std::clamp(Config::render.smaa, 0, 3);
        o.look = Filter::chosen();
        const float part = Config::ui.scale > 0.0f ? Config::ui.scale / std::max(fullSize(), 0.1f) : 1.0f;
        for (int i = 1; i < static_cast<int>(std::size(kSizes)); ++i)
        {
            o.size = std::fabs(part - kSizes[i]) < std::fabs(part - kSizes[o.size]) ? i : o.size;
        }
        g_monitors = {{L"auto", text(Automatic)}, {L"primary", text(Primary)}};
        g_plugged = Monitor::list();
        for (const Monitor::Info& m : g_plugged)
        {
            const std::wstring& name = m.name.empty() ? m.device : m.name;
            const bool twice = std::ranges::any_of(g_monitors, [&](const auto& known) { return known.first == name; });
            g_monitors.emplace_back(twice ? m.device : name, utf8(twice ? m.name + L" (" + m.device.substr(m.device.find_last_of(L'\\') + 1) + L")" : name));
        }
        const std::wstring wanted = Monitor::wanted();
        const auto is = [&](const std::wstring& key) { return _wcsicmp(wanted.c_str(), key.c_str()) == 0; };
        if (is(L"principale"))
        {
            o.monitor = 1;
        }
        else if (!wanted.empty() && !is(L"auto"))
        {
            const auto it = std::ranges::find_if(g_monitors, [&](const auto& m) { return is(m.first); });
            o.monitor = static_cast<size_t>(it - g_monitors.begin());
            if (it == g_monitors.end())
            {
                g_monitors.emplace_back(wanted, utf8(wanted));      // switched off now
            }
        }
        o.mode = WindowMode::kind();
        const bool chosen = Config::display.width > 0 && Config::display.height > 0;
        o.width = chosen ? Config::display.width : 0;
        o.height = chosen ? Config::display.height : 0;
        listSizes(o, true);
        // As the monitor, the original's, what this monitor can show, no limit; and whatever the setting says.
        const int limit = std::max(Config::display.fpsLimit, -1), hz = Monitor::chosen().hz;
        g_frames = {-1, 60};
        for (const int n : {75, 90, 120, 144, 165, 240, 360})
        {
            if (n <= hz)
            {
                g_frames.push_back(n);
            }
        }
        if (limit > 0 && std::ranges::find(g_frames, limit) == g_frames.end())
        {
            g_frames.push_back(limit);
            std::sort(g_frames.begin() + 1, g_frames.end());
        }
        g_frames.push_back(0);
        o.frames = static_cast<int>(std::ranges::find(g_frames, limit) - g_frames.begin());
        o.sync = Config::display.vsync;
        g_films = Film::any();
        o.films = Config::ui.films;
        static const bool s_windows = GetFileAttributesW(DDrawRhi::Anc::path(L"finestre.anc", L"ANCARIA_FINESTRE").c_str()) != INVALID_FILE_ATTRIBUTES;
        g_windows = s_windows;
        o.windows = Config::ui.panels;
        g_ours = g_before = o;
    }

    // ---- The page ----

    // The page's units: the game's 1024x768 in the middle of the screen, whole.
    constexpr float kLeft = 28.0f, kRight = 528.0f, kBox = 468.0f, kTop = 42.0f, kGap = 23.0f;
    constexpr float kRow = 29.4f, kHead = 25.0f, kFoot = 17.0f, kIn = 27.0f;
    constexpr float kOrb = 36.0f, kOrbRim = 14.2f, kField = 238.0f;
    constexpr float kLabel = 22.0f, kValue = 19.0f, kTitle = 16.5f, kTip = 18.0f;

    std::shared_ptr<DDrawRhi::Anc::Reading> g_reading;
    nvrhi::TextureHandle g_pieces;
    ImFont* g_font = nullptr;
    ImGuiContext* g_fontOf = nullptr;

    ImDrawList* g_list = nullptr;
    float g_scale = 1.0f, g_x = 0.0f, g_y = 0.0f, g_alpha = 0.0f, g_step = 0.0f;
    ImVec2 g_mouse;                 // in the page's units
    bool g_click = false, g_down = false;
    int g_clicks = 0, g_hits = 0;   // since the page was opened, for the log: does the mouse get here at all?
    int g_wheel = 0;
    std::array<float, 40> g_warm{}; // how much of the mouse's glow every row and button has
    int g_drag = -1;
    std::string g_tip;
    float g_tipShown = 0.0f;
    std::string g_tipNow, g_noteNow, g_note;
    bool g_first = true;

    ImVec2 at(float x, float y) { return {g_x + x * g_scale, g_y + y * g_scale}; }
    ImU32 color(float r, float g, float b, float a = 1.0f)
    {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, std::clamp(a, 0.0f, 1.0f) * g_alpha));
    }
    float wide(Piece p) { return kPieces[static_cast<int>(p)].w / kPieceScale; }
    float high(Piece p) { return kPieces[static_cast<int>(p)].h / kPieceScale; }

    // `partX`, `partY`: only so much of the piece, from its left or top end.
    void piece(Piece p, float x, float y, float w, float h, float light = 1.0f, bool flipX = false, bool flipY = false, float partX = 1.0f, float partY = 1.0f, float alpha = 1.0f)
    {
        const PieceAt& a = kPieces[static_cast<int>(p)];
        ImVec2 uv0(a.x / kPiecesWide, a.y / kPiecesHigh), uv1((a.x + a.w * partX) / kPiecesWide, (a.y + a.h * partY) / kPiecesHigh);
        if (flipX)
        {
            std::swap(uv0.x, uv1.x);
        }
        if (flipY)
        {
            std::swap(uv0.y, uv1.y);
        }
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(g_pieces.Get())));
        g_list->AddImage(texture, at(x, y), at(x + w, y + h), uv0, uv1, color(light, light, light, alpha));
    }
    void piece(Piece p, float x, float y, float light = 1.0f, bool flipX = false, bool flipY = false) { piece(p, x, y, wide(p), high(p), light, flipX, flipY); }

    // The piece over and over from x to `to`, the last one cut.
    void along(Piece p, float x, float to, float y, float light = 1.0f, bool flipY = false)
    {
        for (float w = wide(p); x < to - 0.01f; x += w)
        {
            const float part = std::min((to - x) / w, 1.0f);
            piece(p, x, y, w * part, high(p), light, false, flipY, part);
        }
    }

    void glow(float x, float y, float radius, float r, float g, float b, float a)
    {
        const PieceAt& p = kPieces[static_cast<int>(Piece::Glow)];
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(g_pieces.Get())));
        g_list->AddImage(texture, at(x - radius, y - radius), at(x + radius, y + radius), ImVec2(p.x / kPiecesWide, p.y / kPiecesHigh),
            ImVec2((p.x + p.w) / kPiecesWide, (p.y + p.h) / kPiecesHigh), color(r, g, b, a));
    }

    float textWide(const std::string& s, float size) { return g_font->CalcTextSizeA(size * g_scale, FLT_MAX, 0.0f, s.c_str()).x / g_scale; }

    // `side`: 0 from x, 1 up to x, 0.5 around it; no wider than `room`.
    void write(const std::string& s, float x, float middle, float size, float warm = 0.0f, float side = 0.0f, float room = 1000.0f, float alpha = 1.0f)
    {
        if (s.empty())
        {
            return;
        }
        float w = textWide(s, size);
        if (w > room)
        {
            size *= room / w;
            w = room;
        }
        const ImVec2 p = at(x - w * side, middle - size * 0.53f);
        const ImVec2 to(std::round(p.x), std::round(p.y));
        const float px = size * g_scale;
        const float d = std::max(g_scale * 0.9f, 1.0f);
        const ImU32 dark = color(0, 0, 0, 0.55f * alpha), softer = color(0, 0, 0, 0.28f * alpha);
        g_list->AddText(g_font, px, ImVec2(to.x + d * 1.8f, to.y + d * 1.9f), softer, s.c_str());
        g_list->AddText(g_font, px, ImVec2(to.x + d, to.y + d), dark, s.c_str());
        g_list->AddText(g_font, px, ImVec2(to.x - d * 0.5f, to.y), softer, s.c_str());
        g_list->AddText(g_font, px, to, color(0.955f + 0.045f * warm, 0.945f - 0.065f * warm, 0.915f - 0.315f * warm, alpha), s.c_str());
    }

    // What a line can end after: the words, and in Japanese every letter, but nothing that belongs to the one before it starts a line.
    std::vector<std::pair<bool, std::string>> words(const std::string& s)       // first: with a space before it
    {
        static constexpr std::string_view kStays = "、。，．・：；？！」』）ーっゃゅょぁぃぅぇぉッャュョァィゥェォ々", kOpens = "「『（";
        std::vector<std::pair<bool, std::string>> out;
        bool space = false, ended = false, opened = false;
        for (size_t i = 0; i < s.size();)
        {
            const uint8_t c = static_cast<uint8_t>(s[i]);
            const std::string_view letter = std::string_view(s).substr(i, c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
            i += letter.size();
            if (c == ' ')
            {
                space = true;
                continue;
            }
            const bool wide = letter.size() == 3 && c >= 0xE3;      // U+3000 and after
            if (out.empty() || space || (!opened && (ended || wide) && !(wide && kStays.find(letter) != std::string_view::npos)))
            {
                out.emplace_back(space && !out.empty(), letter);
            }
            else
            {
                out.back().second += letter;
            }
            opened = wide && kOpens.find(letter) != std::string_view::npos;
            ended = wide && !opened;
            space = false;
        }
        return out;
    }

    bool over(float x, float y, float w, float h) { return g_mouse.x >= x && g_mouse.x < x + w && g_mouse.y >= y && g_mouse.y < y + h; }

    float warmth(int id, bool hot)
    {
        float& v = g_warm[static_cast<size_t>(id)];
        v += ((hot ? 1.0f : 0.0f) - v) * (1.0f - std::exp(-g_step * (hot ? 16.0f : 7.0f)));
        return v;
    }

    // A box with the game's frame around it and its title on top; the first row's top comes back.
    float box(float x, float y, int rows, const std::string& title)
    {
        const float h = kHead + kRow * static_cast<float>(rows) + kFoot, w = kBox;
        const ImVec2 a = at(x + 13, y + 13), b = at(x + w - 13, y + h - 13);
        g_list->AddRectFilledMultiColor(a, b, color(0.005f, 0.012f, 0.012f, 0.62f), color(0.005f, 0.012f, 0.012f, 0.62f), color(0, 0.004f, 0.004f, 0.76f), color(0, 0.004f, 0.004f, 0.76f));
        g_list->AddRect(a, b, color(0.36f, 0.24f, 0.21f, 0.85f), 0.0f, 0, std::max(1.0f, 0.8f * g_scale));
        const float c = wide(Piece::Corner), half = x + w * 0.5f;
        along(Piece::Edge, x + c - 4, x + w - c + 4, y + 3);
        along(Piece::Edge, x + c - 4, x + w - c + 4, y + h - 3 - high(Piece::Edge), 1.0f, true);
        for (float t = y + c - 4, step = high(Piece::Side), end = y + h - c + 4; t < end - 0.01f; t += step)
        {
            const float part = std::min((end - t) / step, 1.0f);
            piece(Piece::Side, x + 3, t, wide(Piece::Side), step * part, 1.0f, false, false, 1.0f, part);
            piece(Piece::Side, x + w - 3 - wide(Piece::Side), t, wide(Piece::Side), step * part, 1.0f, true, false, 1.0f, part);
        }
        piece(Piece::Corner, x, y);
        piece(Piece::Corner, x + w - c, y, 1.0f, true);
        piece(Piece::Corner, x, y + h - c, 1.0f, false, true);
        piece(Piece::Corner, x + w - c, y + h - c, 1.0f, true, true);
        const float crown = wide(Piece::Crown), up = high(Piece::Crown) - 6.0f;
        piece(Piece::Crown, half - crown, y - 3 - up);
        piece(Piece::Crown, half, y - 3 - up, 1.0f, true);
        piece(Piece::Crown, half - crown, y + h - 5 - high(Piece::Crown) + up, 1.0f, false, true);
        piece(Piece::Crown, half, y + h - 5 - high(Piece::Crown) + up, 1.0f, true, true);
        const float bar = std::max(textWide(title, kTitle) + 44.0f, 176.0f), end = wide(Piece::TitleLeft);
        const float t = y + 1.0f;
        piece(Piece::TitleLeft, half - bar * 0.5f, t);
        along(Piece::TitleMiddle, half - bar * 0.5f + end, half + bar * 0.5f - end, t);
        piece(Piece::TitleRight, half + bar * 0.5f - end, t);
        write(title, half, t + 10.4f, kTitle, 0.0f, 0.5f, bar - 20.0f);
        return y + kHead;
    }

    // A row's name on the left; says whether the mouse is on it, and shows `tip` while it is.
    bool row(int id, float x, float y, const std::string& name, float room, const char* tip = nullptr, const char* note = nullptr)
    {
        const bool hot = g_drag < 0 ? over(x + 14, y, kBox - 28, kRow) : g_drag == id;
        const float warm = warmth(id, hot);
        if (warm > 0.01f)
        {
            const ImU32 full = color(0.80f, 0.62f, 0.30f, 0.115f * warm), none = color(0.80f, 0.62f, 0.30f, 0.0f);
            const float middle = x + kBox * 0.42f;
            g_list->AddRectFilledMultiColor(at(x + 14, y + 1), at(middle, y + kRow - 1), none, full, full, none);
            g_list->AddRectFilledMultiColor(at(middle, y + 1), at(x + kBox - 14, y + kRow - 1), full, none, none, full);
        }
        write(name, x + kIn, y + kRow * 0.5f, kLabel, warm, 0.0f, room);
        g_hits += hot && g_click;
        if (hot && tip)
        {
            g_tip = tip;
            g_note = note ? note : "";
        }
        return hot;
    }

    void orb(Piece p, float cx, float cy, float warm, float alpha = 1.0f)
    {
        piece(p, cx - kOrb * 0.5f, cy - kOrb * 0.5f, kOrb, kOrb, 0.90f + 0.10f * warm, false, false, 1.0f, 1.0f, alpha);
        if (warm > 0.01f)
        {
            glow(cx, cy, 17.0f, 0.62f, 0.80f, 1.0f, 0.26f * warm);
        }
    }

    // Where the round buttons of all rows end.
    float rightEnd(float x) { return x + kBox - kIn - kOrbRim; }

    void check(int id, float x, float y, const std::string& name, bool& value, const char* tip = nullptr, const char* note = nullptr)
    {
        const bool hot = row(id, x, y, name, kBox - 2 * kIn - 40, tip, note);
        if (hot && g_click)
        {
            value = !value;
        }
        orb(value ? Piece::Check : Piece::Empty, rightEnd(x), y + kRow * 0.5f, g_warm[static_cast<size_t>(id)]);
    }

    // Two arrows with the value between them; -1, 0 or 1: the step asked for.
    int choose(int id, float x, float y, const std::string& name, const std::string& value, const char* tip = nullptr, const char* note = nullptr)
    {
        const float r = rightEnd(x), l = r - kField + 2 * kOrbRim, cy = y + kRow * 0.5f;
        const bool hot = row(id, x, y, name, l - kOrbRim - x - kIn - 8, tip, note);
        const bool left = hot && std::hypot(g_mouse.x - l, g_mouse.y - cy) < kOrbRim + 3, right = hot && std::hypot(g_mouse.x - r, g_mouse.y - cy) < kOrbRim + 3;
        const float warm = g_warm[static_cast<size_t>(id)];
        // A dark field between the two.
        const ImU32 deep = color(0, 0, 0, 0.42f), none = color(0, 0, 0, 0.0f);
        const float m = (l + r) * 0.5f;
        g_list->AddRectFilledMultiColor(at(l, cy - 11), at(m, cy + 11), none, deep, deep, none);
        g_list->AddRectFilledMultiColor(at(m, cy - 11), at(r, cy + 11), deep, none, none, deep);
        orb(Piece::Left, l, cy, left ? warm : 0.0f);
        orb(Piece::Right, r, cy, right ? warm : 0.0f);
        write(value, m, cy, kValue, warm, 0.5f, r - l - 2 * kOrbRim - 8);
        if (!hot)
        {
            return 0;
        }
        return g_click ? left ? -1 : right || g_mouse.x > l ? 1 : 0 : g_wheel > 0 ? -1 : g_wheel < 0 ? 1 : 0;
    }

    template <class T>
    void turn(T& value, int step, int count)
    {
        if (step && count > 0)
        {
            value = static_cast<T>((static_cast<int>(value) + step + count) % count);
        }
    }

    void slide(int id, float x, float y, const std::string& name, Slider& s, const char* tip = nullptr, const char* note = nullptr)
    {
        if (s.max <= 0)
        {
            return;
        }
        const float r = rightEnd(x), l = r - kField + 2 * kOrbRim, cy = y + kRow * 0.5f;
        const bool hot = row(id, x, y, name, l - kOrbRim - x - kIn - 8, tip, note);
        const float warm = g_warm[static_cast<size_t>(id)];
        const bool minus = hot && g_drag < 0 && std::hypot(g_mouse.x - l, g_mouse.y - cy) < kOrbRim + 2, plus = hot && g_drag < 0 && std::hypot(g_mouse.x - r, g_mouse.y - cy) < kOrbRim + 2;
        const float from = l + kOrbRim + 9, to = r - kOrbRim - 9;
        const int step = std::max((s.max + 10) / 20, 1);
        if (g_click && hot)
        {
            if (minus || plus)
            {
                s.value += plus ? step : -step;
            }
            else if (g_mouse.x > l)
            {
                g_drag = id;
            }
        }
        if (hot && g_wheel)
        {
            s.value += g_wheel > 0 ? step : -step;
        }
        if (g_drag == id)
        {
            s.value = static_cast<int>(std::lround(std::clamp((g_mouse.x - from) / (to - from), 0.0f, 1.0f) * static_cast<float>(s.max)));
        }
        s.value = std::clamp(s.value, 0, s.max);
        along(Piece::Bar, l + 8, r - 8, cy - kOrb * 0.5f);
        const float k = from + (to - from) * static_cast<float>(s.value) / static_cast<float>(s.max);
        // What is chosen shines faintly along the groove.
        g_list->AddRectFilledMultiColor(at(from - 7, cy - 1.6f), at(k, cy + 1.1f), color(0.55f, 0.75f, 0.95f, 0.05f), color(0.55f, 0.75f, 0.95f, 0.36f + 0.2f * warm),
            color(0.55f, 0.75f, 0.95f, 0.36f + 0.2f * warm), color(0.55f, 0.75f, 0.95f, 0.05f));
        orb(Piece::Minus, l, cy, minus ? warm : 0.0f);
        orb(Piece::Plus, r, cy, plus ? warm : 0.0f);
        const float knob = wide(Piece::Knob);
        piece(Piece::Knob, k - knob * 0.5f + 0.4f, cy - knob * 0.5f + 0.6f, 0.92f + 0.08f * warm);
        glow(k, cy, 12.0f, 0.62f, 0.80f, 1.0f, 0.30f * warm);
    }

    bool button(int id, float cx, float cy, float w, const std::string& name)
    {
        const bool hot = g_drag < 0 && over(cx - w * 0.5f, cy - 17, w, 34);
        const float warm = warmth(id, hot), light = 0.88f + 0.12f * warm, y = cy - 16.6f, x = cx - w * 0.5f;
        const float l = wide(Piece::PlateLeft), r = wide(Piece::PlateRight);
        along(Piece::PlateMiddle, x + l, x + w - r + 2.0f, y, light);
        piece(Piece::PlateLeft, x, y, light);
        piece(Piece::PlateRight, x + w - r + 2.0f, y, light);
        glow(x + 8.4f, cy, 15.0f, 0.62f, 0.80f, 1.0f, 0.42f * warm);
        glow(x + w - 9.8f, cy, 15.0f, 0.62f, 0.80f, 1.0f, 0.42f * warm);
        write(name, cx, cy, kLabel, warm, 0.5f, w - 52);
        g_hits += hot && g_click;
        return hot && g_click;
    }

    // ImGui's context is made anew with the window: so is the font in it. The game's own, and Windows' letters for those it doesn't have.
    void needFont()
    {
        if (g_fontOf == ImGui::GetCurrentContext() && g_font)
        {
            return;
        }
        g_fontOf = ImGui::GetCurrentContext();
        ImGuiIO& io = ImGui::GetIO();
        g_font = GetFileAttributesW(L"font\\ANTQS__.TTF") != INVALID_FILE_ATTRIBUTES ? io.Fonts->AddFontFromFileTTF("font\\ANTQS__.TTF", 22.0f) : nullptr;
        if (!g_font)
        {
            g_font = io.Fonts->Fonts[0];
            return;
        }
        char windows[MAX_PATH] = {};
        GetWindowsDirectoryA(windows, MAX_PATH);
        const auto also = [&](std::initializer_list<const char*> names) {
            for (const char* name : names)
            {
                const std::string path = std::string(windows) + name;
                if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                {
                    ImFontConfig config;
                    config.MergeMode = true;
                    io.Fonts->AddFontFromFileTTF(path.c_str(), 22.0f, &config);
                    break;
                }
            }
        };
        also({"\\Fonts\\pala.ttf", "\\Fonts\\georgia.ttf", "\\Fonts\\segoeui.ttf"});
        if (g_language == kJapanese)    // 14 MB of the game's memory from the page's first opening on
        {
            also({"\\Fonts\\YuGothM.ttc", "\\Fonts\\meiryo.ttc", "\\Fonts\\msgothic.ttc"});
        }
    }

    // The pictures' file is read ahead, on a thread of its own.
    void readPieces()
    {
        if (!g_reading)
        {
            g_reading = DDrawRhi::Anc::read("Options page", DDrawRhi::Anc::path(L"pagine.anc", L"ANCARIA_PAGINE"), {"pezzi"}, 0);
        }
    }
}

bool OptionsPage::available()
{
    if (!Config::ui.optionsPage || !Config::ddraw.nvrhi || Config::ddraw.vulkan || !Config::ui.menuPages || !DDrawRhi::Pagine::available())
    {
        return false;
    }
    readPieces();
    return g_reading->state >= 0;
}

void OptionsPage::open(const std::string& language)
{
    g_language = Language::ofOurs(language);
    readOurs();
    g_warm.fill(0.0f);
    g_drag = -1;
    g_clicks = g_hits = 0;
    g_alpha = 0.0f;
    g_tipShown = 0.0f;
    g_tipNow.clear();
    g_noteNow.clear();
    g_first = true;
}

OptionsPage::Answer OptionsPage::draw(Game& game, const Labels& l)
{
    readPieces();
    if (!g_pieces && g_reading->state > 0 && !g_reading->pictures.empty())
    {
        g_pieces = DDrawRhi::Anc::upload(DDrawRhi::Context::commands(), g_reading->pictures[0], "options pieces");
    }
    ImGuiIO& io = ImGui::GetIO();
    if (!g_pieces)
    {
        return g_reading->state < 0 || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? Answer::Cancel : Answer::None;
    }
    needFont();
    g_list = ImGui::GetBackgroundDrawList();
    g_step = std::clamp(io.DeltaTime, 0.0f, 0.05f);
    g_scale = std::min(io.DisplaySize.x / 1024.0f, io.DisplaySize.y / 768.0f);
    g_x = std::floor((io.DisplaySize.x - 1024.0f * g_scale) * 0.5f);
    g_y = std::floor((io.DisplaySize.y - 768.0f * g_scale) * 0.5f);
    g_alpha = g_first ? 0.0f : std::min(g_alpha + g_step / 0.22f, 1.0f);
    g_first = false;
    g_mouse = ImGui::IsMousePosValid() ? ImVec2((io.MousePos.x - g_x) / g_scale, (io.MousePos.y - g_y) / g_scale) : ImVec2(-1e6f, -1e6f);
    g_click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    g_down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    g_clicks += g_click;
    g_wheel = io.MouseWheel > 0.0f ? 1 : io.MouseWheel < 0.0f ? -1 : 0;
    if (!g_down)
    {
        g_drag = -1;
    }
    g_tip.clear();
    g_note.clear();
    const auto after = [](float y, int rows) { return y + kHead + kRow * static_cast<float>(rows) + kFoot + kGap; };
    const char* later = text(NextStart);
    const char* dark = g_ours.light ? nullptr : text(WithLight);

    // On the left what the world looks like, on which screen, and how things are picked up.
    float top = kTop, y = box(kLeft, top, 8, l.graphics);
    check(0, kLeft, y, text(Light), g_ours.light, text(LightTip), WorldLight::ready() ? nullptr : later);
    y += kRow;
    Slider night = {g_ours.night, 100};
    slide(30, kLeft, y, text(Night), night, text(NightTip), dark);
    g_ours.night = night.value;
    check(31, kLeft, y + kRow, text(Hero), g_ours.hero, text(HeroTip), dark);
    y += kRow;
    const char* snow[] = {text(SnowGame), text(SnowSometimes), text(SnowAlways)};
    turn(g_ours.snow, choose(1, kLeft, y + kRow, text(Snow), snow[g_ours.snow], text(SnowTip), dark), 3);
    check(26, kLeft, y + 2 * kRow, text(Living), g_ours.living, text(LivingTip), dark);
    Slider sharp = {g_ours.sharpness, 100};
    slide(23, kLeft, y + 3 * kRow, text(Sharp), sharp, text(SharpTip));
    g_ours.sharpness = sharp.value;
    const std::string edges[] = {text(Off), l.low, l.medium, l.high};
    turn(g_ours.edges, choose(2, kLeft, y + 4 * kRow, text(Edges), edges[g_ours.edges], text(EdgesTip)), 4);
    const std::string look = std::string(Filter::says(g_ours.look, g_language)) + (g_language == kJapanese ? "" : " ") + text(LookKey);
    turn(g_ours.look, choose(29, kLeft, y + 5 * kRow, text(Look), Filter::name(g_ours.look, g_language), look.c_str()), Filter::kinds);
    top = after(top, 8);
    y = box(kLeft, top, 5, text(Screen));
    const auto monitor = g_ours.monitor;
    const auto mode = g_ours.mode;
    turn(g_ours.monitor, choose(4, kLeft, y, text(Screens), g_monitors[g_ours.monitor].second, text(ScreensTip), later), static_cast<int>(g_monitors.size()));
    const char* modes[] = {text(ModeFull), text(ModeBorderless), text(ModeWindow), text(ModeResizable)};
    const char* modeTips[] = {text(FullTip), text(BorderlessTip), text(WindowTip), text(ResizableTip)};
    const auto kind = static_cast<size_t>(g_ours.mode);
    turn(g_ours.mode, choose(24, kLeft, y + kRow, text(Mode), modes[kind], modeTips[kind]), static_cast<int>(WindowMode::Kind::count));
    if (g_ours.monitor != monitor || g_ours.mode != mode)
    {
        listSizes(g_ours, false);
    }
    size_t size = 0;
    while (size + 1 < g_sizes.size() && (g_sizes[size].cx != g_ours.width || g_sizes[size].cy != g_ours.height))
    {
        ++size;
    }
    const SIZE own = automatic(g_ours);
    turn(size, choose(25, kLeft, y + 2 * kRow, text(Picture), size ? std::format("{} x {}", g_ours.width, g_ours.height) : std::format("{} x {} (auto)", own.cx, own.cy),
        text(PictureTip), later), static_cast<int>(g_sizes.size()));
    g_ours.width = g_sizes[size].cx;
    g_ours.height = g_sizes[size].cy;
    const int n = g_frames[static_cast<size_t>(g_ours.frames)];
    turn(g_ours.frames, choose(5, kLeft, y + 3 * kRow, text(Frames), n < 0 ? text(AsMonitor) : n ? std::to_string(n) : text(NoLimit), text(FramesTip)), static_cast<int>(g_frames.size()));
    check(6, kLeft, y + 4 * kRow, text(Sync), g_ours.sync, text(SyncTip));
    top = after(top, 5);
    y = box(kLeft, top, 2, l.collectTitle);
    check(7, kLeft, y, l.anim, game.pickupAnim, text(AnimTip));
    const std::string* collect[] = {&l.gold, &l.uniques, &l.everything};
    turn(game.pickupAuto, choose(8, kLeft, y + kRow, l.collect, *collect[std::clamp(game.pickupAuto, 0, 2)]), 3);
    const float leftEnd = after(top, 2) - kGap;

    // On the right the sounds, the interface, the map and the help in the fight, the net.
    top = kTop;
    y = box(kRight, top, 5, l.soundOptions);
    check(9, kRight, y, l.sound, game.sound);
    slide(10, kRight, y + kRow, l.sfx, game.sfx);
    slide(11, kRight, y + 2 * kRow, l.speech, game.voice);
    slide(12, kRight, y + 3 * kRow, l.music, game.music);
    const std::string* quality[] = {&l.qualityLow, &l.qualityMid, &l.qualityHigh};
    if (const int step = choose(13, kRight, y + 4 * kRow, l.quality, *quality[std::clamp(game.soundQuality, 0, 2)]))
    {
        do
        {
            turn(game.soundQuality, step, 3);
        } while (!game.qualityShown[game.soundQuality] && (game.qualityShown[0] || game.qualityShown[1] || game.qualityShown[2]));
    }
    top = after(top, 5);
    const int others = 6 + (g_windows ? 1 : 0) + (g_films ? 1 : 0) + (game.violenceShown ? 1 : 0);
    y = box(kRight, top, others, l.other);
    const char* sizes[] = {text(Large), text(Middle), text(Small)};
    turn(g_ours.size, choose(3, kRight, y, text(Size), sizes[g_ours.size], text(SizeTip), later), 3);
    if (g_windows)
    {
        y += kRow;
        g_ours.windows ^= choose(28, kRight, y, text(Windows), text(g_ours.windows ? WindowsNew : WindowsOld), text(WindowsTip)) != 0;
    }
    if (g_films)
    {
        y += kRow;
        check(22, kRight, y, text(Films), g_ours.films, text(FilmsTip));
    }
    y += kRow;
    check(27, kRight, y, text(Crowds), g_ours.crowd, text(CrowdsTip), dark);
    check(14, kRight, y + kRow, l.follow, game.autoTrack);
    check(15, kRight, y + 2 * kRow, l.autosave, game.autosave);
    check(16, kRight, y + 3 * kRow, l.explore, game.exploreMap);
    slide(17, kRight, y + 4 * kRow, l.mapAlpha, game.mapAlpha);
    if (game.violenceShown)
    {
        check(18, kRight, y + 5 * kRow, l.violence, game.violence);
    }
    top = after(top, others);
    y = box(kRight, top, 1, l.multiplayer);
    if (choose(19, kRight, y, l.dataFlow, game.netSlow ? l.slow : l.fast))
    {
        game.netSlow = !game.netSlow;
    }

    // Underneath: what the row under the mouse does; without one, whose work this is.
    const bool same = g_tip == g_tipNow;
    g_tipShown += ((same ? 1.0f : 0.0f) - g_tipShown) * (1.0f - std::exp(-g_step * (same ? 9.0f : 22.0f)));
    if (!same && g_tipShown < 0.06f)
    {
        g_tipNow = g_tip;
        g_noteNow = g_note;
    }
    const float below = leftEnd + 25.0f, room = kBox - 2 * kIn + 10;
    if (g_tipNow.empty())
    {
        write(std::string("Sacra Ancaria, ") + text(By) + (g_language == kJapanese ? "Bardur" : " Bardur"), kLeft + kIn, below, kTip, 0.55f, 0.0f, room, 0.85f * g_tipShown);
    }
    else
    {
        // Word by word into the box's width.
        std::vector<std::string> lines(1);
        for (const auto& [space, word] : words(g_tipNow))
        {
            if (!lines.back().empty() && textWide(lines.back() + (space ? " " : "") + word, kTip) > room)
            {
                lines.emplace_back();
            }
            lines.back() += (space && !lines.back().empty() ? " " : "") + word;
        }
        float at = below;
        for (const std::string& line : lines)
        {
            write(line, kLeft + kIn, at, kTip, 0.12f, 0.0f, room, 0.95f * g_tipShown);
            at += kTip * 1.12f;
        }
        write(g_noteNow, kLeft + kIn, at, kTip, 1.0f, 0.0f, room, 0.95f * g_tipShown);
    }

    const float line = 706.0f;
    const bool cancel = button(20, kRight + kBox * 0.25f, line, 190.0f, l.cancel) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    const bool ok = button(21, kRight + kBox * 0.75f, line, 190.0f, l.ok) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if (cancel || ok)
    {
        LOG("Options page: {} clicks of the mouse, {} on something; it is at {:.0f},{:.0f} of the page, {:.0f}x{:.0f} pixels", g_clicks, g_hits, g_mouse.x, g_mouse.y,
            io.DisplaySize.x, io.DisplaySize.y);
    }
    return cancel ? Answer::Cancel : ok ? Answer::Accept : Answer::None;
}

void OptionsPage::apply()
{
    if (g_ours == g_before)
    {
        return;
    }
    const wchar_t* ini = ConfigFile::path().c_str();
    bool saved = true;
    std::string what;
    const auto put = [&](const wchar_t* section, const wchar_t* key, const std::wstring& value) {
        saved &= WritePrivateProfileStringW(section, key, value.c_str(), ini) != 0;
        what += (what.empty() ? "" : ", ") + utf8(key) + "=" + utf8(value);
    };
    if (g_ours.light != g_before.light)
    {
        put(L"Render", L"Luce", g_ours.light ? L"1" : L"0");
        if (g_ours.light && WorldLight::tooMuch())
        {
            put(L"Render", L"LuceAuto", L"2");      // wanted although it is slow here: the next time too
            Config::render.luceAuto = 2;
        }
        WorldLight::turn(g_ours.light);
    }
    if (g_ours.snow != g_before.snow)
    {
        put(L"Render", L"Snow", std::to_wstring(g_ours.snow));
        Config::render.snow = g_ours.snow;
    }
    if (g_ours.living != g_before.living)
    {
        for (const Alive& l : kLiving)
        {
            put(L"Render", l.key, g_ours.living ? L"1" : L"0");
            l.on = g_ours.living;
        }
    }
    if (g_ours.crowd != g_before.crowd)
    {
        put(L"Render", L"Crowd", g_ours.crowd ? L"1" : L"0");
        Config::render.crowd = g_ours.crowd ? 1 : 0;
    }
    if (g_ours.edges != g_before.edges)
    {
        constexpr const wchar_t* kNames[] = {L"Off", L"Low", L"Medium", L"High"};
        put(L"Render", L"SMAA", kNames[g_ours.edges]);
        Config::render.smaa = g_ours.edges;
    }
    if (g_ours.night != g_before.night)
    {
        put(L"Render", L"Night", std::to_wstring(g_ours.night));
        Config::render.night = g_ours.night;
    }
    if (g_ours.hero != g_before.hero)
    {
        put(L"Render", L"HeroLight", g_ours.hero ? L"1" : L"0");
        Config::render.heroLight = g_ours.hero;
    }
    if (g_ours.sharpness != g_before.sharpness)
    {
        put(L"Render", L"Sharpness", std::to_wstring(g_ours.sharpness));
        Config::render.sharpness = g_ours.sharpness;
    }
    if (g_ours.look != g_before.look)
    {
        put(L"Render", L"Filter", Filter::kKeys[g_ours.look]);
        Filter::choose(g_ours.look);
    }
    const auto next = [](const Ours& o) {
        const SIZE own = automatic(o);
        return o.width ? fullSize(o.width, o.height) : fullSize(own.cx, own.cy);
    };
    if (g_ours.size != g_before.size || (g_ours.size && next(g_ours) != next(g_before)))
    {
        // The setting counts in pixels: for the resolution the game has at the next start.
        wchar_t value[16] = L"0";
        if (g_ours.size)
        {
            swprintf_s(value, L"%.2f", std::max(std::round(next(g_ours) * kSizes[g_ours.size] * 100.0f) / 100.0f, 1.0f));
        }
        put(L"UI", L"Scale", value);
    }
    if (g_ours.monitor != g_before.monitor)
    {
        put(L"Display", L"Monitor", g_monitors[g_ours.monitor].first);
        Monitor::want(g_monitors[g_ours.monitor].first);
    }
    if (g_ours.width != g_before.width || g_ours.height != g_before.height)
    {
        put(L"Display", L"Width", std::to_wstring(g_ours.width));
        put(L"Display", L"Height", std::to_wstring(g_ours.height));
        Config::display.width = g_ours.width;
        Config::display.height = g_ours.height;
    }
    if (g_ours.mode != g_before.mode)
    {
        constexpr const char* kNames[] = {"full screen", "borderless", "window", "resizable window"};
        WindowMode::want(g_ours.mode, 400);     // after the click that closes the game's window under the page (Controller::clickAt)
        what += (what.empty() ? "" : ", ") + std::string("mode=") + kNames[static_cast<size_t>(g_ours.mode)];
    }
    if (g_ours.frames != g_before.frames)
    {
        const int limit = g_frames[static_cast<size_t>(g_ours.frames)];
        put(L"Display", L"FpsLimit", std::to_wstring(limit));
        put(L"Display", L"FpsLimitMenu", std::to_wstring(limit ? limit : -1));
        Config::display.fpsLimit = limit;
        Config::display.fpsLimitMenu = limit ? limit : -1;
    }
    if (g_ours.sync != g_before.sync)
    {
        put(L"Display", L"VSync", g_ours.sync ? L"1" : L"0");
        Config::display.vsync = g_ours.sync;
    }
    if (g_ours.films != g_before.films)
    {
        put(L"UI", L"Films", g_ours.films ? L"1" : L"0");
        put(L"UI", L"OpeningLogos", g_ours.films ? L"1" : L"0");
        Config::ui.films = Config::ui.openingLogos = g_ours.films;
    }
    if (g_ours.windows != g_before.windows)
    {
        put(L"UI", L"Panels", g_ours.windows ? L"1" : L"0");
        Config::ui.panels = g_ours.windows;
    }
    g_before = g_ours;
    LOG("Options page: {} ({} SacredBild.ini)", what, saved ? "saved to" : "could not all be written to");
}
