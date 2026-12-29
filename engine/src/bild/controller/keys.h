#pragma once
#include <windows.h>

#include <array>
#include <cstdint>
#include <string>

// The player's own keys ([Keys] in SacredBild.ini, set on the options page). The game knows one key for each thing it does and nothing changes that; here
// the key that was pressed is turned into the one the game knows before the game sees it. Two keys always trade places, so nothing the game does is
// ever without one. Where text is typed (names, the chat line, a search) every key stays what it is.
namespace Keys
{
    using Map = std::array<uint8_t, 256>;       // [what is pressed] = what the game gets

    Map same();                                 // every key itself, as the game has it
    const Map& now();
    void read(const std::wstring& ini);
    bool write(const Map& map);                 // from now on, and into SacredBild.ini

    // Which key of the keyboard does what the game has on `game`.
    uint8_t keyFor(const Map& map, uint8_t game);
    // `key` does it from now on; what `key` did goes to the key that did it before.
    void assign(Map& map, uint8_t game, uint8_t key);
    bool allowed(uint8_t key);                  // not Esc, Enter, Shift, Ctrl, Alt, the mouse's, or one of the mod's own
    std::string label(uint8_t key);             // as it stands on this keyboard, UTF-8

    // The next key pressed goes to nobody but caught() (the options page asks for one).
    void listen(bool on);
    int caught();                               // 0: none yet, once

    // For the window procedure: true, the message is nobody's; else `wParam` and `lParam` are what the game gets.
    bool message(HWND window, UINT message, WPARAM& wParam, LPARAM& lParam);
    // For the game's polls: the key of the keyboard to look at.
    int polled(int key);
}
