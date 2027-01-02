// The saddlebags of the hero's mounts (saddlebags.h).
#include "pch.h"
#include "game/saddlebags.h"
#include "engine/sacred_addr.h"
#include "fmt.h"
#include "game/happenings.h"
#include "game/language.h"
#include "game/script.h"
#include "game/shared_chest.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "render/sounds.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "sig.h"
#include "ui/note.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    using namespace Sacred;
    using W = cUI_Manager::Window;

    // A container (things.cpp), and what the window of the chest knows: which chest it is that stands open, and the container it shows (006ACB40).
    constexpr size_t kContainer = 0x1180, kCells = 0x18, kCell = 12, kColumnsAt = 0x115C, kRowsAt = 0x115E, kLeft = 0x1164, kTop = 0x1166;
    constexpr size_t kWindowChest = 0x154, kWindowShows = 0x158;
    constexpr int kFirstTop = 20, kEach = 32;           // lines of the game's screen: where the cells of the chest begin in its window, and how high one is
    constexpr int kAllCells = 256;                      // of a container; beyond them are other numbers of its own, up to its columns and rows
    constexpr int kDeepest = 18;                        // rows of 20 cells before those two
    constexpr int kSlack = 1;                           // metres more, before they close again: neither of the two stands quite still

    // A message to the game's windows (005C9A07, as a chest opens). What it doesn't say here is 0.
    struct Message
    {
        const void* vtable;
        uint32_t code, what, id, more[4], _20[2];
        char from[0x20], window[0x20];
        uint32_t text[3];                               // a text of the game's, empty
    };
    static_assert(offsetof(Message, from) == 0x28 && offsetof(Message, window) == 0x48 && offsetof(Message, text) == 0x68);
    constexpr uint32_t kOfTheChest = 0x23, kOpens = 1, kCloses = 2, kShow = 0x11, kByName = 5;

    Global<uint8_t*> g_containers{};
    uintptr_t g_message = 0;                            // its vtable
    Thiscall<void(uint32_t (*text)[3])> g_text{}, g_noText{};
    using Windows = void*(__cdecl*)();
    uintptr_t g_windows = 0;
    Thiscall<void(void* windows, Message* message, uint32_t, uint32_t)> g_send{};
    Thiscall<uint32_t(void* containers, uint32_t from, uint32_t to, uint32_t id, uint32_t who)> g_move{};       // a click with Shift
    Thiscall<uint32_t(uint8_t* container, uint32_t w, uint32_t h, uint16_t* cell, uint32_t byRows)> g_room{};
    Thiscall<uint32_t(uint8_t* container, uint32_t id, uint32_t)> g_take{};
    Thiscall<uint32_t(uint8_t* container, uint32_t cell, uint32_t id, uint32_t w, uint32_t h, uint32_t)> g_put{};

#define CHEST "8D 4C 24 7C E8 ?? ?? ?? ?? BB ?? ?? ?? ?? B8 01 00 00 00 89 5C 24 14 89 44 24 1C 89 74 24 20 89 7C 24 24"
    const Sig::Entry kSigs[] = {
        {"the containers, for bags", "64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 65", 9, Sig::Take::Abs32, &g_containers},     // 00AD4448
        {"a message's text", CHEST, 5, Sig::Take::Rel32, &g_text},                                  // 005C9A4F -> 00416780
        {"a message to the windows", CHEST, 10, Sig::Take::Abs32, &g_message},                      // 00890DD0
        {"the windows' messages", CHEST, 0x3E, Sig::Take::Rel32, &g_windows},                       // 00808E50
        {"a message is sent", CHEST, 0x45, Sig::Take::Rel32, &g_send},                              // 008092F0
        {"a message's text goes", CHEST, 0x5D, Sig::Take::Rel32, &g_noText},                        // 00416710
        {"from one container to another", "53 8B D9 8B 4C 24 08 55 56 66 83 F9 20 57 73 1A", 0, Sig::Take::Match, &g_move},         // 005DECC0
        {"a container's room, for bags", "8A 44 24 10 53 55 56 57 8B F9", 0, Sig::Take::Match, &g_room},                            // 005DABA0
        {"out of a container", "6A 01 53 8B CE E8 ?? ?? ?? ?? 8B 44 24 18 8B 4C 24 14 6A 01 55 57 53 50 E8", 6, Sig::Take::Rel32, &g_take},         // 005DEDE2 -> 005DA630
        {"into a container", "6A 01 53 8B CE E8 ?? ?? ?? ?? 8B 44 24 18 8B 4C 24 14 6A 01 55 57 53 50 E8", 25, Sig::Take::Rel32, &g_put},           // ... -> 005D9F00
    };
