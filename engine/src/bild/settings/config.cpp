#include "config.h"
#include "config/camera.h"
#include "controller/keys.h"
#include "config/controller.h"
#include "config/ddraw.h"
#include "config/debug.h"
#include "config/display.h"
#include "config/launcher.h"
#include "config/game.h"
#include "config/input.h"
#include "config/net.h"
#include "config/render.h"
#include "config/screenshot.h"
#include "config/sound.h"
#include "config/ui.h"
#include "instance.h"
#include "log.h"
#include "render/filter.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    std::wstring g_iniPath;

    int readInt(const std::wstring& ini, const wchar_t* section, const wchar_t* key, int def)
    {
        return static_cast<int>(GetPrivateProfileIntW(section, key, def, ini.c_str()));
    }

    std::wstring readString(const std::wstring& ini, const wchar_t* section, const wchar_t* key, const std::wstring& def)
    {
        wchar_t buf[1024] = {};
        GetPrivateProfileStringW(section, key, def.c_str(), buf, static_cast<DWORD>(std::size(buf)), ini.c_str());
        return buf;
    }

    // 1/0, true/false, yes/no, on/off.
    bool readBool(const std::wstring& ini, const wchar_t* section, const wchar_t* key, bool def)
    {
        wchar_t buf[16] = {};
        GetPrivateProfileStringW(section, key, L"", buf, static_cast<DWORD>(std::size(buf)), ini.c_str());
        for (const wchar_t* yes : {L"1", L"true", L"yes", L"on"})
        {
            if (_wcsicmp(buf, yes) == 0)
            {
                return true;
            }
        }
        for (const wchar_t* no : {L"0", L"false", L"no", L"off"})
        {
            if (_wcsicmp(buf, no) == 0)
            {
                return false;
            }
        }
        return def;
    }

    // "X,Y", each clamped to 0..4096.
    void readPosition(const std::wstring& ini, const wchar_t* key, Config::Ui::Position& pos)
    {
        const std::wstring value = readString(ini, L"UI.Layout", key, L"");
        int x = 0, y = 0;
        if (swscanf_s(value.c_str(), L"%d , %d", &x, &y) == 2)
        {
            pos = {std::clamp(x, 0, 4096), std::clamp(y, 0, 4096)};
        }
    }

    std::string ascii(const std::wstring& s)
    {
        std::string out;
        for (wchar_t c : s)
        {
            out += c < 0x80 ? static_cast<char>(c) : '?';
        }
        return out;
    }
}

namespace
{
    std::wstring commandLineValue(const wchar_t* prefix)
    {
        const size_t n = wcslen(prefix);
        const wchar_t* p = GetCommandLineW();
        std::wstring found;
        while (p && *p)
        {
            while (*p == L' ' || *p == L'	')
            {
                ++p;
            }
            std::wstring arg;
            for (bool quoted = false; *p && (quoted || (*p != L' ' && *p != L'	')); ++p)
            {
                if (*p == L'"')
                {
                    quoted = !quoted;
                }
                else
                {
                    arg.push_back(*p);
                }
            }
            if (_wcsnicmp(arg.c_str(), prefix, n) == 0)
            {
                found = arg.substr(n);
            }
        }
        return found;
    }

    // Automation runs (-gear-auto) open a normal 1600x900 window whatever SacredBild.ini says, so they neither look
    // like fullscreen nor cover the player's screen: -gear-window=WxH[+X+Y] (SACREDGEAR_WINDOW) changes it
    // (at least 1024x768, the smallest canvas the UI layout works with).
    void applyAutomationWindow()
    {
        std::wstring spec = commandLineValue(L"-gear-window=");
        // A manual instance (-gear-instance without -gear-auto) keeps its ini window unless -gear-window is given.
        if (!Instance::automation() && !(Instance::active() && !spec.empty()))
        {
            return;
        }
        if (spec.empty())
        {
            wchar_t env[128] = {};
            const DWORD n = GetEnvironmentVariableW(L"SACREDGEAR_WINDOW", env, static_cast<DWORD>(std::size(env)));
            if (n && n < std::size(env))
            {
                spec.assign(env, n);
            }
        }
        // For presentation tests only: the ini's Fullscreen applies in an automation run (SACREDBILD_AUTO_FULLSCREEN set).
        if (GetEnvironmentVariableW(L"SACREDBILD_AUTO_FULLSCREEN", nullptr, 0) != 0)
        {
            Config::display.automationWindow = true;    // the main window is found by the automation run's return address
            return;
        }
        int w = 1600;
        int h = 900;
        int x = 0;
        int y = 0;
        const int fields = swscanf_s(spec.c_str(), L"%dx%d%d%d", &w, &h, &x, &y);
        if (fields < 2 || w < 1 || h < 1)
        {
            w = 1600;
            h = 900;
        }
        Config::display.width = std::min(w, 16384);
        Config::display.height = std::min(h, 16384);
        Config::display.frame = Config::Display::Frame::Always;
        Config::display.automationWindow = true;
        Config::display.hasPosition = fields >= 4;
        Config::display.x = x;
        Config::display.y = y;
    }
}

const std::wstring& ConfigFile::path()
{
    return g_iniPath;
}

