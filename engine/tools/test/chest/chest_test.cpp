// The book of the chest all heroes share (src/bild/game/chest_ledger.h) without the game: heroes who find, carry, put in and take out things, save, load old
// savegames, and everything that can go wrong in between. Run chest_test.exe, exit code 0 = passed; `chest_test 1 50000` plays those games, `chest_test 77` the
// one of that number and tells all of it. Most of them on a disk that is only thought of, every fiftieth on the real one.
//
// What is looked at: nothing is ever lost. Whatever somebody has found in the history that his newest savegame goes back to, and nobody has used up, is either
// with one of them or in the chest. And as long as nobody loads an old savegame and nothing breaks, there isn't one too many either.
#include "game/chest_ledger.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <utility>

using namespace ChestLedger;

namespace
{
    int failures = 0;
    bool loud = false;

#define TELL(...) do { if (loud) { std::printf(__VA_ARGS__); std::printf("\n"); } } while (false)

    void fail(const std::string& what)
    {
        if (++failures <= 20)
        {
            std::printf("FAILED: %s\n", what.c_str());
        }
    }

    using Counts = std::map<Key, int>;

    struct Save                                 // a file GAMEnn.PAK
    {
        std::map<uint32_t, Key> carried;
        std::map<uint32_t, std::pair<Key, uint16_t>> chest;
        uint32_t version = 0, base = 0, who = 0, time = 0;
        bool waited = false;
        Counts found, used;                     // by this hero, up to here
    };

    struct Rules
    {
        int heroes = 1, kinds = 0;              // kinds 0: every thing is the only one of its kind
        bool back = false;                      // old savegames are loaded
        bool breaks = false;                    // the computer goes out, the disk is full, as often as it likes
        bool harms = false;                     // the file is damaged or gone, once in a game
        bool two = false;                       // two games run at once
        int room = 14;                          // cells in the chest
    };

    struct Session                              // a game that runs: what game/shared_chest.cpp does
    {
        bool on = false;
        int hero = 0;
        Save world;
        Lot lot;                                // what comes() said
        uint32_t base = 0;
        Book began;                             // the file as he came: the bytes of what still waits for a place
    };

    struct Table
    {
        Rules rules;
        std::mt19937 dice;
        std::string path;                       // empty: the disk below
        std::map<std::string, std::string> disk;
        uint32_t clock = 1000, serial = 0;
        std::vector<std::vector<Save>> saves;   // of each hero, his slots
        std::vector<int> newest;                // the slot written last, -1: none
        Session games[2];
        bool dirty = false;                     // something has broken: now there may be one too many
        bool harmed = false;                    // the file itself
        Counts everFound;

        int roll(int n) { return static_cast<int>(dice() % static_cast<unsigned>(n)); }
    };

    std::string bytesOf(const Key& key) { return "<" + key + ">"; }

    Read fetch(Table& t, Book& book)
    {
        if (!t.path.empty())
        {
            return load(t.path, book);
        }
        book = {};
        for (const char* name : {"dat", "prev", "day"})
        {
            if (t.disk.contains(name) && read(t.disk[name], book) == Read::Whole)
            {
                return std::strcmp(name, "dat") == 0 ? Read::Whole : Read::Older;
            }
        }
        return t.disk.empty() ? Read::Nothing : Read::Damaged;
    }

    bool keep(Table& t, const Book& book)
    {
        if (!t.path.empty())
        {
            return store(t.path, book);
        }
        Book was;
        if (t.disk.contains("dat") && read(t.disk["dat"], was) == Read::Whole)
        {
            t.disk["prev"] = t.disk["dat"];
            t.disk.emplace("day", t.disk["dat"]);
        }
        t.disk["dat"] = write(book);
        return true;
    }

    uint32_t freeId(Table& t, const Save& w)
    {
        // Few numbers, so that one that is free again soon belongs to another thing.
        for (;;)
        {
            const uint32_t id = 17 + static_cast<uint32_t>(t.roll(60));
            if (!w.carried.contains(id) && !w.chest.contains(id))
            {
                return id;
            }
        }
    }

