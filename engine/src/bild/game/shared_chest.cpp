// The chest all heroes of the player share (shared_chest.h).
#include "pch.h"
#include "game/shared_chest.h"
#include "engine/sacred_addr.h"
#include "fmt.h"
#include "game/chest_ledger.h"
#include "game/creatures.h"
#include "game/files.h"
#include "game/language.h"
#include "game/saddlebags.h"
#include "game/savegames.h"
#include "game/saving.h"
#include "game/script.h"
#include "game/thing_stream.h"
#include "game/things.h"
#include "log.h"
#include "patch.h"
#include "sacred/mouse.h"
#include "sacred/object.h"
#include "sacred/text.h"
#include "settings/config/debug.h"
#include "settings/config/game.h"
#include "sig.h"
#include "ui/note.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <set>

namespace
{
    using namespace Sacred;
    using namespace ThingStream;
    using Creatures::at;
    using Creatures::put;
    using W = cUI_Manager::Window;
    namespace L = ChestLedger;

    // A container, and what the window of the chest knows (saddlebags.cpp).
    constexpr size_t kSize = 0x1180, kCells = 0x18, kCell = 12, kColumnsAt = 0x115C, kRowsAt = 0x115E, kLeft = 0x1164, kTop = 0x1166;
    constexpr size_t kWindowChest = 0x154, kWindowShows = 0x158;
    constexpr int kColumns = 20, kRows = 10, kPlaces = kColumns * kRows;
    constexpr uint32_t kStream = 0x1B;                  // the version of the game's savegames: how it reads what it has written
    constexpr uint32_t kTypes = 0x7E60;
    constexpr uint64_t kBegins = 134116992000000000ull;  // a FILETIME: the first of January 2026. The versions of the chest are seconds since then
    constexpr int kTries = 12;                          // of a hero who leaves: three seconds
    constexpr char kWho[] = "ancaria_chest_who", kVersion[] = "ancaria_chest_at", kBase[] = "ancaria_chest_from", kWaits[] = "ancaria_chest_waits";

    Global<uint8_t*> g_containers{};
    Global<uint8_t*> g_typeManager{};
    Thiscall<void(void* types, uint32_t type, uint16_t* w, uint16_t* h)> g_size{};
    Thiscall<uint32_t(uint8_t* container, uint32_t w, uint32_t h, uint16_t* cell, uint32_t byRows)> g_room{};
    Thiscall<uint32_t(uint8_t* container, uint32_t cell, uint32_t id, uint32_t w, uint32_t h, uint32_t)> g_lay{};
    Thiscall<uint32_t(uint8_t* container, uint32_t id, uint32_t)> g_take{};
    Thiscall<uint32_t(cObjectManager* objects, uint32_t type, uint32_t id, uint32_t, uint32_t)> g_make{};
    Thiscall<void(cObjectManager* objects, uint32_t id, uint32_t, uint32_t, uint32_t)> g_destroy{};
    Thiscall<uint32_t(void* containers, Stream* stream, uint32_t write, uint32_t version)> g_all{};
    Thiscall<uint32_t(void* engine, const char* path)> g_write{};
    uintptr_t g_end = 0;
    decltype(g_all)::Ptr g_origAll = nullptr;
    decltype(g_write)::Ptr g_origWrite = nullptr;
    void(__cdecl* g_origEnd)() = nullptr;

