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
#include "settings/config/game.h"
#include "ui/note.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kFirst = 901, kLast = 903;
    constexpr int kLanguages = 11;
    constexpr double kStill = 1.2;              // seconds the hero stands
    constexpr double kPatience = 180.0;         // so long it waits for that, then a quiet moment is enough
    constexpr double kLooks = 0.4;              // it doesn't look for enemies in every frame
    constexpr double kAgain = 20.0;             // seconds until the next of its numbers is tried, when one could not be written
    constexpr uint32_t kAll = (1u << (kLast - kFirst + 1)) - 1;
    constexpr uint64_t kRoom = 32ull << 20;     // bytes the disk must have free: a savegame has about three million

    // Its name in the list, in the letters of Windows-1252: the game's list has no others where that is not enough.
    constexpr const char* kNames[kLanguages] = {"Autosave", "Salvataggio automatico", "Automatisch gespeichert", "Sauvegarde automatique", "Guardado autom\xE1tico",
        "Autosave", "Autosave", "Autosave", "Autosave", "Salvamento autom\xE1tico", "Autosave"};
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
    constexpr float kStays = 6.0f;              // seconds that one can be read

    struct
    {
        const void* hero = nullptr;
        double last = 0.0;                      // the game was saved, or began
        double stood = 0.0;                     // since when the hero stands
        double looked = 0.0;
        float x = 0.0f, y = 0.0f;
        bool writing = false;                   // ours
        bool own = false;                       // the player's, from the page
        bool told = false;                      // that it could not be saved: once is enough
        uint32_t refused = 0;                   // a bit for each number that could not be written since this game began: something else holds the file, or it is read-only
        ULONGLONG began = 0;
        uint64_t asked = 0;                     // when, as the files have it
    } g;

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    // The one that is not there yet, or the oldest; 0: none of them could be written.
    uint32_t number()
    {
        uint32_t oldest = 0;
        uint64_t when = UINT64_MAX;
        for (uint32_t n = kFirst; n <= kLast; ++n)
        {
            if (g.refused & 1u << (n - kFirst))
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
}

int AutoSave::minutes()
{
    return Config::game.autoSave < 0 ? (GameFiles::newAncaria() ? 10 : 0) : Config::game.autoSave;
}

void AutoSave::own(bool asked)
{
    if (!asked)
    {
        Note::show(kNot[language()][0], "", kStays);
        return;
    }
    g.own = true;
    g.asked = clockNow();
}

void AutoSave::frame()
{
    const int every = minutes();
    cObjectManager* const objects = every > 0 || g.own ? cObjectManager::instance() : nullptr;
    const cCreature* const hero = objects ? objects->hero() : nullptr;
    const double now = seconds();
    if (!hero)
    {
        g.hero = nullptr;
        return;
    }
    if (hero != g.hero)
    {
        const bool own = g.own && !g.hero;      // without the automatic one nobody has looked at the hero before
        const uint64_t asked = g.asked;
        g = {};
        g.hero = hero;
        g.last = g.stood = now;
        g.own = own;
        g.asked = asked;
    }
    if (Saving::busy())
    {
        g.last = now;           // the player's own count, too
        return;
    }
    if (g.own)
    {
        g.own = false;
        g.last = now;
        const uint32_t n = Saving::number();
        const bool there = n == Saving::kFirstFree || Savegames::written(n, g.asked);
        LOG("Savegame: number {} {}", n, there ? "is written" : "was not written");
        if (!there)
        {
            Note::show(kNot[language()][0], kNot[language()][1], kStays);
        }
        return;
    }
    if (every <= 0)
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
            return;
        }
        // The next one, soon: a file that a virus scanner holds for a moment is no reason to stop for the rest of the day.
        g.refused |= n >= kFirst && n <= kLast ? 1u << (n - kFirst) : kAll;
        g.last = now - 60.0 * every + kAgain;
        if (g.refused == kAll)
        {
            LOG("Autosave: none could be written, there will be no more until a game is loaded");
            notSaved();
        }
        return;
    }
    if (g.refused == kAll)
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
    AimAssist::Target enemy;
    if (AimAssist::find(AimAssist::Kind::Enemy, 0.0f, 0.0f, 1.0e5f, 360.0f, enemy) || Saving::refusal())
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
    if (const char* why = Saving::ask(n, kNames[language()], true))
    {
        LOG("Autosave: not now: {}", why);
        g.looked = now + 5.0;
        return;
    }
    g.writing = true;
}
