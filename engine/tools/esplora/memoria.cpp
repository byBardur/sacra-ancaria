#include "memoria.h"
#include "sig.h"

// The file itself, compiled once more to leave out its search for the game's code, which isn't here.
namespace Stage
{
    using namespace ::Sig;
    template <class T>
    size_t resolve(const T&)
    {
        return 0;
    }
}
#define Sig Stage
#include "ui/panels/facts_game.cpp"
#undef Sig

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <deque>

namespace
{
    using namespace Panels;

    template <class T>
    void put(uint8_t* block, size_t at, T value)
    {
        std::memcpy(block + at, &value, sizeof(value));
    }
    uint32_t at(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }

    Source* g_source = nullptr;

    // ---- Objects ----

    std::vector<uint32_t> g_objects(0x40000);
    struct { uint32_t table, first, last, end; } g_objectManager;
    void* g_objectManagerAt = &g_objectManager;
    std::deque<std::array<uint8_t, 0x1000>> g_blocks;
    std::map<uint32_t, uint8_t*> g_at;
    std::map<uint32_t, std::wstring> g_labels;
    uint8_t* g_hero = nullptr;
    uint32_t g_greed = 0;               // the Dwarf's rune whose type doesn't say its art
    std::atomic<bool> g_hidden{false}, g_broken{false};
    std::atomic<int> g_lent{0}, g_wrong{0}, g_drawn{0};

    uint8_t* make(uint32_t id, uint32_t type)
    {
        uint8_t* const o = g_blocks.emplace_back().data();
        put(o, 0x0C, id);
        put(o, 0x10, type);
        put(o, 0x14, uint32_t(2));
        g_objects[id] = at(o);
        g_at[id] = o;
        return o;
    }

    Sacred::cCreature* __fastcall heroOf(Sacred::cObjectManager*, void*) { return g_hidden ? nullptr : reinterpret_cast<Sacred::cCreature*>(g_hero); }
    Sacred::cObject* __fastcall objectOf(Sacred::cObjectManager*, void*, uint32_t id)
    {
        const auto found = g_at.find(id);
        return found == g_at.end() ? nullptr : reinterpret_cast<Sacred::cObject*>(found->second);
    }
    void* __cdecl castTo(void* object, long, void*, void*, int)
    {
        const uint32_t type = object ? static_cast<Sacred::cObject*>(object)->type : 0;
        return type < 1200 ? object : nullptr;
    }

    // ---- The game's own memory, for its strings ----

    std::map<void*, uint32_t> g_sizes;
    void* __cdecl alloc(uint32_t bytes)
    {
        void* const p = std::malloc(bytes);
        g_sizes[p] = bytes;
        ++g_lent;
        return p;
    }
    void __fastcall giveBack(void*, void*, void* p, uint32_t count)
    {
        const auto found = g_sizes.find(p);
        g_wrong += found == g_sizes.end() || found->second != count * 2;
        if (found != g_sizes.end())
        {
            g_sizes.erase(found);
            --g_lent;
            std::free(p);
        }
    }

    // A string of the game's takes this text: it grows by doubling, as the game's vectors do.
    void tell(void* out, const std::wstring& s)
    {
        auto* const v = static_cast<uint32_t*>(out);
        uint32_t room = (v[2] - v[0]) / 2;
        const uint32_t need = static_cast<uint32_t>(s.size());
        if (need > room)
        {
            uint32_t next = std::max(room, 1u);
            while (next < need)
            {
                next *= 2;
            }
            void* const p = alloc(next * 2);
            giveBack(nullptr, nullptr, reinterpret_cast<void*>(v[0]), room);
            v[0] = at(p);
            v[2] = v[0] + next * 2;
        }
        std::memcpy(reinterpret_cast<void*>(v[0]), s.data(), need * 2);
        v[1] = v[0] + need * 2;
    }

    void __fastcall itemLabel(uint8_t* self, void*, void* out, void*, uint32_t, uint32_t parts)
    {
        tell(out, parts == 0x5F ? g_labels[*reinterpret_cast<uint32_t*>(self + 0x0C)] : L"");
    }
    void* g_itemTable[20];

    uint32_t __fastcall horseTip(Sacred::cCreature* self, void*, void* out)
    {
        tell(out, Finestre::horseLabel(self->id == Memoria::kOwnHorse ? 0 : 1));
        return 1;
    }

    // ---- Texts ----

    struct Text
    {
        std::wstring text;
        const wchar_t* range[2] = {};
    };
    std::map<uint32_t, Text> g_texts;
    constexpr uint32_t kArtTexts = 0x20000, kNameText = 0x30000;

    void setText(uint32_t id, const std::wstring& s)
    {
        Text& t = g_texts[id];
        t.text = s;
        t.range[0] = t.text.data();
        t.range[1] = t.text.data() + t.text.size();
    }
    const wchar_t* const* __fastcall textOfGame(Sacred::cTextResources*, void*, uint32_t id)
    {
        if (g_broken)
        {
            return reinterpret_cast<const wchar_t* const*>(0x10);
        }
        // By its digits, or with bit 31 by the number its name has in the table: the one gives nothing for the other.
        const uint32_t which = id & 0x7FFFFFFF;
        if ((id >> 31 != 0) != (which >= Panels::Game::kNamed))
        {
            static const wchar_t s_none[1] = {};
            static const wchar_t* const s_nothing[2] = {s_none, s_none};
            return s_nothing;
        }
        if (!g_texts.contains(which))
        {
            setText(which, g_source->word(which));
        }
        return g_texts[which].range;
    }
    Sacred::cTextResources* __cdecl resources() { return reinterpret_cast<Sacred::cTextResources*>(&g_texts); }