    uint16_t freeCell(const Table& t, const Save& w, uint16_t wanted)
    {
        std::set<uint16_t> taken;
        for (const auto& [id, one] : w.chest)
        {
            taken.insert(one.second);
        }
        if (wanted < t.rules.room && !taken.contains(wanted))
        {
            return wanted;
        }
        for (uint16_t c = 0; c < t.rules.room; ++c)
        {
            if (!taken.contains(c))
            {
                return c;
            }
        }
        return kNoCell;
    }

    Lot lying(const Save& w)
    {
        Lot lot;
        for (const auto& [id, one] : w.chest)
        {
            lot[one.first].push_back({one.second, id});
        }
        return lot;
    }

    Has carriedBy(const Save& w)
    {
        return [&w](const Key& key) {
            std::vector<uint32_t> ids;
            for (const auto& [id, k] : w.carried)
            {
                if (k == key)
                {
                    ids.push_back(id);
                }
            }
            return ids;
        };
    }

    std::map<Key, std::string> madeOf(const Lot& lot)
    {
        std::map<Key, std::string> made;
        for (const auto& [key, lies] : lot)
        {
            made[key] = bytesOf(key);
        }
        return made;
    }

    // Things that wait get a place if there is one now.
    void settle(Table& t, Session& s)
    {
        for (auto& [key, lies] : s.lot)
        {
            for (Lies& l : lies)
            {
                if (l.id || l.how == How::Carried)
                {
                    continue;
                }
                const uint16_t cell = freeCell(t, s.world, l.cell);
                if (cell == kNoCell)
                {
                    continue;
                }
                const auto kind = s.began.kinds.find(key);
                if (kind == s.began.kinds.end() || kind->second.bytes != bytesOf(key))
                {
                    fail("no bytes to make a thing of: " + key);
                    continue;
                }
                l.id = freeId(t, s.world);
                s.world.chest[l.id] = {key, cell};
            }
        }
    }

    void enter(Table& t, Session& s, int hero, const Save& saved)
    {
        const Save from = saved;
        s = {};
        s.on = true;
        s.hero = hero;
        s.world = from;
        Book book;
        const Read how = fetch(t, book);
        if (how == Read::Newer || (how == Read::Damaged && !t.dirty))
        {
            fail("the file can't be read");
        }
        if (hear(book, std::max(book.version + 1, t.clock), from.who, from.version, from.base, lying(from), from.waited, madeOf(lying(from))))
        {
            TELL("  the file hears of his change of %u", from.version);
            keep(t, book);
        }
        s.lot = comes(book, from.who, from.version, from.base, lying(from), carriedBy(s.world));
        s.base = book.version;
        s.began = book;
        // What nobody speaks of any more is gone; the rest goes to its place.
        std::set<uint32_t> spoken;
        for (const auto& [key, lies] : s.lot)
        {
            for (const Lies& l : lies)
            {
                if (l.id && l.how != How::Carried)
                {
                    if (!spoken.insert(l.id).second || !s.world.chest.contains(l.id))
                    {
                        fail("one object for two things, or none");
                    }
                }
            }
        }
        std::erase_if(s.world.chest, [&](const auto& o) { return !spoken.contains(o.first); });
        // If there isn't room for all, what the file doesn't have comes first: the savegame will be the only one to tell of it until the file is written. The rest
        // is as safe in the file, and waits.
        const auto old = std::exchange(s.world.chest, {});
        for (const bool filed : {false, true})
        {
            for (auto& [key, lies] : s.lot)
            {
                for (Lies& l : lies)
                {
                    if (l.how == How::Carried || (l.how == How::Filed) != filed)
                    {
                        continue;
                    }
                    const uint16_t cell = freeCell(t, s.world, l.cell);
                    if (cell == kNoCell)
                    {
                        l.id = 0;
                        continue;
                    }
                    if (!l.id)
                    {
                        const auto kind = book.kinds.find(key);
                        if (kind == book.kinds.end() || kind->second.bytes != bytesOf(key))
                        {
                            fail("no bytes to make a thing of: " + key);
                            continue;
                        }
                        do
                        {
                            l.id = freeId(t, s.world);
                        } while (old.contains(l.id));
                    }
                    s.world.chest[l.id] = {key, cell};
                }
            }
        }
        settle(t, s);
        TELL("  hero %d comes, savegame of %u, file of %u: %d in the chest", hero, from.version, book.version, static_cast<int>(s.world.chest.size()));
    }

