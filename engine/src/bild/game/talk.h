#pragma once
#include <cstdint>
#include <string>

// Somebody of ours whom the hero talks to as to the game's own people: a sign over the head, a click, and the game's window with the portrait, a text and up to two
// buttons. The game has its talks in the files of its quests, where nothing is changed; a creature whose talk has one of the numbers below, which are none of
// theirs, is answered from here. On the game's thread.
namespace Sacred
{
    struct cObject;
}

namespace Talk
{
    constexpr int32_t kFirst = 160010;          // our numbers begin here: from 160000 on the game looks for none of its own talks
    enum Sign : int32_t { Scroll = 4, PaleScroll = 14 };        // over the head (004090D0); the pale one: not now

    struct Page
    {
        std::wstring text, yes, no;             // the two buttons; without `no` there is but one
    };
    struct Partner
    {
        int32_t number = 0;
        Sign (*sign)() = nullptr;
        Page (*page)() = nullptr;               // the hero has come to talk
        void (*answer)(bool yes) = nullptr;     // Escape is a no, and so is the only button
    };

    bool install();                             // in the caller's Patch transaction, the first time; false: not in this build
    void add(const Partner& partner);
    // What the game would draw over that head, if anything (004090D0): 1 an exclamation mark, 4 a yellow scroll, 5 a yellow arrow; 14 and 15 the same in grey. 0: nothing, or not
    // known yet, as no head was drawn so far.
    int32_t over(const Sacred::cObject* who);
    // A name for one of ours, as the game keeps it (Creatures::kNameText): the number of a text. `which` counts from 0, there is room for four.
    uint32_t name(int which, const std::wstring& text);
}
