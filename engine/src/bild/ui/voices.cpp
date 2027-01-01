// What the people of the towns say (voices.h).
#include "pch.h"
#include "ui/voices.h"
#include "ddrawrhi/anc.h"
#include "ddrawrhi/context.h"
#include "display/resolution.h"
#include "game/files.h"
#include "game/invasions.h"
#include "game/language.h"
#include "log.h"
#include "sacred/object.h"
#include "sacred/text.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "settings/config/ui.h"
#include "sound/harp.h"
#include "ui/letters.h"
#include "ui/panels/panels.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cwchar>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    using namespace Sacred;

    // As voci.py numbers them.
    enum Trade : uint8_t { Anybody, Two, Seller, Market, Baker, Smith, Innkeeper, Table, Fisher, Farmer, Guard, Groom, Noble, Monk, Jester, Well, Sweeper, Woodcutter, Shepherd,
        Rogue, Teacher, Child, Elf, Bard, Trades, Silent = 255 };       // Bard: nobody's, what a jester sings of the hero
    enum When : uint8_t { Always, Morning, Day, Evening, Night, Rain, Storm, Snow, Fog, Sun, FullMoon, River, Country, Town, Wood, Desert, Swamp, Border, Below, City, NewAncaria,
        Gladiator, Seraphim, WoodElf, DarkElf, Mage, Vampiress, Dwarf, Daemon, OnABeast, Runs, Hurt, Searches, Stands, HighLevel, AfterADeed, Feast,
        Wolves, Goblins, Orcs, Undead, Spiders, Dragons, Demons, Robbers, Victories, Novice, Rich, Invites, Whens };
    constexpr int kLanguages = 11;
    constexpr float kLetters = 0.0172f;             // how large they are, of the picture's height
    constexpr size_t kLong = 30;                    // letters: a longer line becomes two
    constexpr double kComes = 0.25, kGoes = 0.45;   // seconds
    constexpr float kNear = 70.0f, kFar = 950.0f;   // from the hero, the world's pixels (down the screen twice as many): nobody talks into his face or out of earshot
    constexpr float kPasses = 260.0f;               // what is said of him is said closer by
    constexpr float kBeside = 74.0f;                // who answers stands no farther off
    constexpr double kAgain = 1500.0;               // seconds before the same is said again
    // The jester's songs. He sings of who stands beside him for a moment, and stops when he goes; the times are those of the harp's bars.
    constexpr float kListens = 190.0f, kLeaves = 420.0f;
    constexpr double kStops = 1.0, kRests = 75.0, kAsks = 240.0;
    constexpr double kOpens = Harp::kBar - 0.15, kFirst = 4.0 * Harp::kBar, kSecond = 4.0 * Harp::kBar + 0.9;

    struct Line
    {
        std::wstring text;
        uint8_t turn = 1;                           // 1, 2, 1, ...: who of the two says it
    };
    struct Talk
    {
        uint8_t who = 0, when = 0;
        uint16_t nth = 0;                           // of those with the same `who` and `when`
        std::vector<Line> lines;
        double said = -1e9;
        // One that is sung aloud: its file in ancaria\canti, when the voice begins and ends each of the lines, and how long it is with the harp's own bars.
        std::wstring file;
        std::vector<std::pair<double, double>> times;
        double whole = 0.0;
    };
    std::vector<Talk> g_talks;
    int g_language = 0;                             // as the words are ordered
    std::atomic<bool> g_read{false};

    // The render thread's.
    struct
    {
        const Talk* talk = nullptr;                 // what is being said
        size_t line = 0;
        uint32_t one = 0, other = 0;
        double since = 0.0, lasts = 0.0;            // its line: since when, how long
        bool cut = false;                           // it goes before its time
        double next = 0.0;                          // nothing new before
        double last = 0.0;
        double moved = 0.0;                         // when the hero last took a step
        int32_t x = 0, y = 0;
        double fast = 0.0;                          // when he was last seen running
        std::vector<std::wstring> song;             // what is sung, with his name and his deeds in it; empty: nobody sings
        float singerX = 0.0f, singerY = 0.0f;
        double began = -1e9, heard = -1e9;          // when the last song began, and until when it is heard: its harp a little longer than its words
        uint32_t told = 0;                          // told once: how many
    } g;

    struct Shown                                    // for the presenting thread
    {
        std::wstring text;
        uint32_t serial = 0;
        float x = 0.0f, y = 0.0f, alpha = 0.0f;
        double at = -100.0;
        bool sung = false;
    };
    std::atomic<double> g_names{-100.0};            // when the names were last shown
    std::mutex g_lock;
    Shown g_shown, g_called;                        // what the people say; what somebody else calls out
    uint32_t g_serial = 0;                          // of both
    bool fresh(const Shown& s, double now) { return s.alpha > 0.0f && now - s.at < 0.3; }

    // The presenting thread's.
    nvrhi::TextureHandle g_texture;
    uint32_t g_drawn = 0, g_drawnFor = 0;
    int g_room = 0;
    float g_offX = 0.0f, g_offY = 0.0f, g_wasX = 0.0f, g_wasY = 0.0f;       // towards whole pixels, while nothing moves
    float g_free = 1.0f;                                // 0: something lies over it
    double g_frame = 0.0;

    double seconds()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) * s_tick;
    }

    float chance()
    {
        static std::minstd_rand s_random(GetTickCount());
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(s_random);
    }

    // A long line in two, where a word ends nearest to its middle; a verse where it says so.
    std::vector<Letters::Line> broken(const std::wstring& text, bool verse)
    {
        if (const size_t bar = verse ? text.find(L'/') : std::wstring::npos; bar != std::wstring::npos)
        {
            return {{text.substr(0, bar)}, {text.substr(bar + 1)}};
        }
        size_t best = std::wstring::npos;
        if (text.size() > kLong || (text.size() > kLong / 2 && text[0] >= 0x3000))
        {
            for (size_t i = 1; i + 1 < text.size(); ++i)
            {
                const bool ends = text[i] == L' ' || text[i - 1] == L'\u3002' || text[i - 1] == L'\u3001';
                if (ends && (best == std::wstring::npos || std::abs(static_cast<int>(2 * i) - static_cast<int>(text.size())) < std::abs(static_cast<int>(2 * best) - static_cast<int>(text.size()))))
                {
                    best = i;
                }
            }
        }
        if (best == std::wstring::npos)
        {
            return {{text}};
        }
        return {{text.substr(0, best)}, {text.substr(text[best] == L' ' ? best + 1 : best)}};
    }

    struct Hero
    {
        bool there = false;
        uint32_t type = 0;
        float x = 0.0f, y = 0.0f;                   // the world's pixels
        float health = 1.0f;
        uint16_t level = 0;
        const cCreature* of = nullptr;
        double still = 0.0;                         // seconds he hasn't moved
        bool runs = false;
        bool saved = false;                         // ... this town, not long ago
    };

    Hero heroNow(double now, double passed)
    {
        Hero h;
        cObjectManager* const objects = Addr::g_pObjectManager ? cObjectManager::instance() : nullptr;
        const cCreature* const c = objects ? objects->hero() : nullptr;
        if (!c)
        {
            return h;
        }
        h.there = true;
        h.of = c;
        h.type = c->type;
        h.x = static_cast<float>(48.0 / 53.66563 * (static_cast<double>(c->x) - c->y));
        h.y = static_cast<float>(24.0 / 53.66563 * (static_cast<double>(c->x) + c->y));
        h.health = c->maxHealth > 0 ? static_cast<float>(c->health) / static_cast<float>(c->maxHealth) : 1.0f;
        h.level = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(c) + 0x3FE);      // game/doors.cpp
        if (c->x != g.x || c->y != g.y)
        {
            const double way = std::hypot(static_cast<double>(c->x) - g.x, static_cast<double>(c->y) - g.y);
            g.fast = passed > 0.0 && way / passed > 260.0 && way / passed < 4000.0 ? now : g.fast;
            g.moved = now;
            g.x = c->x;
            g.y = c->y;
        }
        h.still = now - g.moved;
        h.runs = now - g.fast < 0.5;
        h.saved = Invasions::saved(static_cast<int>(c->x / 53.66563f), static_cast<int>(c->y / 53.66563f));
        return h;
    }

    // How well a moment is that one, 0: it isn't.
    float suits(const Talk& t, const Voices::Somebody& s, const Voices::Sky& sky, const Hero& hero, float away)
    {
        const float hour = sky.hour;
        const bool dry = sky.rain < 0.08f && sky.snow < 0.08f, close = hero.there && away < kPasses;
        const auto in = [&s](int bit) { return s.where & 1 << bit ? 1.3f : 0.0f; };
        const auto passes = [&](uint32_t a, uint32_t b) { return close && (hero.type == a || hero.type == b) ? 1.6f : 0.0f; };
        switch (t.when)
        {
        case Always: return 1.0f;
        case Morning: return dry && hour >= 5.5f && hour < 10.0f ? 1.2f : 0.0f;
        case Day: return hour >= 9.0f && hour < 18.0f ? 1.0f : 0.0f;
        case Evening: return hour >= 18.0f && hour < 22.5f ? 1.2f : 0.0f;
        case Night: return hour >= 22.0f || hour < 5.0f ? 1.2f : 0.0f;
        case Rain: return sky.rain > 0.15f ? 3.0f : 0.0f;
        case Storm: return sky.rain > 0.75f ? 3.0f : 0.0f;
        case Snow: return sky.snow > 0.15f ? 3.0f : 0.0f;
        case Fog: return sky.fog > 0.35f ? 3.0f : 0.0f;
        case Sun: return dry && sky.fog < 0.1f && hour > 11.0f && hour < 15.5f ? 0.8f : 0.0f;
        case FullMoon: return dry && sky.day % 28 == 13 && (hour > 21.0f || hour < 4.0f) ? 2.0f : 0.0f;
        case River: return in(0);
        case Country: return in(1);
        case Town: case City: return in(2);
        case Wood: return in(3);
        case Desert: return in(4);
        case Swamp: return in(5);
        case Border: return in(6);
        case Below: return in(7);
        case NewAncaria: return GameFiles::newAncaria() ? 1.0f : 0.0f;
        case Seraphim: return passes(1, 1);
        case Gladiator: return passes(2, 2);
        case Mage: return passes(3, 3);
        case DarkElf: return passes(4, 4);
        case WoodElf: return passes(5, 5);
        case Vampiress: return passes(6, 7);
        case Dwarf: return passes(8, 8);
        case Daemon: return passes(9, 9);
        case Runs: return close && hero.runs ? 2.0f : 0.0f;
        case Hurt: return close && hero.health < 0.35f ? 4.0f : 0.0f;
        case Stands: return close && hero.still > 60.0 ? 3.0f : 0.0f;
        case HighLevel: return close && hero.level >= 50 ? 1.2f : 0.0f;
        case AfterADeed: return hero.saved ? 8.0f : 0.0f;
        case Feast:
        {
            SYSTEMTIME d;
            GetLocalTime(&d);
            const bool yule = d.wMonth == 12 && d.wDay >= 22, year = d.wMonth == 1 && d.wDay <= 6, pumpkins = (d.wMonth == 10 && d.wDay >= 28) || (d.wMonth == 11 && d.wDay <= 2);
            return (t.nth <= 1 && yule) || (t.nth == 2 && pumpkins) || (t.nth == 3 && year) ? 1.5f : 0.0f;
        }
        default: return 0.0f;                       // what nobody can tell from here: whether he searches, on what he sits
        }
    }

    // Whether it is theirs to say: everybody has the words of the trade, and of the rest what suits it.
    float theirs(const Talk& t, const Voices::Somebody& s, float hour)
    {
        if (t.who == s.trade && t.who != Anybody)
        {
            return 1.8f;
        }
        const bool special = s.trade == Child || s.trade == Monk || s.trade == Guard;
        if (t.who == Anybody)
        {
            return s.trade == Child || s.trade == Monk ? 0.0f : s.trade == Guard ? (t.when >= Rain && t.when <= Fog ? 0.7f : 0.0f) : 1.0f;
        }
        return t.who == Rogue && !special && s.trade != Noble && (hour > 20.0f || hour < 5.0f) ? 0.8f : 0.0f;
    }

    bool grown(const Voices::Somebody& s) { return s.trade != Child && s.trade != Monk && s.trade != Silent; }

    const Voices::Somebody* find(const std::vector<Voices::Somebody>& there, uint32_t who)
    {
        const auto it = std::find_if(there.begin(), there.end(), [who](const Voices::Somebody& s) { return s.who == who; });
        return it != there.end() ? &*it : nullptr;
    }

    double lasting(const std::wstring& text) { return 1.9 + 0.058 * static_cast<double>(text.size()) * (text[0] >= 0x3000 ? 2.0 : 1.0); }

    void begin(const std::vector<Voices::Somebody>& there, const Voices::Sky& sky, const Hero& hero, double now)
    {
        struct Choice
        {
            const Voices::Somebody* one;
            const Voices::Somebody* other;
            Talk* talk;
            float weight;
        };
        std::vector<Choice> choices;
        float all = 0.0f;
        for (const Voices::Somebody& s : there)
        {
            const float away = std::hypot(s.worldX - hero.x, 2.0f * (s.worldY - hero.y));
            if (!s.clear || s.trade == Silent || away < kNear || away > kFar)
            {
                continue;
            }
            const Voices::Somebody* beside = nullptr;
            for (const Voices::Somebody& o : there)
            {
                if (o.who != s.who && o.trade != Silent && std::hypot(o.worldX - s.worldX, 2.0f * (o.worldY - s.worldY)) < kBeside)
                {
                    beside = &o;
                }
            }
            for (Talk& t : g_talks)
            {
                const bool two = std::any_of(t.lines.begin(), t.lines.end(), [](const Line& l) { return l.turn == 2; });
                if (now - t.said < kAgain || (two && (!beside || !grown(s) || !grown(*beside))))
                {
                    continue;
                }
                const float weight = (t.who == Two ? 1.6f : theirs(t, s, sky.hour)) * suits(t, s, sky, hero, away) * (away < 300.0f ? 1.5f : away < 550.0f ? 1.0f : 0.4f);
                if (weight > 0.0f)
                {
                    choices.push_back({&s, beside, &t, weight});
                    all += weight;
                }
            }
        }
        float at = chance() * all;
        for (const Choice& c : choices)
        {
            if ((at -= c.weight) > 0.0f)
            {
                continue;
            }
            c.talk->said = now;
            g.talk = c.talk;
            g.line = 0;
            g.one = c.one->who;
            g.other = c.other ? c.other->who : c.one->who;
            g.since = now;
            g.lasts = lasting(c.talk->lines[0].text);
            if (g.told++ < 40)
            {
                LOG("Voices: {} of trade {} says one of {} for moment {}, {} could be said", g.one, c.one->trade, c.talk->who, c.talk->when, choices.size());
            }
            return;
        }
        g.next = now + 3.0;
        if (Config::debug.voices > 0.0f)
        {
            LOG("Voices: nobody has anything to say: {} there, {} clear, {} near enough of the hero at {:.0f},{:.0f}", there.size(),
                std::count_if(there.begin(), there.end(), [](const Voices::Somebody& s) { return s.clear; }),
                std::count_if(there.begin(), there.end(), [&hero](const Voices::Somebody& s) { return std::hypot(s.worldX - hero.x, 2.0f * (s.worldY - hero.y)) < kFar; }), hero.x, hero.y);
        }
    }

    // --- The jester's songs --------------------------------------------------------------------------------------------------------------------------

    std::string whole(const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        std::string all;
        if (file != INVALID_HANDLE_VALUE)
        {
            const DWORD size = GetFileSize(file, nullptr);
            DWORD got = 0;
            all.resize(size < 4u << 20 ? size : 0);
            all.resize(!all.empty() && ReadFile(file, all.data(), size, &got, nullptr) ? got : 0);
            CloseHandle(file);
        }
        return all;
    }

    // The songs that are sung aloud, in this language: a line each, "it|21|it_21_1.mp3|its seconds|from|to|the words|from|to|the words".
    void songs(const std::string& list, int language, std::vector<Talk>& talks)
    {
        constexpr std::string_view kCodes[kLanguages] = {"en", "it", "de", "fr", "es", "pl", "hu", "ru", "cs", "pt", "ja"};
        const auto number = [](std::string_view s, auto& out) { return std::from_chars(s.data(), s.data() + s.size(), out).ec == std::errc(); };
        for (std::string_view rest = list; !rest.empty();)
        {
            const size_t end = rest.find('\n');
            std::string_view l = rest.substr(0, end);
            rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
            l = l.substr(0, l.find('\r'));
            std::vector<std::string_view> f;
            for (size_t bar = 0; bar != std::string_view::npos; l.remove_prefix(bar == std::string_view::npos ? l.size() : bar + 1))
            {
                bar = l.find('|');
                f.push_back(l.substr(0, bar));
            }
            int when = -1;
            Talk t;
            t.who = Bard;
            if (f.size() < 7 || (f.size() - 4) % 3 != 0 || f[0] != kCodes[language] || !number(f[1], when) || when < 0 || when >= Whens || !number(f[3], t.whole))
            {
                continue;
            }
            t.when = static_cast<uint8_t>(when);
            t.nth = static_cast<uint16_t>(std::count_if(talks.begin(), talks.end(), [&t](const Talk& o) { return o.who == t.who && o.when == t.when; }));
            t.file = Letters::wide(std::string(f[2]).c_str());
            bool good = !t.file.empty() && t.file.find_first_of(L"\\/:") == std::wstring::npos;
            for (size_t i = 4; i < f.size() && good; i += 3)
            {
                double from = 0.0, to = 0.0;
                good = number(f[i], from) && number(f[i + 1], to) && from >= 0.0 && to > from + 0.5 && !f[i + 2].empty();
                t.times.emplace_back(from, to);
                t.lines.push_back({Letters::wide(std::string(f[i + 2]).c_str())});
            }
            if (good)
            {
                talks.push_back(std::move(t));
            }
        }
    }

    // Which of the songs' families a creature is of (its type, as the game numbers them); Whens: of none.
    When family(uint32_t t)
    {
        const auto among = [t](std::initializer_list<uint32_t> of) { return std::find(of.begin(), of.end(), t) != of.end(); };
        const auto in = [t](uint32_t from, uint32_t to) { return t >= from && t <= to; };
        if (t == 512 || t == 599 || (in(567, 588) && t != 572))
        {
            return Wolves;
        }
        if (among({76, 118, 142, 143}) || in(127, 129))
        {
            return Goblins;
        }
        if (among({37, 38, 67, 130}) || in(84, 87))
        {
            return Orcs;
        }
        if (among({36, 44, 46, 48, 50, 80, 81, 125, 126, 131, 170, 355}) || in(32, 34) || in(63, 66) || in(112, 117) || in(119, 123) || in(178, 181) || in(708, 714))
        {
            return Undead;
        }
        if (among({55, 71, 75, 99, 109, 601}) || in(234, 237))
        {
            return Spiders;
        }
        if (among({52, 74, 88}) || in(100, 103))
        {
            return Dragons;
        }
        if (among({53, 54, 73, 94, 124, 185, 187}) || in(204, 208) || in(250, 255) || in(330, 332))
        {
            return Demons;
        }
        return among({259, 260, 272, 273}) || in(304, 308) ? Robbers : Whens;
    }

    struct Deeds
    {
        uint32_t of[Robbers - Wolves + 1] = {};
        uint32_t all = 0;
        int32_t gold = 0;
    };

    // What he has done, as the game counts it for its own page of statistics.
    void deeds(const cCreature* hero, Deeds& d)
    {
        __try
        {
            d.gold = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x3A8 + 0x46);      // ui/panels/facts_game.cpp
            const auto* const block = reinterpret_cast<const uint8_t*>(Addr::killStatistics);
            for (uint32_t type = 0; block && type < 0x300; ++type)
            {
                const uint32_t killed = *reinterpret_cast<const uint32_t*>(block + 16 * type + 4);
                if (killed && killed < 10000000)
                {
                    d.all += killed;
                    if (const When of = family(type); of != Whens)
                    {
                        d.of[of - Wolves] += killed;
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            d.all = 0;
        }
    }

    size_t letters(uint32_t text, wchar_t* to, size_t room)
    {
        __try
        {
            const wchar_t* const* const t = cTextResources::instance()->text(text);
            const size_t n = t && t[0] && t[1] > t[0] ? static_cast<size_t>(t[1] - t[0]) : 0;
            if (n < room)
            {
                std::memcpy(to, t[0], n * sizeof(wchar_t));
                return n;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return 0;
    }

    std::wstring nameOf(const cCreature* hero)
    {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(hero) + 0x3C);
        wchar_t name[80];
        size_t n = id ? letters(id, name, std::size(name)) : 0;
        n = !n && id && id < 0x80000000u ? letters(id | 0x80000000u, name, std::size(name)) : n;
        while (n && name[n - 1] <= L' ')
        {
            --n;
        }
        return std::wstring(name, n);
    }

    // 12345 as they write it there.
    std::wstring number(uint32_t n)
    {
        static constexpr wchar_t kBetween[kLanguages] = {L',', L'.', L'.', L' ', L'.', L' ', L' ', L' ', L' ', L'.', L','};
        std::wstring s = std::to_wstring(n);
        for (size_t i = s.size() > 4 ? s.size() - 3 : 0; i > 0 && i < s.size(); i = i > 3 ? i - 3 : 0)
        {
            s.insert(i, 1, kBetween[g_language]);
        }
        return s;
    }

    When classOf(uint32_t type)
    {
        constexpr When kOf[] = {Whens, Seraphim, Gladiator, Mage, DarkElf, WoodElf, Vampiress, Vampiress, Dwarf, Daemon};
        return type < std::size(kOf) ? kOf[type] : Whens;
    }

    // The song for him: of what he is, of what he has done most, and never the same again while there is another.
    Talk* song(const Hero& hero, const Deeds& d, double now, uint32_t& count)
    {
        constexpr uint32_t kLeast[] = {12, 12, 12, 12, 8, 1, 5, 10};       // Wolves ... Robbers: with fewer it would be a joke on him
        std::vector<std::pair<Talk*, float>> choices;
        Talk* oldest = nullptr;
        float all = 0.0f;
        // Aloud there are only those about what he is: nobody could sing every name.
        const auto his = [&hero](const Talk& t) { return t.who == Bard && !t.file.empty() && t.when == classOf(hero.type); };
        const bool aloud = Voices::sings() && std::any_of(g_talks.begin(), g_talks.end(), his);
        for (Talk& t : g_talks)
        {
            if (t.who != Bard || (aloud ? !his(t) : !t.file.empty()))
            {
                continue;
            }
            float weight = 0.0f;
            if (t.when >= Wolves && t.when <= Robbers)
            {
                const float times = static_cast<float>(d.of[t.when - Wolves]) / static_cast<float>(kLeast[t.when - Wolves]);
                weight = times >= 1.0f ? 0.7f + 0.3f * std::min(std::log2(times), 5.0f) : 0.0f;
            }
            else
            {
                const bool young = d.all < 40 && hero.level < 8;
                weight = t.when == classOf(hero.type) ? 1.4f : t.when == Victories && d.all >= 250 ? 1.0f : t.when == Novice && young ? 2.5f : t.when == Rich && d.gold >= 50000 ? 1.0f : 0.0f;
            }
            if (weight <= 0.0f)
            {
                continue;
            }
            oldest = !oldest || t.said < oldest->said ? &t : oldest;
            if (now - t.said > kAgain)
            {
                choices.push_back({&t, weight});
                all += weight;
            }
        }
        Talk* chosen = oldest;
        float at = chance() * all;
        for (const auto& [t, weight] : choices)
        {
            if ((at -= weight) <= 0.0f)
            {
                chosen = t;
                break;
            }
        }
        count = !chosen ? 0 : chosen->when == Victories ? d.all : chosen->when >= Wolves && chosen->when <= Robbers ? d.of[chosen->when - Wolves] : 0;
        return chosen;
    }

    int tuneOf(uint8_t when)
    {
        switch (when)
        {
        case Goblins: case Robbers: case Novice: case Rich: case Dwarf: case Daemon: return 1;
        case Undead: case Spiders: case Demons: case DarkElf: case Vampiress: return 2;
        case Orcs: case Dragons: case Victories: case Gladiator: return 3;
        default: return 4;
        }
    }

    void put(std::wstring& s, const wchar_t* what, const std::wstring& with)
    {
        for (size_t at = s.find(what); at != std::wstring::npos; at = s.find(what, at + with.size()))
        {
            s.replace(at, std::wcslen(what), with);
        }
    }

    struct Singer
    {
        uint32_t who = 0;
        double asked = -1e9, sang = -1e9;
    };

    double lastsNow()
    {
        return g.song.empty() ? lasting(g.talk->lines[g.line].text) : !g.talk->times.empty() ? g.talk->times[g.line].second - g.talk->times[g.line].first : g.line ? kSecond : kFirst;
    }

    // A jester with nobody else speaking: he asks whom he sees coming to stop, and sings of who does.
    void jester(const std::vector<Voices::Somebody>& there, const Hero& hero, double now)
    {
        static std::vector<Singer> s_singers;
        const Voices::Somebody* beside = nullptr;
        float closest = kPasses;
        for (const Voices::Somebody& s : there)
        {
            const float away = s.trade == Jester && s.clear ? std::hypot(s.worldX - hero.x, 2.0f * (s.worldY - hero.y)) : kFar;
            if (away < closest)
            {
                closest = away;
                beside = &s;
            }
        }
        if (!beside || !g.song.empty())
        {
            return;
        }
        auto it = std::find_if(s_singers.begin(), s_singers.end(), [beside](const Singer& s) { return s.who == beside->who; });
        if (it == s_singers.end())
        {
            it = s_singers.insert(it, Singer{beside->who});
        }
        if (hero.still > kStops && closest < kListens && now - it->sang > kRests)
        {
            if (g.talk)
            {
                g.lasts = g.cut ? g.lasts : std::min(g.lasts, now - g.since + 0.2);     // he lets the others finish their word
                g.cut = true;
                return;
            }
            Deeds d;
            deeds(hero.of, d);
            uint32_t count = 0;
            Talk* const t = song(hero, d, now, count);
            const std::wstring name = nameOf(hero.of);
            it->sang = now;
            if (!t || (name.empty() && t->file.empty()))
            {
                return;
            }
            LOG("Voices: {} sings for moment {}, tune {}: {} won over in all, {} of these, {} gold", beside->who, t->when, tuneOf(t->when), d.all, count, d.gold);
            for (const Line& l : t->lines)
            {
                g.song.push_back(l.text);
                put(g.song.back(), L"{name}", name);
                put(g.song.back(), L"{n}", number(count));
            }
            t->said = now;
            g.talk = t;
            g.line = 0;
            g.one = g.other = beside->who;
            const bool aloud = !t->file.empty();
            g.began = now;
            g.since = now + (aloud ? t->times[0].first : kOpens);
            g.lasts = lastsNow();
            g.heard = now + (aloud ? t->whole + 1.0 : 20.0);
            if (aloud)
            {
                Harp::sing(t->file.c_str(), t->whole);
            }
            else
            {
                Harp::play(tuneOf(t->when));
            }
            return;
        }
        if (!g.talk && hero.still < 0.3 && closest < 0.9f * kPasses && now - it->asked > kAsks && now - it->sang > kAsks)
        {
            const auto t = std::find_if(g_talks.begin(), g_talks.end(), [](const Talk& o) { return o.who == Bard && o.when == Invites; });
            if (t != g_talks.end())
            {
                it->asked = now;
                g.talk = &*t;
                g.line = 0;
                g.one = g.other = beside->who;
                g.since = now;
                g.lasts = lasting(t->lines[0].text);
            }
        }
    }
}

bool Voices::wanted() { return Config::ui.voices || !GameFiles::chooses(); }

bool Voices::on() { return wanted() && g_read.load(std::memory_order_acquire) && !g_talks.empty(); }

bool Voices::sings() { return GameFiles::adds(Config::render.songs); }

void Voices::read()
{
    static std::atomic<bool> s_once{false};
    if (s_once.exchange(true))
    {
        return;
    }
    const std::string all = whole(DDrawRhi::Anc::path(L"frasi.txt", L"ANCARIA_FRASI"));
    const int language = std::clamp(Config::debug.voicesIn >= 0 ? Config::debug.voicesIn : Language::ofOurs(Language::code()), 0, kLanguages - 1);
    std::vector<Talk> talks;
    std::string_view rest = all, last;
    for (bool head = true; !rest.empty(); head = false)
    {
        const size_t end = rest.find('\n');
        std::string_view l = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
        std::vector<std::string_view> f;
        while (true)
        {
            const size_t bar = l.find('|');
            f.push_back(l.substr(0, bar));
            if (bar == std::string_view::npos)
            {
                break;
            }
            l.remove_prefix(bar + 1);
        }
        int who = -1, when = -1, turn = 1;
        const auto number = [](std::string_view s, int& out) { return std::from_chars(s.data(), s.data() + s.size(), out).ec == std::errc(); };
        if (head || f.size() != 4 + kLanguages || !number(f[1], who) || !number(f[2], when) || !number(f[3], turn) || who < 0 || who >= Trades || when < 0 || when >= Whens)
        {
            continue;
        }
        if (talks.empty() || f[0] != last)
        {
            Talk t;
            t.who = static_cast<uint8_t>(who);
            t.when = static_cast<uint8_t>(when);
            t.nth = static_cast<uint16_t>(std::count_if(talks.begin(), talks.end(), [&t](const Talk& o) { return o.who == t.who && o.when == t.when; }));
            talks.push_back(std::move(t));
            last = f[0];
        }
        std::wstring text = Letters::wide(std::string(f[4 + language]).c_str());
        while (!text.empty() && (text.back() == L'\r' || text.back() == L' '))
        {
            text.pop_back();
        }
        talks.back().lines.push_back({std::move(text), static_cast<uint8_t>(turn == 2 ? 2 : 1)});
    }
    std::erase_if(talks, [](const Talk& t) { return std::any_of(t.lines.begin(), t.lines.end(), [](const Line& l) { return l.text.empty(); }); });
    const size_t said = talks.size();
    if (!talks.empty())
    {
        songs(whole(DDrawRhi::Anc::path(L"canti\\canti.txt", L"ANCARIA_CANTI")), language, talks);
    }
    LOG("Voices: {} things to say, {} songs, language {}", said, talks.size() - said, language);
    g_talks = std::move(talks);
    g_language = language;
    g_read.store(true, std::memory_order_release);
}

void Voices::frame(const std::vector<Somebody>& there, const Sky& sky)
{
    if (!on())
    {
        return;
    }
    const double now = seconds(), passed = now - g.last;
    const Hero hero = heroNow(now, passed);
    if (g.last <= 0.0 || passed > 3.0)
    {
        g.talk = nullptr;                           // a game was loaded, or the menus were there
        g.song.clear();
        g.cut = false;
        g.next = now + 5.0 + 5.0 * chance();
    }
    g.last = now;
    const bool window = UiState::mode() != UiState::Mode::Game || UiState::cursorWindowShown();
    float alpha = 0.0f;
    if (hero.there && !window)
    {
        jester(there, hero, now);
    }
    if (now < g.heard)
    {
        // As far as he stands: whole beside him, gone where nobody would hear a harp in a town.
        const Somebody* const singer = g.song.empty() ? nullptr : find(there, g.one);
        g.singerX = singer ? singer->worldX : g.singerX;
        g.singerY = singer ? singer->worldY : g.singerY;
        const float away = std::hypot(g.singerX - hero.x, 2.0f * (g.singerY - hero.y));
        if (!window && hero.there)
        {
            Harp::heard(std::clamp(1.0f - (away - kListens) / (1.6f * kLeaves), 0.0f, 1.0f), 0.5f + std::clamp((g.singerX - hero.x) / 1500.0f, -0.22f, 0.22f));
        }
        if (!g.song.empty() && away > kLeaves && !g.cut)
        {
            g.cut = true;
            g.lasts = std::min(g.lasts, now - g.since + 0.2);
        }
    }
    if (g.talk)
    {
        const Line& line = g.talk->lines[g.line];
        const std::wstring& text = g.song.empty() ? line.text : g.song[g.line];
        const Somebody* const s = find(there, line.turn == 2 ? g.other : g.one);
        const double age = now - g.since;
        if ((!s || window) && !g.cut)
        {
            // Nobody is there to say it any more, or something else is to be read: it goes, and nobody answers.
            g.cut = true;
            g.lasts = std::min(g.lasts, age + 0.2);
        }
        if (age > g.lasts)
        {
            const bool over = g.cut || g.line + 1 >= g.talk->lines.size();
            if (over || age > g.lasts + 0.25)
            {
                g.next = now + (Config::debug.voices > 0.0f ? Config::debug.voices : 9.0 + 13.0 * chance());
                g.line = over ? 0 : g.line + 1;
                g.talk = over ? nullptr : g.talk;
                g.since = g.talk && !g.song.empty() && !g.talk->times.empty() ? g.began + g.talk->times[g.line].first : now;        // with his voice
                g.lasts = g.talk ? lastsNow() : 0.0;
                if (over && !g.song.empty())
                {
                    g.song.clear();
                    if (g.cut)
                    {
                        Harp::stop();
                    }
                }
                g.cut = false;
            }
        }
        else
        {
            const double t = std::min(std::clamp(age / kComes, 0.0, 1.0), std::clamp((g.lasts - age) / (g.cut ? 0.2 : kGoes), 0.0, 1.0));
            alpha = static_cast<float>(0.94 * t * t * (3.0 - 2.0 * t));
            std::scoped_lock lock(g_lock);
            if (g_shown.text != text)
            {
                g_shown.text = text;
                g_shown.sung = !g.song.empty();
                g_shown.serial = ++g_serial;
            }
            g_shown.x = s ? s->x : g_shown.x;
            g_shown.y = s ? s->y : g_shown.y;
            g_shown.alpha = alpha;
            g_shown.at = now;
            return;
        }
    }
    else if (now >= g.next && !window && hero.there && !there.empty())
    {
        begin(there, sky, hero, now);
    }
    std::scoped_lock lock(g_lock);
    g_shown.alpha = 0.0f;
}

bool Voices::pending()
{
    std::scoped_lock lock(g_lock);
    const double now = seconds();
    return fresh(g_shown, now) || fresh(g_called, now);
}

void Voices::call(const std::wstring& text, float x, float y, float alpha)
{
    std::scoped_lock lock(g_lock);
    if (g_called.text != text)
    {
        g_called.text = text;
        g_called.serial = ++g_serial;
    }
    g_called.x = x;
    g_called.y = y;
    g_called.alpha = 0.94f * alpha;
    g_called.at = seconds();
}

void Voices::names()
{
    g_names = seconds();
}

void Voices::drawRhi(nvrhi::ITexture* target)
{
    Shown s;
    {
        std::scoped_lock lock(g_lock);
        s = fresh(g_called, seconds()) ? g_called : g_shown;
    }
    const nvrhi::TextureDesc& frame = target->getDesc();
    const double now = seconds();
    if (s.alpha <= 0.0f || now - s.at > 0.3 || !frame.height)
    {
        return;
    }
    const float size = std::max(kLetters * static_cast<float>(frame.height), 14.0f);
    const bool anew = g_drawn != s.serial || g_drawnFor != frame.height;
    if (anew)
    {
        g_drawn = s.serial;
        g_drawnFor = frame.height;
        if (g_texture)
        {
            DDrawRhi::Context::forget(g_texture);
        }
        const Letters::Picture p = Letters::picture(broken(s.text, s.sung), s.sung ? 1.08f * size : size, 1.4f, s.sung ? 1.0f : 0.0f);
        g_texture = Letters::texture(p, "voice");
        g_room = p.room;
    }
    if (!g_texture)
    {
        return;
    }
    const nvrhi::TextureDesc& own = g_texture->getDesc();
    const float width = static_cast<float>(own.width), height = static_cast<float>(own.height), room = static_cast<float>(g_room);
    float left = s.x - 0.5f * width, top = s.y - height + room;
    // It stays in the picture, clear of its edges.
    left = std::clamp(left, 4.0f - room, std::max(static_cast<float>(frame.width) - width + room - 4.0f, 4.0f - room));
    top = std::max(top, 4.0f - room);
    // Its letters are made for whole pixels: once it stands still it slides onto them, and while its speaker walks it goes with them as they do.
    const float passed = static_cast<float>(std::clamp(now - g_frame, 0.0, 0.1));
    const bool still = !anew && std::fabs(left - g_wasX) + std::fabs(top - g_wasY) < 0.04f;
    const float toX = still || anew ? std::round(left) - left : 0.0f, toY = still || anew ? std::round(top) - top : 0.0f, part = anew ? 1.0f : std::min(6.0f * passed, 1.0f);
    g_offX += (toX - g_offX) * part;
    g_offY += (toY - g_offY) * part;
    g_wasX = left;
    g_wasY = top;
    g_frame = now;
    // It is said in the world: a page, the small map or the quests lie over it, not it over them.
    const float across = static_cast<float>(Resolution::width()) / static_cast<float>(frame.width), down = static_cast<float>(Resolution::height()) / static_cast<float>(frame.height);
    bool covered = now - g_names < 0.2;
    for (const float u : {0.1f, 0.5f, 0.9f})
    {
        for (const float v : {0.25f, 0.75f})
        {
            covered = covered || Panels::covers(static_cast<int>((left + u * width) * across), static_cast<int>((top + v * height) * down));
        }
    }
    g_free = anew ? covered ? 0.0f : 1.0f : std::clamp(g_free + (covered ? -7.0f : 7.0f) * passed, 0.0f, 1.0f);
    if (g_free <= 0.0f)
    {
        return;
    }
    // Direct3D 9's pixels have their middle at whole numbers.
    Letters::quad(target, g_texture, left + g_offX - 0.5f, top + g_offY - 0.5f, width, height, s.alpha * g_free);
}
