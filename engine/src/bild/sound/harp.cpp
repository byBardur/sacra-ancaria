// The harp of the jesters (harp.h).
#include "pch.h"
#include "sound/harp.h"
#include "ddrawrhi/anc.h"
#include "log.h"
#include "sacred/sound.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace Sacred;

    constexpr uint32_t kPlaying = 4;                    // Miles' SMP_PLAYING
    constexpr float kGoes = 0.9f;                       // seconds the harp needs to be gone when nobody listens any more
    constexpr float kLess = 0.72f;                      // so much of the game's music steps back
    constexpr float kLessIn = 1.2f, kBackIn = 3.0f;     // seconds
    constexpr double kEnds = 14.5;                      // the last chord rings into the music that comes back

    struct Miles
    {
        template <typename F>
        static F of(const char* name)
        {
            const HMODULE module = GetModuleHandleW(L"mss32.dll");
            return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
        }

        using Allocate = void*(__stdcall*)(void* driver);
        using Of = void(__stdcall*)(void* sample);
        using File = int32_t(__stdcall*)(void* sample, const void* image, int32_t block);
        using Named = int32_t(__stdcall*)(void* sample, const char* suffix, const void* image, int32_t size, int32_t block);
        using Status = uint32_t(__stdcall*)(void* sample);
        using VolumePan = void(__stdcall*)(void* sample, float volume, float pan);
        Allocate allocate = of<Allocate>("_AIL_allocate_sample_handle@4");
        Of init = of<Of>("_AIL_init_sample@4"), start = of<Of>("_AIL_start_sample@4"), end = of<Of>("_AIL_end_sample@4"), release = of<Of>("_AIL_release_sample_handle@4");
        File file = of<File>("_AIL_set_sample_file@12");
        Named named = of<Named>("_AIL_set_named_sample_file@20");       // mssmp3.asi reads it, as it does the game's own music
        Status status = of<Status>("_AIL_sample_status@4");
        VolumePan volume = of<VolumePan>("_AIL_set_sample_volume_pan@12");
        bool all = allocate && init && start && end && release && file && status && volume;
    };

    const Miles& miles()
    {
        static const Miles s_miles;
        return s_miles;
    }

    struct Tune
    {
        std::vector<char> wave;
        bool song = false;                              // an MP3
        double lasts = kEnds;                           // the game's music comes back then
        std::atomic<int> state{0};                      // 1: it has been read, -1: it is not to be had
    };

    struct
    {
        std::shared_ptr<Tune> tune;
        void* sample = nullptr;
        void* driver = nullptr;
        double since = 0.0;                             // when it started
        double told = 0.0;                              // when somebody last heard it
        double last = 0.0;
        float volume = 0.0f, pan = 0.5f;                // as it is to be
        float set = -1.0f, setPan = -1.0f;              // as the library was told
        float here = 0.0f;                              // 1; less while it goes
        bool goes = false;
        // The music: its volume as the game wants it, as it was told last, and how far it has stepped back.
        float music = 0.0f, musicSet = -1.0f, less = 0.0f;
        double musicAt = 0.0;
    } g;

    double seconds()
    {
        static const double s_tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / static_cast<double>(f.QuadPart); }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) * s_tick;
    }

    void read(const std::shared_ptr<Tune>& tune, const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            const DWORD size = GetFileSize(file, nullptr);
            DWORD got = 0;
            tune->wave.resize(size > 44 && size < 16u << 20 ? size : 0);
            tune->wave.resize(!tune->wave.empty() && ReadFile(file, tune->wave.data(), size, &got, nullptr) && got == size ? got : 0);
            CloseHandle(file);
        }
        tune->state.store(tune->wave.empty() ? -1 : 1, std::memory_order_release);
    }

    void silence()
    {
        if (g.sample)
        {
            miles().end(g.sample);
            miles().release(g.sample);
            g.sample = nullptr;
        }
        g.tune.reset();                                 // what is still being read holds it until then
    }

    void begin(bool song, double lasts, const std::wstring& file)
    {
        silence();
        g.tune = std::make_shared<Tune>();
        g.tune->song = song;
        g.tune->lasts = lasts;
        g.goes = false;
        g.here = 1.0f;
        g.volume = 0.0f;
        g.told = g.since = seconds();
        std::thread(read, g.tune, DDrawRhi::Anc::path(file.c_str(), nullptr)).detach();
    }

    void music(cMSS* sound, bool plays, double now, float passed)
    {
        g.less = std::clamp(g.less + (plays ? passed / kLessIn : -passed / kBackIn), 0.0f, 1.0f);
        if (!sound || !Addr::cMSS_setMusic || (g.less <= 0.0f && g.musicSet < 0.0f))
        {
            return;
        }
        if (g.musicSet < 0.0f || std::fabs(sound->music - g.musicSet) > 1e-4f)
        {
            g.music = sound->music;                     // before the first note, or the player has moved its slider
        }
        if (g.music < 0.02f)
        {
            g.musicSet = -1.0f;
            return;
        }
        const float to = g.less > 0.0f ? g.music * (1.0f - kLess * g.less) : g.music;
        if (std::fabs(to - sound->music) > 1e-5f && (now - g.musicAt > 0.045 || g.less <= 0.0f))
        {
            g.musicAt = now;
            Addr::cMSS_setMusic(sound, to);
        }
        g.musicSet = g.less > 0.0f ? sound->music : -1.0f;
    }
}

