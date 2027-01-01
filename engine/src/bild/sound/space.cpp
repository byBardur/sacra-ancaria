// Sounds with a place, over DSOAL (space.h).
#include "sound/space.h"
#include "log.h"
#include "patch.h"
#include "sacred/sound.h"
#include "settings/config/debug.h"
#include "settings/config/sound.h"

#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace
{
    using namespace Sacred;

    constexpr GUID kKsPropertySet = {0x31efac30, 0x515c, 0x11d0, {0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93}};
    constexpr GUID kEax2Listener = {0x0306A6A8, 0xB224, 0x11d2, {0x99, 0xE5, 0x00, 0x00, 0xE8, 0xD8, 0xC7, 0x22}};
    constexpr ULONG kAllOfListener = 1;

    // EAX 2's room, in hundredths of a decibel and seconds.
    struct Room
    {
        LONG room = -10000, roomHigh = 0;
        float rolloff = 0.0f, decay = 1.0f, decayHigh = 0.8f;
        LONG reflections = -10000;
        float reflectionsAfter = 0.007f;
        LONG reverb = 0;
        float reverbAfter = 0.011f;
        DWORD environment = 0;
        float size = 7.5f, diffusion = 1.0f, air = -5.0f;
        DWORD flags = 0x3F;
    };
    static_assert(sizeof(Room) == 56);

    struct
    {
        std::wstring folder;                        // of its files
        HMODULE module = nullptr;                   // DSOAL's, in use
        bool asked = false;                         // the library has loaded its dsound.dll
        IKsPropertySet* rooms = nullptr;            // of a silent sound of ours, through which the room is told
        IDirectSoundBuffer* silent = nullptr;
        const Echo::Place* place = nullptr;
        bool tried = false;
    } g;

    using SetEnv = int(__cdecl*)(const wchar_t* name, const wchar_t* value);

    // OpenAL Soft is told by a file what it plays for; it looks for its name in the environment, of which the C library keeps a copy of its own.
    void tellFile(const std::wstring& path)
    {
        SetEnvironmentVariableW(L"ALSOFT_CONF", path.c_str());
        for (const wchar_t* name : {L"ucrtbase.dll", L"msvcrt.dll"})
        {
            const HMODULE module = GetModuleHandleW(name);
            if (const auto set = module ? reinterpret_cast<SetEnv>(GetProcAddress(module, "_wputenv_s")) : nullptr)
            {
                set(L"ALSOFT_CONF", path.c_str());
            }
        }
    }

    HMODULE load(const wchar_t* name)
    {
        return LoadLibraryExW((g.folder + name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }

    // For the tests' file ([Debug] RecordSound) there is one device, and its name is no sound card's.
    using OpenDevice = void*(__cdecl*)(const char* name);
    OpenDevice g_openDevice = nullptr;
    void* __cdecl openAny(const char*) { return g_openDevice(nullptr); }

    HMODULE dsoal()
    {
        LoadLibraryW(L"ucrtbase.dll");
        // Microsoft's C++ library is there on nearly every machine; ours is for those where it isn't.
        for (const std::string name : {"vcruntime140.dll", "msvcp140.dll", "msvcp140_atomic_wait.dll"})
        {
            if (!LoadLibraryA(name.c_str()) && !load(std::wstring(name.begin(), name.end()).c_str()))
            {
                LOG("Space: no {}: the game's own sound", name);
                return nullptr;
            }
        }
        tellFile(g.folder + (Config::debug.recordSound ? L"prova.ini" : Config::sound.space == 2 ? L"cuffie.ini" : L"casse.ini"));
        const HMODULE driver = load(L"dsoal-aldrv.dll"), module = driver ? load(L"dsound.dll") : nullptr;
        if (Config::debug.recordSound && driver)
        {
            Patch::begin();
            Patch::hook(g_openDevice, reinterpret_cast<uintptr_t>(GetProcAddress(driver, "alcOpenDevice")), &openAny, "alcOpenDevice");
            Patch::commit();
        }
        using Create = HRESULT(WINAPI*)(const GUID* device, IDirectSound** out, IUnknown* outer);
        const Create create = module ? reinterpret_cast<Create>(GetProcAddress(module, "DirectSoundCreate")) : nullptr;
        IDirectSound* device = nullptr;
        const HRESULT made = create ? create(nullptr, &device, nullptr) : E_FAIL;
        if (FAILED(made) || !device)
        {
            LOG("Space: DSOAL is no help here ({}, {:08x}, error {}): the game's own sound", module ? "loaded" : "not loaded", static_cast<uint32_t>(made), GetLastError());
            return nullptr;
        }
        device->Release();
        return module;
    }

    HMODULE WINAPI hookLoad(LPCSTR name)
    {
        if (name && _stricmp(name, "dsound.dll") == 0)
        {
            if (!g.asked)
            {
                g.asked = true;
                g.module = dsoal();
                if (g.module)
                {
                    LOG("Space: sounds have their place, for {}", Config::sound.space == 2 ? "headphones" : "speakers");
                }
            }
            if (g.module)
            {
                return g.module;
            }
        }
        return LoadLibraryA(name);
    }

    LONG millibels(float loud) { return static_cast<LONG>(std::clamp(2000.0f * std::log10(std::max(loud, 1e-5f)), -10000.0f, 0.0f)); }

    // A sound of ours that is never played: the room belongs to all of them, and is told through any.
    bool openRooms(cMSS* sound)
    {
        const HMODULE miles = GetModuleHandleW(L"mss32.dll");
        using Allocate = void*(__stdcall*)(void* driver);
        using Release = void(__stdcall*)(void* sample);
        using Info = void(__stdcall*)(void* sample, IDirectSound** device, IDirectSoundBuffer** buffer);
        const auto allocate = reinterpret_cast<Allocate>(GetProcAddress(miles, "_AIL_allocate_sample_handle@4"));
        const auto release = reinterpret_cast<Release>(GetProcAddress(miles, "_AIL_release_sample_handle@4"));
        const auto info = reinterpret_cast<Info>(GetProcAddress(miles, "_AIL_get_DirectSound_info@12"));
        void* const sample = allocate && release && info ? allocate(sound->driver) : nullptr;
        IDirectSound* device = nullptr;
        IDirectSoundBuffer* buffer = nullptr;
        if (sample)
        {
            info(sample, &device, &buffer);
            release(sample);
        }
        if (!device)
        {
            return false;
        }
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0};
        DSBUFFERDESC desc{};
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
        desc.dwBufferBytes = 4410;
        desc.lpwfxFormat = &format;
        return SUCCEEDED(device->CreateSoundBuffer(&desc, &g.silent, nullptr)) && g.silent &&
            SUCCEEDED(g.silent->QueryInterface(kKsPropertySet, reinterpret_cast<void**>(&g.rooms))) && g.rooms;
    }
}

bool Space::there()
{
    if (g.folder.empty())
    {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        g.folder = path;
        g.folder.erase(g.folder.find_last_of(L"\\/") + 1);
        g.folder += L"ancaria\\suono\\";
    }
    return GetFileAttributesW((g.folder + L"dsound.dll").c_str()) != INVALID_FILE_ATTRIBUTES;
}

void Space::install()
{
    if ((Config::sound.space <= 0 && !Config::debug.recordSound) || !Addr::cMSS_set3D)
    {
        return;
    }
    if (!there())
    {
        LOG("Space: no ancaria\\suono\\dsound.dll: the game's own sound");
        return;
    }
    if (!Patch::iat("mss32.dll", "KERNEL32.dll", "LoadLibraryA", reinterpret_cast<void*>(&hookLoad)))
    {
        LOG("Space: the sound library loads its dsound.dll another way: the game's own sound");
    }
}

void Space::onFrame()
{
    cMSS* const sound = g.module && Addr::g_pSound ? *Addr::g_pSound : nullptr;
    if (static int s_frames = 0; sound && Config::debug.recordSound == 2 && Addr::cMSS_setMusic && ++s_frames % 30 == 0)
    {
        Addr::cMSS_setMusic(sound, 0.0f);
    }
    if (!sound || !sound->driver || sound->in3D || g.tried || Config::sound.space <= 0)
    {
        return;
    }
    g.tried = true;
    if (!sound->provider3D)
    {
        LOG("Space: the sound library found nothing that places sounds");
        return;
    }
    // As the game's own choice of the sound's quality does, which stays what it was.
    Addr::cMSS_set3D(sound, 1);
    LOG("Space: {}", sound->in3D ? "the game places its sounds" : "the game doesn't place its sounds");
}

void Space::place(const Echo::Place& place)
{
    cMSS* const sound = g.module && Addr::g_pSound ? *Addr::g_pSound : nullptr;
    if (g.place == &place || !sound || !sound->in3D)
    {
        return;
    }
    if (!g.rooms && !openRooms(sound))
    {
        LOG("Space: no echo");
        g.place = &place;
        return;
    }
    g.place = &place;
    Room room;
    if (place.loud > 0.0f)
    {
        room.room = millibels(place.loud);
        room.roomHigh = -600;
        room.decay = std::max(place.seconds, 0.1f);
        room.decayHigh = std::clamp(place.high, 0.1f, 2.0f);
        room.reflections = -600;
        room.reflectionsAfter = std::min(place.after * 0.5f, 0.3f);
        room.reverbAfter = std::min(place.after, 0.1f);
    }
    const HRESULT told = g.rooms->Set(kEax2Listener, kAllOfListener, nullptr, 0, &room, sizeof(room));
    LOG("Space: the echo of a {}{}", place.name, FAILED(told) ? " can't be told" : "");
}
