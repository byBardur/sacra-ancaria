// The looks for the world (filter.h): what they are called, and their numbers.
#include "pch.h"
#include "render/filter.h"
#include "ddrawrhi/filtri.h"
#include "log.h"
#include "render/world_light.h"
#include "sacred/world.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/render.h"
#include "ui/note.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace
{
    using Filter::Kind;
    using DDrawRhi::Filtri::Look;

    // In the languages of Ancaria's options (Language::ofOurs): English, Italian, German, French, Spanish, Polish, Hungarian, Russian, Czech,
    // Portuguese, Japanese.
    constexpr int kLanguages = 11;
    constexpr const char* kNames[Filter::kinds][kLanguages] = {
        {"None", "Nessuno", "Keiner", "Aucun", "Ninguno", "Brak", "Nincs", "Нет", "Žádný", "Nenhum", "なし"},
        {"Nostalgia", "Nostalgia", "Nostalgie", "Nostalgie", "Nostalgia", "Nostalgia", "Nosztalgia", "Ностальгия", "Nostalgie", "Nostalgia", "ノスタルジー"},
        {"Original 2004", "Originale 2004", "Original 2004", "Original 2004", "Original 2004", "Oryginał 2004", "Eredeti 2004", "Оригинал 2004",
            "Originál 2004", "Original 2004", "オリジナル 2004"},
        {"Fairy tale", "Fiaba", "Märchen", "Conte de fées", "Cuento de hadas", "Baśń", "Tündérmese", "Сказка", "Pohádka", "Conto de fadas", "おとぎ話"},
        {"Epic", "Epico", "Episch", "Épique", "Épico", "Epicki", "Epikus", "Эпический", "Epický", "Épico", "英雄譚"},
        {"Grim", "Cupo", "Düster", "Sombre", "Sombrío", "Mroczny", "Komor", "Мрачный", "Ponurý", "Sombrio", "暗黒"},
        {"Parchment", "Pergamena", "Pergament", "Parchemin", "Pergamino", "Pergamin", "Pergamen", "Пергамент", "Pergamen", "Pergaminho", "羊皮紙"},
    };
    constexpr const char* kSays[Filter::kinds][kLanguages] = {
        {"The world as it is.", "Il mondo così com'è.", "Die Welt, wie sie ist.", "Le monde tel qu'il est.", "El mundo tal como es.", "Świat taki, jaki jest.",
            "A világ úgy, ahogy van.", "Мир такой, какой он есть.", "Svět takový, jaký je.", "O mundo tal como é.", "ありのままの世界。"},
        {"Warm colours, a little faded, as on an old photograph.", "Colori caldi e un po' sbiaditi, come in una vecchia fotografia.",
            "Warme, leicht verblasste Farben wie auf einem alten Foto.", "Des couleurs chaudes, un peu passées, comme sur une vieille photo.",
            "Colores cálidos y algo desvaídos, como en una foto antigua.", "Ciepłe, nieco wyblakłe kolory, jak na starej fotografii.",
            "Meleg, kissé fakó színek, mint egy régi fényképen.", "Тёплые, немного выцветшие краски, как на старой фотографии.",
            "Teplé, trochu vybledlé barvy jako na staré fotografii.", "Cores quentes e um pouco desbotadas, como numa fotografia antiga.",
            "古い写真のような、少し色あせた暖かい色合い。"},
        {"As on a screen of those days: large pixels, 65,536 colours and the lines of the tube.",
            "Come su un monitor di allora: pixel grandi, 65.536 colori e le righe del tubo.",
            "Wie auf einem Bildschirm von damals: große Pixel, 65.536 Farben und die Zeilen der Röhre.",
            "Comme sur un écran de l'époque : gros pixels, 65 536 couleurs et les lignes du tube.",
            "Como en un monitor de entonces: píxeles grandes, 65.536 colores y las líneas del tubo.",
            "Jak na ówczesnym monitorze: duże piksele, 65 536 kolorów i linie kineskopu.",
            "Mint egy akkori monitoron: nagy képpontok, 65 536 szín és a képcső sorai.",
            "Как на мониторе тех лет: крупные пиксели, 65 536 цветов и строки кинескопа.",
            "Jako na tehdejším monitoru: velké pixely, 65 536 barev a řádky obrazovky.",
            "Como num monitor da época: pixels grandes, 65.536 cores e as linhas do tubo.",
            "当時のモニターのように、大きなドットと65,536色、ブラウン管の走査線。"},
        {"Bright colours, and a soft glow around what shines.", "Colori vivaci e un alone morbido attorno a ciò che brilla.",
            "Kräftige Farben und ein sanfter Schein um alles, was leuchtet.", "Des couleurs vives et un doux halo autour de ce qui brille.",
            "Colores vivos y un halo suave alrededor de lo que brilla.", "Żywe kolory i miękka poświata wokół tego, co świeci.",
            "Élénk színek, és lágy ragyogás a fények körül.", "Яркие краски и мягкое сияние вокруг всего, что светится.",
            "Živé barvy a jemná záře kolem všeho, co svítí.", "Cores vivas e um halo suave ao redor do que brilha.",
            "鮮やかな色と、光るもののまわりのやわらかな輝き。"},
        {"Cool shadows, golden light and more contrast, as at the cinema.", "Ombre fredde, luce dorata e più contrasto, come al cinema.",
            "Kühle Schatten, goldenes Licht und mehr Kontrast, wie im Kino.", "Des ombres froides, une lumière dorée et plus de contraste, comme au cinéma.",
            "Sombras frías, luz dorada y más contraste, como en el cine.", "Chłodne cienie, złote światło i większy kontrast, jak w kinie.",
            "Hűvös árnyékok, aranyló fény és több kontraszt, mint a moziban.", "Холодные тени, золотой свет и больше контраста, как в кино.",
            "Chladné stíny, zlaté světlo a větší kontrast, jako v kině.", "Sombras frias, luz dourada e mais contraste, como no cinema.",
            "冷たい影と金色の光、映画のような強いコントラスト。"},
        {"Few colours, cold and dark.", "Pochi colori, freddi e scuri.", "Wenige Farben, kalt und dunkel.", "Peu de couleurs, froides et sombres.",
            "Pocos colores, fríos y oscuros.", "Mało kolorów, zimnych i ciemnych.", "Kevés szín, hidegek és sötétek.", "Мало красок, холодных и тёмных.",
            "Málo barev, studených a tmavých.", "Poucas cores, frias e escuras.", "色を抑えた、冷たく暗い世界。"},
        {"The world in brown ink, as drawn on the map.", "Il mondo in inchiostro bruno, come disegnato sulla mappa.",
            "Die Welt in brauner Tinte, wie auf der Karte gezeichnet.", "Le monde à l'encre brune, comme dessiné sur la carte.",
            "El mundo en tinta parda, como dibujado en el mapa.", "Świat w brązowym atramencie, jak narysowany na mapie.",
            "A világ barna tintával, mintha a térképre rajzolták volna.", "Мир коричневыми чернилами, словно нарисованный на карте.",
            "Svět v hnědém inkoustu, jako nakreslený na mapě.", "O mundo em tinta marrom, como desenhado no mapa.",
            "地図に描かれたような、茶色いインクの世界。"},
    };
    // What the line on the screen says before the name.
    constexpr const char* kFilter[kLanguages] = {"Filter: ", "Filtro: ", "Filter: ", "Filtre : ", "Filtro: ", "Filtr: ", "Szűrő: ", "Фильтр: ", "Filtr: ", "Filtro: ", "フィルター："};

    // Tried on day, sunset, night, sand, snow and caves: none may hide who comes out of the dark.
    constexpr Look kLooks[Filter::kinds] = {
        {},
        {.gamma = {0.95f, 1.00f, 1.10f}, .colour = 0.86f, .black = {0.040f, 0.028f, 0.026f}, .curve = -0.12f, .white = {1.00f, 0.955f, 0.84f}, .pivot = 0.40f, .corners = 0.24f},
        {.colour = 1.05f, .curve = 0.20f, .pivot = 0.45f, .corners = 0.14f, .dots = true, .tube = 0.16f},
        {.gamma = {0.88f, 0.90f, 0.87f}, .colour = 1.26f, .black = {0.008f, 0.006f, 0.022f}, .white = {1.00f, 0.995f, 0.97f}, .glow = 0.55f},
        {.gamma = {0.98f, 1.00f, 1.00f}, .colour = 0.98f, .black = {0.000f, 0.022f, 0.042f}, .curve = 0.50f, .white = {1.00f, 0.965f, 0.885f}, .pivot = 0.34f, .corners = 0.26f},
        {.gamma = {1.05f, 1.02f, 0.97f}, .colour = 0.50f, .black = {0.004f, 0.010f, 0.020f}, .curve = 0.36f, .white = {0.93f, 0.96f, 1.00f}, .pivot = 0.34f, .corners = 0.32f},
        {.gamma = {0.90f, 0.90f, 0.90f}, .colour = 0.00f, .black = {0.125f, 0.080f, 0.048f}, .curve = 0.40f, .white = {1.00f, 0.93f, 0.78f}, .pivot = 0.42f, .corners = 0.26f},
    };

    int within(int language) { return std::clamp(language, 0, kLanguages - 1); }

    // How far the picture has moved over the world, for the dots of Original. On a grid of the screen's own each of them showed something else at
    // every step of the hero, and the whole ground crawled; a screen of those days didn't do that, the game went by whole ones of its pixels.
    struct Moved
    {
        double x = 0.0, y = 0.0;            // the pixels of the screen
        double fromX = 0.0, fromY = 0.0;    // where it began, whole ones, since the zoom is
        double zoom = 0.0;
    } g_moved;

    void follow(const Sacred::cWorldView* view)
    {
        double x = 0.0, y = 0.0, zoom = 0.0;
        if (!WorldLight::weather() || !WorldLight::corner(x, y, zoom))
        {
            x = view->cameraX;      // the game's own light
            y = view->cameraY;
            zoom = view->zoom;
        }
        if (!(zoom > 0.0))
        {
            return;
        }
        x /= zoom;
        y /= zoom;
        if (zoom == g_moved.zoom)
        {
            g_moved.x = x - g_moved.fromX;
            g_moved.y = y - g_moved.fromY;
            return;
        }
        // While the zoom changes there is no such place to keep: they stay where they are on the screen.
        g_moved = {std::round(g_moved.x), std::round(g_moved.y)};
        g_moved.fromX = std::round(x) - g_moved.x;
        g_moved.fromY = std::round(y) - g_moved.y;
        g_moved.zoom = zoom;
    }
}

