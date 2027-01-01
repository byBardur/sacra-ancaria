// The arts that last go on when a savegame is loaded (lasting_arts.h). What is known of the game's side stands in docs/RE_NOTES.md, "What an art leaves in the
// world".
#include "game/lasting_arts.h"
#include "game/script.h"
#include "log.h"
#include "patch.h"
#include "sacred/address.h"
#include "sacred/object.h"
#include "sig.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <type_traits>
#include <unordered_map>

namespace
{
    using namespace Sacred;
    using LastingArts::Clock;

    constexpr Clock kClocks[] = {
        {"battlefog", 0x20A0, 0x20A4}, {"beherrschung", 0x20A0, 0x2540, Clock::Kind::Up, 1024}, {"bubbletrap", 0x20A0, 0x20A4}, {"burninglight", 0x20A4, 0x2534},
        {"circleofice", 0x20A0, 0x2140}, {"confusion", 0x20A0, 0x20A4}, {"dayofthetentacle", 0x20A0, 0x20A4}, {"demonfire", 0x20A0, 0x24B0},
        {"dwarf_gier", 0x20A0, 0x20A8}, {"dwarf_shield", 0x20A0, 0x20A8}, {"fireCircle", 0x20A0, 0x20A4}, {"fireskin", 0x20A0, 0x20A4},
        {"forceofhell", 0x20A0, 0x20A8}, {"groundPoison", 0x20A0, 0x20A4}, {"groundsymbol", 0x20A0, 0x2140}, {"hellFire", 0x20A0, 0x20A4},
        {"helldisk", 0x20A0, 0x20A8}, {"hellscream", 0x20A0, 0x20A4}, {"highspeed", 0x20A0, 0x2530}, {"holyconvert", 0x20A0, 0x20B0},
        {"holylight", 0x20B0, 0x2148, Clock::Kind::Share}, {"holyshield", 0x20A0, 0x20B0}, {"holywall", 0x20A0, 0x20B4}, {"hpregen", 0x20A0, 0x20A8},
        {"killerplants", 0, 0x20B0, Clock::Kind::Down}, {"lostsouls", 0x20A0, 0x20A8}, {"magicshield", 0x20A0, 0x20B4}, {"maglite", 0x20A0, 0x20A8},
        {"manaregen", 0x20A0, 0x20A8}, {"panzer", 0x20A0, 0x20A8}, {"pentagrammKiller", 0x20A0, 0x24BC}, {"plantcage", 0, 0x20BC, Clock::Kind::Down},
        {"songsfromhell", 0x20A0, 0x20A4}, {"soulcatcher", 0x28A4, 0x28A8}, {"stahl", 0x20A0, 0x20A8}, {"stoned", 0x20A0, 0x20A8}, {"transdim", 0x20A0, 0x20C0},
        {"twister", 0x20A8, 0x20C8}};

    // An effect in the world (cObjectFX): what the event that lit it brought along, whose it is and on whom, the number of its particle system, where it
    // is moved to beside whoever it follows (three floats, always 0), and the numbers of the art. kLit: it has a system.
    constexpr size_t kCode = 0x44, kFlags = 0x48, kBy = 0x54, kOn = 0x60, kSystem = 0x6E, kWay = 0x78, kBeside = 0x90, kArt = 0xE4;
    constexpr uint16_t kLit = 1;
    // Slots of its functions.
    constexpr size_t kStep = 1, kDraw = 5, kTell = 6, kKeep = 7;
    // Its particle system: where it is, what it asks of its object, and that object. And the pointers to all of them, of whoever keeps them.
    constexpr size_t kPlace = 0x08, kAsks = 0x80, kOf = 0xAC, kSystems = 0x18;

    // cEventFX: a light is put to an effect.
    struct Event
    {
        uintptr_t vtable;
        uint32_t code, by, on;
        uint32_t spot[4];
        float place[3], way[3];
        uint32_t first, second;
        uint32_t art[14];
        uint32_t flags;
    };
    static_assert(sizeof(Event) == 0x7C && offsetof(Event, place) == 0x20 && offsetof(Event, first) == 0x38 && offsetof(Event, art) == 0x40);

