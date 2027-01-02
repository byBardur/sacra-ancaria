// The game saves by itself (autosave.h).
#include "game/autosave.h"
#include "controller/aim_assist.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "game/language.h"
#include "game/savegames.h"
#include "game/saving.h"
#include "log.h"
#include "sacred/object.h"
#include "settings/config/debug.h"
#include "settings/config/game.h"
#include "ui/note.h"
#include "ui/ui_state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kFirst = Savegames::kAuto, kLast = Savegames::kAutoLast;
    constexpr int kLanguages = 11;
    constexpr double kStill = 1.2;              // seconds the hero stands, with no enemy on the screen
    constexpr double kPatience = 120.0;         // so long it waits for that, then he needn't stand still
    constexpr double kLongest = 300.0;          // and so long for the enemies to go: where there are always some it never saved
    constexpr float kFrail = 0.35f;             // of his health: with less he may be about to fall, and a savegame of that is worth nothing
    constexpr double kLooks = 0.4;              // it doesn't look for enemies in every frame
    constexpr double kAgain = 20.0;             // seconds until the next of its numbers is tried, when one could not be written
    constexpr uint32_t kAll = (1u << (kLast - kFirst + 1)) - 1;
    constexpr uint64_t kRoom = 32ull << 20;     // bytes the disk must have free: a savegame has about three million

    constexpr const char* kTold[kLanguages] = {"Game saved", "Partita salvata", "Spiel gespeichert", "Partie sauvegardée", "Partida guardada", "Gra zapisana",
        "Játék elmentve", "Игра сохранена", "Hra uložena", "Jogo salvo", "セーブしました"};
    constexpr const char* kNot[kLanguages][2] = {
        {"The game could not be saved.", "Is the disk full?"},
        {"La partita non è stata salvata.", "Il disco è pieno?"},
        {"Das Spiel konnte nicht gespeichert werden.", "Ist die Festplatte voll?"},
        {"La partie n'a pas pu être sauvegardée.", "Le disque est-il plein ?"},
        {"No se ha podido guardar la partida.", "¿Está lleno el disco?"},
        {"Nie udało się zapisać gry.", "Czy dysk jest pełny?"},
        {"A játékot nem sikerült elmenteni.", "Megtelt a lemez?"},
        {"Не удалось сохранить игру.", "Диск заполнен?"},
        {"Hru se nepodařilo uložit.", "Není plný disk?"},
        {"Não foi possível salvar o jogo.", "O disco está cheio?"},
        {"セーブできませんでした。", "ディスクの空き容量を確認してください。"},
    };
    constexpr const char* kOldGone[kLanguages] = {"The old one is in the recycle bin.", "Quella vecchia è nel cestino.", "Der alte ist im Papierkorb.",
        "L'ancienne est dans la corbeille.", "La anterior está en la papelera de reciclaje.", "Stary jest w koszu.", "A régi a lomtárban van.",
        "Старое сохранение в корзине.", "Stará je v koši.", "O antigo está na lixeira.", "古いセーブはごみ箱にあります。"};
    constexpr float kStays = 6.0f;              // seconds that one can be read
    constexpr double kTries = 6.0;              // so long the game may be busy with another savegame before he is told that his was not made

    struct
    {
        const void* hero = nullptr;
        double last = 0.0;                      // the game was saved, or began
        double stood = 0.0;                     // since when the hero stands
        double looked = 0.0;
        float x = 0.0f, y = 0.0f;
        bool writing = false;                   // ours
        bool told = false;                      // that it could not be saved: once is enough
        uint32_t refused = 0;                   // a bit for each number that could not be written since this game began: something else holds the file, or it is read-only
        ULONGLONG began = 0;
        uint64_t asked = 0;                     // when, as the files have it
        const char* waits = nullptr;            // for a test
    } g;

    // Which of its numbers hold a savegame that is not its own (a bit each): looked up aside as a game begins, and with every savegame it makes.
    std::atomic<uint32_t> g_others{0};

    bool noneLeft() { return ((g.refused | g_others) & kAll) == kAll; }

    // What the player wants saved.
    struct
    {
        enum { Nothing, Wanted, Writing } state = Nothing;
        std::string name, shown;
        uint32_t instead = 0;
        const void* hero = nullptr;             // whose game it is
        double since = 0.0;
        uint64_t asked = 0;
    } g_own;

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    // One that is not there yet, or if ten heroes have theirs the oldest of all; 0: none of them can be written.
    uint32_t number()
    {
        uint32_t oldest = 0;
        uint64_t when = UINT64_MAX;
        for (uint32_t n = kFirst; n <= kLast; ++n)
        {
            if ((g.refused | g_others) & 1u << (n - kFirst))
            {
                continue;
            }
            WIN32_FILE_ATTRIBUTE_DATA data = {};
            if (!GetFileAttributesExA(Saving::file(n).c_str(), GetFileExInfoStandard, &data))
            {
                return n;
            }
            const uint64_t written = static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
            if (!oldest || written < when)
            {
                when = written;
                oldest = n;
            }
        }
        return oldest;
    }

    // The game begins its file anew: on a full disk the older savegame would be gone, too.
    bool room()
    {
        const std::string file = Saving::file(kFirst);
        const size_t end = file.find_last_of("\\/");
        ULARGE_INTEGER left = {};
        return !GetDiskFreeSpaceExA(end == std::string::npos ? nullptr : file.substr(0, end + 1).c_str(), &left, nullptr, nullptr) || left.QuadPart >= kRoom;
    }

    int language() { return std::clamp(Language::ofOurs(Language::code()), 0, kLanguages - 1); }

    // As the files have it.
    uint64_t clockNow()
    {
        FILETIME clock = {};
        GetSystemTimeAsFileTime(&clock);
        return static_cast<uint64_t>(clock.dwHighDateTime) << 32 | clock.dwLowDateTime;
    }

    void notSaved()
    {
        if (!g.told)
        {
            Note::show(kNot[language()][0], kNot[language()][1], kStays);       // his own would not be, either
        }
        g.told = true;
    }

    // The player's own. It gets a new number also when it takes the place of another: that one stays until the new one is there to its end, so a full disk or a
    // computer that goes out leaves him one of the two. True: it is being seen to.
    bool saveHis(const void* hero, double now)
    {
        if (g_own.state == g_own.Writing)
        {
            g_own.state = g_own.Nothing;
            const uint32_t n = Saving::number();
            const bool there = Savegames::written(n, g_own.asked);
            LOG("Savegame: number {} {}", n, there ? "is written" : "was not written");
            if (!there)
            {
                Note::show(kNot[language()][0], kNot[language()][1], kStays);
                return true;
            }
            const std::string name = g_own.shown;
            Note::show(kTold[language()], name.c_str(), 3.0f);
            if (g_own.instead && g_own.instead != n)
            {
                Savegames::eraseAside(g_own.instead, [name](bool gone) {
                    if (gone)
                    {
                        Note::show(kTold[language()], (name + (name.empty() ? "" : "  ") + kOldGone[language()]).c_str(), 4.0f);
                    }
                });
            }
            return true;
        }
        if (g_own.state != g_own.Wanted)
        {
            return false;
        }
        g_own.asked = clockNow();
        const bool his = hero == g_own.hero, fits = room();
        const char* const why = !his ? "it is another game now" : !fits ? "the disk is full" : Saving::ask(Saving::kFirstFree, g_own.name.c_str(), false, true);
        if (!why)
        {
            g_own.state = g_own.Writing;
        }
        else if (!his || !fits || now - g_own.since > kTries)
        {
            LOG("Savegame: not made: {}", why);
            g_own.state = g_own.Nothing;
            Note::show(kNot[language()][0], fits ? "" : kNot[language()][1], kStays);
        }
        return true;
    }
}

