#pragma once
#include <algorithm>
#include <array>

// [DDraw] Careful: how fast the frames of the lit world may come after it stood still (a film, the map, another window) or was without its
// light. The one card known to give up did so within a second or two of such a start, when it goes from hardly any work to all of it at
// once: so it gets a third of it first, then two thirds (that one shows 90 frames a second). Nothing here knows the game either.
class LightStart
{
public:
    // Once per lit frame, `now` in seconds; `unlit`: the world was drawn without its light since the last one. The frames a second there may
    // be from here on; 0: all there are.
    int step(double now, bool unlit)
    {
        if (!(now - m_last < (unlit ? kOff : kPause)))
        {
            m_began = now;
        }
        m_last = now;
        const double since = now - m_began;
        return since < kFirst ? 30 : since < kFirst + kSecond ? 60 : 0;
    }

private:
    static constexpr double kPause = 0.5, kOff = 0.15, kFirst = 1.0, kSecond = 1.0;     // seconds

    double m_last = -1e9, m_began = 0.0;
};

// [Render] LuceAuto: how much of Ancaria's light the graphics card can take. The times of the frames go in, what to draw comes out;
// nothing here knows the game (render/world_light.cpp feeds it). When the game cannot hold its pace and the light is a good part of why,
// first its lighter passes (Luce::lighter); where that is still too much, on a card without memory of its own, none of it.
class LightPace
{
public:
    enum class Level { Full, Lighter, Off };

    Level level() const { return m_level; }

    // The card needed the lighter passes the last time: with them from the first frame on.
    void beginLighter() { m_level = Level::Lighter; }

    // The game stood still (a load, the menus, the window behind others): what was counted says nothing.
    void pause()
    {
        m_count = 0;
        m_skip = kSettle;
    }

    // The player wants the light: it stays, as light as it must be.
    void keep()
    {
        m_kept = true;
        m_level = m_level == Level::Off ? Level::Lighter : m_level;
        pause();
    }

    // One frame of the world and the light's part of it on the card, in milliseconds; the frames a second the game is held to (0: none);
    // whether the card is one that may be left without the light.
    Level step(float frame, float light, int limit, bool weak)
    {
        if (!(frame > 0.0f) || frame > 400.0f)
        {
            pause();
            return m_level;
        }
        m_since += frame;
        if (m_skip > 0)
        {
            --m_skip;
            return m_level;
        }
        if (m_level == Level::Off || !(light > 0.0f))
        {
            return m_level;
        }
        m_frames[m_count] = frame;
        m_lights[m_count] = light;
        ++m_count;
        // Beyond a hundred frames a second the better picture is worth more than a few frames.
        const float due = 1000.0f / static_cast<float>(limit > 0 ? std::min(limit, 100) : 60);
        const bool full = m_level == Level::Full, mayGo = weak && !m_kept;
        if (m_count == kHopeless && (full || mayGo) && middle(m_frames, m_count) > 1.5f * due && middle(m_lights, m_count) > (full ? 22.0f : 14.0f))
        {
            return change(full ? Level::Lighter : Level::Off);
        }
        if (m_count < kWindow)
        {
            return m_level;
        }
        const float f = mean(m_frames), l = middle(m_lights, kWindow);
        m_count = 0;
        if (full)
        {
            return f > 1.12f * due && l > 0.25f * f ? change(Level::Lighter) : m_level;
        }
        if (mayGo && f > std::max(1.12f * due, 20.0f) && l > 0.35f * f)
        {
            return change(Level::Off);
        }
        // Something else kept the card busy, or the place was a heavy one: with room to spare the full light comes back, each time later.
        if (f < 1.06f * due && l < 0.24f * due && m_since > m_wait)
        {
            m_wait *= 3.0f;
            return change(Level::Full);
        }
        return m_level;
    }

private:
    static constexpr int kWindow = 48, kHopeless = 10, kSettle = 12;

    std::array<float, kWindow> m_frames{}, m_lights{};
    int m_count = 0, m_skip = kSettle;
    float m_since = 0.0f, m_wait = 15000.0f;
    bool m_kept = false;
    Level m_level = Level::Full;

    Level change(Level to)
    {
        m_level = to;
        m_since = 0.0f;
        pause();
        return to;
    }

    static float middle(std::array<float, kWindow> v, int n)
    {
        std::nth_element(v.begin(), v.begin() + n / 2, v.begin() + n);
        return v[static_cast<size_t>(n / 2)];
    }

    // Without the odd hitch, but with every frame that missed its refresh.
    static float mean(std::array<float, kWindow> v)
    {
        std::sort(v.begin(), v.end());
        float sum = 0.0f;
        const int cut = kWindow / 12;
        for (int i = cut; i < kWindow - cut; ++i)
        {
            sum += v[static_cast<size_t>(i)];
        }
        return sum / static_cast<float>(kWindow - 2 * cut);
    }
};
