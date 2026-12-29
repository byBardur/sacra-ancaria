#include "texture_loader.h"
#include "render/glints.h"
#include "ddrawrhi/surface.h"
#include "ddrawrhi/texture_stream.h"
#include "engine/sacred_addr.h"
#include "game/files.h"
#include "render/snowfall.h"
#include "sacred/render.h"
#include "settings/config/ddraw.h"
#include "settings/config/render.h"
#include "log.h"
#include "patch.h"

#include <atomic>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>

namespace
{
    using namespace Sacred;
    namespace TextureStream = DDrawRhi::TextureStream;
    using DDrawRhi::Surface;

    // The loader's table of entries (Texture.TMP), a vector at cTextureLoader + 0x88 (first, end), indexed by cTexture + 0x10.
#pragma pack(push, 1)
    struct Record
    {
        char name[0x20];
        uint16_t width, height;
        uint8_t type;
        uint32_t size;
        uint8_t slot;
        uint32_t offset;
        uint8_t _2E[0x50 - 0x2E];
    };
#pragma pack(pop)
    static_assert(sizeof(Record) == 0x50);

    // What cTextureLoader::load fills of a cTexture.
    struct LoadedTexture
    {
        uint8_t _00[0x10];
        uint32_t index;
        IDirectDrawSurface7* surface;
        uint32_t bytes;     // what the manager counts against its budget: 2 a pixel
        uint16_t width, height;
    };
    static_assert(offsetof(LoadedTexture, surface) == 0x14 && offsetof(LoadedTexture, width) == 0x1C);

    constexpr int kSlots = 32;
    constexpr uint32_t kMaxSide = 2048;
    constexpr size_t kMaxRecords = 1 << 20;     // the game's own: 25,541

    // The first texture of each pak: its header there names the texture the loader's table does.
    bool pakMatches(const Record& r)
    {
        static int8_t known[kSlots] = {};   // engine thread only: 1 yes, -1 no
        if (r.slot >= kSlots)
        {
            return false;
        }
        if (!known[r.slot])
        {
            const bool ok = TextureStream::entryNamed(r.slot, r.offset, r.name, sizeof(r.name));
            known[r.slot] = ok ? 1 : -1;
            if (!ok)
            {
                LOG("Texture streaming: pak {} is not laid out as expected; its textures load as before", r.slot);
            }
        }
        return known[r.slot] > 0;
    }

    std::string_view nameOf(const Record& r)
    {
        return std::string_view(r.name, strnlen(r.name, sizeof(r.name)));
    }

    // A loose file in PAK\ replaces the entry; where the mods of others stay out version.dll does not let the game see it.
    bool loose(const Record& r)
    {
        if (!GameFiles::othersMods())
        {
            return false;
        }
        char path[8 + sizeof(r.name) + 1] = ".\\PAK\\";
        strncat_s(path, r.name, sizeof(r.name));
        return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    }

    // What another mod brought goes into every entry of that name, before the first texture is loaded. The game asks for the floors and the
    // objects by the number written in tiles.pak and mixed.pak, so always for texture.pak's entry and never for an added pak's; and for all
    // the others by name, where the last pak wins: Ancaria's (version.dll puts them last, so that the numbers of the others stay as they are).
    void giveWay(void* loader)
    {
        static const Record* done = nullptr;    // engine thread only
        Record* const first = *reinterpret_cast<Record**>(static_cast<uint8_t*>(loader) + 0x88);
        Record* const end = *reinterpret_cast<Record**>(static_cast<uint8_t*>(loader) + 0x8C);
        if (!first || first == done)
        {
            return;
        }
        done = first;
        const size_t bytes = end > first ? reinterpret_cast<uintptr_t>(end) - reinterpret_cast<uintptr_t>(first) : 0;
        if (!bytes || bytes % sizeof(Record) || bytes / sizeof(Record) > kMaxRecords)
        {
            LOG("Texture streaming: the game's table of textures is not laid out as expected; the paks of other mods stay as the game takes them");
            return;
        }
        const auto key = [](const Record& r) { return TextureStream::upper(nameOf(r)); };
        std::unordered_map<std::string, Record> theirs;
        for (const Record* r = first; r != end; ++r)
        {
            if (r->name[0] && TextureStream::someoneElses(r->slot, nameOf(*r)))
            {
                theirs[key(*r)] = *r;   // of more than one the last, as in the game
            }
        }
        uint32_t taken = 0;
        for (Record* r = first; r != end && !theirs.empty(); ++r)
        {
            const auto other = r->name[0] ? theirs.find(key(*r)) : theirs.end();
            if (other != theirs.end() && (other->second.slot != r->slot || other->second.offset != r->offset))
            {
                *r = other->second;
                ++taken;
            }
        }
        if (!theirs.empty())
        {
            LOG("Texture streaming: {} pictures brought by other mods, in place of {} entries of the same name", theirs.size(), taken);
        }
    }