    // ---- Types ----

    std::vector<uint8_t> g_types(kRecords + 8), g_records;
    void* g_typesAt = g_types.data();
    std::map<uint32_t, std::pair<int, int>> g_cells;
    std::map<uint32_t, Kind> g_kinds;

    uint32_t __fastcall sizeOfType(void*, void*, uint32_t type, uint16_t* w, uint16_t* h)
    {
        const auto [wide, high] = g_cells[type];
        *w = static_cast<uint16_t>(wide);
        *h = static_cast<uint16_t>(high);
        return 1;
    }

    // The first and the last place of the group it goes to. Not all weapons go to the same hand: the one he wields has the first, those like none of his the other.
    std::pair<int, int> placesOf(uint32_t type)
    {
        const auto wielded = g_at.find(in<uint32_t>(g_hero, kWorn + 12 * 4));
        switch (g_kinds[type])
        {
        case Kind::Helmet: return {0, 0};
        case Kind::Armor: return {1, 1};
        case Kind::Belt: return {2, 2};
        case Kind::Boots: return {3, 3};
        case Kind::Gloves: return {4, 4};
        case Kind::Arms: return {5, 5};
        case Kind::Amulet: return {6, 7};
        case Kind::Ring: return {8, 11};
        case Kind::Weapon: return wielded == g_at.end() || in<uint32_t>(wielded->second, 0x10) == type ? std::pair{12, 13} : std::pair{13, 13};
        case Kind::Shield: return {13, 13};
        case Kind::Cannon: return {14, 14};
        case Kind::Shoulders: return {15, 15};
        case Kind::Legs: return {16, 16};
        case Kind::Wings: return {17, 17};
        default: return {19, 18};
        }
    }
    uint32_t __fastcall equipSlot(uint8_t* creature, void*, uint32_t type)
    {
        const auto [from, to] = placesOf(type);
        for (int i = from; i <= to; ++i)
        {
            if (!*reinterpret_cast<const uint32_t*>(creature + kWorn + i * 4))
            {
                return static_cast<uint32_t>(i);
            }
        }
        return 0x13;
    }

    // ---- Containers ----

    std::vector<uint8_t> g_containers(kContainerSize * 32);
    void* g_containersAt = g_containers.data();

    void lay(int container, uint32_t id, int column, int row, bool take)
    {
        uint8_t* const c = g_containers.data() + static_cast<size_t>(container) * kContainerSize;
        const int columns = in<uint16_t>(c, kColumns);
        const auto [wide, high] = g_cells[*reinterpret_cast<const uint32_t*>(g_at[id] + 0x10)];
        for (int y = 0; y < high; ++y)
        {
            for (int x = 0; x < wide; ++x)
            {
                uint8_t* const cell = c + kCells + static_cast<size_t>((row + y) * columns + column + x) * kCellSize;
                const bool first = !x && !y;
                put(cell, 0, first && !take ? id : 0u);
                cell[4] = !take;
                cell[5] = static_cast<uint8_t>(take ? 0 : first ? wide : column);
                cell[6] = static_cast<uint8_t>(take ? 0 : first ? high : row);
            }
        }
    }

    // ---- Arts ----

    std::vector<uint8_t> g_arts(kArtRecord * 80), g_spells(kSpellRecord * 80);
    std::map<int, uint8_t*> g_artAt;

    // The record as the game has it, but for the numbers of its two texts and whose art it is.
    void addArt(int art, const std::wstring& name, const std::wstring& says, uint32_t classes)
    {
        static size_t s_arts = 0, s_spells = 0;
        uint8_t* const r = isSpell(art) ? g_spells.data() + kSpellRecord * s_spells++ : g_arts.data() + kArtRecord * s_arts++;
        const std::vector<uint8_t>& record = Finestre::artRecord(art);
        std::copy(record.begin(), record.end(), r);
        const uint32_t text = kArtTexts + static_cast<uint32_t>(art) * 2;
        put(r, 0, static_cast<int16_t>(art));
        put(r, 4, text);
        put(r, 8, text + 1);
        setText(text, name);
        setText(text + 1, says);
        put(r, isSpell(art) ? 0x8C : 0x70, classes);
        g_artAt[art] = r;
    }

    std::wstring numbersOf(int art, int level) { return g_source->word(Panels::Game::Regeneration) + L": 6.3s\n" + Finestre::artLabel(art, level) + L"\n"; }

    // ---- The hero ----

    std::vector<uint8_t> g_known, g_combos(kComboSize * 4);

    // ---- The figures: the renderer leaves the device as it isn't ----

