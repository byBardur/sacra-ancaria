#include "ui/panels/facts_game.h"
#include "ddrawrhi/device.h"
#include "ddrawrhi/surface.h"
#include "diag/layout_check.h"
#include "game/arts.h"
#include "game/creatures.h"
#include "game/language.h"
#include "game/lasting_arts.h"
#include "game/steeds.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "render/device_proxy.h"
#include "render/frame_hooks.h"
#include "render/thing_pictures.h"
#include "sacred/engine.h"
#include "sacred/object.h"
#include "sacred/render.h"
#include "sacred/text.h"
#include "settings/config/debug.h"
#include "sig.h"
#include "ui/panels/game_addr.h"
#include "ui/panels/growth.h"
#include "ui/panels/panels.h"
#include "ui/panels/windows.h"
#include "ui/panels/words.h"
#include "ui/ui_canvas.h"

#include <nvrhi/nvrhi.h>

#include <ddraw.h>
#include <d3d.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>

namespace Panels
{
    namespace
    {
#include "ui/panels/game_sigs.inc"

        using Sacred::cCreature;
        using Sacred::cObjectManager;
        using Sacred::cTextResources;

        // Where things are (docs/RE_NOTES.md, "Objects and creatures"; Sacred Gear's world.cpp, party.cpp, inventory.cpp read them the same way).
        constexpr uintptr_t kObjectId = 0x0C, kObjectType = 0x10, kObjectFlags = 0x14;
        constexpr uint32_t kGone = 0x10;                                        // freed, or parked
        constexpr uint32_t kTypes = 0x7E60;
        constexpr uintptr_t kTypeSize = 0x80, kTypeRecord = 0x18, kTypeKind = 0x2E, kTypeArt = 0x6A;
        constexpr uintptr_t kRecordCount = 0x563000, kRecords = 0x563004, kRecordSize = 0x102, kRecordKind = 0x24;
        // A creature: the text of its name, what it wears, and the block of its numbers.
        constexpr uintptr_t kName = 0x3C, kWorn = 0x1A4, kBlock = 0x3A8, kBlockSize = 0x138;
        constexpr size_t kAttributes = 0x10, kSkills = 0x24, kSkillLevels = 0x2C, kSkillMore = 0x34, kSkillPoints = 0x42, kNewSkills = 0x44, kGold = 0x46, kLevel = 0x56, kAttack = 0x5A, kDefense = 0x5E,
            kResistances = 0x66, kAdds = 0xA6, kResistanceTimes = 0xE2, kAttackTimes = 0xE6, kDefenseTimes = 0xEA, kSpellPace = 0xEE, kArtPace = 0xF2, kKnown = 0x102, kCombos = 0x10E,
            kHealthMost = 0x4D4 - kBlock, kHealth = 0x4D8 - kBlock;
        constexpr size_t kKnownSize = 0x16, kKnownKey = 0x09, kKnownWaits = 0x0A, kComboSize = 0x26;
        // The two tables of the arts: how large a record of theirs is.
        constexpr size_t kArtRecord = 0x78, kSpellRecord = Growth::kRecord;
        // An item: the records of what is in its sockets, its own values, the classes it is made for.
        constexpr uintptr_t kItemInside = 0x100, kItemValues = 0x118, kItemClasses = 0x11C;
        constexpr size_t kValuesSize = 0x82, kValuesLowest = 20;     // the lowest level somebody has to have for it
        constexpr uint32_t kEveryClass = 0xC0003F;
        // A container.
        constexpr uintptr_t kContainerSize = 0x1180, kCells = 0x18, kCellSize = 12, kColumns = 0x115C, kRows = 0x115E;
        constexpr size_t kMostCells = (kColumns - kCells) / kCellSize;

