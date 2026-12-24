#pragma once
#include <string>

// Ancaria's options page ([UI] OptionsPage), in place of what the game writes on its own: the game's settings that still mean something and
// the remaster's beside them (the light, the snow, the screen), drawn at the screen's resolution over the living page (menu_pages.h) with the
// interface's own frames, buttons and font. OptionsScreen (controller/options_screen.cpp) opens it when the game opens its options window, and
// hands the game's settings back to that window, whose OK button saves and applies them as always.
namespace OptionsPage
{
    struct Slider
    {
        int value = 0;
        int max = 0;    // 0: no slider
    };

    // The game's settings, as the controls of its options window hold them.
    struct Game
    {
        Slider sfx, voice, music, mapAlpha;
        int detail = 0, pickupAuto = 0, soundQuality = 0;
        bool netSlow = false;
        bool pickupAnim = false, autoTrack = false, violence = false, sound = false, exploreMap = false;
        bool autosave = false, fsaa = false;
        bool violenceShown = false;
        bool qualityShown[3] = {true, true, true};
    };

    // Their names, the game's own words.
    struct Labels
    {
        std::string volume, sfx, speech, music;
        std::string soundOptions, sound, quality, qualityLow, qualityMid, qualityHigh;
        std::string graphics, detail, low, medium, high, mapAlpha;
        std::string collectTitle, anim, collect, gold, uniques, everything;
        std::string other, follow, autosave, explore, fsaa, violence;
        std::string multiplayer, dataFlow, fast, slow;
        std::string ok, cancel;
    };

    // The setting is on, the page's pictures are there and this renderer can show it.
    bool available();
    // Reads the remaster's settings as they are now; `language`: the game's code for its language ("IT").
    void open(const std::string& language);
    enum class Answer { None, Accept, Cancel };
    // One frame of it (Overlay: between ImGui::NewFrame and Render, on the presenting thread).
    Answer draw(Game& game, const Labels& labels);
    // Accepted: the remaster's settings take effect, now where they can, and go into SacredBild.ini.
    void apply();
}
