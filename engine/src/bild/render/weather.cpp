// The weather by a key (weather.h).
#include "pch.h"
#include "render/weather.h"
#include "log.h"
#include "settings/config/render.h"
#include "ui/note.h"

#include <algorithm>
#include <cmath>

namespace
{
    using Weather::Kind;
    using Weather::Sky;

    // In the languages of Ancaria's options (Language::ofOurs): English, Italian, German, French, Spanish, Polish, Hungarian, Russian, Czech,
    // Portuguese, Japanese.
    constexpr int kLanguages = 11;
    constexpr const char* kNames[Weather::kinds][kLanguages] = {
        {"Natural weather", "Tempo naturale", "Natürliches Wetter", "Temps naturel", "Tiempo natural", "Naturalna pogoda", "Természetes időjárás",
            "Обычная погода", "Přirozené počasí", "Tempo natural", "自然の天気"},
        {"Snow", "Neve", "Schnee", "Neige", "Nieve", "Śnieg", "Hó", "Снег", "Sníh", "Neve", "雪"},
        {"Rain", "Pioggia", "Regen", "Pluie", "Lluvia", "Deszcz", "Eső", "Дождь", "Déšť", "Chuva", "雨"},
        {"Thunderstorm", "Temporale", "Gewitter", "Orage", "Tormenta", "Burza", "Zivatar", "Гроза", "Bouřka", "Tempestade", "雷雨"},
        {"Blizzard", "Bufera di neve", "Schneesturm", "Tempête de neige", "Ventisca", "Śnieżyca", "Hóvihar", "Метель", "Sněhová bouře", "Nevasca", "吹雪"},
        {"Fog", "Nebbia", "Nebel", "Brouillard", "Niebla", "Mgła", "Köd", "Туман", "Mlha", "Neblina", "霧"},
        {"Clear sky", "Sereno", "Klarer Himmel", "Ciel dégagé", "Cielo despejado", "Bezchmurnie", "Derült ég", "Ясно", "Jasno", "Céu limpo", "晴れ"},
    };
    enum Aside { Under, Warm, White, Dark, asides };
    constexpr const char* kAsides[asides][kLanguages] = {
        {"You will see it under the open sky.", "Si vedrà all'aperto.", "Zu sehen unter freiem Himmel.", "Visible à ciel ouvert.", "Se verá al aire libre.",
            "Widać to pod gołym niebem.", "A szabad ég alatt látszik majd.", "Видно под открытым небом.", "Uvidíš to pod širým nebem.",
            "Só se vê a céu aberto.", "屋外で見られます。"},
        {"It is too warm for it here.", "Qui fa troppo caldo.", "Hier ist es dafür zu warm.", "Il fait trop chaud ici.", "Aquí hace demasiado calor.",
            "Tu jest na to za ciepło.", "Itt ehhez túl meleg van.", "Здесь для этого слишком тепло.", "Tady je na to moc teplo.",
            "Aqui faz calor demais.", "ここは暖かすぎます。"},
        {"Up here it falls as snow.", "Quassù cade come neve.", "Hier oben fällt Schnee.", "Ici, c'est de la neige.", "Aquí arriba cae nieve.",
            "Tu pada śnieg.", "Idefent hó esik.", "Здесь идёт снег.", "Tady nahoře padá sníh.", "Aqui em cima cai neve.", "ここでは雪になります。"},
        {"Only with the new light on.", "Solo con la luce nuova accesa.", "Nur mit dem neuen Licht.", "Seulement avec la nouvelle lumière.",
            "Solo con la luz nueva encendida.", "Tylko z nowym światłem.", "Csak bekapcsolt új fényekkel.", "Только с новым светом.", "Jen s novým světlem.",
            "Só com a nova luz ligada.", "「新しい光」がオンのときだけです。"},
    };
    constexpr const char* kInTheLog[Weather::kinds] = {"the game's own", "snow", "rain", "a thunderstorm", "a blizzard", "fog", "a clear sky"};

    // How fast it changes: so much of the whole in a second. The wind turns slowly, whatever it carries.
    constexpr float kComes = 0.12f, kTurns = 0.03f, kBack = 1.0f / 6.0f;
    constexpr float kStormWind = 0.27f, kBlizzardWind = 0.42f;      // the game's own: 0.26 at midnight, hardly half of that by day

