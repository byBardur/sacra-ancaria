// The book of the chest all heroes share, and its file (chest_ledger.h).
#include "game/chest_ledger.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <io.h>
#include <iterator>
#include <set>

namespace
{
    using namespace ChestLedger;

    constexpr size_t kMostMoves = 4000;             // the oldest are forgotten: whoever loads a savegame older than that may find a thing twice
    constexpr int kDays = 5;
    constexpr char kMagic[8] = {'A', 'N', 'C', 'C', 'H', 'E', 'S', 'T'};
    constexpr uint32_t kFormat = 1;

    // --- What was done.

    // Out of a kind's cells one: that one if it is there, else any.
    bool without(std::vector<uint16_t>& cells, uint16_t cell)
    {
        if (cells.empty())
        {
            return false;
        }
        const auto at = std::find(cells.begin(), cells.end(), cell);
        cells.erase(at == cells.end() ? cells.end() - 1 : at);
        return true;
    }

    // The file has heard of the change that came with that savegame of his.
    bool told(const Book& book, uint32_t version, uint32_t who)
    {
        return std::ranges::any_of(book.moves, [&](const Move& m) { return m.save == version && m.who == who; });
    }

    // Kinds of which there is none, and no move tells of any.
    void forget(Book& book)
    {
        if (book.moves.size() > kMostMoves)
        {
            // All of one version or none of it.
            const uint32_t last = book.moves[book.moves.size() - kMostMoves - 1].version;
            book.moves.erase(book.moves.begin(), std::find_if(book.moves.begin(), book.moves.end(), [&](const Move& m) { return m.version > last; }));
        }
        std::set<std::string_view> told;
        for (const Move& m : book.moves)
        {
            told.insert(m.key);
        }
        std::erase_if(book.kinds, [&](const auto& k) { return k.second.cells.empty() && !told.contains(k.first); });
    }

    // --- The bytes of the file.

    uint32_t checkOf(std::string_view bytes)        // CRC-32
    {
        static const std::array<uint32_t, 256> table = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; ++i)
            {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k)
                {
                    c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
                }
                t[i] = c;
            }
            return t;
        }();
        uint32_t c = 0xFFFFFFFFu;
        for (const char b : bytes)
        {
            c = table[(c ^ static_cast<uint8_t>(b)) & 0xFF] ^ c >> 8;
        }
        return ~c;
    }

    template <class T>
    void put(std::string& to, T value)
    {
        char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        to.append(bytes, sizeof(T));
    }

    struct Reader
    {
        std::string_view rest;
        bool good = true;

        std::string_view take(size_t size)
        {
            if (!good || size > rest.size())
            {
                good = false;
                return {};
            }
            const std::string_view taken = rest.substr(0, size);
            rest.remove_prefix(size);
            return taken;
        }

        template <class T>
        T get()
        {
            T value{};
            if (const std::string_view bytes = take(sizeof(T)); good)
            {
                std::memcpy(&value, bytes.data(), sizeof(T));
            }
            return value;
        }
    };

    // --- Files.

    bool is(const std::string& path)
    {
        return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    // Something else has a file open for a moment, as a virus scanner does with every new one: a little later it goes.
    template <class Does>
    bool patiently(Does&& does)
    {
        for (int i = 0; i < 20; ++i)
        {
            if (does())
            {
                return true;
            }
            if (const DWORD why = GetLastError(); why != ERROR_SHARING_VIOLATION && why != ERROR_ACCESS_DENIED && why != ERROR_LOCK_VIOLATION)
            {
                return false;
            }
            Sleep(10);
        }
        return false;
    }

    std::FILE* openFile(const std::string& path, const char* how)
    {
        std::FILE* f = nullptr;
        patiently([&] { return (f = std::fopen(path.c_str(), how)) != nullptr; });
        return f;
    }

    bool slurp(const std::string& path, std::string& bytes)
    {
        std::FILE* const f = openFile(path, "rb");
        if (!f)
        {
            return false;
        }
        bytes.clear();
        char some[16384];
        for (size_t n = 0; (n = std::fread(some, 1, sizeof(some), f)) > 0;)
        {
            bytes.append(some, n);
        }
        const bool good = std::ferror(f) == 0;
        std::fclose(f);
        return good;
    }

    // To the disk itself, not into Windows' memory of it.
    bool spill(const std::string& path, std::string_view bytes)
    {
        std::FILE* const f = openFile(path, "wb");
        if (!f)
        {
            return false;
        }
        bool good = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        good = std::fflush(f) == 0 && good;
        good = _commit(_fileno(f)) == 0 && good;
        return std::fclose(f) == 0 && good;
    }

    std::string folderOf(const std::string& path)
    {
        return path.substr(0, path.find_last_of("\\/") + 1);
    }

    // The copies of the days, the newest first.
    std::vector<std::string> days(const std::string& path)
    {
        std::vector<std::string> all;
        WIN32_FIND_DATAA found;
        const HANDLE h = FindFirstFileA((path + "-????-??-??.dat").c_str(), &found);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                all.push_back(folderOf(path) + found.cFileName);
            } while (FindNextFileA(h, &found));
            FindClose(h);
        }
        std::sort(all.rbegin(), all.rend());
        return all;
    }
}

