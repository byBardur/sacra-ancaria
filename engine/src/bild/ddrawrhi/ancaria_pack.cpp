#include "ddrawrhi/ancaria_pack.h"
#include "log.h"

#include <bcdec.h>
#include <libdeflate.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <string>

namespace DDrawRhi::AncariaPack
{
    namespace
    {
        struct Head
        {
            char magic[4];
            uint32_t pictures, drawings, none;
            uint64_t index;
        };
        static_assert(sizeof(Head) == 24);

        struct Pack
        {
            std::vector<HANDLE> files;
            std::vector<Picture> pictures;      // by name; `none`: the file it is in
            std::vector<Drawing> drawings;      // by number
            std::vector<uint32_t> places;       // a drawing's place in `drawings` by its number, one more than it is; 0: there is none
            std::vector<Picture> changes;       // kind 4, for the pictures whose `changes` name them
        };

        bool readAt(HANDLE file, uint64_t offset, void* into, uint32_t bytes)
        {
            OVERLAPPED at = {};
            at.Offset = static_cast<DWORD>(offset);
            at.OffsetHigh = static_cast<DWORD>(offset >> 32);
            DWORD done = 0;
            return ReadFile(file, into, bytes, &done, &at) && done == bytes;
        }

        // The bytes of all levels, `block` texels a side, `bytes` a block.
        uint64_t levelBytes(uint32_t w, uint32_t h, uint32_t levels, uint32_t block, uint32_t bytes)
        {
            uint64_t n = 0;
            for (uint32_t i = 0; i < levels; ++i)
            {
                n += uint64_t((std::max(w >> i, 1u) + block - 1) / block) * ((std::max(h >> i, 1u) + block - 1) / block) * bytes;
            }
            return n;
        }

        bool valid(const Picture& p, uint64_t end)
        {
            return p.width && p.height && p.width <= 4096 && p.height <= 4096 && p.levels >= 1 && p.levels <= 13 && p.kind >= 1 && p.kind <= 3 &&
                p.colorBytes == (p.kind == 3 ? 0 : p.blocks ? levelBytes(p.width, p.height, p.levels, 4, 16) : levelBytes(p.width, p.height, p.levels, 1, 4)) &&
                (p.kind != 3 || !p.colorPacked) && (!p.blocks || (p.blocks == 1 && p.kind != 3 && p.width % 4 == 0 && p.height % 4 == 0)) &&
                p.reliefBytes == (p.kind == 1 ? 0 : levelBytes(p.width * (p.kind == 2 ? 2u : 1u), p.height, p.levels, 4, 16)) &&
                p.offset <= end && uint64_t(p.colorPacked) + p.reliefPacked <= end - p.offset;
        }

        // What a picture of kind 4 changes, for the color and for the relief, zlib-packed: the Adler-32 of what it was made for, how many runs
        // follow, each `skip` and `take` in pieces of 16 bytes (one block, or four pixels), then the new pieces one after the other.
        constexpr size_t kPiece = 16;
        struct Run
        {
            uint16_t skip, take;
        };

        bool validChange(const Picture& p, uint64_t end)
        {
            return p.kind == 4 && p.offset <= end && uint64_t(p.colorPacked) + p.reliefPacked <= end - p.offset &&
                std::max(p.colorBytes, p.reliefBytes) <= 160u << 20 && (p.colorPacked || !p.colorBytes) && (p.reliefPacked || !p.reliefBytes);
        }