void Harp::play(int tune)
{
    begin(false, kEnds, L"suono\\arpa" + std::to_wstring(std::clamp(tune, 1, kTunes)) + L".wav");
}

void Harp::sing(const wchar_t* file, double lasts)
{
    begin(true, std::max(lasts - 1.0, 1.0), std::wstring(L"canti\\") + file);
}

void Harp::heard(float volume, float pan)
{
    // About as loud as the game's own music, not louder: measured, it was 8 dB above it.
    g.volume = 0.66f * std::clamp(volume, 0.0f, 1.0f);
    g.pan = std::clamp(pan, 0.0f, 1.0f);
    g.told = seconds();
}

void Harp::stop() { g.goes = true; }

void Harp::onFrame()
{
    if (!g.tune && !g.sample && g.less <= 0.0f && g.musicSet < 0.0f)
    {
        return;
    }
    const double now = seconds();
    const float passed = static_cast<float>(std::clamp(now - g.last, 0.0, 0.25));
    g.last = now;
    cMSS* const sound = Addr::g_pSound ? *Addr::g_pSound : nullptr;
    const bool on = sound && sound->driver && Addr::cMSS_isOn && Addr::cMSS_isOn(sound) && miles().all;
    if (g.sample && (!sound || sound->driver != g.driver))
    {
        g.sample = nullptr;                             // it went with its driver
        g.tune.reset();
    }
    if (g.tune && (!on || g.tune->state.load(std::memory_order_acquire) < 0))
    {
        silence();
    }
    if (g.tune && !g.sample && g.tune->state.load(std::memory_order_acquire) > 0)
    {
        g.driver = sound->driver;
        g.sample = miles().allocate(g.driver);
        if (g.sample)
        {
            miles().init(g.sample);
            const std::vector<char>& wave = g.tune->wave;
            const bool read = g.tune->song ? miles().named && miles().named(g.sample, ".mp3", wave.data(), static_cast<int32_t>(wave.size()), 0) != 0
                                           : miles().file(g.sample, wave.data(), 0) != 0;
            if (read)
            {
                miles().volume(g.sample, 0.0f, g.pan);
                miles().start(g.sample);
                g.since = now;
                g.set = -1.0f;
            }
            LOG("Harp: {}", read ? (g.tune && g.tune->song ? "a song" : "plays") : "the library can't read the tune");
        }
        if (!g.sample || miles().status(g.sample) != kPlaying)
        {
            silence();
        }
    }
    if (g.sample)
    {
        g.goes = g.goes || now - g.told > 0.5;
        g.here = std::clamp(g.here + (g.goes ? -passed / kGoes : 0.0f), 0.0f, 1.0f);
        const float volume = g.volume * g.here * std::clamp(sound->effects, 0.0f, 1.0f);
        if (std::fabs(volume - g.set) > 0.004f || std::fabs(g.pan - g.setPan) > 0.01f)
        {
            miles().volume(g.sample, volume, g.pan);
            g.set = volume;
            g.setPan = g.pan;
        }
        if (g.here <= 0.0f || miles().status(g.sample) != kPlaying)
        {
            silence();
        }
    }
    music(sound, g.sample && !g.goes && now - g.since < (g.tune ? g.tune->lasts : kEnds), now, passed);
}