    uint32_t g_flags[2] = {0, 0x5};
    void* __cdecl flagsOf() { return g_flags; }
    uint32_t __fastcall setFlag(uint32_t* flags, void*, uint32_t flag, uint32_t on)
    {
        flags[1] = on ? flags[1] | flag : flags[1] & ~flag;
        return 1;
    }
    void* __cdecl renderer() { return g_flags; }
    constexpr uint32_t kInLabel = 0x600F0000;
    int g_inLabels = 0;
    __declspec(noinline) void __fastcall drawItem(void*, void*, void* to, uint32_t model0, uint32_t model1, int x, int y, uint32_t type, float scale, int, uint32_t, int, int)
    {
        if (!to)
        {
            g_inLabels += model0 == kInLabel;
            return;     // for a window of the game's (drawWorn), or a label
        }
        if (model0 != 0x600D0000 + type || model1 != 0x600E0000 + type || !g_cells.contains(type))
        {
            std::printf("regia: la figura del tipo %u con modelli %x %x   <-- SBAGLIATO\n", type, model0, model1);
            return;
        }
        ++g_drawn;
        auto* const device = static_cast<IDirect3DDevice7*>(to);
        const auto [wide, high] = g_cells[type];
        const float w = wide * 32.0f * scale, h = high * 32.0f * scale, l = x - w * 0.5f, t = y - h * 0.5f;
        struct V { float x, y, z, rhw; uint32_t color; float u, v; };
        V v[4] = {{l, t, 0, 1, 0xFF00FF00, 0, 0}, {l + w, t, 0, 1, 0xFF00FF00, 1, 0}, {l, t + h, 0, 1, 0xFF00FF00, 0, 1}, {l + w, t + h, 0, 1, 0xFF00FF00, 1, 1}};
        device->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, 0);
        device->SetTexture(0, nullptr);
        device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
        device->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, v, 4, 0);
        // What it changes and doesn't put back.
        device->SetRenderState(D3DRENDERSTATE_ZENABLE, 1);
        device->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_CW);
        device->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, 1);
        device->SetRenderState(D3DRENDERSTATE_ALPHAREF, 0xF0);
        device->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ZERO);
        D3DMATRIX m = {};
        m._11 = m._22 = m._33 = m._44 = 3.0f;
        device->SetTransform(D3DTRANSFORMSTATE_WORLD, &m);
        g_flags[1] ^= 0x31;
    }

    int g_modelsGot = 0, g_modelsOut = 0;
    const char* __fastcall modelName(void*, void*, uint32_t type)
    {
        static char s_name[32];
        std::snprintf(s_name, sizeof(s_name), "model_%u", type);
        return s_name;
    }
    void* __fastcall modelDescription(void*, void*, uint32_t type) { return reinterpret_cast<void*>(static_cast<uintptr_t>(0x60000000 + type)); }
    uint8_t __fastcall loadModel(void*, void*, const char* name, uint32_t* models, void* description)
    {
        const uint32_t type = static_cast<uint32_t>(std::strtoul(name + 6, nullptr, 10));
        if (description != modelDescription(nullptr, nullptr, type))
        {
            return 0;
        }
        models[0] = 0x600D0000 + type;
        models[1] = 0x600E0000 + type;
        ++g_modelsGot;
        ++g_modelsOut;
        return 1;
    }
    void __fastcall freeModel(void*, void*, uint32_t model0, uint32_t model1) { g_modelsOut -= model1 - model0 == 0x10000 ? 1 : 1000; }

    template <class A, class F>
    void lead(A& address, F* to)
    {
        address.address = reinterpret_cast<uintptr_t>(to);
    }

    std::wstring shown(const Thing& t)
    {
        std::wstring s = t.name + L"|" + t.sort + L"|" + std::to_wstring(t.price) + L"|" + std::to_wstring(static_cast<int>(t.kind)) + L"|" + std::to_wstring(t.wide) + L"x" + std::to_wstring(t.high) + L"|" +
            std::to_wstring(t.usable) + L"|" + std::to_wstring(t.art) + L"|" + std::to_wstring(t.color) + L"|" + std::to_wstring(t.socketsTaken) + L"/";
        for (const uint8_t socket : t.sockets)
        {
            s += static_cast<wchar_t>(L'0' + socket);
        }
        for (const Line& l : t.lines)
        {
            s += L"|" + l.label + L": " + l.value;
        }
        return s;
    }
    std::string narrow(const std::wstring& s)
    {
        std::string out(s.size() * 3 + 1, '\0');
        out.resize(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr)));
        return out;
    }
}

