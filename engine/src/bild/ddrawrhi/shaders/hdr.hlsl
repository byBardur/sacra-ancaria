// The game's frame for a monitor in HDR (ddrawrhi/hdr.cpp): as bright as any monitor shows it, and on top the light of the world that is brighter than
// white. The back buffer is HDR10: BT.2020 colors, ten bits of the PQ curve. Compiled by tools/re/gen_luce_shaders.py into luce_shaders.inc.

cbuffer Constants : register(b0)
{
    float4 dst;         // blit.hlsl's: x0, y0, x1, y1 (normalized device coordinates, y up)
    float4 src;         // u0, v0, u1, v1
    float2 texels;      // how many of the frame's texels a pixel covers
    float white, peak;  // nits
    float depth, lit;   // lit 1: there is a world with its light
    float pop, pad;     // pop 0..1: how far the world is pushed beyond what it is ([Display] HdrPop)
};

Texture2D frame : register(t0);
Texture2D beyond : register(t1);        // light over white, in whites
Texture2D world : register(t2);         // the frame before the interface was drawn over it
SamplerState soft : register(s0);
SamplerState nearest : register(s1);

struct VSOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut vsMain(uint id : SV_VertexID)
{
    const uint c = id == 3 ? 2 : id == 4 ? 1 : id == 5 ? 3 : id;
    const bool right = (c & 1) != 0;
    const bool bottom = (c & 2) != 0;
    VSOut o;
    o.position = float4(right ? dst.z : dst.x, bottom ? dst.w : dst.y, depth, 1.0);
    o.uv = float2(right ? src.z : src.x, bottom ? src.w : src.y);
    return o;
}

// As blit.hlsl's psCopy and psShow.
float3 shown(float2 uv)
{
    if (all(abs(texels - 1.0) < 1e-4))
    {
        return frame.SampleLevel(nearest, uv, 0).rgb;
    }
    float2 size;
    frame.GetDimensions(size.x, size.y);
    const float2 lo = src.xy + 0.5 / size, hi = src.zw - 0.5 / size;
    const float2 at = uv * size;
    if (max(texels.x, texels.y) > 1.25)
    {
        const int2 n = clamp(int2(ceil(texels)), 1, 4);
        float3 sum = 0;
        [loop] for (int k = 0; k < n.x * n.y; ++k)
        {
            const float2 d = (float2(k % n.x, k / n.x) + 0.5) / float2(n) - 0.5;
            sum += frame.SampleLevel(soft, clamp((at + d * texels) / size, lo, hi), 0).rgb;
        }
        return sum / float(n.x * n.y);
    }
    const float2 c = floor(at - 0.5) + 0.5, f = at - c;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2, m = c + w2 / w12;
    const float2 t0 = clamp((c - 1.0) / size, lo, hi), t1 = clamp(m / size, lo, hi), t3 = clamp((c + 2.0) / size, lo, hi);
    float4 sum = float4(frame.SampleLevel(soft, t1, 0).rgb, 1.0) * (w12.x * w12.y);
    sum += float4(frame.SampleLevel(soft, float2(t0.x, t1.y), 0).rgb, 1.0) * (w0.x * w12.y);
    sum += float4(frame.SampleLevel(soft, float2(t3.x, t1.y), 0).rgb, 1.0) * (w3.x * w12.y);
    sum += float4(frame.SampleLevel(soft, float2(t1.x, t0.y), 0).rgb, 1.0) * (w12.x * w0.y);
    sum += float4(frame.SampleLevel(soft, float2(t1.x, t3.y), 0).rgb, 1.0) * (w12.x * w3.y);
    return saturate(sum.rgb / sum.a);
}

float4 psHdr(VSOut i) : SV_Target
{
    // What a monitor without HDR makes of the picture: Windows itself would take the sRGB curve, which lifts the dark parts.
    float3 light = pow(shown(i.uv), 2.2);
    float far = 0;
    if (lit > 0)
    {
        const float3 off = abs(world.SampleLevel(nearest, i.uv, 0).rgb - frame.SampleLevel(nearest, i.uv, 0).rgb);
        const float ours = saturate(1.5 - 127.5 * max(off.r, max(off.g, off.b)));       // the world, not the interface over it
        far = pop * ours;
        light += beyond.SampleLevel(soft, i.uv, 0).rgb * ours * (1.0 + 2.5 * pop);
        const float grey = dot(light, float3(0.2126, 0.7152, 0.0722));
        light = max(grey + (light - grey) * (1.0 + 0.6 * far), 0.0);                    // stronger colors
        const float top = max(light.r, max(light.g, light.b));
        light *= clamp(pow(max(top, 1e-4) / 0.18, 0.45 * far), 0.45, 3.0);              // deeper darks, brighter lights
    }
    const float room = peak / white;
    if (pop > 0 && room > 1.05)
    {
        // Towards the brightest the monitor can do in a curve, all three colors alike: a flame stays orange.
        const float top = max(light.r, max(light.g, light.b)), knee = max(1.0, 0.6 * room);
        if (top > knee)
        {
            light *= (knee + (room - knee) * (1.0 - exp(-(top - knee) / (room - knee)))) / top;
        }
    }
    light = min(light * white, peak);
    const float3x3 to2020 = {0.627404, 0.329283, 0.043313, 0.069097, 0.919540, 0.011362, 0.016391, 0.088013, 0.895595};
    const float3 wide = lerp(mul(to2020, light), light, 0.3 * far);                     // some of the way to the purest colors there are
    const float3 y = pow(saturate(wide / 10000.0), 0.1593017578125);
    return float4(pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375), 1.0);
}
