#include "render/hidden_star.h"
#include "display/resolution.h"
#include "log.h"
#include "patch.h"
#include "sig.h"

#include <algorithm>
#include <cstdint>

namespace
{
    constexpr float kOwn = 10.0f;       // the game's, in pixels
    float g_size = kOwn;
    uintptr_t g_operand = 0;            // of the instruction that takes it from the game's constants (ENG 0040A322)

    const Sig::Entry kSigs[] = {
        {"the star over a hiding place", "81 EC 84 01 00 00 53 56 57 8B F9 E8 ?? ?? ?? ?? 8B F0 33 DB 53 68 E8 03 00 00", 0xF4, Sig::Take::Match, &g_operand},
    };
}

void HiddenStar::install()
{
    if (Sig::resolve(kSigs) != 0)
    {
        return;
    }
    const auto* code = reinterpret_cast<const uint8_t*>(g_operand);
    const float* own = *reinterpret_cast<const float* const*>(code);
    if (code[-2] != 0xD8 || code[-1] != 0x0D || *own != kOwn)
    {
        LOG("Hiding places: their star is not where it was expected; it stays as the game draws it");
        return;
    }
    if (Patch::value(g_operand, &g_size))
    {
        LOG("Hiding places: their star is {:.1f} times the game's here", std::clamp(static_cast<float>(Resolution::height()) / 768.0f, 1.0f, 2.5f));
    }
}

void HiddenStar::beginFrame(float zoom)
{
    g_size = kOwn * std::clamp(static_cast<float>(Resolution::height()) / (768.0f * std::max(zoom, 0.25f)), 1.0f, 2.5f);
}
