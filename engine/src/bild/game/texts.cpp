// Texts of ours (texts.h).
#include "game/texts.h"
#include "engine/sacred_addr.h"
#include "log.h"
#include "patch.h"
#include "sacred/text.h"

#include <vector>

namespace
{
    using namespace Sacred;

    decltype(Addr::textResources_get)::Ptr g_orig = nullptr;
    std::vector<Texts::Ours> g_ours;
    std::vector<Texts::Instead> g_instead;

    const wchar_t* const* __fastcall hook(cTextResources* self, void* edx, uint32_t number)
    {
        for (const Texts::Instead instead : g_instead)
        {
            number = instead(number);
        }
        if ((number >= Texts::kFirst && number < Texts::kEnd) || (number >= Texts::kNames && number < Texts::kNamesEnd))
        {
            for (const Texts::Ours ours : g_ours)
            {
                if (const std::wstring* const text = ours(number))
                {
                    // The game's is a vector of letters. Some of its callers hold two of them at once, on more than one thread.
                    static thread_local const wchar_t* s_texts[8][3];
                    static thread_local uint32_t s_next = 0;
                    const wchar_t** const is = s_texts[s_next++ % 8];
                    is[0] = text->data();
                    is[1] = is[2] = text->data() + text->size();
                    return is;
                }
            }
        }
        return g_orig(self, edx, number);
    }
}

bool Texts::install()
{
    static const bool s_there = Addr::textResources_get.address && Patch::hook(g_orig, Addr::textResources_get.address, &hook, "textResources_get");
    if (!s_there)
    {
        LOG("Texts: the game's texts were not found in this build");
    }
    return s_there;
}

void Texts::add(Ours ours)
{
    g_ours.push_back(ours);
}

void Texts::add(Instead instead)
{
    g_instead.push_back(instead);
}