    struct
    {
        Kind asked = Weather::Natural;
        float share = 0.0f;             // how much of what is shown was asked for, 0..1; the rest is the game's
        float side = 1.0f;              // where a storm of ours blows to
        Sky mine, shown;                // what was asked for, as far as it has come; what the last frame showed
        Weather::Place place;
    } g;

    float toward(float x, float to, float most) { return x + std::clamp(to - x, -most, most); }
    float between(float a, float b, float t) { return a + (b - a) * t; }
    float smooth(float from, float to, float x)
    {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // What there is to be of it here. Snow that no land takes leaves the game's weather as it is; where the ground is painted white, up north, the rain
    // comes down as snow, as the game itself has it there. (The flakes of Snow and Blizzard are Snowfall's.)
    Sky wanted(const Sky& game, const Weather::Place& place)
    {
        const float cold = std::min(3.0f * place.takes, 1.0f), white = smooth(0.35f, 0.65f, place.painted);
        const auto blows = [&](float hard) { return g.side * std::max(std::abs(game.wind), hard); };
        switch (g.asked)
        {
        case Weather::Snow: return {game.rain * (1.0f - cold), game.fog * (1.0f - cold), game.snow, game.wind};
        case Weather::Rain: return {0.58f * (1.0f - white), 0.0f, 0.58f * white, game.wind};       // below what Storm takes for a heavy one
        case Weather::Thunder: return {1.0f - white, 0.0f, white, blows(kStormWind)};
        case Weather::Blizzard: return {game.rain * (1.0f - cold), between(game.fog, 0.35f, cold), game.snow, between(game.wind, blows(kBlizzardWind), cold)};
        case Weather::Fog: return {0.0f, 0.85f, 0.0f, game.wind};
        case Weather::Clear: return {0.0f, 0.0f, 0.0f, game.wind};
        default: return game;
        }
    }
}

Weather::Kind Weather::asked()
{
    return g.asked;
}

void Weather::ask(Kind kind)
{
    g.asked = kind;
    // From what is to be seen now it goes to what was asked for; or, back to the game's, there is ever less of it.
    g.mine = g.shown;
    g.share = 1.0f;
    g.side = g.shown.wind < 0.0f ? -1.0f : 1.0f;
}

void Weather::next(bool lit, int language)
{
    language = std::clamp(language, 0, kLanguages - 1);
    if (!lit)
    {
        Note::show(kAsides[Dark][language]);
        return;
    }
    Kind kind = g.asked;
    do
    {
        kind = static_cast<Kind>((kind + 1) % kinds);
    } while (kind == Thunder && !Config::render.storms);
    ask(kind);
    const bool snow = kind == Snow || kind == Blizzard, rain = kind == Rain || kind == Thunder;
    const Aside aside = kind == Natural ? asides : g.place.dungeon ? Under : snow && g.place.takes < 0.2f ? Warm : rain && g.place.painted > 0.5f ? White : asides;
    Note::show(kNames[kind][language], aside < asides ? kAsides[aside][language] : "");
    LOG("Weather: {} by its key", kInTheLog[kind]);
}

Weather::Sky Weather::now(const Sky& game, const Place& place, float passed, bool anew)
{
    g.place = place;
    const Sky to = wanted(game, place);
    passed = std::clamp(passed, 0.0f, 0.25f);
    if (anew)
    {
        g.mine = to;
        g.share = g.asked == Natural ? 0.0f : 1.0f;
    }
    else if (g.asked == Natural)
    {
        g.share = std::max(g.share - passed * kBack, 0.0f);
    }
    else
    {
        g.mine = {toward(g.mine.rain, to.rain, passed * kComes), toward(g.mine.fog, to.fog, passed * kComes), toward(g.mine.snow, to.snow, passed * kComes),
            toward(g.mine.wind, to.wind, passed * kTurns)};
    }
    const float t = smooth(0.0f, 1.0f, g.share);
    g.shown = {between(game.rain, g.mine.rain, t), between(game.fog, g.mine.fog, t), between(game.snow, g.mine.snow, t), between(game.wind, g.mine.wind, t)};
    return g.shown;
}
