#pragma once
#include <cstdint>
#include <string>

// Texts of ours under numbers that none of the game's have, so that whatever writes a text by its number (a name over a head, a page of a talk) can write them too.
// One place for all of them: of two detours of the same function made in one Patch transaction only the first is ever reached.
namespace Texts
{
    constexpr uint32_t kFirst = 9570, kEnd = 9620;                          // the numbers that are free
    constexpr uint32_t kNames = 40000, kNamesEnd = 40064;                   // and these, for the names the hero gives (steeds.h)

    using Ours = const std::wstring* (*)(uint32_t number);                  // the text, or nullptr: not one of his. It stays where it is until the next frame
    using Instead = uint32_t (*)(uint32_t number);                          // the number of the text that stands there instead, one of ours too: itself if none

    bool install();         // in the caller's Patch transaction; as often as somebody needs it
    void add(Ours ours);
    void add(Instead instead);
}