void Memoria::write(const Panels::Hero& hero)
{
    setText(kNameText, hero.name);
    uint8_t* const b = g_hero + kBlock;
    for (size_t i = 0; i < 6; ++i)
    {
        put(b, kAttributes + i * 2, static_cast<uint16_t>(hero.attributes[i]));
    }
    for (size_t i = 0; i < 8; ++i)
    {
        b[kSkills + i] = static_cast<uint8_t>(i < hero.skills.size() ? hero.skills[i].id : 0);
        b[kSkillLevels + i] = static_cast<uint8_t>(i < hero.skills.size() ? hero.skills[i].level : 0);
    }
    put(b, kSkillPoints, static_cast<uint16_t>(hero.skillPoints));
    put(b, kNewSkills, static_cast<uint16_t>(hero.newSkills));
    put(b, kGold, hero.gold);
    put(b, kLevel, static_cast<uint16_t>(hero.level));
    put(b, kAttack, hero.attack);
    put(b, kAttackTimes, hero.attackTimes);
    put(b, kDefense, hero.defense);
    put(b, kDefenseTimes, hero.defenseTimes);
    put(b, kArtPace, hero.artPace);
    put(b, kSpellPace, hero.spellPace);
    put(b, kHealth, hero.health);
    put(b, kHealthMost, hero.healthMost);
    const std::array<float, 8>& adds = Finestre::adds(hero.kind);
    std::memcpy(b + kAdds, adds.data(), sizeof(adds));
    // His gloves give 15% more against fire.
    put(b, kResistanceTimes, 1.1f);
    for (size_t i = 0; i < 4; ++i)
    {
        put(b, kResistances + i * 4, static_cast<float>(hero.resistances[i]) / (i == 1 ? 1.25f : 1.1f));
    }
    std::vector<uint8_t> known(kKnownSize * hero.known.size());
    for (size_t i = 0; i < hero.known.size(); ++i)
    {
        uint8_t* const k = known.data() + i * kKnownSize;
        put(k, 4, static_cast<uint16_t>(hero.known[i].id));
        k[6] = static_cast<uint8_t>(hero.known[i].level);
        k[7] = static_cast<uint8_t>(hero.known[i].more);
        put(k, 0x0A, hero.known[i].recharge);
    }
    if (known != g_known)
    {
        g_known = known;
    }
    put(b, kKnown, at(g_known.data()));
    put(b, kKnown + 4, at(g_known.data() + g_known.size()));
    put(b, kKnown + 8, at(g_known.data() + g_known.size()));
    // A combo needs what its arts take and a second, and gets it at the pace of the hero.
    std::fill(g_combos.begin(), g_combos.end(), uint8_t(0));
    for (size_t slot = 0; slot < 4; ++slot)
    {
        uint8_t* const c = g_combos.data() + slot * kComboSize;
        const Panels::Hero::Combo& combo = hero.combos[slot];
        const float pace = hero.artPace > 0.0f ? hero.artPace : 1.0f;
        float whole = combo.steps.empty() ? 0.0f : 1.0f;
        for (size_t i = 0; i < combo.steps.size() && i < 4; ++i)
        {
            const auto [art, level] = combo.steps[i];
            put(c, 2 + i * 4, static_cast<uint32_t>(art));
            put(c, 0x12 + i * 2, static_cast<uint16_t>(level));
            whole += g_source->artRecharge(art, level, nullptr);
        }
        put(c, 0, static_cast<uint16_t>(combo.steps.empty() ? 0 : 0x200 + slot));
        put(c, 0x1A, whole);
        put(c, 0x1E, pace);
        put(c, 0x22, whole - combo.left * pace);
    }
    put(b, kCombos, at(g_combos.data()));
    put(b, kCombos + 4, at(g_combos.data() + g_combos.size()));
}

void Memoria::wear(Panels::Place place, uint32_t id)
{
    const auto has = [](uint32_t which, bool models) {
        if (const auto found = g_at.find(which); found != g_at.end())
        {
            const uint32_t type = in<uint32_t>(found->second, 0x10);
            put(found->second, 0x14, models ? uint32_t(2 | 1u << 26) : uint32_t(2));
            put(found->second, 0x40, models ? 0x600D0000 + type : 0xDEAD0000);
            put(found->second, 0x44, models ? 0x600E0000 + type : 0xDEAD0000);
        }
    };
    const size_t at = kWorn + static_cast<size_t>(place) * 4;
    has(in<uint32_t>(g_hero, at), true);
    put(g_hero, at, id);
    has(id, false);
}

void Memoria::undraw(uint32_t id, bool on)
{
    uint8_t* const o = g_at.at(id);
    const uint32_t type = in<uint32_t>(o, 0x10);
    put(o, 0x08, on ? 0u : 0x80u);
    put(o, 0x14, on ? uint32_t(2) : uint32_t(2 | 1u << 26));
    put(o, 0x40, on ? 0u : 0x600D0000 + type);
    put(o, 0x44, on ? 0u : 0x600E0000 + type);
}

int Memoria::modelsGot() { return g_modelsGot; }
int Memoria::modelsOut() { return g_modelsOut; }

void Memoria::dismount(bool linked)
{
    wear(Panels::Place::Mount, 0);
    put(g_hero, 0x570, linked ? kOwnHorse : 0u);
    put(g_at[kOwnHorse], 0x570, linked ? in<uint32_t>(g_hero, 0x0C) : 0u);
}

void Memoria::drawWorn()
{
    for (size_t i = 0; i < 19; ++i)
    {
        if (const auto found = g_at.find(in<uint32_t>(g_hero, kWorn + i * 4)); found != g_at.end())
        {
            const uint32_t type = in<uint32_t>(found->second, 0x10);
            drawItem(renderer(), nullptr, nullptr, 0x600D0000 + type, 0x600E0000 + type, 0, 0, type, 1.0f, 0, 0, 0, 0);
        }
    }
}

void Memoria::drawInLabel()
{
    drawItem(renderer(), nullptr, nullptr, kInLabel, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0);
}

int Memoria::inLabels() { return g_inLabels; }

void Memoria::move(int container, uint32_t id, int column, int row)
{
    const uint8_t* const c = g_containers.data() + static_cast<size_t>(container) * kContainerSize;
    const int columns = in<uint16_t>(c, kColumns), rows = in<uint16_t>(c, kRows);
    for (int i = 0; i < columns * rows; ++i)
    {
        if (in<uint32_t>(c, kCells + static_cast<size_t>(i) * kCellSize) == id)
        {
            lay(container, id, i % columns, i / columns, true);
            break;
        }
    }
    if (column >= 0)
    {
        lay(container, id, column, row, false);
    }
}

