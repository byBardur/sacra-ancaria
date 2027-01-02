#pragma once
#include <cstdint>

// The saddlebags of the hero's mounts ([Render] Steeds, game/steeds.h): a thing of five grades (game/things.h) that a click with the right button puts on the
// mount he has. How much goes into them is a matter of both, their grade and how rare the mount is.
//
// What lies in them lies in one of the containers the game keeps for its players: alone he needs but the first and the chest's, 17. So it is in the savegame as
// the chest's things are, and nothing of it is lost, whatever becomes of the mount or of the DLL. The game's window of the chest shows them, for as long as they
// are open.
namespace Saddlebags
{
    constexpr int kColumns = 20, kChest = 17, kChestRows = 10, kMostRows = 9, kReach = 4;      // the last one in metres

    void install();                             // in no Patch transaction
    void frame();                               // once a frame of the world, on its thread

    constexpr int rows(int grade, int rank)
    {
        const int r = 1 + grade + rank;
        return grade <= 0 ? 0 : r > kMostRows ? kMostRows : r;
    }
    constexpr int cells(int grade, int rank) { return rows(grade, rank) * kColumns; }

    // On the game's thread.
    bool use(uint32_t thing, int grade);        // a click with the right button on a pair in the backpack. True: the mount has them, and the thing is gone
    int things(int place);                      // how many lie in those of a mount (Steeds::Steed::place)
    bool inReach(int place);                    // near enough to reach into them: he sits on it, or stands no more than kReach away
    bool open(int place);
    void close();
    bool takeOff(int place);                    // into the backpack: only empty ones, and where there is room
    void wait(int grade);                       // he has sold who carried them: he is told that they stay his
    void passed(int place);                     // ... and here that another one has them now

    // What the window of the chest shows: a container's number, and how many rows it has. `place`: whose bags; -1: it is the chest.
    struct Shown
    {
        int container = kChest, rows = kChestRows, place = -1;
    };
    Shown shown();
    bool showing();                             // it shows saddlebags

    // For what an exported hero takes along (game/carryover.h): the container they lie in, null: there is none yet; and its number.
    uint8_t* box(int place);
    int number(int place);
}
