// The picture files of Ancaria's own screens (anc.h).
#include "ddrawrhi/anc.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <new>
#include <system_error>
#include <thread>

namespace DDrawRhi::Anc
{
    namespace
    {
        using F = nvrhi::Format;

        // The file: this header, `count` entries, then every picture's levels one after the other.
#pragma pack(push, 1)
        struct Header
        {
            char magic[4];          // "ANCH"
            uint32_t version;       // 1
            uint32_t count;
            float units;
        };
        struct Entry
        {
            char name[16];
            uint32_t width, height;
            uint32_t format;        // kFormats
            uint32_t levels;
            uint64_t offset;
            uint64_t bytes;
        };
#pragma pack(pop)
        static_assert(sizeof(Header) == 16 && sizeof(Entry) == 48);

        struct Kind { F format; bool blocks; uint32_t bytes; };     // of a 4x4 block or of a pixel
        constexpr Kind kFormats[] = {{F::BC7_UNORM, true, 16}, {F::BC5_UNORM, true, 16}, {F::RGBA8_UNORM, false, 4}, {F::RG16_UNORM, false, 4}};

        bool readFile(Reading& r, const std::string& who, const std::wstring& file, const std::vector<std::string>& names, uint32_t height)
        {
            const auto fail = [&](const char* why) {
                LOG("{}: its pictures {}", who, why);
                return false;
            };
            FILE* f = nullptr;
            Header h = {};
            if (_wfopen_s(&f, file.c_str(), L"rb") != 0 || !f || std::fread(&h, sizeof(h), 1, f) != 1 || std::memcmp(h.magic, "ANCH", 4) != 0 ||
                h.version != 1 || h.count > 64)
            {
                if (f)
                {
                    std::fclose(f);
                }
                return fail("can't be read");
            }
            const std::unique_ptr<FILE, int (*)(FILE*)> closed(f, &std::fclose);
            std::vector<Entry> entries(h.count);
            if (std::fread(entries.data(), sizeof(Entry), entries.size(), f) != entries.size())
            {
                return fail("are cut short");
            }
            r.units = h.units;
            r.pictures.assign(names.size(), {});
            for (const Entry& e : entries)
            {
                const auto which = std::find_if(names.begin(), names.end(), [&](const std::string& n) { return std::strncmp(n.c_str(), e.name, sizeof(e.name)) == 0; });
                if (which == names.end() || e.format >= std::size(kFormats) || !e.width || !e.height || !e.levels || e.levels > 15)
                {
                    continue;
                }
                Picture& p = r.pictures[which - names.begin()];
                const Kind& kind = kFormats[e.format];
                p.format = kind.format;
                uint32_t first = 0;
                while (which == names.begin() && height && first + 1 < e.levels && (e.height >> (first + 1)) >= height)
                {
                    ++first;
                }
                uint64_t at = 0, skipped = 0;
                for (uint32_t l = 0; l < e.levels; ++l)
                {
                    const uint32_t w = std::max(e.width >> l, 1u), rows = std::max(e.height >> l, 1u);
                    const size_t pitch = size_t(kind.blocks ? (w + 3) / 4 : w) * kind.bytes;
                    const size_t bytes = pitch * (kind.blocks ? (rows + 3) / 4 : rows);
                    if (l >= first)
                    {
                        p.levels.push_back({w, rows, pitch, static_cast<size_t>(at - skipped)});
                    }
                    else
                    {
                        skipped += bytes;
                    }
                    at += bytes;
                }
                if (at != e.bytes || _fseeki64(f, static_cast<long long>(e.offset + skipped), SEEK_SET) != 0)
                {
                    return fail("have another size");
                }
                p.data.resize(static_cast<size_t>(at - skipped));
                if (std::fread(p.data.data(), 1, p.data.size(), f) != p.data.size())
                {
                    return fail("are cut short");
                }
            }
            for (const Picture& p : r.pictures)
            {
                if (p.levels.empty())
                {
                    return fail("are not all there");
                }
            }
            return true;
        }

        // The game's process has 2 GB of addresses, and a disk can be slow to answer: what can't be read at once is tried twice more. Thrown out of a
        // thread, an exception would end the game.
        void readIfRoom(std::shared_ptr<Reading> r, std::string who, std::wstring file, std::vector<std::string> names, uint32_t height)
        {
            for (int left = 2;; --left)
            {
                try
                {
                    if (readFile(*r, who, file, names, height))
                    {
                        r->state = 1;
                        return;
                    }
                }
                catch (const std::bad_alloc&)
                {
                    LOG("{}: no memory for its pictures", who);
                }
                r->pictures.clear();
                if (!left)
                {
                    r->state = -1;
                    return;
                }
                Sleep(700);
            }
        }
    }

    std::wstring path(const wchar_t* file, const wchar_t* given)
    {
        wchar_t there[1024];
        const DWORD n = GetEnvironmentVariableW(given, there, static_cast<DWORD>(std::size(there)));
        return n > 0 && n < std::size(there) ? std::wstring(there, n) : std::wstring(L".\\ancaria\\") + file;
    }

    std::shared_ptr<Reading> read(const char* who, const std::wstring& file, const std::vector<std::string>& names, uint32_t height)
    {
        auto reading = std::make_shared<Reading>();
        try
        {
            std::thread(readIfRoom, reading, std::string(who), file, names, height).detach();
        }
        catch (const std::system_error&)    // no room for one more thread
        {
            reading->state = -1;
        }
        return reading;
    }

    nvrhi::TextureHandle upload(Context::Cmd* cmd, Picture& picture, const std::string& name)
    {
        nvrhi::TextureHandle texture = Context::device()->createTexture(nvrhi::TextureDesc().setWidth(picture.levels[0].width).setHeight(picture.levels[0].height)
            .setFormat(picture.format).setMipLevels(static_cast<uint32_t>(picture.levels.size())).setDebugName(name)
            .setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
        for (uint32_t l = 0; texture && l < picture.levels.size(); ++l)
        {
            cmd->writeTexture(texture, 0, l, picture.data.data() + picture.levels[l].at, picture.levels[l].pitch);
        }
        picture.data = {};
        return texture;
    }
}