    Lot present(const Session& s)
    {
        Lot now = lying(s.world);
        for (const auto& [key, lies] : s.lot)
        {
            for (const Lies& l : lies)
            {
                if (!l.id && l.how != How::Carried)
                {
                    now[key].push_back({kNoCell, 0});
                }
            }
        }
        return now;
    }

    // Saves the game. `breaks`: 0 nothing, 1 the savegame can't be written, 2 the file of the chest can't, 3 the computer goes out between the two.
    void save(Table& t, Session& s, int slot, int breaks)
    {
        Book book;
        fetch(t, book);
        if (!knows(book, s.base))
        {
            TELL("  the file isn't the one he came with");
            s.lot = comes(book, s.world.who, s.base, s.base, stayed(s.lot, lying(s.world)), carriedBy(s.world));
            for (auto& [key, kind] : book.kinds)
            {
                s.began.kinds.emplace(key, kind);
            }
        }
        const Lot now = present(s);
        const bool news = !same(s.lot, now);
        const uint32_t version = news ? std::max(book.version + 1, t.clock) : s.base;
        Save& file = t.saves[static_cast<size_t>(s.hero)][static_cast<size_t>(slot)];
        if (breaks == 1)
        {
            TELL("  the savegame can't be written");
            t.dirty = true;
            return;
        }
        s.world.version = version;
        s.world.base = s.base;
        s.world.waited = std::ranges::any_of(now, [](const auto& l) { return std::ranges::any_of(l.second, [](const Lies& one) { return !one.id; }); });
        s.world.time = t.clock;
        file = s.world;
        t.newest[static_cast<size_t>(s.hero)] = slot;
        TELL("  hero %d saves in %d, version %u, %d in the chest%s", s.hero, slot, version, static_cast<int>(s.world.chest.size()), news ? "" : ", no news");
        if (!news)
        {
            return;
        }
        if (breaks == 2 || breaks == 3)
        {
            TELL("  the file can't be written");
            t.dirty = true;
            s.on = breaks != 3 && s.on;
            return;
        }
        const std::map<Key, std::string> made = madeOf(now);
        const bool others = book.version != s.base;
        change(book, version, s.world.who, s.lot, now, made);
        if (!keep(t, book))
        {
            fail("the file can't be stored");
        }
        s.lot = now;
        s.base = book.version;
        if (others)
        {
            // Another game has written there meanwhile, or it is an older copy: from now on he has before him what the file has.
            const Save world = s.world;
            enter(t, s, s.hero, world);
        }
        if (loud)
        {
            std::string told;
            for (const Move& m : book.moves)
            {
                told += " " + std::to_string(m.version) + (m.in ? m.found ? "?" : "+" : "-") + m.key + "/" + std::to_string(m.who) + "." + std::to_string(m.id);
            }
            TELL("    %s", told.c_str());
        }
    }

    // All there is of each kind: with each hero as he was last saved, in the file, and what only a savegame's chest knows of.
    Counts all(Table& t)
    {
        Counts n;
        Book book;
        fetch(t, book);
        for (const auto& [key, kind] : book.kinds)
        {
            n[key] += static_cast<int>(kind.cells.size());
        }
        for (size_t h = 0; h < t.saves.size(); ++h)
        {
            if (t.newest[h] < 0)
            {
                continue;
            }
            const Save& s = t.saves[h][static_cast<size_t>(t.newest[h])];
            for (const auto& [id, key] : s.carried)
            {
                ++n[key];
            }
            Book told = book;                   // what it will have heard when he comes
            hear(told, std::max(book.version + 1, t.clock), s.who, s.version, s.base, lying(s), s.waited, madeOf(lying(s)));
            for (const auto& [key, kind] : told.kinds)
            {
                n[key] += told.count(key) - book.count(key);
            }
            for (const auto& [key, lies] : comes(told, s.who, s.version, s.base, lying(s), carriedBy(s)))
            {
                n[key] += static_cast<int>(std::count_if(lies.begin(), lies.end(), [](const Lies& l) { return l.how == How::Found; }));
            }
        }
        return n;
    }

