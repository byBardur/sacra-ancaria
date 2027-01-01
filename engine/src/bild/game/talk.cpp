// Talks of ours (talk.h). How the game has them stands in docs/RE_NOTES.md, "Talks".
#include "game/talk.h"
#include "engine/sacred_addr.h"
#include "game/creatures.h"
#include "game/script.h"
#include "game/texts.h"
#include "log.h"
#include "patch.h"
#include "sacred/object.h"
#include "sacred/text.h"
#include "sig.h"

#include <intrin.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace
{
    using namespace Sacred;

    // The texts of ours: numbers that none of the game's have.
    constexpr uint32_t kTexts = 9581, kNames = 4, kText = kTexts + kNames, kYes = kText + 1, kNo = kText + 2, kEnd = kNo + 1;
    constexpr uint32_t kPlain = 0x12341234;     // in the list of the numbers: the text that stands in the buffer
    constexpr uint16_t kSay = 26, kButton = 60; // commands of the scripts: Text, SetButton
    constexpr uint8_t kLiteral = 0x16;          // what stands in the first of them: a text as it is
    constexpr size_t kBuffer = 0x2000, kSound = 0x40;
    constexpr int32_t kFunctions = 90000;       // the functions of ours: far behind the last of the scripts', and below 100000, where the sale of a horse begins

    using Call = uint32_t(__cdecl*)(int32_t function, cObject* who, int32_t a);     // a function of the scripts, by its number
    Call g_origCall = nullptr;
    Thiscall<void(void* scripts, uint32_t with, int32_t function)> g_answer{};      // a button was pressed
    Thiscall<int32_t(void* scripts, int32_t talk, const cObject* who)> g_sign{};
    Thiscall<int32_t(void* scripts, int32_t talk)> g_function{};                    // the function that a talk begins with
    decltype(g_answer)::Ptr g_origAnswer = nullptr;
    decltype(g_sign)::Ptr g_origSign = nullptr;
    decltype(g_function)::Ptr g_origFunction = nullptr;
    uintptr_t g_call = 0, g_buffer = 0, g_sound = 0, g_numbers = 0, g_escape = 0, g_pressed = 0;

    const Sig::Entry kSigs[] = {
        {"the scripts' function", "6A FF 64 A1 00 00 00 00 68 ?? ?? ?? ?? 50 B8 74 40 00 00", 0, Sig::Take::Match, &g_call},                              // 0046BA90
        {"a talk's answer", "64 A1 00 00 00 00 6A FF 68 ?? ?? ?? ?? 50 64 89 25 00 00 00 00 83 EC 44 56", 0, Sig::Take::Match, &g_answer},                  // 00499DA0
        {"a talk's sign", "56 8B 74 24 08 81 FE 00 71 02 00", 0, Sig::Take::Match, &g_sign},                                                              // 00499E90
        {"a talk's function", "81 EC 10 01 00 00 53 55 56 8B F1", 0, Sig::Take::Match, &g_function},                                                    // 0046B480
        {"a talk's text", "B9 00 08 00 00 BF ?? ?? ?? ?? 89 2D ?? ?? ?? ?? F3 AB B9 10 00 00 00 BF", 6, Sig::Take::Abs32, &g_buffer},                       // 00AB4974
        {"a talk's sound", "F3 AB B9 10 00 00 00 BF ?? ?? ?? ?? F3 AB 8B 0D ?? ?? ?? ?? A1", 8, Sig::Take::Abs32, &g_sound},                                // 00AB7398
        {"a talk's numbers", "8B CF 50 A1 ?? ?? ?? ?? 50 53 68 ?? ?? ?? ?? 56 E8", 11, Sig::Take::Abs32, &g_numbers},                                       // 00AB6974
        {"Escape in a talk", "56 8B F1 8B 86 94 21 00 00 85 C0", 0, Sig::Take::Match, &g_escape},                                                          // 006E74A0
        {"a talk's button", "8B 86 94 21 00 00 85 C0 74 ?? 6A 01 E8 ?? ?? ?? ?? 8B 86 80 21 00 00 8B 8E CC 21 00 00 50 51 B9 ?? ?? ?? ?? C7 05 ?? ?? ?? ?? 00 00 00 00", 38,
            Sig::Take::Abs32, &g_pressed},                                                                                                                // 00AB7394
    };

    struct
    {
        std::vector<Talk::Partner> all;
        std::wstring texts[kEnd - kTexts];
        int32_t open = 0;                       // whose page was opened last
        bool two = false;                       // it has two buttons
        bool installed = false, tried = false;
    } g;

    const Talk::Partner* partner(int32_t number)
    {
        const auto it = std::ranges::find(g.all, number, &Talk::Partner::number);
        return it != g.all.end() ? &*it : nullptr;
    }

    struct Numbers { uint32_t *first, *last, *end; };
    Numbers& numbers() { return *reinterpret_cast<Numbers*>(g_numbers); }

    // As a function of the scripts would do it: the text, the buttons, and the mark on the creature that there is something to be shown.
    bool open(const Talk::Partner& p, cObject* who)
    {
        std::memset(reinterpret_cast<void*>(g_buffer), 0, kBuffer);
        std::memset(reinterpret_cast<void*>(g_sound), 0, kSound);
        numbers().last = numbers().first;
        const Talk::Page page = p.page();
        g.texts[kText - kTexts] = page.text;
        g.texts[kYes - kTexts] = page.yes;
        g.texts[kNo - kTexts] = page.no;
        g.two = !page.no.empty();
        const bool said = GameScript::Line(kSay).text(kLiteral, "...").run(who);
        Numbers& list = numbers();
        if (!said || list.last == list.first || list.last[-1] != kPlain)
        {
            LOG("Talk: the game does not take the text of {}", p.number);
            return false;
        }
        list.last[-1] = kText;
        const auto button = [who](uint32_t text) {
            const std::string number = "res:" + std::to_string(text);
            GameScript::Line(kButton).text(GameScript::Name, number.c_str()).text(GameScript::Name, "btn_ok").run(who);
        };
        button(kYes);
        if (g.two)
        {
            button(kNo);
        }
        g.open = p.number;
        return true;
    }

    uint32_t __cdecl hookCall(int32_t function, cObject* who, int32_t a)
    {
        if (function >= kFunctions && who)
        {
            if (const Talk::Partner* const p = partner(function - kFunctions + Talk::kFirst))
            {
                return open(*p, who);
            }
        }
        return g_origCall(function, who, a);
    }

    void __fastcall hookAnswer(void* scripts, void* edx, uint32_t with, int32_t function)
    {
        const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
        const bool ours = g.open && numbers().last != numbers().first && *numbers().first == kText;
        // The game answers Escape with its first button, whatever that says.
        const bool yes = g.two && *reinterpret_cast<const int32_t*>(g_pressed) == 0 && !(from >= g_escape && from < g_escape + 0x40);
        g_origAnswer(scripts, edx, with, function);
        if (ours)
        {
            const Talk::Partner* const p = partner(g.open);
            g.open = 0;
            if (p && p->answer)
            {
                p->answer(yes);
            }
        }
    }

    int32_t __fastcall hookFunction(void* scripts, void* edx, int32_t talk)
    {
        return talk >= Talk::kFirst && partner(talk) ? talk - Talk::kFirst + kFunctions : g_origFunction(scripts, edx, talk);
    }

    void* g_scripts = nullptr;                      // as the game last asked them for a sign

    int32_t __fastcall hookSign(void* scripts, void* edx, int32_t talk, const cObject* who)
    {
        g_scripts = scripts;
        if (talk >= Talk::kFirst)
        {
            if (const Talk::Partner* const p = partner(talk))
            {
                return p->sign();
            }
        }
        return g_origSign(scripts, edx, talk, who);
    }

    const std::wstring* ourText(uint32_t number) { return number >= kTexts && number < kEnd ? &g.texts[number - kTexts] : nullptr; }
}

