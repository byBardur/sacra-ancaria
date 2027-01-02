// figures.hlsl - what the game's characters wear, read from their textures (figures.cpp): red and green the slope of what is painted there (how
// much higher the next texel lies, to the right and down; 0.5: level), blue how it shines, from cloth over leather to metal (1). The painters
// put the light on the folds, the plates and the rivets: what is brighter than what lies around it stands out. Never on bare skin: a face with
// a relief is another face. Alpha: bare skin (1), hair and fur (0), neither (0.5): each takes the light its own way (luce.hlsl, faiIllumina).
cbuffer Constants : register(b0)
{
    float4 texel;       // one texel of the size it is looked at (coordinates), the level of that size; how much of what is no skin is hair (below 0: what is grey of it; above 1: a coat, hair all over)
    float4 wears;       // how strong the relief is; how much of it bare skin loses (below 0: none, but it is no metal); how what is no metal shines; how much is metal
};

Texture2D picture : register(t0);
SamplerState samp : register(s0);       // linear, never over the edge

struct VSOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut vsFigure(uint id : SV_VertexID)
{
    VSOut o;
    o.uv = float2(id & 1, id >> 1) * 2.0;
    o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

static const float3 kBright = float3(0.30, 0.59, 0.11);

float4 at(float2 uv, float level) { return picture.SampleLevel(samp, uv, texel.z + level); }
// Four reads around a place, `away` texels from it: the larger, the softer.
float soft(float2 uv, float away, float level)
{
    const float2 e = texel.xy * away;
    return 0.25 * dot(at(uv + e, level).rgb + at(uv - e, level).rgb + at(uv + float2(e.x, -e.y), level).rgb + at(uv + float2(-e.x, e.y), level).rgb, kBright);
}
// How high it stands there: every size of what is painted as high as it is wide.
float high(float2 uv)
{
    const float a = dot(at(uv, 0).rgb, kBright), b = soft(uv, 1.0, 0), c = soft(uv, 1.7, 1), d = soft(uv, 3.6, 2);
    return 0.6 * (a - b) + 2.2 * (b - c) + 4.5 * (c - d);
}

float ramp(float a, float b, float x) { return smoothstep(a, b, x); }

// How much this color is that of bare skin. hue: from red (0) to yellow (1), where red is the strongest.
float bare(float3 c)
{
    const float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b)), sat = (hi - lo) / max(hi, 0.02), hue = (c.g - c.b) / max(hi - lo, 0.004);
    return (c.r >= c.g && c.g >= 0.92 * c.b ? 1.0 : 0.0) * ramp(0.10, 0.22, sat) * (1.0 - ramp(0.52, 0.68, sat)) * ramp(0.38, 0.55, hi) * ramp(0.0, 0.12, hue) * (1.0 - ramp(0.72, 0.86, hue));
}

float4 psFigure(VSOut i) : SV_Target
{
    // What it is made of, from nine texels of a patch seven wide.
    float light = 0, light2 = 0, skin = 0, metal = 0, all = 0, high1 = 0, grey = 0;
    [unroll] for (int k = 0; k < 9; ++k)
    {
        const float2 off = float2(k % 3 - 1, k / 3 - 1);
        const float w = (2.0 - abs(off.x)) * (2.0 - abs(off.y));
        const float3 c = at(i.uv + off * 2.0 * texel.xy, 0.5).rgb;
        const float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b)), sat = (hi - lo) / max(hi, 0.02), l = dot(c, kBright);
        // From red (0) to yellow (1), where red is the strongest.
        const float hue = (c.g - c.b) / max(hi - lo, 0.004), warm = c.r >= c.g && c.g >= 0.92 * c.b ? 1.0 : 0.0;
        light += w * l;
        light2 += w * l * l;
        skin += w * bare(c);
        metal += w * saturate((1.0 - ramp(0.12, 0.30, sat)) + 0.8 * warm * ramp(0.45, 0.62, hue) * ramp(0.30, 0.45, sat) * ramp(0.30, 0.50, hi));
        high1 += w * hi;
        grey += w * (1.0 - ramp(0.10, 0.22, sat));
        all += w;
    }
    light /= all;
    // A gleam painted on a forehead is as grey as metal, and darkened like it: what is bright and has bare skin all around is skin as well.
    float around = 0;
    [unroll] for (int j = 0; j < 8; ++j)
    {
        float2 to;
        sincos(j * 0.7853982, to.x, to.y);
        around += 0.04 * bare(at(i.uv + to * 8.0 * texel.xy, 1.5).rgb) + 0.085 * bare(at(i.uv + to * 15.0 * texel.xy, 2.0).rgb);
    }
    skin = max(saturate(skin / all), ramp(0.45, 0.65, around) * ramp(0.50, 0.64, light));
    const float differs = sqrt(max(light2 / all - light * light, 0.0));     // metal is painted with hard lights
    metal = metal / all * saturate(max(wears.w - 1.0, 0.0) * 0.45 + ramp(0.05, 0.13, differs)) * ramp(0.10, 0.25, high1 / all) * (1.0 - skin * abs(wears.y)) * saturate(wears.w);

    const float2 e = texel.xy;
    const float2 slope = 0.5 * float2(high(i.uv + float2(e.x, 0)) - high(i.uv - float2(e.x, 0)), high(i.uv + float2(0, e.y)) - high(i.uv - float2(0, e.y)));
    return float4(saturate((slope * (wears.x * (1.0 - skin * max(wears.y, 0.0))) * 127.0 + 128.0) / 255.0), lerp(wears.z, 1.0, metal), 0.5 + 0.5 * skin * step(0.0, wears.y) * step(0.001, wears.y)
        - 0.5 * (texel.w > 1.0 ? texel.w - 1.0 : (1.0 - ramp(0.15, 0.50, skin)) * (texel.w < 0.0 ? -texel.w * grey / all : texel.w)));
}