void ConfigFile::load(const std::wstring& gameDir)
{
    const std::wstring ini = gameDir + L"\\SacredBild.ini";
    g_iniPath = ini;
    Config::launcher.settingsWindow = !readBool(ini, L"Launcher", L"HideSettingsWindow", false);
    {
        const std::wstring backend = readString(ini, L"DDraw", L"Backend", L"d3d9");
        Config::ddraw.nvrhi = _wcsicmp(backend.c_str(), L"nvrhi") == 0;
        Config::ddraw.d3d9 = !Config::ddraw.nvrhi && _wcsicmp(backend.c_str(), L"chain") != 0;
        Config::ddraw.vulkan = _wcsicmp(readString(ini, L"Render", L"Api", L"d3d12").c_str(), L"vulkan") == 0;
        Config::ddraw.careful = std::clamp(std::max(readInt(ini, L"DDraw", L"Careful", 0), readBool(ini, L"DDraw", L"Careful", false) ? 1 : 0), 0, 2);
        Config::ddraw.uploadsOnCard = std::clamp(readInt(ini, L"DDraw", L"UploadsOnCard", Config::ddraw.uploadsOnCard), -1, 1);
        Config::ddraw.indirect = std::clamp(readInt(ini, L"DDraw", L"Indirect", Config::ddraw.indirect), -1, 1);
        Config::debug.rhiValidation = std::max(readInt(ini, L"Debug", L"RhiValidation", 0), readBool(ini, L"Debug", L"RhiValidation", false) ? 1 : 0);
        Config::debug.rhiDred = readBool(ini, L"Debug", L"RhiDred", false);
    }
    Config::ddraw.chain = readString(ini, L"DDraw", L"Chain", Config::ddraw.chain);
    Config::ddraw.d3d9Path = readString(ini, L"DDraw", L"D3D9", L"");
    Config::ddraw.mediaFoundation = Config::ddraw.own() || readBool(ini, L"DDraw", L"MediaFoundation", Config::ddraw.mediaFoundation);
    Config::display.width = readInt(ini, L"Display", L"Width", Config::display.width);
    Config::display.height = readInt(ini, L"Display", L"Height", Config::display.height);
    Config::display.monitor = readString(ini, L"Display", L"Monitor", Config::display.monitor);
    const std::wstring borderless = readString(ini, L"Display", L"Borderless", L"auto");
    Config::display.frame = _wcsicmp(borderless.c_str(), L"auto") == 0 ? Config::Display::Frame::Auto
        : readBool(ini, L"Display", L"Borderless", true)      ? Config::Display::Frame::Never
                                                               : Config::Display::Frame::Always;
    {
        const std::wstring fullscreen = readString(ini, L"Display", L"Fullscreen", L"0");
        Config::display.fullscreen = _wcsicmp(fullscreen.c_str(), L"1") == 0 || _wcsicmp(fullscreen.c_str(), L"fit") == 0 ? Config::Display::Fullscreen::Fit
            : _wcsicmp(fullscreen.c_str(), L"2") == 0 || _wcsicmp(fullscreen.c_str(), L"stretch") == 0 ? Config::Display::Fullscreen::Stretch
            : _wcsicmp(fullscreen.c_str(), L"3") == 0 || _wcsicmp(fullscreen.c_str(), L"exclusive") == 0 ? Config::Display::Fullscreen::Exclusive
                                                                                                      : Config::Display::Fullscreen::Off;
    }
    applyAutomationWindow();
    if (Config::display.automationWindow && GetEnvironmentVariableW(L"SACREDBILD_AUTO_FULLSCREEN", nullptr, 0) == 0)
    {
        Config::display.fullscreen = Config::Display::Fullscreen::Off;
    }
    Config::display.resizable = !Config::display.automationWindow && readBool(ini, L"Display", L"Resizable", true);
    Config::display.clipCursor = readInt(ini, L"Display", L"ClipCursor", Config::display.clipCursor) != 0;
    Config::display.fpsLimit = readInt(ini, L"Display", L"FpsLimit", Config::display.fpsLimit);
    Config::display.fpsLimitMenu = readInt(ini, L"Display", L"FpsLimitMenu", Config::display.fpsLimitMenu);
    Config::display.fpsLimitInactive = readInt(ini, L"Display", L"FpsLimitInactive", Config::display.fpsLimitInactive);
    Config::display.pauseInactive = readInt(ini, L"Display", L"PauseInactive", Config::display.pauseInactive) != 0;
    Config::display.vsync = readInt(ini, L"Display", L"VSync", Config::display.vsync) != 0;
    Config::display.hdr = readInt(ini, L"Display", L"Hdr", Config::display.hdr) != 0;
    Config::display.hdrWhite = readInt(ini, L"Display", L"HdrWhite", Config::display.hdrWhite);
    Config::display.hdrPeak = readInt(ini, L"Display", L"HdrPeak", Config::display.hdrPeak);
    Config::display.maxFrameLatency = readInt(ini, L"Display", L"MaxFrameLatency", Config::display.maxFrameLatency);
    Config::ui.scale = static_cast<float>(_wtof(readString(ini, L"UI", L"Scale", L"0").c_str()));
    // Automation runs only: -gear-ui-scale=N overrides [UI] Scale (self tests at a fixed scale, the ini untouched).
    if (Instance::automation())
    {
        const std::wstring scale = commandLineValue(L"-gear-ui-scale=");
        if (!scale.empty())
        {
            Config::ui.scale = static_cast<float>(_wtof(scale.c_str()));
        }
    }
    Config::ui.scaleMenus = _wcsicmp(readString(ini, L"UI", L"ScaleMode", L"InGame").c_str(), L"Full") == 0;
    Config::ui.linearFilter = readInt(ini, L"UI", L"LinearFilter", Config::ui.linearFilter) != 0;
    Config::ui.nativeFonts = readInt(ini, L"UI", L"NativeFonts", Config::ui.nativeFonts) != 0;
    Config::ui.startPage = readInt(ini, L"UI", L"StartPage", Config::ui.startPage) != 0;
    Config::ui.menuPages = readInt(ini, L"UI", L"MenuPages", Config::ui.menuPages) != 0;
    Config::ui.worldMap = readInt(ini, L"UI", L"WorldMap", Config::ui.worldMap) != 0;
    Config::ui.lasting = readInt(ini, L"UI", L"Lasting", Config::ui.lasting) != 0;
    Config::ui.quests = std::clamp(readInt(ini, L"UI", L"Quests", Config::ui.quests), -1, 2);
    Config::ui.questsFolded = readInt(ini, L"UI", L"QuestsFolded", Config::ui.questsFolded) != 0;
    Config::ui.smallMap = std::clamp(readInt(ini, L"UI", L"SmallMap", Config::ui.smallMap), -1, 2);
    Config::ui.arrange = std::clamp(readInt(ini, L"UI", L"Arrange", Config::ui.arrange), -1, 2);
    Config::ui.smallMapStep = std::clamp(readInt(ini, L"UI", L"SmallMapStep", Config::ui.smallMapStep), 0, 4);
    Config::ui.bestiary = std::clamp(readInt(ini, L"UI", L"Bestiary", Config::ui.bestiary), -1, 2);
    Config::ui.mapInk = readInt(ini, L"UI", L"MapInk", Config::ui.mapInk) != 0;
    Config::ui.panels = readInt(ini, L"UI", L"Panels", Config::ui.panels) != 0;
    Config::ui.oldCards = readInt(ini, L"UI", L"OldCards", Config::ui.oldCards) != 0;
    Config::ui.voices = readInt(ini, L"UI", L"Voices", Config::ui.voices) != 0;
    Config::ui.optionsPage = readInt(ini, L"UI", L"OptionsPage", Config::ui.optionsPage) != 0;
    Config::ui.savesPage = readInt(ini, L"UI", L"SavesPage", Config::ui.savesPage) != 0;
    Config::ui.heroesPage = std::clamp(readInt(ini, L"UI", L"HeroesPage", Config::ui.heroesPage), -1, 2);
    Config::ui.films = readInt(ini, L"UI", L"Films", Config::ui.films) != 0;
    Config::ui.openingLogos = readInt(ini, L"UI", L"OpeningLogos", Config::ui.openingLogos) != 0;
    Config::ui.hardwareCursor = readInt(ini, L"UI", L"HardwareCursor", Config::ui.hardwareCursor) != 0;
    Config::ui.anchor = readInt(ini, L"UI", L"Anchor", Config::ui.anchor) != 0;
    Config::ui.labelScale = static_cast<float>(_wtof(readString(ini, L"UI", L"LabelScale", L"0").c_str()));
    Config::ui.labelBand = std::clamp(readInt(ini, L"UI", L"LabelBand", Config::ui.labelBand), 0, 100);
    Config::ui.labelShadow = std::clamp(readInt(ini, L"UI", L"LabelShadow", Config::ui.labelShadow), 0, 100);
    readPosition(ini, L"Taskbar", Config::ui.taskbar);
    readPosition(ini, L"Chat", Config::ui.chat);
    readPosition(ini, L"Inventory", Config::ui.inventory);
    readPosition(ini, L"Equipment", Config::ui.equipment);
    readPosition(ini, L"Stats", Config::ui.stats);
    readPosition(ini, L"Minimap", Config::ui.minimap);
    readPosition(ini, L"Portraits", Config::ui.portraits);
    readPosition(ini, L"Shops", Config::ui.shops);
    {
        Config::Camera& camera = Config::camera;
        const std::wstring zoom = readString(ini, L"Camera", L"Zoom", L"Smooth");
        camera.zoom = _wcsicmp(zoom.c_str(), L"Original") == 0 ? Config::Camera::Zoom::Original
            : _wcsicmp(zoom.c_str(), L"Steps") == 0            ? Config::Camera::Zoom::Steps
                                                                : Config::Camera::Zoom::Smooth;
        camera.zoomMin = std::clamp(static_cast<float>(_wtof(readString(ini, L"Camera", L"ZoomMin", L"0.5").c_str())), 0.2f, 1.0f);
        camera.zoomMax = std::clamp(static_cast<float>(_wtof(readString(ini, L"Camera", L"ZoomMax", L"2").c_str())), 1.0f, 2.5f);
        camera.zoomSpeed = std::clamp(readInt(ini, L"Camera", L"ZoomSpeed", camera.zoomSpeed), 10, 1000);
        camera.zoomWheel = readBool(ini, L"Camera", L"ZoomWheel", camera.zoomWheel);
        camera.shake = readBool(ini, L"Camera", L"Shake", camera.shake);
        camera.originalScale = std::clamp(static_cast<float>(_wtof(readString(ini, L"Camera", L"OriginalScale", L"0").c_str())), 0.0f, 1.0f);
        if (Instance::automation())
        {
            const std::wstring start = commandLineValue(L"-gear-zoom=");
            camera.startZoom = start.empty() ? 0.0f : std::clamp(static_cast<float>(_wtof(start.c_str())), 0.2f, 2.5f);
        }
        std::vector<float> steps;
        const std::wstring list = readString(ini, L"Camera", L"ZoomSteps", L"0.5, 0.75, 1, 1.5, 2");
        for (size_t at = 0; at < list.size();)
        {
            wchar_t* end = nullptr;
            const double value = wcstod(list.c_str() + at, &end);
            const size_t next = static_cast<size_t>(end - list.c_str());
            if (next == at)
            {
                ++at;   // a separator
                continue;
            }
            at = next;
            if (value >= 0.2 && value <= 2.5)
            {
                steps.push_back(static_cast<float>(value));
            }
        }
        if (steps.empty())
        {
            steps = camera.steps;
        }
        std::ranges::sort(steps);
        camera.steps = std::move(steps);
    }
    Config::render.textureBudgetMB = std::clamp(readInt(ini, L"Render", L"TextureBudgetMB", Config::render.textureBudgetMB), 0, 2048);     // the game counts it in bytes, 32 bits: 4096 would be 0
    Config::render.batch = readInt(ini, L"Render", L"Batch", Config::render.batch) != 0;
    Config::render.batchNoClip = readInt(ini, L"Render", L"BatchNoClip", Config::render.batchNoClip) != 0;
    Config::render.batchVertexBuffer = readInt(ini, L"Render", L"BatchVertexBuffer", Config::render.batchVertexBuffer) != 0;
    Config::render.batchModels = readInt(ini, L"Render", L"BatchModels", Config::render.batchModels) != 0;
    Config::render.batchGround = readInt(ini, L"Render", L"BatchGround", Config::render.batchGround) != 0;
    Config::render.batchSprites = readInt(ini, L"Render", L"BatchSprites", Config::render.batchSprites) != 0;
    Config::render.groundMesh = readInt(ini, L"Render", L"GroundMesh", Config::render.groundMesh) != 0;
    Config::render.takeOverStatics = readInt(ini, L"Render", L"TakeOverStatics", Config::render.takeOverStatics) != 0;
    Config::render.gearGfx = readInt(ini, L"Render", L"GearGfx", Config::render.gearGfx) != 0;
    Config::render.batchParticles = readInt(ini, L"Render", L"BatchParticles", Config::render.batchParticles) != 0;
    Config::render.mergeDraws = readInt(ini, L"Render", L"MergeDraws", Config::render.mergeDraws) != 0;
    Config::render.batchSkinned = readInt(ini, L"Render", L"BatchSkinned", Config::render.batchSkinned) != 0;
    Config::render.luce = readInt(ini, L"Render", L"Luce", Config::render.luce) != 0;
    Config::render.luceAuto = std::clamp(readInt(ini, L"Render", L"LuceAuto", Config::render.luceAuto), 0, 2);
    Config::render.luceLighter = readBool(ini, L"Render", L"LuceLighter", Config::render.luceLighter);
    Config::render.luceSize = std::clamp(readInt(ini, L"Render", L"LuceSize", Config::render.luceSize), 50, 100);
    Config::render.luceKey = std::clamp(readInt(ini, L"Render", L"LuceKey", Config::render.luceKey), 0, 255);
    Config::render.snow = std::clamp(readInt(ini, L"Render", L"Snow", Config::render.snow), 0, 2);
    Config::render.wind = readInt(ini, L"Render", L"Wind", Config::render.wind) != 0;
    Config::render.footprints = readInt(ini, L"Render", L"Footprints", Config::render.footprints) != 0;
    Config::render.smoke = readInt(ini, L"Render", L"Smoke", Config::render.smoke) != 0;
    Config::render.dust = readInt(ini, L"Render", L"Dust", Config::render.dust) != 0;
    Config::render.wildlife = readInt(ini, L"Render", L"Wildlife", Config::render.wildlife) != 0;
    Config::render.brush = readInt(ini, L"Render", L"Brush", Config::render.brush) != 0;
    Config::render.sunbeams = readInt(ini, L"Render", L"Sunbeams", Config::render.sunbeams) != 0;
    Config::render.leaves = readInt(ini, L"Render", L"Leaves", Config::render.leaves) != 0;
    Config::render.weather = readInt(ini, L"Render", L"Weather", Config::render.weather) != 0;
    Config::render.storms = readInt(ini, L"Render", L"Storms", Config::render.storms) != 0;
    Config::render.rainSound = readInt(ini, L"Render", L"RainSound", Config::render.rainSound) != 0;
    Config::render.mountSounds = readInt(ini, L"Render", L"MountSounds", Config::render.mountSounds) != 0;
    Config::render.mountSaddle = readInt(ini, L"Render", L"MountSaddle", Config::render.mountSaddle) != 0;
    Config::render.idlers = readInt(ini, L"Render", L"Idlers", Config::render.idlers) != 0;
    Config::render.eyes = readInt(ini, L"Render", L"Eyes", Config::render.eyes) != 0;
    Config::render.variety = readInt(ini, L"Render", L"Variety", Config::render.variety) != 0;
    Config::render.crowd = std::clamp(readInt(ini, L"Render", L"Crowd", Config::render.crowd), -1, 2);
    Config::render.caravan = std::clamp(readInt(ini, L"Render", L"Caravan", Config::render.caravan), -1, 2);
    Config::render.returns = std::clamp(readInt(ini, L"Render", L"Returns", Config::render.returns), -1, 2);
    Config::render.invasions = std::clamp(readInt(ini, L"Render", L"Invasions", Config::render.invasions), -1, 2);
    Config::render.arena = std::clamp(readInt(ini, L"Render", L"Arena", Config::render.arena), -1, 2);
    Config::render.guards = std::clamp(readInt(ini, L"Render", L"Guards", Config::render.guards), -1, 2);
    Config::render.doors = std::clamp(readInt(ini, L"Render", L"Doors", Config::render.doors), -1, 2);
    Config::render.treasures = std::clamp(readInt(ini, L"Render", L"Treasures", Config::render.treasures), -1, 2);
    Config::render.fishing = std::clamp(readInt(ini, L"Render", L"Fishing", Config::render.fishing), -1, 2);
    Config::render.steeds = std::clamp(readInt(ini, L"Render", L"Steeds", Config::render.steeds), -1, 2);
    Config::render.songs = std::clamp(readInt(ini, L"Render", L"Songs", Config::render.songs), -1, 2);
    Config::render.aura = readInt(ini, L"Render", L"Aura", Config::render.aura) != 0;
    Config::render.spellColors = readInt(ini, L"Render", L"SpellColors", Config::render.spellColors) != 0;
    Config::render.sharpness = std::clamp(readInt(ini, L"Render", L"Sharpness", Config::render.sharpness), 0, 100);
    Config::render.groundSharpness = std::clamp(readInt(ini, L"Render", L"GroundSharpness", Config::render.groundSharpness), 0, 100);
    Config::render.bounce = std::clamp(readInt(ini, L"Render", L"Bounce", Config::render.bounce), 0, 200);
    Config::render.skyShade = std::clamp(readInt(ini, L"Render", L"SkyShade", Config::render.skyShade), 0, 100);
    Config::render.figureShadows = readInt(ini, L"Render", L"FigureShadows", Config::render.figureShadows) != 0;
    Config::render.figureLight = std::clamp(readInt(ini, L"Render", L"FigureLight", Config::render.figureLight), 0, 100);
    Config::render.blades = readInt(ini, L"Render", L"Blades", Config::render.blades) != 0;
    Config::render.trails = readInt(ini, L"Render", L"Trails", Config::render.trails) != 0;
    Config::render.dayColours = std::clamp(readInt(ini, L"Render", L"DayColours", Config::render.dayColours), 0, 100);
    Config::render.heroLight = readInt(ini, L"Render", L"HeroLight", Config::render.heroLight) != 0;
    Config::render.night = std::clamp(readInt(ini, L"Render", L"Night", Config::render.night), 0, 100);
    Config::render.lamps = std::clamp(readInt(ini, L"Render", L"Lamps", Config::render.lamps), 0, 100);
    Config::render.smoothWalk = readInt(ini, L"Render", L"SmoothWalk", Config::render.smoothWalk) != 0;
    Config::render.groundHeights = readInt(ini, L"Render", L"GroundHeights", Config::render.groundHeights) != 0;
    Config::render.groundGloss = readInt(ini, L"Render", L"GroundGloss", Config::render.groundGloss) != 0;
    Config::render.smoothPictures = readInt(ini, L"Render", L"SmoothPictures", Config::render.smoothPictures) != 0;
    Config::render.treesOnSlopes = readInt(ini, L"Render", L"TreesOnSlopes", Config::render.treesOnSlopes) != 0;
    Config::render.smoothFlights = readInt(ini, L"Render", L"SmoothFlights", Config::render.smoothFlights) != 0;
    Config::render.figures = std::clamp(readInt(ini, L"Render", L"Figures", Config::render.figures), 0, 200);
    // The held pieces' depth bands use the vertex constants the light needs.
    Config::render.instanceSkinned = readInt(ini, L"Render", L"InstanceSkinned", Config::render.instanceSkinned) != 0 && !Config::render.luce;
    Config::render.bindless = readInt(ini, L"Render", L"Bindless", Config::render.bindless) != 0;
    Config::render.textureStreaming = readInt(ini, L"Render", L"TextureStreaming", Config::render.textureStreaming) != 0;
    Config::render.pipelineCache = readInt(ini, L"Render", L"PipelineCache", Config::render.pipelineCache) != 0;
    Config::render.placedResources = readInt(ini, L"Render", L"PlacedResources", Config::render.placedResources) != 0;
    Config::render.directUpload = std::clamp(readInt(ini, L"Render", L"DirectUpload", Config::render.directUpload), 0, 2);
    Config::render.vulkanUploadLocal = std::clamp(readInt(ini, L"Render", L"VulkanUploadLocal", Config::render.vulkanUploadLocal), 0, 2);
    Config::render.vkPresentPacing = readInt(ini, L"Render", L"VkPresentPacing", Config::render.vkPresentPacing) != 0;
    Config::render.vkLowLatency = readInt(ini, L"Render", L"VkLowLatency", Config::render.vkLowLatency) != 0;
    Config::render.vkPresentMode = std::clamp(readInt(ini, L"Render", L"VkPresentMode", Config::render.vkPresentMode), 0, 3);
    Config::render.vkSwapchainMaintenance = readInt(ini, L"Render", L"VkSwapchainMaintenance", Config::render.vkSwapchainMaintenance) != 0;
    Config::render.vkFullScreenExclusive = readInt(ini, L"Render", L"VkFullScreenExclusive", Config::render.vkFullScreenExclusive) != 0;
    Config::render.directPresent = readInt(ini, L"Render", L"DirectPresent", Config::render.directPresent) != 0;
    Config::render.asyncRecording = readInt(ini, L"Render", L"AsyncRecording", Config::render.asyncRecording) != 0;
    Config::render.spriteFilter = readInt(ini, L"Render", L"SpriteFilter", Config::render.spriteFilter) != 0;
    Config::render.trimSprites = readInt(ini, L"Render", L"TrimSprites", Config::render.trimSprites) != 0;
    Config::render.groundBindless = readInt(ini, L"Render", L"GroundBindless", Config::render.groundBindless) != 0;
    Config::render.groundOnePass = readInt(ini, L"Render", L"GroundOnePass", Config::render.groundOnePass) != 0;
    Config::render.groundArrays = readInt(ini, L"Render", L"GroundArrays", Config::render.groundArrays) != 0;
    Config::render.spriteMips = readInt(ini, L"Render", L"SpriteMips", Config::render.spriteMips) != 0;
    Config::render.spriteArrays = readInt(ini, L"Render", L"SpriteArrays", Config::render.spriteArrays) != 0;
    Config::render.modelMips = readInt(ini, L"Render", L"ModelMips", Config::render.modelMips) != 0;
    Config::render.groundMips = readInt(ini, L"Render", L"GroundMips", Config::render.groundMips) != 0;
    Config::render.groundCompression = readInt(ini, L"Render", L"GroundCompression", Config::render.groundCompression) != 0;
    Config::render.groundAnisotropy = std::clamp(readInt(ini, L"Render", L"GroundAnisotropy", Config::render.groundAnisotropy), 1, 16);
    {
        Config::render.worldScale = std::clamp(static_cast<float>(_wtof(readString(ini, L"Render", L"WorldScale", L"1").c_str())), 1.0f, 3.0f);
        const std::wstring smaa = readString(ini, L"Render", L"SMAA", L"Off");
        Config::render.smaa = _wcsicmp(smaa.c_str(), L"Low") == 0 ? 1
            : _wcsicmp(smaa.c_str(), L"Medium") == 0             ? 2
            : _wcsicmp(smaa.c_str(), L"High") == 0               ? 3
                                                                 : 0;
        Config::render.filter = Filter::of(readString(ini, L"Render", L"Filter", L"None").c_str());
        Config::render.filterStrength = std::clamp(readInt(ini, L"Render", L"FilterStrength", Config::render.filterStrength), 0, 100);
    }
    {
        const std::wstring filter = readString(ini, L"Render", L"TextureFilter", L"Point");
        Config::render.textureFilter = _wcsicmp(filter.c_str(), L"Sharp") == 0 ? 1 : _wcsicmp(filter.c_str(), L"Bilinear") == 0 ? 2 : 0;
    }
    Config::render.gpuSkinning = readInt(ini, L"Render", L"GpuSkinning", Config::render.gpuSkinning) != 0;
    Config::render.offscreenPoses = readInt(ini, L"Render", L"OffscreenPoses", Config::render.offscreenPoses);
    Config::render.asyncAnimation = readInt(ini, L"Render", L"AsyncAnimation", Config::render.asyncAnimation) != 0;
    Config::render.animationAhead = readInt(ini, L"Render", L"AnimationAhead", Config::render.animationAhead) != 0;
    Config::render.animationEnds = readInt(ini, L"Render", L"AnimationEnds", Config::render.animationEnds) != 0;
    Config::render.parallelPosing = readInt(ini, L"Render", L"ParallelPosing", Config::render.parallelPosing) != 0;
    Config::render.animationThreads = readInt(ini, L"Render", L"AnimationThreads", Config::render.animationThreads);
    Config::render.recordIndex = readInt(ini, L"Render", L"RecordIndex", Config::render.recordIndex) != 0;
    Config::render.soundLock = readInt(ini, L"Render", L"SoundLock", Config::render.soundLock) != 0;
    Config::render.fastMath = readInt(ini, L"Render", L"FastMath", Config::render.fastMath) != 0;
    Config::render.grannySimd = readInt(ini, L"Render", L"GrannySimd", Config::render.grannySimd) != 0;
    Config::render.fastInflate = readInt(ini, L"Render", L"FastInflate", Config::render.fastInflate) != 0;
    Config::render.readCache = readInt(ini, L"Render", L"ReadCache", Config::render.readCache) != 0;
    Config::render.warmFileCache = readInt(ini, L"Render", L"WarmFileCache", Config::render.warmFileCache) != 0;
    Config::render.atlas = readInt(ini, L"Render", L"Atlas", Config::render.atlas) != 0;
    Config::render.atlasPageSize = readInt(ini, L"Render", L"AtlasPageSize", Config::render.atlasPageSize);
    Config::render.atlasPages = readInt(ini, L"Render", L"AtlasPages", Config::render.atlasPages);
    Config::render.atlasMaxTextureSize = readInt(ini, L"Render", L"AtlasMaxTextureSize", Config::render.atlasMaxTextureSize);
    Config::screenshot.jpeg = _wcsicmp(readString(ini, L"Screenshot", L"Format", L"png").c_str(), L"jpg") == 0;
    Config::game.areaSectors = readInt(ini, L"Game", L"AreaSectors", Config::game.areaSectors) != 0;
    Config::game.language = ascii(readString(ini, L"Game", L"Language", L""));
    Keys::read(ini);
    Config::sound.echo = readInt(ini, L"Sound", L"Echo", Config::sound.echo) != 0;
    Config::sound.space = std::clamp(readInt(ini, L"Sound", L"Space", Config::sound.space), 0, 2);
    Config::game.autoSave = std::clamp(readInt(ini, L"Game", L"AutoSave", Config::game.autoSave), -1, 240);
    Config::game.arts = std::clamp(readInt(ini, L"Game", L"Arts", Config::game.arts), -1, 2);
    Config::game.balance = std::clamp(readInt(ini, L"Game", L"Balance", Config::game.balance), -1, 2);
    Config::game.hard = readBool(ini, L"Game", L"Hard", Config::game.hard);
    Config::game.chest = std::clamp(readInt(ini, L"Game", L"SharedChest", Config::game.chest), -1, 2);
    Config::net.relay = readInt(ini, L"Net", L"Relay", Config::net.relay) != 0;
    Config::net.port = readInt(ini, L"Net", L"Port", Config::net.port);
    Config::net.hosts = ascii(readString(ini, L"Net", L"Hosts", L""));
    Config::net.noDelay = readInt(ini, L"Net", L"NoDelay", Config::net.noDelay) != 0;
    Config::net.joinTimeout = readInt(ini, L"Net", L"JoinTimeout", Config::net.joinTimeout);
    Config::net.udp = readInt(ini, L"Net", L"Udp", Config::net.udp) != 0;
    Config::net.matchmaker = ascii(readString(ini, L"Net", L"Matchmaker", L""));
    Config::net.publish = readInt(ini, L"Net", L"Publish", Config::net.publish) != 0;
    Config::net.preferIpv6 = _wcsicmp(readString(ini, L"Net", L"Prefer", L"IPv6").c_str(), L"IPv4") != 0;
    Config::input.walk = std::clamp(readInt(ini, L"Input", L"Walk", Config::input.walk), 0, 2);
    Config::input.ready = std::clamp(readInt(ini, L"Input", L"Ready", Config::input.ready), -1, 2);
    Config::controller.enabled = readBool(ini, L"Controller", L"Enabled", Config::controller.enabled);
    Config::controller.deadzone = std::clamp(readInt(ini, L"Controller", L"Deadzone", Config::controller.deadzone), 0, 90);
    Config::controller.cursorSpeed = std::clamp(readInt(ini, L"Controller", L"CursorSpeed", Config::controller.cursorSpeed), 50, 5000);
    Config::controller.moveRadius = std::clamp(readInt(ini, L"Controller", L"MoveRadius", Config::controller.moveRadius), 40, 1000);
    Config::controller.aimRange = std::clamp(readInt(ini, L"Controller", L"AimRange", Config::controller.aimRange), 50, 3000);
    Config::controller.aimCone = std::clamp(readInt(ini, L"Controller", L"AimCone", Config::controller.aimCone), 10, 360);
    Config::controller.artClick = readBool(ini, L"Controller", L"ArtClick", Config::controller.artClick);
    Config::controller.walk = readBool(ini, L"Controller", L"Walk", Config::controller.walk);
    Config::controller.targetGlow = readBool(ini, L"Controller", L"TargetGlow", Config::controller.targetGlow);
    Config::controller.autoAim = readBool(ini, L"Controller", L"AutoAim", Config::controller.autoAim);
    Config::controller.keepLock = readBool(ini, L"Controller", L"KeepLock", Config::controller.keepLock);
    Config::controller.targetSwitchSensitivity = std::clamp(readInt(ini, L"Controller", L"TargetSwitchSensitivity",
        Config::controller.targetSwitchSensitivity), 1, 100);
    Config::controller.radial = readBool(ini, L"Controller", L"Radial", Config::controller.radial);
    Config::controller.prompts = readBool(ini, L"Controller", L"Prompts", Config::controller.prompts);
    Config::debug.d3dStats = readInt(ini, L"Debug", L"D3DStats", Config::debug.d3dStats) != 0;
    Config::debug.passes = readInt(ini, L"Debug", L"Passes", Config::debug.passes) != 0;
    Config::debug.profiler = readInt(ini, L"Debug", L"Profiler", Config::debug.profiler) != 0;
    Config::debug.profilerIntervalUs = readInt(ini, L"Debug", L"ProfilerIntervalUs", Config::debug.profilerIntervalUs);
    Config::debug.profilerWorldOnly = readInt(ini, L"Debug", L"ProfilerWorldOnly", Config::debug.profilerWorldOnly) != 0;
    Config::debug.uiTrace = readInt(ini, L"Debug", L"UiTrace", Config::debug.uiTrace) != 0;
    Config::debug.menuTour = readInt(ini, L"Debug", L"MenuTour", Config::debug.menuTour);
    Config::debug.tourLoad = readInt(ini, L"Debug", L"TourLoad", Config::debug.tourLoad);
    Config::debug.eat = readInt(ini, L"Debug", L"Eat", Config::debug.eat);
    Config::debug.eatAt = readInt(ini, L"Debug", L"EatAt", Config::debug.eatAt);
    Config::debug.silent = std::clamp(readInt(ini, L"Debug", L"Silent", Config::debug.silent), 0, 1000);
    Config::debug.recordSound = readInt(ini, L"Debug", L"RecordSound", Config::debug.recordSound);
    Config::debug.voices = std::clamp(static_cast<float>(_wtof(readString(ini, L"Debug", L"Voices", L"0").c_str())), 0.0f, 600.0f);
    Config::debug.voicesIn = readInt(ini, L"Debug", L"VoicesIn", Config::debug.voicesIn);
    Config::debug.sheets = readInt(ini, L"Debug", L"Sheets", Config::debug.sheets);
    Config::debug.known = readInt(ini, L"Debug", L"Known", Config::debug.known);
    Config::debug.fish = readInt(ini, L"Debug", L"Fish", Config::debug.fish);
    Config::debug.steeds = readInt(ini, L"Debug", L"Steeds", Config::debug.steeds);
    Config::debug.bags = readInt(ini, L"Debug", L"Bags", Config::debug.bags);
    Config::debug.chest = readInt(ini, L"Debug", L"Chest", Config::debug.chest);
    Config::debug.lightBlink = std::max(readInt(ini, L"Debug", L"LightBlink", Config::debug.lightBlink), 0);
    Config::debug.weatherRound = std::max(readInt(ini, L"Debug", L"WeatherRound", Config::debug.weatherRound), 0);
    Config::debug.fright = std::clamp(readInt(ini, L"Debug", L"Fright", Config::debug.fright), 0, 60);
    Config::debug.driverFalls = std::clamp(readInt(ini, L"Debug", L"DriverFalls", Config::debug.driverFalls), 0, 2);
    Config::debug.gentleStart = readInt(ini, L"Debug", L"GentleStart", Config::debug.gentleStart) != 0;
    Config::debug.groundTrouble = readInt(ini, L"Debug", L"GroundTrouble", Config::debug.groundTrouble);
    Config::debug.slow = std::clamp(readInt(ini, L"Debug", L"Slow", Config::debug.slow), 1, 1000);      // at 8000 the driver itself gave up
    Config::debug.lose = readInt(ini, L"Debug", L"Lose", Config::debug.lose);
    Config::debug.ringMb = std::clamp(readInt(ini, L"Debug", L"RingMb", Config::debug.ringMb), 1, 32);
    Config::debug.splitKb = std::clamp(readInt(ini, L"Debug", L"SplitKb", Config::debug.splitKb), 0, 1 << 20);
    Config::debug.splitCopies = std::clamp(readInt(ini, L"Debug", L"SplitCopies", Config::debug.splitCopies), 0, 1 << 20);
    Config::debug.memoryTrace = readInt(ini, L"Debug", L"MemoryTrace", Config::debug.memoryTrace);
    Config::debug.twice = readInt(ini, L"Debug", L"Twice", Config::debug.twice) != 0;
    Config::debug.frames = readInt(ini, L"Debug", L"Frames", Config::debug.frames);
    Config::debug.windows = readInt(ini, L"Debug", L"Windows", Config::debug.windows);
    Config::debug.pictures = readInt(ini, L"Debug", L"Pictures", Config::debug.pictures);
    Config::debug.zooms = readInt(ini, L"Debug", L"Zooms", Config::debug.zooms);
    Config::debug.closer = readInt(ini, L"Debug", L"Closer", Config::debug.closer);
    const std::wstring walk = readString(ini, L"Debug", L"Walk", L"");
    Config::debug.walk.clear();
    std::ranges::transform(walk, std::back_inserter(Config::debug.walk), [](wchar_t c) { return static_cast<char>(c); });
    const std::wstring clicks = readString(ini, L"Debug", L"TourClicks", L"");
    Config::debug.tourClicks.clear();
    std::ranges::transform(clicks, std::back_inserter(Config::debug.tourClicks), [](wchar_t c) { return static_cast<char>(c); });
    const std::wstring guide = readString(ini, L"Debug", L"Guide", L"");
    Config::debug.guide.clear();
    std::ranges::transform(guide, std::back_inserter(Config::debug.guide), [](wchar_t c) { return static_cast<char>(c); });
    Config::debug.ways = readInt(ini, L"Debug", L"Ways", Config::debug.ways);
    Config::debug.fakePad = std::clamp(readInt(ini, L"Debug", L"FakePad", Config::debug.fakePad), 0, 3);
    Config::debug.noPointer = readInt(ini, L"Debug", L"NoPointer", Config::debug.noPointer) != 0;
    Config::debug.rain = std::clamp(readInt(ini, L"Debug", L"Rain", Config::debug.rain), -1, 100);
    Config::debug.storm = std::max(readInt(ini, L"Debug", L"Storm", Config::debug.storm), 0);
    Config::debug.day = readInt(ini, L"Debug", L"Day", Config::debug.day);
    Config::debug.caravan = readInt(ini, L"Debug", L"Caravan", Config::debug.caravan);
    Config::debug.returns = static_cast<float>(_wtof(readString(ini, L"Debug", L"Returns", L"0").c_str()));
    Config::debug.invasion = readInt(ini, L"Debug", L"Invasion", Config::debug.invasion);
    Config::debug.choose = readInt(ini, L"Debug", L"Choose", Config::debug.choose) != 0;
    Config::debug.guardsTime = readInt(ini, L"Debug", L"GuardsTime", Config::debug.guardsTime);
    Config::debug.invasionWhole = readInt(ini, L"Debug", L"InvasionWhole", Config::debug.invasionWhole) != 0;
    Config::debug.invasionOrcs = readInt(ini, L"Debug", L"InvasionOrcs", Config::debug.invasionOrcs);
    Config::debug.invasionTime = readInt(ini, L"Debug", L"InvasionTime", Config::debug.invasionTime);
    Config::debug.arena = readInt(ini, L"Debug", L"Arena", Config::debug.arena);
    Config::debug.arenaTime = readInt(ini, L"Debug", L"ArenaTime", Config::debug.arenaTime);
    Config::debug.feet = readInt(ini, L"Debug", L"Feet", Config::debug.feet) != 0;
    Config::debug.arenaFalls = readInt(ini, L"Debug", L"ArenaFalls", Config::debug.arenaFalls);
    Config::debug.arenaHealth = std::clamp(readInt(ini, L"Debug", L"ArenaHealth", Config::debug.arenaHealth), 1, 1000);
    Config::debug.awake = readInt(ini, L"Debug", L"Awake", Config::debug.awake);
    Config::debug.look = readInt(ini, L"Debug", L"Look", Config::debug.look);
    Config::debug.grannyLock = readInt(ini, L"Debug", L"GrannyLock", Config::debug.grannyLock) != 0;
    Config::debug.hour = std::clamp(static_cast<float>(_wtof(readString(ini, L"Debug", L"Hour", L"-1").c_str())), -1.0f, 23.99f);
    Config::debug.hourRuns = std::clamp(static_cast<float>(_wtof(readString(ini, L"Debug", L"HourRuns", L"0").c_str())), 0.0f, 1000.0f);
    Config::debug.original = readInt(ini, L"Debug", L"Original", Config::debug.original) != 0;
    Config::debug.aura = std::clamp(readInt(ini, L"Debug", L"Aura", Config::debug.aura), 0, 15);
    if (Config::debug.original)
    {
        SetEnvironmentVariableW(L"ANCARIA_PACK", L"-");                     // no such file: the game's own sheets (ancaria_pack.cpp)
        Config::render.luce = Config::render.wind = Config::render.footprints = Config::render.smoke = Config::render.dust = false;
        Config::render.wildlife = Config::render.leaves = Config::render.sunbeams = Config::render.brush = Config::render.storms = Config::render.weather = Config::render.eyes = Config::render.variety = Config::render.mountSounds = Config::render.idlers = false;
        Config::render.snow = Config::render.sharpness = Config::render.smaa = Config::render.crowd = Config::render.filter = 0;
    }
    if (const std::wstring adapter = readString(ini, L"Debug", L"Adapter", L""); !adapter.empty())
    {
        SetEnvironmentVariableW(L"ANCARIA_ADAPTER", adapter.c_str());       // tests: the graphics card with this in its name (rhi_d3d12.cpp)
    }
    const std::wstring film = readString(ini, L"Debug", L"Film", L"");
    Config::debug.film.clear();
    std::ranges::transform(film, std::back_inserter(Config::debug.film), [](wchar_t c) { return static_cast<char>(c); });
    Config::debug.crashDump = readInt(ini, L"Debug", L"CrashDump", Config::debug.crashDump);
    Config::debug.movieFallback = readInt(ini, L"Debug", L"MovieFallback", Config::debug.movieFallback) != 0;
    Config::debug.filmBreak = readInt(ini, L"Debug", L"FilmBreak", Config::debug.filmBreak);
    Config::debug.skinCheck = readInt(ini, L"Debug", L"SkinCheck", Config::debug.skinCheck) != 0;
    Config::debug.animationCheck = readInt(ini, L"Debug", L"AnimationCheck", Config::debug.animationCheck) != 0;

    LOG("Config: HideSettingsWindow={} Backend={} D3D9='{}' MediaFoundation={} Width={} Height={} Borderless={} ClipCursor={} FpsLimit={} FpsLimitInactive={} VSync={} MaxFrameLatency={} UI.Scale={} UI.ScaleMode={} UI.LinearFilter={} UI.Anchor={} TextureBudgetMB={} Batch={} "
        "BatchNoClip={} BatchVertexBuffer={} BatchModels={} BatchGround={} BatchSprites={} GroundMesh={} GpuSkinning={} SMAA={} TextureFilter={} OffscreenPoses={} AsyncAnimation={} AnimationThreads={} RecordIndex={} SoundLock={} FastMath={} GrannySimd={} WarmFileCache={} Atlas={} ({} px, {} pages, textures <= {}) "
        "Screenshot.Format={} Net.Relay={} Net.Port={} Net.Hosts='{}' Net.NoDelay={} Net.JoinTimeout={} Net.Udp={} Net.Matchmaker='{}' Net.Publish={} Net.Prefer={} D3DStats={} Profiler={} ({} us) UiTrace={} CrashDump={} MovieFallback={} SkinCheck={} AnimationCheck={}",
        !Config::launcher.settingsWindow, Config::ddraw.nvrhi ? (Config::ddraw.vulkan ? "nvrhi (Vulkan)" : "nvrhi (Direct3D 12)") : Config::ddraw.d3d9 ? "d3d9" : "chain", ascii(Config::ddraw.d3d9Path), Config::ddraw.mediaFoundation, Config::display.width, Config::display.height,
        Config::display.frame == Config::Display::Frame::Auto ? "auto" : Config::display.frame == Config::Display::Frame::Never ? "1" : "0", Config::display.clipCursor, Config::display.fpsLimit, Config::display.fpsLimitInactive,
        Config::display.vsync, Config::display.maxFrameLatency, Config::ui.scale,
        Config::ui.scaleMenus ? "Full" : "InGame", Config::ui.linearFilter, Config::ui.anchor,
        Config::render.textureBudgetMB, Config::render.batch, Config::render.batchNoClip, Config::render.batchVertexBuffer,
        Config::render.batchModels, Config::render.batchGround, Config::render.batchSprites, Config::render.groundMesh, Config::render.gpuSkinning,
        std::array{"off", "low", "medium", "high"}[std::clamp(Config::render.smaa, 0, 3)], std::array{"point", "sharp", "bilinear"}[std::clamp(Config::render.textureFilter, 0, 2)], Config::render.offscreenPoses, Config::render.asyncAnimation, Config::render.animationThreads, Config::render.recordIndex, Config::render.soundLock, Config::render.fastMath, Config::render.grannySimd, Config::render.warmFileCache, Config::render.atlas, Config::render.atlasPageSize, Config::render.atlasPages,
        Config::render.atlasMaxTextureSize, Config::screenshot.jpeg ? "jpg" : "png", Config::net.relay, Config::net.port, Config::net.hosts, Config::net.noDelay, Config::net.joinTimeout, Config::net.udp, Config::net.matchmaker, Config::net.publish, Config::net.preferIpv6 ? "IPv6" : "IPv4", Config::debug.d3dStats, Config::debug.profiler, Config::debug.profilerIntervalUs, Config::debug.uiTrace, Config::debug.crashDump, Config::debug.movieFallback, Config::debug.skinCheck, Config::debug.animationCheck);
    LOG("Config: Controller Enabled={} Deadzone={} CursorSpeed={} MoveRadius={} AimRange={} AimCone={} ArtClick={} Walk={} Prompts={} AutoAim={} KeepLock={} TargetSwitchSensitivity={} Radial={}",
        Config::controller.enabled, Config::controller.deadzone, Config::controller.cursorSpeed, Config::controller.moveRadius,
        Config::controller.aimRange, Config::controller.aimCone, Config::controller.artClick, Config::controller.walk,
        Config::controller.prompts, Config::controller.autoAim,
        Config::controller.keepLock, Config::controller.targetSwitchSensitivity, Config::controller.radial);
    const auto pos = [](const Config::Ui::Position& p) { return Fmt::format("{},{}", p.x, p.y); };
    LOG("Config: UI.Layout Taskbar={} Chat={} Inventory={} Equipment={} Stats={} Minimap={} Portraits={} Shops={}",
        pos(Config::ui.taskbar), pos(Config::ui.chat), pos(Config::ui.inventory), pos(Config::ui.equipment),
        pos(Config::ui.stats), pos(Config::ui.minimap), pos(Config::ui.portraits), pos(Config::ui.shops));
}