void Memoria::destroy(uint32_t id)
{
    put(g_at[id], 0x14, uint32_t(0x12));
    g_labels.erase(id);
}

void Memoria::change(uint32_t id, const std::wstring& label)
{
    g_labels[id] = label;
    g_at[id][kItemValues + 0x40] ^= 0x5A;
}

std::wstring Memoria::artLabel(int art, int level, int named)
{
    const std::wstring& next = g_source->word(Panels::Game::NextLevel);
    std::wstring s = L"\\cFF2E9E2E" + g_source->artName(art) + L"\\r\n \n" + g_source->artSays(art) + L"\n \n";
    if (level > 0)
    {
        s += L"\\cFFF0E45A" + g_source->word(1109) + L" " + g_source->word(Panels::Game::Level) + L": " + std::to_wstring(named ? named : level) + L"\\r\n" + numbersOf(art, level) + L" \n";
        return s + L"\\cFFF0E45A" + next + L"::\\r\n" + numbersOf(art, level + 1);
    }
    // As the photos of the game have it (n_et_arte_ignota): all of it grey, a line on riding below some names. Which letter that color goes by isn't known: each of them.
    const std::wstring code = std::wstring(L"\\") + L"lwcd"[art % 4] + L"FF8A8A8A";
    s = code + g_source->artName(art) + L"\n" + (art % 3 ? L"" : code + L"Non mentre si sta cavalcando.\n") + L" \n" + code + g_source->artSays(art) + L"\n \n";
    return s + code + next + L": 1\n" + numbersOf(art, 1);
}


std::wstring Memoria::workLabel(int button)
{
    // As the photos of 26 December have them (fabbro_bottone1 to 3) and the log of that day: the first line is empty, one has no colon.
    using namespace Panels::Game;
    const auto word = [](uint32_t text) { return g_source->word(text); };
    const std::wstring& what = word(button == 1 ? Defense : Attack);
    const auto spell = [&](uint32_t kind) { return word(Physical + kind) + L" " + word(Spell) + L": +9%\n"; };
    return L"\n" + word(Level) + L": 1\n" + what + (button == 2 ? L": 2\n" : L": 6\n") + L"\\cffffffff" + word(LowestLevel) + L": 1\n" + (button == 2 ?
        L"\\cffffffa0" + spell(0) + L"\\cffffa0a0" + spell(1) + L"\\cffa0a0ff" + spell(2) + L"\\cffa0ffa0" + spell(3) + L"\\cff449bea" + word(MentalRegeneration) + L": +2\n" :
        L"\\cffd8ab30" + word(button ? 1139u : 1694535461u) + (button ? L": +9%\n" : L": +5%\n") + L"\\cff449bea+12%  " + word(To) + L" " + what + L"\n");
}
void* Memoria::container(int number) { return g_containers.data() + static_cast<size_t>(number) * kContainerSize; }

void Memoria::hide(bool on) { g_hidden = on; }
void Memoria::breakTexts(bool on)
{
    g_broken = on;
    // Another name, which is asked for at once.
    put(g_hero, kName, kNameText + (on ? 1u : 0u));
}
int Memoria::lent() { return g_lent; }
int Memoria::wrongSizes() { return g_wrong; }
int Memoria::figures() { return g_drawn; }