#undef CHEST

    struct
    {
        bool installed = false;
        int place = -1;                                 // whose are open
        int frames = 0;                                 // since they were opened
    } g;

    enum Text { NoMount, TooFar, TooSmall, SamePair, OnIt, NotEmpty, NoRoom, StayHis, kTexts };
    constexpr const char* kSays[11][kTexts] = {
        {"You have no mount to put them on.", "Your mount has to be within 4 metres of you.", "What is in the old ones doesn't fit into these.", "It carries a pair like this already.",
            "%1 carries them now: %2 slots.", "There is still something in them.", "There is no room for them in the backpack.",
            "They stay yours, with everything in them: your next mount will carry them."},
        {"Non hai una cavalcatura a cui metterle.", "La tua cavalcatura deve essere a non più di 4 metri da te.", "Quello che c'è nelle vecchie qui non ci sta.", "Ne porta già un paio come queste.",
            "Ora le porta %1: %2 caselle.", "Dentro c'è ancora qualcosa.", "Nello zaino non c'è posto per loro.",
            "Restano tue, con quello che c'è dentro: le porterà la prossima cavalcatura che avrai con te."},
        {"Du hast kein Reittier dafür.", "Dein Reittier darf höchstens 4 Meter entfernt sein.", "Was in den alten liegt, passt hier nicht hinein.", "Es trägt schon solche.",
            "%1 trägt sie jetzt: %2 Felder.", "Es liegt noch etwas darin.", "Im Rucksack ist kein Platz dafür.",
            "Sie bleiben dein, mit allem darin: Dein nächstes Reittier wird sie tragen."},
        {"Tu n'as pas de monture pour les porter.", "Ta monture doit être à 4 mètres de toi au plus.", "Le contenu des anciennes n'y tient pas.", "Elle en porte déjà de semblables.",
            "%1 les porte maintenant : %2 cases.", "Il y a encore quelque chose dedans.", "Pas de place pour elles dans le sac.",
            "Elles restent à toi, avec leur contenu : ta prochaine monture les portera."},
        {"No tienes montura a la que ponérselas.", "Tu montura debe estar a 4 metros de ti como mucho.", "Lo que hay en las viejas no cabe en estas.", "Ya lleva unas iguales.",
            "Ahora las lleva %1: %2 casillas.", "Todavía hay algo dentro.", "No hay sitio para ellas en la mochila.",
            "Siguen siendo tuyas, con todo lo que llevan: las cargará tu próxima montura."},
        {"Nie masz wierzchowca, który by je nosił.", "Twój wierzchowiec musi być najwyżej 4 metry od ciebie.", "Zawartość starych się tu nie zmieści.", "Takie już nosi.",
            "Nosi je teraz %1, pól: %2.", "Coś jeszcze w nich leży.", "W plecaku nie ma na nie miejsca.",
            "Zostają twoje, razem z zawartością: poniesie je twój następny wierzchowiec."},
        {"Nincs hátasod, amire feltehetnéd.", "A hátasod legfeljebb 4 méterre lehet tőled.", "Ami a régiben van, ebbe nem fér bele.", "Már visel egy ilyet.",
            "Most %1 viszi: %2 mező.", "Van még benne valami.", "Nincs neki hely a hátizsákban.",
            "A tieid maradnak, mindennel, ami bennük van: a következő hátasod viszi majd."},
        {"У тебя нет скакуна, чтобы их нести.", "Твой скакун должен быть не дальше 4 метров от тебя.", "Содержимое старых сюда не поместится.", "Он уже несёт такие же.",
            "Теперь их несёт %1, ячеек: %2.", "В них ещё что-то лежит.", "В рюкзаке нет для них места.",
            "Они остаются твоими вместе с содержимым: их понесёт твой следующий скакун."},
        {"Nemáš zvíře, které by je neslo.", "Tvé zvíře musí být nejvýš 4 metry od tebe.", "Obsah starých se sem nevejde.", "Takové už nese.", "Teď je nese %1, políček: %2.", "Ještě v nich něco je.",
            "V batohu pro ně není místo.",
            "Zůstávají tvoje i s obsahem: ponese je tvé příští zvíře."},
        {"Não tens montada para os levar.", "A tua montada tem de estar a 4 metros de ti, no máximo.", "O que está nos antigos não cabe nestes.", "Já leva uns iguais.",
            "Agora leva-os %1: %2 casas.", "Ainda há qualquer coisa lá dentro.", "Não há espaço para eles na mochila.",
            "Continuam teus, com tudo o que têm dentro: a tua próxima montada vai levá-los."},
        {"載せる乗騎がいない。", "乗騎が4メートル以内にいないと開けない。", "古い袋の中身が入りきらない。", "同じものをもう載せている。", "%1に載せた：%2マス。", "まだ何か入っている。", "バックパックに空きがない。",
            "中身ごとあなたのもの。次に連れる乗騎が運んでくれる。"},
    };
    const char* say(Text which) { return kSays[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10)][which]; }

    template <class T>
    T& at(uint8_t* p, size_t offset) { return *reinterpret_cast<T*>(p + offset); }

    // Where the things of the mount of that place lie: 2 to 16, and beyond the chest and what several players trade in one more.
    constexpr int numberOf(int place) { return place < 15 ? place + 2 : 28; }

    uint8_t* container(int number) { return *g_containers ? *g_containers + static_cast<size_t>(number) * kContainer : nullptr; }

    uint8_t* chestWindow() { return reinterpret_cast<uint8_t*>(UiState::window(W::chest)); }

    // How many rows are in use, and how many things lie there. Of the cells a thing lies on the first has its number, its width and its height; each of the others has the mark that it is taken,
    // no number, and the column and the row of the first (005D9BE0).
    int used(int place, int* things = nullptr)
    {
        uint8_t* const c = container(numberOf(place));
        const int columns = c ? at<uint16_t>(c, kColumnsAt) : 0, cells = std::min<int>(c ? columns * at<uint16_t>(c, kRowsAt) : 0, kAllCells);
        int rows = 0, count = 0;
        for (int i = 0; i < cells; ++i)
        {
            uint8_t* const cell = c + kCells + static_cast<size_t>(i) * kCell;
            if (cell[4] & 1)
            {
                count += at<uint32_t>(cell, 0) ? 1 : 0;
                rows = i / columns + 1;
            }
        }
        if (things)
        {
            *things = count;
        }
        return rows;
    }

    bool find(int place, Steeds::Steed& to)
    {
        for (Steeds::Steed& s : Steeds::all())
        {
            if (s.place == place)
            {
                to = std::move(s);
                return true;
            }
        }
        return false;
    }

    decltype(g_move)::Ptr g_origMove = nullptr;

    // What lies below the last of so many rows goes up where there is room for it. From 0.9.8.5 to 0.9.8.7 the rows in use were counted wrong (the row of a thing's first cell was taken for a
    // height): the saddlebags grew by themselves, past the window of the chest and past their own cells, and what was put in there was out of reach.
    void gather(int place, int fits)
    {
        uint8_t* const c = container(numberOf(place));
        cObjectManager* const objects = cObjectManager::instance();
        if (!c || !objects)
        {
            return;
        }
        struct Low
        {
            uint32_t id, w, h;
            int ends;
        };
        std::vector<Low> low;
        for (int i = 0; i < kDeepest * Saddlebags::kColumns; ++i)
        {
            uint8_t* const cell = c + kCells + static_cast<size_t>(i) * kCell;
            const uint32_t id = at<uint32_t>(cell, 0);
            const int ends = i / Saddlebags::kColumns + cell[6];
            if (id && (cell[4] & 1) && ends > fits && cell[5] - 1u < 8u && cell[6] - 1u < 8u)
            {
                if (const cObject* const o = objects->object(id); o && o->id == id)
                {
                    low.push_back({id, cell[5], cell[6], ends});
                }
            }
        }
        uint16_t& rows = at<uint16_t>(c, kRowsAt);
        at<uint16_t>(c, kColumnsAt) = Saddlebags::kColumns;
        const auto up = [&](const Low& t, int into) {
            uint16_t cell = 0;
            rows = static_cast<uint16_t>(into);
            if (!(g_room(c, t.w, t.h, &cell, 0) & 0xFF))
            {
                return false;
            }
            rows = kDeepest;
            g_take(c, t.id, 1);
            rows = static_cast<uint16_t>(into);
            g_put(c, cell, t.id, t.w, t.h, 1);
            return true;
        };
        for (const Low& t : low)
        {
            const char* where = "further up";
            if (!up(t, fits))
            {
                if (t.ends <= Saddlebags::kChestRows)
                {
                    continue;           // within reach where it is
                }
                if (!up(t, Saddlebags::kChestRows))
                {
                    const cCreature* const hero = objects->hero();
                    rows = kDeepest;
                    where = hero && (g_origMove(*g_containers, nullptr, static_cast<uint32_t>(numberOf(place)), hero->id, t.id, hero->id) & 0xFF) ? "in the backpack" : "where nobody reaches it";
                }
            }
            LOG("Saddlebags: {} of number {} ended in row {}, now it is {}", t.id, place, t.ends, where);
        }
        rows = Saddlebags::kChestRows;
        rows = static_cast<uint16_t>(std::max(fits, used(place)));
    }

    // As large as it is to be, or as what lies there needs, and its cells where the window of the chest has its last ones.
    void lay(const Steeds::Steed& s)
    {
        uint8_t* const c = container(numberOf(s.place));
        uint8_t* const chest = container(Saddlebags::kChest);
        gather(s.place, Saddlebags::rows(s.bags, s.rank));
        const int rows = at<uint16_t>(c, kRowsAt);
        at<uint16_t>(c, kLeft) = at<uint16_t>(chest, kLeft);
        at<uint16_t>(c, kTop) = static_cast<uint16_t>(kFirstTop + (Saddlebags::kChestRows - rows) * kEach);
    }

    void send(uint32_t code, uint32_t what, const char* window)
    {
        Message m{};
        m.vtable = reinterpret_cast<const void*>(g_message);
        m.code = code;
        m.what = what;
        std::strncpy(m.window, window, sizeof(m.window) - 1);
        g_text(&m.text);
        g_send(reinterpret_cast<Windows>(g_windows)(), &m, 0, 0);
        g_noText(&m.text);
    }

    // The window is the chest's again.
    void giveBack()
    {
        g.place = -1;
        if (uint8_t* const window = chestWindow())
        {
            at<uint8_t*>(window, kWindowShows) = container(Saddlebags::kChest);
        }
    }

    bool shows(int place)
    {
        uint8_t* const window = place >= 0 ? chestWindow() : nullptr;
        return window && at<uint8_t*>(window, kWindowShows) == container(numberOf(place)) && !at<uint32_t>(window, kWindowChest);
    }

    // The game names the chest by its number.
    uint32_t __fastcall hookMove(void* containers, void* edx, uint32_t from, uint32_t to, uint32_t id, uint32_t who)
    {
        if (shows(g.place))
        {
            const auto bags = static_cast<uint32_t>(numberOf(g.place));
            from = (from & 0xFFFF) == Saddlebags::kChest ? bags : from;
            to = (to & 0xFFFF) == Saddlebags::kChest ? bags : to;
        }
        else if (SharedChest::shown())
        {
            from = (from & 0xFFFF) == Saddlebags::kChest ? SharedChest::kContainer : from;
            to = (to & 0xFFFF) == Saddlebags::kChest ? SharedChest::kContainer : to;
        }
        const uint32_t went = g_origMove(containers, edx, from, to, id, who);
        if (!(went & 0xFF))
        {
            LOG("Saddlebags: {} doesn't go from container {} to {}", id, from & 0xFFFF, to & 0xFFFF);
        }
        return went;
    }

    bool within(const Steeds::Steed& s, int metres) { return !s.stable && (s.ridden || s.away <= metres); }

    void tell(const std::string& title, const std::string& text) { Note::show(title.c_str(), text.c_str(), 3.2f); }
    std::string called(const Steeds::Steed& s) { return Happenings::narrow(s.name.empty() ? s.kind : s.name); }
}