    // What goes into the savegame where the three zeros of kBeside are, each a whole number below 2^23: whoever takes them for floats, the game without this
    // DLL, has something like 1e-39 there, and no effect is moved by that.
    struct Kept
    {
        uint32_t mark, left, height;
    };
    constexpr uint32_t kMark = 0x5A0000, kMarkModels = 0x5B0000, kMarkBits = 0xFFFF0000;
    constexpr float kLeftOne = 1.0f / 256.0f, kHeightOne = 1.0f / 512.0f, kHeightZero = 8192.0f;
    // The two numbers of the event are small ones, how manieth of several it is; only a whirlwind has a colour there, always this one.
    constexpr uint32_t kColour = 0xFF808080, kIsColour = 0xFF;

    constexpr float kWarms = 3.0f, kWarmsBy = 0.05f;    // seconds of its beginning that are gone through at once

    // The world's units to those of a system, as the game has it: x and y along the tiles' edges to the world's pixels. What stands about somebody is reckoned in
    // those; what stands on the ground, the ice and the pits of fire with their models, in the units of the game's camera on its models, 1024 / 534 of a pixel across
    // and 1.92 * 0.447 of one down.
    constexpr float kAcross = 0.894427191f, kDown = 0.4472135955f, kModelAcross = 534.0f / 1024.0f, kModelDown = 1.0f / (1.92f * 0.4472135955f);

