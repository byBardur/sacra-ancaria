// A line over the picture for a moment (note.h).
#include "pch.h"
#include "ui/note.h"
#include "ddrawrhi/context.h"
#include "log.h"
#include "ui/letters.h"
#include "ui/panels/arrange.h"
#include "ui/ui_state.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    constexpr double kComes = 0.18, kGoes = 0.55;                   // seconds
    constexpr float kLetters = 0.0215f;         // how large they are, of the same; those of the aside
    constexpr float kAside = 0.76f;
    constexpr double kWaits = 3.0;              // one that stays longer than this is worth waiting for (hidden)

    std::mutex g_lock;
    std::wstring g_text, g_aside;
    uint32_t g_serial = 0;                      // one more with every new one
    double g_came = -100.0, g_held = -1.0, g_stays = 2.1, g_looked = 0.0;
    float g_high = Note::kTop;
    bool g_onPage = false;                      // it came while a page of the game was open, and is about that

    // The presenting thread's.
    nvrhi::TextureHandle g_texture;
    uint32_t g_drawn = 0, g_drawnFor = 0;       // which of them it shows, for a picture how high
    float g_drawnBy = 1.0f;                     // ... and how much larger than it comes (ui/panels/arrange.h)

    std::atomic<float> g_veil{0.0f};
    nvrhi::TextureHandle g_black;               // a single pixel; the presenting thread's

    double seconds()
    {
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
    }

    // How much of it is to be seen, 0..1. Lock held.
    float shown()
    {
        const double age = g_held >= 0.0 ? g_held : seconds() - g_came;
        const double in = std::clamp(age / kComes, 0.0, 1.0), out = std::clamp((kComes + g_stays + kGoes - age) / kGoes, 0.0, 1.0), t = std::min(in, out);
        return g_text.empty() ? 0.0f : static_cast<float>(t * t * (3.0 - 2.0 * t));
    }

    // The map, the character, the savegames cover the world that it speaks of, and it would lie across their letters. A short one is over by the time such a
    // page is closed; for a longer one the clock stands still meanwhile. Lock held, once a picture.
    bool hidden()
    {
        const double now = seconds(), since = now - g_looked;
        g_looked = now;
        if (g_onPage || !UiState::exclusiveWindow())
        {
            return false;
        }
        g_came += g_stays > kWaits ? since : 0.0;
        return true;
    }

    void drawVeil(nvrhi::ITexture* target)
    {
        const float dark = g_veil.load();
        if (dark <= 0.0f)
        {
            return;
        }
        if (!g_black)
        {
            g_black = DDrawRhi::Context::device()->createTexture(nvrhi::TextureDesc().setWidth(1).setHeight(1).setFormat(nvrhi::Format::BGRA8_UNORM)
                .setDebugName("veil").setInitialState(nvrhi::ResourceStates::ShaderResource).setKeepInitialState(true));
            if (!g_black)
            {
                return;
            }
            const uint32_t black = 0xFF000000u;
            DDrawRhi::Context::commands()->writeTexture(g_black, 0, 0, &black, sizeof(black));
        }
        const nvrhi::TextureDesc& frame = target->getDesc();
        Letters::quad(target, g_black, -0.5f, -0.5f, static_cast<float>(frame.width), static_cast<float>(frame.height), dark);
    }
}

void Note::show(const char* text, const char* aside, float stays, float high)
{
    std::scoped_lock lock(g_lock);
    g_text = Letters::wide(text);
    g_aside = Letters::wide(aside);
    g_came = g_looked = seconds();
    g_stays = stays;
    g_high = high;
    g_onPage = UiState::exclusiveWindow() != nullptr;
    ++g_serial;
}

void Note::hold(double age)
{
    std::scoped_lock lock(g_lock);
    g_held = age;
}

void Note::veil(float dark)
{
    g_veil = std::clamp(dark, 0.0f, 1.0f);
}

bool Note::pending()
{
    if (g_veil.load() > 0.0f)
    {
        return true;
    }
    std::scoped_lock lock(g_lock);
    return shown() > 0.0f;
}

void Note::drawRhi(nvrhi::ITexture* target)
{
    std::wstring text, aside;
    uint32_t serial = 0;
    float alpha = 0.0f, high = kTop;
    {
        std::scoped_lock lock(g_lock);
        alpha = hidden() ? 0.0f : shown();
        text = g_text;
        aside = g_aside;
        serial = g_serial;
        high = g_high;
    }
    drawVeil(target);
    const nvrhi::TextureDesc& frame = target->getDesc();
    // The player may have given it a place of his own; one that is about a page of the game stays there.
    const Panels::Arrange::Place place = UiState::mode() == UiState::Mode::Game && high == kTop ? Panels::Arrange::of(Panels::Arrange::Piece::Notes) : Panels::Arrange::Place{};
    if (alpha <= 0.0f || !frame.height || !place.shown)
    {
        return;
    }
    if (g_drawn != serial || g_drawnFor != frame.height || g_drawnBy != place.by)
    {
        g_drawn = serial;
        g_drawnFor = frame.height;
        g_drawnBy = place.by;
        if (g_texture)
        {
            DDrawRhi::Context::forget(g_texture);
            g_texture = nullptr;
        }
        std::vector<Letters::Line> lines{{text}};
        if (!aside.empty())
        {
            lines.push_back({aside, kAside, 0.86f});
        }
        g_texture = Letters::texture(Letters::picture(lines, kLetters * place.by * static_cast<float>(frame.height)), "note");
        if (!g_texture)
        {
            LOG("Note: could not be drawn");
        }
    }
    if (!g_texture)
    {
        return;
    }
    const nvrhi::TextureDesc& own = g_texture->getDesc();
    // Whole pixels, its letters are made for them; Direct3D 9's have their middle at whole numbers.
    const float width = static_cast<float>(own.width), height = static_cast<float>(own.height);
    const float middle = place.own ? place.x + (place.left + place.side * place.wide) * place.by : 0.5f * static_cast<float>(frame.width);
    const float left = std::floor(middle - (place.own ? place.side : 0.5f) * width) - 0.5f, top = std::floor(place.y + high * static_cast<float>(frame.height) * place.by) - 0.5f;
    Letters::quad(target, g_texture, left, top, width, height, alpha);
}
