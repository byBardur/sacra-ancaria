#pragma once
#include <algorithm>
#include <array>
#include <utility>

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
// nothing here knows the game (render/world_light.cpp feeds it). When the game cannot hold its pace and the light is a good part of why, the
// light gets less to do, by as many steps as that takes: first a world no larger than it is shown, if the player had it larger, then a smaller one, which the last frames together bring back to size
// (Luce::Shown) and the eye hardly tells; then its lighter passes too (Luce::lighter), but only for sixty frames a second, not for more. Where
// that is still too much, on a card without memory of its own, none of it: but only after it was so for long. What comes in after a load, or a
// single heavy place, took the light from players who would have had it a moment later.
class LightPace
{
public:
    struct Step
    {
        int size;           // of the world, in percent of how it is shown
        bool lighter;
        float takes;        // the light's time, of all of it at full size: day and night on a small card (two units, 1920x1080)
    };
    static constexpr std::array<Step, 7> kSteps{{{200, false, 4.0f}, {150, false, 2.25f}, {100, false, 1.0f}, {77, false, 0.74f}, {67, false, 0.59f}, {67, true, 0.48f}, {50, true, 0.37f}}};
    static constexpr int kLast = static_cast<int>(kSteps.size()) - 1, kOff = kLast + 1, kWhole = 2;      // kWhole: as large as it is shown

    int now() const { return m_step; }      // of kSteps, or kOff

    // Where the card ended the last time: from the first frame on. The lighter passes alone, from before there were smaller worlds: as fast.
    // `larger`: how large the player wants the world drawn, in percent; never more than that.
    void begin(int size, bool lighter, int larger = 100)
    {
        m_top = larger >= 200 ? 0 : larger >= 150 ? 1 : kWhole;
        m_step = size < 100 ? kWhole : lighter ? kWhole + 1 : m_top;
        while (m_step < kLast && size < 100 && (kSteps[m_step].size > size || (lighter && !kSteps[m_step].lighter)))
        {
            ++m_step;
        }
        m_tried = false;
        m_since = m_hold = 0.0f;
        pause();
    }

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
        m_step = std::min(m_step, kLast);
        pause();
    }

    // There was no memory for it: the next step needs less. False: that was the last one.
    bool less()
    {
        return m_step < kLast && change(m_step + 1) > 0;
    }

    // One frame of the world and the light's part of it on the card, in milliseconds; the frames a second the game is held to (0: none);
    // whether the card is one that may be left without the light.
    int step(float frame, float light, int limit, bool weak)
    {
        if (!(frame > 0.0f) || frame > 400.0f)
        {
            pause();
            return m_step;
        }
        m_since += frame;
        if (m_skip > 0)
        {
            --m_skip;
            return m_step;
        }
        if (m_step == kOff || !(light > 0.0f))
        {
            return m_step;
        }
        m_frames[m_count] = frame;
        m_lights[m_count] = light;
        ++m_count;
        // Beyond a hundred frames a second the better picture is worth more than a few frames.
        const float due = 1000.0f / static_cast<float>(limit > 0 ? std::min(limit, 100) : 60);
        const bool last = m_step == kLast, held = m_since < m_hold;
        const float slow = last ? due : wanted(m_step, due);
        if (m_count == kHopeless && !held && !last)
        {
            const float f = middle(m_frames, m_count), l = middle(m_lights, m_count);
            if (f > 1.5f * slow && l > 0.5f * f)
            {
                return lower(f, l, due);
            }
        }
        if (m_count < kWindow)
        {
            return m_step;
        }
        const float f = mean(m_frames), l = middle(m_lights, kWindow);
        m_count = 0;
        if (std::exchange(m_tried, false) && f > 1.06f * slow && m_frame - f < 0.35f * (m_light - l))
        {
            // Less light and hardly a frame more: something else holds the game up, the processor most of the time. All that was there back,
            // and no such try for a while, each time longer.
            const int back = m_from;
            m_hold = std::max(3.0f * m_hold, 20000.0f);
            return change(back);
        }
        if (!last && !held && f > 1.06f * slow && l > 0.25f * f)
        {
            return lower(f, l, due);
        }
        if (last && weak && !m_kept)
        {
            m_late = f > std::max(1.12f * due, kBearable) && l > 0.35f * f ? m_late + f * kWindow : 0.0f;
            if (m_late > kPatience)
            {
                return change(kOff);
            }
        }
        // Something else kept the card busy, or the place was a heavy one: with room to spare it gets more to do again, each time later.
        if (m_step > m_top && f < 1.06f * slow && m_since > m_wait)
        {
            const float all = l / kSteps[m_step].takes;
            int to = m_step;
            while (to > m_top && all * (kSteps[to - 1].takes + m_rest) < 0.95f * wanted(to - 1, due))
            {
                --to;
            }
            if (to < m_step)
            {
                m_wait *= 3.0f;
                return change(to);
            }
        }
        return m_step;
    }

private:
    static constexpr int kWindow = 48, kHopeless = 10, kSettle = 12;
    static constexpr float kSmooth = 1000.0f / 60.0f;
    static constexpr float kBearable = 28.0f, kPatience = 10000.0f;     // a frame with the light, and how long it may take more than that in a row (ms)

    std::array<float, kWindow> m_frames{}, m_lights{};
    int m_count = 0, m_skip = kSettle;
    float m_since = 0.0f, m_wait = 15000.0f, m_hold = 0.0f, m_late = 0.0f;
    bool m_kept = false;
    int m_step = kWhole, m_top = kWhole;
    // The last step down: from where, the frame and the light before it, whether it helped is not known yet.
    int m_from = kWhole;
    float m_frame = 0.0f, m_light = 0.0f;
    bool m_tried = false;
    float m_rest = 1.0f;            // what else the card had to do then, in times of all of the light

    int change(int to)
    {
        m_step = to;
        m_since = m_late = 0.0f;
        pause();
        return to;
    }

    // How long a frame may take before the step after this one is worth its loss.
    static float wanted(int step, float due) { return kSteps[static_cast<size_t>(step) + 1].lighter ? std::max(due, kSmooth) : due; }

    // Down to the first step with which the frames would come in time, or the last one.
    int lower(float frame, float light, float due)
    {
        const float all = light / kSteps[m_step].takes;
        int to = m_step + 1;
        while (to < kLast && frame - light + all * kSteps[to].takes > wanted(to, due))
        {
            ++to;
        }
        // In a larger world all the rest takes longer too: what the usual one can't do is seen there.
        to = m_step < kWhole ? std::min(to, kWhole) : to;
        m_from = m_step;
        m_frame = frame;
        m_light = light;
        m_tried = true;
        m_rest = std::clamp((frame - light) / all, 0.1f, 3.0f);
        return change(to);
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