    // Ancaria's picture for the entry, but for one that another mod's pak brought.
    const DDrawRhi::AncariaPack::Picture* ancarias(const Record& r)
    {
        const DDrawRhi::AncariaPack::Picture* picture = DDrawRhi::AncariaPack::find(nameOf(r));
        return picture && !TextureStream::someoneElses(r.slot, nameOf(r)) ? picture : nullptr;
    }

    // The map in the corner and the large one over the world are put together from the game's pictures of its sectors: Ancaria's snow lies on them as
    // it does out there (ff.hlsl's innevata), and they are drawn in ink (inInk). Their names are MINIMAP, the column and the row, three figures each.
    bool isOfMap(std::string_view name, int (&at)[2])
    {
        constexpr std::string_view kMap = "MINIMAP";
        if (name.size() < kMap.size() + 6 || _strnicmp(name.data(), kMap.data(), kMap.size()) != 0)
        {
            return false;
        }
        for (size_t i = 0; i < 6; ++i)
        {
            const char c = name[kMap.size() + i];
            if (c < '0' || c > '9')
            {
                return false;
            }
            at[i / 3] = at[i / 3] * 10 + (c - '0');
        }
        return true;
    }

    // As cTextureLoader::load, but the pixels come later. False: nothing done, the game's loader takes it.
    bool load(const void* loader, LoadedTexture& texture)
    {
        const Record* records = *reinterpret_cast<const Record* const*>(static_cast<const uint8_t*>(loader) + 0x88);
        if (!records || !texture.index || texture.surface)
        {
            return false;
        }
        const Record& r = records[texture.index];
        const bool packed = r.type == 4;
        if ((r.type > 2 && !packed && r.type != 6) || !r.width || !r.height || r.width > kMaxSide || r.height > kMaxSide)
        {
            return false;
        }
        // One of Ancaria's pictures, if it has the entry's size or twice, four or eight times that (with the levels down to the
        // entry's size: texture_stream.cpp's read wants it): the pak is not read then.
        const DDrawRhi::AncariaPack::Picture* picture = ancarias(r);
        if (picture)
        {
            uint32_t level = 0;
            while (level < 3 && picture->width > uint32_t(r.width) << level)
            {
                ++level;
            }
            if (picture->width != uint32_t(r.width) << level || picture->height != uint32_t(r.height) << level || (level && picture->levels <= level))
            {
                picture = nullptr;
            }
        }
        TextureStream::Source source;
        source.picture = picture;
        source.slot = r.slot;
        source.type = r.type;
        source.width = r.width;
        source.height = r.height;
        source.offset = r.offset;
        source.size = r.size;
        source.hints = DDrawRhi::Figures::hintsOf(nameOf(r));
        source.shines = Glints::of(nameOf(r));
        int sector[2] = {};
        source.ofMap = isOfMap(nameOf(r), sector);
        source.snows = source.ofMap ? Snowfall::takesPicture(sector[0], sector[1]) : 0;
        const uint32_t pixelBytes = uint32_t(r.width) * r.height * source.bytesPerPixel();
        if (!picture && ((packed ? r.size > pixelBytes * 2 : r.size < pixelBytes) || !r.size))
        {
            return false;
        }
        if (loose(r) || (!picture && !pakMatches(r)))
        {
            return false;
        }

        cTextureManager* manager = cTextureManager::instance();
        dxDriver7* driver = *Addr::g_pDxDriver;
        if (!manager || !driver)
        {
            return false;
        }
        Addr::cTextureManager_makeRoom(manager, 0, 0, 0, 0);
        DDPIXELFORMAT pf = {};
        pf.dwFlags = DDPF_ALPHAPIXELS | DDPF_ALPHA;     // the loader's flags
        pf.dwRGBAlphaBitMask = r.type == 6 ? 0xFF000000u : 0xF000u;
        Addr::dxDriver7_textureFormat(driver, r.type == 6 ? 32 : 16, &pf);
        IDirectDrawSurface7* surface = Addr::dxDriver7_createSurface(driver, 1, r.width, r.height, 1, &pf);
        if (!surface)
        {
            Addr::cTextureManager_purge(manager, 0);
            surface = Addr::dxDriver7_createSurface(driver, 1, r.width, r.height, 1, &pf);
        }
        if (!surface)
        {
            return false;
        }
        Surface* ours = Surface::from(surface);
        if (!ours || !ours->stream(source))
        {
            surface->Release();
            return false;
        }
        texture.surface = surface;
        texture.bytes = uint32_t(r.width) * r.height * 2;
        texture.width = r.width;
        texture.height = r.height;
        return true;
    }

