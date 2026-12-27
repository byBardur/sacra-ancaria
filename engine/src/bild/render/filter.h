#pragma once

#include <cstdlib>
#include <cwchar>

struct IDirect3DDevice7;
namespace Sacred { struct cWorldView; }

// [Render] Filter: a look for the world, the player's choice; none unless asked for. Over the finished picture and under the names and the interface,
// whose colours mean something (ddrawrhi/filtri.h). Chosen on the options page, or while playing with Ctrl and [Render] LuceKey, round from one to
// the next; either way it goes into SacredBild.ini. Only with [DDraw] Backend=nvrhi on Direct3D 12, with or without Ancaria's light.
namespace Filter
{
    enum Kind : int { None, Nostalgia, Original, FairyTale, Epic, Grim, Parchment, kinds };

    // `language`: Language::ofOurs. UTF-8.
    const char* name(Kind kind, int language);
    // What it does to the picture, a sentence.
    const char* says(Kind kind, int language);
    // As [Render] Filter has them.
    inline constexpr const wchar_t* kKeys[kinds] = {L"None", L"Nostalgia", L"Original", L"FairyTale", L"Epic", L"Grim", L"Parchment"};
    // Of one of those words, or its number; of any other: None.
    inline Kind of(const wchar_t* word)
    {
        for (int i = 0; i < kinds; ++i)
        {
            if (_wcsicmp(word, kKeys[i]) == 0)
            {
                return static_cast<Kind>(i);
            }
        }
        const int number = _wtoi(word);
        return number > None && number < kinds ? static_cast<Kind>(number) : None;
    }

    Kind chosen();
    void choose(Kind kind);
    // The next one on the round, by the key: a line on the screen says which (ui/note.h).
    void next(int language);

    // Over what the device has drawn so far, which is what `view` sees. False: there is none, or it is not to be had.
    bool apply(IDirect3DDevice7* device, const Sacred::cWorldView* view);
}