        // Puts them into `whole`, all or none. `check`: the Adler-32 of what `whole` is.
        bool change(std::vector<uint8_t>& whole, uint32_t check, const std::vector<uint8_t>& by)
        {
            uint32_t head[2];
            if (by.size() < sizeof(head))
            {
                return false;
            }
            std::memcpy(head, by.data(), sizeof(head));
            if (head[0] != check || head[1] > (by.size() - sizeof(head)) / sizeof(Run))
            {
                return false;
            }
            const uint8_t* const runs = by.data() + sizeof(head);
            const uint8_t* const pieces = runs + head[1] * sizeof(Run);
            const size_t there = static_cast<size_t>(by.data() + by.size() - pieces);
            for (const bool doing : {false, true})
            {
                size_t to = 0, from = 0;
                for (uint32_t i = 0; i < head[1]; ++i)
                {
                    Run run;
                    std::memcpy(&run, runs + i * sizeof(run), sizeof(run));
                    to += run.skip * kPiece;
                    const size_t bytes = run.take * kPiece;
                    if (!doing && (to + bytes > whole.size() || from + bytes > there))
                    {
                        return false;
                    }
                    if (doing)
                    {
                        std::memcpy(whole.data() + to, pieces + from, bytes);
                    }
                    to += bytes;
                    from += bytes;
                }
            }
            return true;
        }

        // Puts `path`'s pictures and drawings among those there are, in the place of those of the same name or number.
        void add(Pack& into, const std::wstring& path)
        {
            const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                return;
            }
            std::vector<Picture> pictures, changes;
            std::vector<Drawing> drawings;
            const auto byName = [](const Picture& a, const Picture& b) { return std::memcmp(a.name, b.name, sizeof(a.name)) < 0; };
            const auto byNumber = [](const Drawing& a, const Drawing& b) { return a.number < b.number; };
            Head head = {};
            LARGE_INTEGER size = {};
            bool ok = GetFileSizeEx(file, &size) && readAt(file, 0, &head, sizeof(head)) && std::memcmp(head.magic, "ANC1", 4) == 0 &&
                head.pictures <= 65536 && head.drawings <= 65536 &&
                head.index + uint64_t(head.pictures) * sizeof(Picture) + uint64_t(head.drawings) * sizeof(Drawing) == uint64_t(size.QuadPart);
            if (ok)
            {
                pictures.resize(head.pictures);
                drawings.resize(head.drawings);
                const uint32_t bytes = head.pictures * uint32_t(sizeof(Picture));
                ok = (!bytes || readAt(file, head.index, pictures.data(), bytes)) &&
                    (drawings.empty() || readAt(file, head.index + bytes, drawings.data(), head.drawings * uint32_t(sizeof(Drawing))));
                for (Picture& x : pictures)
                {
                    ok = ok && (valid(x, head.index) || validChange(x, head.index));
                    x.none = static_cast<uint16_t>(into.files.size());
                    x.changes = 0;
                }
                ok = ok && std::is_sorted(pictures.begin(), pictures.end(), byName) && std::is_sorted(drawings.begin(), drawings.end(), byNumber);
                const auto whole = std::stable_partition(pictures.begin(), pictures.end(), [](const Picture& x) { return x.kind != 4; });
                changes.assign(whole, pictures.end());
                pictures.erase(whole, pictures.end());
            }
            const std::string name = [&] {
                std::string n;
                for (wchar_t c : path.substr(path.find_last_of(L"\\/") + 1))
                {
                    n += c < 0x80 ? static_cast<char>(c) : '?';
                }
                return n;
            }();
            if (!ok)
            {
                LOG("Ancaria's pictures: {} is damaged or of another version; it is left out", name);
                CloseHandle(file);
                return;
            }
            into.files.push_back(file);
            size_t changed = 0;
            for (const Picture& x : changes)
            {
                const auto it = std::lower_bound(into.pictures.begin(), into.pictures.end(), x, byName);
                if (it != into.pictures.end() && std::memcmp(it->name, x.name, sizeof(x.name)) == 0 && it->width == x.width && it->height == x.height &&
                    it->levels == x.levels && it->blocks == x.blocks)
                {
                    into.changes.push_back(x);
                    it->changes = static_cast<uint32_t>(into.changes.size());
                    ++changed;
                }
            }
            LOG("Ancaria's pictures: {} with {} sheets, {} drawings known to the light, {} MB", name, pictures.size(), drawings.size(), size.QuadPart >> 20);
            if (!changes.empty())
            {
                LOG("Ancaria's pictures: {} changes {} sheets of the earlier packs{}", name, changed,
                    changed == changes.size() ? "" : "; the others are not there, or of another size");
            }
            // set_union takes the first range's of two that are equal: the later file's.
            std::vector<Picture> allPictures;
            std::vector<Drawing> allDrawings;
            std::set_union(pictures.begin(), pictures.end(), into.pictures.begin(), into.pictures.end(), std::back_inserter(allPictures), byName);
            std::set_union(drawings.begin(), drawings.end(), into.drawings.begin(), into.drawings.end(), std::back_inserter(allDrawings), byNumber);
            into.pictures = std::move(allPictures);
            into.drawings = std::move(allDrawings);
        }