    uintptr_t g_table = 0, g_eventTable = 0, g_keeper = 0;
    Thiscall<void(void* keeper, uint32_t system, float seconds)> g_goesOn{};
    void(__fastcall* g_origStep)(void*, void*, uint32_t) = nullptr;
    void(__fastcall* g_origDraw)(void*, void*, uint32_t, uint32_t) = nullptr;
    void(__fastcall* g_origTell)(void*, void*, const void*) = nullptr;
    Thiscall<void(void* effect, uint32_t type)> g_givesSystem{};
    uint32_t(__fastcall* g_origKeep)(void*, void*, void*, uint32_t, uint32_t) = nullptr;
    uint32_t(__fastcall* g_origAdd)(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
    uintptr_t g_add = 0;
    bool g_quiet = false;       // an art is lit again: what it gives whoever it is on he has from the savegame

    struct Began
    {
        uint32_t code = 0, first = 0, second = 0;
    };
    struct Dark
    {
        uint32_t id = 0, type = 0;
        Kept kept{};
    };
    std::recursive_mutex g_lock;                        // a savegame is written on another thread than the world's
    std::unordered_map<uint32_t, Began> g_began;        // by the object's number
    std::unordered_map<uintptr_t, Dark> g_dark;         // read from a savegame, not lit yet
    std::atomic_bool g_anyDark = false;                 // asked for every effect in every frame

    template <class T>
    T& at(uintptr_t object, size_t offset)
    {
        return *reinterpret_cast<T*>(object + offset);
    }

    uintptr_t systemOf(uint32_t number)
    {
        const uintptr_t keeper = g_keeper ? *reinterpret_cast<const uintptr_t*>(g_keeper) : 0;
        const uintptr_t first = keeper ? at<uintptr_t>(keeper, kSystems) : 0, last = keeper ? at<uintptr_t>(keeper, kSystems + 4) : 0;
        return first && number < (last - first) / 4 ? at<uintptr_t>(first, number * 4) : 0;
    }

    // What the compiler wrote about a class before the table of its functions.
    const Clock* clockIn(uintptr_t system)
    {
        static std::unordered_map<uintptr_t, const Clock*> s_known;     // by that table: a few dozen classes
        const uintptr_t table = at<uintptr_t>(system, 0);
        const auto [found, isNew] = s_known.try_emplace(table, nullptr);
        if (isNew)
        {
            const uintptr_t locator = at<uintptr_t>(table - 4, 0);
            const char* const name = reinterpret_cast<const char*>(at<uintptr_t>(locator, 0x0C) + 8);       // ".?AVname@@"
            const char* const end = std::strstr(name, "@@");
            found->second = end && end - name > 4 ? LastingArts::clockOf({name + 4, static_cast<size_t>(end - name) - 4}) : nullptr;
        }
        return found->second;
    }

    float leftOf(uintptr_t system, const Clock& clock)
    {
        return clock.left(clock.now ? at<float>(system, clock.now) : 0.0f, at<float>(system, clock.end));
    }

    // mark 0: there is nothing to keep.
    Kept keptOf(uintptr_t fx, const cObject& object)
    {
        if (const auto dark = g_dark.find(fx); dark != g_dark.end() && dark->second.id == object.id && dark->second.type == object.type)
        {
            return dark->second.kept;
        }
        const uintptr_t system = at<uint16_t>(fx, kFlags) & kLit ? systemOf(at<uint16_t>(fx, kSystem)) : 0;
        const Clock* const clock = system && at<uint32_t>(system, kOf) == object.id ? clockIn(system) : nullptr;
        const auto began = g_began.find(object.id);
        if (!clock || began == g_began.end() || began->second.code != at<uint32_t>(fx, kCode))
        {
            return {};
        }
        const float left = leftOf(system, *clock), height = at<float>(system, kPlace + 8);
        const uint32_t first = began->second.first == kColour ? kIsColour : began->second.first, second = began->second.second;
        if (!(left > 0.1f && left < 32000.0f) || !(std::abs(height) < kHeightZero - 1.0f) || first > kIsColour || second > 0xFF)
        {
            return {};
        }
        const float down = static_cast<float>(object.x + object.y) * kDown, there = at<float>(system, kPlace + 4);
        const uint32_t mark = std::abs(there - down * kModelDown) < std::abs(there - down) ? kMarkModels : kMark;
        return {mark | second << 8 | first, static_cast<uint32_t>(left / kLeftOne), static_cast<uint32_t>((height + kHeightZero) / kHeightOne)};
    }

    uint32_t __fastcall hookKeep(void* effect, void* edx, void* stream, uint32_t write, uint32_t version)
    {
        const auto fx = reinterpret_cast<uintptr_t>(effect);
        const cObject& object = *static_cast<const cObject*>(effect);
        if (!GameScript::alone())
        {
            return g_origKeep(effect, edx, stream, write, version);
        }
        const std::lock_guard lock(g_lock);
        Kept& there = at<Kept>(fx, kBeside);
        if (static_cast<uint8_t>(write))
        {
            const Kept kept = keptOf(fx, object), was = there;
            there = kept.mark ? kept : was;
            const uint32_t size = g_origKeep(effect, edx, stream, write, version);
            there = was;
            if (kept.mark)
            {
                LOG("Lasting: {} ({}) goes into the savegame with {:.1f} s left{}", object.type, object.id, kept.left * kLeftOne,
                    (kept.mark & kMarkBits) == kMarkModels ? ", with its models" : "");
            }
            return size;
        }
        const uint32_t size = g_origKeep(effect, edx, stream, write, version);
        g_dark.erase(fx);
        if ((there.mark & kMarkBits) == kMark || (there.mark & kMarkBits) == kMarkModels)
        {
            g_dark[fx] = {object.id, object.type, there};
            there = {};
        }
        g_anyDark = !g_dark.empty();
        return size;
    }

    void lightAgain(uintptr_t fx, const cObject& object, const Kept& kept)
    {
        uint32_t number = at<uint16_t>(fx, kSystem);
        uintptr_t system = systemOf(number);
        if (!(at<uint16_t>(fx, kFlags) & kLit) || !system || at<uint32_t>(system, kOf) != object.id || !clockIn(system))
        {
            at<uint16_t>(fx, kFlags) &= ~kLit;
            g_givesSystem(reinterpret_cast<void*>(fx), object.type);
            number = at<uint16_t>(fx, kSystem);
            system = at<uint16_t>(fx, kFlags) & kLit ? systemOf(number) : 0;
        }
        const Clock* const clock = system ? clockIn(system) : nullptr;
        if (!clock)
        {
            return;
        }
        const bool models = (kept.mark & kMarkBits) == kMarkModels;
        const float x = static_cast<float>(object.x), y = static_cast<float>(object.y);
        Event event{};
        event.vtable = g_eventTable;
        event.code = at<uint32_t>(fx, kCode);
        event.by = at<uint32_t>(fx, kBy);
        event.on = at<uint32_t>(fx, kOn);
        event.place[0] = (x - y) * kAcross * (models ? kModelAcross : 1.0f);
        event.place[1] = (x + y) * kDown * (models ? kModelDown : 1.0f);
        event.place[2] = kept.height * kHeightOne - kHeightZero;
        std::memcpy(event.way, reinterpret_cast<const void*>(fx + kWay), sizeof(event.way));
        event.first = (kept.mark & 0xFF) == kIsColour ? kColour : kept.mark & 0xFF;
        event.second = kept.mark >> 8 & 0xFF;
        std::memcpy(event.art, reinterpret_cast<const void*>(fx + kArt), sizeof(event.art));

        const float left = kept.left * kLeftOne;
        g_quiet = true;
        at<uint32_t>(system, kOf) = object.id;
        std::memcpy(reinterpret_cast<void*>(system + kPlace), event.place, sizeof(event.place));
        g_origTell(reinterpret_cast<void*>(fx), nullptr, &event);
        // It would grow as when the art was cast: gone through at once, and whatever it asks of its object meanwhile it has had.
        const float whole = leftOf(system, *clock);
        for (float seconds = std::min(whole - left, kWarms); seconds > 0.0f; seconds -= kWarmsBy)
        {
            g_goesOn(*reinterpret_cast<void**>(g_keeper), number, std::min(seconds, kWarmsBy));
        }
        at<uint32_t>(system, kAsks) = 0;
        g_quiet = false;
        const float end = at<float>(system, clock->end);
        switch (clock->kind)
        {
        case Clock::Kind::Up:
            at<float>(system, clock->now) = end - left;
            break;
        case Clock::Kind::Down:
            at<float>(system, clock->end) = left;
            break;
        case Clock::Kind::Share:
            at<float>(system, clock->now) = end > 0.0f ? left / end : 0.0f;
            break;
        }
        g_began[object.id] = {event.code, event.first, event.second};
        LOG("Lasting: {} ({}) of {} on {} burns on for {:.1f} s of {:.1f}", object.type, object.id, event.by, event.on, left, whole);
    }

    // Whoever looks at it first: when it is drawn, or with its first step, the game looks for its system and throws the object away where there is none that goes.
    void wake(void* effect)
    {
        if (!g_anyDark)
        {
            return;
        }
        const std::lock_guard lock(g_lock);
        const auto fx = reinterpret_cast<uintptr_t>(effect);
        if (const auto dark = g_dark.find(fx); dark != g_dark.end())
        {
            const cObject& object = *static_cast<const cObject*>(effect);
            const Dark its = dark->second;
            g_dark.erase(dark);
            g_anyDark = !g_dark.empty();
            if (its.id == object.id && its.type == object.type)
            {
                lightAgain(fx, object, its.kept);
            }
        }
    }

    void __fastcall hookStep(void* effect, void* edx, uint32_t what)
    {
        wake(effect);
        g_origStep(effect, edx, what);
    }

    void __fastcall hookDraw(void* effect, void* edx, uint32_t a, uint32_t b)
    {
        wake(effect);
        g_origDraw(effect, edx, a, b);
    }

    void __fastcall hookTell(void* effect, void* edx, const void* event)
    {
        if (event && *static_cast<const uintptr_t*>(event) == g_eventTable)
        {
            const auto& e = *static_cast<const Event*>(event);
            const auto fx = reinterpret_cast<uintptr_t>(effect);
            const std::lock_guard lock(g_lock);
            const uintptr_t system = at<uint16_t>(fx, kFlags) & kLit ? systemOf(at<uint16_t>(fx, kSystem)) : 0;
            if (system && clockIn(system))      // not every spark
            {
                g_began[static_cast<const cObject*>(effect)->id] = {e.code, e.first, e.second};
            }
        }
        g_origTell(effect, edx, event);
    }

    uint32_t __fastcall hookAdd(void* stats, void* edx, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t g, uint32_t h)
    {
        return g_quiet ? 0 : g_origAdd(stats, edx, a, b, c, d, e, f, g, h);
    }

    const Sig::Entry kSigs[] = {
        {"an effect in the world is made", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 51 53 55 8B 6C 24 1C 56 57 55 6A 19 8B F1 6A 01 6A 01 89 74 24 20 E8 ?? ?? ?? ?? 33 DB 89 9E D0 "
                                           "00 00 00 89 5C 24 1C 89 9E D4 00 00 00 89 9E D8 00 00 00 8B 44 24 28 C7 06", 78, Sig::Take::Abs32, &g_table},   // 005A0A10
        {"an effect is lit", "8B 44 24 44 C7 02 ?? ?? ?? ?? 89 4A 38 89 42 3C 74 18 8D 7A 40 B9 0E 00 00 00 F3 A5", 6, Sig::Take::Abs32, &g_eventTable},   // 0041E23B
        {"the particle systems", "A1 ?? ?? ?? ?? 85 C0 75 44 68 24 0C 00 00", 1, Sig::Take::Abs32, &g_keeper},      // 007CC0E6
        {"a particle system goes on", "56 8B F1 E8 ?? ?? ?? ?? 8B 44 24 08 8B 4E 18 25 FF FF 00 00 8D 04 81 8B 08 85 C9 74 0A 8B 44 24 0C 8B 11 50 FF 52 08", 0, Sig::Take::Match, &g_goesOn},      // 007CC080
        {"an effect gets a particle system", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 56 8B F1 57 F6 46 48 01 0F 85 ?? ?? ?? ?? 8B 44 24 18 89 46 10", 0, Sig::Take::Match,
         &g_givesSystem},       // 005A0C50
        {"an art works on someone", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 8B 44 24 20 64 89 25 00 00 00 00 81 EC 8C 02 00 00 3D FF FF 00 00", 0, Sig::Take::Match, &g_add},      // 00582D50
    };
}

const LastingArts::Clock* LastingArts::clockOf(std::string_view name)
{
    constexpr std::string_view kFamily = "cParticleSystem_";
    const auto clock = name.starts_with(kFamily) ? std::ranges::find(kClocks, name.substr(kFamily.size()), &Clock::of) : std::end(kClocks);
    return clock == std::end(kClocks) ? nullptr : clock;
}

void LastingArts::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        LOG("Lasting: this build is another one, the arts go out when a savegame is loaded");
        return;
    }
    Patch::begin();
    const bool ok = Patch::hook(g_origAdd, g_add, &hookAdd, "an art works on someone");
    if (!Patch::commit() || !ok)
    {
        return;
    }
    const auto slot = [](size_t which, auto& original, auto hook) {
        const uintptr_t where = g_table + which * 4;
        original = *reinterpret_cast<std::remove_reference_t<decltype(original)>*>(where);
        Patch::value(where, hook);
    };
    slot(kTell, g_origTell, &hookTell);
    slot(kStep, g_origStep, &hookStep);
    slot(kDraw, g_origDraw, &hookDraw);
    slot(kKeep, g_origKeep, &hookKeep);
    LOG("Lasting: the arts that last burn on when a savegame is loaded");
}