    void check(Table& t, int step, int game)
    {
        const Counts have = all(t);
        Counts must;
        for (size_t h = 0; h < t.saves.size(); ++h)
        {
            if (t.newest[h] >= 0)
            {
                const Save& s = t.saves[h][static_cast<size_t>(t.newest[h])];
                for (const auto& [key, n] : s.found) must[key] += n;
                for (const auto& [key, n] : s.used) must[key] -= n;
            }
        }
        for (const auto& [key, n] : must)
        {
            const auto at = have.find(key);
            const int is = at == have.end() ? 0 : at->second;
            if (is < n)
            {
                Book book;
                fetch(t, book);
                TELL("  %s: %d in the file of %u", key.c_str(), book.count(key), book.version);
                for (size_t h = 0; loud && h < t.saves.size(); ++h)
                {
                    if (t.newest[h] >= 0)
                    {
                        const Save& s = t.saves[h][static_cast<size_t>(t.newest[h])];
                        int with = 0, in = 0;
                        for (const auto& [id, k] : s.carried) with += k == key;
                        for (const auto& [id, one] : s.chest) in += one.first == key;
                        TELL("  hero %zu, savegame %d of %u from %u: carries %d, %d in its chest; found %d, used up %d", h, t.newest[h], s.version, s.base, with, in,
                            s.found.contains(key) ? s.found.at(key) : 0, s.used.contains(key) ? s.used.at(key) : 0);
                    }
                }
                fail("game " + std::to_string(game) + ", step " + std::to_string(step) + ": " + key + " is lost, " + std::to_string(is) + " of " + std::to_string(n));
            }
        }
        if (!t.dirty && !t.rules.two && (!t.rules.back || t.rules.heroes == 1))
        {
            for (const auto& [key, n] : have)
            {
                const int most = t.rules.back ? t.everFound[key] : must[key];
                if (n > most)
                {
                    fail("game " + std::to_string(game) + ", step " + std::to_string(step) + ": " + key + " is there " + std::to_string(n) + " times, not " + std::to_string(most));
                }
            }
        }
    }

