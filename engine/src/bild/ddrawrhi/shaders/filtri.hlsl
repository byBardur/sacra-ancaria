// The look the player chose for the world ([Render] Filter: render/filter.h) over the finished picture, before the names and the interface go on
// top of it (ddrawrhi/filtri.cpp). One full-screen triangle for all of them, only the numbers differ. Compiled by tools/re/gen_luce_shaders.py.
//
// t0 the picture as it was, s0 linear clamp.

cbuffer Look : register(b0)
{
    float4 metrics;         // 1 / width, 1 / height, width, height of the picture
    float3 gamma;           // the middle tones, each channel by itself: above 1 darker
    float colour;           // how much of it is left; 0: none
    float3 black;           // what black becomes
    float curve;            // the tones away from `pivot` (below 0: toward it); black and white stay where they are
    float3 white;           // what white becomes
    float pivot;
    float corners;          // how much darker the corners are
    float glow;             // how much what is bright shines beyond its edges
    float dots;             // the picture as on a screen of 2004: dots of so many pixels a side, 65,536 colours; 0: as it is
    float tube;             // ... and how much darker the gap between two rows of them is
    float share;            // how much of all that, 0..1
    float2 begins;          // where the first dot does, pixels (not above 0): they keep their places in the world
    float pad;
};

Texture2D<float4> picture : register(t0);
SamplerState Soft : register(s0);

void FilterVS(uint id : SV_VertexID, out float4 position : SV_Position)
{
    const float2 at = float2((id << 1) & 2, id & 2);
    position = float4(at * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

static const float kPattern[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

float3 dotOf(float2 at, float3 was)
{
    const float2 cell = floor((at - begins) / dots);
    float3 c = was;
    if (dots > 1.5)
    {
        // What the dot covers, all of it: a single pixel for it crawled as the view moved.
        const float2 middle = begins + (cell + 0.5) * dots;
        const float beside = dots * 0.25;
        c = (picture.SampleLevel(Soft, (middle + float2(-beside, -beside)) * metrics.xy, 0).rgb + picture.SampleLevel(Soft, (middle + float2(beside, -beside)) * metrics.xy, 0).rgb
            + picture.SampleLevel(Soft, (middle + float2(-beside, beside)) * metrics.xy, 0).rgb + picture.SampleLevel(Soft, (middle + float2(beside, beside)) * metrics.xy, 0).rgb) * 0.25;
    }
    const uint2 p = uint2(cell) & 3;
    const float3 steps = float3(31.0, 63.0, 31.0);
    return floor(saturate(c) * steps + (kPattern[p.y * 4 + p.x] + 0.5) / 16.0) / steps;
}

float4 FilterPS(float4 position : SV_Position) : SV_Target
{
    const float4 was = picture.Load(int3(position.xy, 0));
    float3 c = was.rgb;
    if (dots > 0.0)
    {
        c = dotOf(position.xy, c);
    }
    if (glow > 0.0)
    {
        float3 around = 0.0;
        const float reach = metrics.w / 90.0;
        [unroll] for (uint i = 0; i < 12; ++i)
        {
            float2 to;
            sincos(i * 2.39996, to.y, to.x);
            around += picture.SampleLevel(Soft, (position.xy + to * reach * sqrt((i + 0.5) / 12.0)) * metrics.xy, 0).rgb;
        }
        c = 1.0 - (1.0 - c) * (1.0 - saturate(around / 12.0 - 0.35) * glow);
    }
    const float light = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = saturate(light + (c - light) * colour);
    c = saturate(c + curve * 4.0 * c * (1.0 - c) * (c - pivot));
    c = black + pow(c, gamma) * (white - black);
    if (tube > 0.0)
    {
        const float row = max(dots, 2.0);       // its last line is the gap; the others make up for it
        c *= (1.0 - (fmod(floor(position.y), row) >= row - 1.0 ? tube : 0.0)) / (1.0 - tube / row);
    }
    const float2 out_ = position.xy * metrics.xy * 2.0 - 1.0;
    c *= 1.0 - corners * smoothstep(0.45, 1.0, sqrt(dot(out_, out_) * 0.5));
    c = lerp(was.rgb, c, share);
    // Half a step of the screen's this way and that: without it the soft slopes of night and fog came out in bands.
    c += (frac(52.9829189 * frac(dot(floor(position.xy), float2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    return float4(c, was.a);
}
