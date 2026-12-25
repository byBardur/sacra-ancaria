// Who waits for the next frame, the timer or the monitor. Free of the game: tools/esplora tests it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace FramePace
{
    struct Plan
    {
        int fps = 0;            // the timer lets that many frames a second through; 0: it doesn't wait
        int refreshes = 0;      // presenting waits: each frame stays for that many refreshes of the monitor; 0: it doesn't wait
    };

    // `limit` frames a second (0: none) on a monitor of `hz`. With VSync a limit that divides the refresh rate is the monitor's
    // alone to keep: timer and monitor together (120 a second at 360 Hz) left the frames on the screen for 2, 3 or 4
    // refreshes as it came, and all that moved trembled. `most`: refreshes a frame needs anyway (Steps).
    inline Plan plan(int limit, bool vsync, int hz, int most = 1)
    {
        if (!vsync)
        {
            return {limit, 0};
        }
        if (limit <= 0 || limit >= hz - 1)
        {
            return {0, most};
        }
        const int part = static_cast<int>(std::lround(static_cast<double>(hz) / limit));
        return part <= 4 && std::abs(hz - part * limit) <= part ? Plan{0, std::max(part, most)} : Plan{limit, 1};
    }

    // The next frame of a steady row: how long to wait, in ticks (0: not at all). A frame is due one period after the one before
    // was, so a wait makes up for the last one's error. A late frame doesn't wait: it once waited for a further whole
    // period, and a frame that took a little more than its time (a town from afar at 360 a second) came at half the rate.
    struct Row
    {
        int64_t due = 0;

        int64_t wait(int64_t now, int64_t period)
        {
            if (due == 0)
            {
                due = now - period;
            }
            due += period;
            if (due > now)
            {
                due = std::min(due, now + period);      // the limit was raised meanwhile
                return due - now;
            }
            if (now - due > period)
            {
                due = now;                              // too late to catch up: a new row from here
            }
            return 0;
        }
    };

    // VSync alone: frames that take a little longer than a refresh come after one and after two of them in turn, and that shows
    // more than a slower even rate does. So when they often miss theirs each frame gets a refresh more, as long as `floor` frames a
    // second are left, and one less again when the wait for the monitor leaves room for it: not before some seconds, and later each
    // time that was too early, or a town at the edge of what the computer can do would change its pace all the time.
    class Steps
    {
    public:
        int refreshes() const { return m_most; }

        // Once a frame: what it took and how long it waited for the monitor (seconds), at `least` refreshes a frame.
        void frame(double took, double waited, int hz, int least, int floor = 59)
        {
            if (hz != m_hz)
            {
                reset();                                // another monitor: three refreshes of 360 a second are not three of 75
                m_hz = hz;
            }
            m_most = std::max(m_most, least);
            const double refresh = 1.0 / std::max(hz, 1);
            if (took > 0.1 || took <= 0.0)
            {
                m_seen = m_missed = m_roomy = 0;        // a pause, a load
                return;
            }
            m_since += took;
            ++m_seen;
            m_missed += took > (m_most + 0.5) * refresh ? 1 : 0;
            m_roomy += waited > 1.3 * refresh ? 1 : 0;
            if (m_seen < kFrames)
            {
                return;
            }
            const bool often = m_missed * 8 > m_seen, room = m_roomy * 20 > m_seen * 19;
            if (often && m_most < 4 && hz / (m_most + 1) >= floor)
            {
                m_rest = m_since < 2.0 * m_rest ? std::min(2.0 * m_rest, kLongest) : kRest;
                m_since = 0.0;
                ++m_most;
            }
            else if (room && m_most > least && m_since > m_rest)
            {
                m_since = 0.0;
                --m_most;
            }
            m_seen = m_missed = m_roomy = 0;
        }

        void reset()
        {
            m_most = 1;
            m_seen = m_missed = m_roomy = 0;
            m_since = kLongest;
            m_rest = kRest;
        }

    private:
        static constexpr int kFrames = 90;
        static constexpr double kRest = 3.0, kLongest = 48.0;      // seconds
        double m_since = kLongest, m_rest = kRest;                 // since the last change; how long a slower pace lasts at least
        int m_most = 1;
        int m_seen = 0, m_missed = 0, m_roomy = 0, m_hz = 0;
    };
}