void Saddlebags::install()
{
    if (!GameScript::there() || Sig::resolve(kSigs) != 0)
    {
        LOG("Saddlebags: off");
        return;
    }
    Patch::begin();
    const bool ok = Patch::hook(g_origMove, g_move.address, &hookMove, "from one container to another");
    g.installed = Patch::commit() && ok;
    if (!g.installed)
    {
        LOG("Saddlebags: the game can't be told of them");
    }
}

int Saddlebags::things(int place)
{
    int count = 0;
    if (g.installed && place >= 0 && place < Steeds::kPlaces)
    {
        used(place, &count);
    }
    return count;
}

bool Saddlebags::inReach(int place)
{
    Steeds::Steed s;
    return find(place, s) && within(s, kReach);
}

uint8_t* Saddlebags::box(int place) { return g.installed && place >= 0 && place < Steeds::kPlaces ? container(numberOf(place)) : nullptr; }
int Saddlebags::number(int place) { return numberOf(place); }

bool Saddlebags::use(uint32_t thing, int grade)
{
    const std::string title = Happenings::narrow(Things::name(Things::Sacks + grade - 1));
    Steeds::Steed s;
    if (!g.installed || !Steeds::his(s))
    {
        tell(title, say(NoMount));
        return false;
    }
    if (!within(s, kReach))
    {
        tell(title, say(TooFar));
        return false;
    }
    if (s.bags == grade)
    {
        tell(title, say(SamePair));
        return false;
    }
    if (rows(grade, s.rank) < used(s.place))
    {
        gather(s.place, rows(grade, s.rank));           // closer together it may still fit
    }
    if (rows(grade, s.rank) < used(s.place))
    {
        lay(s);
        tell(title, say(TooSmall));
        return false;
    }
    Things::remove(thing);
    // The old ones have room where these lay.
    if (s.bags && !Things::give(Things::Sacks + s.bags - 1))
    {
        LOG("Saddlebags: there was no room for the old ones of grade {}", s.bags);
    }
    Steeds::carry(s.place, grade);
    s.bags = grade;
    lay(s);
    Sounds::play(7107, 1.0f, 0.7f);
    tell(title, Happenings::filled(say(OnIt), {called(s), std::to_string(cells(grade, s.rank))}));
    LOG("Saddlebags: number {} carries those of grade {}, {} rows", s.place, grade, rows(grade, s.rank));
    return true;
}

