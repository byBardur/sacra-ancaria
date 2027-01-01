// The picture files of Ancaria's own screens (anc.h).
#include "ddrawrhi/anc.h"
#include "log.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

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
        constexpr uint32_t kOnWhite = 4, kJpeg = 5;     // a JPEG; the first one is ink and washes on white paper, and the white is nothing
        constexpr uint32_t kMost = 1024;

        // The JPEG as the card's pixels, smaller ones after it, each half as large. On white: the least of a pixel's three tells how much of it is paint, and
        // what the paint's own color is follows from that; halved as long as it is still on its paper.
        bool unfold(std::vector<uint8_t>& file, uint32_t width, uint32_t height, uint32_t levels, bool onWhite, Picture& p)
        {
            using Microsoft::WRL::ComPtr;
            struct Com
            {
                HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                ~Com() { if (SUCCEEDED(hr)) { CoUninitialize(); } }
            } com;
            std::vector<uint8_t> now(size_t(width) * height * 3);
            {
                ComPtr<IWICImagingFactory> wic;
                ComPtr<IWICStream> stream;
                ComPtr<IWICBitmapDecoder> decoder;
                ComPtr<IWICBitmapFrameDecode> frame;
                ComPtr<IWICFormatConverter> source;
                UINT w = 0, h = 0;
                if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || FAILED(wic->CreateStream(&stream)) ||
                    FAILED(stream->InitializeFromMemory(file.data(), static_cast<DWORD>(file.size()))) ||
                    FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
                    FAILED(wic->CreateFormatConverter(&source)) ||
                    FAILED(source->Initialize(frame.Get(), GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) || FAILED(source->GetSize(&w, &h)) || w != width || h != height ||
                    FAILED(source->CopyPixels(nullptr, width * 3, static_cast<UINT>(now.size()), now.data())))
                {
                    return false;
                }
            }
            file = {};
            p.format = F::RGBA8_UNORM;
            size_t bytes = 0;
            for (uint32_t l = 0; l < levels; ++l)
            {
                const uint32_t w = std::max(width >> l, 1u), h = std::max(height >> l, 1u);
                p.levels.push_back({w, h, size_t(w) * 4, bytes});
                bytes += size_t(w) * h * 4;
            }
            p.data.resize(bytes);
            for (uint32_t l = 0; l < levels; ++l)
            {
                const Level& at = p.levels[l];
                uint8_t* to = p.data.data() + at.at;
                const uint8_t* from = now.data();
                for (size_t i = 0, n = size_t(at.width) * at.height; i < n; ++i, from += 3, to += 4)
                {
                    const int paint = onWhite ? 255 - std::min({from[0], from[1], from[2]}) : 255;
                    // Less than a trace is the paper's own grain, or the JPEG's.
                    const int a = !onWhite ? 255 : paint <= 3 ? 0 : (paint - 3) * 255 / 252;
                    for (int c = 0; c < 3; ++c)
                    {
                        to[c] = !onWhite ? from[c] : paint <= 3 ? 0 : static_cast<uint8_t>(std::clamp((from[c] - 255 + paint) * 255 / paint, 0, 255));
                    }
                    to[3] = static_cast<uint8_t>(a);
                }
                if (l + 1 < levels)
                {
                    const uint32_t w = p.levels[l + 1].width, h = p.levels[l + 1].height;
                    for (uint32_t y = 0; y < h; ++y)
                    {
                        const uint8_t* const row = now.data() + size_t(std::min(2 * y, at.height - 1)) * at.width * 3;
                        const uint8_t* const next = now.data() + size_t(std::min(2 * y + 1, at.height - 1)) * at.width * 3;
                        for (uint32_t x = 0; x < w; ++x)
                        {
                            const size_t x0 = size_t(std::min(2 * x, at.width - 1)) * 3, x1 = size_t(std::min(2 * x + 1, at.width - 1)) * 3;
                            for (size_t c = 0; c < 3; ++c)
                            {
                                now[(size_t(y) * w + x) * 3 + c] = static_cast<uint8_t>((row[x0 + c] + row[x1 + c] + next[x0 + c] + next[x1 + c] + 2) / 4);
                            }
                        }
                    }
                }
            }
            return true;
        }

        bool readFile(Reading& r, const std::string& who, const std::wstring& file, const std::vector<std::string>& names, uint32_t height)
        {
            const auto fail = [&](const char* why) {
                LOG("{}: its pictures {}", who, why);
                return false;
            };
            FILE* f = nullptr;
            Header h = {};
            if (_wfopen_s(&f, file.c_str(), L"rb") != 0 || !f || std::fread(&h, sizeof(h), 1, f) != 1 || std::memcmp(h.magic, "ANCH", 4) != 0 ||
                h.version != 1 || h.count > kMost)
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
                if (which == names.end() || e.format > kJpeg || !e.width || !e.height || !e.levels || e.levels > 15)
                {
                    continue;
                }
                Picture& p = r.pictures[which - names.begin()];
                if (e.format >= kOnWhite)
                {
                    std::vector<uint8_t> jpeg(e.bytes < 32u << 20 && e.width <= 8192 && e.height <= 8192 ? static_cast<size_t>(e.bytes) : 0);
                    if (jpeg.empty() || _fseeki64(f, static_cast<long long>(e.offset), SEEK_SET) != 0 || std::fread(jpeg.data(), 1, jpeg.size(), f) != jpeg.size() ||
                        !unfold(jpeg, e.width, e.height, e.levels, e.format == kOnWhite, p))
                    {
                        return fail("are not all good");
                    }
                    continue;
                }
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

    bool find(const std::wstring& file, const char* name, Place& at)
    {
        FILE* f = nullptr;
        if (_wfopen_s(&f, file.c_str(), L"rb") != 0 || !f)
        {
            return false;
        }
        const std::unique_ptr<FILE, int (*)(FILE*)> closed(f, &std::fclose);
        Header h = {};
        if (std::fread(&h, sizeof(h), 1, f) != 1 || std::memcmp(h.magic, "ANCH", 4) != 0 || h.version != 1 || h.count > kMost)
        {
            return false;
        }
        for (uint32_t i = 0; i < h.count; ++i)
        {
            Entry e = {};
            if (std::fread(&e, sizeof(e), 1, f) != 1)
            {
                return false;
            }
            if (std::strncmp(e.name, name, sizeof(e.name)) == 0)
            {
                at = {e.offset, e.bytes};
                return true;
            }
        }
        return false;
    }

    bool jpeg(std::vector<uint8_t>& file, uint32_t width, uint32_t height, uint32_t levels, Picture& to)
    {
        return unfold(file, width, height, levels, false, to);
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