    void play(const Rules& rules, int game, const std::string& folder)
    {
        Table t;
        t.rules = rules;
        t.dice.seed(static_cast<unsigned>(game));
        if (game % 50 == 0)
        {
            t.path = folder + "\\SharedChest";
            for (const auto& f : std::filesystem::directory_iterator(folder))
            {
                std::filesystem::remove(f.path());
            }
        }
        t.saves.assign(static_cast<size_t>(rules.heroes), std::vector<Save>(4));
        t.newest.assign(static_cast<size_t>(rules.heroes), -1);
        TELL("game %d: %d heroes, %d kinds, back %d, breaks %d, harms %d, two %d", game, rules.heroes, rules.kinds, rules.back, rules.breaks, rules.harms, rules.two);
        for (int step = 0; step < 220 && failures < 20; ++step)
        {
            ++t.clock;
            Session& s = t.games[rules.two ? t.roll(2) : 0];
            if (!s.on)
            {
                const int hero = t.roll(rules.heroes);
                if (rules.two && t.games[&s == &t.games[0] ? 1 : 0].on && t.games[&s == &t.games[0] ? 1 : 0].hero == hero)
                {
                    continue;                           // the same hero in two games at once: that is two histories of his
                }
                const auto& slots = t.saves[static_cast<size_t>(hero)];
                const int last = t.newest[static_cast<size_t>(hero)];
                if (last < 0)
                {
                    Save fresh;
                    fresh.who = 100 + static_cast<uint32_t>(hero);
                    enter(t, s, hero, fresh);
                    continue;
                }
                int slot = rules.back && t.roll(3) == 0 ? t.roll(4) : last;
                slot = slots[static_cast<size_t>(slot)].time ? slot : last;
                enter(t, s, hero, slots[static_cast<size_t>(slot)]);
                continue;
            }
            const auto any = [&](auto& map) {
                auto at = map.begin();
                std::advance(at, t.roll(static_cast<int>(map.size())));
                return at;
            };
            const int what = t.roll(100);
            if (what < 22)                              // he finds something
            {
                if (s.world.carried.size() > 12)
                {
                    continue;
                }
                const Key key = rules.kinds ? "kind" + std::to_string(t.roll(rules.kinds)) : "one" + std::to_string(++t.serial);
                const uint32_t id = freeId(t, s.world);
                s.world.carried[id] = key;
                ++s.world.found[key];
                ++t.everFound[key];
                TELL("  finds %s, %u", key.c_str(), id);
            }
            else if (what < 42 && !s.world.carried.empty())     // puts it in
            {
                const uint16_t cell = freeCell(t, s.world, static_cast<uint16_t>(t.roll(t.rules.room)));
                if (cell != kNoCell)
                {
                    const auto at = any(s.world.carried);
                    TELL("  puts in %s, %u", at->second.c_str(), at->first);
                    s.world.chest[at->first] = {at->second, cell};
                    s.world.carried.erase(at);
                }
            }
            else if (what < 60 && !s.world.chest.empty())       // takes one
            {
                const auto at = any(s.world.chest);
                TELL("  takes %s, %u", at->second.first.c_str(), at->first);
                s.world.carried[at->first] = at->second.first;
                s.world.chest.erase(at);
                if (t.roll(2))
                {
                    settle(t, s);
                }
            }
            else if (what < 64 && !s.world.chest.empty())       // tidies up
            {
                const auto at = any(s.world.chest);
                const uint16_t cell = freeCell(t, s.world, static_cast<uint16_t>(t.roll(t.rules.room)));
                at->second.second = cell == kNoCell ? at->second.second : cell;
            }
            else if (what < 69 && !s.world.carried.empty())     // drinks it
            {
                const auto at = any(s.world.carried);
                TELL("  uses up %s, %u", at->second.c_str(), at->first);
                ++s.world.used[at->second];
                s.world.carried.erase(at);
            }
            else if (what < 88)
            {
                const int breaks = rules.breaks && t.roll(5) == 0 ? 1 + t.roll(3) : 0;
                save(t, s, rules.back ? t.roll(4) : std::max(0, t.newest[static_cast<size_t>(s.hero)]), breaks);
                check(t, step, game);
            }
            else if (what < 97)                         // he dies, or leaves without saving
            {
                TELL("  leaves");
                s.on = false;
            }
            else if (rules.harms && !t.harmed)          // the file is damaged, or gone, or an older one
            {
                t.harmed = true;
                // All of it is never gone where old savegames are loaded: what somebody had taken after one of those, nobody could tell any more.
                int how = t.roll(4);
                how = how == 1 && rules.back ? 0 : how;
                t.dirty = true;
                TELL("  the file: %d", how);
                if (t.path.empty())
                {
                    std::string& file = t.disk["dat"];
                    if (how == 1) t.disk.clear();
                    else if (how == 0 || file.size() < 9) t.disk.erase("dat");
                    else if (how == 2) file.resize(file.size() / 2);
                    else file[file.size() / 3] = static_cast<char>(file[file.size() / 3] ^ 0x15);
                }
                else if (how == 0)
                {
                    std::error_code none;
                    std::filesystem::remove(t.path + ".dat", none);
                }
                else if (how == 1)
                {
                    for (const auto& f : std::filesystem::directory_iterator(folder))
                    {
                        std::filesystem::remove(f.path());
                    }
                }
                else if (std::filesystem::exists(t.path + ".dat") && std::filesystem::file_size(t.path + ".dat") > 8)
                {
                    const auto size = std::filesystem::file_size(t.path + ".dat");
                    if (how == 2)
                    {
                        std::filesystem::resize_file(t.path + ".dat", size / 2);
                    }
                    else
                    {
                        std::fstream f(t.path + ".dat", std::ios::in | std::ios::out | std::ios::binary);
                        f.seekp(static_cast<std::streamoff>(size / 3));
                        f.put('?');
                    }
                }
                check(t, step, game);
            }
        }
    }

    // --- Cases one can name.

    void expect(bool good, const char* what)
    {
        if (!good)
        {
            fail(what);
        }
    }

    int here(const Lot& lot, const Key& key)
    {
        const auto at = lot.find(key);
        return at == lot.end() ? 0 : static_cast<int>(std::count_if(at->second.begin(), at->second.end(), [](const Lies& l) { return l.how != How::Carried; }));
    }