int ChestLedger::Book::count(const Key& key) const
{
    const auto kind = kinds.find(key);
    return kind == kinds.end() ? 0 : static_cast<int>(kind->second.cells.size());
}

int ChestLedger::Book::count() const
{
    int n = 0;
    for (const auto& [key, kind] : kinds)
    {
        n += static_cast<int>(kind.cells.size());
    }
    return n;
}

bool ChestLedger::knows(const Book& book, uint32_t version)
{
    return version == 0 || std::ranges::any_of(book.moves, [&](const Move& m) { return m.version == version; });
}

ChestLedger::Lot ChestLedger::stayed(const Lot& before, const Lot& now)
{
    Lot lot;
    for (const auto& [key, lies] : now)
    {
        const auto was = before.find(key);
        for (const Lies& l : lies)
        {
            if (was != before.end() && l.id && std::ranges::any_of(was->second, [&](const Lies& b) { return b.id == l.id; }))
            {
                lot[key].push_back(l);
            }
        }
    }
    return lot;
}

bool ChestLedger::hear(Book& book, uint32_t now, uint32_t who, uint32_t version, uint32_t base, const Lot& there, bool waited, const std::map<Key, std::string>& made)
{
    if (version == base || told(book, version, who) || !knows(book, base))
    {
        return false;
    }
    std::map<Key, int> since;
    for (const Move& m : book.moves)
    {
        since[m.key] += m.version <= base ? 0 : m.in ? 1 : -1;
    }
    bool any = false;
    for (const auto& [key, lies] : there)
    {
        // So many lay there then, and the rest he put in with that change: those that don't lie where the file has one. If some found no room in his chest, and
        // nobody has touched it since, any that lies elsewhere is such a one: one of its kind may have been among those that waited.
        size_t before = base ? static_cast<size_t>(std::max(0, book.count(key) - since[key])) : 0;
        std::vector<Lies> his = lies;
        if (const auto kind = book.kinds.find(key); kind != book.kinds.end())
        {
            const auto elsewhere = std::stable_partition(his.begin(), his.end(), [&](const Lies& l) { return std::ranges::contains(kind->second.cells, l.cell); });
            before = waited && book.version == base ? std::min(before, static_cast<size_t>(elsewhere - his.begin())) : before;
        }
        for (size_t i = before; i < his.size(); ++i)
        {
            Kind& kind = book.kinds[key];
            if (const auto bytes = made.find(key); bytes != made.end())
            {
                kind.bytes = bytes->second;
            }
            kind.cells.push_back(his[i].cell);
            book.moves.push_back({now, version, who, his[i].id, true, false, key});
            any = true;
        }
    }
    book.version = any ? std::max(book.version, now) : book.version;
    return any;
}