void Memoria::build(Panels::Source& from, const Panels::Hero& hero, const std::vector<Finestre::Lying>& lying)
{
    g_source = &from;
    Source& source = from;
    // Asked for now, not before the program began: with alta=1 (regia.cpp) all of it lies above the first 2 GB.
    const auto anew = [](auto& v) { std::remove_reference_t<decltype(v)>(v.size()).swap(v); };
    anew(g_objects);
    anew(g_types);
    anew(g_containers);
    anew(g_arts);
    anew(g_spells);
    anew(g_combos);
    g_typesAt = g_types.data();
    g_containersAt = g_containers.data();
    g_objectManager = {0, at(g_objects.data()), at(g_objects.data() + g_objects.size()), at(g_objects.data() + g_objects.size())};
    g_hero = make(hero.id, static_cast<uint32_t>(hero.kind));
    put(g_hero, kName, kNameText);
    setText(kNameText + 1, L"un altro nome");

    // The arts of its own class, and those of runes for another one.
    const uint32_t bit = classBit(hero.kind), other = bit == 0x2 ? 0x4u : 0x2u;
    for (const auto& row : artRows(hero.kind))
    {
        for (const int art : row)
        {
            for (const int id : {art, otherArt(art)})
            {
                if (id)
                {
                    addArt(id, source.artName(id), source.artSays(id), bit | other);
                }
                // The arts of the makers' that these have numbers from: nobody's.
                for (const Growth::Row& number : Growth::of(id))
                {
                    if (!g_artAt.contains(number.from))
                    {
                        addArt(number.from, source.artName(number.from), source.artSays(number.from), 0);
                    }
                }
            }
        }
    }

    std::fill(std::begin(g_itemTable), std::end(g_itemTable), nullptr);
    g_itemTable[17] = reinterpret_cast<void*>(&itemLabel);
    g_records.assign(kRecordSize * (lying.size() + 1), 0);
    put(g_types.data(), kRecordCount, static_cast<uint32_t>(lying.size() + 1));
    put(g_types.data(), kRecords, at(g_records.data()));
    for (const auto& [container, columns, rows] : {std::tuple{static_cast<int>(hero.id), 20, 8}, {17, 20, 10}, {20, 16, 9}, {21, 16, 9}, {22, 16, 9}, {kBench, 3, 5}, {kBench + 1, 3, 5}})
    {
        put(g_containers.data() + static_cast<size_t>(container) * kContainerSize, kColumns, static_cast<uint16_t>(columns));
        put(g_containers.data() + static_cast<size_t>(container) * kContainerSize, kRows, static_cast<uint16_t>(rows));
    }
    for (int container = 0; container < 32; ++container)
    {
        put(static_cast<uint8_t*>(Memoria::container(container)), 0x1160, static_cast<uint16_t>(container));
    }
    uint16_t record = 1;
    for (const Finestre::Lying& l : lying)
    {
        const Thing& t = *source.thing(l.id);
        g_cells[t.type] = {t.wide, t.high};
        g_kinds[t.type] = t.kind;
        g_labels[l.id] = l.label;
        uint8_t* const type = g_types.data() + t.type * kTypeSize;
        // Every third type is made from another one: only its item record has the kind.
        if (!in<uint16_t>(type, kTypeRecord) && !type[kTypeKind])
        {
            put(type, kTypeRecord, record);
            g_records[record * kRecordSize + kRecordKind] = static_cast<uint8_t>(t.kind);
            type[kTypeKind] = record % 3 ? static_cast<uint8_t>(t.kind) : uint8_t(0);
            ++record;
        }
        if (t.kind == Kind::Rune)
        {
            put(type, kTypeArt, static_cast<uint16_t>(t.art));
            if (!g_artAt.contains(t.art))
            {
                addArt(t.art, L"arte di un'altra classe", L"", other);
            }
            if (hero.kind == 8 && !g_greed && t.usable)
            {
                g_greed = l.id;
                put(type, kTypeArt, uint16_t(0));
            }
        }
        uint8_t* const o = make(l.id, t.type);
        put(o, 0, at(g_itemTable));
        put(o, 0x08, uint32_t(0x80));
        put(o, 0x14, uint32_t(2 | 1u << 26));
        put(o, 0x40, 0x600D0000 + t.type);
        put(o, 0x44, 0x600E0000 + t.type);
        put(o, kItemClasses, (t.usable ? bit : other) | 0x30000);
        // Its sockets, with a gap between them.
        for (size_t i = 0; i < 4; ++i)
        {
            o[kItemValues + 12 + i * 2] = t.sockets[i];
        }
        o[kItemValues + 20] = 1;
        if (l.id == g_greed)
        {
            put(o, kItemValues + 74, uint16_t(55));
        }
        if (t.kind == Kind::Gloves)
        {
            put(o, kItemValues + 74 + 4, uint16_t(806));
            put(o, kItemValues + 106 + 2, int16_t(15));
        }
        if (l.where == 3)
        {
            wear(static_cast<Panels::Place>(l.column), l.id);
        }
        else
        {
            lay(l.where == 0 ? static_cast<int>(hero.id) : l.where == 1 ? 17 : 20, l.id, l.column, l.row, false);
        }
    }
    make(kOwnHorse, 1100);
    make(kOtherHorse, 1101);
    for (uint32_t i = 0; i < 3; ++i)
    {
        make(kForged + i, kForgedTypes[i]);
    }
    // What the smith's arts are called is the text of their kind.
    for (const uint32_t type : {8000u, 8020u, 8030u, 8010u, 8036u, 8042u})
    {
        setText(type, source.word(type) + L": Level 1");
    }
    write(hero);

    lead(Sacred::Addr::g_pObjectManager, &g_objectManagerAt);
    lead(Sacred::Addr::cObjectManager_hero, &heroOf);
    lead(Sacred::Addr::cObjectManager_getData, &objectOf);
    lead(Sacred::Addr::rtDynamicCast, &castTo);
    lead(Sacred::Addr::textResources_instance, &resources);
    lead(Sacred::Addr::textResources_get, &textOfGame);
    lead(Sacred::Addr::cCreature_horseTip, &horseTip);
    lead(Panels::Addr::g_pTypeManager, &g_typesAt);
    lead(Panels::Addr::g_pInventory, &g_containersAt);
    lead(Panels::Addr::cItemType_size, &sizeOfType);
    lead(Panels::Addr::cCreature_equipSlot, &equipSlot);
    lead(Panels::Addr::engine_alloc, &alloc);
    lead(Panels::Addr::engine_free, &giveBack);
    lead(Panels::Addr::modelRenderer_instance, &renderer);
    lead(Panels::Addr::modelRenderer_drawItem, &drawItem);
    lead(Panels::Addr::modelLoader_instance, &renderer);
    lead(Panels::Addr::modelLoader_load, &loadModel);
    lead(Panels::Addr::cTypeManager_modelName, &modelName);
    lead(Panels::Addr::cTypeManager_modelDescription, &modelDescription);
    lead(Panels::Addr::modelRenderer_free, &freeModel);
    lead(Panels::Addr::renderFlags_instance, &flagsOf);
    lead(Panels::Addr::renderFlags_set, &setFlag);
    lead(Panels::Addr::abilityTable1First, g_arts.data());
    lead(Panels::Addr::abilityTable1End, g_arts.data() + g_arts.size());
    lead(Panels::Addr::abilityTable2First, g_spells.data());
    lead(Panels::Addr::abilityTable2End, g_spells.data() + g_spells.size());
    // The language of our own words.
    static int32_t s_language = 0;
    static const char s_codes[Sacred::Addr::languageCount][16] = {"US", "IT", "DE", "FR", "SP", "PL", "HU", "RU", "CZ", "PT", "JP"};
    s_language = source.language();
    lead(Sacred::Addr::g_language, &s_language);
    Sacred::Addr::g_languageCodes.address = reinterpret_cast<uintptr_t>(&s_codes);
}

