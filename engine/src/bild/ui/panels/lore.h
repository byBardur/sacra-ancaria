#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The explanations of skills and arts in plain words: ancaria\finestre.txt, UTF-8, a section for each language ("[it]"), a line for each thing:
//   s8 | what the skill does | in a few words      a skill, by the game's number; the few words where there are no numbers to show
//   s8.0 | a word about it for everybody           s8.5 | the one for hero 5 instead
//   a1062 | what the art does | when to use it | 25 2      an art, and the skills that help it
// A language without its section has the game's own texts instead.
namespace Panels
{
    class Source;
}

namespace Panels::Lore
{
    struct Entry
    {
        std::wstring says, tip, brief;
        std::vector<int> helped;
    };

    // In the language of the source; null: nothing is written about it. {s12} and {a7} in what is said of a skill: the game's own names of that skill and that art.
    const Entry* skill(Source& source, int id, int hero);
    const Entry* art(int language, int id);
}