int AutoSave::minutes()
{
    return Config::game.autoSave < 0 ? (GameFiles::newAncaria() ? 10 : 0) : Config::game.autoSave;
}

void AutoSave::own(const std::string& name, const std::string& shown, uint32_t instead)
{
    cObjectManager* const objects = cObjectManager::instance();
    g_own.state = g_own.Wanted;
    g_own.name = name;
    g_own.shown = shown;
    g_own.instead = instead;
    g_own.hero = objects ? objects->hero() : nullptr;
    g_own.since = seconds();
}

void AutoSave::frame()
{
    const int every = minutes();
    cObjectManager* const objects = every > 0 || g_own.state ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    const double now = seconds();
    if (!hero)
    {
        g.hero = nullptr;
        g_own.state = g_own.Nothing;
        return;
    }
    if (hero != g.hero)
    {
        g = {};
        g.hero = hero;
        g.last = g.stood = now;
        if (every > 0)
        {
            LOG("Autosave: the next in {} minutes", every);
            Savegames::tidyAside(0, [](uint32_t others) { g_others = others; });
        }
    }
    if (Saving::busy())
    {
        g.last = now;           // the player's own count, too
        return;
    }
    if (!g.writing && saveHis(hero, now))
    {
        g.last = now;
        return;
    }
    if (every <= 0 && !g.writing)
    {
        return;
    }
    if (g.writing)
    {
        g.writing = false;
        g.last = now;           // the game writes between two frames: nobody saw it busy
        const uint32_t n = Saving::number();
        const bool there = Savegames::written(n, g.asked);
        LOG("Autosave: number {} {} after {} ms", n, there ? "is written" : "was not written", GetTickCount64() - g.began);
        if (there)
        {
            Note::show(kTold[language()]);
            Savegames::tidyAside(n, [](uint32_t others) { g_others = others; });
            return;
        }
        // The next one, soon: a file that a virus scanner holds for a moment is no reason to stop for the rest of the day.
        g.refused |= n >= kFirst && n <= kLast ? 1u << (n - kFirst) : kAll;
        g.last = now - 60.0 * every + kAgain;
        if (noneLeft())
        {
            LOG("Autosave: none could be written, there will be no more until a game is loaded");
            notSaved();
        }
        return;
    }
    if (noneLeft())
    {
        return;
    }
    if (std::abs(static_cast<float>(hero->x) - g.x) + std::abs(static_cast<float>(hero->y) - g.y) > 2.0f)
    {
        g.x = static_cast<float>(hero->x);
        g.y = static_cast<float>(hero->y);
        g.stood = now;
    }
    const double over = now - g.last - 60.0 * every;
    if (over < 0.0 || (over < kPatience && now - g.stood < kStill) || now - g.looked < kLooks)
    {
        return;
    }
    g.looked = now;
    // A paused game would run on behind its menu when it is saved (a player, 1/1/2027): it waits until he goes on.
    const char* waits = (Addr::getPauseState.address && *Addr::getPauseState()) || UiState::escapeMenu() ? "the game stands still" : Saving::refusal();
    AimAssist::Target enemy{};
    const bool frail = static_cast<float>(hero->health) < kFrail * static_cast<float>(hero->maxHealth);
    if (!waits && (over < kLongest || frail) && AimAssist::find(AimAssist::Kind::Enemy, 0.0f, 0.0f, 1.0e5f, 360.0f, enemy))
    {
        waits = "an enemy is there";
    }
    if (Config::debug.uiTrace && std::exchange(g.waits, waits) != waits)
    {
        LOG("Autosave: {} {}", waits ? waits : "now", enemy.id);
    }
    if (waits)
    {
        return;
    }
    if (!room())
    {
        LOG("Autosave: not now: the disk is full");
        g.last = now;
        notSaved();
        return;
    }
    const uint32_t n = number();
    g.began = GetTickCount64();
    g.asked = clockNow();
    if (const char* why = Saving::ask(n, Savegames::automaticName(language()), true))
    {
        LOG("Autosave: not now: {}", why);
        g.looked = now + 5.0;
        return;
    }
    g.writing = true;
}