int Memoria::compareArts()
{
    Source& mine = Live::source();
    const Panels::Hero* const hero = mine.hero();
    int bad = 0, right = 0, labels = 0;
    for (const auto& row : artRows(hero ? hero->kind : 1))
    {
        for (const int art : row)
        {
            const int now = mine.artNow(art);
            const bool heard = Live::heardArt(now);
            const Panels::Hero::Known* const known = hero ? hero->art(now) : nullptr;
            const int level = known ? known->whole() : 0;
            labels += heard;
            for (const int at : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 25, 40, 50, 51, 100, 199, 200})
            {
                std::wstring x, y;
                for (const Line& l : mine.artNumbers(art, at))
                {
                    x += l.label + L"=" + l.value + L";";
                }
                const bool said = heard && (at == level || at == level + 1);
                for (const Finestre::ArtLine& l : Finestre::artNumbers(now, at, heard))
                {
                    if (said || !heard || l.named || level)
                    {
                        y += l.label + L"=" + l.value + L";";
                    }
                }
                if (x != y)
                {
                    std::printf("regia: letto male: numeri dell'arte %d al livello %d%s\n   %s\n   %s\n", now, at, heard ? ", sentita" : "", narrow(x).c_str(), narrow(y).c_str());
                    ++bad;
                }
                right += !x.empty() && x == y;
            }
        }
    }
    std::printf("regia: arti: %d volte i numeri giusti a un livello, %d etichette sentite, %d errori\n", right, labels, bad);
    return bad + (right ? 0 : 1);
}

