// The names over the world (ddrawrhi/names.cpp): what lies behind each, the soft dark edge round its letters, the letters. A quad brings along what it is,
// so all of them go in one draw. Compiled by tools/re/gen_rhi_shaders.py into names_shaders.inc.

struct Constants
{
    float2 scale;       // 2 / the target's size, y down
    float2 texel;       // of the page
    float unit;         // pixels for one of the game's
};
ConstantBuffer<Constants> c : register(b0);

Texture2D page : register(t0);          // the game's font page: white, in alpha how much of a texel a letter covers
SamplerState linearly : register(s0);

static const uint kBand = 0, kEdge = 1, kLetter = 2, kWhole = 3;            // the last: a picture in its own colours, a sign over a name
static const float kClose = 1.0, kWide = 2.2;          // where the edge looks for letters round a pixel, in the game's pixels
static const float2 kDown = float2(0.3, 0.55);         // it lies a little lower than they do
static const float2 kMore = float2(3.0, 0.5);          // the box is larger than the game's by this
static const float kRound = 3.0;                       // of its corners
static const float3 kDark = float3(0.42, 0.37, 0.31), kLine = float3(0.50, 0.42, 0.30);      // to the game's grey, warmer and darker; the line round it

struct VSOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 cell : TEXCOORD1;            // the letter's own part of the page: beside it are others
    nointerpolation float4 color : COLOR0;
    nointerpolation uint kind : TEXCOORD2;
};

// One quad for each instance: `place` in pixels, whole numbers at their edges.
VSOut vsMain(float4 place : PLACE, float4 cell : CELL, uint color : DIFFUSE, uint kind : KIND, uint id : SV_VertexID)
{
    const uint corner = id == 3 ? 2 : id == 4 ? 1 : id == 5 ? 3 : id;
    const float room = kind == kLetter || kind == kWhole ? 0.0 : ceil((kind == kEdge ? kWide + kDown.y : kMore.x) * c.unit) + 1.0;
    const float2 at = lerp(place.xy - room, place.zw + room, float2(corner & 1, corner >> 1));
    VSOut o;
    o.position = float4(at.x * c.scale.x - 1.0, 1.0 - at.y * c.scale.y, 0.0, 1.0);
    o.uv = cell.xy + (at - place.xy) / (place.zw - place.xy) * (cell.zw - cell.xy);
    o.cell = cell;
    o.color = float4((color >> 16) & 255, (color >> 8) & 255, color & 255, color >> 24) / 255.0;
    o.kind = kind;
    return o;
}

float covers(float2 uv, float4 cell)
{
    return all(uv > cell.xy) && all(uv < cell.zw) ? page.SampleLevel(linearly, clamp(uv, cell.xy + 0.5 * c.texel, cell.zw - 0.5 * c.texel), 0).a : 0.0;
}

float4 psMain(VSOut i) : SV_Target
{
    const float2 pixel = float2(ddx(i.uv.x), ddy(i.uv.y));      // of the page (of the band: of itself); they stand upright
    if (i.kind == kWhole)
    {
        // Larger than it is shown: four places in every pixel, each of them from the next larger of its sizes.
        const float2 x = 0.25 * ddx(i.uv), y = 0.25 * ddy(i.uv);
        float4 sum = 0.0;
        [unroll] for (uint k = 0; k < 4; ++k)
        {
            const float2 at = i.uv + (k & 1 ? x : -x) + (k & 2 ? y : -y);
            const float4 c4 = page.SampleGrad(linearly, clamp(at, i.cell.xy + 0.5 * c.texel, i.cell.zw - 0.5 * c.texel), 2.0 * x, 2.0 * y);
            sum += float4(c4.rgb * c4.a, c4.a);
        }
        return float4(sum.rgb / max(sum.a, 1e-4), 0.25 * sum.a) * i.color;
    }
    if (i.kind == kLetter)
    {
        return float4(i.color.rgb, i.color.a * covers(i.uv, i.cell));
    }
    if (i.kind == kBand)
    {
        // How far outside of the box, in pixels.
        const float around = kRound * c.unit, thick = max(1.0, floor(c.unit + 0.25));
        const float2 q = (abs(i.uv - 0.5) - 0.5) / pixel - kMore * c.unit + around;
        const float far = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - around;
        const float edge = saturate(0.5 - far) * saturate(far + thick + 0.5);
        return float4(lerp(i.color.rgb * kDark, kLine, edge * 0.6), i.color.a * saturate(0.5 - far));
    }
    const float2 one = pixel * c.unit, at = i.uv - kDown * one;
    float close = 0.0, wide = 0.0;
    [unroll] for (uint k = 0; k < 8; ++k)
    {
        float2 ring, between;
        sincos(k * 0.78539816, ring.y, ring.x);
        sincos((k + 0.5) * 0.78539816, between.y, between.x);
        close += covers(at + ring * kClose * one, i.cell);
        wide += covers(at + between * kWide * one, i.cell);
    }
    return float4(i.color.rgb, i.color.a * (1.0 - exp(-(1.2 * covers(at, i.cell) + 0.4 * close + 0.3 * wide))));
}