        bool copy(void* to, uintptr_t from, size_t size)
        {
            __try
            {
                std::memcpy(to, reinterpret_cast<const void*>(from), size);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        template <class T>
        bool read(uintptr_t at, T& out)
        {
            return at >= 0x10000 && copy(&out, at, sizeof(T));
        }

        template <class T>
        T get(uintptr_t at, T none = {})
        {
            T value;
            return read(at, value) ? value : none;
        }

        // Out of a copy.
        template <class T>
        T in(const uint8_t* block, size_t at)
        {
            T value;
            std::memcpy(&value, block + at, sizeof(T));
            return value;
        }

        float sane(float value, float most)
        {
            return std::isfinite(value) && value >= 0.0f && value <= most ? value : 0.0f;
        }

        uint32_t mark(const void* data, size_t size, uint32_t h = 0x811C9DC5u)
        {
            const auto* p = static_cast<const uint8_t*>(data);
            for (; size >= 4; p += 4, size -= 4)
            {
                h = (h ^ in<uint32_t>(p, 0)) * 0x01000193u;
                h ^= h >> 15;
            }
            for (; size; ++p, --size)
            {
                h = (h ^ *p) * 0x01000193u;
            }
            return h;
        }

        uintptr_t heroObject()
        {
            __try
            {
                cObjectManager* manager = cObjectManager::instance();
                return manager ? reinterpret_cast<uintptr_t>(manager->hero()) : 0;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 0;
            }
        }

        // The object with this number, 0: there is none.
        uintptr_t object(uint32_t id)
        {
            uintptr_t range[2] = {};
            if (!id || (id & 0x80000000u) || !read(reinterpret_cast<uintptr_t>(cObjectManager::instance()) + 4, range) || range[1] < range[0] || id >= (range[1] - range[0]) / 4)
            {
                return 0;
            }
            const uintptr_t o = get<uintptr_t>(range[0] + id * 4);
            return o && get<uint32_t>(o + kObjectId) == id && !(get<uint32_t>(o + kObjectFlags, kGone) & kGone) ? o : 0;
        }

        // Its record as a creature, null: it is something else.
        cCreature* creature(uintptr_t o)
        {
            __try
            {
                return o ? reinterpret_cast<Sacred::cObject*>(o)->asCreature() : nullptr;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return nullptr;
            }
        }

        uintptr_t typeAt(uint32_t type)
        {
            const uintptr_t types = get<uintptr_t>(Addr::g_pTypeManager);
            return types && type && type < kTypes ? types + type * kTypeSize : 0;
        }

        // A type that is made from another one has no kind of its own: its item record has it.
        Kind kindOf(uint32_t type)
        {
            const uintptr_t at = typeAt(type), types = get<uintptr_t>(Addr::g_pTypeManager);
            uint8_t kind = at ? get<uint8_t>(at + kTypeKind) : 0;
            if (at && !kind)
            {
                const uint32_t index = get<uint16_t>(at + kTypeRecord), count = get<uint32_t>(types + kRecordCount);
                const uintptr_t records = get<uintptr_t>(types + kRecords);
                kind = index && index < count && records ? get<uint8_t>(records + index * kRecordSize + kRecordKind) : 0;
            }
            return static_cast<Kind>(kind);
        }

        void sizeOf(uint32_t type, int& wide, int& high)
        {
            uint16_t w = 0, h = 0;
            __try
            {
                Addr::cItemType_size(nullptr, type, &w, &h);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                w = h = 0;
            }
            wide = w > 0 && w <= 8 ? w : 1;
            high = h > 0 && h <= 8 ? h : 1;
        }

        // The place a type of things goes to on the hero; `bare`: as if he wore nothing. 19: none is free, or it is not for him.
        uint32_t slotOf(uintptr_t hero, uint32_t type, bool bare)
        {
            __try
            {
                alignas(16) uint8_t who[0x600];
                if (bare)
                {
                    std::memcpy(who, reinterpret_cast<const void*>(hero), sizeof(who));
                    std::memset(who + kWorn, 0, 19 * 4);
                }
                return Addr::cCreature_equipSlot(bare ? who : reinterpret_cast<void*>(hero), type);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return 19;
            }
        }

        // What the game says of a thing or a horse: made by its own functions, into a string on its own memory, which gets it back. How long; -1: it failed.
        enum class Say : uint8_t { Thing, Inside, Horse };
        wchar_t g_said[8192];
        int say(Say what, uintptr_t about, void* record = nullptr)
        {
            __try
            {
                auto* const first = static_cast<uint16_t*>(Addr::engine_alloc(0x10));
                if (!first)
                {
                    return -1;
                }
                first[0] = 0;
                uint32_t text[3] = {reinterpret_cast<uint32_t>(first), reinterpret_cast<uint32_t>(first), reinterpret_cast<uint32_t>(first) + 0x10};
                switch (what)
                {
                case Say::Thing:
                case Say::Inside:
                {
                    // The virtual function 17 of an item; 0x5F: everything the label under the pointer has. 0x30: only what a record adds, `record` being one of those
                    // of its sockets; no name, no price, nothing of the thing's own.
                    using Label = void(__fastcall*)(void* self, void* edx, void* out, void* record, uint32_t a, uint32_t parts);
                    reinterpret_cast<Label>((*reinterpret_cast<void***>(about))[17])(reinterpret_cast<void*>(about), nullptr, text, record, 0, what == Say::Thing ? 0x5F : 0x30);
                    break;
                }
                case Say::Horse:
                    Sacred::Addr::cCreature_horseTip(reinterpret_cast<cCreature*>(about), text);
                    break;
                }
                const uint32_t have = text[1] > text[0] ? (text[1] - text[0]) / 2 : 0;
                const uint32_t n = have < 8191 ? have : 8191;
                std::memcpy(g_said, reinterpret_cast<const void*>(text[0]), n * 2);
                g_said[n] = L'\0';
                Addr::engine_free(nullptr, reinterpret_cast<void*>(text[0]), (text[2] - text[0]) >> 1);     // by its room, not by its length: the size picks the list it goes back to
                return static_cast<int>(n);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return -1;
            }
        }

        // The game's function takes a number, which it looks up by its digits; with bit 31 it is the text's own number in the table (Gear's master.cpp has one so).
        std::wstring textOf(uint32_t id)
        {
            static wchar_t s_text[8192];        // not g_said: a label that is being read may stand there
            const auto length = [](uint32_t which) {
                __try
                {
                    const wchar_t* const* const text = cTextResources::instance()->text(which);
                    const size_t n = text && text[0] && text[1] > text[0] ? static_cast<size_t>(text[1] - text[0]) : 0;
                    if (n < std::size(s_text))
                    {
                        std::memcpy(s_text, text[0], n * sizeof(wchar_t));
                        return n;
                    }
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                }
                return size_t{0};
            };
            size_t n = id ? length(id) : 0;
            n = !n && id >= Panels::Game::kNamed && id < 0x80000000u ? length(id | 0x80000000u) : n;
            return n ? plain({s_text, n}) : std::wstring();
        }

        // --- The game's objects by their classes: what the compiler wrote about them before their tables of functions.

        bool inProgram(uintptr_t at)
        {
            static const uintptr_t s_from = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            static const uintptr_t s_size = get<uint32_t>(s_from + get<uint32_t>(s_from + 0x3C) + 0x50);
            return at > s_from && at - s_from < s_size;
        }

        // "cUI_Merchant"; empty: it is no object of a class.
        std::string classOf(uintptr_t object)
        {
            const uintptr_t table = get<uintptr_t>(object), locator = inProgram(table) ? get<uintptr_t>(table - 4) : 0, type = inProgram(locator) ? get<uintptr_t>(locator + 0x0C) : 0;
            char name[48] = {};
            if (!inProgram(type) || !copy(name, type + 8, sizeof(name) - 1) || std::strncmp(name, ".?AV", 4) != 0)
            {
                return {};
            }
            const char* const end = std::strstr(name, "@@");
            return end ? std::string(name + 4, static_cast<size_t>(end - name) - 4) : std::string();
        }

        // What an art leaves in the world, a ring of fire, a wall of light, thorns, the stone a foe has turned to: an object of its own, of the class cObjectFX. Whoever cast
        // it and the record of the art; and where its particle system keeps the object's number.
        constexpr uint32_t kFirstEffect = 0x300, kLastEffect = 0x49D;
        constexpr uintptr_t kEffectBy = 0x54, kEffectRecord = 0x118, kSystemEffect = 0xAC;

        const LastingArts::Clock* clockOf(uintptr_t system)
        {
            static std::unordered_map<uintptr_t, const LastingArts::Clock*> s_known;     // by the table of its functions: a few dozen classes
            const uintptr_t table = get<uintptr_t>(system);
            if (!inProgram(table))
            {
                return nullptr;
            }
            const auto [at, isNew] = s_known.try_emplace(table, nullptr);
            if (isNew)
            {
                at->second = LastingArts::clockOf(classOf(system));
            }
            return at->second;
        }

        // 0: it is over, or has not begun.
        float leftOf(uintptr_t system, const LastingArts::Clock& clock)
        {
            const float left = clock.left(clock.now ? get<float>(system + clock.now) : 0.0f, get<float>(system + clock.end));
            return left > 0.0f && left < 36000.0f ? left : 0.0f;
        }

        // The art whose record this is; 0: it is none.
        int artOfRecord(uintptr_t record)
        {
            const auto in = [&](const auto& first, const auto& end, size_t size) {
                return first.address && end.address && record >= first.address && record < end.address && (record - first.address) % size == 0;
            };
            return in(Addr::abilityTable1First, Addr::abilityTable1End, kArtRecord) || in(Addr::abilityTable2First, Addr::abilityTable2End, kSpellRecord) ? get<uint16_t>(record) : 0;
        }

        struct Effect
        {
            int art;                // by its place on the page
            float left;
        };

        // What there is in the world of someone's arts, as far as it lasts. By the particle systems, a few dozen at a time, and not by the objects.
        std::vector<Effect> effectsOf(uint32_t who)
        {
            static std::vector<uintptr_t> s_systems;
            std::vector<Effect> found;
            const uintptr_t all = Addr::particleSystems.address ? get<uintptr_t>(Addr::particleSystems) : 0;
            uintptr_t range[2] = {};
            if (!all || !read(all + 0x18, range) || range[1] <= range[0] || range[1] - range[0] > 0x10000)
            {
                return found;
            }
            s_systems.resize((range[1] - range[0]) / 4);
            if (!copy(s_systems.data(), range[0], s_systems.size() * 4))
            {
                return found;
            }
            for (const uintptr_t system : s_systems)
            {
                const LastingArts::Clock* const clock = system ? clockOf(system) : nullptr;
                const uintptr_t effect = clock ? object(get<uint32_t>(system + kSystemEffect)) : 0;
                const uint32_t type = effect ? get<uint32_t>(effect + kObjectType) : 0;
                if (type < kFirstEffect || type > kLastEffect || get<uint32_t>(effect + kEffectBy) != who)
                {
                    continue;
                }
                const int art = clock->art ? clock->art : artOfRecord(get<uintptr_t>(effect + kEffectRecord));
                const float left = art ? leftOf(system, *clock) : 0.0f;
                if (left > 0.0f)
                {
                    found.push_back({pageArt(Growth::whose(art)), left});
                }
            }
            return found;
        }

        // The container whose cells a page of a window shows (its grid is at +0x154); -1: none.
        int shownBy(uintptr_t page)
        {
            const uintptr_t grid = page ? get<uintptr_t>(page + 0x154) : 0, all = get<uintptr_t>(Addr::g_pInventory);
            const uint32_t number = grid ? get<uint16_t>(grid + 0x1160, 0xFFFF) : 0xFFFF;
            return all && number < 32 && grid == all + number * kContainerSize ? static_cast<int>(number) : -1;
        }

        // Every object below one of the game's windows, as far as `is` it (and where it stands: step.parent, # child or + member) says no: its children, what its
        // members point at, and theirs. What was met on the way, for the log.
        template <class Is>
        std::string walk(const void* window, Is is)
        {
            constexpr uintptr_t kFirst = 0x78, kLast = 0x400;
            std::string met;
            std::vector<uintptr_t> now = {reinterpret_cast<uintptr_t>(window)}, seen = now;
            for (int step = 0; step < 3; ++step)
            {
                std::vector<uintptr_t> next;
                const auto meet = [&](uintptr_t object, size_t from, uintptr_t offset, const char* how) {
                    if (object < 0x10000 || object & 3 || seen.size() >= 400 || std::find(seen.begin(), seen.end(), object) != seen.end())
                    {
                        return false;
                    }
                    const std::string name = classOf(object);
                    if (!name.starts_with("cUI_"))
                    {
                        return false;
                    }
                    const std::string where = Fmt::format("{}.{}{}{:x}", step, from, how, offset);
                    if (met.size() < 1500)
                    {
                        met += " " + where + "=" + name.substr(4);
                    }
                    seen.push_back(object);
                    next.push_back(object);
                    return is(object, where);
                };
                for (size_t i = 0; i < now.size(); ++i)
                {
                    uintptr_t children[2] = {};
                    if (read(now[i] + kFirst, children) && children[1] > children[0] && (children[1] - children[0]) / 4 <= 256)
                    {
                        for (uintptr_t at = children[0]; at < children[1]; at += 4)
                        {
                            if (meet(get<uintptr_t>(at), i, (at - children[0]) / 4, "#"))
                            {
                                return met;
                            }
                        }
                    }
                    for (uintptr_t offset = kFirst; offset < kLast; offset += 4)
                    {
                        if (meet(get<uintptr_t>(now[i] + offset), i, offset, "+"))
                        {
                            return met;
                        }
                    }
                }
                now = std::move(next);
            }
            return met;
        }

        // For who looks at the windows in the game ([Debug] UiTrace): a label as the game wrote it, once.
        void note(const char* of, std::wstring_view label)
        {
            static std::vector<uint32_t> s_seen;
            if (!Config::debug.uiTrace || s_seen.size() >= 3000)
            {
                return;
            }
            const uint32_t is = mark(label.data(), label.size() * sizeof(wchar_t));
            if (std::find(s_seen.begin(), s_seen.end(), is) == s_seen.end())
            {
                s_seen.push_back(is);
                LOG("Panels: label of {}: {}", of, readable(label, 700));
            }
        }

        // Which of the smith's three buttons gives such an art, and its level, 0 to 5; -1: it is none of his. Those for weapons have types of their own.
        int workOf(uint32_t type, int& level)
        {
            constexpr std::pair<uint32_t, int> kFirst[] = {{8000, 0}, {8010, 0}, {8020, 1}, {8036, 1}, {8030, 2}, {8042, 2}};
            for (const auto& [first, button] : kFirst)
            {
                if (type >= first && type < first + 6)
                {
                    level = static_cast<int>(type - first);
                    return button;
                }
            }
            return -1;
        }

        // Models by the type of a thing, 0: the loader has none. The game loads those of what is in the backpack when it shows that; the book may be opened before. These are
        // ours until the windows close, the thing stays as it is (so Sacred Gear draws things that only its own windows have: src/gear/items/itemicon.cpp).
        std::map<uint32_t, std::array<uint32_t, 2>> g_ourModels;

        bool canLoad()
        {
            return Addr::modelLoader_instance.address && Addr::modelLoader_load.address && Addr::cTypeManager_modelName.address && Addr::cTypeManager_modelDescription.address &&
                Addr::modelRenderer_free.address;
        }

        bool loadModels(uint32_t type, uint32_t (&models)[2])
        {
            __try
            {
                void* const types = *Addr::g_pTypeManager;
                void* const loader = Addr::modelLoader_instance();
                const char* const name = types && loader && type && type < kTypes ? Addr::cTypeManager_modelName(types, type) : nullptr;
                return name && name[0] && Addr::modelLoader_load(loader, name, models, Addr::cTypeManager_modelDescription(types, type)) && models[0];
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        void freeModels(const std::array<uint32_t, 2>& models)
        {
            __try
            {
                if (void* const renderer = Addr::modelRenderer_instance())
                {
                    Addr::modelRenderer_free(renderer, models[0], models[1]);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
        }

        // They come from the disk: one in a frame.
        bool modelsFor(uint32_t type, uint32_t (&models)[2])
        {
            // Not by the source's ticks, which stand still while none of the game's windows is open.
            static ULONGLONG s_last = 0;
            const ULONGLONG now = GetTickCount64();
            auto found = g_ourModels.find(type);
            if (found == g_ourModels.end())
            {
                if (now == s_last || g_ourModels.size() >= 64 || !canLoad())
                {
                    return false;
                }
                s_last = now;
                uint32_t fresh[2] = {};
                const bool has = loadModels(type, fresh);
                if (!has)
                {
                    LOG("Panels: the game has no models for the figure of type {}", type);
                }
                found = g_ourModels.insert({type, {has ? fresh[0] : 0, has ? fresh[1] : 0}}).first;
            }
            models[0] = found->second[0];
            models[1] = found->second[1];
            return models[0] != 0;
        }

        uint32_t classBit(int kind)
        {
            return kind >= 1 && kind <= 6 ? 1u << (kind - 1) : kind == 7 ? 0x20u : kind == 8 ? 0x400000u : kind == 9 ? 0x800000u : 0u;
        }

        class Game final : public Source
        {
        public:
            uint32_t version() override { return m_version; }
            int language() override { return m_language; }

            const std::wstring& word(uint32_t text) override
            {
                const auto [at, fresh] = m_words.try_emplace(text);
                if (fresh)
                {
                    at->second = textOf(text);
                }
                return at->second;
            }

            const Hero* hero() override { return m_hero.kind ? &m_hero : nullptr; }

            const Thing* thing(uint32_t id) override
            {
                const auto found = m_things.find(id);
                if (found != m_things.end())
                {
                    found->second.seen = m_tick;
                    return &found->second.thing;
                }
                Kept* const met = meet(id, 0);
                return met ? &met->thing : nullptr;
            }

            const Thing* labelled(uint32_t id)
            {
                const auto found = m_things.find(id);
                const uintptr_t o = object(id);
                Kept* const kept = found != m_things.end() && (!o || found->second.mark == markOf(o)) ? &found->second : o ? meet(id, 0) : nullptr;
                if (!kept)
                {
                    return nullptr;
                }
                kept->seen = m_tick;
                if (!kept->told)
                {
                    tell(*kept);
                }
                return &kept->thing;
            }

            uint32_t wornAt(Place place) override { return place > Place::None && place < Place::count ? m_worn[static_cast<size_t>(place)] : 0; }

            Place placeOf(const Thing& t) override
            {
                if (!m_object || !worn(t.kind))
                {
                    return Place::None;
                }
                if (t.kind == Kind::HorseArmor)
                {
                    return Place::Mount;
                }
                // Of rings and amulets the first that is free. A weapon is held against the one in the hand, though the other hand may be free.
                uint32_t slot = slotOf(m_object, t.type, sortOf(t.kind) == Sort::Weapons);
                slot = slot < 19 ? slot : slotOf(m_object, t.type, true);
                if (Config::debug.uiTrace)
                {
                    static std::vector<uint32_t> s_told;
                    if (s_told.size() < 200 && std::find(s_told.begin(), s_told.end(), t.type) == s_told.end())
                    {
                        s_told.push_back(t.type);
                        LOG("Panels: a thing of type {} goes to place {}", t.type, slot);
                    }
                }
                return slot < 19 ? static_cast<Place>(slot) : Place::None;
            }

            int freeSockets() override
            {
                int n = 0;
                for (const uint32_t id : m_worn)
                {
                    const Thing* const t = id ? thing(id) : nullptr;
                    n += t ? t->socketsFree() : 0;
                }
                return n;
            }

            uint32_t runeOf(int art) override
            {
                for (const Live::Held& held : contents(static_cast<int>(m_hero.id)))
                {
                    const Thing* const t = thing(held.id);
                    if (t && t->kind == Kind::Rune && t->art && pageArt(t->art) == pageArt(art) && t->usable)
                    {
                        return held.id;
                    }
                }
                return 0;
            }

            // At any level, by how they grow (growth.h). Once the game has shown its label of the art these are the rows and the words of the label; one that isn't known
            // to grow, or not like this, has only the two levels that stand there.
            std::vector<Line> artNumbers(int which, int level) override
            {
                const int art = artNow(which);
                std::vector<Line> out;
                int n = 0;
                if (const auto told = m_told.find(art); told != m_told.end())
                {
                    for (const Said& said : told->second.rows)
                    {
                        const std::wstring none, &there = level == told->second.level ? said.now : level == told->second.level + 1 ? said.next : none;
                        const std::wstring value = said.grows && grown(*said.grows, level, n) ? Growth::with(said.next.empty() ? said.now : said.next, n) : there;
                        if (!value.empty())
                        {
                            out.push_back({said.label, value});
                        }
                    }
                    return out;
                }
                for (const Growth::Row& row : Growth::of(art))
                {
                    if (row.word && trusted(row) && grown(row, level, n))
                    {
                        if (std::wstring name = nameOf(row); !name.empty())
                        {
                            out.push_back({std::move(name), Growth::with(row.shape, n)});
                        }
                    }
                }
                return out;
            }

            float artRecharge(int art, int level, float* more) override
            {
                const uintptr_t at = record(art);
                const float first = !at ? 0.0f : isSpell(art) ? get<uint16_t>(at + 0x3E) : get<float>(at + 0x40);
                const float step = !at ? 0.0f : isSpell(art) ? get<uint16_t>(at + 0x40) : get<float>(at + 0x44);
                const Arts::Recharge is = Arts::recharge(art, {first, step});
                if (more)
                {
                    *more = is.step * 0.5f;
                }
                return at && level > 0 ? sane(is.first + is.step * static_cast<float>(level), 100000.0f) : 0.0f;
            }

            std::wstring artName(int art) override
            {
                const uintptr_t at = record(art);
                return at ? word(get<uint32_t>(at + 4)) : std::wstring();
            }

            std::wstring artSays(int art) override
            {
                // For what she does by night the Vampiress has a note of the game's makers there: what she does by day is the same.
                const uintptr_t at = record(m_hero.kind == 6 || m_hero.kind == 7 ? pageArt(art) : art);
                return at ? word(get<uint32_t>(at + 8)) : std::wstring();
            }

            // The game's own page has the last word on what stands there.
            int artNow(int art) override
            {
                const auto there = art == pageArt(art) ? m_there.find(art) : m_there.end();
                return there != m_there.end() ? there->second : Source::artNow(art);
            }

            Picture foe() override { return m_foe.picture; }

            const std::vector<Line>* detail(Detail of) override
            {
                const std::vector<Line>& lines = m_details[static_cast<size_t>(of)];
                return lines.empty() ? nullptr : &lines;
            }

            const Thing* work(int button) override
            {
                return button >= 0 && button < 3 && !m_works[static_cast<size_t>(button)].name.empty() ? &m_works[static_cast<size_t>(button)] : nullptr;
            }

            Picture workDisc(int button) override { return button >= 0 && button < 3 ? m_workDiscs[static_cast<size_t>(button)].picture : Picture(); }

            // His horse is in a place of his while he rides it. On foot the two of them only know of each other.
            uint32_t mount() const
            {
                constexpr uintptr_t kOther = 0x570;
                const uint32_t ridden = m_worn[static_cast<size_t>(Place::Mount)];
                const uintptr_t hero = ridden ? 0 : heroObject();
                const uint32_t left = hero ? get<uint32_t>(hero + kOther) : 0;
                const uintptr_t o = left ? object(left) : 0;
                return ridden ? ridden : o && get<uint32_t>(o + kOther) == get<uint32_t>(hero + kObjectId) ? left : 0;
            }

            uint32_t barding() override
            {
                const uint32_t which = mount();
                const uintptr_t o = which ? object(which) : 0;
                return o ? get<uint32_t>(o + kWorn) : 0;        // the first of its places, whatever ENG 0054ACC0 says it goes to
            }

            const Thing* horse(uint32_t id) override
            {
                const uint32_t which = id ? id : mount();
                cCreature* const of = creature(object(which));
                if (!of)
                {
                    return nullptr;
                }
                Horse& h = m_horses[which];
                const uint32_t level = Creatures::at<uint16_t>(of, Creatures::kLevel), worn = Creatures::at<uint32_t>(of, Creatures::kWorn);
                if (h.thing.name.empty() || h.level != level || h.worn != worn || m_tick - h.read > 600)        // it learns, and is dressed, while it is known here
                {
                    h.read = m_tick;
                    h.level = level;
                    h.worn = worn;
                    const int n = say(Say::Horse, reinterpret_cast<uintptr_t>(of));
                    Thing t;
                    t.id = which;
                    t.type = of->type;
                    if (n > 0)
                    {
                        note("a horse", {g_said, static_cast<size_t>(n)});
                        describeHorse(t, {g_said, static_cast<size_t>(n)}, word(Panels::Game::Price));
                    }
                    h.thing = std::move(t);
                }
                return h.thing.name.empty() ? nullptr : &h.thing;
            }

            // --- What the frame and the game's own windows bring.

            const std::vector<Live::Held>& contents(int container)
            {
                static const std::vector<Live::Held> none;
                const auto found = m_containers.find(container);
                return found == m_containers.end() ? none : found->second.things;
            }

            // Not so long after the last frame that another game may have been loaded: whether that still has the models we got isn't known.
            bool atOnce() const { return GetTickCount() - m_lastly < 250; }

            void rest()
            {
                if (atOnce() && m_object && heroObject() == m_object)
                {
                    for (const auto& [type, models] : g_ourModels)
                    {
                        if (models[0])
                        {
                            freeModels(models);
                        }
                    }
                }
                g_ourModels.clear();
            }

            void refresh(std::span<const int> containers, std::span<const uint32_t> things, uint32_t hovered)
            {
                ++m_tick;
                if (!atOnce())
                {
                    g_ourModels.clear();
                }
                m_lastly = GetTickCount();
                if (const int now = Language::ofOurs(Language::code()); now != m_language || !m_version)
                {
                    m_language = now;
                    m_words.clear();
                    forget();
                }
                const uintptr_t o = heroObject();
                const uint32_t id = o ? get<uint32_t>(o + kObjectId) : 0, kind = o ? get<uint32_t>(o + kObjectType) : 0;
                if (o != m_object || id != m_id || (kind != static_cast<uint32_t>(m_hero.kind) && o))
                {
                    forget();
                    m_object = o;
                    m_id = id;
                }
                if (!o || !readHero(o, static_cast<int>(kind)))
                {
                    return;
                }
                m_watched.clear();
                for (const uint32_t worn : m_worn)
                {
                    if (worn)
                    {
                        m_watched.push_back({worn, 0});
                    }
                }
                // What his mount wears, or a card told nothing of it until it had lain in the backpack once.
                if (const uint32_t on = barding())
                {
                    m_watched.push_back({on, 0});
                }
                look(static_cast<int>(id));
                for (const int container : containers)
                {
                    look(container);
                }
                for (const uint32_t thing : things)
                {
                    if (thing)
                    {
                        m_watched.push_back({thing, 0});
                    }
                }
                watch(hovered);
            }

            void hear(const Live::Heard& heard)
            {
                if (heard == m_heard)
                {
                    return;
                }
                m_heard = heard;
                listened(m_hero);
                ++m_version;
            }

            void hearFoe(const Picture& picture) { see(m_foe, picture); }

            void hearDetail(Detail of, const std::vector<Line>& lines)
            {
                std::vector<Line>& mine = m_details[static_cast<size_t>(of)];
                if (!std::equal(lines.begin(), lines.end(), mine.begin(), mine.end(), [](const Line& a, const Line& b) { return a.label == b.label && a.value == b.value; }))
                {
                    mine = lines;
                    ++m_version;
                    std::wstring all;
                    for (const Line& l : lines)
                    {
                        all += l.label + L" = " + l.value + L"\n";
                    }
                    note("a row of the sheet", all);
                }
            }

            void hearArt(int art, std::wstring_view label)
            {
                if (int& there = m_there[pageArt(art)]; there != art)
                {
                    there = art;
                    ++m_version;
                }
                const uint32_t is = mark(label.data(), label.size() * sizeof(wchar_t));
                Told& told = m_told[art];
                if (told.mark == is)
                {
                    return;
                }
                note("an art", label);
                told = {};
                told.mark = is;
                // The name, what it does, his level and its numbers, "Next level" and its numbers.
                const std::wstring level = word(Panels::Game::Current) + L" " + word(Panels::Game::Level);
                std::vector<Line> all = lines(label);
                const Hero::Known* const known = m_hero.art(art);
                told.level = known ? known->whole() : 0;
                bool next = !told.level;
                for (size_t i = 1; i < all.size(); ++i)
                {
                    Line& l = all[i];
                    int n = 0;
                    if (l.label == word(Panels::Game::NextLevel))
                    {
                        next = true;
                    }
                    else if (l.label == level && Growth::numberIn(l.value, n) && n > 0)
                    {
                        told.level = n;
                        next = false;
                    }
                    else if (counts(l))
                    {
                        gather(l);
                        auto said = std::find_if(told.rows.begin(), told.rows.end(), [&](const Said& s) { return s.label == l.label && (next ? s.next : s.now).empty(); });
                        said = said == told.rows.end() ? told.rows.insert(said, Said{l.label}) : said;
                        (next ? said->next : said->now) = l.value;
                    }
                }
                readAdds(m_object + kBlock);
                // Levels out of what he wears: the label may count them in the numbers and not in the level it names.
                if (known && told.level != known->whole() && !agrees(art, told))
                {
                    const int said = std::exchange(told.level, known->whole());
                    told.level = agrees(art, told) ? told.level : said;
                }
                compare(art, told);
                ++m_version;
            }

            bool heardArt(int art) const { return m_told.contains(art); }
            bool isArt(int art) { return record(art) != 0; }

            void hearThing(uint32_t type, uint32_t model0, uint32_t model1)
            {
                for (size_t i = 0; i < m_worn.size(); ++i)
                {
                    if (m_worn[i] && m_wornTypes[i] == type)
                    {
                        m_wornModels[i] = {m_tick, model0, model1};
                    }
                }
            }

            // He has it on, or his mount: the game loads its models for the window alone that shows it.
            bool wears(uint32_t id) { return id && (std::find(m_worn.begin(), m_worn.end(), id) != m_worn.end() || id == barding() || Steeds::wears(id)); }

            // Those the game has drawn it with in this frame: a frame later they may be gone.
            bool wornModels(uint32_t id, uint32_t (&models)[2]) const
            {
                const size_t place = static_cast<size_t>(std::find(m_worn.begin(), m_worn.end(), id) - m_worn.begin());
                if (!id || place >= m_worn.size() || m_wornModels[place].tick != m_tick)
                {
                    return false;
                }
                models[0] = m_wornModels[place].model0;
                models[1] = m_wornModels[place].model1;
                return true;
            }

            // By its name, which is the label's first line; by the longest name in that line; by what the game says the art does.
            int artOf(std::wstring_view label)
            {
                constexpr size_t kSentence = 24;        // so much of one is needed
                const auto bare = [](std::wstring s) {
                    std::erase_if(s, [](wchar_t c) { return c == L' ' || c == L'\u00A0'; });
                    return s;
                };
                const std::wstring name = title(label);
                std::wstring all;
                const auto named = [&](const std::wstring& own) {
                    return own.empty() ? size_t{0} : own == name ? size_t{1000} : own.size() >= 3 && name.find(own) != std::wstring::npos ? own.size() : size_t{0};
                };
                // How far the label goes along with it: some begin alike.
                const auto told = [&](const std::wstring& own) {
                    const size_t from = own.size() < kSentence ? std::wstring::npos : all.find(own.substr(0, kSentence));
                    size_t n = from == std::wstring::npos ? 0 : kSentence;
                    while (n && n < own.size() && from + n < all.size() && own[n] == all[from + n])
                    {
                        ++n;
                    }
                    return n + (n && n == own.size());
                };
                int found = 0;
                size_t most = 0;
                for (const bool byName : {true, false})
                {
                    for (const auto& [art, at] : table())
                    {
                        if (!(get<uint32_t>(at + (isSpell(art) ? 0x8Cu : 0x70u)) & classBit(m_hero.kind)))
                        {
                            continue;
                        }
                        const size_t fits = byName ? named(artName(art)) : told(bare(word(get<uint32_t>(at + 8))));
                        // Some that go two by two have one name: the one he has now.
                        const Hero::Known* const known = m_hero.art(art);
                        if (fits && (fits > most || (fits == most && known && known->id == art)))
                        {
                            found = art;
                            most = fits;
                        }
                    }
                    if (found)
                    {
                        break;
                    }
                    all = bare(plain(label));
                }
                return found;
            }

            // The smith's arts: six of six levels each, three for weapons and three for armour. In a socket of armour the game keeps the one for weapons: here it
            // is called what he calls it.
            static constexpr uint32_t kWorks[2][3] = {{8000, 8020, 8030}, {8010, 8036, 8042}};
            static uint32_t workIn(uint32_t type, bool armour)
            {
                for (size_t i = 0; armour && i < std::size(kWorks[0]); ++i)
                {
                    if (type >= kWorks[0][i] && type < kWorks[0][i] + 6)
                    {
                        return kWorks[1][i] + type - kWorks[0][i];
                    }
                }
                return type;
            }

            // The label doesn't say what it is called. That is the text of its kind.
            void hearWork(int button, bool armour, std::wstring_view label)
            {
                const size_t i = static_cast<size_t>(button);
                const uint32_t is = mark(label.data(), label.size() * sizeof(wchar_t)) + armour;
                if (button < 0 || button > 2 || (m_workMarks[i] == is && !m_works[i].name.empty()))
                {
                    return;
                }
                m_workMarks[i] = is;
                note("a work of the smith's", label);
                const std::wstring levelWord = word(Panels::Game::Level), lowest = word(Panels::Game::LowestLevel), to = word(Panels::Game::To);
                int level = 1;
                for (const Line& l : lines(label))
                {
                    level = l.label == levelWord ? static_cast<int>(std::wcstol(l.value.c_str(), nullptr, 10)) : level;
                }
                Thing work;
                work.type = kWorks[armour][i] + static_cast<uint32_t>(std::clamp(level, 1, 6) - 1);
                describeWork(work, label, word(work.type), to, {levelWord, lowest});
                setRight(work.lines);
                if (!work.lines.empty())
                {
                    m_works[i] = std::move(work);
                    ++m_version;
                }
            }

            void hearWorkDisc(int button, const Picture& picture)
            {
                if (button >= 0 && button < 3)
                {
                    see(m_workDiscs[static_cast<size_t>(button)], picture);
                }
            }

        private:
            struct Kept
            {
                Thing thing;
                uint32_t mark = 0, seen = 0;
                int where = 0;              // its container; 0: worn, or none that is looked at
                bool told = false;          // its label was read
            };
            struct Container
            {
                std::vector<uint8_t> cells;     // as the game has them
                std::vector<Live::Held> things;
            };
            struct Horse
            {
                Thing thing;
                uint32_t read = 0, level = 0, worn = 0;
            };
            // A picture of the game's, with its texture kept for as long as it is shown.
            struct Seen
            {
                Picture picture;
                nvrhi::TextureHandle kept;
            };
            void see(Seen& seen, const Picture& picture)
            {
                if (!(picture == seen.picture))
                {
                    seen = {picture, picture.texture};
                    ++m_version;
                }
            }

            // What the game's label of an art said: a row with what it has for his level and for the next, and how it is known to grow.
            struct Said
            {
                std::wstring label, now, next;
                const Growth::Row* grows = nullptr;
            };
            struct Told
            {
                uint32_t mark = 0;
                int level = 0;                                  // his, 0: he can't do it yet
                std::vector<Said> rows;
            };

            void forget()
            {
                m_hero = {};
                m_worn = {};
                m_things.clear();
                m_containers.clear();
                m_horses.clear();
                m_told.clear();
                m_there.clear();
                m_heard = {};
                m_foe = {};
                m_details = {};
                m_works = {};
                m_workMarks = {};
                m_workDiscs = {};
                m_object = 0;
                m_id = 0;
                m_whole = true;
                ++m_version;
            }

            // --- The hero.

            void listened(Hero& h) const
            {
                h.experience = m_heard.experience;
                h.hit = m_heard.hit;
                h.weapon = m_heard.weapon;
                h.arts = m_heard.arts;
                h.attributePoints = m_heard.attributePoints;
            }

            bool readHero(uintptr_t o, int kind)
            {
                uint8_t b[kBlockSize];
                std::array<uint32_t, 19> worn = {};
                if (kind < 1 || kind > 9 || !copy(b, o + kBlock, sizeof(b)) || !read(o + kWorn, worn))
                {
                    if (m_hero.kind)
                    {
                        forget();
                    }
                    return false;
                }
                if (worn != m_worn)
                {
                    m_worn = worn;
                    m_wornModels = {};
                    std::string all;
                    for (size_t i = 0; i < worn.size(); ++i)
                    {
                        const uintptr_t at = worn[i] ? object(worn[i]) : 0;
                        m_wornTypes[i] = at ? get<uint32_t>(at + kObjectType) : 0;
                        all += Config::debug.uiTrace && at ? Fmt::format(" {}: {} ({});", i, worn[i], m_wornTypes[i]) : std::string();
                    }
                    if (Config::debug.uiTrace)
                    {
                        LOG("Panels: he has on:{}", all);
                    }
                    m_whole = true;
                    ++m_version;
                }
                Hero& h = m_next;
                h.id = m_id;
                h.kind = kind;
                h.name = textOf(get<uint32_t>(o + kName));      // not by word(): it has the same number in every game, whoever he is
                h.level = in<uint16_t>(b, kLevel);
                for (size_t i = 0; i < 6; ++i)
                {
                    h.attributes[i] = in<uint16_t>(b, kAttributes + i * 2);
                }
                h.skillPoints = in<uint16_t>(b, kSkillPoints);
                h.newSkills = in<uint16_t>(b, kNewSkills);
                h.skills.clear();
                for (size_t i = 0; i < 8; ++i)
                {
                    if (b[kSkills + i] > 0 && b[kSkills + i] < 0x32)
                    {
                        h.skills.push_back({b[kSkills + i], std::min(b[kSkillLevels + i] + b[kSkillMore + i], 255), b[kSkillMore + i]});
                    }
                }
                h.health = in<int32_t>(b, kHealth);
                h.healthMost = in<int32_t>(b, kHealthMost);
                h.gold = in<int32_t>(b, kGold);
                h.attack = sane(in<float>(b, kAttack), 1e7f);
                h.attackTimes = sane(in<float>(b, kAttackTimes), 1e4f);
                h.defense = sane(in<float>(b, kDefense), 1e7f);
                h.defenseTimes = sane(in<float>(b, kDefenseTimes), 1e4f);
                h.artPace = sane(in<float>(b, kArtPace), 1e4f);
                h.spellPace = sane(in<float>(b, kSpellPace), 1e4f);
                readResistances(b, h);
                readArts(b, h);
                readCombos(b, h);
                listened(h);
                if (readAdds(o + kBlock))
                {
                    m_told.clear();
                    ++m_version;
                }
                if (!(h == m_hero))
                {
                    // What a thing's label says hangs on these.
                    if (h.level != m_hero.level || h.attributes != m_hero.attributes || h.skills != m_hero.skills)
                    {
                        m_whole = true;
                        for (auto& [id, kept] : m_things)
                        {
                            kept.told = false;
                        }
                    }
                    if (h.known != m_hero.known || h.attributes != m_hero.attributes || h.skills != m_hero.skills)
                    {
                        m_told.clear();
                        m_there.clear();
                    }
                    m_hero = h;
                    Growth::reckon(m_adds, m_hero);
                    ++m_version;
                }
                return true;
            }

            // What he adds to the four kinds of damage of his weapons, and behind them of his spells. True: it isn't what it was.
            bool readAdds(uintptr_t block)
            {
                std::array<std::array<float, 4>, 2> now = {};
                if (!read(block + kAdds, now))
                {
                    return false;
                }
                for (std::array<float, 4>& four : now)
                {
                    for (float& f : four)
                    {
                        f = sane(f, 1e4f);
                    }
                }
                const bool arms = std::exchange(m_adds.arms, now[0]) != now[0], magic = std::exchange(m_adds.magic, now[1]) != now[1];
                return arms || magic;
            }

            // Of each kind: its own times a factor of all four, to which his things add for the one or the other (their bonuses 805 to 808).
            void readResistances(const uint8_t* b, Hero& h) const
            {
                float more[4] = {};
                for (const uint32_t id : m_worn)
                {
                    uint8_t values[kValuesSize];
                    const uintptr_t o = id ? object(id) : 0;
                    if (!o || id == m_worn[static_cast<size_t>(Place::Mount)] || !copy(values, o + kItemValues, sizeof(values)))
                    {
                        continue;
                    }
                    for (size_t i = 0; i < 8; ++i)
                    {
                        const uint32_t code = in<uint16_t>(values, 74 + i * 4);
                        if (code >= 805 && code <= 808)
                        {
                            more[code - 805] += in<int16_t>(values, 106 + i * 2);
                        }
                    }
                }
                const float times = in<float>(b, kResistanceTimes);
                for (size_t i = 0; i < 4; ++i)
                {
                    const float value = in<float>(b, kResistances + i * 4) * (times + more[i] / 100.0f);
                    h.resistances[i] = std::isfinite(value) && value >= 0.0f && value < 1e6f ? static_cast<int>(std::lround(value)) : -1;
                }
            }

            // For a test: is an art's recharge with what he has learned the one that the game has?
            void check(const Hero& h, const Hero::Known& k)
            {
                float half = 0.0f;
                const float table = artRecharge(k.id, k.level, &half), ours = h.learned(k.id, table + half * static_cast<float>(k.more));
                static std::unordered_map<int, float> s_said;
                if (float& said = s_said[k.id]; std::fabs(std::exchange(said, k.recharge) - k.recharge) > 0.005f)
                {
                    LOG("Windows: art {} of level {}+{}: {:.3f} s in the table, {:.3f} here, {:.3f} in the game{}", k.id, k.level, k.more, table, ours, k.recharge,
                        std::fabs(ours - k.recharge) > 0.005f * k.recharge ? ", NOT THE SAME" : "");
                }
            }

            void readArts(const uint8_t* b, Hero& h)
            {
                h.known.clear();
                const auto from = in<uintptr_t>(b, kKnown), to = in<uintptr_t>(b, kKnown + 4);
                uint8_t all[kKnownSize * 128];
                const size_t size = to > from ? to - from : 0;
                if (!from || size > sizeof(all) || size % kKnownSize || !copy(all, from, size))
                {
                    return;
                }
                for (size_t at = 0; at < size; at += kKnownSize)
                {
                    const int art = in<uint16_t>(all, at + 4), level = all[at + 6], more = all[at + 7], key = all[at + kKnownKey];
                    if (art && level && record(art))
                    {
                        h.known.push_back({art, level, more, sane(in<float>(all, at + kKnownWaits), 100000.0f), key <= 6 ? key : 0});
                        if (Config::debug.uiTrace)
                        {
                            check(h, h.known.back());
                        }
                    }
                }
            }

            void readCombos(const uint8_t* b, Hero& h)
            {
                h.combos = {};
                const auto from = in<uintptr_t>(b, kCombos), to = in<uintptr_t>(b, kCombos + 4);
                uint8_t all[kComboSize * 4];
                const size_t size = to > from ? std::min<size_t>(to - from, sizeof(all)) : 0;
                if (!from || size % kComboSize || !copy(all, from, size))
                {
                    return;
                }
                for (size_t slot = 0; slot * kComboSize < size; ++slot)
                {
                    const uint8_t* const c = all + slot * kComboSize;
                    Hero::Combo& combo = h.combos[slot];
                    for (size_t i = 0; i < 4; ++i)
                    {
                        const int art = static_cast<int>(in<uint32_t>(c, 2 + i * 4) & 0xFFFF), level = in<uint16_t>(c, 0x12 + i * 2);
                        if (art && record(art))
                        {
                            combo.steps.push_back({art, level});
                        }
                    }
                    // How much it needs, what a second brings of that, how far it is: 17, 1.27, and 17 again 13.4 seconds after it was made.
                    const float needs = in<float>(c, 0x1A), pace = in<float>(c, 0x1E), has = in<float>(c, 0x22);
                    if (!combo.steps.empty() && needs > 0.0f && needs < 1e5f && pace > 0.01f && pace < 1e3f && std::isfinite(has))
                    {
                        combo.recharge = needs / pace;
                        combo.left = std::ceil(std::max(needs - has, 0.0f) / pace);
                    }
                }
            }

            // --- The things.

            // A thing by its object, without its label.
            // Is it for him: his class, a place for it on him, his level. With the next level, or another game, the answer is another one: it is asked at every look (watch), or
            // what was too much for him once stays red for as long as the game is open. True: it isn't what it was.
            bool judge(Thing& t, uintptr_t o)
            {
                const uint32_t bit = classBit(m_hero.kind), classes = get<uint32_t>(o + kItemClasses) & kEveryClass;
                bool his = !classes || !bit || (classes & bit), early = false;
                if (t.kind == Kind::Rune)
                {
                    const uintptr_t art = record(t.art);
                    his = art && (get<uint32_t>(art + (isSpell(t.art) ? 0x8Cu : 0x70u)) & bit);
                }
                else if (his && worn(t.kind))
                {
                    his = slotOf(m_object, t.type, true) < 19;
                    early = his && m_hero.level < get<uint8_t>(o + kItemValues + kValuesLowest);
                }
                const bool was = std::exchange(t.usable, his && !early), soon = std::exchange(t.early, early);
                return was != t.usable || soon != early;
            }

            Kept* meet(uint32_t id, int where)
            {
                const uintptr_t o = object(id);
                const uint32_t type = o ? get<uint32_t>(o + kObjectType) : 0;
                const Kind kind = type ? kindOf(type) : Kind::None;
                if (kind == Kind::None)
                {
                    return nullptr;
                }
                Kept& kept = m_things[id];
                Thing t;
                t.id = id;
                t.type = type;
                t.kind = kind;
                sizeOf(type, t.wide, t.high);
                uint8_t values[kValuesSize] = {};
                copy(values, o + kItemValues, sizeof(values));
                for (size_t i = 0; i < 8; ++i)
                {
                    t.sockets[i] = values[12 + i] >= 1 && values[12 + i] <= 4 ? values[12 + i] : 0;
                }
                // The first ones stand first in the window's row of them.
                std::stable_partition(t.sockets.begin(), t.sockets.end(), [](uint8_t s) { return s != 0; });
                if (kind == Kind::Rune)
                {
                    t.art = get<uint16_t>(typeAt(type) + kTypeArt);
                    // The Dwarf's rune of Greed has none there: only what it adds to in a socket says which art it is.
                    t.art = t.art ? t.art : in<uint16_t>(values, 74);
                }
                judge(t, o);
                kept.mark = markOf(o);
                kept.where = where;
                kept.seen = m_tick;
                kept.told = false;
                // Its old name stands until the new label is there.
                t.name = kept.thing.name;
                t.color = kept.thing.color;
                kept.thing = std::move(t);
                return &kept;
            }

            static uint32_t markOf(uintptr_t o)
            {
                uint8_t values[kValuesSize] = {};
                copy(values, o + kItemValues, sizeof(values));
                uint32_t h = mark(values, sizeof(values), get<uint32_t>(o + kObjectType));
                uintptr_t inside[2] = {};
                read(o + kItemInside, inside);
                uint8_t all[kValuesSize * 8];
                const size_t size = inside[1] > inside[0] ? std::min<size_t>(inside[1] - inside[0], sizeof(all)) : 0;
                return size && copy(all, inside[0], size) ? mark(all, size, h) : h;
            }

            void tell(Kept& kept)
            {
                kept.told = true;
                const uintptr_t o = object(kept.thing.id);
                const int n = o ? say(Say::Thing, o) : -1;
                if (n > 0)
                {
                    note(Config::debug.uiTrace ? Fmt::format("thing {}", kept.thing.id).c_str() : "", {g_said, static_cast<size_t>(n)});
                    kept.thing.socketsTaken = 0;
                    describe(kept.thing, {g_said, static_cast<size_t>(n)}, word(Panels::Game::Price));
                    setRight(kept.thing.lines);
                    tellInside(kept.thing, o);
                }
                else if (!m_failed)
                {
                    m_failed = true;
                    LOG("Panels: the game's label of thing {} (type {}) can't be read", kept.thing.id, kept.thing.type);
                }
            }

            // Of what lies in a socket the game keeps its type and its values: it draws the one, and adds the others to those of the thing.
            void tellInside(Thing& t, uintptr_t o)
            {
                t.inside.clear();
                uintptr_t records[2] = {};
                read(o + kItemInside, records);
                for (uintptr_t at = records[0]; at && at + kValuesSize <= records[1] && t.inside.size() < t.sockets.size(); at += kValuesSize)
                {
                    uint8_t record[kValuesSize];
                    const uint32_t type = copy(record, at, sizeof(record)) ? in<uint32_t>(record, 0) : 0;
                    if (!type || !typeAt(type))
                    {
                        continue;
                    }
                    Inside inside;
                    inside.type = type;
                    inside.kind = kindOf(type);
                    sizeOf(type, inside.wide, inside.high);
                    inside.name = word(workIn(type, t.kind != Kind::Weapon));
                    if (const int n = say(Say::Inside, o, record); n > 0)
                    {
                        note(Config::debug.uiTrace ? Fmt::format("a thing of type {} in {}", type, t.id).c_str() : "", {g_said, static_cast<size_t>(n)});
                        inside.lines = lines({g_said, static_cast<size_t>(n)});
                        std::erase_if(inside.lines, [](const Line& l) { return l.label.empty() && l.value.empty(); });
                        setRight(inside.lines);
                    }
                    t.inside.push_back(std::move(inside));
                }
            }

            void look(int container)
            {
                Container& c = m_containers[container];
                const uintptr_t all = get<uintptr_t>(Addr::g_pInventory), at = all ? all + static_cast<uintptr_t>(container) * kContainerSize : 0;
                const size_t columns = at ? get<uint16_t>(at + kColumns) : 0, rows = at ? get<uint16_t>(at + kRows) : 0;
                std::vector<uint8_t>& cells = m_cells;
                cells.assign(columns * rows <= kMostCells ? columns * rows * kCellSize : 0, 0);
                if (!cells.empty() && !copy(cells.data(), at + kCells, cells.size()))
                {
                    cells.clear();
                }
                if (cells != c.cells)
                {
                    c.cells = cells;
                    c.things.clear();
                    for (size_t i = 0; i * kCellSize < cells.size(); ++i)
                    {
                        const uint8_t* const cell = cells.data() + i * kCellSize;
                        if (const uint32_t id = in<uint32_t>(cell, 0); id && (cell[4] & 1))
                        {
                            c.things.push_back({id, static_cast<int>(i % columns), static_cast<int>(i / columns), std::max<int>(cell[5], 1), std::max<int>(cell[6], 1)});
                        }
                    }
                    m_whole = true;
                    ++m_version;
                }
                for (const Live::Held& held : c.things)
                {
                    m_watched.push_back({held.id, container});
                }
            }

            // Of the things that lie there now: some of them are looked at every frame, all of them after something has moved. Their labels take their time.
            void watch(uint32_t hovered)
            {
                const size_t n = m_watched.size(), some = m_whole ? n : std::min<size_t>(n, 24);
                m_whole = false;
                bool changed = false;
                for (size_t i = 0; i < some; ++i)
                {
                    m_turn = m_turn + 1 < n ? m_turn + 1 : 0;
                    const auto& [id, where] = m_watched[m_turn];
                    const auto found = m_things.find(id);
                    const uintptr_t o = object(id);
                    if (found == m_things.end())
                    {
                        changed = (o && meet(id, where)) || changed;
                    }
                    else if (o && (found->second.where != where || found->second.mark != markOf(o)))
                    {
                        changed = meet(id, where) || changed;
                    }
                    else if (o)
                    {
                        changed = judge(found->second.thing, o) || changed;
                    }
                }
                if (const auto over = m_things.find(hovered); over != m_things.end() && !over->second.told)
                {
                    tell(over->second);
                    changed = true;
                }
                int left = 4;
                bool waiting = false;
                for (const auto& [id, where] : m_watched)
                {
                    const auto found = m_things.find(id);
                    if (found == m_things.end())
                    {
                        continue;
                    }
                    found->second.seen = m_tick;
                    if (!found->second.told)
                    {
                        if (left-- <= 0)
                        {
                            waiting = true;
                            break;
                        }
                        tell(found->second);
                        m_news = true;
                    }
                }
                // The names are for the search: it is laid out anew when all of them are there.
                if (m_news && (!waiting || m_tick % 16 == 0))
                {
                    m_news = false;
                    changed = true;
                }
                if (m_tick % 256 == 0)
                {
                    std::erase_if(m_things, [&](const auto& kept) { return m_tick - kept.second.seen > 1024; });
                }
                m_version += changed ? 1 : 0;
            }

            // --- The arts.

            const std::map<int, uintptr_t>& table()
            {
                if (m_table.empty())
                {
                    const auto add = [&](uintptr_t from, uintptr_t to, size_t size) {
                        for (uintptr_t at = from; from && at + size <= to && at < from + size * 512; at += size)
                        {
                            if (const int art = get<int16_t>(at); art > 0)
                            {
                                m_table.emplace(art, at);
                            }
                        }
                    };
                    add(Addr::abilityTable1First, Addr::abilityTable1End, kArtRecord);
                    add(Addr::abilityTable2First, Addr::abilityTable2End, kSpellRecord);
                }
                return m_table;
            }

            uintptr_t record(int art)
            {
                const auto found = table().find(art);
                return found == table().end() ? 0 : found->second;
            }

            // A number of an art: with a value, and neither its level nor its recharge, which are written elsewhere. What it is said to do may have colons too.
            bool counts(const Line& l)
            {
                return std::any_of(l.value.begin(), l.value.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }) && l.label != word(Panels::Game::Regeneration) && l.label != word(Panels::Game::Level) && !l.label.ends_with(word(Panels::Game::Level));
            }

            // What a row is called: "Damage", "Attack on allies", "Damage (physical, magic)". One of the game's words is a sentence: "Foe will be pushed back.: 15".
            std::wstring typed(std::wstring name, uint8_t types)
            {
                while (!name.empty() && (name.back() == L'.' || name.back() == L'\u3002'))
                {
                    name.pop_back();
                }
                std::wstring all;
                for (uint32_t i = 0; i < 4; ++i)
                {
                    all += types >> i & 1u ? (all.empty() ? L" (" : L", ") + Words::within(word(Panels::Game::Physical + i)) : std::wstring();
                }
                return name + all + (all.empty() ? L"" : L")");
            }
            std::wstring nameOf(const Growth::Row& row)
            {
                std::array<uint8_t, Growth::kRecord> record;
                const std::wstring& name = word(row.word);
                return name.empty() || !recordOf(row, record) ? std::wstring() : typed(row.tail ? name + L" " + word(row.tail) : name, Growth::types(row, record));
            }

            // As the game's label has the damage of a spell, "27 = 18+0+9+0", all of it and what of that is physical, fire, magic and poison: the first alone, the
            // others go into its name. And "15s" with a space, like the recharge beside it.
            void gather(Line& l)
            {
                int all = 0, part[4] = {}, end = 0;
                if (std::swscanf(l.value.c_str(), L"%d = %d+%d+%d+%d%n", &all, &part[0], &part[1], &part[2], &part[3], &end) == 5 && static_cast<size_t>(end) == l.value.size())
                {
                    l.label = typed(l.label, static_cast<uint8_t>((part[0] != 0) | (part[1] != 0) << 1 | (part[2] != 0) << 2 | (part[3] != 0) << 3));
                    l.value = std::to_wstring(all);
                }
                else
                {
                    l.label = typed(std::move(l.label), 0);
                    if (const size_t n = l.value.size(); n > 1 && l.value[n - 1] == L's' && l.value[n - 2] >= L'0' && l.value[n - 2] <= L'9')
                    {
                        l.value.insert(n - 1, 1, L' ');
                    }
                }
            }

            bool recordOf(const Growth::Row& row, std::array<uint8_t, Growth::kRecord>& to)
            {
                const uintptr_t at = record(row.from);
                to = {};
                return at && copy(to.data(), at, isSpell(row.from) ? kSpellRecord : kArtRecord);
            }

            bool grown(const Growth::Row& row, int level, int& n)
            {
                std::array<uint8_t, Growth::kRecord> record;
                return recordOf(row, record) && Growth::number(row, record, m_adds, level, n);
            }

            // How far a number of the label is from what we know it to be; -1: it can't be told.
            int apart(const Growth::Row& row, const std::wstring& text, int level)
            {
                int there = 0, n = 0;
                return Growth::numberIn(text, there) && grown(row, level, n) ? std::abs(n - there) : -1;
            }
            // Both levels of a row of the label, the worse of the two.
            int apart(const Growth::Row& row, const Said& said, int level)
            {
                const int now = said.now.empty() ? 0 : apart(row, said.now, level), next = said.next.empty() ? 0 : apart(row, said.next, level + 1);
                return now < 0 || next < 0 ? -1 : std::max(now, next);
            }

            // Not after a label of the game's has said something else: of this art, or of two others that are reckoned like it. Then only the labels are to be believed.
            bool trusted(const Growth::Row& row) const
            {
                int others = 0;
                for (const Wrong& w : m_wrong)
                {
                    others += w.hero == m_hero.kind && w.kind == row.kind ? (w.art == row.art ? 2 : 1) : 0;
                }
                return others < 2;
            }

            // Whether all rows of the label that we have a word for are as we know them at the level it is said to be of.
            bool agrees(int art, const Told& told)
            {
                const std::span<const Growth::Row> all = Growth::of(art);
                return std::all_of(told.rows.begin(), told.rows.end(), [&](const Said& said) {
                    const auto one = std::find_if(all.begin(), all.end(), [&](const Growth::Row& row) { return row.word && nameOf(row) == said.label; });
                    return one == all.end() || apart(*one, said, told.level) == 0;
                });
            }

            // Which row of the label is which of those we know to grow: the one of its name, if the numbers are right. Those of another name have to have the numbers of
            // both levels and be the only ones, and for the rows that we have no word for that is all there is to go by.
            void compare(int art, Told& told)
            {
                std::vector<const Growth::Row*> all;
                for (const Growth::Row& row : Growth::of(art))
                {
                    all.push_back(&row);
                }
                for (const bool byName : {true, false})
                {
                    for (Said& said : told.rows)
                    {
                        const auto is = [&](const Growth::Row* row) {
                            return byName ? row->word && nameOf(*row) == said.label : !said.now.empty() && !said.next.empty() && apart(*row, said, told.level) == 0;
                        };
                        const auto one = said.grows ? all.end() : std::find_if(all.begin(), all.end(), is);
                        if (one == all.end() || (!byName && std::find_if(one + 1, all.end(), is) != all.end()))
                        {
                            continue;
                        }
                        const Growth::Row& row = **one;
                        const int off = apart(row, said, told.level);
                        said.grows = off == 0 ? &row : nullptr;
                        if (off != 0)
                        {
                            // One more or less is how it was rounded.
                            const Wrong wrong = {m_hero.kind, art, row.kind};
                            if (off != 1 && std::find(m_wrong.begin(), m_wrong.end(), wrong) == m_wrong.end())
                            {
                                m_wrong.push_back(wrong);
                            }
                            LOG("Panels: art {}, level {}: {} says {} / {}, which is not how it is known to grow (kind {}, off by {})", art, told.level, readable(said.label, 60),
                                readable(said.now, 30), readable(said.next, 30), static_cast<int>(row.kind), off);
                        }
                        all.erase(one);
                    }
                }
            }

            uint32_t m_version = 0, m_tick = 0, m_lastly = 0, m_id = 0;
            uintptr_t m_object = 0;
            int m_language = 0;
            struct Wrong
            {
                int hero, art;
                Growth::Kind kind;
                bool operator==(const Wrong&) const = default;
            };
            std::vector<Wrong> m_wrong;                         // what the game's labels have contradicted, by the class of the hero
            Growth::Adds m_adds;
            bool m_whole = true, m_news = false, m_failed = false;
            size_t m_turn = 0;
            Hero m_hero, m_next;
            std::array<uint32_t, 19> m_worn = {}, m_wornTypes = {};
            struct Models
            {
                uint32_t tick = 0, model0 = 0, model1 = 0;
            };
            std::array<Models, 19> m_wornModels;
            std::unordered_map<uint32_t, std::wstring> m_words;
            std::unordered_map<uint32_t, Kept> m_things;
            std::map<int, Container> m_containers;
            std::vector<uint8_t> m_cells;
            std::vector<std::pair<uint32_t, int>> m_watched;    // the thing, its container
            std::map<uint32_t, Horse> m_horses;
            std::map<int, uintptr_t> m_table;
            std::map<int, Told> m_told;
            std::map<int, int> m_there;                         // by the art of the page: which of the two its disc was
            Live::Heard m_heard;
            Seen m_foe;
            std::array<std::vector<Line>, static_cast<size_t>(Detail::count)> m_details;
            std::array<Thing, 3> m_works;
            std::array<uint32_t, 3> m_workMarks = {};
            std::array<Seen, 3> m_workDiscs;
        };

        Game g_game;

        // --- The figure of a thing.

        // What the game's model renderer changes of the device and doesn't put back (Sacred Gear's itemicon.cpp).
        struct Snapshot
        {
            static constexpr int kStages = 2, kStageStates = 32;
            static constexpr int kStates[] = {7, 8, 9, 10, 14, 15, 16, 19, 20, 22, 23, 24, 25, 26, 27, 28, 29, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48};
            static constexpr D3DTRANSFORMSTATETYPE kMatrices[] = {D3DTRANSFORMSTATE_WORLD, D3DTRANSFORMSTATE_VIEW, D3DTRANSFORMSTATE_PROJECTION};

            explicit Snapshot(IDirect3DDevice7* d) : device(d), flags(Addr::renderFlags_instance())
            {
                for (size_t i = 0; i < std::size(kStates); ++i)
                {
                    has[i] = SUCCEEDED(device->GetRenderState(static_cast<D3DRENDERSTATETYPE>(kStates[i]), &state[i]));
                }
                for (int s = 0; s < kStages; ++s)
                {
                    for (int t = 1; t < kStageStates; ++t)
                    {
                        hasStage[s][t] = SUCCEEDED(device->GetTextureStageState(s, static_cast<D3DTEXTURESTAGESTATETYPE>(t), &stage[s][t]));
                    }
                    device->GetTexture(s, &texture[s]);
                }
                for (size_t i = 0; i < 3; ++i)
                {
                    hasMatrix[i] = SUCCEEDED(device->GetTransform(kMatrices[i], &matrix[i]));
                }
                hasViewport = SUCCEEDED(device->GetViewport(&viewport));
                word = flags ? get<uint32_t>(reinterpret_cast<uintptr_t>(flags) + 4) : 0;
            }

            ~Snapshot()
            {
                // The game's own flags first: setting one sets states of the device, and those come after.
                const uint32_t now = flags ? get<uint32_t>(reinterpret_cast<uintptr_t>(flags) + 4, word) : word;
                for (uint32_t bit = 1; bit; bit <<= 1)
                {
                    if ((now ^ word) & bit)
                    {
                        Addr::renderFlags_set(flags, bit, word & bit ? 1 : 0);
                    }
                }
                for (int s = 0; s < kStages; ++s)
                {
                    for (int t = 1; t < kStageStates; ++t)
                    {
                        if (hasStage[s][t])
                        {
                            device->SetTextureStageState(s, static_cast<D3DTEXTURESTAGESTATETYPE>(t), stage[s][t]);
                        }
                    }
                    device->SetTexture(s, texture[s]);
                    if (texture[s])
                    {
                        texture[s]->Release();
                    }
                }
                for (size_t i = 0; i < std::size(kStates); ++i)
                {
                    if (has[i])
                    {
                        device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(kStates[i]), state[i]);
                    }
                }
                for (size_t i = 0; i < 3; ++i)
                {
                    if (hasMatrix[i])
                    {
                        device->SetTransform(kMatrices[i], &matrix[i]);
                    }
                }
                if (hasViewport)
                {
                    device->SetViewport(&viewport);
                }
            }

            Snapshot(const Snapshot&) = delete;
            Snapshot& operator=(const Snapshot&) = delete;

            IDirect3DDevice7* device;
            void* flags;
            uint32_t word = 0;
            bool has[std::size(kStates)] = {}, hasStage[kStages][kStageStates] = {}, hasMatrix[3] = {}, hasViewport = false;
            DWORD state[std::size(kStates)] = {}, stage[kStages][kStageStates] = {};
            IDirectDrawSurface7* texture[kStages] = {};
            D3DMATRIX matrix[3] = {};
            D3DVIEWPORT7 viewport = {};
        };

        bool drawModel(IDirect3DDevice7* device, const uint32_t (&models)[2], uint32_t type, uint32_t rarity, int x, int y, float scale)
        {
            __try
            {
                Addr::renderFlags_set(Addr::renderFlags_instance(), 1, 0);      // no depth test, as the backpack begins
                void* const renderer = Addr::modelRenderer_instance();
                if (!renderer)
                {
                    return false;
                }
                Addr::modelRenderer_drawItem(renderer, device, models[0], models[1], x, y, type, scale, 0, rarity, 0, 0);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        // One of ours (game/things.h) as it is painted, where its model would be.
        bool drawPainted(IDirect3DDevice7* device, int kind, int x, int y, float scale)
        {
            int wide = 1, high = 1;
            const float cell = 32.0f * scale * Things::large(kind), seen = cell * UiCanvas::placement().scale;
            IDirectDrawSurface7* const picture = ThingPictures::of(device, kind, seen > 72.0f ? 0 : seen > 36.0f ? 1 : 2, &wide, &high);
            if (!picture)
            {
                return false;
            }
            struct Corner
            {
                float x, y, z, w;
                D3DCOLOR color;
                float u, v;
            };
            const float w = cell * static_cast<float>(wide), h = cell * static_cast<float>(high), left = static_cast<float>(x) - 0.5f * w, top = static_cast<float>(y) - 0.5f * h;
            Corner corners[4];
            for (int i = 0; i < 4; ++i)
            {
                const float u = static_cast<float>(i & 1), v = static_cast<float>(i >> 1);
                corners[i] = {left + u * w, top + v * h, 0.0f, 1.0f, 0xFFFFFFFF, u, v};
            }
            constexpr std::pair<D3DRENDERSTATETYPE, DWORD> kHow[] = {{D3DRENDERSTATE_ZENABLE, D3DZB_FALSE}, {D3DRENDERSTATE_ZWRITEENABLE, FALSE}, {D3DRENDERSTATE_ALPHATESTENABLE, FALSE},
                {D3DRENDERSTATE_ALPHABLENDENABLE, TRUE}, {D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA}, {D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA},
                {D3DRENDERSTATE_CULLMODE, D3DCULL_NONE}, {D3DRENDERSTATE_FOGENABLE, FALSE}, {D3DRENDERSTATE_SPECULARENABLE, FALSE}};
            constexpr std::pair<D3DTEXTURESTAGESTATETYPE, DWORD> kStage[] = {{D3DTSS_COLOROP, D3DTOP_SELECTARG1}, {D3DTSS_COLORARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAOP, D3DTOP_SELECTARG1},
                {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ADDRESS, D3DTADDRESS_CLAMP}, {D3DTSS_MAGFILTER, D3DTFG_LINEAR}, {D3DTSS_MINFILTER, D3DTFN_LINEAR}, {D3DTSS_TEXCOORDINDEX, 0}};
            for (const auto& [state, value] : kHow)
            {
                device->SetRenderState(state, value);
            }
            for (const auto& [state, value] : kStage)
            {
                device->SetTextureStageState(0, state, value);
            }
            device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
            device->SetTexture(0, picture);
            const Panels::Ours ours;
            return SUCCEEDED(device->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, corners, 4, 0));
        }

        // The game draws a thing in one of its windows.
        void __fastcall drawnItem(void* renderer, void*, void* device, uint32_t model0, uint32_t model1, int x, int y, uint32_t type, float scale, int a8, uint32_t flags, int a10,
            int a11)
        {
            if (leavesThingOut())
            {
                return;
            }
            if (const int kind = Things::shown(type, model0, model1); kind >= 0 && device)
            {
                Snapshot snapshot(static_cast<IDirect3DDevice7*>(device));
                if (drawPainted(static_cast<IDirect3DDevice7*>(device), kind, x, y, scale))
                {
                    g_game.hearThing(type, model0, model1);
                    return;
                }
            }
            Addr::modelRenderer_drawItem(renderer, device, model0, model1, x, y, type, scale, a8, flags, a10, a11);
            g_game.hearThing(type, model0, model1);
        }

    }

    // The function itself stays as it is, only its calls lead by drawnItem: Sacred Gear looks for its first bytes, and hooks it there.
    int Live::listenToThings()
    {
        const uintptr_t to = Addr::modelRenderer_drawItem.address, base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        int calls = 0;
        for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
        {
            const uintptr_t first = base + section->VirtualAddress, size = section->Misc.VirtualSize;
            if (to < first || to - first >= size)
            {
                continue;
            }
            for (uintptr_t at = first; at + 5 <= first + size; ++at)
            {
                if (*reinterpret_cast<const uint8_t*>(at) == 0xE8 && at + 5 + in<int32_t>(reinterpret_cast<const uint8_t*>(at), 1) == to)
                {
                    calls += Patch::redirectCall(at, reinterpret_cast<const void*>(&drawnItem));
                }
            }
        }
        return calls;
    }

    bool Live::install()
    {
        size_t missing = Sig::resolve(kGameSigs);
        for (const uintptr_t extra : {Addr::modelLoader_instance.address, Addr::modelLoader_load.address, Addr::cTypeManager_modelName.address, Addr::cTypeManager_modelDescription.address,
            Addr::modelRenderer_free.address})
        {
            missing -= extra ? 0 : 1;       // without these the figure of a rune may be missing, no more
        }
        missing -= Addr::guiImages.address ? 0 : 1;     // and without this the potions that last
        missing -= Addr::particleSystems.address ? 0 : 1;       // and without this what an art left in the world
        missing -= Addr::cStats_artKey.address ? 0 : 1;         // and without this an art keeps its key until another one gets it
        const bool own = Sacred::Addr::g_pObjectManager.address && Sacred::Addr::cObjectManager_hero.address && Sacred::Addr::textResources_instance.address &&
            Sacred::Addr::textResources_get.address && Sacred::Addr::cCreature_horseTip.address && Sacred::Addr::rtDynamicCast.address;
        if (missing || !own)
        {
            LOG("Panels: {} of the game's functions and tables were not found in this build: its windows stay as they are", missing + (own ? 0 : 1));
        }
        else
        {
            LOG("Panels: the game draws its things from {} places", listenToThings());
        }
        return !missing && own;
    }

    const std::vector<Live::Held>& Live::contents(int container)
    {
        return g_game.contents(container);
    }

    Live::Stalls Live::stallsOf(const void* window)
    {
        Stalls stalls;
        const std::string all = walk(window, [&](uintptr_t object, const std::string&) {
            const uintptr_t pages = get<uintptr_t>(object + 0x78), end = get<uintptr_t>(object + 0x7C);
            if (end <= pages || (end - pages) % 0x18 || (end - pages) / 0x18 < 3 || (end - pages) / 0x18 > 8)
            {
                return false;
            }
            for (size_t i = 0; i < 3; ++i)
            {
                stalls.containers[i] = shownBy(get<uintptr_t>(pages + i * 0x18 + 0x14));
            }
            stalls.tabs = std::all_of(stalls.containers.begin(), stalls.containers.end(), [](int c) { return c > 16; }) ? reinterpret_cast<const void*>(object) : nullptr;
            return stalls.tabs != nullptr;
        });
        static bool s_told[2] = {};
        if (window && !std::exchange(s_told[stalls.tabs != nullptr], true))
        {
            LOG("Panels: the merchant's stalls {}:{}", stalls.tabs ? Fmt::format("show the containers {}, {}, {}", stalls.containers[0], stalls.containers[1], stalls.containers[2]) :
                "were not found, his window stays the game's", all);
        }
        return stalls;
    }

    namespace
    {
        // The stats of a creature hold what works on it: records of 0x20 bytes, each with what it is, how much, the seconds left (less than 0: for good) and the art it
        // comes from. An art may have more than one.
        namespace Works
        {
            constexpr uintptr_t kAll = 0x11A, kEach = 0x20, kLeft = 0x18, kArt = 0x1C;

            // From the first to behind the last; nothing: both are 0.
            std::array<uintptr_t, 2> on(uintptr_t creature)
            {
                uintptr_t range[2] = {};
                const bool any = read(creature + kBlock + kAll, range) && range[0] && range[1] >= range[0] && (range[1] - range[0]) % kEach == 0 && range[1] - range[0] <= 128 * kEach;
                return any ? std::array{range[0], range[1]} : std::array<uintptr_t, 2>{};
            }
        }

        // Some arts work on nobody but those they are meant for: the Wood Elf's Transformation, which makes beasts of them, the Gladiator's Awe, the Vampiress' bite and kiss
        // and the Dark Elf's kick, which leaves one stunned.
        constexpr int kAwe = 1014;
        constexpr int kOnFoes[] = {36, kAwe, 1031, 1033, 1042};

        // Awe has no record there. It pushes a foe back and has him stand still, and for how long is in the creature itself, with the number of whoever pushed him. A blow
        // that makes one reel uses the same place, but for 3 seconds at most: so it has to begin with more, and while he is still being pushed. `known`: it has.
        float leftOfAwe(uintptr_t foe, uint32_t hero, bool known)
        {
            constexpr uintptr_t kState = 0x200, kFor = 0x204, kPassed = 0x208, kPushedBy = 0x259;
            constexpr uint32_t kPushed = 0x20000, kStands = 0x40000;
            constexpr float kReels = 3.0f;
            const uint32_t state = get<uint32_t>(foe + kState);
            const float left = get<float>(foe + kFor) - get<float>(foe + kPassed);
            return (state & kStands) && get<uint32_t>(foe + kPushedBy) == hero && (known || ((state & kPushed) && left > kReels)) ? left : 0.0f;
        }

        // How much longer such an art works on anybody, seconds; 0: on nobody. Who is in the picture is looked at, and whoever has it is followed by his number from then
        // on, for some leave the picture.
        float leftOnFoes(int art, uint32_t hero)
        {
            static std::map<int, std::vector<uint32_t>> s_foes;
            std::vector<uint32_t>& foes = s_foes[art];
            const size_t followed = foes.size();
            Sacred::cEngine* const engine = Sacred::Layout::worldPick() ? FrameHooks::engine() : nullptr;
            if (Sacred::cWorldView* const view = engine ? engine->worldView() : nullptr)
            {
                constexpr ptrdiff_t kMost = 4096;
                EnterCriticalSection(&view->pickLock);
                const Sacred::PickEntry *p = view->pickBegin, *const end = view->pickEnd;
                for (; p && p < end && end - p <= kMost; ++p)
                {
                    if (p->id != hero && std::find(foes.begin(), foes.end(), p->id) == foes.end())
                    {
                        foes.push_back(p->id);
                    }
                }
                LeaveCriticalSection(&view->pickLock);
            }
            float longest = 0.0f;
            size_t still = 0;
            for (size_t i = 0; i < foes.size(); ++i)
            {
                const uintptr_t foe = object(foes[i]);
                float left = 0.0f;
                if (foe && creature(foe) && art == kAwe)
                {
                    left = leftOfAwe(foe, hero, i < followed);
                }
                else if (foe && creature(foe))
                {
                    const auto [first, end] = Works::on(foe);
                    for (uintptr_t at = first; at < end; at += Works::kEach)
                    {
                        left = std::max(left, pageArt(get<int>(at + Works::kArt)) == art ? get<float>(at + Works::kLeft) : 0.0f);
                    }
                }
                if (left > 0.0f && left < 36000.0f)
                {
                    longest = std::max(longest, left);
                    foes[still++] = foes[i];
                }
            }
            foes.resize(still);
            return longest;
        }
    }

    int Live::keyOf(int art)
    {
        const uintptr_t hero = heroObject();
        const uintptr_t from = hero ? get<uintptr_t>(hero + kBlock + kKnown) : 0, to = hero ? get<uintptr_t>(hero + kBlock + kKnown + 4) : 0;
        for (uintptr_t at = from; from && at + kKnownSize <= to && at < from + 128 * kKnownSize; at += kKnownSize)
        {
            if (get<uint16_t>(at + 4) == art)
            {
                return get<uint8_t>(at + kKnownKey);
            }
        }
        return 0;
    }

    void Live::freeKey(int art)
    {
        constexpr uint32_t kNone = 0x10E;
        if (const uintptr_t hero = heroObject(); hero && Addr::cStats_artKey.address)
        {
            Addr::cStats_artKey(reinterpret_cast<void*>(hero + kBlock), static_cast<uint32_t>(art), kNone);
        }
    }

    std::vector<Live::Lasting> Live::lasting(int& kind)
    {
        using Works::kEach, Works::kLeft, Works::kArt;
        std::vector<Lasting> out;
        const uintptr_t hero = heroObject();
        kind = hero ? static_cast<int>(get<uint32_t>(hero + kObjectType)) : 0;
        if (!hero)
        {
            return out;
        }
        const std::array<uintptr_t, 2> range = Works::on(hero);
        const auto his = [&](int art) { return std::any_of(artRows(kind).begin(), artRows(kind).end(), [&](const std::vector<int>& r) { return std::find(r.begin(), r.end(), art) != r.end(); }); };
        static std::string s_told;
        std::string told;
        struct Part
        {
            int art;
            float glow, does;   // seconds: the one, and the longest of the rest
        };
        constexpr int kGlow = 0x22;
        std::vector<Part> parts;
        // Of all the potions two last: the blue one, with which he learns faster, and the black one, which the undead fear. The number in the place of the art is another.
        constexpr int kPotion = 0x21, kBlack = 4, kBlue = 5, kBlueBottle = 177, kBlackBottle = 179;
        std::vector<Lasting> potions;
        // The Vampiress' form of the night. In the place of the art it has a clock that goes round and round: now and then that was the number of one of her arts,
        // whose disc came up for a moment, and the form itself had none.
        constexpr int kNight = 0x16, kTurnIntoVampire = 1022;
        for (uintptr_t at = range[0]; at < range[1]; at += kEach)
        {
            const float left = get<float>(at + kLeft);
            const int id = get<int>(at) == kNight ? kTurnIntoVampire : static_cast<int>(get<uint32_t>(at + kArt)), art = pageArt(id);
            if (Config::debug.uiTrace)
            {
                told += Fmt::format(" {}/{}/{}/{:.2f}", id, get<int>(at), get<int>(at + 4), get<float>(at + 0x14)) + (left > 0.0f ? "" : " for good");
            }
            if (const int which = get<int>(at + 4); get<int>(at) == kPotion && (which == kBlack || which == kBlue))
            {
                const int bottle = which == kBlue ? kBlueBottle : kBlackBottle;
                const auto there = std::find_if(potions.begin(), potions.end(), [&](const Lasting& l) { return l.image == bottle; });
                if (left > 0.0f && left < 36000.0f)
                {
                    Lasting& potion = there == potions.end() ? potions.emplace_back(0, 0.0f, bottle) : *there;
                    potion.left = std::max(potion.left, left);
                }
                continue;
            }
            if (!(left > 0.0f) || left > 36000.0f || !his(art))
            {
                continue;
            }
            const auto there = std::find_if(parts.begin(), parts.end(), [&](const Part& p) { return p.art == art; });
            Part& part = there == parts.end() ? parts.emplace_back(art, 0.0f, 0.0f) : *there;
            float& longest = get<int>(at) == kGlow ? part.glow : part.does;
            longest = std::max(longest, left);
        }
        // An art begins in two steps: with the gesture its glow, and when the gesture is done, up to two seconds later, what it is good for. Each lasts as long as
        // the other, so what shines on the hero goes out with the last of them, and the seconds are those of the second step: from the first on they went 31, 30
        // and 31 again. An art that is nothing but a glow is told when nothing has come after it for so long.
        constexpr ULONGLONG kGesture = 2500;
        struct Glowing
        {
            int art;
            ULONGLONG since;
        };
        static std::vector<Glowing> s_glowing;
        std::erase_if(s_glowing, [&](const Glowing& g) { return std::none_of(parts.begin(), parts.end(), [&](const Part& p) { return p.art == g.art; }); });
        const ULONGLONG now = GetTickCount64();
        for (const Part& p : parts)
        {
            const auto there = std::find_if(s_glowing.begin(), s_glowing.end(), [&](const Glowing& g) { return g.art == p.art; });
            const ULONGLONG since = there == s_glowing.end() ? s_glowing.emplace_back(p.art, now).since : there->since;
            if (p.does > 0.0f || now - since > kGesture)
            {
                out.push_back({p.art, p.does > 0.0f ? p.does : p.glow});
            }
        }
        // The rest is in the world and not on him: rings, walls, thorns, what holds a foe. Of an art that does both, a skin of fire, the seconds are those on him, and its
        // flames go out a moment later: for so long it isn't taken for one of these.
        constexpr ULONGLONG kFades = 5000;
        struct OnHim
        {
            int art;
            ULONGLONG last;
        };
        static std::vector<OnHim> s_onHim;
        static std::vector<int> s_order;        // the first he cast comes first
        for (const Part& p : parts)
        {
            if (p.does > 0.0f)
            {
                std::erase_if(s_onHim, [&](const OnHim& h) { return h.art == p.art; });
                s_onHim.push_back({p.art, now});
            }
        }
        std::vector<Lasting> world;
        const auto lasts = [&](int art, float left) {
            const auto there = std::find_if(world.begin(), world.end(), [&](const Lasting& l) { return l.art == art; });
            Lasting& l = there == world.end() ? world.emplace_back(art, 0.0f) : *there;
            l.left = std::max(l.left, left);
        };
        for (const Effect& e : effectsOf(get<uint32_t>(hero + kObjectId)))
        {
            if (his(e.art) && std::none_of(s_onHim.begin(), s_onHim.end(), [&](const OnHim& h) { return h.art == e.art && now - h.last < kFades; }))
            {
                lasts(e.art, e.left);
            }
        }
        for (const int art : kOnFoes)
        {
            if (const float left = his(art) ? leftOnFoes(art, get<uint32_t>(hero + kObjectId)) : 0.0f; left > 0.0f)
            {
                lasts(art, left);
            }
        }
        // The Battle Mage's Transformation does nothing but hide him, and that is in how he is drawn (docs/RE_NOTES.md, "Arts that last").
        constexpr int kTransformation = 4;
        constexpr uint32_t kHidden = 1;
        constexpr uintptr_t kDrawn = 0x60, kDrawnFor = 0x68;
        if (const float left = get<float>(hero + kDrawnFor); get<uint32_t>(hero + kDrawn) == kHidden && left > 0.0f && left < 36000.0f && his(kTransformation))
        {
            lasts(kTransformation, left);
        }
        if (Config::debug.uiTrace)
        {
            for (const Lasting& l : world)
            {
                told += Fmt::format(" world {}", l.art);
            }
        }
        std::erase_if(s_order, [&](int art) { return std::none_of(world.begin(), world.end(), [&](const Lasting& l) { return l.art == art; }); });
        for (const Lasting& l : world)
        {
            if (std::find(s_order.begin(), s_order.end(), l.art) == s_order.end())
            {
                s_order.push_back(l.art);
            }
        }
        for (const int art : s_order)
        {
            out.push_back(*std::find_if(world.begin(), world.end(), [&](const Lasting& l) { return l.art == art; }));
        }
        out.insert(out.end(), potions.begin(), potions.end());
        Lasting fish;
        if (int which = -1; Things::eaten(which, fish.left))
        {
            fish.thing = which;
            out.push_back(fish);
        }
        if (Config::debug.uiTrace)
        {
            static int s_second = -1;
            float longest = 0.0f;
            for (const Lasting& l : out)
            {
                longest = std::max(longest, l.left);
            }
            if (std::exchange(s_second, static_cast<int>(std::ceil(longest))) != static_cast<int>(std::ceil(longest)) && (longest < 12.0f || s_second % 10 == 0))
            {
                LOG("Panels: the longest of what works on the hero lasts {:.2f} s more", longest);
            }
        }
        if (told != s_told)
        {
            s_told = told;
            std::string seconds;
            for (const Lasting& l : out)
            {
                seconds += Fmt::format(" {}{} for {:.1f} s", l.image ? "bottle " : "", l.image ? l.image : l.art, l.left);
            }
            LOG("Panels: works on the hero (art/what/how much):{}; shown:{}", told, seconds);
        }
        return out;
    }

    Picture Live::image(int number)
    {
        constexpr uintptr_t kEach = 0x54, kTexture = 0x28, kPlace = 0x2C;
        Picture p;
        float place[4] = {};
        const uintptr_t at = Addr::guiImages.address ? Addr::guiImages.address + kEach * static_cast<uintptr_t>(number) : 0;
        Sacred::cTextureManager* const textures = Sacred::Addr::g_pTextureManager.address ? Sacred::cTextureManager::instance() : nullptr;
        if (number <= 0 || number >= kImages || !at || get<uint32_t>(at) != static_cast<uint32_t>(number) || !read(at + kPlace, place) || !textures ||
            !Sacred::Addr::cTextureManager_get.address)
        {
            return p;
        }
        const uint32_t handle = get<uint32_t>(at + kTexture);
        const Sacred::cTexture* const texture = handle && handle < 0x10000 ? textures->get(handle) : nullptr;
        if (DDrawRhi::Surface* const surface = texture && texture->surface ? DDrawRhi::Surface::from(texture->surface) : nullptr)
        {
            std::scoped_lock lock(DDrawRhi::Context::lock());
            p = {surface->texture(), place[0], place[1], place[2], place[3]};
        }
        return p;
    }

    nvrhi::ITexture* Live::painted(int thing)
    {
        DeviceProxy* const proxy = DeviceProxy::instance();
        IDirectDrawSurface7* const picture = proxy ? ThingPictures::of(proxy->real(), thing, 1) : nullptr;
        DDrawRhi::Surface* const surface = picture ? DDrawRhi::Surface::from(picture) : nullptr;
        std::scoped_lock lock(DDrawRhi::Context::lock());
        return surface ? surface->texture() : nullptr;
    }

    const void* Live::tabsOfMaster(const void* window)
    {
        const uintptr_t sheet = window ? get<uintptr_t>(reinterpret_cast<uintptr_t>(window) + 0x154) : 0, tabs = sheet ? get<uintptr_t>(sheet + 0x78) : 0;
        return tabs && classOf(sheet) == "cUI_TabSheet" && classOf(tabs) == "cUI_TabControl" ? reinterpret_cast<const void*>(tabs) : nullptr;
    }

    std::array<uint32_t, 4> Live::runesIn(const void* page)
    {
        // src/gear/items/master.cpp has the page's layout.
        constexpr uintptr_t kPlaces = 0x154, kStride = 0x114, kLies = 0xFC;
        std::array<uint32_t, 4> runes = {};
        if (page && classOf(reinterpret_cast<uintptr_t>(page)) == "cUI_MasterLotto")
        {
            for (size_t i = 0; i < runes.size(); ++i)
            {
                const uint32_t id = get<uint32_t>(reinterpret_cast<uintptr_t>(page) + kPlaces + i * kStride + kLies);
                runes[i] = object(id) ? id : 0;
            }
        }
        return runes;
    }

    std::array<int, 4> Live::artsIn(const void* page)
    {
        // What changed there on 26 December as one art after the other was laid down ([Debug] UiTrace).
        constexpr uintptr_t kLies = 0x25C, kArt = 0x2CC, kStride = 0x188;
        std::array<int, 4> arts = {};
        if (page && classOf(reinterpret_cast<uintptr_t>(page)) == "cUI_MasterCombo")
        {
            for (size_t i = 0; i < arts.size(); ++i)
            {
                const uintptr_t ring = reinterpret_cast<uintptr_t>(page) + i * kStride;
                const uint32_t art = get<uint32_t>(ring + kLies) == 1 ? get<uint32_t>(ring + kArt) : 0;
                arts[i] = art && art < 0x10000 && g_game.isArt(static_cast<int>(art)) ? static_cast<int>(art) : 0;
            }
        }
        return arts;
    }

    std::array<Live::Socket, 4> Live::socketsIn(const void* window)
    {
        // Seen as those above: the number of what lies there, and its type.
        constexpr uintptr_t kNumber = 0x4C8, kType = 0x4CC, kStride = 0x10C;
        std::array<Socket, 4> sockets = {};
        if (window && classOf(reinterpret_cast<uintptr_t>(window)) == "cUI_Blacksmith")
        {
            for (size_t i = 0; i < sockets.size(); ++i)
            {
                const uintptr_t ring = reinterpret_cast<uintptr_t>(window) + i * kStride;
                const uint32_t id = get<uint32_t>(ring + kNumber), type = get<uint32_t>(ring + kType);
                Socket& s = sockets[i];
                s.filled = id || type;
                // An art lies there as a thing too, of a kind that has six levels: the one his button gives now, or it isn't known.
                int level = 0, given = 0;
                const int button = workOf(type, level);
                const Thing* const art = button < 0 ? nullptr : g_game.work(button);
                s.work = art && workOf(art->type, given) == button && given == level ? button : -1;
                const uintptr_t o = button < 0 ? object(id) : 0;
                s.id = o && get<uint32_t>(o + kObjectType) == type ? id : 0;
            }
        }
        return sockets;
    }

    std::vector<int> Live::benches()
    {
        std::vector<int> found;
        const uintptr_t all = get<uintptr_t>(Addr::g_pInventory);
        for (int i = 1; all && i < 32; ++i)
        {
            const uintptr_t at = all + static_cast<uintptr_t>(i) * kContainerSize;
            if (get<uint16_t>(at + kColumns) == 3 && get<uint16_t>(at + kRows) == 5)
            {
                found.push_back(i);
            }
        }
        return found;
    }

    void Live::trace(const char* what, const void* window)
    {
        LOG("Panels: in the {}: where, class, name, place and size, flags", what);
        walk(window, [](uintptr_t object, const std::string& where) {
            char name[0x20] = {};
            int32_t at[2] = {};
            int16_t size[2] = {};
            read(object + 0x30, name);
            read(object + 0x24, at);
            read(object + 0x2C, size);
            size_t n = 0;
            while (n < std::size(name) && name[n] > ' ' && name[n] < 127)
            {
                ++n;
            }
            LOG("Panels:   {} {} {} {},{} {}x{} {:x}", where, classOf(object), n ? std::string(name, n) : "-", at[0], at[1], size[0], size[1], get<uint32_t>(object + 0x10));
            return false;
        });
    }

    const void* Live::part(const void* window, const char* ofClass)
    {
        const void* found = nullptr;
        walk(window, [&](uintptr_t object, const std::string&) {
            found = classOf(object) == ofClass ? reinterpret_cast<const void*>(object) : nullptr;
            return found != nullptr;
        });
        return found;
    }

    void Live::watch(const char* what, const void* object, size_t size)
    {
        struct Seen
        {
            std::vector<uint32_t> numbers;
            std::vector<uint8_t> times;     // a number that changes all the time says nothing
            int lines = 0;
        };
        static std::map<std::string, Seen> s_seen;
        Seen& seen = s_seen[what];
        std::vector<uint32_t> now(size / 4);
        const uintptr_t at = reinterpret_cast<uintptr_t>(object);
        if (!object || seen.lines > 400 || !copy(now.data(), at, now.size() * 4))
        {
            return;
        }
        std::string line;
        if (seen.numbers.empty())
        {
            const uintptr_t all = get<uintptr_t>(Addr::g_pInventory);
            LOG("Panels: {} at {:x}", what, at);
            for (size_t i = 0; i < now.size(); ++i)
            {
                const uintptr_t into = all && now[i] >= all ? now[i] - all : 1;
                line += into % kContainerSize == 0 && into / kContainerSize < 32 ? Fmt::format(" container {}", into / kContainerSize) : Fmt::format(" {:x}", now[i]);
                if (i % 16 == 15)
                {
                    LOG("Panels:   +{:x}:{}", (i - 15) * 4, line);
                    line.clear();
                }
            }
            seen.times.assign(now.size(), 0);
            seen.numbers = now;
            return;
        }
        for (size_t i = 0; i < now.size() && line.size() < 900; ++i)
        {
            if (now[i] != seen.numbers[i] && seen.times[i] < 12)
            {
                ++seen.times[i];
                line += Fmt::format(" +{:x}: {:x} -> {:x};", i * 4, seen.numbers[i], now[i]);
            }
        }
        seen.numbers = now;
        if (!line.empty())
        {
            ++seen.lines;
            LOG("Panels: in {}:{}", what, line);
        }
    }

    void Live::traceMount(uint32_t horse)
    {
        static std::vector<uint32_t> s_told;
        if (!horse || std::find(s_told.begin(), s_told.end(), horse) != s_told.end())
        {
            return;
        }
        s_told.push_back(horse);
        const uintptr_t hero = heroObject(), o = object(horse);
        const uint32_t id = hero ? get<uint32_t>(hero + kObjectId) : 0;
        const auto places = [](uintptr_t in, uint32_t wanted) {
            std::string s;
            for (size_t at = 0; in && wanted && at < 0x800; at += 2)
            {
                s += get<uint32_t>(in + at) == wanted ? Fmt::format(" +{:x}", at) : std::string();
            }
            return s.empty() ? std::string(" nowhere") : s;
        };
        LOG("Panels: the stable shows horse {} of type {}, the hero is {} and has {} in the place of his mount; it stands in him at{}; he stands in it at{}", horse, o ? get<uint32_t>(o + kObjectType) : 0, id,
            source().wornAt(Place::Mount), places(hero, horse), places(o, id));
    }

    void Live::watchContainers()
    {
        static std::array<std::string, 32> s_told;
        const uintptr_t all = get<uintptr_t>(Addr::g_pInventory);
        std::vector<uint8_t> cells;
        for (size_t c = 0; all && c < s_told.size(); ++c)
        {
            const uintptr_t at = all + c * kContainerSize;
            const size_t columns = get<uint16_t>(at + kColumns), rows = get<uint16_t>(at + kRows), count = columns * rows <= kMostCells ? columns * rows : 0;
            cells.assign(count * kCellSize, 0);
            if (!count || !copy(cells.data(), at + kCells, cells.size()))
            {
                continue;
            }
            std::string now = Fmt::format("{} by {};", columns, rows);
            for (size_t i = 0; i < count && now.size() < 400; ++i)
            {
                const uint8_t* const cell = cells.data() + i * kCellSize;
                if (const uint32_t id = in<uint32_t>(cell, 0); id && (cell[4] & 1))
                {
                    now += Fmt::format(" {} at {},{} {}x{};", id, i % columns, i / columns, cell[5], cell[6]);
                }
            }
            if (now != s_told[c])
            {
                s_told[c] = now;
                LOG("Panels: container {}: {}", c, now);
            }
        }
    }

    void Live::noteLabel(const char* of, const void* text)
    {
        uintptr_t range[2] = {};
        wchar_t label[700] = {};
        if (text && read(reinterpret_cast<uintptr_t>(text), range) && range[1] > range[0])
        {
            const size_t n = std::min<size_t>((range[1] - range[0]) / sizeof(wchar_t), std::size(label));
            if (copy(label, range[0], n * sizeof(wchar_t)))
            {
                note(of, {label, n});
            }
        }
    }

    void Live::refresh(std::span<const int> containers, std::span<const uint32_t> things, uint32_t hovered)
    {
        g_game.refresh(containers, things, hovered);
    }

    bool Live::isRune(uint32_t type)
    {
        return kindOf(type) == Kind::Rune;
    }

    const Thing* Live::labelled(uint32_t id)
    {
        return g_game.labelled(id);
    }

    void Live::rest()
    {
        g_game.rest();
    }

    Source& Live::source()
    {
        return g_game;
    }

    void Live::hear(const Heard& heard)
    {
        g_game.hear(heard);
    }

    void Live::hearFoe(const Picture& picture)
    {
        g_game.hearFoe(picture);
    }

    void Live::hearArt(int art, std::wstring_view label)
    {
        g_game.hearArt(art, label);
    }

    bool Live::heardArt(int art)
    {
        return g_game.heardArt(art);
    }

    int Live::artOf(std::wstring_view label)
    {
        return g_game.artOf(label);
    }

    void Live::hearDetail(Detail of, const std::vector<Line>& lines)
    {
        g_game.hearDetail(of, lines);
    }

    void Live::hearWork(int button, bool armour, std::wstring_view label)
    {
        g_game.hearWork(button, armour, label);
    }

    void Live::hearWorkDisc(int button, const Picture& picture)
    {
        g_game.hearWorkDisc(button, picture);
    }

    bool Live::figure(IDirect3DDevice7* device, const Thing& thing, float x, float y, float w, float h)
    {
        // What lies in a socket is no object any more: a type and no number.
        const uintptr_t item = thing.id ? object(thing.id) : 0;
        if (!device || (thing.id ? !item : !thing.type) || w <= 0.0f || h <= 0.0f)
        {
            return false;
        }
        const float scale = std::min(w / (static_cast<float>(thing.wide) * 32.0f), h / (static_cast<float>(thing.high) * 32.0f));
        const int middle[2] = {static_cast<int>(std::lround(x + w * 0.5f)), static_cast<int>(std::lround(y + h * 0.5f))};
        if (const int kind = item ? Things::kindOf(reinterpret_cast<const Sacred::cObject*>(item)) : Things::of(thing.type); kind >= 0)
        {
            Snapshot snapshot(device);
            if (drawPainted(device, kind, middle[0], middle[1], scale))
            {
                return true;
            }
        }
        // In the backpack a thing has models of its own, once the game has shown that; what is worn has the window's that shows it. By its own word it still has
        // those of the backpack it came from, and they are gone: where no window shows it they are ours.
        const uint32_t loaded = item ? get<uint32_t>(item + 0x08) : 0, flags = item ? get<uint32_t>(item + kObjectFlags) : 0;
        uint32_t models[2] = {item ? get<uint32_t>(item + 0x40) : 0, item ? get<uint32_t>(item + 0x44) : 0};
        const bool worn = g_game.wears(thing.id), own = !worn && loaded & 0x80 && flags & 1u << 26, shown = item && g_game.wornModels(thing.id, models);
        const bool ours = !own && !shown && (!item || thing.kind == Kind::Rune || thing.kind == Kind::HorseArmor || worn) && modelsFor(thing.type, models);
        static std::vector<uint32_t> s_told;
        if (const uint32_t told = thing.id * 8 + (ours ? 4 : 0) + (own ? 2 : 0) + shown; Config::debug.uiTrace && s_told.size() < 200 && std::find(s_told.begin(), s_told.end(), told) == s_told.end())
        {
            s_told.push_back(told);
            LOG("Panels: the figure of thing {}, type {}: {}{}{}; it says {:x} {:x}, models {:x} {:x}", thing.id, thing.type, own ? "models of its own" : "no models of its own",
                shown ? ", a window's" : ours ? ", ours" : "", own || shown || ours ? "" : ", none", loaded, flags, models[0], models[1]);
        }
        if (!own && !shown && !ours)
        {
            return false;
        }
        Snapshot snapshot(device);
        return drawModel(device, models, thing.type, item ? get<uint32_t>(item + 0xB0) & 0xF00000 : 0, middle[0], middle[1], scale);
    }
}
