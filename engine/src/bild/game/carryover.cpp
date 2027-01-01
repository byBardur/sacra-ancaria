// What an exported hero takes along (carryover.h).
#include "pch.h"
#include "game/carryover.h"
#include "game/creatures.h"
#include "game/saddlebags.h"
#include "game/script.h"
#include "game/stables.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "sig.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace Sacred;
    using Creatures::at;
    using Creatures::put;

    // A stream, as the game has them (vtable 00890C1C).
    class Stream
    {
    public:
        virtual void* destroy(uint32_t) { return this; }
        virtual uint32_t read(void* to, uint32_t size) = 0;
        virtual uint32_t write(const void* from, uint32_t size) = 0;
        virtual void seek(uint32_t to) = 0;
        virtual uint32_t length() = 0;
        virtual uint32_t tell() = 0;
        virtual bool readThen(void* to, uint32_t size, void(__cdecl* then)(uint32_t, void*), void* with) { return then(read(to, size), with), true; }
        virtual bool writeThen(const void* from, uint32_t size, void(__cdecl* then)(uint32_t, void*), void* with) { return then(write(from, size), with), true; }
    };

    class Memory final : public Stream
    {
    public:
        std::vector<uint8_t> bytes;
        uint32_t here = 0;
        bool good = true;               // it never read beyond its end

        uint32_t read(void* to, uint32_t size) override
        {
            const uint32_t n = std::min<uint32_t>(size, static_cast<uint32_t>(bytes.size()) - std::min<uint32_t>(here, static_cast<uint32_t>(bytes.size())));
            std::memcpy(to, bytes.data() + here, n);
            std::memset(static_cast<uint8_t*>(to) + n, 0, size - n);
            here += n;
            good = good && n == size;
            return n;
        }
        uint32_t write(const void* from, uint32_t size) override
        {
            if (bytes.size() < static_cast<size_t>(here) + size)
            {
                bytes.resize(static_cast<size_t>(here) + size);
            }
            std::memcpy(bytes.data() + here, from, size);
            here += size;
            return size;
        }
        void seek(uint32_t to) override { here = std::min<uint32_t>(to, static_cast<uint32_t>(bytes.size())); }
        uint32_t length() override { return static_cast<uint32_t>(bytes.size()); }
        uint32_t tell() override { return here; }

        void add(uint32_t number) { write(&number, sizeof(number)); }
        uint32_t next() { uint32_t n = 0; read(&n, sizeof(n)); return n; }
        void add(std::string_view text) { add(static_cast<uint32_t>(text.size())); write(text.data(), static_cast<uint32_t>(text.size())); }
        std::string text(uint32_t most)
        {
            std::string s(std::min(next(), most), '\0');
            read(s.data(), static_cast<uint32_t>(s.size()));
            return s;
        }
    };

    struct Tail                         // the last bytes of the file
    {
        uint32_t size, check;           // of what lies before it
        char mark[8];
    };
    constexpr char kMark[8] = {'A', 'N', 'C', 'A', 'R', 'I', 'A', '1'};
    constexpr uint32_t kMost = 0x90000;         // the game reads files of E0000 and no larger ones (007F0973)

    constexpr size_t kSlots = 0x13, kRidersSlot = 0x12;                                     // what a creature wears; the last one is who sits on it
    constexpr size_t kOther = 0x570, kRider = 0x1EC, kTarget = 0x104, kPlayer = 0x39, kSpot = 0x18;
    constexpr uint32_t kNowhere = Creatures::kNowhere, kLives = Creatures::kLives, kLent = 0x00200000u;       // of kFlags; the last one the game takes away there, too (00605EF0)
    constexpr uint32_t kRidden = 8;                                                         // of kTrades
    constexpr size_t kCells = 0x18, kCell = 12, kAllCells = 256;
    constexpr uint32_t kLiesIn = 0x0B;                                                      // of what a thing is told: the number of the container

    using Save = uint8_t(__cdecl*)(Stream* to, const void* name, void* info, uint32_t player, uint32_t blank);
    using Load = uint8_t(__cdecl*)(Stream* from, uint32_t player, void* info, void* name, uint32_t also);
    uintptr_t g_save = 0, g_load = 0;
    Save g_origSave = nullptr;
    Load g_origLoad = nullptr;
    Thiscall<uint32_t(cObjectManager* objects, uint32_t type, uint32_t id, uint32_t, uint32_t tells)> g_make{};
    Thiscall<void(cObjectManager* objects, uint32_t id, const void* spot)> g_enter{};
    Thiscall<uint32_t(uint8_t* container, Stream* stream, uint32_t write)> g_box{};

    const Sig::Entry kSigs[] = {
        {"a hero is saved", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 74 05 00 00", 0, Sig::Take::Match, &g_save},          // 00604690
        {"a hero is loaded", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC B8 06 00 00", 0, Sig::Take::Match, &g_load},         // 006058A0
        {"an object is made, to carry over", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC BC 00 00 00", 0, Sig::Take::Match, &g_make},     // 005FB530
        {"an object comes into the world", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC 10 01 00 00", 0, Sig::Take::Match, &g_enter},      // 005FCCB0
        {"a container's stream", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 83 EC 24 56", 0, Sig::Take::Match, &g_box},            // 005DDA30
    };

    struct
    {
        bool installed = false;
        std::mutex lock;
        std::vector<uint8_t> waits;             // what the hero who is just being loaded has with him
        ULONGLONG since = 0;
        bool world = false;                     // a frame of a world with him in it has been
    } g;

    uint32_t checkOf(const std::vector<uint8_t>& bytes)
    {
        uint32_t h = 2166136261u;
        for (const uint8_t b : bytes)
        {
            h = (h ^ b) * 16777619u;
        }
        return h;
    }

    // An object to or from a stream, all that is its own.
    void through(cObject* o, Stream& s, bool write, uint32_t version)
    {
        using Goes = uint32_t(__fastcall*)(cObject*, void* edx, Stream*, uint32_t write, uint32_t version);
        (*reinterpret_cast<Goes* const*>(o))[0x1C / 4](o, nullptr, &s, write ? 1u : 0u, write ? 0u : version);
    }

    void tell(cObject* o, uint32_t what, uint32_t value)
    {
        using Tells = uint32_t(__fastcall*)(cObject*, void* edx, uint32_t what, uint32_t value);
        (*reinterpret_cast<Tells* const*>(o))[0x24 / 4](o, nullptr, what, value);
    }

    cObject* there(uint32_t id)
    {
        cObjectManager* const objects = id ? cObjectManager::instance() : nullptr;
        cObject* const o = objects ? objects->object(id) : nullptr;
        return o && o->id == id && !(at<uint32_t>(o, Creatures::kFlags) & Creatures::kGone) ? o : nullptr;
    }

    // --- Written

    void write(Memory& m, cObject* o)
    {
        m.add(o->type);
        m.add(o->id);
        const uint32_t size = m.tell();
        m.add(0);
        through(o, m, true, 0);
        const uint32_t end = m.tell();
        m.seek(size);
        m.add(end - size - 4);
        m.seek(end);
    }

    void write(Memory& m, const std::vector<std::pair<uint32_t, cObject*>>& things)
    {
        m.add(static_cast<uint32_t>(things.size()));
        for (const auto& [where, o] : things)
        {
            m.add(where);
            write(m, o);
        }
    }

    // With what somebody knows him by again: another hero may come into the world after all.
    void writeHero(Memory& m, const cCreature* hero)
    {
        m.add(hero->type);
        m.add(at<uint16_t>(hero, Creatures::kLevel));
    }

    std::vector<uint8_t> packed(cCreature* hero, uint32_t version)
    {
        Memory m;
        m.add(version);
        writeHero(m, hero);

        std::vector<std::string> names = Stables::variables();
        for (int i = 0; i < Steeds::kPlaces; ++i)
        {
            const std::vector<std::string> more = Steeds::body(i) ? Steeds::variables(i) : std::vector<std::string>();
            names.insert(names.end(), more.begin(), more.end());
        }
        names.insert(names.end(), {"sa_fish", "ancaria_arena", "ancaria_arena_won"});
        std::vector<std::pair<std::string, int32_t>> values;
        for (const std::string& name : names)
        {
            int32_t v = 0;
            if (GameScript::value(name.c_str(), v) && v)
            {
                values.emplace_back(name, name == "ancaria_arena" ? v & 16 : v);        // no fight goes along, but that he has heard of it
            }
        }
        m.add(static_cast<uint32_t>(values.size()));
        for (const auto& [name, value] : values)
        {
            m.add(name);
            m.add(static_cast<uint32_t>(value));
        }

        const std::vector<Steeds::Steed> all = Steeds::all();
        m.add(static_cast<uint32_t>(all.size()));
        for (const Steeds::Steed& s : all)
        {
            cCreature* const c = Steeds::body(s.place);
            m.add(static_cast<uint32_t>(s.place));
            m.add(s.his ? 1u : 0u);
            m.add(s.stable);
            write(m, c);
            std::vector<std::pair<uint32_t, cObject*>> things;
            for (uint32_t i = 0; i < kSlots; ++i)
            {
                cObject* const o = i == kRidersSlot ? nullptr : there(at<uint32_t>(c, Creatures::kWorn + 4 * i));
                if (o)
                {
                    things.emplace_back(i, o);
                }
            }
            write(m, things);
            things.clear();
            uint8_t* const box = Saddlebags::box(s.place);
            for (uint32_t i = 0; box && i < kAllCells; ++i)
            {
                cObject* const o = there(at<uint32_t>(box, kCells + i * kCell));
                if (o && std::ranges::find(things, o, &std::pair<uint32_t, cObject*>::second) == things.end())
                {
                    things.emplace_back(i, o);
                }
            }
            m.add(things.empty() ? 0u : 1u);
            if (!things.empty())
            {
                g_box(box, &m, 1);
                write(m, things);
            }
        }
        LOG("Carryover: {} mounts, {} values, {} bytes go along", all.size(), values.size(), m.bytes.size());
        return std::move(m.bytes);
    }

    uint8_t __cdecl hookSave(Stream* to, const void* name, void* info, uint32_t player, uint32_t blank)
    {
        const uint8_t done = g_origSave(to, name, info, player, blank);
        cObjectManager* const objects = done && g.world && Steeds::wanted() && GameScript::alone() ? cObjectManager::instance() : nullptr;
        cCreature* const hero = objects ? objects->hero() : nullptr;
        if (!hero || (player && player != hero->id))
        {
            return done;
        }
        const uint32_t end = to->tell();
        uint8_t head[4] = {};
        to->seek(0);
        to->read(head, sizeof(head));
        to->seek(end);
        const std::vector<uint8_t> all = packed(hero, head[3]);
        if (std::memcmp(head, "AMH", 3) != 0 || all.size() > kMost || end + all.size() > 0xD8000)
        {
            LOG("Carryover: {} bytes don't go into the hero's file of {}", all.size(), end);
            return done;
        }
        Tail tail{static_cast<uint32_t>(all.size()), checkOf(all), {}};
        std::memcpy(tail.mark, kMark, sizeof(kMark));
        to->write(all.data(), tail.size);
        to->write(&tail, sizeof(tail));
        return done;
    }

    // --- Read

    uint8_t __cdecl hookLoad(Stream* from, uint32_t player, void* info, void* name, uint32_t also)
    {
        if (!player)
        {
            return g_origLoad(from, player, info, name, also);                      // the menu looks at who it is
        }
        // Before the game reads him: what it unpacks it puts behind the file, whose end isn't the stream's from then on.
        std::vector<uint8_t> all;
        const uint32_t length = from->length(), was = from->tell();
        Tail tail{};
        if (length > sizeof(tail))
        {
            from->seek(length - sizeof(tail));
            from->read(&tail, sizeof(tail));
            if (std::memcmp(tail.mark, kMark, sizeof(kMark)) == 0 && tail.size <= length - sizeof(tail))
            {
                all.resize(tail.size);
                from->seek(length - sizeof(tail) - tail.size);
                from->read(all.data(), tail.size);
                if (checkOf(all) != tail.check)
                {
                    LOG("Carryover: what the hero has with him is damaged");
                    all.clear();
                }
            }
        }
        from->seek(was);
        const uint8_t done = g_origLoad(from, player, info, name, also);
        LOG("Carryover: the hero has {} bytes with him, of a file of {}", all.size(), length);
        std::scoped_lock lock(g.lock);
        g.waits = std::move(all);
        g.since = GetTickCount64();
        return done;
    }

    // Null: it couldn't be made, and the stream goes on behind it all the same.
    cObject* read(Memory& m, uint32_t version, const cCreature* hero, uint32_t& old)
    {
        const uint32_t type = m.next();
        old = m.next();
        const uint32_t size = m.next(), end = m.tell() + size;
        cObjectManager* const objects = cObjectManager::instance();
        const uint32_t id = m.good && end <= m.length() && type && type < 0x7E60 ? g_make(objects, type, 0, 0, 0) : 0;
        cObject* const o = id ? objects->object(id) : nullptr;
        if (o)
        {
            through(o, m, false, version);
            if (m.tell() != end)
            {
                LOG("Carryover: a thing of type {} has read {} bytes of {}", type, size + m.tell() - end, size);
            }
            o->id = id;
            o->type = type;
            put<uint8_t>(o, kPlayer, at<uint8_t>(hero, kPlayer));
            put<uint32_t>(o, Creatures::kFlags, at<uint32_t>(o, Creatures::kFlags) & ~(kLent | Creatures::kGone));
        }
        else
        {
            LOG("Carryover: there is no thing of type {}", type);
        }
        m.seek(end);
        return o;
    }

    struct Came
    {
        uint32_t where, old;
        cObject* object;
    };

    std::vector<Came> readAll(Memory& m, uint32_t version, const cCreature* hero)
    {
        std::vector<Came> out;
        for (uint32_t n = std::min<uint32_t>(m.next(), kAllCells); n && m.good; --n)
        {
            Came c{m.next(), 0, nullptr};
            c.object = read(m, version, hero, c.old);
            if (c.object)
            {
                out.push_back(c);
            }
        }
        return out;
    }

    void giveBack(cCreature* hero, std::vector<uint8_t> bytes)
    {
        Memory m;
        m.bytes = std::move(bytes);
        const uint32_t version = m.next(), type = m.next(), level = m.next();
        if (type != hero->type || level != at<uint16_t>(hero, Creatures::kLevel))
        {
            LOG("Carryover: that is another hero, of type {} and level {}", type, level);
            return;
        }
        for (uint32_t n = std::min<uint32_t>(m.next(), 4096); n && m.good; --n)
        {
            const std::string name = m.text(31);
            const auto value = static_cast<int32_t>(m.next());
            if (m.good && !GameScript::keep(name.c_str(), value))
            {
                LOG("Carryover: the savegame doesn't keep {}", name);
            }
        }

        struct Back { int place; uint32_t stable; bool his; };
        std::vector<Back> all;
        for (uint32_t n = std::min<uint32_t>(m.next(), Steeds::kPlaces); n && m.good; --n)
        {
            const Back back{static_cast<int>(m.next()), 0, false};
            const bool his = m.next() != 0;
            const uint32_t stable = m.next();
            const uint32_t from = m.tell();
            // The game has brought the one he had, and what it wears.
            cObject* const mine = his ? there(at<uint32_t>(hero, kOther)) : nullptr;
            const uint32_t kind = m.next();
            cCreature* c = mine && mine->id > 16 && mine->type == kind ? mine->asCreature() : nullptr;
            const bool came = c != nullptr;
            m.seek(from);
            if (came)
            {
                m.next();
                m.next();
                const uint32_t size = m.next();
                m.seek(m.tell() + size);
                for (uint32_t k = std::min<uint32_t>(m.next(), kSlots); k && m.good; --k)
                {
                    m.next();
                    m.next();
                    m.next();
                    const uint32_t more = m.next();
                    m.seek(m.tell() + more);
                }
            }
            else
            {
                uint32_t old = 0;
                cObject* const o = read(m, version, hero, old);
                const std::vector<Came> worn = readAll(m, version, hero);
                c = o ? o->asCreature() : nullptr;
                if (c)
                {
                    for (uint32_t i = 0; i < kSlots; ++i)
                    {
                        put<uint32_t>(c, Creatures::kWorn + 4 * i, 0);
                    }
                    for (const Came& w : worn)
                    {
                        if (w.where < kSlots)
                        {
                            put<uint32_t>(c, Creatures::kWorn + 4 * w.where, w.object->id);
                        }
                    }
                    for (const size_t link : {kOther, kRider, kTarget})
                    {
                        put<uint32_t>(c, link, 0);
                    }
                    put<uint32_t>(c, Creatures::kTrades, at<uint32_t>(c, Creatures::kTrades) & ~kRidden);
                    put<uint32_t>(c, Creatures::kFlags, (at<uint32_t>(c, Creatures::kFlags) & ~kLives) | kNowhere);
                    // Where it stood: the world is the same. One that stood in no stable comes along with him.
                    uint8_t spot[16];
                    std::memcpy(spot, reinterpret_cast<const uint8_t*>(stable ? c : hero) + kSpot, sizeof(spot));
                    g_enter(cObjectManager::instance(), c->id, spot);
                    LOG("Carryover: number {} is creature {} of type {}, {} things on it, {} at {:.0f},{:.0f}", back.place, c->id, c->type, worn.size(),
                        at<uint32_t>(c, Creatures::kFlags) & kNowhere ? "nowhere" : "stands", static_cast<double>(c->x) / Creatures::kTile, static_cast<double>(c->y) / Creatures::kTile);
                }
            }
            if (c && back.place >= 0 && back.place < Steeds::kPlaces)
            {
                put<uint32_t>(c, Creatures::kNameText, Steeds::kNames + static_cast<uint32_t>(back.place));
                all.push_back({back.place, stable, came});
            }

            if (m.next())
            {
                uint8_t* const box = Saddlebags::box(back.place);
                Memory lost;                    // where the container's own bytes go if there is no room for them
                std::vector<uint8_t> none;
                const bool empty = box && Saddlebags::things(back.place) == 0;
                if (!empty)
                {
                    LOG("Carryover: there is something in the saddlebags of number {} already", back.place);
                    return;
                }
                g_box(box, &m, 0);
                const std::vector<Came> things = readAll(m, version, hero);
                for (uint32_t i = 0; i < kAllCells; ++i)
                {
                    uint8_t* const cell = box + kCells + i * kCell;
                    const uint32_t id = at<uint32_t>(cell, 0);
                    const auto now = std::ranges::find(things, id, &Came::old);
                    if (id && now != things.end())
                    {
                        put<uint32_t>(cell, 0, now->object->id);
                    }
                    else if (id)
                    {
                        std::memset(cell, 0, kCell);
                    }
                }
                for (const Came& t : things)
                {
                    tell(t.object, kLiesIn, static_cast<uint32_t>(Saddlebags::number(back.place)));
                }
                LOG("Carryover: number {} has {} things in its saddlebags again", back.place, things.size());
            }
        }
        Steeds::anew();
        for (const Back& back : all)
        {
            if (back.stable)
            {
                Steeds::stand(back.place, back.stable);
                Stables::comes(back.place);
            }
            else
            {
                // The one he had stands where it stood in the other world: hundreds of metres from where he begins.
                const cCreature* const c = Steeds::body(back.place);
                if (!back.his || (c && Creatures::gap(c, static_cast<float>(hero->x) / Creatures::kTile, static_cast<float>(hero->y) / Creatures::kTile) > 12.0f))
                {
                    Stables::bring(back.place);
                }
            }
        }
        LOG("Carryover: {} mounts are back, all was {}", all.size(), m.good && m.tell() == m.length() ? "read" : "not read to its end");
    }
}

void Carryover::install()
{
    if (!GameScript::there() || !Creatures::install() || Sig::resolve(kSigs) != 0)
    {
        LOG("Carryover: off");
        return;
    }
    Patch::begin();
    bool ok = Patch::hook(g_origSave, g_save, &hookSave, "a hero is saved");
    ok = Patch::hook(g_origLoad, g_load, &hookLoad, "a hero is loaded") && ok;
    g.installed = Patch::commit() && ok;
    if (!g.installed)
    {
        LOG("Carryover: the game can't be told of it");
    }
}

void Carryover::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    cCreature* const hero = objects && GameScript::alone() && Steeds::wanted() ? objects->hero() : nullptr;
    g.world = hero != nullptr;
    std::vector<uint8_t> now;
    {
        std::scoped_lock lock(g.lock);
        if (!hero || g.waits.empty())
        {
            return;
        }
        now = std::exchange(g.waits, {});
        if (GetTickCount64() - g.since > 300000)
        {
            LOG("Carryover: that was too long ago");
            return;
        }
    }
    giveBack(hero, std::move(now));
}
