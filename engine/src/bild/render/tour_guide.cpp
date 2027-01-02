#include "pch.h"
#include "render/tour_guide.h"
#include "controller/aim_assist.h"
#include "controller/controller.h"
#include "controller/gamepad.h"
#include "controller/inject.h"
#include "ddrawrhi/recorder.h"
#include "display/focus.h"
#include "display/resolution.h"
#include "display/zoom.h"
#include "overlay/overlay.h"
#include "game/movie.h"
#include "game/screenshot.h"
#include "game/script.h"
#include "render/menu_tour.h"
#include "render/weather.h"
#include "render/world_light.h"
#include "render/world_map.h"
#include "sacred/object.h"
#include "sacred/render.h"
#include "sacred/world.h"
#include "settings/config/camera.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
#include "ui/panels/arrange.h"
#include "ui/panels/codex.h"
#include "ui/panels/small_map.h"
#include "ui/panels/steed.h"
#include "ui/ui_canvas.h"
#include "log.h"
#include "patch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>


namespace
{
    using namespace Sacred;

    struct Step
    {
        std::string text;
        char what[16] = {};
        double a = 0.0, b = 0.0, seconds = 0.0;
    };

    std::deque<Step> g_steps;
    size_t g_read = 0;                  // of the file
    double g_sinceRead = 1.0;
    int g_number = 0;                   // of the step
    enum class At { Free, Doing, Resting, Picturing } g_at = At::Free;
    double g_time = 0.0, g_sent = 0.0, g_rest = 0.0;
    int g_times = 0;                    // sent
    bool g_typed = false;               // the key held down went to what lies over the game
    bool g_jumped = false, g_seen = false, g_showing = false;
    double g_x = 0.0, g_y = 0.0;        // the middle of the view at the last frame, the world's pixels
    double g_stall = 0.0, g_stallEvery = 0.0, g_sinceStall = 0.0;   // milliseconds, seconds
    double g_pointX = -1.0, g_pointY = -1.0;                        // where the pointer was last sent, 0..1 of the picture
    double g_fromX = 0.0, g_fromY = 0.0;                            // of a glide
    bool g_grabs = false;                                           // the button is down meanwhile
    double g_round = 0.0;                                           // of a fight: when the pointer set out for the enemy

    // The pointer goes there: on SacredBild's own pages by way of the window, which is what they listen to.
    void point(double x, double y, unsigned long milliseconds)
    {
        g_pointX = x;
        g_pointY = y;
        const int px = static_cast<int>(x * Resolution::width()), py = static_cast<int>(y * Resolution::height());
        if (Overlay::isOpen())
        {
            PostMessageW(Focus::window(), WM_MOUSEMOVE, 0, MAKELPARAM(px, py));
        }
        else
        {
            Controller::pointAt(px, py, milliseconds);
        }
    }

    void readMore(double seconds)
    {
        g_sinceRead += seconds;
        if (g_sinceRead < 0.2)
        {
            return;
        }
        g_sinceRead = 0.0;
        std::ifstream file(Config::debug.guide, std::ios::binary);
        std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        for (size_t end; g_read < all.size() && (end = all.find('\n', g_read)) != std::string::npos; g_read = end + 1)
        {
            Step s;
            s.text = all.substr(g_read, end - g_read);
            s.text.erase(std::remove(s.text.begin(), s.text.end(), '\r'), s.text.end());
            const int got = std::sscanf(s.text.c_str(), "%15s %lf %lf %lf", s.what, &s.a, &s.b, &s.seconds);
            if (got == 2)               // its only number: the seconds
            {
                s.seconds = s.a;
            }
            else if (got == 3)          // ... wheel, key: how many and the seconds
            {
                s.seconds = s.b;
            }
            if (got > 0)
            {
                g_steps.push_back(s);
            }
        }
    }

    bool is(const Step& s, const char* what) { return std::strcmp(s.what, what) == 0; }

