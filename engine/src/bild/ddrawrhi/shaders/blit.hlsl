// Copies and fills for DDrawRhi (src/bild/ddrawrhi/context.cpp): a rectangle of the target, in normalized device
// coordinates, gets a rectangle of a texture (StretchRect, presenting the game's frame) or one color (Clear and
// color fill Blt with rectangles). Compiled by tools/re/gen_rhi_shaders.py into blit_shaders.inc.

cbuffer BlitConstants : register(b0)
{
    float4 dst;     // x0, y0, x1, y1 (normalized device coordinates, y up)
    float4 src;     // u0, v0, u1, v1
    float4 color;
    float depth;
    float3 pad;
};

Texture2D source : register(t0);
SamplerState samp : register(s0);

struct VSOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut vsMain(uint id : SV_VertexID)
{
    // Two triangles: 0 1 2, 2 1 3 over the corners (x0,y0) (x1,y0) (x0,y1) (x1,y1).
    const uint c = id == 3 ? 2 : id == 4 ? 1 : id == 5 ? 3 : id;
    const bool right = (c & 1) != 0;
    const bool bottom = (c & 2) != 0;
    VSOut o;
    o.position = float4(right ? dst.z : dst.x, bottom ? dst.w : dst.y, depth, 1.0);
    o.uv = float2(right ? src.z : src.x, bottom ? src.w : src.y);
    return o;
}

float4 psCopy(VSOut i) : SV_Target
{
    return source.Sample(samp, i.uv);
}

// The game's frame in a window, or on a monitor, of another size; color.xy: how many of its texels a pixel covers. Larger: a cubic
// (Catmull-Rom in five reads), which keeps lines and letters crisp. Smaller: the mean of the texels under the pixel.
float4 psShow(VSOut i) : SV_Target
{
    float2 size;
    source.GetDimensions(size.x, size.y);
    const float2 lo = src.xy + 0.5 / size, hi = src.zw - 0.5 / size;        // a part of a texture ends at its own edges
    const float2 at = i.uv * size;
    if (max(color.x, color.y) > 1.25)
    {
        const int2 n = clamp(int2(ceil(color.xy)), 1, 4);
        float3 sum = 0;
        [loop] for (int k = 0; k < n.x * n.y; ++k)
        {
            const float2 d = (float2(k % n.x, k / n.x) + 0.5) / float2(n) - 0.5;
            sum += source.SampleLevel(samp, clamp((at + d * color.xy) / size, lo, hi), 0).rgb;
        }
        return float4(sum / float(n.x * n.y), 1.0);
    }
    const float2 c = floor(at - 0.5) + 0.5, f = at - c;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2, m = c + w2 / w12;
    const float2 t0 = clamp((c - 1.0) / size, lo, hi), t1 = clamp(m / size, lo, hi), t3 = clamp((c + 2.0) / size, lo, hi);
    float4 sum = float4(source.SampleLevel(samp, t1, 0).rgb, 1.0) * (w12.x * w12.y);
    sum += float4(source.SampleLevel(samp, float2(t0.x, t1.y), 0).rgb, 1.0) * (w0.x * w12.y);
    sum += float4(source.SampleLevel(samp, float2(t3.x, t1.y), 0).rgb, 1.0) * (w3.x * w12.y);
    sum += float4(source.SampleLevel(samp, float2(t1.x, t0.y), 0).rgb, 1.0) * (w12.x * w0.y);
    sum += float4(source.SampleLevel(samp, float2(t1.x, t3.y), 0).rgb, 1.0) * (w12.x * w3.y);
    return float4(saturate(sum.rgb / sum.a), 1.0);
}

// [Render] SpriteMips: a texel of the next mip level from the 2x2 of the level above (the bound view's level 0), its
// color weighted by alpha so a sprite's transparent (often white or black) texels don't tint its edges; alpha a plain
// mean. A texel with nothing visible in its 2x2 takes its color from the visible texels around (the 4x4 window): it
// is blended in where it borders a visible texel (bilinear within the level, and between levels), and the color under
// alpha 0 is the game's, often white: a light line along cutouts zoomed out.
float4 psMipDown(VSOut i) : SV_Target
{
    const int2 p = int2(i.position.xy) * 2;
    const float4 a = source.Load(int3(p, 0));
    const float4 b = source.Load(int3(p + int2(1, 0), 0));
    const float4 c = source.Load(int3(p + int2(0, 1), 0));
    const float4 d = source.Load(int3(p + int2(1, 1), 0));
    const float w = a.a + b.a + c.a + d.a;
    if (w > 0)
    {
        return float4((a.rgb * a.a + b.rgb * b.a + c.rgb * c.a + d.rgb * d.a) / w, w * 0.25);
    }
    float3 rgb = 0;
    float ring = 0;
    [unroll] for (int y = -1; y <= 2; ++y)
    {
        [unroll] for (int x = -1; x <= 2; ++x)
        {
            const float4 t = source.Load(int3(p + int2(x, y), 0));
            rgb += t.rgb * t.a;
            ring += t.a;
        }
    }
    return float4(ring > 0 ? rgb / ring : (a.rgb + b.rgb + c.rgb + d.rgb) * 0.25, 0);
}

float4 psFill(VSOut i) : SV_Target
{
    return color;
}