    void cases()
    {
        const Has nobody = [](const Key&) { return std::vector<uint32_t>(); };
        const auto fifty = [](const Key& which) { return [which](const Key& key) { return key == which ? std::vector<uint32_t>{50} : std::vector<uint32_t>(); }; };
        const std::map<Key, std::string> made = {{"sword", "S"}, {"ring", "R"}, {"ring2", "R2"}};
        {
            // One puts a sword in, another takes it.
            Book b;
            change(b, 10, 1, {}, {{"sword", {{3, 50}}}}, made);
            expect(b.count("sword") == 1 && b.version == 10 && b.moves.size() == 1, "a sword in the chest");
            const Lot second = comes(b, 2, 0, 0, {}, nobody);
            expect(here(second, "sword") == 1 && second.at("sword")[0].cell == 3 && !second.at("sword")[0].id, "the sword comes to the second hero");
            Lot his = second;
            his["sword"][0].id = 7;
            change(b, 11, 2, his, {}, made);
            expect(b.count() == 0, "the second has taken it");
            // The first loads the game in which he still had it: it isn't in the chest; loads the one in which it lay there: it is gone, the other has it.
            expect(here(comes(b, 1, 0, 0, {}, fifty("sword")), "sword") == 0, "what another took is not there");
            expect(here(comes(b, 1, 10, 10, {{"sword", {{3, 50}}}}, nobody), "sword") == 0, "what another took is not there, nor in the savegame's chest");
            // The second goes back to before he took it.
            const Lot back = comes(b, 2, 10, 10, {{"sword", {{3, 7}}}}, nobody);
            expect(here(back, "sword") == 1 && back.at("sword")[0].how == How::Back && back.at("sword")[0].id == 7, "who took it later finds it again");
        }
        {
            // He puts in what he still carries in the older savegame.
            Book b;
            change(b, 10, 1, {}, {{"ring", {{0, 50}}}}, made);
            const Lot lot = comes(b, 1, 9, 9, {}, fifty("ring"));
            expect(here(lot, "ring") == 0 && lot.at("ring")[0].how == How::Carried, "what he carries is not in the chest a second time");
            change(b, 11, 1, lot, {}, made);
            expect(b.count("ring") == 0 && b.moves.size() == 2 && !b.moves.back().in && b.moves.back().id == 50, "and the file hears of it");
            const Lot again = comes(b, 1, 10, 10, {{"ring", {{0, 50}}}}, nobody);
            expect(here(again, "ring") == 1, "in the later savegame it lies there");
        }
        {
            // He has a ring of his own that is quite like the one he put in, or another hero does who has his name: that one it isn't.
            Book b;
            change(b, 10, 1, {}, {{"ring", {{0, 50}}}}, made);
            const Lot lot = comes(b, 1, 0, 0, {}, [](const Key&) { return std::vector<uint32_t>{51}; });
            expect(here(lot, "ring") == 1 && lot.at("ring")[0].how == How::Filed, "one like it that he has is not the one in the chest");
        }
        {
            // The file is gone; two heroes' savegames remember the same chest.
            Book b;
            const Lot first = comes(b, 1, 37, 37, {{"sword", {{1, 5}}}, {"ring", {{2, 6}}}}, nobody);
            expect(here(first, "sword") == 1 && here(first, "ring") == 1, "what a savegame has stays if the file is gone");
            change(b, 100, 1, first, {{"sword", {{1, 5}}}, {"ring", {{2, 6}}}}, made);
            const Lot second = comes(b, 2, 30, 30, {{"sword", {{1, 9}}}}, nobody);
            expect(here(second, "sword") == 1 && here(second, "ring") == 1, "and isn't there twice when the next one comes");
        }
        {
            // The file couldn't be written: the savegame is newer than it.
            Book b;
            change(b, 10, 1, {}, {{"sword", {{1, 5}}}}, made);
            const Lot lot = comes(b, 1, 12, 10, {{"sword", {{1, 5}}}, {"ring", {{2, 6}}}}, nobody);
            expect(here(lot, "sword") == 1 && here(lot, "ring") == 1, "what the file never heard of stays");
        }
        {
            // A thing that is called otherwise after loading is the same one.
            Book b;
            change(b, 10, 1, {}, {{"ring", {{4, 5}}}}, made);
            const Lot lot = comes(b, 1, 10, 10, {{"ring2", {{4, 5}}}}, nobody);
            expect(here(lot, "ring") == 1 && here(lot, "ring2") == 0 && lot.at("ring")[0].id == 5, "the same cell, the same version, the same thing");
            change(b, 11, 1, lot, {{"ring2", {{4, 5}}}}, made);
            expect(b.count("ring") == 0 && b.count("ring2") == 1, "and the file calls it so from now on");
        }
        {
            // Nothing new, nothing to write; another place is.
            const Lot a = {{"ring", {{4, 5}}}};
            expect(same(a, a) && !same(a, {{"ring", {{5, 5}}}}) && !same(a, {}) && !same({}, a) && !same({{"ring", {{4, 5, 0, How::Back}}}}, a), "same");
        }
        {
            // The file says what the book does; half of it, or one byte of it, doesn't pass.
            Book b;
            change(b, 10, 1, {}, {{"ring", {{4, 5}, {5, 6}}}, {"sword", {{9, 7}}}}, made);
            change(b, 11, 1, {{"ring", {{4, 5}, {5, 6}}}, {"sword", {{9, 7}}}}, {{"ring", {{4, 5}}}}, made);
            const std::string bytes = write(b);
            Book back;
            expect(read(bytes, back) == Read::Whole && write(back) == bytes && back.moves.size() == b.moves.size() && back.count() == 1, "the file is read as it was written");
            for (size_t i = 0; i < bytes.size(); ++i)
            {
                std::string bad = bytes;
                bad[i] = static_cast<char>(bad[i] ^ 0x10);
                const Read r = read(bad, back);
                expect(r == Read::Damaged || r == Read::Newer, "a byte that isn't right is noticed");
                expect(read(std::string_view(bytes).substr(0, i), back) == Read::Damaged, "half a file is noticed");
            }
        }
        {
            // So many moves that the oldest are forgotten: what lies there stays.
            Book b;
            Lot lot;
            uint32_t version = 1;
            for (int i = 0; i < 3000; ++i)
            {
                const Lot with = {{"sword", {{1, static_cast<uint32_t>(i + 20)}}}};
                change(b, version++, 1, lot, with, made);
                change(b, version++, 1, with, {}, made);
                lot = {};
            }
            change(b, version++, 1, {}, {{"ring", {{0, 9}}}}, made);
            expect(b.moves.size() <= 4000 && b.count() == 1 && b.count("ring") == 1, "the oldest moves are forgotten, nothing else");
            expect(here(comes(b, 1, 3, 3, {{"ring2", {{1, 4}}}}, nobody), "ring2") == 1, "what a very old savegame has stays");
        }
    }
}