    bool recording()
    {
        using DDrawRhi::Recorder::What;
        return DDrawRhi::Recorder::runs(What::All) || DDrawRhi::Recorder::runs(What::World) || DDrawRhi::Recorder::runs(What::Words);
    }

    // The tile the middle of the view stands on (Sacred::cWorldView: 48 (c - r), 24 (c + r)).
    void tile(double& column, double& row)
    {
        column = 0.5 * (g_y / 24.0 + g_x / 48.0);
        row = 0.5 * (g_y / 24.0 - g_x / 48.0);
    }

    // Sends the hero towards that tile, no farther than what is seen of the world and free of the interface.
    void send(double column, double row, double zoom)
    {
        double dx = (48.0 * (column - row) - g_x) / zoom, dy = (24.0 * (column + row) - g_y) / zoom;
        const double w = 0.5 * Resolution::width() - 160.0, h = 0.5 * Resolution::height() - 200.0;
        const double over = std::max({std::abs(dx) / w, std::abs(dy) / h, 1.0});
        Controller::clickAt(Resolution::width() / 2 + static_cast<int>(std::lround(dx / over)), Resolution::height() / 2 + static_cast<int>(std::lround(dy / over)));
    }
}

bool TourGuide::pointer(long& x, long& y)
{
    x = static_cast<long>(g_pointX * Resolution::width());
    y = static_cast<long>(g_pointY * Resolution::height());
    return g_pointX >= 0.0;
}

bool TourGuide::on()
{
    return !Config::debug.guide.empty();
}