bool Saddlebags::takeOff(int place)
{
    Steeds::Steed s;
    if (!g.installed || !find(place, s) || !s.bags)
    {
        return false;
    }
    const std::string title = Happenings::narrow(Things::name(Things::Sacks + s.bags - 1));
    if (!inReach(place) || things(place))
    {
        tell(title, say(things(place) ? NotEmpty : TooFar));
        return false;
    }
    if (g.place == place)
    {
        close();
    }
    if (!Things::give(Things::Sacks + s.bags - 1))
    {
        tell(title, say(NoRoom));
        return false;
    }
    Steeds::carry(place, 0);
    LOG("Saddlebags: number {} carries none any more", place);
    return true;
}

void Saddlebags::wait(int grade)
{
    if (g.installed && grade > 0)
    {
        tell(Happenings::narrow(Things::name(Things::Sacks + grade - 1)), say(StayHis));
    }
}

void Saddlebags::passed(int place)
{
    Steeds::Steed s;
    if (g.installed && find(place, s) && s.bags)
    {
        tell(Happenings::narrow(Things::name(Things::Sacks + s.bags - 1)), Happenings::filled(say(OnIt), {called(s), std::to_string(cells(s.bags, s.rank))}));
    }
}

bool Saddlebags::open(int place)
{
    Steeds::Steed s;
    uint8_t* const window = chestWindow();
    if (!g.installed || !window || !container(kChest) || !find(place, s) || !s.bags)
    {
        return false;
    }
    if (!inReach(place))
    {
        tell(Happenings::narrow(Things::name(Things::Sacks + s.bags - 1)), say(TooFar));
        return false;
    }
    for (const W other : {W::merchant, W::blacksmith, W::master, W::trade, W::horse, W::cube, W::chest})
    {
        if (UiState::shown(other))
        {
            return false;
        }
    }
    lay(s);
    at<uint8_t*>(window, kWindowShows) = container(numberOf(place));
    at<uint32_t>(window, kWindowChest) = 0;
    g.place = place;
    g.frames = 0;
    send(kOfTheChest, kOpens, "UI_WND_CHEST");
    send(kShow, kByName, "UI_WND_INVENTORY");
    LOG("Saddlebags: those of number {} are open: {} rows, {} things", place, at<uint16_t>(container(numberOf(place)), kRowsAt), things(place));
    return true;
}

