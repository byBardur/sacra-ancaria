// The painted things (thing_pictures.h).
#include "pch.h"
#include "render/thing_pictures.h"
#include "ddrawrhi/anc.h"
#include "game/things.h"
#include "log.h"
#include "render/device_proxy.h"

#include <d3d.h>
#include <ddraw.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr int kCell = 128;
    constexpr const char* kNames[Things::kKinds] = {"trout", "carp", "pike", "catfish", "eel", "mackerel", "cod", "bream", "scorpionfish", "ray", "boot", "belt", "glasses", "nugget2",
        "nugget5", "nugget10", "rod", "bags1", "bags2", "bags3", "bags4", "bags5"};

    struct
    {
        bool asked = false, told = false;
        std::shared_ptr<DDrawRhi::Anc::Reading> reading;
        IDirect3DDevice7* device = nullptr;
        IDirectDrawSurface7* made[Things::kKinds][ThingPictures::kLevels] = {};
    } g;
}

IDirectDrawSurface7* ThingPictures::make(IDirect3DDevice7* device, const unsigned char* pixels, int width, int height)
{
    IDirect3D7* direct = nullptr;
    IDirectDraw7* draws = nullptr;
    if (SUCCEEDED(device->GetDirect3D(&direct)) && direct)
    {
        direct->QueryInterface(IID_IDirectDraw7, reinterpret_cast<void**>(&draws));
        direct->Release();
    }
    if (!draws)
    {
        return nullptr;
    }
    DDSURFACEDESC2 desc{};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
    desc.dwWidth = static_cast<DWORD>(width);
    desc.dwHeight = static_cast<DWORD>(height);
    desc.ddpfPixelFormat = {sizeof(DDPIXELFORMAT), DDPF_RGB | DDPF_ALPHAPIXELS, 0, {32}, {0x00FF0000}, {0x0000FF00}, {0x000000FF}, {0xFF000000}};
    IDirectDrawSurface7* surface = nullptr;
    const HRESULT hr = draws->CreateSurface(&desc, &surface, nullptr);
    draws->Release();
    if (FAILED(hr) || !surface)
    {
        return nullptr;
    }
    DDSURFACEDESC2 locked{};
    locked.dwSize = sizeof(locked);
    if (FAILED(surface->Lock(nullptr, &locked, DDLOCK_WAIT | DDLOCK_WRITEONLY, nullptr)) || !locked.lpSurface)
    {
        surface->Release();
        return nullptr;
    }
    for (int y = 0; y < height; ++y)
    {
        std::memcpy(static_cast<unsigned char*>(locked.lpSurface) + static_cast<ptrdiff_t>(y) * locked.lPitch, pixels + static_cast<size_t>(y) * static_cast<size_t>(width) * 4,
            static_cast<size_t>(width) * 4);
    }
    surface->Unlock(nullptr);
    return surface;
}

IDirectDrawSurface7* ThingPictures::of(IDirect3DDevice7* device, int kind, int level, int* wide, int* high)
{
    // The game's own code has the proxy, ours what is behind it: one and the same.
    device = DeviceProxy::instance() ? DeviceProxy::instance()->real() : device;
    if (!device || kind < 0 || kind >= Things::kKinds)
    {
        return nullptr;
    }
    if (!g.asked)
    {
        g.asked = true;
        g.reading = DDrawRhi::Anc::read("Things", DDrawRhi::Anc::path(L"pesca.anc", L"ANCARIA_PESCA"), {std::begin(kNames), std::end(kNames)}, 0);
    }
    if (!g.reading || g.reading->state.load() != 1 || g.reading->pictures.size() != Things::kKinds)
    {
        return nullptr;
    }
    if (g.device != device)
    {
        // Those of the last device went with it.
        g.device = device;
        std::memset(g.made, 0, sizeof(g.made));
    }
    const DDrawRhi::Anc::Picture& picture = g.reading->pictures[static_cast<size_t>(kind)];
    if (picture.levels.empty() || picture.format != nvrhi::Format::RGBA8_UNORM)
    {
        return nullptr;
    }
    if (wide && high)
    {
        *wide = std::max(static_cast<int>(picture.levels[0].width) / kCell, 1);
        *high = std::max(static_cast<int>(picture.levels[0].height) / kCell, 1);
    }
    level = std::clamp(level, 0, std::min(kLevels, static_cast<int>(picture.levels.size())) - 1);
    IDirectDrawSurface7*& made = g.made[kind][level];
    if (!made)
    {
        const DDrawRhi::Anc::Level& of = picture.levels[static_cast<size_t>(level)];
        std::vector<unsigned char> pixels(static_cast<size_t>(of.width) * of.height * 4);
        for (uint32_t y = 0; y < of.height; ++y)
        {
            const uint8_t* from = picture.data.data() + of.at + y * of.pitch;
            unsigned char* to = pixels.data() + static_cast<size_t>(y) * of.width * 4;
            for (uint32_t x = 0; x < of.width; ++x, from += 4, to += 4)
            {
                to[0] = from[2];
                to[1] = from[1];
                to[2] = from[0];
                to[3] = from[3];
            }
        }
        made = make(device, pixels.data(), static_cast<int>(of.width), static_cast<int>(of.height));
        if (!std::exchange(g.told, true))
        {
            LOG("Things: their pictures are there: {}", made ? "yes" : "no");
        }
    }
    return made;
}