ChestLedger::Lot ChestLedger::comes(const Book& book, uint32_t who, uint32_t version, uint32_t base, const Lot& there, const Has& has)
{
    // His savegame is what the file had at `base`, and his own change after it. If the file knows of neither, it is another one, or an older copy: then what others
    // found in their savegames may be what he has in his.
    const bool heard = version == base ? knows(book, base) : told(book, version, who), other = !heard && !knows(book, base);
    struct Later
    {
        std::vector<uint32_t> in, out;          // his own, the oldest first
        int others = 0;
    };
    std::map<Key, Later> later;
    for (const Move& m : book.moves)
    {
        if (m.version <= base || (m.save == version && m.who == who) || (m.found && other))
        {
            continue;
        }
        Later& l = later[m.key];
        if (m.who != who || m.found)
        {
            l.others += m.in ? 1 : -1;
        }
        else
        {
            (m.in ? l.in : l.out).push_back(m.id);
        }
    }
    std::set<Key> keys;
    for (const auto& [key, kind] : book.kinds)
    {
        keys.insert(key);
    }
    for (const auto& [key, lies] : there)
    {
        keys.insert(key);
    }

    Lot lot;
    for (const Key& key : keys)
    {
        const auto kind = book.kinds.find(key);
        const auto lying = there.find(key);
        const std::vector<uint16_t> cells = kind == book.kinds.end() ? std::vector<uint16_t>() : kind->second.cells;
        std::vector<Lies> objects = lying == there.end() ? std::vector<Lies>() : lying->second;
        const Later l = later.contains(key) ? later[key] : Later();
        const int net = static_cast<int>(l.in.size()) - static_cast<int>(l.out.size());
        // So many lay there when he saved, as far as the file knows.
        const int known = std::max(0, static_cast<int>(cells.size()) - net - l.others);
        const int unknown = std::max(0, static_cast<int>(objects.size()) - known);

        std::vector<Lies> all;
        for (const uint16_t cell : cells)
        {
            all.push_back({cell, 0, 0, How::Filed});
        }
        // What lies where the file has it is that one.
        std::erase_if(objects, [&](const Lies& o) {
            const auto at = std::find_if(all.begin(), all.end(), [&](const Lies& a) { return !a.id && a.cell != kNoCell && a.cell == o.cell; });
            if (at == all.end())
            {
                return false;
            }
            at->id = o.id;
            return true;
        });
        if (net > 0)
        {
            // What he put in later he has still, if it has the number it had then. Another that is quite like it isn't the one: he would lose one of the two.
            std::vector<uint32_t> his = has(key);
            std::erase_if(his, [&](uint32_t id) { return !std::ranges::contains(l.in, id); });
            his.resize(std::min(his.size(), static_cast<size_t>(net)));
            for (const uint32_t id : his)
            {
                auto at = std::find_if(all.begin(), all.end(), [](const Lies& a) { return a.how == How::Filed && !a.id; });
                at = at != all.end() ? at : std::find_if(all.begin(), all.end(), [](const Lies& a) { return a.how == How::Filed; });
                if (at == all.end())
                {
                    break;                          // somebody else has taken it since
                }
                if (at->id)
                {
                    objects.push_back({at->cell, at->id});
                }
                at->id = id;
                at->how = How::Carried;
            }
        }
        else if (net < 0)
        {
            std::vector<uint32_t> taken = l.out;
            for (const uint32_t id : l.in)
            {
                if (const auto at = std::find(taken.begin(), taken.end(), id); at != taken.end())
                {
                    taken.erase(at);
                }
            }
            for (int i = 0; i < -net; ++i)
            {
                const uint32_t was = taken.empty() ? 0 : taken.back();
                if (!taken.empty())
                {
                    taken.pop_back();
                }
                all.push_back({kNoCell, 0, was, How::Back});
            }
        }
        for (int i = 0; i < unknown; ++i)
        {
            Lies one{kNoCell, 0, 0, How::Found};
            if (!objects.empty())
            {
                one.cell = objects.back().cell;
                one.id = objects.back().id;
                objects.pop_back();
            }
            all.push_back(one);
        }
        // What else lies there is as good as any of those that don't yet; what is left over others have taken.
        for (Lies& a : all)
        {
            if (!a.id && a.how != How::Carried && !objects.empty())
            {
                const auto same = std::find_if(objects.begin(), objects.end(), [&](const Lies& o) { return a.was && o.id == a.was; });
                const auto at = same == objects.end() ? objects.end() - 1 : same;
                a.id = at->id;
                a.cell = a.cell == kNoCell ? at->cell : a.cell;
                objects.erase(at);
            }
        }
        if (!all.empty())
        {
            lot.emplace(key, std::move(all));
        }
    }

    // Nothing has happened since he saved, so what the file has in a cell and what lies in it is one and the same, even if it is called otherwise now.
    if (heard && version == book.version)
    {
        for (auto& [called, lies] : lot)
        {
            std::erase_if(lies, [&](const Lies& found) {
                if (found.how != How::Found || found.cell == kNoCell)
                {
                    return false;
                }
                for (auto& [key, filed] : lot)
                {
                    const auto at = std::find_if(filed.begin(), filed.end(), [&](const Lies& f) { return f.how == How::Filed && !f.id && f.cell == found.cell; });
                    if (at != filed.end())
                    {
                        at->id = found.id;
                        return true;
                    }
                }
                return false;
            });
        }
        std::erase_if(lot, [](const auto& l) { return l.second.empty(); });
    }
    return lot;
}

