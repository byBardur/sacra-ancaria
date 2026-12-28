#include "variety.h"
#include "settings/config/render.h"

#include <algorithm>
#include <iterator>

namespace
{
    struct Range
    {
        uint16_t from, to;
    };

    // Creature.pak's classes 2 (monsters), 5 (the undead), 6 (animals), 8 (orcs and goblins), 9 (demons) and 10 (what flies), without the
    // black rider, the princes of the demons, the dragons and the five kinds that are mounts of ours (107, 201, 358, 541, 585).
    constexpr Range kBeasts[] = {
        {32, 45}, {47, 51}, {53, 62}, {64, 71}, {73, 73}, {75, 77}, {80, 81}, {84, 87}, {89, 99}, {106, 106}, {109, 109}, {112, 124},
        {127, 129}, {131, 131}, {136, 137}, {142, 145}, {164, 166}, {170, 170}, {178, 181}, {183, 183}, {186, 196}, {198, 198}, {200, 200},
        {202, 212}, {214, 215}, {234, 237}, {245, 248}, {253, 255}, {325, 325}, {329, 337}, {342, 356}, {359, 359}, {363, 363}, {365, 367},
        {512, 516}, {520, 528}, {530, 533}, {536, 538}, {540, 540}, {543, 545}, {560, 563}, {565, 584}, {587, 596}, {599, 600}, {709, 714},
    };
    // ... 3, 7, 12, 14 and 15: people, soldiers, elves, bandits, dryads.
    constexpr Range kPeople[] = {
        {72, 72}, {78, 79}, {82, 83}, {104, 105}, {108, 108}, {132, 134}, {140, 141}, {146, 146}, {167, 167}, {171, 177}, {182, 182}, {184, 184},
        {197, 197}, {199, 199}, {213, 213}, {216, 222}, {224, 233}, {238, 244}, {249, 249}, {257, 260}, {262, 324}, {326, 328}, {339, 341},
        {357, 357}, {360, 362}, {364, 364}, {368, 368}, {640, 663}, {665, 705},
    };
    // ... 3 and 7 alone: people and soldiers.
    constexpr Range kTownsfolk[] = {
        {72, 72}, {83, 83}, {184, 184}, {197, 197}, {199, 199}, {213, 213}, {220, 222}, {224, 233}, {239, 244}, {249, 249}, {257, 257}, {274, 303},
        {317, 317}, {323, 324}, {328, 328}, {339, 341}, {361, 362}, {364, 364}, {368, 368}, {640, 663}, {672, 688}, {692, 692}, {694, 699},
        {702, 705}, {1879, 1879},
    };
    // ... 9, 10 and 11 (energies), the ghouls and golems of fire: snow melts on them, or falls through.
    constexpr Range kHot[] = {
        {35, 35}, {46, 46}, {52, 54}, {57, 59}, {63, 63}, {73, 74}, {88, 88}, {90, 90}, {94, 94}, {96, 98}, {100, 103}, {124, 126}, {130, 130},
        {135, 135}, {183, 183}, {185, 185}, {187, 187}, {189, 189}, {204, 208}, {211, 212}, {214, 215}, {223, 223}, {235, 235}, {237, 237},
        {250, 255}, {330, 332}, {334, 334}, {349, 350}, {365, 366}, {588, 588}, {597, 599}, {706, 706}, {1249, 1249}, {6114, 6114},
    };

    // Items.pak's class 4 (what is opened: chests, barrels, vases, coffins, cabinets), without the bottle, the glyphs' stand and the lever; the chest
    // of a quest; the signposts.
    constexpr Range kStill[] = {{1335, 1344}, {4993, 4997}, {5192, 5220}, {5222, 5227}};

    template <size_t N>
    bool in(const Range (&ranges)[N], uint32_t type)
    {
        const Range* r = std::lower_bound(std::begin(ranges), std::end(ranges), type, [](const Range& a, uint32_t t) { return a.to < t; });
        return r != std::end(ranges) && r->from <= type;
    }

    // -1..1, four of them for one creature that have nothing to do with each other.
    float chance(uint32_t id, uint32_t which)
    {
        uint32_t h = id * 2654435761u + which * 1013904223u + 374761393u;
        h = (h ^ (h >> 16)) * 2246822519u;
        h = (h ^ (h >> 13)) * 3266489917u;
        return static_cast<float>((h ^ (h >> 16)) >> 8) / 8388608.0f - 1.0f;
    }
}

bool Variety::townsfolk(uint32_t type)
{
    return in(kTownsfolk, type);
}

Variety::Look Variety::of(uint32_t type, uint32_t id)
{
    Look look;
    look.powder = in(kHot, type) ? 0.0f : 1.0f;
    look.still = in(kStill, type);
    if (!Config::render.variety)
    {
        return look;
    }
    const bool beast = in(kBeasts, type);
    if (!beast && !in(kPeople, type))
    {
        return look;
    }
    const float size = chance(id, 0), bright = chance(id, 1), warm = chance(id, 2), green = chance(id, 3);
    float light = beast ? 0.955f + 0.125f * bright : 0.985f + 0.045f * bright;
    look.scale = 1.0f + (beast ? 0.075f : 0.025f) * size;
    if (beast && chance(id, 4) > 0.87f)
    {
        look.scale = 1.14f + 0.035f * size;     // one in fifteen
        light = 0.84f + 0.05f * bright;
    }
    const float hue = beast ? 1.0f : 0.30f;
    look.red = light * (1.0f + 0.085f * hue * warm);
    look.green = light * (1.0f + 0.045f * hue * green);
    look.blue = light * (1.0f - 0.110f * hue * warm);
    return look;
}