bool TourGuide::onFrame(bool world, double seconds)
{
    if (g_showing)
    {
        return true;        // a picture of the film
    }
    readMore(seconds);
    g_sinceStall += seconds;
    if (g_stall > 0.0 && g_sinceStall >= g_stallEvery)
    {
        g_sinceStall = 0.0;
        Sleep(static_cast<DWORD>(g_stall));
        g_stall = g_stallEvery > 0.0 ? g_stall : 0.0;
    }
    double zoom = 1.0;
    if (double x = 0.0, y = 0.0; world && WorldLight::middle(x, y, zoom))
    {
        g_jumped = g_jumped || (g_seen && std::abs(x - g_x) + std::abs(y - g_y) > 2500.0);
        g_x = x;
        g_y = y;
        g_seen = true;
    }
    if (g_at == At::Free)
    {
        if (g_steps.empty())
        {
            return true;
        }
        ++g_number;
        g_at = At::Doing;
        g_time = g_sent = 0.0;
        g_times = 0;
        g_jumped = false;
        LOG("Guide: {} is {}", g_number, g_steps.front().text);
    }
    const Step& s = g_steps.front();
    g_time += seconds;
    if (g_pointX >= 0.0 && (g_grabs || recording()) && !is(s, "glide") && !is(s, "fight"))
    {
        point(g_pointX, g_pointY, 250);         // a hand rests where it is
    }
    if (g_at == At::Doing)
    {
        const bool first = g_times == 0;
        bool done = true;
        g_rest = s.seconds;
        if (is(s, "quit"))
        {
            return false;
        }
        if (is(s, "go") || is(s, "portal"))
        {
            const bool portal = is(s, "portal");
            double column = 0.0, row = 0.0;
            tile(column, row);
            const double dc = s.a + 0.5 - column, dr = s.b + 0.5 - row;
            const bool close = std::max(std::abs(dc), std::abs(dr)) < 0.8;
            g_rest = g_jumped ? 3.0 : 0.8;
            done = g_jumped || g_time > s.seconds || (close && !portal);
            if (!done && world && g_seen && (first || g_time > g_sent + 0.7))
            {
                g_sent = g_time;
                // On its line already and still here: past it, from side to side.
                const double past = portal && close ? (g_times % 2 ? 1.6 : -1.6) : 0.0;
                send(s.a + 0.5 + past, s.b + 0.5 + (g_times % 4 < 2 ? past : -past), zoom);
                ++g_times;
            }
        }
        else if (is(s, "fallen"))
        {
            Sacred::cObjectManager* const objects = Sacred::cObjectManager::instance();
            const Sacred::cCreature* const hero = objects ? objects->hero() : nullptr;
            g_rest = 0.0;
            done = g_time > s.seconds || (hero && hero->health <= 0);
        }
        else if (is(s, "path"))
        {
            static std::vector<double> s_way;       // column, row, column ...
            static size_t s_next = 0;
            if (first)
            {
                s_way.clear();
                s_next = 0;
                const char* from = s.text.c_str() + 4;
                for (char* end = nullptr;; from = end)
                {
                    const double v = std::strtod(from, &end);
                    if (end == from)
                    {
                        break;
                    }
                    s_way.push_back(v);
                }
                s_way.erase(s_way.begin(), s_way.begin() + std::min<size_t>(s_way.size(), 1));
            }
            double column = 0.0, row = 0.0;
            tile(column, row);
            const auto off = [&] { return std::max(std::abs(s_way[s_next] + 0.5 - column), std::abs(s_way[s_next + 1] + 0.5 - row)); };
            done = s_way.size() < 2 || g_jumped || g_time > s.a;
            while (!done && s_next + 3 < s_way.size() && off() < 3.0)
            {
                s_next += 2;
                g_sent = -1.0;
            }
            g_rest = 0.8;
            done = done || off() < 0.8;
            if (!done && world && g_seen && (first || g_time > g_sent + 0.5))
            {
                g_sent = g_time;
                send(s_way[s_next] + 0.5, s_way[s_next + 1] + 0.5, zoom);
                ++g_times;
            }
        }
        else if (is(s, "fight"))
        {
            // fight SECONDS: as a hand does it. The pointer goes to the nearest enemy and stays with him; the button goes down there, and up before the next blow.
            constexpr double kGoes = 0.18, kHeld = 0.15, kRound = 0.7;
            AimAssist::Target enemy;
            g_rest = 0.1;
            const double t = g_time - g_round;
            if (first || t > kRound)
            {
                g_round = g_time;
                g_fromX = g_pointX >= 0.0 ? g_pointX : 0.5;
                g_fromY = g_pointX >= 0.0 ? g_pointY : 0.5;
            }
            const bool there = world && AimAssist::find(AimAssist::Kind::Enemy, 0.0f, 0.0f, 2000.0f, 90.0f, enemy);
            const double since = g_time - g_round;
            if (there)
            {
                const double k = std::min(since / kGoes, 1.0), way = k * k * (3.0 - 2.0 * k);
                g_sent = g_time;
                point(g_fromX + (enemy.x / Resolution::width() - g_fromX) * way, g_fromY + (enemy.y / Resolution::height() - g_fromY) * way, 250);
            }
            else if (g_pointX >= 0.0)
            {
                point(g_pointX, g_pointY, 250);
            }
            const bool down = there && since > kGoes && since < kGoes + kHeld;
            if (down != g_grabs)
            {
                g_grabs = down;
                Inject::button(VK_LBUTTON, down);
            }
            ++g_times;
            done = !g_grabs && (g_time > s.seconds || (g_time > 1.0 && g_time > g_sent + 1.0));
        }
        else if (is(s, "click") || is(s, "right") || is(s, "double") || is(s, "over"))
        {
            const int x = static_cast<int>(s.a * Resolution::width()), y = static_cast<int>(s.b * Resolution::height());
            g_pointX = s.a;
            g_pointY = s.b;
            if (Overlay::isOpen() || g_times > 0)       // SacredBild's own pages listen to the window, not to the game's mouse
            {
                done = is(s, "over") || g_time > 0.12;
                const LPARAM at = MAKELPARAM(x, y);
                PostMessageW(Focus::window(), WM_MOUSEMOVE, 0, at);
                if (!is(s, "over") && (first || done))
                {
                    const bool right = is(s, "right");
                    PostMessageW(Focus::window(), first ? (right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN) : (right ? WM_RBUTTONUP : WM_LBUTTONUP), 0, at);
                }
                ++g_times;
            }
            else if (is(s, "over"))
            {
                Controller::pointAt(x, y, static_cast<unsigned long>(1000.0 * s.seconds + 800.0));
            }
            else
            {
                Controller::clickAt(x, y, is(s, "right"), is(s, "double"));
            }
        }
        else if (is(s, "glide"))
        {
            // glide X Y SECONDS: the pointer goes there as a hand takes it.
            if (first)
            {
                g_fromX = g_pointX >= 0.0 ? g_pointX : 0.5;
                g_fromY = g_pointX >= 0.0 ? g_pointY : 0.5;
            }
            const double t = s.seconds > 0.0 ? std::clamp(g_time / s.seconds, 0.0, 1.0) : 1.0, way = t * t * t * (10.0 + t * (6.0 * t - 15.0));
            done = t >= 1.0;
            point(g_fromX + (s.a - g_fromX) * way, g_fromY + (s.b - g_fromY) * way, done ? 1500 : 250);        // the next line may be a moment late
            ++g_times;
            g_rest = 0.0;
        }
        else if (is(s, "zoom") || is(s, "near"))
        {
            // near: the next lines go on meanwhile.
            if (first)
            {
                Zoom::glide(static_cast<float>(s.a), static_cast<float>(s.seconds));
            }
            ++g_times;
            done = is(s, "near") || g_time >= s.seconds;
            g_rest = 0.0;
        }
        else if (is(s, "day"))
        {
            // day FROM TO SECONDS: the hour of the light goes from the one to the other, softly at both ends; past midnight TO is above 24.
            const double t = s.seconds > 0.0 ? std::clamp(g_time / s.seconds, 0.0, 1.0) : 1.0;
            WorldLight::hour(std::fmod(s.a + (s.b - s.a) * t * t * (3.0 - 2.0 * t), 24.0), 0.0);
            ++g_times;
            done = t >= 1.0;
            g_rest = 0.0;
        }
        else if (is(s, "weather"))
        {
            Weather::ask(static_cast<Weather::Kind>(std::clamp(static_cast<int>(s.a), 0, static_cast<int>(Weather::kinds) - 1)));
        }
        else if (is(s, "hour"))
        {
            double runs = 0.0, rest = 0.0;
            WorldLight::hour(s.a, std::sscanf(s.text.c_str(), "%*s %*lf %lf %lf", &runs, &rest) == 2 ? runs : 0.0);
        }
        else if (is(s, "pan") || is(s, "drift"))
        {
            // pan X Y SECONDS: the view goes that far from the hero, in the world's pixels; 0 0: back to them.
            // drift: the next lines go on meanwhile.
            if (first)
            {
                WorldLight::pan(s.a, s.b, s.seconds);
            }
            ++g_times;
            done = is(s, "drift") || g_time >= s.seconds;
            g_rest = 0.0;
        }
        else if (is(s, "grab") || is(s, "drop"))
        {
            // grab, drop: the button goes down, or up, where the pointer is; in between it may glide.
            g_grabs = is(s, "grab");
            if (Overlay::isOpen())
            {
                PostMessageW(Focus::window(), g_grabs ? WM_LBUTTONDOWN : WM_LBUTTONUP, 0,
                    MAKELPARAM(static_cast<int>(g_pointX * Resolution::width()), static_cast<int>(g_pointY * Resolution::height())));
            }
            else
            {
                Inject::button(VK_LBUTTON, g_grabs);
            }
            g_rest = 0.0;
        }
        else if (is(s, "record"))
        {
            // record SECONDS [all | world | words [RATE]]: a film of what comes from here on (ddrawrhi/recorder.h).
            char what[16] = "all";
            double rate = 60.0;
            std::sscanf(s.text.c_str(), "%*s %*lf %15s %lf", what, &rate);
            using DDrawRhi::Recorder::What;
            DDrawRhi::Recorder::start(static_cast<int>(s.a), std::strcmp(what, "world") == 0 ? What::World : std::strcmp(what, "words") == 0 ? What::Words : What::All, rate);
            g_rest = 0.0;
        }
        else if (is(s, "pull"))
        {
            // pull X Y X2: on one of SacredBild's own pages, the button down at X Y and let go at X2 half a second later.
            const float way = std::clamp(static_cast<float>(g_time) / 0.5f, 0.0f, 1.0f);
            const LPARAM at = MAKELPARAM(static_cast<int>((s.a + (static_cast<float>(s.seconds) - s.a) * way) * Resolution::width()), static_cast<int>(s.b * Resolution::height()));
            done = way >= 1.0f;
            PostMessageW(Focus::window(), WM_MOUSEMOVE, 0, at);
            if (first || done)
            {
                PostMessageW(Focus::window(), first ? WM_LBUTTONDOWN : WM_LBUTTONUP, 0, at);
            }
            ++g_times;
        }
        else if (is(s, "press") || is(s, "rpress"))
        {
            // press X Y SECONDS: the button held down there so long, as a hand holds it.
            const int button = is(s, "rpress") ? VK_RBUTTON : VK_LBUTTON;
            done = g_time > s.seconds;
            g_pointX = s.a;
            g_pointY = s.b;
            Controller::pointAt(static_cast<int>(s.a * Resolution::width()), static_cast<int>(s.b * Resolution::height()), 250);
            if (first || done)
            {
                Inject::button(button, first);
            }
            ++g_times;
            g_rest = 0.2;
        }
        else if (is(s, "hold") || is(s, "free"))
        {
            // hold KEY, free KEY: a key of the keyboard by way of the window, where [Keys] and [Input] Walk look at it.
            Inject::type(static_cast<int>(s.a), is(s, "hold"));
            g_rest = 0.1;
        }
        else if (is(s, "pad"))
        {
            // pad NAMES REST HELD: its buttons by their names, more than one with a +; L or R and the degrees, clockwise from the top: a stick (LUp, LDown,
            // LLeft, LRight: the left one). What a comma parts comes one after the other, HELD seconds each: LT,LT+LB,LT+L270 chooses from the wheel.
            char names[96] = {};
            double rest = 1.0, held = 0.15;
            std::sscanf(s.text.c_str(), "%*s %95s %lf %lf", names, &rest, &held);
            char* part = names;
            for (int i = static_cast<int>(g_time / std::max(held, 0.01)); i > 0 && part; --i)
            {
                part = std::strchr(part, ',');
                part = part ? part + 1 : nullptr;
            }
            if (char* const comma = part ? std::strchr(part, ',') : nullptr)
            {
                *comma = 0;
            }
            uint32_t buttons = 0;
            float x[2] = {}, y[2] = {};         // the left stick, the right one
            for (char *next = nullptr, *name = part ? strtok_s(part, "+", &next) : nullptr; name; name = strtok_s(nullptr, "+", &next))
            {
                if ((*name == 'L' || *name == 'R') && std::isdigit(static_cast<unsigned char>(name[1])))
                {
                    const double turn = std::atof(name + 1) * 3.14159265 / 180.0;
                    x[*name == 'R'] = static_cast<float>(std::sin(turn));
                    y[*name == 'R'] = static_cast<float>(std::cos(turn));
                    continue;
                }
                buttons |= Gamepad::fromName(name);
                x[0] += !_stricmp(name, "LRight") ? 1.0f : !_stricmp(name, "LLeft") ? -1.0f : 0.0f;
                y[0] += !_stricmp(name, "LUp") ? 1.0f : !_stricmp(name, "LDown") ? -1.0f : 0.0f;
            }
            done = !part;
            if (part || rest >= 0.0)            // a REST below nought: what came last stays down, until the next
            {
                Gamepad::pretend(buttons, x[0], y[0], x[1], y[1]);
            }
            g_rest = rest;
        }
        else if (is(s, "script"))
        {
            // script HEX...: a line of the game's scripts, as it stands in its files (agenti\\espansioni\\strumenti\\compila.py makes them).
            std::vector<uint8_t> line;
            for (const char* p = s.text.c_str() + 6; *p;)
            {
                char* end = nullptr;
                const unsigned long b = std::strtoul(p, &end, 16);
                if (end == p)
                {
                    break;
                }
                line.push_back(static_cast<uint8_t>(b));
                p = end;
            }
            LOG("Guide: script line of {} bytes: {}", line.size(), GameScript::run(line) ? "done" : "refused");
            g_rest = 0.2;
        }
        else if (is(s, "say"))
        {
            // say COLOUR TEXT [NUMBER] in hex: the game's own line that rises over a place, here over him (its message 6; ENG addresses, for trying pictures only).
            unsigned colour = 0, text = 0, number = 0;
            cObject* const hero = cObjectManager::instance() ? cObjectManager::instance()->hero() : nullptr;
            if (hero && std::sscanf(s.text.c_str(), "%*s %x %x %x", &colour, &text, &number) >= 2)
            {
                uint32_t message[9] = {0x890B38, 6, colour, static_cast<uint32_t>(hero->x), static_cast<uint32_t>(hero->y), text, number};
                Thiscall<void(void*, void*, uint32_t, uint32_t)> send{};
                send.address = 0x8092F0;
                send(reinterpret_cast<void*(__cdecl*)()>(0x808E50)(), message, 0, 0);
            }
            g_rest = 0.2;
        }
        else if (is(s, "wheel"))
        {
            for (int i = 0; i < std::abs(static_cast<int>(s.a)); ++i)
            {
                const int notch = s.a > 0.0 ? 120 : -120;
                if (!Panels::Arrange::wheel(notch) && !Panels::Codex::wheel(notch) && !Panels::Steed::wheel(notch) && !Panels::SmallMap::wheel(notch) && !WorldMap::wheel(notch))
                {
                    Zoom::wheel(notch);
                }
            }
        }
        else if (is(s, "key") || is(s, "shift"))
        {
            done = g_time > 0.12 && g_times > 3;        // at fewer than eight pictures a second that is one alone, and the game misses it
            if (first || done)
            {
                if (is(s, "shift"))
                {
                    Inject::hold(VK_SHIFT, !done);
                }
                if (first)
                {
                    g_typed = Overlay::isOpen();
                }
                (g_typed ? &Inject::type : &Inject::key)(static_cast<int>(s.a), !done);
            }
            ++g_times;
        }
        else if (is(s, "down") || is(s, "up"))
        {
            // The game asks for the state of these; of any other key it waits for the message.
            const int vk = static_cast<int>(s.a);
            (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ? &Inject::hold : &Inject::key)(vk, is(s, "down"));
        }
        else if (is(s, "film") || is(s, "whole"))
        {
            g_showing = true;
            Movie::show(s.text.substr(std::min(s.text.size(), s.text.find(' ') + 1)).c_str(), is(s, "whole"));
            g_showing = false;
        }
        else if (is(s, "trace"))    // [Debug] UiTrace: the next frame of the interface, as with Scroll Lock
        {
            UiCanvas::traceNext();
        }
        else if (is(s, "places"))
        {
            Screenshot::series("series", static_cast<int>(s.a), false);
            g_rest = s.b;
        }
        else if (is(s, "series"))
        {
            // series FRAMES SECONDS [X Y [WIDTH HEIGHT]]: goes on with the next line after so many seconds.
            double x = 0.5, y = 0.5;
            int w = 1280, h = 720;
            std::sscanf(s.text.c_str(), "%*s %*lf %*lf %lf %lf %d %d", &x, &y, &w, &h);
            Screenshot::series("series", static_cast<int>(s.a), true, x, y, w, h);
            g_rest = s.b;           // its first number is not the seconds
        }
        else if (is(s, "stall"))
        {
            g_stall = s.a;
            g_stallEvery = s.b;
            g_sinceStall = s.b;
            g_rest = 0.2;
        }
        else if (is(s, "lose"))
        {
            MenuTour::lose();
        }
        else if (is(s, "ends"))     // [Render] AnimationEnds from here on
        {
            Config::render.animationEnds = s.a != 0.0;
        }
        else if (is(s, "idlers"))   // [Render] Idlers from here on: the same people with it and without
        {
            Config::render.idlers = s.a != 0.0;
        }
        else if (is(s, "quake"))    // quake N SECONDS: as the game's own event for it does, N from 1 to 100 (a meteor's is 30)
        {
            if (WorldState* world = WorldState::instance())
            {
                world->flags |= 0x80;
                world->quake = static_cast<float>(std::clamp(s.a, 1.0, 100.0)) / 3.0f;
            }
        }
        else if (is(s, "shake"))    // [Camera] Shake from here on
        {
            Config::camera.shake = s.a != 0.0;
        }
        else if (is(s, "hero"))     // hero 0 SECONDS: the hero is left out of the picture; hero 1 SECONDS: no more
        {
            WorldLight::alone(s.a == 0.0);
        }
        else if (is(s, "sky"))      // [Render] SkyShade from here on: the same spot with it and without
        {
            Config::render.skyShade = std::clamp(static_cast<int>(s.a), 0, 100);
        }
        else if (is(s, "beams"))    // [Render] Sunbeams from here on: the same room with them and without
        {
            Config::render.sunbeams = s.a != 0.0;
        }
        else if (is(s, "granny"))   // the window's thread asks Granny for the time, so often, while the frames go on: two threads at her door
        {
            Inject::call([](void* times)
            {
                static const auto s_time = reinterpret_cast<int(__stdcall*)(void*, void*)>(Patch::importTarget("granny.dll", "_GrannyGetCurrentTime@8"));
                uint8_t time[16] = {};
                for (uintptr_t i = reinterpret_cast<uintptr_t>(times); s_time && i; --i)
                {
                    s_time(nullptr, time);
                }
                LOG("Tour: Granny was asked {} times by the window's thread", reinterpret_cast<uintptr_t>(times));
            }, reinterpret_cast<void*>(static_cast<uintptr_t>(s.a)));
            g_rest = s.b;
        }
        else if (is(s, "look"))     // [Debug] Look from here on: what the light reads, in place of the picture (0: the picture again)
        {
            Config::debug.look = std::clamp(static_cast<int>(s.a), 0, 20);
        }
        else if (is(s, "night"))    // [Render] Night from here on
        {
            Config::render.night = std::clamp(static_cast<int>(s.a), 0, 100);
        }
        else if (is(s, "lamps"))    // [Render] Lamps from here on
        {
            Config::render.lamps = std::clamp(static_cast<int>(s.a), 0, 100);
        }
        else if (is(s, "figurelight"))      // [Render] FigureLight from here on
        {
            Config::render.figureLight = std::clamp(static_cast<int>(s.a), 0, 100);
        }
        else if (is(s, "rain"))     // [Debug] Rain from here on: 0 to 100; -1: the game's own
        {
            Config::debug.rain = std::clamp(static_cast<int>(s.a), -1, 100);
        }
        else if (!is(s, "wait"))
        {
            LOG("Guide: {} is nothing it knows", g_number);
            g_rest = 0.0;
        }
        if (done)
        {
            g_at = At::Resting;
            g_time = 0.0;
        }
        return true;
    }
    if (g_at == At::Resting && g_time > g_rest)
    {
        const bool films = recording();         // a picture more would hold the film up
        if (dxDriver7* driver = *Addr::g_pDxDriver; driver && !films)
        {
            driver->captureFramesTaken = 0;
            driver->captureFramesLeft = 1;
        }
        g_at = At::Picturing;
        g_time = films ? 1.0 : 0.0;
    }
    else if (g_at == At::Picturing && g_time > 0.5)
    {
        double column = 0.0, row = 0.0;
        tile(column, row);
        LOG("Guide: {} done: {}; at {:.1f} {:.1f}, zoom {:.2f}{}", g_number, s.text, column, row, zoom, g_jumped ? ", taken elsewhere" : "");
        g_steps.pop_front();
        g_at = At::Free;
    }
    return true;
}
