// How whoever walks goes on evenly. The game moves its people by whole units of the world, one of them 1.26 of its pixels: a hero who
// walks 270 of them a second gets none, one or two in a frame, somebody slow one every fifth, and the camera, which follows the hero,
// goes on by the same jerks. Here the place is told that somebody has between two units. Free of the game: tools/esplora tests it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Glide
{
    struct Point
    {
        double x = 0.0, y = 0.0;
    };

    inline double length(const Point& p) { return std::hypot(p.x, p.y); }

    class Walker
    {
    public:
        // Once a frame: where the game has it, in units, and for how many seconds its walk went on since the last time.
        void step(Point at, double seconds)
        {
            if (!m_known || seconds > 0.25 || seconds < 0.0 || std::hypot(at.x - m_place.x, at.y - m_place.y) > kLeap)
            {
                m_known = true;
                m_place = m_last = at;
                m_speed = {};
                m_still = 0.0;
                return;
            }
            if (seconds <= 0.0)
            {
                return;
            }
            const bool stepped = std::hypot(at.x - m_last.x, at.y - m_last.y) > 0.02;
            m_last = at;
            m_still = stepped ? 0.0 : m_still + seconds;
            double fast = length(m_speed);
            if (fast * m_still > 1.3)
            {
                // No unit for so long: it can't be faster than that. A walk that ends fades out this way.
                m_speed.x *= 1.3 / (fast * m_still);
                m_speed.y *= 1.3 / (fast * m_still);
                fast = length(m_speed);
            }
            const Point along = fast > 1e-6 ? Point{m_speed.x / fast, m_speed.y / fast} : Point{};
            // The game counts the units that are full: the place is up to one of them farther on. Slower than kWalks it is the game's.
            const double w = moves(), half = 0.5 * w;
            const Point ahead = {m_place.x + m_speed.x * seconds, m_place.y + m_speed.y * seconds};
            const double dx = ahead.x - at.x - half * along.x, dy = ahead.y - at.y - half * along.y;
            const double on = dx * along.x + dy * along.y, back = std::clamp(on, -half, half) - on, aside = 1.0 - std::exp(-seconds / kAside);
            const Point right = {back * along.x - (dx - on * along.x) * aside, back * along.y - (dy - on * along.y) * aside};
            // The speed follows what had to be put right: slowly a little, quickly much (a start, a turn).
            const double much = length(right), over = std::clamp(4.0 / std::max(fast, 1.0), kSpeeds, 4.0 * kSpeeds);
            const double take = std::max(1.0 - std::exp(-seconds / over), std::min((much - 0.25) * 0.8, 0.7));
            m_place = {ahead.x + right.x, ahead.y + right.y};
            m_speed.x += right.x / seconds * take;
            m_speed.y += right.y / seconds * take;
        }

        void forget() { m_known = false; }
        bool known() const { return m_known; }

        // Its place `seconds` after that of the last step, and how far that is from the game's.
        Point place(double seconds = 0.0) const { return {m_place.x + m_speed.x * seconds, m_place.y + m_speed.y * seconds}; }
        Point beside(double seconds = 0.0) const { return {m_place.x + m_speed.x * seconds - m_last.x, m_place.y + m_speed.y * seconds - m_last.y}; }
        double speed() const { return length(m_speed); }
        // 0: it stands; 1: it walks.
        double moves() const
        {
            const double w = std::min(length(m_speed) / kWalks, 1.0);
            return w * w * (3.0 - 2.0 * w);
        }

    private:
        static constexpr double kLeap = 40.0;           // units: farther than that nobody walked
        static constexpr double kWalks = 40.0;          // units a second
        static constexpr double kAside = 0.02;          // seconds: how soon it is on the new way after a turn
        static constexpr double kSpeeds = 0.05;         // seconds: how soon the speed follows, that of somebody slow later
        Point m_place, m_last, m_speed;                 // where it is, where the game had it, units a second
        double m_still = 0.0;                           // seconds since the game's last unit
        bool m_known = false;
    };

    // One direction of the picture that goes along with somebody. It looks where that one stands between the game's steps; where the game's own camera is
    // about something else (a scene of the story) or may not go on (the edge of the world) it looks where that one does. From the one to the other it
    // glides, so it never jumps, however often that changes.
    class Look
    {
    public:
        // `camera`: where the game's camera is; `goal`: where that would be if it had come along; `near_`: how far behind it may be; `held`: the edge
        // of the world holds it. Where to look.
        double step(double camera, double goal, double near_, bool held, double seconds)
        {
            const bool along = !held && std::abs(goal - camera) < (m_along ? near_ : 0.5 * near_);
            const double to = along ? goal : camera;
            if (along != m_along || m_other)
            {
                const double off = m_known ? m_place - to : 0.0;
                m_off = std::abs(off) < 4.0 * near_ ? off : 0.0;        // farther than that it went at once: another place
                m_along = along;
                m_other = false;
            }
            m_off *= std::exp(-std::max(seconds, 0.0) / kSettles);
            m_known = true;
            m_place = to + m_off;
            return m_place;
        }

        void other() { m_other = true; }        // it is about somebody else from now on
        void forget() { *this = {}; }

    private:
        static constexpr double kSettles = 0.08;    // seconds
        double m_place = 0.0, m_off = 0.0;
        bool m_along = false, m_known = false, m_other = false;
    };

    // When the frames are seen. The game moves everything by the time the last frame took; the frame is seen after the time this one
    // takes. What moves is drawn where it is then.
    class Clock
    {
    public:
        // A frame begins at `now` and shows the walks as they were at `walks` (both in seconds, each from any start). `refreshes` of a monitor
        // of `hz`: each frame stays for that many of them, so what differs from whole ones is no time that passes (0: a frame is seen as
        // soon as it is there). How many seconds the walks are behind what is seen, against the usual.
        double behind(double now, double walks, int refreshes, int hz)
        {
            const double gone = now - m_now;
            m_now = now;
            if (!(gone >= 0.0) || gone > 0.25)
            {
                m_seen = now;
                m_phase = 0.0;
                m_usual = now - walks;
                return 0.0;
            }
            if (refreshes > 0 && hz > 1)
            {
                const double refresh = 1.0 / hz, count = (now - m_seen - m_phase) / refresh;
                m_seen += (count < refreshes + 0.65 ? refreshes : std::round(count)) * refresh;
                m_phase += (now - m_seen - m_phase) * 0.05;
            }
            else
            {
                m_seen = now;
                m_phase = 0.0;
            }
            const double off = std::clamp(m_seen - walks - m_usual, -kMost, kMost);
            if (std::abs(m_seen - walks - m_usual) > 0.1)
            {
                m_usual = m_seen - walks;
                return 0.0;
            }
            m_usual += off * (1.0 - std::exp(-gone / 0.15));
            return off;
        }

    private:
        static constexpr double kMost = 0.004;
        double m_now = -1e9, m_seen = 0.0, m_phase = 0.0, m_usual = 0.0;
    };
}
