#include "ui/options_page.h"
#include "ui/page_kit.h"
#include "ddrawrhi/anc.h"
#include "controller/key_play.h"
#include "controller/keys.h"
#include "display/monitor.h"
#include "display/resolution.h"
#include "display/window_mode.h"
#include "game/autosave.h"
#include "game/files.h"
#include "game/film.h"
#include "game/language.h"
#include "log.h"
#include "render/crowd.h"
#include "ui/voices.h"
#include "render/filter.h"
#include "render/world_light.h"
#include "rhi/rhi.h"
#include "settings/config.h"
#include "settings/config/camera.h"
#include "settings/config/ddraw.h"
#include "settings/config/display.h"
#include "settings/config/game.h"
#include "settings/config/input.h"
#include "settings/config/render.h"
#include "settings/config/sound.h"
#include "settings/config/ui.h"
#include "sound/space.h"
#include "ui/ui_canvas.h"

#include <imgui.h>

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace PageKit;
    using OptionsPage::Answer;
    using OptionsPage::Slider;

    // ---- Words ----

    enum Text
    {
        Light, LightTip, Night, NightTip, Lamps, LampsTip, Hero, HeroTip, Figures, FiguresTip, Snow, SnowTip, SnowGame, SnowSometimes, SnowAlways, Living, LivingTip, Crowds, CrowdsTip, WithLight, Sharp, SharpTip, Edges, EdgesTip, EdgesMost, EdgesMostTip, Look, LookKey, Off, Size, SizeTip, Large, Middle, Small, Windows, WindowsTip, WindowsNew, WindowsCards, WindowsOld, Maps, MapsTip, MapsInk, MapsOld,
        Screen, Screens, ScreensTip,
        Automatic, Primary, Mode, ModeFull, ModeBorderless, ModeWindow, ModeResizable, FullTip, BorderlessTip, WindowTip, ResizableTip, Picture, PictureTip, Frames, FramesTip, AsMonitor, NoLimit, Sync, SyncTip, Films, FilmsTip, Shake, ShakeTip, NextStart, AnimTip, By, textCount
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
        {"Lamps and torches", "Lampioni e torce", "Laternen und Fackeln", "Lanternes et torches", "Faroles y antorchas"},
        {"How strongly lamps, lanterns, torches and lit windows shine: less to the left, until they are out; all the way to the right as usual.",
            "Quanto fanno luce lampioni, lanterne, torce e finestre accese: meno verso sinistra, fino a spegnersi; tutto a destra come di solito.",
            "Wie stark Lampen, Laternen, Fackeln und erleuchtete Fenster scheinen: nach links schwächer, bis sie aus sind; ganz rechts wie gewohnt.",
            "La force des réverbères, lanternes, torches et fenêtres éclairées : plus faible vers la gauche, jusqu'à s'éteindre ; tout à droite, comme d'habitude.",
            "La fuerza de farolas, faroles, antorchas y ventanas encendidas: menos hacia la izquierda, hasta apagarse; del todo a la derecha, como siempre."},
        {"Hero's light", "Luce dell'eroe", "Licht des Helden", "Lumière du héros", "Luz del héroe"},
        {"By night and underground a soft light goes with the hero. Off: only the moon, the lamps and the fires.",
            "Di notte e nei sotterranei una luce morbida accompagna l'eroe. Spenta: restano solo la luna, le lampade e i fuochi.",
            "Nachts und unter der Erde begleitet den Helden ein sanftes Licht. Aus: nur Mond, Lampen und Feuer.",
            "La nuit et sous terre, une douce lumière accompagne le héros. Sinon : seulement la lune, les lampes et les feux.",
            "De noche y bajo tierra, una luz suave acompaña al héroe. Si no: solo la luna, las lámparas y las hogueras."},
        {"Characters", "Personaggi", "Figuren", "Personnages", "Personajes"},
        {"How much the light shapes heroes, people and beasts: metal shines, cloth does not, arms and cloaks shade the body. All the way to the left: as before.",
            "Quanto la luce modella eroi, gente e mostri: il metallo brilla, la stoffa no, braccia e mantelli fanno ombra sul corpo. Tutto a sinistra: come prima.",
            "Wie stark das Licht Helden, Leute und Bestien formt: Metall glänzt, Stoff nicht, Arme und Umhänge werfen Schatten auf den Körper. Ganz links: wie zuvor.",
            "À quel point la lumière modèle héros, gens et monstres : le métal brille, le tissu non, bras et capes font de l'ombre sur le corps. Tout à gauche : comme avant.",
            "Cuánto modela la luz a héroes, gentes y monstruos: el metal brilla, la tela no, los brazos y las capas dan sombra al cuerpo. Del todo a la izquierda: como antes."},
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
        {"Wind, falling leaves, smoking chimneys, footprints in snow and sand, dust, butterflies, thunderstorms, and no two beasts alike.",
            "Vento, foglie che cadono, camini che fumano, orme nella neve e nella sabbia, polvere, farfalle, temporali, e mai due bestie uguali.",
            "Wind, fallende Blätter, rauchende Kamine, Spuren in Schnee und Sand, Staub, Schmetterlinge, Gewitter, und kein Tier gleicht dem anderen.",
            "Vent, feuilles qui tombent, cheminées qui fument, traces dans la neige et le sable, poussière, papillons, orages, et pas deux bêtes pareilles.",
            "Viento, hojas que caen, chimeneas que humean, huellas en la nieve y la arena, polvo, mariposas, tormentas, y nunca dos bestias iguales."},
        {"Crowded towns", "Città popolose", "Belebte Städte", "Villes animées", "Ciudades con vida"},
        {"More people in towns and villages, only to look at: at the market, at the well, on the benches. And now and then a merchant with a wagon full of rare goods.",
            "Più gente in città e villaggi, solo da guardare: al mercato, al pozzo, sulle panchine. E ogni tanto un mercante con un carro di merce rara.",
            "Mehr Leute in Städten und Dörfern, nur zum Ansehen: auf dem Markt, am Brunnen, auf den Bänken. Und hin und wieder ein Händler mit einem Wagen voll seltener Ware.",
            "Plus de monde dans les villes et les villages, pour le plaisir des yeux : au marché, au puits, sur les bancs. Et parfois un marchand avec un chariot d'objets rares.",
            "Más gente en ciudades y pueblos, solo para verla: en el mercado, en el pozo, en los bancos. Y de vez en cuando un mercader con un carro de objetos raros."},
        {"Only with the new light on.", "Solo con la luce nuova accesa.", "Nur mit dem neuen Licht.", "Seulement avec la nouvelle lumière.", "Solo con la luz nueva encendida."},
        {"Sharpness", "Nitidezza", "Schärfe", "Netteté", "Nitidez"},
        {"How crisp the world looks: softer to the left, sharper to the right.", "Quanto è inciso il mondo: più morbido verso sinistra, più nitido verso destra.",
            "Wie scharf die Welt aussieht: nach links weicher, nach rechts schärfer.", "La netteté du monde : plus doux vers la gauche, plus net vers la droite.",
            "La nitidez del mundo: más suave hacia la izquierda, más nítido hacia la derecha."},
        {"Smooth edges", "Bordi lisci", "Kantenglättung", "Bords lisses", "Bordes suaves"},
        {"Takes the steps off the outlines of people and things.", "Toglie gli scalini dai contorni di personaggi e oggetti.",
            "Glättet die Umrisse von Figuren und Gegenständen.", "Adoucit les contours des personnages et des objets.",
            "Suaviza los contornos de personajes y objetos."},
        {"Maximum", "Massimo", "Maximal", "Maximum", "Máximo"},
        {"The world is drawn larger than the screen and then brought back to size: the finest edges and details. For strong graphics cards; if it is too much, it goes back by itself.",
            "Il mondo è disegnato più grande dello schermo e poi riportato a misura: bordi e dettagli più fini. Per schede video forti; se è troppo, torna indietro da solo.",
            "Die Welt wird größer als der Bildschirm gezeichnet und dann verkleinert: feinste Kanten und Details. Für starke Grafikkarten; ist es zu viel, geht es von selbst zurück.",
            "Le monde est dessiné plus grand que l'écran, puis ramené à sa taille : les contours et les détails les plus fins. Pour les cartes graphiques puissantes ; si c'est trop, il revient tout seul en arrière.",
            "El mundo se dibuja más grande que la pantalla y luego se reduce: los bordes y los detalles más finos. Para tarjetas gráficas potentes; si es demasiado, vuelve atrás por sí solo."},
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
        {"The backpack, the hero's sheet, the arts, the book, the merchant and the chest, drawn anew and with more to read; or the game's own. Shift over a thing: its card as it always was.",
            "Zaino, scheda dell'eroe, arti, libro, mercante e baule ridisegnati, con più cose da leggere; oppure quelli del gioco. Con Maiusc su un oggetto: la sua scheda di sempre.",
            "Rucksack, Heldenblatt, Künste, Buch, Händler und Truhe neu gezeichnet, mit mehr zu lesen; oder die des Spiels. Umschalt über einem Gegenstand: seine Karte wie immer.",
            "Le sac, la fiche du héros, les arts, le livre, le marchand et le coffre redessinés, avec plus à lire ; ou ceux du jeu. Maj sur un objet : sa fiche de toujours.",
            "La mochila, la ficha del héroe, las artes, el libro, el mercader y el cofre dibujados de nuevo, con más que leer; o los del juego. Mayús sobre un objeto: su ficha de siempre."},
        {"New", "Nuove", "Neu", "Nouvelles", "Nuevas"},
        {"New, old cards", "Nuove, schede di sempre", "Neu, alte Karten", "Nouvelles, fiches de toujours", "Nuevas, fichas de siempre"},
        {"As ever", "Di sempre", "Wie immer", "Comme toujours", "Las de siempre"},
        {"Maps", "Mappe", "Karten", "Cartes", "Mapas"},
        {"The map of the world (M) and the one over the game (Tab), drawn by hand with ink and washes of colour; or the game's own, as they always were.",
            "La mappa del mondo (M) e quella sopra il gioco (Tab), disegnate a mano con inchiostro e acquerello; oppure quelle del gioco, come sono sempre state.",
            "Die Weltkarte (M) und die Karte über dem Spiel (Tab), von Hand mit Tinte und Aquarell gezeichnet; oder die des Spiels, wie sie immer waren.",
            "La carte du monde (M) et celle qui se pose sur le jeu (Tab), dessinées à la main, à l'encre et à l'aquarelle ; ou celles du jeu, comme toujours.",
            "El mapa del mundo (M) y el que se ve sobre el juego (Tab), dibujados a mano con tinta y acuarela; o los del juego, como siempre."},
        {"By hand", "A mano", "Von Hand", "À la main", "A mano"},
        {"As ever", "Di sempre", "Wie immer", "Comme toujours", "Los de siempre"},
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
        {"The monitor switches to the game's resolution. With Alt+Tab the game steps aside and the desktop is as it was.",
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
        {"How many frames per second. More of them are smoother; the game's own speed never changes. The original has 60.",
            "Quanti al secondo: di più è più fluido, la velocità del gioco non cambia mai. L'originale ne ha 60.",
            "Mehr Bilder wirken flüssiger; die Geschwindigkeit des Spiels bleibt immer gleich. Das Original hat 60.",
            "Plus il y en a, plus c'est fluide ; la vitesse du jeu ne change jamais. L'original en a 60.",
            "Cuantas más, más fluido; la velocidad del juego no cambia nunca. El original tiene 60."},
        {"As the monitor", "Come il monitor", "Wie der Monitor", "Comme l'écran", "Como el monitor"},
        {"No limit", "Senza limite", "Ohne Grenze", "Sans limite", "Sin límite"},
        {"Vertical sync", "Sincronia verticale", "Vertikale Synchronisation", "Synchronisation verticale", "Sincronía vertical"},
        {"No tearing when the view moves.", "Niente immagini spezzate quando la vista scorre.", "Keine zerrissenen Bilder, wenn sich die Sicht bewegt.",
            "Pas d'images coupées quand la vue bouge.", "Sin imágenes cortadas cuando la vista se mueve."},
        {"Remade films", "Filmati rifatti", "Neue Filme", "Films refaits", "Vídeos rehechos"},
        {"The logos, the intro and the films between the acts in 4K, 60 frames per second. Off: the originals.",
            "I marchi, l'introduzione e i filmati fra un atto e l'altro in 4K, 60 fotogrammi al secondo. Spento: gli originali.",
            "Die Logos, das Intro und die Filme zwischen den Akten in 4K, 60 Bilder pro Sekunde. Aus: die Originale.",
            "Les logos, l'introduction et les films entre les actes en 4K, 60 images par seconde. Sinon : les originaux.",
            "Los logotipos, la introducción y los vídeos entre los actos en 4K, 60 imágenes por segundo. Si no: los originales."},
        {"Camera shake", "Telecamera che trema", "Kamerawackeln", "Caméra qui tremble", "Temblor de la cámara"},
        {"The picture trembles at explosions and meteors, and when the earth quakes. Off: it always stays still.",
            "L'immagine trema con esplosioni e meteore, e quando la terra si scuote. Spento: resta sempre ferma.",
            "Das Bild wackelt bei Explosionen und Meteoren und wenn die Erde bebt. Aus: Es bleibt immer ruhig.",
            "L'image tremble aux explosions, aux météores et quand la terre tremble. Sinon : elle reste toujours immobile.",
            "La imagen tiembla con las explosiones y los meteoros, y cuando tiembla la tierra. Si no: se queda siempre quieta."},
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
        {"Latarnie i pochodnie", "Lámpások és fáklyák", "Фонари и факелы", "Lucerny a pochodně", "Lampiões e tochas"},
        {"Jak mocno świecą lampy, latarnie, pochodnie i oświetlone okna: w lewo słabiej, aż zgasną; całkiem w prawo jak zwykle.",
            "Milyen erősen világítanak a lámpák, a fáklyák és a kivilágított ablakok: balra gyengébben, míg ki nem alszanak; a jobb szélen a megszokott módon.",
            "Насколько ярко светят фонари, лампы, факелы и окна: влево слабее, пока не погаснут; до упора вправо как обычно.",
            "Jak silně svítí lampy, lucerny, pochodně a rozsvícená okna: doleva slaběji, až zhasnou; úplně vpravo jako obvykle.",
            "Quanto iluminam os lampiões, as lanternas, as tochas e as janelas acesas: menos para a esquerda, até se apagarem; totalmente à direita, como de costume."},
        {"Światło bohatera", "A hős fénye", "Свет героя", "Světlo hrdiny", "Luz do herói"},
        {"Nocą i pod ziemią bohaterowi towarzyszy łagodne światło. Wyłączone: tylko księżyc, lampy i ogniska.",
            "Éjjel és a föld alatt lágy fény kíséri a hőst. Kikapcsolva: csak a hold, a lámpák és a tüzek.",
            "Ночью и под землёй героя сопровождает мягкий свет. Выключено: только луна, лампы и костры.",
            "V noci a pod zemí hrdinu provází jemné světlo. Vypnuto: jen měsíc, lampy a ohně.",
            "À noite e debaixo da terra, uma luz suave acompanha o herói. Desligada: só a lua, as lâmpadas e as fogueiras."},
        {"Postacie", "Szereplők", "Персонажи", "Postavy", "Personagens"},
        {"Jak mocno światło rzeźbi bohaterów, ludzi i potwory: metal lśni, tkanina nie, ramiona i płaszcze rzucają cień na ciało. Całkiem w lewo: jak dawniej.",
            "Mennyire formálja a fény a hősöket, az embereket és a szörnyeket: a fém csillog, a szövet nem, a karok és a köpenyek árnyékot vetnek a testre. Teljesen balra: mint korábban.",
            "Насколько свет лепит героев, людей и чудовищ: металл блестит, ткань нет, от рук и плащей на теле тень. Влево до упора: как раньше.",
            "Jak moc světlo modeluje hrdiny, lidi a nestvůry: kov se leskne, látka ne, paže a pláště vrhají stín na tělo. Úplně vlevo: jako dřív.",
            "O quanto a luz modela heróis, pessoas e monstros: o metal brilha, o tecido não, braços e capas fazem sombra no corpo. Totalmente à esquerda: como antes."},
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
        {"Wiatr, spadające liście, dymiące kominy, ślady na śniegu i piasku, kurz, motyle, burze i żadnych dwóch takich samych bestii.",
            "Szél, hulló levelek, füstölő kémények, lábnyomok a hóban és a homokban, por, lepkék, zivatarok, és nincs két egyforma fenevad.",
            "Ветер, падающие листья, дымящие трубы, следы на снегу и песке, пыль, бабочки, грозы, и нет двух одинаковых зверей.",
            "Vítr, padající listí, kouřící komíny, stopy ve sněhu i v písku, prach, motýli, bouřky a žádné dvě stejné bestie.",
            "Vento, folhas que caem, chaminés fumegantes, pegadas na neve e na areia, poeira, borboletas, tempestades, e não há duas feras iguais."},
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
        {"Maksimum", "Maximális", "Максимум", "Maximum", "Máximo"},
        {"Świat jest rysowany większy niż ekran, a potem zmniejszany: najdelikatniejsze krawędzie i szczegóły. Dla mocnych kart graficznych; gdy to za dużo, samo się cofa.",
            "A világ a képernyőnél nagyobbra rajzolódik, majd visszakicsinyítjük: a legfinomabb élek és részletek. Erős videokártyákhoz; ha túl sok, magától visszavált.",
            "Мир рисуется крупнее экрана, а затем уменьшается: самые тонкие края и детали. Для мощных видеокарт; если это слишком много, всё вернётся само.",
            "Svět se kreslí větší než obrazovka a pak se zmenší: nejjemnější okraje a detaily. Pro silné grafické karty; když je to moc, samo se to vrátí.",
            "O mundo é desenhado maior que a tela e depois reduzido: as bordas e os detalhes mais finos. Para placas de vídeo fortes; se for demais, volta atrás sozinho."},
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
        {"Plecak, karta bohatera, sztuki walki, księga, kupiec i skrzynia narysowane na nowo, z większą liczbą informacji; albo te z gry. Shift nad przedmiotem: jego dawny opis.",
            "A hátizsák, a hős lapja, a harci fortélyok, a könyv, a kereskedő és a láda újrarajzolva, több olvasnivalóval; vagy a játékéi. Shift egy tárgy fölött: a régi leírása.",
            "Рюкзак, лист героя, боевые искусства, книга, торговец и сундук, нарисованные заново и с большим числом сведений; или те, что в игре. Shift над предметом: его прежнее описание.",
            "Batoh, list hrdiny, bojová umění, kniha, obchodník a truhla nakreslené znovu, s více údaji; nebo ty ze hry. Shift nad předmětem: jeho původní popis.",
            "Mochila, ficha do herói, artes, livro, mercador e baú redesenhados, com mais para ler; ou os do jogo. Shift sobre um objeto: a ficha de sempre."},
        {"Nowe", "Újak", "Новые", "Nová", "Novas"},
        {"Nowe, dawne opisy", "Újak, régi leírással", "Новые, прежние описания", "Nová, původní popisy", "Novas, fichas de sempre"},
        {"Jak zawsze", "Mint mindig", "Как всегда", "Jako vždy", "Como sempre"},
        {"Mapy", "Térképek", "Карты", "Mapy", "Mapas"},
        {"Mapa świata (M) i ta nad grą (Tab), narysowane ręcznie tuszem i akwarelą; albo te z gry, jak zawsze.",
            "A világtérkép (M) és a játék fölötti térkép (Tab) kézzel, tussal és akvarellel rajzolva; vagy a játékéi, ahogy mindig voltak.",
            "Карта мира (M) и карта поверх игры (Tab), нарисованные от руки тушью и акварелью; или те, что в игре, как всегда.",
            "Mapa světa (M) a mapa přes hru (Tab), nakreslené ručně tuší a akvarelem; nebo ty ze hry, jako vždy.",
            "O mapa do mundo (M) e o que aparece sobre o jogo (Tab), desenhados à mão com tinta e aquarela; ou os do jogo, como sempre foram."},
        {"Ręcznie", "Kézzel", "От руки", "Ručně", "À mão"},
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
        {"Drżenie kamery", "Kamerarázkódás", "Тряска камеры", "Otřesy kamery", "Tremor da câmera"},
        {"Obraz drży przy wybuchach i meteorach oraz gdy trzęsie się ziemia. Wyłączone: zawsze stoi nieruchomo.",
            "A kép megremeg robbanáskor, meteoroknál, és amikor reng a föld. Kikapcsolva: mindig mozdulatlan.",
            "Картинка дрожит от взрывов и метеоров и когда трясётся земля. Выключено: она всегда неподвижна.",
            "Obraz se třese při výbuších a meteorech a když se chvěje země. Vypnuto: zůstává vždy v klidu.",
            "A imagem treme com explosões e meteoros, e quando a terra treme. Desligado: fica sempre parada."},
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
        "街灯とたいまつ",
        "街灯、ランタン、たいまつ、明かりのともる窓の強さです。左ほど弱くなり、左端では消えます。右端がいつもの明るさです。",
        "主人公の光",
        "夜や地下で主人公のまわりを照らす、やわらかな光です。オフにすると、月とランプと火の明かりだけになります。",
        "キャラクター", "光が英雄、人々、怪物の体をどれだけ立体的に見せるか。金属は輝き、布は輝かず、腕やマントの影が体に落ちます。左端で以前のままです。",
        "雪",
        "ときどき：およそ四晩に一度、冒険の始まりの地でも降ります。砂漠、ジャングル、火山、屋内では降りません。",
        "ゲームのまま",
        "ときどき",
        "いつも",
        "生きた世界",
        "風、舞い落ちる葉、煙突の煙、雪や砂の足跡、土ぼこり、蝶、雷雨。まったく同じ姿の獣は二頭といません。",
        "にぎやかな町",
        "町や村に人が増えます。市場、井戸、ベンチ、家路につく人々。眺めるだけで、話しかけたり戦ったりはできません。",
        "「新しい光」がオンのときだけです。",
        "シャープネス",
        "世界がどれだけくっきり見えるか：左へ行くほど柔らかく、右へ行くほど鮮明になります。",
        "アンチエイリアス",
        "人物や物の輪郭のギザギザをなくします。",
        "最高",
        "世界を画面より大きく描いてから縮小し、輪郭と細部を最も美しく見せます。高性能なグラフィックカード向けで、重すぎるときは自動で元に戻ります。",
        "フィルター",
        "プレイ中はCtrl+F10で次に切り替わります。",
        "オフ",
        "UIサイズ",
        "プレイ中のバー、持ち物、ウィンドウの大きさです。小さいほど世界が広く見えます。",
        "大",
        "中",
        "小",
        "ウィンドウ",
        "バックパック、主人公の情報、戦闘技、本、商人、宝箱を描き直し、読める情報を増やしました。オリジナルを選ぶと、ゲーム本来の画面になります。品物の上でShiftを押すと、元の説明が出ます。",
        "新しいもの",
        "新しいもの、元の説明",
        "オリジナル",
        "地図",
        "世界地図（M）とゲームに重なる地図（Tab）を、インクと水彩で手描きした姿にします。オリジナルを選ぶと、ゲーム本来の地図になります。",
        "手描き",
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
        "カメラの揺れ",
        "爆発や隕石、地震のときに画面が揺れます。オフにすると、まったく揺れません。",
        "次にゲームを起動したときから有効になります。",
        "拾うときに主人公がかがみます。",
        "制作：",
    };
    int g_language = 0;     // Language::ofOurs
    constexpr int kJapanese = 10;
    const char* text(Text t) { return g_language < 5 ? kTexts[t][g_language] : g_language < kJapanese ? kTextsMore[t][g_language - 5] : kTextsJapanese[t]; }

#include "ui/options_keys.inc"
    const char* text(KeyText t) { return kKeyTexts[t][std::clamp(g_language, 0, 10)]; }

#include "ui/options_sound.inc"
    const char* text(SoundText t) { return kSoundTexts[t][std::clamp(g_language, 0, 10)]; }

#include "ui/options_news.inc"
    const char* text(NewsText t) { return kNewsTexts[t][std::clamp(g_language, 0, 10)]; }

    std::string utf8(const std::wstring& w)
    {
        std::string s(static_cast<size_t>(std::max(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
        return s;
    }

    // ---- The remaster's settings ----

    // What is new in Sacra Ancaria, each with a switch of its own on a page of its own, where the player chooses (GameFiles::adds). In Sacra Ancaria itself the page only says
    // what there is, and in Vanilla there is none.
    struct Novelty
    {
        NewsText name, tip;
        const wchar_t *section, *key;
        int& setting;
        bool on() const { return GameFiles::adds(setting); }
    };
    const Novelty kWorldly[] = {{Raids, RaidsTip, L"Render", L"Invasions", Config::render.invasions}, {Guards, GuardsTip, L"Render", L"Guards", Config::render.guards},
        {Lairs, LairsTip, L"Render", L"Returns", Config::render.returns}, {Pit, PitTip, L"Render", L"Arena", Config::render.arena},
        {Trader, TraderTip, L"Render", L"Caravan", Config::render.caravan}, {Chests, ChestsTip, L"Render", L"Treasures", Config::render.treasures},
        {Lost, LostTip, L"Render", L"Doors", Config::render.doors}, {Catch, CatchTip, L"Render", L"Fishing", Config::render.fishing},
        {Songs, SongsTip, L"Render", L"Songs", Config::render.songs}};
    const Novelty kHeroic[] = {{Maker, MakerTip, L"UI", L"HeroesPage", Config::ui.heroesPage}, {ArtsRow, ArtsTip, L"Game", L"Arts", Config::game.arts},
        {Fair, FairTip, L"Game", L"Balance", Config::game.balance},
        {Quick, QuickTip, L"Input", L"Ready", Config::input.ready},
        {BeastBook, BeastBookTip, L"UI", L"Bestiary", Config::ui.bestiary}, {QuestList, QuestListTip, L"UI", L"Quests", Config::ui.quests},
        {RoundMap, RoundMapTip, L"UI", L"SmallMap", Config::ui.smallMap}, {OwnLook, OwnLookTip, L"UI", L"Arrange", Config::ui.arrange},
        {Mounts, MountsTip, L"Render", L"Steeds", Config::render.steeds}, {Common, CommonTip, L"Game", L"SharedChest", Config::game.chest}};
    constexpr size_t kWorldlyOnes = std::size(kWorldly), kNovelties = kWorldlyOnes + std::size(kHeroic);
    const Novelty& novelty(size_t i) { return i < kWorldlyOnes ? kWorldly[i] : kHeroic[i - kWorldlyOnes]; }

    struct Ours
    {
        bool light = false, hero = false, living = false, echo = false;
        int crowd = 0;          // 1: there, 2: and they say something
        int space = 0;          // Config::sound
        int night = 0, lamps = 0, figures = 0, snow = 0, sharpness = 0, edges = 0, size = 0;
        Filter::Kind look = Filter::None;
        size_t monitor = 0;     // in g_monitors
        WindowMode::Kind mode = WindowMode::Kind::Borderless;
        int width = 0, height = 0;      // 0: automatic
        int frames = 0;         // in g_frames
        bool sync = false, films = false, maps = false, shake = false, hard = false;
        int windows = 0;        // 0: the game's, 1: ours, 2: ours with the game's cards for things
        int autoSave = 0;       // minutes
        Keys::Map keys = Keys::same();
        int walk = 0;           // KeyPlay
        std::array<bool, kNovelties> news{};
        bool operator==(const Ours&) const = default;
    };
    Ours g_ours, g_before;
    std::vector<std::pair<std::wstring, std::string>> g_monitors;      // what the setting says, what the page says
    std::vector<Monitor::Info> g_plugged;
    std::vector<SIZE> g_sizes;          // of the picture, for that monitor and mode; the first is automatic (0 x 0)
    std::vector<int> g_frames;
    int g_spaceNext = -1;               // [Sound] Space from the next start on, if that was changed
    bool g_films = false;               // whether there are any
    bool g_windows = false;             // the same for the windows' pictures (ui/panels)
    constexpr float kSizes[] = {1.0f, 0.8f, 0.62f};

    float fullSize(int width, int height) { return std::min(width / 1024.0f, height / 768.0f); }
    float fullSize() { return fullSize(Resolution::width(), Resolution::height()); }
    // [UI] Scale for one of the sizes; none is smaller than the game's own drawings.
    float scaleOf(int size) { return size ? std::max(std::round(fullSize() * kSizes[size] * 100.0f) / 100.0f, 1.0f) : fullSize(); }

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
        {L"Dust", Config::render.dust}, {L"Wildlife", Config::render.wildlife}, {L"Leaves", Config::render.leaves}, {L"Sunbeams", Config::render.sunbeams}, {L"Brush", Config::render.brush}, {L"Storms", Config::render.storms},
        {L"Eyes", Config::render.eyes}, {L"Variety", Config::render.variety}, {L"Idlers", Config::render.idlers}};

    void readOurs()
    {
        Ours o;
        o.light = WorldLight::ready() ? WorldLight::on() : Config::render.luce;
        o.snow = std::clamp(Config::render.snow, 0, 2);
        o.living = std::ranges::any_of(kLiving, [](const Alive& l) { return l.on; });
        o.crowd = Crowd::on() ? 1 + (Voices::wanted() ? 1 : 0) : 0;
        o.echo = Config::sound.echo;
        o.space = g_spaceNext >= 0 ? g_spaceNext : Config::sound.space;
        o.autoSave = AutoSave::minutes();
        o.keys = Keys::now();
        o.walk = Config::input.walk;
        for (size_t i = 0; i < kNovelties; ++i)
        {
            o.news[i] = novelty(i).on();
        }
        o.sharpness = Config::render.sharpness;
        o.night = Config::render.night;
        o.lamps = Config::render.lamps;
        o.hero = Config::render.heroLight;
        o.figures = Config::render.figureLight;
        o.edges = Config::render.smaa >= 3 && Config::render.worldScale > 1.0f ? 4 : std::clamp(Config::render.smaa, 0, 3);     // 4: and a larger world
        o.look = Filter::chosen();
        const float now = Config::ui.scale > 0.0f ? Config::ui.scale : fullSize();
        for (int i = 1; i < static_cast<int>(std::size(kSizes)); ++i)
        {
            o.size = std::fabs(now - scaleOf(i)) < std::fabs(now - scaleOf(o.size)) ? i : o.size;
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
        o.shake = Config::camera.shake;
        o.hard = Config::game.hard;
        static const bool s_windows = GetFileAttributesW(DDrawRhi::Anc::path(L"finestre.anc", L"ANCARIA_FINESTRE").c_str()) != INVALID_FILE_ATTRIBUTES;
        g_windows = s_windows;
        o.windows = Config::ui.panels ? Config::ui.oldCards ? 2 : 1 : 0;
        o.maps = Config::ui.worldMap && Config::ui.mapInk;
        g_ours = g_before = o;
    }

    // ---- The page ----

    constexpr float kField = 238.0f;

    std::string g_tip;
    float g_tipShown = 0.0f;
    std::string g_tipNow, g_noteNow, g_note;

    // A row's name on the left; says whether the mouse is on it, and shows `tip` while it is.
    bool row(int id, float x, float y, const std::string& name, float room, const char* tip = nullptr, const char* note = nullptr)
    {
        const bool hot = kit.drag < 0 ? over(x + 14, y, kBox - 28, kRow) : kit.drag == id;
        const float warm = warmth(id, hot);
        if (warm > 0.01f)
        {
            const ImU32 full = color(0.80f, 0.62f, 0.30f, 0.115f * warm), none = color(0.80f, 0.62f, 0.30f, 0.0f);
            const float middle = x + kBox * 0.42f;
            kit.list->AddRectFilledMultiColor(at(x + 14, y + 1), at(middle, y + kRow - 1), none, full, full, none);
            kit.list->AddRectFilledMultiColor(at(middle, y + 1), at(x + kBox - 14, y + kRow - 1), full, none, none, full);
        }
        write(name, x + kIn, y + kRow * 0.5f, kLabel, warm, 0.0f, room);
        kit.hits += hot && kit.click;
        if (hot && tip)
        {
            g_tip = tip;
            g_note = note ? note : "";
        }
        return hot;
    }

    // Where the round buttons of all rows end.
    float rightEnd(float x) { return x + kBox - kIn - kOrbRim; }

    bool g_fixed = false;           // the rows only say how it is: no click changes them

    void check(int id, float x, float y, const std::string& name, bool& value, const char* tip = nullptr, const char* note = nullptr)
    {
        const bool hot = row(id, x, y, name, kBox - 2 * kIn - 40, tip, note);
        if (hot && kit.click)
        {
            value = !value;
        }
        orb(value ? Piece::Check : Piece::Empty, rightEnd(x), y + kRow * 0.5f, g_fixed ? 0.0f : kit.warm[static_cast<size_t>(id)], g_fixed ? 0.5f : 1.0f);
    }

    // Two arrows with the value between them; -1, 0 or 1: the step asked for.
    int choose(int id, float x, float y, const std::string& name, const std::string& value, const char* tip = nullptr, const char* note = nullptr)
    {
        const float r = rightEnd(x), l = r - kField + 2 * kOrbRim, cy = y + kRow * 0.5f;
        const bool hot = row(id, x, y, name, l - kOrbRim - x - kIn - 8, tip, note);
        const bool left = hot && std::hypot(kit.mouse.x - l, kit.mouse.y - cy) < kOrbRim + 3, right = hot && std::hypot(kit.mouse.x - r, kit.mouse.y - cy) < kOrbRim + 3;
        const float warm = kit.warm[static_cast<size_t>(id)];
        // A dark field between the two.
        const ImU32 deep = color(0, 0, 0, 0.42f), none = color(0, 0, 0, 0.0f);
        const float m = (l + r) * 0.5f;
        kit.list->AddRectFilledMultiColor(at(l, cy - 11), at(m, cy + 11), none, deep, deep, none);
        kit.list->AddRectFilledMultiColor(at(m, cy - 11), at(r, cy + 11), deep, none, none, deep);
        orb(Piece::Left, l, cy, left ? warm : 0.0f);
        orb(Piece::Right, r, cy, right ? warm : 0.0f);
        write(value, m, cy, kValue, warm, 0.5f, r - l - 2 * kOrbRim - 8);
        if (!hot)
        {
            return 0;
        }
        return kit.click ? left ? -1 : right || kit.mouse.x > l ? 1 : 0 : kit.wheel > 0 ? -1 : kit.wheel < 0 ? 1 : 0;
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
        const float warm = kit.warm[static_cast<size_t>(id)];
        const bool minus = hot && kit.drag < 0 && std::hypot(kit.mouse.x - l, kit.mouse.y - cy) < kOrbRim + 2, plus = hot && kit.drag < 0 && std::hypot(kit.mouse.x - r, kit.mouse.y - cy) < kOrbRim + 2;
        const float from = l + kOrbRim + 9, to = r - kOrbRim - 9;
        const int step = std::max((s.max + 10) / 20, 1);
        if (kit.click && hot)
        {
            if (minus || plus)
            {
                s.value += plus ? step : -step;
            }
            else if (kit.mouse.x > l)
            {
                kit.drag = id;
            }
        }
        if (hot && kit.wheel)
        {
            s.value += kit.wheel > 0 ? step : -step;
        }
        if (kit.drag == id)
        {
            s.value = static_cast<int>(std::lround(std::clamp((kit.mouse.x - from) / (to - from), 0.0f, 1.0f) * static_cast<float>(s.max)));
        }
        s.value = std::clamp(s.value, 0, s.max);
        along(Piece::Bar, l + 8, r - 8, cy - kOrb * 0.5f);
        const float k = from + (to - from) * static_cast<float>(s.value) / static_cast<float>(s.max);
        // What is chosen shines faintly along the groove.
        kit.list->AddRectFilledMultiColor(at(from - 7, cy - 1.6f), at(k, cy + 1.1f), color(0.55f, 0.75f, 0.95f, 0.05f), color(0.55f, 0.75f, 0.95f, 0.36f + 0.2f * warm),
            color(0.55f, 0.75f, 0.95f, 0.36f + 0.2f * warm), color(0.55f, 0.75f, 0.95f, 0.05f));
        orb(Piece::Minus, l, cy, minus ? warm : 0.0f);
        orb(Piece::Plus, r, cy, plus ? warm : 0.0f);
        const float knob = wide(Piece::Knob);
        piece(Piece::Knob, k - knob * 0.5f + 0.4f, cy - knob * 0.5f + 0.6f, 0.92f + 0.08f * warm);
        glow(k, cy, 12.0f, 0.62f, 0.80f, 1.0f, 0.30f * warm);
    }

    // ---- The second page: which key does what, and how often the game saves by itself ----

    bool g_keyPage = false;
    int g_asks = -1;            // the row that waits for a key
    bool g_refused = false;     // the last key was one that stays as it is
    Keys::Map g_keysBefore;
    int g_savesBefore = 0, g_walkBefore = 0;

    bool walksOn(uint8_t key)
    {
        const auto walks = KeyPlay::keys(g_ours.walk);
        return key && std::find(walks.begin(), walks.end(), key) != walks.end();
    }

    void keyRows(int side, float x, float y)
    {
        for (int i = 0; i < 15; ++i, y += kRow)
        {
            const Does& d = kDoes[side][i];
            const int id = 40 + side * 15 + i;
            const float r = x + kBox - kIn, l = r - 168.0f, m = (l + r) * 0.5f, cy = y + kRow * 0.5f;
            std::string name = d.name[std::clamp(g_language, 0, 10)];
            if (const size_t at = name.find("{}"); at != std::string::npos)
            {
                name.replace(at, 2, std::to_string(d.number));
            }
            const bool hot = row(id, x, y, name, l - x - kIn - 8);
            const uint8_t key = Keys::keyFor(g_ours.keys, d.key);
            const ImU32 deep = color(0, 0, 0, 0.42f), none = color(0, 0, 0, 0.0f);
            kit.list->AddRectFilledMultiColor(at(l, cy - 11), at(m, cy + 11), none, deep, deep, none);
            kit.list->AddRectFilledMultiColor(at(m, cy - 11), at(r, cy + 11), deep, none, none, deep);
            const bool asks = g_asks == id;
            const float beat = asks ? 0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f) : 1.0f;
            write(asks ? text(KeysPress) : Keys::label(key), m, cy, kValue, asks || key != d.key ? 1.0f : kit.warm[static_cast<size_t>(id)], 0.5f, r - l - 12, beat);
            if (hot && kit.click)
            {
                g_asks = id;
                g_refused = false;
                Keys::listen(true);
            }
            else if (hot && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            {
                g_refused = walksOn(d.key);
                if (!g_refused)
                {
                    Keys::assign(g_ours.keys, d.key, d.key);
                }
                g_asks = -1;
                Keys::listen(false);
            }
        }
    }

    void drawKeys(const OptionsPage::Labels& l)
    {
        const bool asked = g_asks >= 0;
        if (const int key = asked ? Keys::caught() : 0)
        {
            const int row = g_asks - 40;
            g_refused = key != VK_ESCAPE && (!Keys::allowed(static_cast<uint8_t>(key)) || walksOn(static_cast<uint8_t>(key)));
            if (key != VK_ESCAPE && !g_refused)
            {
                Keys::assign(g_ours.keys, kDoes[row / 15][row % 15].key, static_cast<uint8_t>(key));
            }
            if (g_refused)
            {
                Keys::listen(true);     // another one
            }
            else
            {
                g_asks = -1;
            }
        }
        keyRows(0, kLeft, box(kLeft, kTop, 15, text(KeysFight)));
        keyRows(1, kRight, box(kRight, kTop, 15, text(KeysGame)));
        const float under = kTop + kHead + kRow * 15 + kFoot + kGap;
        static constexpr int kMinutes[] = {0, 5, 10, 15, 20, 30, 60};
        int step = 0;
        while (step + 1 < static_cast<int>(std::size(kMinutes)) && kMinutes[step] < g_ours.autoSave)
        {
            ++step;
        }
        std::string every = text(g_ours.autoSave ? SavesEvery : SavesNever);
        if (const size_t at = every.find("{}"); at != std::string::npos)
        {
            every.replace(at, 2, std::to_string(g_ours.autoSave));
        }
        if (const int turned = choose(70, kRight, box(kRight, under, 1, text(Saves)), text(SavesRow), every, text(SavesTip)))
        {
            g_ours.autoSave = kMinutes[(step + turned + std::size(kMinutes)) % std::size(kMinutes)];
        }
        float below = under + 8.0f;
        if (KeyPlay::possible())
        {
            std::string how = text(g_ours.walk == KeyPlay::Arrows ? MovesArrows : MovesMouse);
            if (g_ours.walk == KeyPlay::Letters)
            {
                how.clear();
                for (uint8_t key : KeyPlay::keys(KeyPlay::Letters))
                {
                    how += (how.empty() ? "" : " ") + Keys::label(key);
                }
            }
            if (const int turned = choose(72, kLeft, box(kLeft, under, 1, text(Moves)), text(MovesRow), how, text(MovesTip)))
            {
                const int was = g_ours.walk;
                turn(g_ours.walk, turned, 3);
                KeyPlay::rearrange(g_ours.keys, was, g_ours.walk);
                g_refused = false;
            }
            below += kHead + kRow + kFoot;
        }
        paragraph(g_refused ? text(KeysNot) : g_tip.empty() ? text(KeysTip) : g_tip, kLeft + kIn, below, kBox - 2 * kIn + 10, g_refused ? 0.9f : 0.12f, 0.95f);
        if (button(71, kLeft + kBox * 0.5f, kButtons, 270.0f, text(KeysBack)))
        {
            g_ours.keys = Keys::same();
            g_ours.walk = KeyPlay::Mouse;
        }
        const bool cancel = button(20, kRight + kThird * 1.5f, kButtons, kThird - 4.0f, l.cancel) || (!asked && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
        const bool ok = button(21, kRight + kThird * 2.5f, kButtons, kThird - 4.0f, l.ok) || (!asked && ImGui::IsKeyPressed(ImGuiKey_Enter, false));
        if (cancel)
        {
            g_ours.keys = g_keysBefore;
            g_ours.walk = g_walkBefore;
            g_ours.autoSave = g_savesBefore;
        }
        if (cancel || ok)
        {
            Keys::listen(false);
            g_asks = -1;
            g_keyPage = g_refused = false;
        }
    }

    // ---- The third page: what is new, and whether one wants it ----

    bool g_newsPage = false;
    std::array<bool, kNovelties> g_newsBefore{};

    int g_crowdBefore = 0;
    bool g_hardBefore = false;

    void drawNews(const OptionsPage::Labels& l)
    {
        constexpr int kFirst = 73, kBack = kFirst + static_cast<int>(kNovelties), kPeople = kBack + 1, kTrial = kPeople + 1;
        constexpr int kRows = static_cast<int>(kWorldlyOnes), kOthers = static_cast<int>(kNovelties - kWorldlyOnes);      // and the people of the towns below the first
        const bool chooses = GameFiles::chooses(), click = std::exchange(kit.click, kit.click && chooses);
        g_fixed = !chooses;
        const float left = box(kLeft, kTop, kRows + 1, text(NewsWorld)), right = box(kRight, kTop, kOthers, text(NewsHero));
        for (int i = 0; i < static_cast<int>(kNovelties); ++i)
        {
            const bool worldly = i < kRows;
            const Novelty& n = novelty(static_cast<size_t>(i));
            bool is = g_ours.news[static_cast<size_t>(i)];
            check(kFirst + i, worldly ? kLeft : kRight, worldly ? left + kRow * static_cast<float>(i) : right + kRow * static_cast<float>(i - kRows), text(n.name), is, text(n.tip));
            g_ours.news[static_cast<size_t>(i)] = chooses ? is : n.on();
        }
        const float people = left + kRow * static_cast<float>(kRows);
        if (const char* const dark = g_ours.light ? nullptr : text(WithLight); chooses)
        {
            const char* const crowds[] = {text(Off), text(CrowdSilent), text(CrowdTalks)};
            turn(g_ours.crowd, choose(kPeople, kLeft, people, text(Crowds), crowds[g_ours.crowd], g_ours.crowd == 2 ? text(CrowdTalksTip) : text(CrowdsTip), dark), 3);
        }
        else
        {
            bool there = g_ours.crowd > 0;
            check(kPeople, kLeft, people, text(Crowds), there, text(CrowdTalksTip), dark);
        }
        kit.click = click;
        g_fixed = false;
        // Nothing new, but harder: whoever wants it chooses it in Sacra Ancaria, too.
        check(kTrial, kRight, box(kRight, kTop + kHead + kRow * static_cast<float>(kOthers) + kFoot + kGap, 1, text(Trial)), text(Hard), g_ours.hard, text(HardTip));
        const float room = kBox - 2 * kIn + 10;        // no wider than the first box: right of it the gate's light is too bright to read on
        float under = kTop + kHead + kRow * static_cast<float>(kRows + 1) + kFoot + kGap + 8.0f;
        if (!chooses)
        {
            under = paragraph(text(NewsFixed), kLeft + kIn, under, room, 1.0f, 1.0f) + kTip * 1.5f;         // whatever row the mouse is on: who clicks one wants to know why
        }
        const float below = paragraph(g_tip.empty() && chooses ? text(NewsTip) : g_tip, kLeft + kIn, under, room, 0.12f, 0.95f) + kTip * 1.12f;
        write(g_note, kLeft + kIn, below, kTip, 1.0f, 0.0f, room, 0.95f);
        if (!chooses)
        {
            g_newsPage = !button(21, kRight + kThird * 2.5f, kButtons, kThird - 4.0f, l.ok) && !ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsKeyPressed(ImGuiKey_Enter, false);
            return;
        }
        if (button(kBack, kLeft + kBox * 0.5f, kButtons, 270.0f, text(NewsBack)))
        {
            g_ours.news.fill(GameFiles::adds(-1));
            g_ours.crowd = GameFiles::adds(-1) ? 2 : 0;
            g_ours.hard = false;
        }
        const bool cancel = button(20, kRight + kThird * 1.5f, kButtons, kThird - 4.0f, l.cancel) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        const bool ok = button(21, kRight + kThird * 2.5f, kButtons, kThird - 4.0f, l.ok) || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        if (cancel)
        {
            g_ours.news = g_newsBefore;
            g_ours.crowd = g_crowdBefore;
            g_ours.hard = g_hardBefore;
        }
        g_newsPage = !cancel && !ok;
    }

}

bool OptionsPage::available()
{
    return Config::ui.optionsPage && Config::ddraw.nvrhi && !Config::ddraw.vulkan && Config::ui.menuPages && PageKit::available();
}

void OptionsPage::open(const std::string& language)
{
    g_language = Language::ofOurs(language);
    readOurs();
    PageKit::open(g_language == kJapanese);
    g_keyPage = g_refused = g_newsPage = false;
    g_asks = -1;
    g_tipShown = 0.0f;
    g_tipNow.clear();
    g_noteNow.clear();
}

OptionsPage::Answer OptionsPage::draw(Game& game, const Labels& l)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (const int there = PageKit::begin(); there <= 0)
    {
        return there < 0 || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? Answer::Cancel : Answer::None;
    }
    g_tip.clear();
    g_note.clear();
    if (g_keyPage)
    {
        drawKeys(l);
        return Answer::None;
    }
    if (g_newsPage)
    {
        drawNews(l);
        return Answer::None;
    }
    const auto after = [](float y, int rows) { return y + kHead + kRow * static_cast<float>(rows) + kFoot + kGap; };
    const char* later = text(NextStart);
    const char* dark = g_ours.light ? nullptr : text(WithLight);

    // On the left what the world looks like, on which screen, and how things are picked up.
    float top = kTop, y = box(kLeft, top, 10, l.graphics);
    check(0, kLeft, y, text(Light), g_ours.light, text(LightTip), WorldLight::ready() ? nullptr : later);
    y += kRow;
    Slider night = {g_ours.night, 100};
    slide(30, kLeft, y, text(Night), night, text(NightTip), dark);
    g_ours.night = night.value;
    y += kRow;
    Slider lamps = {g_ours.lamps, 100};
    slide(27, kLeft, y, text(Lamps), lamps, text(LampsTip), dark);
    g_ours.lamps = lamps.value;
    check(31, kLeft, y + kRow, text(Hero), g_ours.hero, text(HeroTip), dark);
    y += 2 * kRow;
    Slider figures = {g_ours.figures, 100};
    slide(37, kLeft, y, text(Figures), figures, text(FiguresTip), dark);
    g_ours.figures = figures.value;
    const char* snow[] = {text(SnowGame), text(SnowSometimes), text(SnowAlways)};
    turn(g_ours.snow, choose(1, kLeft, y + kRow, text(Snow), snow[g_ours.snow], text(SnowTip), dark), 3);
    check(26, kLeft, y + 2 * kRow, text(Living), g_ours.living, text(LivingTip), dark);
    Slider sharp = {g_ours.sharpness, 100};
    slide(23, kLeft, y + 3 * kRow, text(Sharp), sharp, text(SharpTip));
    g_ours.sharpness = sharp.value;
    const std::string edges[] = {text(Off), l.low, l.medium, l.high, text(EdgesMost)};
    turn(g_ours.edges, choose(2, kLeft, y + 4 * kRow, text(Edges), edges[g_ours.edges], text(g_ours.edges == 4 ? EdgesMostTip : EdgesTip)),
        g_ours.edges == 4 || (Config::ddraw.nvrhi && WorldLight::larger(2.0f) > 1.0f) ? 5 : 4);
    const std::string look = std::string(Filter::says(g_ours.look, g_language)) + (g_language == kJapanese ? "" : " ") + text(LookKey);
    turn(g_ours.look, choose(29, kLeft, y + 5 * kRow, text(Look), Filter::name(g_ours.look, g_language), look.c_str()), Filter::kinds);
    top = after(top, 10);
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
    const std::string* collect[] = {&l.everything, &l.uniques, &l.gold};     // in the order of the setting's values (the filter at ENG 004EC330)
    turn(game.pickupAuto, choose(8, kLeft, y + kRow, l.collect, *collect[std::clamp(game.pickupAuto, 0, 2)]), 3);
    const float leftEnd = after(top, 2) - kGap;

    // On the right the sounds, the interface, the map and the help in the fight, the net.
    top = kTop;
    const bool placed = Space::there();
    y = box(kRight, top, 6 + (placed ? 1 : 0), l.soundOptions);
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
    check(34, kRight, y + 5 * kRow, text(EchoRow), g_ours.echo, text(EchoTip));
    if (placed)
    {
        const char* spaces[] = {text(Off), text(SpaceSpeakers), text(SpaceHeadphones)};
        turn(g_ours.space, choose(35, kRight, y + 6 * kRow, text(SpaceRow), spaces[g_ours.space], text(SpaceTip), later), 3);
    }
    top = after(top, 6 + (placed ? 1 : 0));
    const bool maps = Config::ddraw.nvrhi;      // drawn by Direct3D 12 alone
    const int others = 7 + (g_windows ? 1 : 0) + (maps ? 1 : 0) + (g_films ? 1 : 0) + (game.violenceShown ? 1 : 0);
    y = box(kRight, top, others, l.other);
    const char* sizes[] = {text(Large), text(Middle), text(Small)};
    turn(g_ours.size, choose(3, kRight, y, text(Size), sizes[g_ours.size], text(SizeTip)), 3);
    if (g_windows)
    {
        y += kRow;
        const char* windows[] = {text(WindowsOld), text(WindowsNew), text(WindowsCards)};
        turn(g_ours.windows, choose(28, kRight, y, text(Windows), windows[g_ours.windows], text(WindowsTip)), 3);
    }
    if (maps)
    {
        y += kRow;
        g_ours.maps ^= choose(32, kRight, y, text(Maps), text(g_ours.maps ? MapsInk : MapsOld), text(MapsTip)) != 0;
    }
    if (g_films)
    {
        y += kRow;
        check(22, kRight, y, text(Films), g_ours.films, text(FilmsTip));
    }
    y += kRow;
    check(36, kRight, y, text(Shake), g_ours.shake, text(ShakeTip));
    check(14, kRight, y + kRow, l.follow, game.autoTrack);
    check(15, kRight, y + 2 * kRow, l.autosave, game.autosave);
    check(16, kRight, y + 3 * kRow, l.explore, game.exploreMap);
    slide(17, kRight, y + 4 * kRow, l.mapAlpha, game.mapAlpha);
    if (choose(19, kRight, y + 5 * kRow, l.dataFlow, game.netSlow ? l.slow : l.fast))
    {
        game.netSlow = !game.netSlow;
    }
    if (game.violenceShown)
    {
        check(18, kRight, y + 6 * kRow, l.violence, game.violence);
    }

    // Underneath: what the row under the mouse does; without one, whose work this is.
    const bool same = g_tip == g_tipNow;
    g_tipShown += ((same ? 1.0f : 0.0f) - g_tipShown) * (1.0f - std::exp(-kit.step * (same ? 9.0f : 22.0f)));
    if (!same && g_tipShown < 0.06f)
    {
        g_tipNow = g_tip;
        g_noteNow = g_note;
    }
    const float below = leftEnd + 20.0f, room = kBox - 2 * kIn + 10;
    if (g_tipNow.empty())
    {
        write(std::string("Sacra Ancaria, ") + text(By) + (g_language == kJapanese ? "Bardur" : " Bardur"), kLeft + kIn, below, kTip, 0.55f, 0.0f, room, 0.85f * g_tipShown);
    }
    else
    {
        const float at = paragraph(g_tipNow, kLeft + kIn, below, room, 0.12f, 0.95f * g_tipShown) + kTip * 1.12f;
        write(g_noteNow, kLeft + kIn, at, kTip, 1.0f, 0.0f, room, 0.95f * g_tipShown);
    }

    const float line = kButtons;
    const bool news = GameFiles::adds(-1) || GameFiles::chooses();
    const float part = kBox / (news ? 4.0f : 3.0f), end = kRight + kBox;      // each button's, from the right: OK, Cancel, the keys, and what is new
    if (news && button(39, end - part * 3.5f, line, part - 4.0f, text(NewsButton)))
    {
        g_newsPage = true;
        g_newsBefore = g_ours.news;
        g_crowdBefore = g_ours.crowd;
        g_hardBefore = g_ours.hard;
    }
    if (button(33, end - part * 2.5f, line, part - 4.0f, text(KeysButton)))
    {
        g_keyPage = true;
        g_keysBefore = g_ours.keys;
        g_walkBefore = g_ours.walk;
        g_savesBefore = g_ours.autoSave;
    }
    const bool cancel = button(20, end - part * 1.5f, line, part - 4.0f, l.cancel) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    const bool ok = button(21, end - part * 0.5f, line, part - 4.0f, l.ok) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if (cancel || ok)
    {
        LOG("Options page: {} clicks of the mouse, {} on something; it is at {:.0f},{:.0f} of the page, {:.0f}x{:.0f} pixels", kit.clicks, kit.hits, kit.mouse.x, kit.mouse.y,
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
    if (g_ours.keys != g_before.keys)
    {
        saved &= Keys::write(g_ours.keys);
        what += what.empty() ? "keys" : ", keys";
    }
    if (g_ours.walk != g_before.walk)
    {
        put(L"Input", L"Walk", std::to_wstring(g_ours.walk));
        Config::input.walk = g_ours.walk;
    }
    for (size_t i = 0; i < kNovelties; ++i)
    {
        if (const Novelty& n = novelty(i); g_ours.news[i] != g_before.news[i])
        {
            n.setting = GameFiles::chosen(n.setting, g_ours.news[i]);
            put(n.section, n.key, std::to_wstring(n.setting));
        }
    }
    if (g_ours.autoSave != g_before.autoSave)
    {
        put(L"Game", L"AutoSave", std::to_wstring(g_ours.autoSave));
        Config::game.autoSave = g_ours.autoSave;
    }
    if (g_ours.echo != g_before.echo)
    {
        put(L"Sound", L"Echo", g_ours.echo ? L"1" : L"0");
        Config::sound.echo = g_ours.echo;
    }
    if (g_ours.space != g_before.space)
    {
        put(L"Sound", L"Space", std::to_wstring(g_ours.space));
        g_spaceNext = g_ours.space;     // the library is loaded when the game starts, or not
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
        Config::render.crowd = GameFiles::chosen(Config::render.crowd, g_ours.crowd > 0);
        put(L"Render", L"Crowd", std::to_wstring(Config::render.crowd));
        if (g_ours.crowd)
        {
            put(L"UI", L"Voices", g_ours.crowd == 2 ? L"1" : L"0");
            Config::ui.voices = g_ours.crowd == 2;
        }
    }
    if (g_ours.edges != g_before.edges)
    {
        constexpr const wchar_t* kNames[] = {L"Off", L"Low", L"Medium", L"High"};
        Config::render.smaa = std::min(g_ours.edges, 3);
        put(L"Render", L"SMAA", kNames[Config::render.smaa]);
        if (const bool most = g_ours.edges == 4; most != (Config::render.worldScale > 1.0f))
        {
            put(L"Render", L"WorldScale", most ? L"2" : L"1");
            WorldLight::enlarge(most ? 2.0f : 1.0f);
        }
    }
    if (g_ours.night != g_before.night)
    {
        put(L"Render", L"Night", std::to_wstring(g_ours.night));
        Config::render.night = g_ours.night;
    }
    if (g_ours.lamps != g_before.lamps)
    {
        put(L"Render", L"Lamps", std::to_wstring(g_ours.lamps));
        Config::render.lamps = g_ours.lamps;
    }
    if (g_ours.hero != g_before.hero)
    {
        put(L"Render", L"HeroLight", g_ours.hero ? L"1" : L"0");
        Config::render.heroLight = g_ours.hero;
    }
    if (g_ours.figures != g_before.figures)
    {
        put(L"Render", L"FigureLight", std::to_wstring(g_ours.figures));
        Config::render.figureLight = g_ours.figures;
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
        // ... and for the one it has now, at once.
        Config::ui.scale = g_ours.size ? scaleOf(g_ours.size) : 0.0f;
        UiCanvas::resize();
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
    if (g_ours.shake != g_before.shake)
    {
        put(L"Camera", L"Shake", g_ours.shake ? L"1" : L"0");
        Config::camera.shake = g_ours.shake;
    }
    if (g_ours.hard != g_before.hard)
    {
        put(L"Game", L"Hard", g_ours.hard ? L"1" : L"0");
        Config::game.hard = g_ours.hard;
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
        Config::ui.panels = g_ours.windows != 0;
        if (g_ours.windows && Config::ui.oldCards != (g_ours.windows == 2))
        {
            put(L"UI", L"OldCards", g_ours.windows == 2 ? L"1" : L"0");
            Config::ui.oldCards = g_ours.windows == 2;
        }
    }
    if (g_ours.maps != g_before.maps)
    {
        put(L"UI", L"WorldMap", g_ours.maps ? L"1" : L"0");
        put(L"UI", L"MapInk", g_ours.maps ? L"1" : L"0");
        Config::ui.worldMap = Config::ui.mapInk = g_ours.maps;
    }
    g_before = g_ours;
    LOG("Options page: {} ({} SacredBild.ini)", what, saved ? "saved to" : "could not all be written to");
}