int Memoria::compare(const Panels::Hero& real)
{
    int bad = 0;
    const auto differ = [&](const char* what, const std::wstring& read, const std::wstring& there) {
        if (read != there)
        {
            ++bad;
            std::printf("regia: letto male: %s\n   %s\n   %s\n", what, narrow(read).c_str(), narrow(there).c_str());
        }
    };
    Source& mine = Live::source();
    const Panels::Hero* const hero = mine.hero();
    if (!hero)
    {
        std::printf("regia: l'eroe non si legge\n");
        return 1;
    }
    const auto n = [](auto v) { return std::to_wstring(v); };
    differ("lingua", n(mine.language()), n(g_source->language()));
    for (const uint32_t text : {Panels::Game::LowestLevel, Panels::Game::SmithTitle, Panels::Game::CombineArts, Panels::Game::ExchangeRunes, Panels::Game::Exchange, Panels::Game::HorseHealth,
        Panels::Game::HorseResistance, Panels::Game::ChargeRecharge, Panels::Game::Price, Panels::Game::NextLevel, Panels::Game::Riding, Panels::Game::Buy, Panels::Game::Sell, Panels::Game::Leave,
        Panels::Game::Heal, Panels::Game::StablePrice, Panels::Game::HealingCosts})
    {
        const std::wstring& there = g_source->word(text);
        differ("testo del gioco", mine.word(text), there.empty() ? L"(manca nel file della prova)" : there);
    }
    // Names and sentences with colons of their own.
    {
        Thing t;
        describe(t, L"\\gFFFFFFFF414     \\cFF2E9E2EChauve-souris : Gardiennes (0/2)\\r\\nVampiresse\\nPrix: 120\\nL'une dit ceci, et l'autre cela, longuement: voici la suite de cette phrase, qui n'est pas une valeur.", L"Prix");
        differ("nome coi due punti", t.name + L"|" + t.sort + L"|" + n(t.price) + L"|" + n(t.socketCount()) + L"|" + n(t.lines.size()) + (t.lines.size() == 2 && t.lines[1].value.empty() ? L"" : L"?"),
            L"Chauve-souris : Gardiennes|Vampiresse|120|2|2");
        differ("testo coi due punti", Panels::plain(L"<colorw=FFFFFF80>\u30EC\u30D9\u30EB: \u6700\u5C0F\u5024: "), L"\u30EC\u30D9\u30EB: \u6700\u5C0F\u5024");
    }
    differ("nome", hero->name, real.name);
    differ("livello, classe", n(hero->level) + L" " + n(hero->kind), n(real.level) + L" " + n(real.kind));
    for (size_t i = 0; i < 6; ++i)
    {
        differ("attributo", n(hero->attributes[i]), n(real.attributes[i]));
    }
    differ("punti", n(hero->skillPoints) + L" " + n(hero->newSkills), n(real.skillPoints) + L" " + n(real.newSkills));
    differ("abilita'", n(hero->skills.size()), n(real.skills.size()));
    for (const Panels::Hero::Skill& s : real.skills)
    {
        differ("abilita'", n(hero->skill(s.id)), n(s.level));
    }
    for (size_t i = 0; i < 4; ++i)
    {
        differ("resistenza", n(hero->resistances[i]), n(real.resistances[i]));
    }
    differ("salute, oro", n(hero->health) + L" " + n(hero->healthMost) + L" " + n(hero->gold), n(real.health) + L" " + n(real.healthMost) + L" " + n(real.gold));
    differ("attacco", n(hero->attack * hero->attackTimes), n(real.attack * real.attackTimes));
    differ("difesa", n(hero->defense * hero->defenseTimes), n(real.defense * real.defenseTimes));
    differ("arti imparate", n(hero->known.size()), n(real.known.size()));
    for (size_t i = 0; i < std::min(hero->known.size(), real.known.size()); ++i)
    {
        const auto &a = hero->known[i], &b = real.known[i];
        differ("arte imparata", n(a.id) + L" " + n(a.level) + L" " + n(a.more) + L" " + n(a.recharge), n(b.id) + L" " + n(b.level) + L" " + n(b.more) + L" " + n(b.recharge));
    }
    for (size_t i = 0; i < 4; ++i)
    {
        const auto &a = hero->combos[i], &b = real.combos[i];
        differ("combo", n(a.steps.size()), n(b.steps.size()));
        float needs = b.steps.empty() ? 0.0f : 1.0f;
        for (const auto& [art, level] : b.steps)
        {
            needs += g_source->artRecharge(art, level, nullptr);
        }
        differ("tempi della combo", n(std::lround(a.recharge * 10)) + L" " + n(std::lround(a.left)), n(std::lround(needs / real.artPace * 10)) + L" " + n(std::lround(b.steps.empty() ? 0.0f : std::ceil(b.left - 0.001f))));
    }
    int looked = 0;
    for (const auto& [id, label] : g_labels)
    {
        const Thing* const there = g_source->thing(id);
        const Thing* const read = mine.thing(id);
        if (!there || !read)
        {
            differ("oggetto", n(read != nullptr), n(there != nullptr));
            continue;
        }
        // Only those of the pack and what he wears are asked for their labels while nothing else is open.
        if (read->name.empty())
        {
            continue;
        }
        ++looked;
        Thing t = *there;
        t.price = read->price == -1 ? -1 : t.price;     // the file has the prices of the photos
        if (t.kind == Kind::Rune)
        {
            t.art = id == g_greed ? 55 : t.art;
            t.usable = false;
            for (const auto& row : artRows(real.kind))
            {
                t.usable |= std::find(row.begin(), row.end(), pageArt(t.art)) != row.end();
            }
        }
        describe(t, label, g_source->word(Panels::Game::Price));
        g_source->setRight(t.lines);
        differ(("oggetto " + std::to_string(id)).c_str(), shown(*read), shown(t));
    }
    for (size_t i = 0; i < 19; ++i)
    {
        const Place place = static_cast<Place>(i);
        differ("addosso", n(mine.wornAt(place)), n(*reinterpret_cast<const uint32_t*>(g_hero + kWorn + i * 4)));
    }
    for (const auto& row : artRows(real.kind))
    {
        for (const int art : row)
        {
            differ("nome dell'arte", mine.artName(art), g_source->artName(art));
            differ("frase dell'arte", mine.artSays(art), g_source->artSays(art));
            const int now = mine.artNow(art);
            differ("arte dall'etichetta", n(Live::artOf(Memoria::artLabel(now, 2))), n(now));
            differ("arte dall'etichetta grigia", n(Live::artOf(Memoria::artLabel(now, 0))), n(now));
            // A name nobody knows: by the sentence, when it is long enough and no other art of this class has it.
            const std::wstring says = g_source->artSays(now);
            int same = 0;
            for (const auto& others : artRows(real.kind))
            {
                for (const int other : others)
                {
                    same += g_source->artSays(mine.artNow(other)) == says;
                }
            }
            if (same == 1 && std::count_if(says.begin(), says.end(), [](wchar_t c) { return c != L' ' && c != L'\u00A0'; }) >= 24)
            {
                differ("arte dalla frase", n(Live::artOf(L"?\\n" + Panels::plain(says))), n(now));
            }
            float a = 0.0f, b = 0.0f;
            for (const int level : {1, 2, 7})
            {
                differ("ricarica", n(mine.artRecharge(art, level, &a)), n(g_source->artRecharge(art, level, &b)));
            }
            differ("ricarica con la runa", n(a), n(b));
            // The file says so for its own hero; for another class it is a rune of the art, or none.
            const uint32_t rune = mine.runeOf(art);
            differ("runa", rune ? n(pageArt(mine.thing(rune)->art)) : L"", (real.kind == g_source->hero()->kind ? g_source->runeOf(art) : rune) ? n(art) : L"");
        }
    }
    const Thing* const horse = mine.horse(kOtherHorse);
    Thing there;
    describeHorse(there, Finestre::horseLabel(1), g_source->word(Panels::Game::Price));
    differ("cavallo", horse ? horse->name + n(horse->lines.size()) : L"", there.name + n(there.lines.size()));
    differ("cavallo che non c'e'", n(mine.horse(0) != nullptr), L"0");
    std::printf("regia: letti dalla memoria: %d oggetti con l'etichetta, %d errori\n", looked, bad);
    return bad + compareArts();
}