        Pack open()
        {
            Pack p;
            wchar_t list[2048];
            const DWORD n = GetEnvironmentVariableW(L"ANCARIA_PACK", list, static_cast<DWORD>(std::size(list)));     // the benches' (tools/banco)
            if (n && n < std::size(list))
            {
                for (const wchar_t* at = list; *at;)
                {
                    const wchar_t* end = wcschr(at, L';');
                    add(p, end ? std::wstring(at, end) : std::wstring(at));
                    at = end ? end + 1 : at + wcslen(at);
                }
                return p;
            }
            // Every pack of the folder in the order of their names: a later one (an update, somebody's own sheets) goes over the
            // earlier ones.
            std::vector<std::wstring> names;
            WIN32_FIND_DATAW found = {};
            const HANDLE search = FindFirstFileW(L".\\ancaria\\*.pak", &found);
            if (search != INVALID_HANDLE_VALUE)
            {
                do
                {
                    names.push_back(found.cFileName);
                } while (FindNextFileW(search, &found));
                FindClose(search);
            }
            std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
            for (const std::wstring& name : names)
            {
                add(p, L".\\ancaria\\" + name);
            }
            return p;
        }

        const Pack& pack()
        {
            // Never freed: worker threads read it until the end.
            static const Pack* const made = [] {
                Pack* const p = new Pack(open());
                // Asked for every object of every frame. No number is higher than the game has pictures.
                for (size_t i = 0; i < p->drawings.size() && p->drawings[i].number < 0x20000; ++i)
                {
                    p->places.resize(p->drawings[i].number + 1);
                    p->places.back() = static_cast<uint32_t>(i) + 1;
                }
                return p;
            }();
            return *made;
        }
    }

    bool present()
    {
        return !pack().pictures.empty();
    }

    const Picture* find(std::string_view name)
    {
        const std::vector<Picture>& all = pack().pictures;
        char key[sizeof(Picture::name)] = {};
        if (all.empty() || name.empty() || name.size() > sizeof(key))
        {
            return nullptr;
        }
        std::transform(name.begin(), name.end(), key, [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
        const auto it = std::lower_bound(all.begin(), all.end(), key,
            [](const Picture& a, const char* k) { return std::memcmp(a.name, k, sizeof(a.name)) < 0; });
        return it != all.end() && std::memcmp(it->name, key, sizeof(key)) == 0 ? &*it : nullptr;
    }

    const Picture* reliefOfGround(const Picture& sheet)
    {
        std::string_view name(sheet.name, strnlen(sheet.name, sizeof(sheet.name)));
        const size_t dot = name.rfind('.');
        const Picture* p = sheet.kind == 1 && dot != std::string_view::npos ? find(std::string(name.substr(0, dot)) + ".RIL") : nullptr;
        return p && p->kind == 3 && p->levels == 1 ? p : nullptr;
    }

    const Drawing* drawing(uint32_t number)
    {
        const Pack& p = pack();
        const uint32_t place = number < p.places.size() ? p.places[number] : 0;
        return place ? &p.drawings[place - 1] : nullptr;
    }

    bool read(const Picture& picture, std::vector<uint8_t>& color, std::vector<uint8_t>* relief)
    {
        struct Inflate
        {
            libdeflate_decompressor* const it = libdeflate_alloc_decompressor();
            ~Inflate() { libdeflate_free_decompressor(it); }
        };
        thread_local std::vector<uint8_t> packed, packedChange, by;
        thread_local const Inflate own;
        libdeflate_decompressor* const inflate = own.it;
        // What an update changes of `whole`, a zlib stream of `bytes` at `at` before it was opened: its last four bytes are the check. An update
        // made for another version of this picture leaves it as it is.
        const Picture* const later = picture.changes ? &pack().changes[picture.changes - 1] : nullptr;
        const auto update = [&](std::vector<uint8_t>& whole, const uint8_t* at, uint32_t bytes, bool ofRelief) {
            const uint32_t closed = !later ? 0 : ofRelief ? later->reliefPacked : later->colorPacked;
            if (!closed || bytes < 4)
            {
                return;
            }
            packedChange.resize(closed);
            by.resize(ofRelief ? later->reliefBytes : later->colorBytes);
            const uint8_t* const last = at + bytes - 4;
            const uint32_t check = uint32_t(last[0]) << 24 | uint32_t(last[1]) << 16 | uint32_t(last[2]) << 8 | last[3];
            if (!readAt(pack().files[later->none], later->offset + (ofRelief ? later->colorPacked : 0), packedChange.data(), closed) ||
                libdeflate_zlib_decompress(inflate, packedChange.data(), closed, by.data(), by.size(), nullptr) != LIBDEFLATE_SUCCESS || !change(whole, check, by))
            {
                static std::atomic_flag said;
                if (!said.test_and_set())
                {
                    LOG("Ancaria's pictures: what the update changes of {} is for another version of it, or damaged; it stays as it was",
                        std::string_view(picture.name, strnlen(picture.name, sizeof(picture.name))));
                }
            }
        };
        const bool both = relief && picture.reliefBytes;
        packed.resize(size_t(picture.colorPacked) + (both ? picture.reliefPacked : 0));
        if (!inflate || picture.none >= pack().files.size() || !readAt(pack().files[picture.none], picture.offset, packed.data(), static_cast<uint32_t>(packed.size())))
        {
            return false;
        }
        color.resize(picture.colorBytes);
        if (picture.colorBytes &&
            libdeflate_zlib_decompress(inflate, packed.data(), picture.colorPacked, color.data(), color.size(), nullptr) != LIBDEFLATE_SUCCESS)
        {
            return false;
        }
        update(color, packed.data(), picture.colorPacked, false);
        if (relief)
        {
            relief->resize(both ? picture.reliefBytes : 0);
        }
        if (both)
        {
            if (libdeflate_zlib_decompress(inflate, packed.data() + picture.colorPacked, picture.reliefPacked, relief->data(), relief->size(), nullptr) !=
                LIBDEFLATE_SUCCESS)
            {
                return false;
            }
            update(*relief, packed.data() + picture.colorPacked, picture.reliefPacked, true);
        }
        return true;
    }

    void unblock(const Picture& picture, std::vector<uint8_t>& color)
    {
        if (!picture.blocks || color.size() != picture.colorBytes)
        {
            return;
        }
        thread_local std::vector<uint8_t> blocks;
        blocks.swap(color);
        color.resize(static_cast<size_t>(levelBytes(picture.width, picture.height, picture.levels, 1, 4)));
        const uint8_t* in = blocks.data();
        uint8_t* out = color.data();
        for (uint32_t level = 0; level < picture.levels; ++level)
        {
            const uint32_t w = std::max(picture.width >> level, 1), h = std::max(picture.height >> level, 1);
            for (uint32_t y = 0; y < h; y += 4)
            {
                for (uint32_t x = 0; x < w; x += 4, in += 16)
                {
                    uint8_t rgba[4 * 4 * 4];
                    bcdec_bc7(in, rgba, 4 * 4);
                    for (uint32_t row = 0; row < std::min(h - y, 4u); ++row)
                    {
                        for (uint32_t i = 0; i < std::min(w - x, 4u); ++i)
                        {
                            const uint8_t* const from = rgba + (row * 4 + i) * 4;
                            uint8_t* const to = out + ((size_t(y) + row) * w + x + i) * 4;
                            to[0] = from[2];
                            to[1] = from[1];
                            to[2] = from[0];
                            to[3] = from[3];
                        }
                    }
                }
            }
            out += size_t(w) * h * 4;
        }
    }
}
