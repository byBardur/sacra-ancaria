#include "pch.h"
#include "render/tour_guide.h"
#include "controller/aim_assist.h"
#include "controller/controller.h"
#include "controller/gamepad.h"
#include "controller/inject.h"
#include "display/focus.h"
#include "display/resolution.h"
#include "display/zoom.h"
#include "overlay/overlay.h"
#include "game/movie.h"
#include "game/screenshot.h"
#include "game/script.h"
#include "render/menu_tour.h"
#include "render/world_light.h"
#include "render/world_map.h"
#include "sacred/object.h"
#include "sacred/render.h"
#include "settings/config/debug.h"
#include "settings/config/render.h"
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
            AimAssist::Target enemy;
            g_rest = 0.5;
            done = g_time > s.seconds || (g_time > 1.0 && g_time > g_sent + 1.0);
            if (!done && world && g_time > 0.4 * g_times && AimAssist::find(AimAssist::Kind::Enemy, 0.0f, 0.0f, 2000.0f, 90.0f, enemy))
            {
                g_sent = g_time;
                Controller::clickAt(static_cast<int>(std::lround(enemy.x)), static_cast<int>(std::lround(enemy.y)));
                ++g_times;
            }
        }
        else if (is(s, "click") || is(s, "right") || is(s, "double") || is(s, "over"))
        {
            const int x = static_cast<int>(s.a * Resolution::width()), y = static_cast<int>(s.b * Resolution::height());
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
        else if (is(s, "pad"))
        {
            // Its buttons by their names, more than one with a +; LUp, LDown, LLeft, LRight: the left stick.
            char names[32] = {};
            double rest = 1.0;
            std::sscanf(s.text.c_str(), "%*s %31s %lf", names, &rest);
            uint32_t buttons = 0;
            float x = 0.0f, y = 0.0f;
            for (char *next = nullptr, *name = strtok_s(names, "+", &next); name; name = strtok_s(nullptr, "+", &next))
            {
                buttons |= Gamepad::fromName(name);
                x += !_stricmp(name, "LRight") ? 1.0f : !_stricmp(name, "LLeft") ? -1.0f : 0.0f;
                y += !_stricmp(name, "LUp") ? 1.0f : !_stricmp(name, "LDown") ? -1.0f : 0.0f;
            }
            done = g_time > 0.15;
            Gamepad::pretend(done ? 0u : buttons, done ? 0.0f : x, done ? 0.0f : y);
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
        else if (is(s, "wheel"))
        {
            for (int i = 0; i < std::abs(static_cast<int>(s.a)); ++i)
            {
                const int notch = s.a > 0.0 ? 120 : -120;
                if (!WorldMap::wheel(notch))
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
            double x = 0.5, y = 0.5;
            std::sscanf(s.text.c_str(), "%*s %*lf %*lf %lf %lf", &x, &y);
            Screenshot::series("series", static_cast<int>(s.a), true, x, y);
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
        else if (is(s, "rain"))     // [Debug] Rain from here on: 0 to 100; -1: the game's own
        {
            Config::debug.rain = std::clamp(static_cast<int>(s.a), -1, 100);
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
        if (dxDriver7* driver = *Addr::g_pDxDriver)
        {
            driver->captureFramesTaken = 0;
            driver->captureFramesLeft = 1;
        }
        g_at = At::Picturing;
        g_time = 0.0;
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
