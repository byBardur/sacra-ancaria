// The weather by a key (weather.h).
#include "pch.h"
#include "render/weather.h"
#include "log.h"
#include "settings/config/render.h"
#include "ui/note.h"

#include <algorithm>
#include <cmath>
#include <format>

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
    constexpr float kStormWind = 0.27f, kBlizzardWind = 0.56f;      // the game's own: 0.26 at midnight, hardly half of that by day

    struct
    {
        Kind asked = Weather::Natural;
        float share = 0.0f;             // how much of what is shown was asked for, 0..1; the rest is the game's
        float side = 1.0f;              // where a storm of ours blows to
        Sky mine, shown;                // what was asked for, as far as it has come; what the last frame showed
        Sky own;                        // what Ancaria's calendar has here, as far as it has come
        Weather::Place place;
    } g;

    float toward(float x, float to, float most) { return x + std::clamp(to - x, -most, most); }
    float between(float a, float b, float t) { return a + (b - a) * t; }
    float smooth(float from, float to, float x)
    {
        const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // Ancaria's own calendar. A day of the game's is an hour of play. In each half of it there is one rain, in the first or the second of its quarters, one in four
    // a thunderstorm; the other quarter has a fog or nothing. Within its quarter each comes when it likes, five minutes of play from the next at least: so
    // it rains twice in an hour, and nobody waits for more than forty minutes.
    constexpr float kPart = 360.0f;     // minutes of the game's clock
    enum class Has { Nothing, Rain, Storm, Fog };

    float roll(int part, uint32_t what)     // 0..1, always the same for the same part
    {
        uint32_t h = static_cast<uint32_t>(part) * 2654435761u + what * 1013904223u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
    }

    Has has(int part)
    {
        if (part < 2)
        {
            return Has::Nothing;                // a new game starts on a fine morning
        }
        const int half = part >> 1;
        if ((part & 1) == (roll(half, 7) < 0.5f ? 0 : 1))
        {
            return roll(half, 8) < 0.25f ? Has::Storm : Has::Rain;
        }
        return roll(half, 9) < ((half & 1) == 0 ? 0.5f : 0.3f) ? Has::Fog : Has::Nothing;       // more of them at night and in the morning
    }

    // `t`: minutes since the part began; a mist may hang over its end.
    Sky within(int part, float t)
    {
        const Has h = has(part);
        const float lasts = h == Has::Storm ? 95.0f + 45.0f * roll(part, 2) : h == Has::Fog ? 130.0f + 100.0f * roll(part, 2) : 115.0f + 85.0f * roll(part, 2);
        const float s = t - 60.0f - roll(part, 3) * (kPart - 120.0f - lasts), is = smooth(0.0f, 16.0f, s) * (1.0f - smooth(lasts - 24.0f, lasts, s));
        Sky sky;
        // Where it is cold the sky has always something to let go: in the parts that are fine elsewhere, a few flakes.
        const float waves = 0.07f * std::sin(s / 11.0f) + 0.05f * std::sin(s / 4.3f + 2.0f);
        switch (h)
        {
        case Has::Nothing: sky.snow = is * (0.30f + waves); break;
        case Has::Rain:
            sky.rain = is * std::clamp(0.40f + 0.26f * roll(part, 4) + waves, 0.28f, 0.70f);       // the game's are from 0.5 to 1; from 0.74 on it pours (storm.cpp)
            sky.snow = is * std::min(0.45f + 0.30f * roll(part, 4) + waves, 1.0f);
            break;
        case Has::Storm:
            // It begins as any other, grows black in its middle, and ends in a drizzle.
            sky.rain = is * (0.44f + waves + 0.50f * smooth(0.12f, 0.30f, s / lasts) * (1.0f - smooth(0.68f, 0.88f, s / lasts)));
            sky.snow = is * 0.95f;
            break;
        case Has::Fog: sky.fog = smooth(0.0f, 40.0f, s) * (1.0f - smooth(lasts - 45.0f, lasts, s)) * (0.45f + 0.30f * roll(part, 4)); break;
        }
        // After some of the rains, and while they come to an end, the wet ground steams.
        if ((h == Has::Rain || h == Has::Storm) && roll(part, 5) < 0.45f)
        {
            sky.fog = (0.20f + 0.14f * roll(part, 6)) * smooth(0.55f * lasts, 0.9f * lasts, s) * (1.0f - smooth(lasts + 20.0f, lasts + 75.0f, s));
        }
        return sky;
    }

    // What of that there is in this land.
    Sky here(const Sky& all, const Weather::Place& place)
    {
        const float wet = smooth(0.15f, 0.65f, place.rains), white = smooth(0.35f, 0.65f, place.painted);
        return {all.rain * wet * (1.0f - white), all.fog * wet, all.snow * white, all.wind};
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

Weather::Sky Weather::at(int day, float minutes)
{
    const int quarter = static_cast<int>(std::floor(minutes / kPart)), part = day * 4 + quarter;
    const float since = minutes - static_cast<float>(quarter) * kPart;
    const Sky one = within(part, since), before = within(part - 1, since + kPart);
    return {std::max(one.rain, before.rain), std::max(one.fog, before.fog), std::max(one.snow, before.snow), 0.0f};
}

Weather::Sky Weather::now(const Sky& game, const Place& place, double minute, float passed, bool anew, bool ours)
{
    constexpr double kDay = 1440.0;
    g.place = place;
    passed = std::clamp(passed, 0.0f, 0.25f);
    Sky natural = game;
    if (ours)
    {
        const double day = std::floor(minute / kDay);
        const Sky due = here(at(static_cast<int>(day), static_cast<float>(minute - day * kDay)), place);
        // On the way from a dry land into a wet one it comes as fast as by the key, not at once.
        g.own = anew ? due : Sky{toward(g.own.rain, due.rain, passed * kComes), toward(g.own.fog, due.fog, passed * kComes), toward(g.own.snow, due.snow, passed * kComes)};
        natural = {g.own.rain, g.own.fog, g.own.snow, game.wind};
    }
    const Sky to = wanted(natural, place);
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
    g.shown = {between(natural.rain, g.mine.rain, t), between(natural.fog, g.mine.fog, t), between(natural.snow, g.mine.snow, t),
        between(natural.wind, g.mine.wind, t)};
    return g.shown;
}
