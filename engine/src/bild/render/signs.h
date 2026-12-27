#pragma once
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>

#include <array>

// The signs over people's heads («?!»: a quest, a trader, a smith). The game draws each as a small picture, 20 by 20 of the models' units over the
// head (ENG 004090D0; NPC_DIALOG_*.TGA, SIM_TALK*.TGA), yellow, or dark where there is nothing to be had now, and then once more added to itself, in
// a slow beat toward white. On snow or sand hardly anything of that is to be seen: a soft dark edge is laid under the first, as round the names over
// the world. [UI] LabelShadow says how dark, as for those.
namespace Signs
{
    struct Corner       // D3DLVERTEX
    {
        float x, y, z;
        DWORD reserved, diffuse, specular;
        float u, v;
    };
    static_assert(sizeof(Corner) == 32);

    // Whether that is the sign itself: the beat after it has no alpha in its color.
    inline bool is(D3DPRIMITIVETYPE type, DWORD fvf, const void* verts, DWORD count)
    {
        constexpr DWORD kFvf = D3DFVF_XYZ | D3DFVF_RESERVED1 | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;
        constexpr float kPlace[4][2] = {{-10.0f, 20.0f}, {-10.0f, 40.0f}, {10.0f, 20.0f}, {10.0f, 40.0f}};
        if (type != D3DPT_TRIANGLESTRIP || fvf != kFvf || count != 4 || !verts)
        {
            return false;
        }
        const auto* const corner = static_cast<const Corner*>(verts);
        for (int i = 0; i < 4; ++i)
        {
            if (corner[i].x != kPlace[i][0] || corner[i].y != kPlace[i][1] || corner[i].z != 0.0f || corner[i].diffuse >> 24 != 0xFF)
            {
                return false;
            }
        }
        return true;
    }

    constexpr int kCopies = 12;
    // One of the black copies whose edges make the dark one: `strength` 0..1.
    inline std::array<Corner, 4> edge(const void* verts, int copy, float strength)
    {
        // Two rounds of them: four close by, eight farther out and fainter.
        constexpr float kWay[kCopies][3] = {{0.75f, 0.75f, 0.42f}, {-0.75f, 0.75f, 0.42f}, {0.75f, -0.75f, 0.42f}, {-0.75f, -0.75f, 0.42f},
            {1.9f, 0.0f, 0.15f}, {-1.9f, 0.0f, 0.15f}, {0.0f, 1.9f, 0.15f}, {0.0f, -1.9f, 0.15f},
            {1.35f, 1.35f, 0.15f}, {-1.35f, 1.35f, 0.15f}, {1.35f, -1.35f, 0.15f}, {-1.35f, -1.35f, 0.15f}};
        std::array<Corner, 4> out;
        for (int i = 0; i < 4; ++i)
        {
            out[i] = static_cast<const Corner*>(verts)[i];
            out[i].x += kWay[copy][0];
            out[i].y += kWay[copy][1];
            out[i].diffuse = static_cast<DWORD>(kWay[copy][2] * strength * 255.0f + 0.5f) << 24;
        }
        return out;
    }
}
