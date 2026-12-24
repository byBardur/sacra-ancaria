#include "dati.h"

#include <libdeflate.h>
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace
{
    using namespace Dati;

    struct SectorInfo
    {
        uint32_t tiles, offset, size;
        uint16_t flags;
        const uint8_t* record;
    };

    struct World
    {
        File keyx, wldx;
        Pak statics, floor, items, tiles, mixed;
        std::map<std::pair<int, int>, SectorInfo> sectors;
        std::map<std::pair<int, int>, std::unique_ptr<SectorObject>> loaded;
        std::vector<Sacred::TileDef> defs;
        std::unordered_map<uint32_t, Frame> frames;
        std::unordered_map<std::string, uint32_t> handles;
        std::vector<std::string> names{""};
        std::vector<std::string> pakNames;                      // texture.pak's, by number
        std::unordered_map<std::string, TextureEntry> pakEntries;
    } w;

    template <class T>
    T at(const uint8_t* p, size_t offset)
    {
        T v;
        std::memcpy(&v, p + offset, sizeof(v));
        return v;
    }

    std::string text(const uint8_t* p, size_t n)
    {
        std::string s(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), n));
        std::transform(s.begin(), s.end(), s.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
        return s;
    }
}

namespace
{
    // The names in texture.pak: a header at each entry's place.
    bool readTexturePak(const std::wstring& path)
    {
        const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        const auto readAt = [f](uint32_t offset, void* into, uint32_t bytes) {
            OVERLAPPED at = {};
            at.Offset = offset;
            DWORD done = 0;
            return ReadFile(f, into, bytes, &done, &at) && done == bytes;
        };
        uint8_t head[12] = {};
        bool ok = readAt(0, head, sizeof(head)) && std::memcmp(head, "TEX", 3) == 0;
        const uint32_t n = ok ? at<uint32_t>(head, 4) : 0;
        std::vector<uint32_t> index(size_t(n) * 3);
        ok = ok && n < 65536 && readAt(0x100, index.data(), n * 12);
        w.pakNames.assign(n, "");
        for (uint32_t i = 0; ok && i < n; ++i)
        {
            uint8_t h[37] = {};
            const uint32_t offset = index[i * 3 + 1];
            if (offset && readAt(offset, h, sizeof(h)))
            {
                w.pakNames[i] = text(h, 32);
                w.pakEntries.try_emplace(w.pakNames[i], TextureEntry{static_cast<uint8_t>(index[i * 3]), at<uint16_t>(h, 32), at<uint16_t>(h, 34),
                    offset, index[i * 3 + 2]});
            }
        }
        CloseHandle(f);
        return ok;
    }
}