void ChestLedger::change(Book& book, uint32_t version, uint32_t who, const Lot& before, const Lot& now, const std::map<Key, std::string>& made)
{
    const size_t moves = book.moves.size();
    const auto move = [&](const Key& key, uint32_t id, bool in, bool found) { book.moves.push_back({version, version, who, id, in, found, key}); };
    const auto into = [&](const Key& key, uint16_t cell) {
        Kind& kind = book.kinds[key];
        if (const auto bytes = made.find(key); bytes != made.end())
        {
            kind.bytes = bytes->second;
        }
        kind.cells.push_back(cell);
    };
    Lot rest = now;                                 // what isn't accounted for yet
    for (const auto& [key, lies] : before)
    {
        std::vector<Lies>& lying = rest[key];
        // First all that the file had of it, then all that is there now: one that stays must not pass for the next one.
        std::vector<uint16_t> places;
        for (const Lies& was : lies)
        {
            const auto at = std::find_if(lying.begin(), lying.end(), [&](const Lies& l) { return l.id == was.id; });
            const bool here = at != lying.end();
            const uint16_t cell = here ? at->cell : kNoCell;
            if (here)
            {
                lying.erase(at);
            }
            if (was.how == How::Filed || was.how == How::Carried)
            {
                std::vector<uint16_t>& cells = book.kinds[key].cells;
                const bool had = without(cells, was.cell);      // if not, somebody else took it out meanwhile
                if (here)
                {
                    places.push_back(cell);
                }
                if (here != had)
                {
                    move(key, was.id, here, false);
                }
            }
            else if (here)
            {
                places.push_back(cell);
                move(key, was.how == How::Back && was.was ? was.was : was.id, true, was.how == How::Found);
            }
        }
        for (const uint16_t cell : places)
        {
            into(key, cell);
        }
    }
    for (const auto& [key, lies] : rest)
    {
        for (const Lies& came : lies)
        {
            into(key, came.cell);
            move(key, came.id, true, false);
        }
    }
    book.version = book.moves.size() > moves ? std::max(book.version, version) : book.version;
    forget(book);
}

bool ChestLedger::same(const Lot& before, const Lot& now)
{
    size_t was = 0, is = 0;
    for (const auto& [key, lies] : now)
    {
        is += lies.size();
    }
    for (const auto& [key, lies] : before)
    {
        const auto at = now.find(key);
        for (const Lies& b : lies)
        {
            // What came back or was found the file has to hear of, and so it has of what he carries.
            if (b.how != How::Filed || at == now.end() ||
                std::none_of(at->second.begin(), at->second.end(), [&](const Lies& n) { return n.id == b.id && n.cell == b.cell; }))
            {
                return false;
            }
            ++was;
        }
    }
    return was == is;
}

std::string ChestLedger::write(const Book& book)
{
    std::string out(kMagic, sizeof(kMagic));
    put(out, kFormat);
    put(out, book.version);
    put(out, static_cast<uint32_t>(book.kinds.size()));
    std::map<std::string_view, uint32_t> places;
    for (const auto& [key, kind] : book.kinds)
    {
        places.emplace(key, static_cast<uint32_t>(places.size()));
        put(out, static_cast<uint32_t>(key.size()));
        out += key;
        put(out, static_cast<uint32_t>(kind.bytes.size()));
        out += kind.bytes;
        put(out, static_cast<uint32_t>(kind.cells.size()));
        for (const uint16_t cell : kind.cells)
        {
            put(out, cell);
        }
    }
    put(out, static_cast<uint32_t>(book.moves.size()));
    for (const Move& m : book.moves)
    {
        put(out, m.version);
        put(out, m.save);
        put(out, m.who);
        put(out, m.id);
        put(out, static_cast<uint8_t>((m.in ? 1 : 0) | (m.found ? 2 : 0)));
        put(out, places.at(m.key));
    }
    put(out, checkOf(out));
    return out;
}

