// SMAA 1x (Jimenez et al., src/bild/ddraw9/smaa/SMAA.hlsl, MIT) on the NVRHI backend (ddrawrhi/smaa.cpp): luma edge
// detection, blending weights, neighborhood blending. The same passes as the Direct3D 9 backend's (ddraw9/smaa.hlsl) in
// shader model 6, with SMAA's macros mapped to textures and samplers at fixed registers. Each only draws the squares of
// 32 pixels something is to be smoothed in (SquaresCS): on a card that shares the computer's memory all of the picture
// took more time than the world.
// Compiled per preset by tools/re/gen_rhi_shaders.py (smaa_shaders.inc); SMAA_PRESET_* comes from the command line.
//
// b0: (1 / width, 1 / height, width, height) of the frame; whether t1 (edges, squares) and t4 (weights) say what stands still, whether they are the
// depth the characters left. t0 color (edges, blending) / edges (weights), t1 where to look (edges, squares) / area / blend, t2 the last frame's edges
// (edges) / search, t3 the last frame's weights (weights), t4 where to look (weights), t5 the squares; s0 linear clamp, s1 point clamp.

cbuffer SmaaConstants : register(b0)
{
    float4 metrics;
    float4 knows;
};
#define SMAA_RT_METRICS metrics

SamplerState LinearSampler : register(s0);
SamplerState PointSampler : register(s1);
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
Texture2D t3 : register(t3);
Texture2D t4 : register(t4);

#define SMAA_CUSTOM_SL 1
#define SMAATexture2D(tex) Texture2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)
#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)
#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)
#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#define SMAAGather(tex, coord) tex.Gather(LinearSampler, coord, 0)

#include "../../ddraw9/smaa/SMAA.hlsl"

Texture2D<uint> squares : register(t5);
RWTexture2D<uint> found : register(u0);
#define SQUARE 32

// Two triangles for every square with something in it, `margin` pixels larger on each side; texture coordinates 0..1 over the target (y down).
void square(uint id, float margin, out float4 position, out float2 texcoord)
{
    static const float2 kCorners[6] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1)};
    const uint across = ((uint)metrics.z + SQUARE - 1) / SQUARE;
    const uint2 at = uint2(id / 6 % across, id / 6 / across);
    const float2 corner = kCorners[id % 6];
    texcoord = clamp((at + corner) * SQUARE + (2.0 * corner - 1.0) * margin, 0.0, metrics.zw) * metrics.xy;
    position = squares.Load(int3(at, 0)) != 0 ? float4(texcoord * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0) : float4(-2.0, -2.0, 0.0, 1.0);
}

// Is there anything to smooth in the two by two pixels that meet at `at`? The depth: 1 where no character was drawn.
bool here(float2 at)
{
    const float4 four = t1.GatherRed(PointSampler, at * metrics.xy);
    return knows.y > 0.0 ? any(four < 1.0) : any(four >= 0.5);
}

groupshared uint anything;
[numthreads(8, 8, 1)]
void SquaresCS(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    if (index == 0)
        anything = 0;
    GroupMemoryBarrierWithGroupSync();
    const float2 corner = (group.xy * 8 + at.xy) * 4.0;
    bool some = here(corner + float2(1, 1)) || here(corner + float2(3, 1)) || here(corner + float2(1, 3)) || here(corner + float2(3, 3));
    // An edge is its right or its lower pixel's: with the depth a character that ends at the square's side counts here too.
    [branch] if (knows.y > 0.0 && at.x == 0)
        some = some || here(corner + float2(-1, 1)) || here(corner + float2(-1, 3));
    [branch] if (knows.y > 0.0 && at.y == 0)
        some = some || here(corner + float2(1, -1)) || here(corner + float2(3, -1));
    if (some)
        InterlockedOr(anything, 1u);
    GroupMemoryBarrierWithGroupSync();
    if (index == 0)
        found[group.xy] = anything;
}

// The picture as it was, for the passes to read: around the squares too, as far as they look.
void CopyVS(uint id : SV_VertexID, out float4 position : SV_Position)
{
    float2 texcoord;
    square(id, 4.0, position, texcoord);
}

float4 CopyPS(float4 position : SV_Position) : SV_Target { return t0.Load(int3(position.xy, 0)); }

