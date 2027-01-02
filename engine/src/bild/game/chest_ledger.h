#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// What lies in the chest that all heroes share (game/shared_chest.h), who put it there and who took it out, and the file of it beside the savegames. Nothing of the
// game is in here: tools/test/chest plays through all of it by itself.
//
// A player has many savegames and loads old ones, and every one of them remembers the chest as it was then. So the chest has a version that goes up with every
// change, a savegame knows the version it was written at and the one it came from, and each change says whose it was. When a savegame is loaded, what the same hero
// did after it is undone:
// what he took later lies in the chest again, what he put there later and still carries in this savegame is not in there a second time. What others did stays. Of
// whatever isn't clear there is rather one too many than one too few: a thing may come twice out of this, it is never lost.
namespace ChestLedger
{
    constexpr uint16_t kNoCell = 0xFFFF;    // it waits for a place

    using Key = std::string;                // what makes a thing what it is: of two with the same key one is as good as the other

    enum class How : uint8_t
    {
        Filed,      // the file has it, and it lies in his chest
        Carried,    // the file has it, but it doesn't lie there: in this savegame he carries it still
        Back,       // he took it out later on, so it lies there again; the file doesn't have it
        Found,      // it lay in the chest of his savegame, and the file has never heard of it
    };

    struct Lies                             // one that lies in the hero's chest
    {
        uint16_t cell = kNoCell;
        uint32_t id = 0;                    // the number of the object in his world; 0: it is none yet
        uint32_t was = 0;                   // Back: the number it has in that later savegame of his
        How how = How::Filed;
    };
    using Lot = std::map<Key, std::vector<Lies>>;

    struct Kind
    {
        std::string bytes;                  // one of them, as the game writes it into a savegame
        std::vector<uint16_t> cells;        // of each that is in the chest, where
    };

    struct Move
    {
        uint32_t version = 0;               // the chest's, with that change
        uint32_t save = 0;                  // the one his savegame has: the same, but for a change the file heard of late
        uint32_t who = 0;
        uint32_t id = 0;                    // the number of the object in the world of who did it
        bool in = false;                    // put in, or taken out
        bool found = false;                 // nobody put it there, as far as anyone knows: it came with a savegame (How::Found)
        Key key;
    };

    struct Book
    {
        uint32_t version = 0;
        std::map<Key, Kind> kinds;          // also those of which there is none any more, for as long as a move tells of them
        std::vector<Move> moves;            // the oldest first

        int count(const Key& key) const;
        int count() const;                  // of all things in the chest
    };

    // The savegame is written first and the file after it. If the computer went out in between, or the disk was full, the file has never heard of that change: what he
    // put in with it is told now, as the chest's version `now`, out of the savegame (`there`, in its chest; `made`, the bytes of each kind of it; `waited`: not all
    // of it had found room there). True: there was something, the file is to be stored. What he took out with it stays: better one too many.
    bool hear(Book& book, uint32_t now, uint32_t who, uint32_t version, uint32_t base, const Lot& there, bool waited, const std::map<Key, std::string>& made);

    // What is to lie in the chest of the hero `who`, whose savegame of that version, which came from `base`, has just been loaded, with `there` in its chest. `has`:
    // the numbers of all such things he has in this savegame, but not in that chest. In what comes back an id is that of one that lies there already (or that he
    // carries), and a cell where it is to be; one without an id is to be made of the bytes of its kind.
    using Has = std::function<std::vector<uint32_t>(const Key&)>;
    Lot comes(const Book& book, uint32_t who, uint32_t version, uint32_t base, const Lot& there, const Has& has);

    // The file has had that version. If it doesn't know the one somebody came from, it isn't the one he came with: it was lost since, or an older copy is in its
    // place. Then comes() has to say anew how what has lain in his chest since he came stands to it, before anything is told it.
    bool knows(const Book& book, uint32_t version);
    Lot stayed(const Lot& before, const Lot& now);      // what lies there now and did before

    // The hero saves his game at that version: `before` is what comes() said, each with the number it got since, or what lay there when he last saved; `now` is what
    // lies there, and what still waits for a place without a number. `made`: the bytes of each kind in `now`. If things only changed their places, the version stays.
    void change(Book& book, uint32_t version, uint32_t who, const Lot& before, const Lot& now, const std::map<Key, std::string>& made);
    // Nothing has come, gone or changed its place since `before`, so there is nothing to tell the file.
    bool same(const Lot& before, const Lot& now);

    std::string write(const Book& book);
    enum class Read : uint8_t
    {
        Whole,
        Older,          // the file is damaged or gone, this is one of its copies
        Nothing,        // there is none
        Damaged,        // and so are all its copies
        Newer,          // a later Ancaria has written it: hands off
        Busy,           // it is there, and something else keeps it: later
    };
    Read read(std::string_view bytes, Book& book);      // Whole, Damaged or Newer

    // The file (path + ".dat") and its copies: the one before the last change, and for each of the last days on which there was any, what the day began with.
    Read load(const std::string& path, Book& book);
    bool store(const std::string& path, const Book& book);      // false: nothing has changed there
}
