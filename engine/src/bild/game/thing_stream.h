#pragma once
#include "game/creatures.h"
#include "sacred/object.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

// An object of the game's as the game itself writes it into a savegame, to memory of ours and back: what goes along with an exported hero (game/carryover.cpp) and what
// lies in the chest all heroes share (game/shared_chest.cpp).
namespace ThingStream
{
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

    constexpr size_t kPlayer = 0x39;                            // whose it is, a byte of every object
    constexpr uint32_t kLent = 0x00200000u;                     // of its flags: the game takes it away from what it reads, too (00605EF0)

    // An object to or from a stream, all that is its own.
    inline void through(Sacred::cObject* o, Stream& s, bool write, uint32_t version)
    {
        using Goes = uint32_t(__fastcall*)(Sacred::cObject*, void* edx, Stream*, uint32_t write, uint32_t version);
        (*reinterpret_cast<Goes* const*>(o))[0x1C / 4](o, nullptr, &s, write ? 1u : 0u, write ? 0u : version);
    }

    inline void tell(Sacred::cObject* o, uint32_t what, uint32_t value)
    {
        using Tells = uint32_t(__fastcall*)(Sacred::cObject*, void* edx, uint32_t what, uint32_t value);
        (*reinterpret_cast<Tells* const*>(o))[0x24 / 4](o, nullptr, what, value);
    }

    // The object of that number, if it is still in the world.
    inline Sacred::cObject* there(uint32_t id)
    {
        Sacred::cObjectManager* const objects = id ? Sacred::cObjectManager::instance() : nullptr;
        Sacred::cObject* const o = objects ? objects->object(id) : nullptr;
        return o && o->id == id && !(Creatures::at<uint32_t>(o, Creatures::kFlags) & Creatures::kGone) ? o : nullptr;
    }

    // What an object has just read was another's: it has this number, and belongs to that hero.
    inline void own(Sacred::cObject* o, uint32_t id, uint32_t type, const Sacred::cCreature* hero)
    {
        o->id = id;
        o->type = type;
        Creatures::put<uint8_t>(o, kPlayer, Creatures::at<uint8_t>(hero, kPlayer));
        Creatures::put<uint32_t>(o, Creatures::kFlags, Creatures::at<uint32_t>(o, Creatures::kFlags) & ~(kLent | Creatures::kGone));
    }
}