const char* Filter::name(Kind kind, int language)
{
    return kNames[std::clamp<int>(kind, None, kinds - 1)][within(language)];
}

const char* Filter::says(Kind kind, int language)
{
    return kSays[std::clamp<int>(kind, None, kinds - 1)][within(language)];
}

Filter::Kind Filter::chosen()
{
    return static_cast<Kind>(std::clamp<int>(Config::render.filter, None, kinds - 1));
}

void Filter::choose(Kind kind)
{
    Config::render.filter = kind;
}

void Filter::next(int language)
{
    if (!Config::ddraw.nvrhi || Config::ddraw.vulkan)
    {
        return;
    }
    const Kind kind = static_cast<Kind>((chosen() + 1) % kinds);
    choose(kind);
    const bool saved = WritePrivateProfileStringW(L"Render", L"Filter", kKeys[kind], ConfigFile::path().c_str()) != 0;
    Note::show((std::string(kFilter[within(language)]) + name(kind, language)).c_str());
    LOG("Filter: {} by its key{}", name(kind, 0), saved ? "" : " (SacredBild.ini could not be written to)");
}

bool Filter::apply(IDirect3DDevice7* device, const Sacred::cWorldView* view)
{
    const Kind kind = chosen();
    if (kind == None || Config::render.filterStrength <= 0)
    {
        return false;
    }
    Look look = kLooks[kind];
    look.share = static_cast<float>(std::min(Config::render.filterStrength, 100)) * 0.01f;
    if (look.dots && view)
    {
        follow(view);
        look.atX = g_moved.x;
        look.atY = g_moved.y;
    }
    return DDrawRhi::Filtri::apply(device, look);
}