ChestLedger::Read ChestLedger::read(std::string_view bytes, Book& book)
{
    book = {};
    Reader r{bytes};
    if (r.take(sizeof(kMagic)) != std::string_view(kMagic, sizeof(kMagic)))
    {
        return Read::Damaged;
    }
    const uint32_t format = r.get<uint32_t>();
    if (!r.good || format == 0)
    {
        return Read::Damaged;
    }
    if (format > kFormat)
    {
        return Read::Newer;
    }
    uint32_t check = 0;
    if (r.rest.size() < sizeof(check))
    {
        return Read::Damaged;
    }
    std::memcpy(&check, bytes.data() + bytes.size() - sizeof(check), sizeof(check));
    if (check != checkOf(bytes.substr(0, bytes.size() - sizeof(check))))
    {
        return Read::Damaged;
    }
    r.rest.remove_suffix(sizeof(check));

    Book b;
    b.version = r.get<uint32_t>();
    std::vector<Key> keys;
    for (uint32_t n = r.get<uint32_t>(); r.good && n; --n)
    {
        Key key(r.take(r.get<uint32_t>()));
        Kind kind;
        kind.bytes = r.take(r.get<uint32_t>());
        for (uint32_t c = r.get<uint32_t>(); r.good && c; --c)
        {
            kind.cells.push_back(r.get<uint16_t>());
        }
        keys.push_back(key);
        b.kinds.emplace(std::move(key), std::move(kind));
    }
    for (uint32_t n = r.get<uint32_t>(); r.good && n; --n)
    {
        Move m;
        m.version = r.get<uint32_t>();
        m.save = r.get<uint32_t>();
        m.who = r.get<uint32_t>();
        m.id = r.get<uint32_t>();
        const uint8_t what = r.get<uint8_t>();
        m.in = (what & 1) != 0;
        m.found = (what & 2) != 0;
        const uint32_t key = r.get<uint32_t>();
        if (!r.good || key >= keys.size())
        {
            return Read::Damaged;
        }
        m.key = keys[key];
        b.moves.push_back(std::move(m));
    }
    if (!r.good || !r.rest.empty())
    {
        return Read::Damaged;
    }
    book = std::move(b);
    return Read::Whole;
}

ChestLedger::Read ChestLedger::load(const std::string& path, Book& book)
{
    book = {};
    std::string bytes;
    const std::string first = path + ".dat";
    bool any = is(first);
    if (any)
    {
        // An older copy in its place would be the end of what has changed since.
        if (!slurp(first, bytes))
        {
            return Read::Busy;
        }
        if (const Read r = read(bytes, book); r != Read::Damaged)
        {
            return r;
        }
    }
    std::vector<std::string> copies = days(path);
    copies.insert(copies.begin(), path + ".prev");
    for (const std::string& copy : copies)
    {
        if (!is(copy))
        {
            continue;
        }
        any = true;
        if (slurp(copy, bytes))
        {
            if (const Read r = read(bytes, book); r != Read::Damaged)
            {
                return r == Read::Whole ? Read::Older : r;
            }
        }
    }
    return any ? Read::Damaged : Read::Nothing;
}

bool ChestLedger::store(const std::string& path, const Book& book)
{
    const std::string first = path + ".dat", fresh = path + ".new";
    std::string old, back;
    Book was;
    const bool there = is(first);
    if (there && !slurp(first, old))
    {
        return false;
    }
    const Read how = there ? read(old, was) : Read::Nothing;
    const std::string bytes = write(book);
    if (how == Read::Newer || !spill(fresh, bytes) || !slurp(fresh, back) || back != bytes)
    {
        DeleteFileA(fresh.c_str());
        return false;
    }
    if (how == Read::Whole)
    {
        SYSTEMTIME t;
        GetLocalTime(&t);
        char day[32];
        std::snprintf(day, sizeof(day), "-%04u-%02u-%02u.dat", t.wYear, t.wMonth, t.wDay);
        if (!is(path + day))
        {
            CopyFileA(first.c_str(), (path + day).c_str(), TRUE);
            const std::vector<std::string> all = days(path);
            for (size_t i = kDays; i < all.size(); ++i)
            {
                DeleteFileA(all[i].c_str());
            }
        }
        CopyFileA(first.c_str(), (path + ".prev").c_str(), FALSE);
    }
    else if (there)
    {
        CopyFileA(first.c_str(), (path + ".damaged").c_str(), FALSE);
    }
    return patiently([&] { return MoveFileExA(fresh.c_str(), first.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0; });
}