bool Dati::File::open(const std::wstring& path)
{
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    LARGE_INTEGER n = {};
    GetFileSizeEx(f, &n);
    const HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
    data = m ? static_cast<const uint8_t*>(MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    size = static_cast<size_t>(n.QuadPart);
    if (m)
    {
        CloseHandle(m);
    }
    CloseHandle(f);
    return data != nullptr;
}

bool Dati::Pak::open(const std::wstring& path)
{
    if (!file.open(path) || file.size < 0x100)
    {
        return false;
    }
    count = at<uint32_t>(file.data, 4);
    return 0x100 + size_t(count) * 12 <= file.size;
}

uint32_t Dati::Pak::size(uint32_t i) const
{
    return i && i < count ? at<uint32_t>(file.data, 0x100 + size_t(i) * 12 + 8) : 0;
}

const uint8_t* Dati::Pak::entry(uint32_t i, uint32_t need) const
{
    if (!i || i >= count)
    {
        return nullptr;
    }
    const uint8_t* e = file.data + 0x100 + size_t(i) * 12;
    const uint32_t offset = at<uint32_t>(e, 4), bytes = at<uint32_t>(e, 8);
    return offset && bytes >= need && size_t(offset) + bytes <= file.size ? file.data + offset : nullptr;
}

bool Dati::open(const std::wstring& game, std::string& error)
{
    const auto need = [&](bool ok, const char* what) {
        if (!ok && error.empty())
        {
            error = what;
        }
        return ok;
    };
    if (!need(w.keyx.open(game + L"\\World\\sectors.keyx"), "World\\sectors.keyx") || !need(w.wldx.open(game + L"\\World\\sectors.wldx"), "World\\sectors.wldx") ||
        !need(w.statics.open(game + L"\\World\\Static.PAK"), "World\\Static.PAK") || !need(w.floor.open(game + L"\\World\\Floor.PAK"), "World\\Floor.PAK") ||
        !need(w.items.open(game + L"\\pak\\Items.pak"), "pak\\Items.pak") || !need(w.tiles.open(game + L"\\pak\\tiles.pak"), "pak\\tiles.pak") ||
        !need(w.mixed.open(game + L"\\pak\\mixed.pak"), "pak\\mixed.pak") || !need(readTexturePak(game + L"\\pak\\texture.pak"), "pak\\texture.pak"))
    {
        return false;
    }
    const uint32_t n = at<uint32_t>(w.keyx.data, 4);
    for (uint32_t i = 0; i < n && 0x100 + size_t(i + 1) * 0x300 <= w.keyx.size; ++i)
    {
        const uint8_t* r = w.keyx.data + 0x100 + size_t(i) * 0x300;
        const uint32_t client = at<uint32_t>(r, 32);
        w.sectors[{int(client % 100), int(client / 100)}] = {at<uint32_t>(r, 76 + 12 * 11 + 4), at<uint32_t>(r, 76 + 12 * 13 + 4),
            at<uint32_t>(r, 76 + 12 * 13 + 8), at<uint16_t>(r, 0x1CC), r};
    }
    w.defs.resize(w.tiles.count);
    for (uint32_t i = 1; i < w.tiles.count; ++i)
    {
        if (const uint8_t* d = w.tiles.entry(i, 64))
        {
            std::memcpy(&w.defs[i], d, 64);
            w.defs[i].texture = texture(text(d, 32));
        }
    }
    return true;
}

Dati::SectorObject* Dati::sector(int column, int row)
{
    auto& slot = w.loaded[{column, row}];
    if (slot)
    {
        return slot->game()->tiles ? slot.get() : nullptr;
    }
    slot = std::make_unique<SectorObject>();
    const auto it = w.sectors.find({column, row});
    if (it == w.sectors.end())
    {
        return nullptr;
    }
    const SectorInfo& s = it->second;
    static libdeflate_decompressor* const inflate = libdeflate_alloc_decompressor();
    size_t got = 0;
    libdeflate_result r = LIBDEFLATE_INSUFFICIENT_SPACE;
    if (size_t(s.offset) + s.size <= w.wldx.size)
    {
        for (size_t room = 512u << 10; r == LIBDEFLATE_INSUFFICIENT_SPACE && room <= (32u << 20); room *= 2)
        {
            slot->blob.resize(room);
            r = libdeflate_zlib_decompress(inflate, w.wldx.data + s.offset, s.size, slot->blob.data(), room, &got);
        }
    }
    if (r != LIBDEFLATE_SUCCESS || size_t(s.tiles) + 4096 * sizeof(Sacred::Tile) > got)
    {
        slot->blob = {};
        return nullptr;
    }
    slot->blob.resize(got);
    slot->blob.shrink_to_fit();
    std::memcpy(slot->record, s.record + 0x1E9, sizeof(slot->record));
    slot->dungeon = (s.flags & 4) != 0;
    Sacred::Sector* g = slot->game();
    g->originX = column * Sacred::Sector::size;
    g->originY = row * Sacred::Sector::size;
    g->tiles = reinterpret_cast<Sacred::Tile*>(slot->blob.data() + s.tiles);
    const uint8_t* record = slot->record;
    std::memcpy(slot->bytes + 0x17C, &record, sizeof(record));
    return slot.get();
}

const uint8_t* Dati::staticRecord(uint32_t id) { return w.statics.entry(id, 64); }
const uint8_t* Dati::item(uint32_t type) { return w.items.entry(type, 128); }
const uint8_t* Dati::layer(uint32_t id) { return w.floor.entry(id, 16); }
const std::vector<Sacred::TileDef>& Dati::tileDefs() { return w.defs; }
const std::string& Dati::textureName(uint32_t handle) { return w.names[handle < w.names.size() ? handle : 0]; }
size_t Dati::textures() { return w.names.size(); }

const char* Dati::itemName(uint32_t type)
{
    const uint8_t* d = item(type);
    return d ? reinterpret_cast<const char*>(d + 0x37) : "";
}

uint32_t Dati::texture(const std::string& name)
{
    const auto [it, made] = w.handles.emplace(name, static_cast<uint32_t>(w.names.size()));
    if (made)
    {
        w.names.push_back(name);
    }
    return it->second;
}

const Dati::Frame* Dati::frame(uint32_t number)
{
    const auto [it, made] = w.frames.try_emplace(number);
    if (made)
    {
        const uint8_t* d = w.mixed.entry(number, 16);
        const uint32_t n = d ? std::min(at<uint32_t>(d, 0), (w.mixed.size(number) - 16) / 64) : 0;
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint8_t* p = d + 16 + size_t(i) * 64;
            FrameQuad q;
            q.texture = texture(text(p, 32));
            q.right = at<int16_t>(p, 36);
            q.bottom = at<int16_t>(p, 38);
            q.left = at<int16_t>(p, 40);
            q.top = at<int16_t>(p, 42);
            std::memcpy(&q.u0, p + 48, 16);
            it->second.quads.push_back(q);
        }
        it->second.count = n;
    }
    return it->second.count ? &it->second : nullptr;
}

uint32_t Dati::textureAt(uint32_t index)
{
    return index && index < w.pakNames.size() && !w.pakNames[index].empty() ? texture(w.pakNames[index]) : 0;
}

const Dati::TextureEntry* Dati::textureEntry(const std::string& name)
{
    const auto it = w.pakEntries.find(name);
    return it != w.pakEntries.end() ? &it->second : nullptr;
}