bool Talk::install()
{
    if (!g.tried)
    {
        g.tried = true;
        if (Sig::resolve(kSigs) != 0)
        {
            LOG("Talk: the game's talks were not found in this build");
            return false;
        }
        bool ok = Patch::hook(g_origCall, g_call, &hookCall, "the scripts' function");
        ok = Patch::hook(g_origAnswer, g_answer.address, &hookAnswer, "a talk's answer") && ok;
        ok = Patch::hook(g_origSign, g_sign.address, &hookSign, "a talk's sign") && ok;
        ok = Patch::hook(g_origFunction, g_function.address, &hookFunction, "a talk's function") && ok;
        ok = Texts::install() && ok;
        Texts::add(&ourText);
        g.installed = ok;
    }
    return g.installed;
}

int32_t Talk::over(const cObject* who)
{
    constexpr uint32_t kShows = 0x80000;
    int32_t talk = 0;
    std::memcpy(&talk, reinterpret_cast<const uint8_t*>(who) + Creatures::kSays, sizeof(talk));
    return g.installed && g_scripts && talk > 0 && talk <= 200000 && (Creatures::at<uint32_t>(who, Creatures::kFlags) & kShows) ? hookSign(g_scripts, nullptr, talk, who) : 0;
}

void Talk::add(const Partner& partner)
{
    g.all.push_back(partner);
}

uint32_t Talk::name(int which, const std::wstring& text)
{
    const uint32_t i = static_cast<uint32_t>(std::clamp(which, 0, static_cast<int>(kNames) - 1));
    if (g.texts[i] != text)
    {
        g.texts[i] = text;
    }
    return kTexts + i;
}