void Saddlebags::close()
{
    if (g.place >= 0)
    {
        if (shows(g.place) && UiState::window(W::chest)->visible())
        {
            send(kOfTheChest, kCloses, "UI_WND_CHEST");
        }
        giveBack();
    }
}

bool Saddlebags::showing() { return g.installed && shows(g.place); }

Saddlebags::Shown Saddlebags::shown()
{
    Shown s;
    if (showing())
    {
        s.place = g.place;
        s.container = numberOf(g.place);
        s.rows = at<uint16_t>(container(s.container), kRowsAt);
    }
    else if (SharedChest::shown())
    {
        s.container = SharedChest::kContainer;
    }
    return s;
}

void Saddlebags::frame()
{
    static bool s_given = false;
    if (Steeds::Steed s; g.installed && Config::debug.bags > 0 && !s_given && Steeds::his(s))
    {
        s_given = true;
        for (int grade = 1; grade <= Things::kGrades; ++grade)
        {
            if (Config::debug.bags == grade || Config::debug.bags > Things::kGrades)
            {
                LOG("Saddlebags: a pair of grade {} for a look at it: {}", grade, Things::give(Things::Sacks + grade - 1));
            }
        }
    }
    if (!g.installed || g.place < 0)
    {
        return;
    }
    cUI_Window2* const window = UiState::window(W::chest);
    // A chest stands open: that is what it shows, whatever we had there. The game has asked for it before anything of it is drawn.
    if (!window || !shows(g.place) || (++g.frames > 2 && !window->visible()))
    {
        giveBack();
    }
    else if (Steeds::Steed s; !find(g.place, s) || !within(s, kReach + kSlack))
    {
        close();            // he went away from it
    }
}
