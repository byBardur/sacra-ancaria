#pragma once
#include <cstdint>
#include <string>

// [UI] SavesPage: the game's savegame window, which shows the quicksave and three more, as one page at the screen's resolution over the living page
// (menu_pages.h), with the interface's own pieces (page_kit.h): the heroes on the left with how many savegames each has, eight savegames at a time on the
// right, the newest first, each with its picture, its name, its hero and his level, and when it was. Loading in the menus; saving and loading in the game.
// Drawn on the presenting thread; what the player asks for is done by controller/saves_screen.
namespace SavesPage
{
    struct Answer
    {
        enum What { None, Back, Load, Save, Erase } what = None;
        uint32_t number = 0;            // GAMEnn.PAK; of Save: the one it takes the place of, 0: none, the others stay
        std::string name;               // to save it by, in the letters of the game (Savegames::codePage)
        std::string shown;              // the same in UTF-8
    };

    // The page can be shown: [UI] SavesPage, Direct3D 12, the pictures.
    bool available();
    // `saving`: from the game; `name`: what a new savegame is called if the player writes nothing else (UTF-8). `language`: "IT", as the game names it.
    void open(bool saving, const std::string& language, const std::string& name);
    // One frame, between ImGui::NewFrame and Render.
    Answer draw();
    // The files have changed (Erase is done).
    void again();
}