// The file itself and its copies, on the disk.
void files(const std::string& folder)
{
    const std::string path = folder + "\\Files", file = path + ".dat";
    const std::map<Key, std::string> made = {{"ring", "<ring>"}, {"sword", "<sword>"}};
    const auto expect = [](bool good, const char* what) {
        if (!good)
        {
            fail(std::string("on the disk: ") + what);
        }
    };
    const auto damage = [](const std::string& which) {
        std::FILE* const f = std::fopen(which.c_str(), "r+b");
        std::fseek(f, 20, SEEK_SET);
        std::fputc(0x5A, f);
        std::fclose(f);
    };
    const auto is = [](const std::string& which) { return GetFileAttributesA(which.c_str()) != INVALID_FILE_ATTRIBUTES; };
    Book one, two, three, back;
    change(one, 10, 1, {}, {{"ring", {{4, 5}}}}, made);
    two = one;
    change(two, 11, 1, {}, {{"sword", {{9, 7}}}}, made);
    expect(load(path, back) == Read::Nothing && back.count() == 0, "there is none yet");
    expect(store(path, one) && load(path, back) == Read::Whole && back.version == 10 && !is(path + ".prev"), "the first one");
    expect(store(path, two) && load(path, back) == Read::Whole && back.version == 11 && back.count() == 2 && is(path + ".prev"), "the second one, and a copy of the first");
    three = two;
    change(three, 12, 1, {}, {{"ring", {{6, 9}}}}, made);
    const HANDLE held = CreateFileA(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    expect(load(path, back) == Read::Busy && !store(path, three), "somebody else has it open: neither read nor written over");
    CloseHandle(held);
    expect(load(path, back) == Read::Whole && back.version == 11, "nothing has happened to it");
    damage(file);
    expect(load(path, back) == Read::Older && back.version == 10 && back.count() == 1, "it is damaged: the copy");
    expect(store(path, three) && is(path + ".damaged") && load(path, back) == Read::Whole && back.version == 12 && back.count() == 3, "and a new one in its place, the damaged one kept");
    DeleteFileA(file.c_str());
    expect(load(path, back) == Read::Older && back.version == 10, "it is gone: the copy, which the damaged one hasn't replaced");
    for (const auto& entry : std::filesystem::directory_iterator(folder))
    {
        damage(entry.path().string());
    }
    expect(load(path, back) == Read::Damaged && back.count() == 0, "all of them are damaged");
    expect(!is(path + ".new"), "nothing is left lying about");
}

// For trying a full chest in the game: so many more of the first thing in a file, as if another hero had put them there. Those for which there are no cells wait.
static int fill(const std::string& path, int more)
{
    Book book;
    const auto first = [&] { return std::ranges::find_if(book.kinds, [](const auto& k) { return !k.second.cells.empty(); }); };
    if (load(path, book) != Read::Whole || first() == book.kinds.end())
    {
        std::printf("there is nothing in that file\n");
        return 1;
    }
    Lot before;
    std::map<Key, std::string> made;
    std::vector<bool> taken(200);
    uint32_t id = 1000;
    for (const auto& [key, kind] : book.kinds)
    {
        for (const uint16_t cell : kind.cells)
        {
            before[key].push_back({cell, cell == kNoCell ? 0 : id++});
            made[key] = kind.bytes;
            taken[std::min<size_t>(cell, 199)] = taken[std::min<size_t>(cell, 199)] || cell != kNoCell;
        }
    }
    Lot now = before;
    for (int i = 0; i < more; ++i)
    {
        const size_t cell = std::ranges::find(taken, false) - taken.begin();
        now[first()->first].push_back({cell < taken.size() ? static_cast<uint16_t>(cell) : kNoCell, cell < taken.size() ? id++ : 0});
        if (cell < taken.size())
        {
            taken[cell] = true;
        }
    }
    change(book, book.version + 1, 0xF111, before, now, made);
    std::printf("%d things, %d moves: %s\n", book.count(), static_cast<int>(book.moves.size()), store(path, book) ? "written" : "NOT written");
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 4 && std::string_view(argv[1]) == "--fill")
    {
        return fill(argv[2], std::atoi(argv[3]));
    }
    const int first = argc > 1 ? std::atoi(argv[1]) : 1, last = argc > 2 ? std::atoi(argv[2]) : argc > 1 ? first : 3000;
    loud = argc == 2;
    char temp[MAX_PATH];
    GetTempPathA(MAX_PATH, temp);
    const std::string folder = std::string(temp) + "ancaria_chest_test_" + std::to_string(GetCurrentProcessId());
    std::filesystem::create_directories(folder);
    cases();
    files(folder);
    for (int i = first; i <= last && failures < 20; ++i)
    {
        Rules r;
        r.heroes = 1 + i % 4;
        r.kinds = i / 4 % 3 == 0 ? 0 : i / 4 % 3 == 1 ? 3 : 12;
        r.back = i / 12 % 2 != 0;
        // One kind of trouble at a time. With more, or two games at once as well, of two things that are quite alike one may pass for the other.
        r.breaks = i / 24 % 3 == 1;
        r.harms = i / 24 % 3 == 2;
        r.two = i / 72 % 3 == 2 && r.heroes > 1 && !r.harms;
        r.room = i / 7 % 2 ? 14 : 5;
        play(r, i, folder);
    }
    std::error_code none;
    std::filesystem::remove_all(folder, none);
    std::printf(failures ? "chest_test: %d failed\n" : "chest_test: all good\n", failures);
    return failures ? 1 : 0;
}