    decltype(Addr::cTextureLoader_load)::Ptr g_origLoad = nullptr;
    std::atomic<const Record* const*> g_records{nullptr};
    bool g_streams = false;

    bool __fastcall hookLoad(void* loader, void* edx, cTexture* texture)
    {
        giveWay(loader);
        if (!g_streams)
        {
            return g_origLoad(loader, edx, texture);
        }
        LoadedTexture& t = *reinterpret_cast<LoadedTexture*>(texture);
        g_records = reinterpret_cast<const Record* const*>(static_cast<const uint8_t*>(loader) + 0x88);
        if (load(loader, t))
        {
            return true;
        }
        static uint32_t left = 0;   // engine thread only
        ++left;
        if (!(left & (left - 1)))
        {
            const Record* records = *reinterpret_cast<const Record* const*>(static_cast<const uint8_t*>(loader) + 0x88);
            const Record* r = records && t.index ? records + t.index : nullptr;
            LOG("Texture streaming: {} textures left to the game's loader (this one: type {}, {})", left,
                r ? int(r->type) : -1, r ? nameOf(*r) : std::string_view());
        }
        return g_origLoad(loader, edx, texture);
    }
}

std::string_view TextureLoader::name(uint32_t index)
{
    const Record* const* table = g_records;
    const Record* records = table ? *table : nullptr;
    return records && index ? nameOf(records[index]) : std::string_view();
}

const DDrawRhi::AncariaPack::Picture* TextureLoader::picture(uint32_t index)
{
    const Record* const* table = g_records;
    const Record* records = table ? *table : nullptr;
    return records && index && !loose(records[index]) ? ancarias(records[index]) : nullptr;
}

void TextureLoader::install()
{
    const bool wanted = Config::ddraw.nvrhi && Config::render.textureStreaming;
    g_streams = wanted && Addr::cTextureLoader_load && Addr::cTextureManager_makeRoom && Addr::cTextureManager_purge && Addr::g_pDxDriver &&
        Addr::dxDriver7_textureFormat && Addr::dxDriver7_createSurface && Addr::g_pTextureManager;
    if (wanted && !g_streams)
    {
        LOG("Texture streaming: the game's loader was not found; textures load as before");
    }
    if (Addr::cTextureLoader_load)      // also without the streaming: other mods' paks, giveWay
    {
        Patch::hook(g_origLoad, static_cast<uintptr_t>(Addr::cTextureLoader_load), &hookLoad, "cTextureLoader::load");
    }
    if (g_streams)
    {
        LOG("Texture streaming: the game's pak textures load in the background");
    }
}