    const Sig::Entry kSigs[] = {
        {"the containers, for the shared chest", "64 89 25 00 00 00 00 51 A1 ?? ?? ?? ?? 85 C0 75 65", 9, Sig::Take::Abs32, &g_containers},                 // 00AD4448
        {"g_pTypeManager, for the shared chest", "8B 0D ?? ?? ?? ?? 55 57 89 5C 24 28 89 6C 24 2C", 2, Sig::Take::Abs32, &g_typeManager},                   // 00AAB5E4
        {"a type's cells, for the shared chest", "8B 44 24 04 53 56 3D 60 7E 00 00 57 7D 36", 0, Sig::Take::Match, &g_size},                                // 00428D60
        {"a container's room, for the shared chest", "8A 44 24 10 53 55 56 57 8B F9", 0, Sig::Take::Match, &g_room},                                        // 005DABA0
        {"into the shared chest", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 78 53 8B 9C 24 94 00 00 00", 0, Sig::Take::Match, &g_lay},  // 005D9F00
        {"out of the shared chest", "83 EC 08 53 55 56 57 8B F9 33 D2", 0, Sig::Take::Match, &g_take},                                                      // 005DA630
        {"a thing is made, for the shared chest", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 81 EC BC 00 00 00", 0, Sig::Take::Match, &g_make},        // 005FB530
        {"a thing goes, for the shared chest", "00 6A 01 6A 00 6A 00 56 E8 ?? ?? ?? ?? 43 83 FB 13", 9, Sig::Take::Rel32, &g_destroy},                                              // 00463ED2 -> 005FBDB0, which game/steeds.cpp hooks
        {"all containers to or from a savegame", "81 EC 18 01 00 00 53 55 56 57 8B BC 24 2C 01 00 00 89 4C 24 14", 0, Sig::Take::Match, &g_all},             // 005DEFA0
        {"the containers go with their world", "89 2F 83 C7 04 4B 75 EC E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8", 14, Sig::Take::Rel32, &g_end},                    // 0060D5FB -> 005DEC60
        {"a savegame is written", "6A FF 68 ?? ?? ?? ?? 64 A1 00 00 00 00 50 64 89 25 00 00 00 00 81 EC 5C 0C 00 00", 0, Sig::Take::Match, &g_write},        // 00619BF0
    };

    struct
    {
        bool installed = false;
        bool fresh = true;              // a world has come since the last frame; `loaded`: out of a savegame
        bool loaded = false;
        bool ready = false;             // the chest in this world is as it is to be: from here on the savegames and the file are told of it
        ULONGLONG again = 0;            // the file couldn't be read: not before then
        int tries = 0;
        uint32_t who = 0, base = 0;     // the hero, and the version of the chest that he has before him
        L::Lot lot;                     // what lay there when he came, or when he last saved
        std::map<L::Key, std::string> bytes;    // of what waits for a place
        int waits = 0;
        uint32_t frames = 0;
        bool open = false;              // the window, in the last frame
        bool side = false;              // where he was the last time
    } g;
    std::atomic<int> g_chosen{-1};

    // The title, and what a hero is told whose chest couldn't be written down. What he finds in the window is in ui/panels/words.cpp.
    constexpr const char* kSays[11][2] = {
        {"Shared chest", "It couldn't be written to the disk. What has changed stays in this savegame, and goes to your other heroes with the next one."},
        {"Baule in comune", "Non si è potuto scrivere sul disco. I cambiamenti restano in questa partita e passano agli altri eroi al prossimo salvataggio."},
        {"Gemeinsame Truhe", "Sie konnte nicht auf die Festplatte geschrieben werden. Die Änderungen bleiben in diesem Spielstand und gehen beim nächsten Speichern an deine anderen Helden."},
        {"Coffre commun", "Il n'a pas pu être écrit sur le disque. Les changements restent dans cette partie et passeront à tes autres héros à la prochaine sauvegarde."},
        {"Cofre común", "No se pudo escribir en el disco. Los cambios quedan en esta partida y pasarán a tus otros héroes la próxima vez que guardes."},
        {"Wspólna skrzynia", "Nie udało się zapisać jej na dysku. Zmiany zostają w tym zapisie gry i trafią do innych bohaterów przy następnym zapisie."},
        {"Közös láda", "Nem sikerült a lemezre írni. A változások ebben a mentésben maradnak, és a következő mentéskor jutnak el a többi hősödhöz."},
        {"Общий сундук", "Не удалось записать его на диск. Изменения остаются в этом сохранении и перейдут к другим героям при следующем."},
        {"Společná truhla", "Nepodařilo se ji zapsat na disk. Změny zůstávají v této uložené hře a k ostatním hrdinům se dostanou při příštím uložení."},
        {"Baú comum", "Não foi possível gravá-lo no disco. As mudanças ficam neste jogo guardado e passam aos teus outros heróis na próxima gravação."},
        {"共有の宝箱", "ディスクに書き込めませんでした。変更はこのセーブデータに残り、次のセーブでほかのヒーローにも伝わります。"},
    };
    void sayNotWritten()
    {
        const auto& words = kSays[std::clamp(Language::ofOurs(Language::ofTheWords()), 0, 10)];
        Note::show(words[0], words[1], 8.0f);
    }

    // --- The file, and the savegame's own numbers.

    std::string path()
    {
        const std::string one = Saving::file(1);
        return one.substr(0, one.find_last_of("\\/") + 1) + "SharedChest";
    }

    uint32_t seconds()
    {
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        const uint64_t now = static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime;
        return now > kBegins ? static_cast<uint32_t>((now - kBegins) / 10000000) : 1;
    }
    uint32_t next(const L::Book& book) { return std::max(book.version + 1, seconds()); }

    // Two games may run at once: each has the file for itself from reading it to writing it.
    class Lock
    {
    public:
        Lock()
        {
            char full[MAX_PATH] = {};
            const DWORD n = GetFullPathNameA(path().c_str(), MAX_PATH, full, nullptr);
            uint32_t h = 2166136261u;
            for (DWORD i = 0; i < std::min<DWORD>(n, MAX_PATH - 1); ++i)
            {
                h = (h ^ static_cast<uint8_t>(std::tolower(static_cast<uint8_t>(full[i])))) * 16777619u;
            }
            m_mutex = CreateMutexA(nullptr, FALSE, Fmt::format("Local\\AncariaSharedChest-{:08X}", h).c_str());
            const DWORD how = m_mutex ? WaitForSingleObject(m_mutex, 4000) : WAIT_FAILED;
            m_held = how == WAIT_OBJECT_0 || how == WAIT_ABANDONED;
            if (!m_held)
            {
                LOG("SharedChest: another game has the file of it");
            }
        }
        ~Lock()
        {
            if (m_held)
            {
                ReleaseMutex(m_mutex);
            }
            if (m_mutex)
            {
                CloseHandle(m_mutex);
            }
        }
        Lock(const Lock&) = delete;
        Lock& operator=(const Lock&) = delete;
        explicit operator bool() const { return m_held; }

    private:
        HANDLE m_mutex = nullptr;
        bool m_held = false;
    };

    uint32_t number(const char* name)
    {
        int32_t v = 0;
        return GameScript::value(name, v) ? static_cast<uint32_t>(v) : 0;
    }
    bool keep(const char* name, uint32_t value) { return number(name) == value || GameScript::keep(name, static_cast<int32_t>(value)); }

    // Of a savegame from before there was any of this: all of the same hero's say the same.
    uint32_t byName(const cCreature* hero)
    {
        uint32_t h = (2166136261u ^ hero->type) * 16777619u;
        const wchar_t* const* const name = cTextResources::instance()->text(at<uint32_t>(hero, Creatures::kNameText));
        for (const wchar_t* c = name ? name[0] : nullptr; c && c < name[1]; ++c)
        {
            h = (h ^ *c) * 16777619u;
        }
        return h ? h : 1;
    }

    // --- Things.

    uint8_t* container(int which) { return *g_containers ? *g_containers + static_cast<size_t>(which) * kSize : nullptr; }
    uint8_t* cellAt(uint8_t* box, int cell) { return box + kCells + static_cast<size_t>(cell) * kCell; }

    std::string bytesOf(cObject* o)
    {
        Memory m;
        m.add(kStream);
        m.add(o->type);
        through(o, m, true, 0);
        return {m.bytes.begin(), m.bytes.end()};
    }

    // What makes it what it is: its type, the name that only it has, and its records without what it is worth, which the game reckons anew for every hero. 55 bytes all
    // objects have (its number, its type, where it lies), then what its model is doing, and a mark; how many things sit in its sockets and the record of each, its own,
    // eight bytes, the mark again; of a weapon another mark and four numbers. Ours are what they are called.
    L::Key keyOf(const cObject* o, std::string_view bytes)
    {
        constexpr std::string_view kMark("\xDE\xC0\xAD\xBA", 4), kWeapon("\x0D\xF0\xAD\xBA", 4);
        constexpr size_t kHead = 8, kCommon = 55, kRecord = 0x82, kWorth = 8;
        L::Key key;
        const auto number = [&](uint32_t n) { key.append(reinterpret_cast<const char*>(&n), sizeof(n)); };
        number(o->type);
        number(at<uint32_t>(o, Creatures::kNameText));
        const size_t mark = bytes.find(kMark, kHead + kCommon);
        if (Things::kindOf(o) >= 0 || mark == std::string_view::npos || mark + 5 > bytes.size())
        {
            return key;
        }
        size_t from = mark + 5;
        for (int i = static_cast<uint8_t>(bytes[mark + 4]); i >= 0 && from + kRecord <= bytes.size(); --i, from += kRecord)
        {
            key += bytes.substr(from, kWorth);
            key += bytes.substr(from + kWorth + 4, kRecord - kWorth - 4);
        }
        if (from + 32 <= bytes.size() && bytes.substr(from + 12, 4) == kWeapon)
        {
            key += bytes.substr(from + 16, 16);
        }
        return key;
    }
    uint32_t typeOf(const L::Key& key)
    {
        uint32_t type = 0;
        std::memcpy(&type, key.data(), std::min(key.size(), sizeof(type)));
        return type;
    }

    void destroy(uint32_t id) { g_destroy(cObjectManager::instance(), id, 1, 0, 0); }

    // Null: these bytes make no thing.
    cObject* make(std::string_view bytes, const cCreature* hero)
    {
        Memory m;
        m.bytes.assign(bytes.begin(), bytes.end());
        const uint32_t version = m.next(), type = m.next();
        cObjectManager* const objects = cObjectManager::instance();
        const uint32_t id = m.good && type && type < kTypes ? g_make(objects, type, 0, 0, 0) : 0;
        cObject* const o = id ? objects->object(id) : nullptr;
        if (!o)
        {
            return nullptr;
        }
        through(o, m, false, version);
        const bool whole = m.good && m.tell() == m.length();
        own(o, id, type, hero);
        if (!whole)
        {
            LOG("SharedChest: a thing of type {} has read {} bytes of {}", type, m.tell(), m.length());
            destroy(id);
            return nullptr;
        }
        if (const int kind = Things::kindOf(o); kind >= 0)
        {
            Things::make(o, kind);
        }
        return o;
    }

    struct Spot
    {
        uint16_t cell = 0, w = 0, h = 0;
    };
    // For a thing of that type: where it was, if there is room for it, or where there is any.
    bool room(uint32_t type, uint16_t wanted, Spot& to)
    {
        uint8_t* const box = container(SharedChest::kContainer);
        g_size(*g_typeManager, type, &to.w, &to.h);
        const int w = to.w, h = to.h;
        if (!box || !w || !h)
        {
            return false;
        }
        bool fits = wanted < kPlaces && wanted % kColumns + w <= kColumns && wanted / kColumns + h <= kRows;
        for (int y = 0; fits && y < h; ++y)
        {
            for (int x = 0; fits && x < w; ++x)
            {
                fits = !(cellAt(box, wanted + y * kColumns + x)[4] & 1);
            }
        }
        to.cell = wanted;
        return fits || (g_room(box, to.w, to.h, &to.cell, 0) & 0xFF) != 0;
    }
    void lay(const cObject* o, const Spot& at) { g_lay(container(SharedChest::kContainer), at.cell, o->id, at.w, at.h, 1); }

    struct Held
    {
        uint32_t id;
        uint16_t cell;
        cObject* object;                // null: there is no such object, for all that the cell says
    };
    std::vector<Held> held(int which)
    {
        std::vector<Held> all;
        uint8_t* const box = container(which);
        for (int i = 0; box && i < kPlaces; ++i)
        {
            const uint8_t* const cell = cellAt(box, i);
            if (const uint32_t id = at<uint32_t>(cell, 0); id && (cell[4] & 1))
            {
                all.push_back({id, static_cast<uint16_t>(i), there(id)});
            }
        }
        return all;
    }

    // What lies there.
    void lying(L::Lot& lot, std::map<L::Key, std::string>& made)
    {
        for (const Held& h : held(SharedChest::kContainer))
        {
            if (h.object)
            {
                std::string bytes = bytesOf(h.object);
                const L::Key key = keyOf(h.object, bytes);
                lot[key].push_back({h.cell, h.id});
                made[key] = std::move(bytes);
            }
        }
    }

    // What else he has of such things: in his backpack and his hands, on him, in his own chest, in his bags, on the mouse. What lies about somewhere or is for sale
    // isn't his: he would look for what he put in here and find that it is gone.
    L::Has elsewhere(const L::Book& book)
    {
        auto index = std::make_shared<std::optional<std::map<L::Key, std::vector<uint32_t>>>>();
        return [&book, index](const L::Key& key) {
            if (!*index)
            {
                index->emplace();
                std::set<uint32_t> types, his;
                for (const auto& [k, kind] : book.kinds)
                {
                    types.insert(typeOf(k));
                }
                constexpr int kBags = 2, kFarBags = 28, kOnHim = 31, kAllCells = (kColumnsAt - kCells) / kCell;     // what he has in his hands comes after the places of the pack
                for (const int which : {1, kFarBags, kOnHim})
                {
                    for (int i = 0; i < kAllCells; ++i)
                    {
                        his.insert(at<uint32_t>(cellAt(container(which), i), 0));
                    }
                }
                for (int which = kBags; which <= Saddlebags::kChest; ++which)
                {
                    for (const Held& h : held(which))
                    {
                        his.insert(h.id);
                    }
                }
                if (const cMouseItem* const hand = cMouse::instance()->heldItem; hand && hand->kind == 1)
                {
                    his.insert(hand->id);
                }
                for (const uint32_t id : his)
                {
                    if (cObject* const o = there(id); o && types.contains(o->type))
                    {
                        (**index)[keyOf(o, bytesOf(o))].push_back(id);
                    }
                }
            }
            const auto at = (*index)->find(key);
            return at == (*index)->end() ? std::vector<uint32_t>() : at->second;
        };
    }

    // What waits goes where there is room for it.
    int place(const cCreature* hero)
    {
        int laid = 0;
        g.waits = 0;
        for (auto& [key, lies] : g.lot)
        {
            for (L::Lies& l : lies)
            {
                if (l.id || l.how == L::How::Carried)
                {
                    continue;
                }
                const auto bytes = g.bytes.find(key);
                Spot spot;
                const bool fits = bytes != g.bytes.end() && room(typeOf(key), l.cell, spot);
                cObject* const o = fits ? make(bytes->second, hero) : nullptr;
                if (fits && !o)
                {
                    LOG("SharedChest: no thing of type {} can be made, it stays in the file", typeOf(key));
                }
                if (!o)
                {
                    ++g.waits;
                    continue;
                }
                lay(o, spot);
                l.id = o->id;
                ++laid;
            }
        }
        return laid;
    }

    void geometry()
    {
        uint8_t *const box = container(SharedChest::kContainer), *const chest = container(Saddlebags::kChest);
        put<uint16_t>(box, kColumnsAt, kColumns);
        put<uint16_t>(box, kRowsAt, kRows);
        put<uint16_t>(box, kLeft, at<uint16_t>(chest, kLeft));
        put<uint16_t>(box, kTop, at<uint16_t>(chest, kTop));
    }

    // A world has come: the chest in it becomes what the file says.
    void settle(const cCreature* hero)
    {
        const Lock lock;
        L::Book book;
        const L::Read how = lock ? L::load(path(), book) : L::Read::Busy;
        if (how == L::Read::Busy)
        {
            g.again = GetTickCount64() + (500ull << std::min(g.tries++, 7));
            return;
        }
        g.tries = 0;
        g.fresh = false;
        if (how == L::Read::Newer)
        {
            LOG("SharedChest: a later Sacra Ancaria has written the file of it, which this one doesn't touch");
            return;
        }
        if (how == L::Read::Older || how == L::Read::Damaged)
        {
            LOG("SharedChest: the file of it is damaged or gone{}", how == L::Read::Older ? ", this is a copy from before" : ", and so are its copies");
        }
        geometry();
        uint32_t who = number(kWho);
        if (!who)
        {
            std::random_device dice;
            who = g.loaded ? byName(hero) : dice() | 1;
        }
        const uint32_t version = number(kVersion), base = number(kBase);
        if (!keep(kWho, who))
        {
            LOG("SharedChest: the savegame doesn't keep who the hero is, so there is no shared chest");
            return;
        }
        L::Lot lies;
        std::map<L::Key, std::string> made;
        lying(lies, made);
        const size_t lay0 = held(SharedChest::kContainer).size();
        if (L::hear(book, next(book), who, version, base, lies, number(kWaits) != 0, made))
        {
            LOG("SharedChest: the file hears of what hero {:08X} did with his savegame of {}: {}", who, version, L::store(path(), book) ? "stored" : "it can't be stored");
        }
        g.who = who;
        g.base = book.version;
        g.lot = L::comes(book, who, version, base, lies, elsewhere(book));
        g.bytes = made;
        for (const auto& [key, kind] : book.kinds)
        {
            g.bytes.emplace(key, kind.bytes);
        }

        // All of it out of the chest, and what nobody speaks of any more out of the world. Then what the file doesn't have goes first: should there not be room for
        // all, this savegame alone knows of that.
        std::set<uint32_t> spoken;
        for (const auto& [key, all] : g.lot)
        {
            for (const L::Lies& l : all)
            {
                if (l.id && l.how != L::How::Carried)
                {
                    spoken.insert(l.id);
                }
            }
        }
        uint8_t* const box = container(SharedChest::kContainer);
        int gone = 0;
        for (const Held& h : held(SharedChest::kContainer))
        {
            if (h.object)
            {
                g_take(box, h.id, 1);
                if (!spoken.contains(h.id))
                {
                    destroy(h.id);
                    ++gone;
                }
            }
            else
            {
                LOG("SharedChest: there was no object {} in cell {}", h.id, h.cell);
            }
        }
        for (int i = 0; i < kPlaces; ++i)
        {
            std::memset(cellAt(box, i), 0, kCell);      // nothing of it is left
        }
        for (const bool filed : {false, true})
        {
            for (auto& [key, all] : g.lot)
            {
                for (L::Lies& l : all)
                {
                    cObject* const o = l.id && l.how != L::How::Carried && (l.how == L::How::Filed) == filed ? there(l.id) : nullptr;
                    if (Spot spot; o && room(o->type, l.cell, spot))
                    {
                        lay(o, spot);
                    }
                    else if (o)
                    {
                        destroy(l.id);
                        l.id = 0;
                    }
                }
            }
        }
        const int laid = place(hero);
        g.ready = true;
        g.frames = 0;
        LOG("SharedChest: hero {:08X} has a savegame of {} from {}, the file is of {}: {} of its {} things and {} moves. {} lay there, {} of them are gone, {} are made, {} wait for a place",
            who, version, base, book.version, held(SharedChest::kContainer).size(), book.count(), book.moves.size(), lay0, gone, laid, g.waits);
    }

    // --- The savegame.

    struct Turn
    {
        L::Book book;
        L::Lot now;
        std::map<L::Key, std::string> made;
        uint32_t version = 0;
        bool news = false, others = false, mine = false;    // mine: the file can be written, too
        uint32_t was[3] = {};
    };

    // What the savegame that is about to be written is to know of the chest. `exported`: the hero leaves for a file of his own.
    void begin(Turn& t, bool locked, bool exported = false)
    {
        const L::Read how = locked ? L::load(path(), t.book) : L::Read::Busy;
        t.mine = how != L::Read::Busy && how != L::Read::Newer;
        if (t.mine && !L::knows(t.book, g.base))
        {
            LOG("SharedChest: the file of {} isn't the one he came with", t.book.version);
            L::Lot there;
            std::map<L::Key, std::string> made;
            lying(there, made);
            g.lot = L::comes(t.book, g.who, g.base, g.base, L::stayed(g.lot, there), elsewhere(t.book));
            for (const auto& [key, kind] : t.book.kinds)
            {
                g.bytes.emplace(key, kind.bytes);
            }
        }
        lying(t.now, t.made);
        bool waits = false;
        const cMouseItem* const hand = exported ? cMouse::instance()->heldItem : nullptr;
        for (const auto& [key, lies] : g.lot)
        {
            for (const L::Lies& l : lies)
            {
                if (l.how == L::How::Carried)
                {
                    continue;
                }
                if (!l.id)
                {
                    t.now[key].push_back({L::kNoCell, 0});
                    waits = true;
                }
                else if (hand && hand->kind == 1 && hand->id == l.id)
                {
                    t.now[key].push_back({l.cell, l.id});       // a savegame has what hangs from the mouse, an exported hero hasn't: it is there still
                }
                else
                {
                    continue;
                }
                if (const auto bytes = g.bytes.find(key); bytes != g.bytes.end())
                {
                    t.made.emplace(key, bytes->second);
                }
            }
        }
        t.news = !L::same(g.lot, t.now);
        t.version = t.news ? next(t.book) : g.base;
        t.version = t.news ? std::max(t.version, g.base + 1) : t.version;
        t.others = t.book.version != g.base;
        t.was[0] = number(kVersion);
        t.was[1] = number(kBase);
        t.was[2] = number(kWaits);
        if (!keep(kVersion, t.version) || !keep(kBase, g.base) || !keep(kWaits, waits ? 1 : 0))
        {
            LOG("SharedChest: the savegame doesn't keep its version");
        }
    }

    // It is written, or it isn't. False: the file of the chest isn't.
    bool end(Turn& t, bool written, bool tells = true)
    {
        if (!written)
        {
            keep(kVersion, t.was[0]);
            keep(kBase, t.was[1]);
            keep(kWaits, t.was[2]);
            LOG("SharedChest: the savegame wasn't written, so the file isn't, either");
            return true;
        }
        if (!t.news)
        {
            return true;
        }
        const size_t moves = t.book.moves.size();
        L::change(t.book, t.version, g.who, g.lot, t.now, t.made);
        if (!t.mine || !L::store(path(), t.book))
        {
            if (tells)
            {
                LOG("SharedChest: the file of it can't be written. The savegame of {} tells it the next time", t.version);
                sayNotWritten();
            }
            return false;
        }
        LOG("SharedChest: version {} is written: {} things, {} new moves", t.book.version, t.book.count(), static_cast<int>(t.book.moves.size()) - static_cast<int>(moves));
        g.lot = std::move(t.now);
        g.base = t.book.version;
        for (auto& [key, bytes] : t.made)
        {
            g.bytes[key] = std::move(bytes);
        }
        if (t.others)
        {
            g.fresh = g.loaded = true;          // somebody else has written there meanwhile: what the file has now comes to him too
            g.again = 0;
        }
        return true;
    }

    // The world is still the one whose chest was settled.
    bool mine() { return g.installed && g.ready && !g.fresh && *g_containers && GameScript::alone() && number(kWho) == g.who; }

    uint32_t __fastcall hookWrite(void* engine, void* edx, const char* path)
    {
        if (!mine())
        {
            return g_origWrite(engine, edx, path);
        }
        const Lock lock;
        Turn t;
        begin(t, static_cast<bool>(lock));
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        constexpr size_t kSlot = 0x68;                  // of the engine: the number it writes
        const uint32_t done = g_origWrite(engine, edx, path);
        end(t, (done & 0xFF) && Savegames::written(at<uint16_t>(engine, kSlot), static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime));
        return done;
    }

    uint32_t __fastcall hookAll(void* containers, void* edx, Stream* stream, uint32_t write, uint32_t version)
    {
        const uint32_t done = g_origAll(containers, edx, stream, write, version);
        if (!(write & 0xFF))
        {
            g.fresh = g.loaded = true;
            g.ready = false;
            g.again = 0;
        }
        return done;
    }

    void __cdecl hookEnd()
    {
        g.fresh = true;
        g.loaded = g.ready = false;
        g.again = 0;
        g_origEnd();
    }

    // --- The window.

    uint8_t* window() { return reinterpret_cast<uint8_t*>(UiState::window(W::chest)); }

    // The chest itself, and no saddlebags.
    bool open()
    {
        uint8_t* const w = UiState::shown(W::chest) ? window() : nullptr;
        return w && at<uint32_t>(w, kWindowChest) && !Saddlebags::showing();
    }

    void show(bool shared)
    {
        uint8_t* const w = window();
        geometry();
        put<uint8_t*>(w, kWindowShows, container(shared ? SharedChest::kContainer : Saddlebags::kChest));
    }

    // --- For tests.

    // Every thing there is in a container, once through the bytes and back: is it still the same?
    void compare(const cCreature* hero)
    {
        int same = 0, other = 0;
        for (int which = 0; which < 32; ++which)
        {
            for (const Held& h : held(which))
            {
                if (!h.object)
                {
                    continue;
                }
                const std::string bytes = bytesOf(h.object);
                const L::Key key = keyOf(h.object, bytes);
                cObject* const o = make(bytes, hero);
                const std::string again = o ? bytesOf(o) : std::string();
                if (o && keyOf(o, again) == key && again.size() == bytes.size())
                {
                    ++same;
                }
                else
                {
                    ++other;
                    LOG("SharedChest: NOT THE SAME: {} of type {} in container {}, {} bytes and {}, key {} and {}", h.id, h.object->type, which, bytes.size(), again.size(), key.size(), o ? keyOf(o, again).size() : 0);
                }
                if (o)
                {
                    std::string where;
                    for (size_t i = 0, n = 0; i < std::min(bytes.size(), again.size()) && n < 24; ++i)
                    {
                        if (bytes[i] != again[i])
                        {
                            where += Fmt::format(" {}:{:02X}>{:02X}", i, static_cast<uint8_t>(bytes[i]), static_cast<uint8_t>(again[i]));
                            ++n;
                        }
                    }
                    if (Config::debug.chest > 1)
                    {
                        LOG("SharedChest: {} of type {}, {} bytes, a key of {}:{}", h.id, o->type, bytes.size(), key.size(), where);
                    }
                    destroy(o->id);
                }
            }
        }
        LOG("SharedChest: {} things are the same once they have been through the bytes, {} are NOT", same, other);
    }
}

void SharedChest::install()
{
    if (!GameScript::there() || !Creatures::install() || Sig::resolve(kSigs) != 0)
    {
        LOG("SharedChest: off");
        return;
    }
    Patch::begin();
    bool ok = Patch::hook(g_origWrite, g_write.address, &hookWrite, "a savegame is written");
    ok = Patch::hook(g_origAll, g_all.address, &hookAll, "all containers to or from a savegame") && ok;
    ok = Patch::hook(g_origEnd, g_end, &hookEnd, "the containers go with their world") && ok;
    g.installed = Patch::commit() && ok;
    if (!g.installed)
    {
        LOG("SharedChest: the game can't be told of it");
    }
}

void SharedChest::frame()
{
    if (!g.installed)
    {
        return;
    }
    cObjectManager* const objects = cObjectManager::instance();
    const cCreature* const hero = objects && *g_containers && GameScript::alone() ? objects->hero() : nullptr;
    if (!hero)
    {
        g.open = false;
        return;
    }
    if (g.ready && !g.fresh && g.frames++ % 64 == 0 && number(kWho) != g.who)
    {
        LOG("SharedChest: this is another world");
        g.fresh = true;
        g.loaded = g.ready = false;
    }
    if (g.fresh && (g.ready || GameFiles::adds(Config::game.chest)) && GetTickCount64() >= g.again)
    {
        if (Config::debug.chest > 0)
        {
            compare(hero);
        }
        settle(hero);
    }
    if (!g.ready)
    {
        return;
    }
    if (g.waits && g.frames % 64 == 1 && !cMouse::instance()->heldItem)
    {
        if (const int laid = place(hero))
        {
            LOG("SharedChest: {} that waited have a place now, {} wait still", laid, g.waits);
        }
    }

    const int chosen = g_chosen.exchange(-1);
    const bool now = GameFiles::adds(Config::game.chest) && open();
    if (now && chosen >= 0)
    {
        g.side = chosen != 0;
        show(g.side);
    }
    else if (now && !g.open && g.side)
    {
        show(true);
    }
    else if (!now && window() && at<uint8_t*>(window(), kWindowShows) == container(kContainer))
    {
        put<uint8_t*>(window(), kWindowShows, container(Saddlebags::kChest));
    }
    g.open = now;
}

bool SharedChest::there()
{
    return g.installed && g.ready && GameFiles::adds(Config::game.chest) && open();
}

bool SharedChest::shown()
{
    return there() && at<uint8_t*>(window(), kWindowShows) == container(kContainer);
}

int SharedChest::waiting() { return g.waits; }

void SharedChest::choose(bool shared) { g_chosen = shared ? 1 : 0; }

void SharedChest::exporting()
{
    if (!mine())
    {
        return;
    }
    // What he leaves there has to be in the file now: he doesn't take it with him, and nobody else tells the file of it. So it isn't given up at once.
    for (int i = 0;; ++i)
    {
        const Lock lock;
        Turn t;
        begin(t, static_cast<bool>(lock), true);
        if (end(t, true, i == kTries))
        {
            return;
        }
        if (i == kTries)
        {
            keep(kVersion, g.base);         // else the file would hear from him, whose chest there is empty, that he has taken all of it
            keep(kBase, g.base);
            keep(kWaits, 0);
            return;
        }
        Sleep(250);
    }
}

std::vector<std::string> SharedChest::variables() { return {kWho, kVersion, kBase, kWaits}; }
