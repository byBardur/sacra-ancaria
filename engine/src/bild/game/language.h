#pragma once
#include <cstdint>
#include <string>
#include <string_view>

// Text and speech in the game's language (settings.cfg LANGUAGE, or the code in lower case on the command line).
// The GOG builds ignore it for both: their text is built into the exe and the speech is always PAK\sound.pak.
// SacredBild loads scripts\<code>\global.res and PAK\sound.<code>.pak instead when they are there. [Game] Language in SacredBild.ini,
// which the launcher of Sacra Ancaria writes, goes before both.
namespace Language
{
    // Hooks the text and sound file loading; call inside a Patch transaction.
    void install();

    // The code of the language it shows ("DE", "PT"), empty before it knows it.
    std::string code();

    // That of the words on the screen, for ours beside them: the code is DE also where settings.cfg says nothing the game knows.
    std::string ofTheWords();

    // Whether that is what [Game] Language asked for.
    bool wasChosen();

    // Of a code, for the words of our own: 0 English (also for any other), 1 Italian, 2 German, 3 French, 4 Spanish, 5 Polish, 6 Hungarian,
    // 7 Russian, 8 Czech, 9 Portuguese, 10 Japanese.
    int ofOurs(std::string_view code);

    // The game's text for a key ("UI_CFG_AUTOSAVE"), as the game looks it up (0x672740): the id is a hash of the key
    // in upper case. Empty before the text is loaded or for an unknown key.
    std::wstring text(const char* key);
    std::wstring text(uint32_t id);     // ... by that hash itself
}