void EdgeVS(uint id : SV_VertexID, out float4 position : SV_Position, out float2 texcoord : TEXCOORD0,
    out float4 offset[3] : TEXCOORD1)
{
    square(id, 0.0, position, texcoord);
    SMAAEdgeDetectionVS(texcoord, offset);
}

// Of where to look: 1 where a character stands still, 0 where it moves by a quarter of a pixel or more (luce.hlsl, Accumula), and everywhere when
// nobody says (the light is off: edges are looked for in the whole picture).
float stillness(float where) { return saturate(where * 2.5 - 1.5) * knows.x; }
float luma(float2 at) { return dot(t0.SampleLevel(PointSampler, at, 0).rgb, float3(0.2126, 0.7152, 0.0722)); }

float4 EdgePS(float4 position : SV_Position, float2 texcoord : TEXCOORD0, float4 offset[3] : TEXCOORD1) : SV_Target
{
    // t1: the characters and what is about them (ddrawrhi/luce.h, moving()). The edges of the world are painted, soft as they are, and in the art
    // SMAA took every stone and blade of grass for a jagged one, others each time the view moved.
    // Without the light nobody says that, but only the characters leave a depth: the pixel's, or that of the ones to its left and above.
    const float where = knows.y > 0.0 ? (here(position.xy - 0.5) ? 1.0 : 0.0) : t1.SampleLevel(PointSampler, texcoord, 0).r;
    if (where < 0.5)
        discard;
    // SMAALumaEdgeDetectionPS, but where nothing moves an edge the last frame had stays one until its contrast is clearly gone: next to a flame the
    // light is never the same twice, and what lay at the threshold was an edge now and then (a chest that did not move at all trembled).
    const float2 had = t2.SampleLevel(PointSampler, texcoord, 0).rg * stillness(where);
    const float l = luma(texcoord);
    const float2 before = float2(luma(offset[0].xy), luma(offset[0].zw)), delta = abs(l - before);
    float2 edges = step(SMAA_THRESHOLD * (1.0 - 0.4 * had), delta);
    if (dot(edges, 1.0) == 0.0)
        discard;
    const float2 after = abs(l - float2(luma(offset[1].xy), luma(offset[1].zw))),
        beyond = abs(before - float2(luma(offset[2].xy), luma(offset[2].zw))), most = max(max(delta, after), beyond);
    edges *= step(max(most.x, most.y), SMAA_LOCAL_CONTRAST_ADAPTATION_FACTOR * (1.0 + 0.5 * had) * delta);
    return float4(edges, 0.0, 0.0);
}

void WeightVS(uint id : SV_VertexID, out float4 position : SV_Position, out float2 texcoord : TEXCOORD0,
    out float2 pixcoord : TEXCOORD1, out float4 offset[3] : TEXCOORD2)
{
    square(id, 0.0, position, texcoord);
    SMAABlendingWeightCalculationVS(texcoord, pixcoord, offset);
}

float4 WeightPS(float4 position : SV_Position, float2 texcoord : TEXCOORD0, float2 pixcoord : TEXCOORD1,
    float4 offset[3] : TEXCOORD2) : SV_Target
{
    const float where = knows.y > 0.0 ? 1.0 : t4.SampleLevel(PointSampler, texcoord, 0).r;      // with the depth the edges say it
    [branch] if (where < 0.5)
        return 0.0;
    // Where nothing moves the last frames' weights count too: a pattern whose far end comes and goes does not show.
    const float4 now = SMAABlendingWeightCalculationPS(texcoord, pixcoord, offset, t0, t1, t2, 0.0);
    return lerp(now, t3.SampleLevel(PointSampler, texcoord, 0), 0.85 * stillness(where));
}

void BlendVS(uint id : SV_VertexID, out float4 position : SV_Position, out float2 texcoord : TEXCOORD0,
    out float4 offset : TEXCOORD1)
{
    square(id, 1.0, position, texcoord);        // a pixel looks at the edges of the ones to its right and below
    SMAANeighborhoodBlendingVS(texcoord, offset);
}

float4 BlendPS(float4 position : SV_Position, float2 texcoord : TEXCOORD0, float4 offset : TEXCOORD1) : SV_Target
{
    return SMAANeighborhoodBlendingPS(texcoord, offset, t0, t1);
}
