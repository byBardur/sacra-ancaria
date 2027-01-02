// Direct3D 7's fixed-function pipeline for DDrawRhi (src/bild/ddrawrhi/device.cpp): one vertex and one pixel shader for
// every draw the game makes, driven by constants the device fills from the Direct3D 7 state. The rules followed are
// Direct3D 9's (what the D3D9 backend gets from the driver): pixel centers on integer coordinates, lighting in camera
// space, material sources, the texture stage combiners, the alpha test.
// Compiled by tools/re/gen_rhi_shaders.py into ff_shaders.inc.

#define FLAG_RHW            0x001   // pretransformed (XYZRHW) vertices
#define FLAG_LIGHTING       0x002
#define FLAG_NORMAL         0x004   // the vertex format has a normal
#define FLAG_DIFFUSE        0x008   // ... a diffuse color
#define FLAG_SPECULAR       0x010   // ... a specular color
#define FLAG_NORMALIZE      0x020   // NORMALIZENORMALS
#define FLAG_LOCALVIEWER    0x040
#define FLAG_SPECULARON     0x080   // SPECULARENABLE
#define FLAG_FILTER2D       0x1000  // pixel flag: stage 0 sampled through the edge-directed 2D filter ([Render] SpriteFilter)
#define FLAG_COLORVERTEX    0x100
#define FLAG_GROUND         0x200   // GroundMesh's quads (ddrawrhi/ground.h): sector space, placed by groundTransform
#define FLAG_SKIN           0x400   // GpuSkin's meshes (ddrawrhi/skin.h): bind pose skinned by the bone palette
#define FLAG_SKINNORMALIZE  0x800   // ... normals normalized after skinning, as Granny did
#define FLAG_SKINCOLOR      0x1000  // ... one diffuse color for all vertices (skinColor), not a stream
#define FLAG_DEPTHBAND      0x2000  // [Render] InstanceSkinned: depth moved into the band of the draw's place (depthMap)

struct Light
{
    float4 diffuse;
    float4 specular;
    float4 ambient;
    float4 position;        // camera space; w: type (1 point, 2 spot, 3 directional)
    float4 direction;       // camera space, normalized, pointing away from the light
    float4 attenuation;     // range, att0, att1, att2
    float4 spot;            // falloff, cos(theta / 2), cos(phi / 2), unused
};

// No constant buffers: the device writes the vertex shader's constants and bone palettes into the frame's upload ring,
// which is bound once as `data` (16-byte elements); each draw's push constants (root constants) say where its blocks are
// and carry the pixel shader's whole state. A change of constants is then a few words recorded with the draw, with no
// buffer written or bound, and the pixel state stays uniform (the combiner switches don't diverge).
StructuredBuffer<uint4> data : register(t2);

struct DrawConstants
{
    uint vsBase;            // the vertex block: device.cpp's VertexConstants (16-byte elements of `data`)
    uint boneBase;          // FLAG_SKIN: the palette, 3 rows a bone; one of the map's pictures: how much snow lies at its corners, a byte each
    uint textureFactor;     // D3DCOLOR
    uint alpha;             // alpha function | specular << 4 | 2D filter << 5 | sprite mips << 6 | snow on a map << 7 | reference << 8 | FINE << 16 (LUCE); a map in ink << 16, the dark on it << 17 (not LUCE)
    uint stage0;            // COLOROP | COLORARG1 << 8 | COLORARG2 << 16 | ALPHAOP << 24
    uint stage1;
    uint alphaArgs;         // per stage, 16 bits apart: ALPHAARG1 | ALPHAARG2 << 6 | texture bound << 12
    uint textureSlots;      // BINDLESS: stage 0 | stage 1 << 16, entries of the texture table
    uint samplerSlots;      //   ... and of the sampler array
};
[[vk::push_constant]] ConstantBuffer<DrawConstants> draw : register(b0);

#ifdef SKIN_STREAM
// The skinned draws a batch draws with one indirect call (device.cpp's drawSkinned): each command's DrawConstants come
// from an instance stream (StartInstanceLocation names the command's record), not from the push constants, and reach
// the pixel shader as flat outputs.
static DrawConstants streamed;
#define DRAW streamed
DrawConstants unpackDraw(uint4 a, uint4 b, uint c)
{
    DrawConstants d;
    d.vsBase = a.x; d.boneBase = a.y; d.textureFactor = a.z; d.alpha = a.w;
    d.stage0 = b.x; d.stage1 = b.y; d.alphaArgs = b.z; d.textureSlots = b.w;
    d.samplerSlots = c;
    return d;
}
#else
#define DRAW draw
#endif

#define EXTRA_ADDITIVE (1u << 13)       // one of alphaArgs' spare bits (device.cpp): the draw adds to the target
#define vsBase DRAW.vsBase
#define boneBase DRAW.boneBase

float4 vsVector(uint at) { return asfloat(data[vsBase + at]); }
float4x4 vsMatrix(uint at) { return float4x4(vsVector(at), vsVector(at + 1), vsVector(at + 2), vsVector(at + 3)); }

#define worldView vsMatrix(0)
#define projection vsMatrix(4)
#define normalMatrix vsMatrix(8)        // inverse transpose of worldView (upper 3x3 used)
#define target vsVector(20)             // render target width, height, 1 / width, 1 / height
#define materialDiffuse vsVector(21)
#define materialAmbient vsVector(22)
#define materialEmissive vsVector(24)
#if defined(LUCE) || defined(GROUND_WALL)
// Ancaria's light has more of the world drawn than the frame shows (luce.h's Edges): `vista` takes the clip space of the frame's viewport
// to where that lies in the world's target (xy * position + zw * w), `frameAt` is the frame's corner there, in target pixels. They stand
// where the game's own light has its specular material and the ambient light, which nothing reads here.
#define vista vsVector(23)
#define frameAt vsVector(25)
#define materialSpecular float4(0, 0, 0, 0)
#define sceneAmbient float4(0, 0, 0, 0)
#else
#define materialSpecular vsVector(23)
#define sceneAmbient vsVector(25)       // AMBIENT render state
#endif
#define power asfloat(data[vsBase + 26].x)
#define vsFlags (data[vsBase + 26].y)
#define materialSources (data[vsBase + 26].z)   // 2 bits each: diffuse, specular, ambient, emissive (0 material, 1 color 1, 2 color 2)
#define lightCount min(data[vsBase + 26].w, 8u)     // never more than the device writes: a loop that trusts memory can hang the card
#define texCoords (data[vsBase + 27])   // per stage: coordinate set (bits 0-15), transform count (bits 16-23), projected (bit 24)
#define groundTransform vsVector(28)    // FLAG_GROUND: target pixels = position * x + (y, z); depth w
#define vento vsVector(28)              // LUCE, the world's own quads: the wind (Luce::wind)
// LUCE, the models: what sets one apart from its like (render/variety.h). x: its shade, 7 bits a colour (64: as it is painted), and from 2^21 on
// how much snow stays on it (0..7); y: its size, about the spot z, w it stands on, and four times its eyes (device.cpp: 32 * the line of
// eyes.hlsl + how bright they are, 0..31)
#define veste vsVector(28)
#define skinColor vsVector(29)          // FLAG_SKINCOLOR
#define riva vsVector(29)               // LUCE, the world's own quads: from the target's pixels to the world's (x, y), and the seconds (Luce::shore)
#define OPENINGS 8                      // ... and where the drawings open about somebody, in the texture transforms' place (Device::openings)
#define opening(k) vsVector(12 + (k))   // x, y, how far it reaches (target pixels; 0: no more of them), how much of a drawing is left in its middle
#define depthMap vsVector(30)           // FLAG_DEPTHBAND: clip z = z * x + y * w
// Texture transforms at 12 and 16, the lights (7 elements each, as many as lightCount) from 31 on.

Light loadLight(uint i)
{
    const uint at = 31 + i * 7;
    Light l;
    l.diffuse = vsVector(at);
    l.specular = vsVector(at + 1);
    l.ambient = vsVector(at + 2);
    l.position = vsVector(at + 3);
    l.direction = vsVector(at + 4);
    l.attenuation = vsVector(at + 5);
    l.spot = vsVector(at + 6);
    return l;
}

// FLAG_SKIN: out = (dot(row0, v), dot(row1, v), dot(row2, v)) with v = (x, y, z, 1).
float4 boneRow(uint at) { return asfloat(data[boneBase + at]); }
float4 poseHead(uint before) { return asfloat(data[boneBase - before]); }

// The pixel state, unpacked in psMain from the draw's constants (device.cpp packs them).
static uint4 stage0;        // COLOROP, COLORARG1, COLORARG2, ALPHAOP
static uint4 stage0b;       // ALPHAARG1, ALPHAARG2, texture bound, unused
static uint4 stage1;
static uint4 stage1b;
static float4 textureFactor;
static uint alphaFunc;      // 0: alpha test off, else D3DCMP_*
static float alphaRef;      // 0..255
static uint psFlags;        // FLAG_SPECULARON, FLAG_FILTER2D

#ifdef GROUND_SLOTS
// GroundMesh's quads name their textures themselves (the flat `slots`), so one draw samples many.
static uint pixelSlots;
#endif

#ifdef BINDLESS
// bindless.cpp's sizes. The slots are push constants, uniform over the draw: no NonUniformResourceIndex.
#ifdef GROUND_ARRAY
// [Render] GroundArrays: the ground's sheets as slices of texture arrays (render/ground_textures.cpp); the table's
// entries for them are array views.
Texture2DArray textureTable[8192] : register(t0, space1);
#else
Texture2D textureTable[8192] : register(t0, space1);
#endif
SamplerState samplerArray[32] : register(s0);
#ifdef GROUND_SLOTS
#define tex0 textureTable[NonUniformResourceIndex(pixelSlots & 0xFFFF)]
#define tex1 textureTable[NonUniformResourceIndex(pixelSlots >> 16)]
#elif defined(SKIN_STREAM)
// Uniform within a command, but one wave may hold several commands' pixels.
#define tex0 textureTable[NonUniformResourceIndex(DRAW.textureSlots & 0xFFFF)]
#define tex1 textureTable[NonUniformResourceIndex(DRAW.textureSlots >> 16)]
#else
#define tex0 textureTable[DRAW.textureSlots & 0xFFFF]
#define tex1 textureTable[DRAW.textureSlots >> 16]
#endif
#ifdef SKIN_STREAM
#define samp0 samplerArray[NonUniformResourceIndex(DRAW.samplerSlots & 0xFFFF)]
#define samp1 samplerArray[NonUniformResourceIndex(DRAW.samplerSlots >> 16)]
#else
#define samp0 samplerArray[DRAW.samplerSlots & 0xFFFF]
#define samp1 samplerArray[DRAW.samplerSlots >> 16]
#endif
#else
#ifdef GROUND_ARRAY
Texture2DArray tex0 : register(t0);
Texture2DArray tex1 : register(t1);
#else
Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
#endif
SamplerState samp0 : register(s0);
SamplerState samp1 : register(s1);
#endif

// Semantics without digits: NVRHI's Direct3D 12 input layouts number a name's elements from 0. The order is the
// Vulkan locations' (device.cpp lists the attributes in this order).
struct VSIn
{
    float4 position : POSITION;
    float3 normal : NORMAL;
    uint diffuse : DIFFUSE;
    uint specular : SPECULAR;
    float4 tc0 : TEXA;
    float4 tc1 : TEXB;
    float4 tc2 : TEXC;
    float4 tc3 : TEXD;
    uint boneIndices : BONES;   // FLAG_SKIN: four palette indices, one per byte
    float4 weights : WEIGHTS;
#if defined(GROUND_SLOTS) || defined(GROUND_STEEP)
    uint slots : SLOTS;         // GROUND_STEEP: the quads of sheet arrays name no entries, it is how steep a layer is
#endif
#ifdef GROUND_ONEPASS
    // [Render] GroundOnePass: a tile's base texture and blend layers in one quad (render/ground_mesh.cpp): up to six
    // texture coordinates and what each sample is (groundOnePass).
    float4 uvA : UVA;
    float4 uvB : UVB;
    float4 uvC : UVC;
    uint roles : ROLES;
#endif
#ifdef SKIN_STREAM
    uint4 drawA : DRAWA;        // per instance: DrawConstants 0-3, 4-7, 8
    uint4 drawB : DRAWB;
    uint drawC : DRAWC;
#endif
};

struct VSOut
{
    float4 position : SV_Position;
    float4 diffuse : COLOR0;
    float4 specular : COLOR1;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
#ifdef GROUND_SLOTS
    nointerpolation uint slots : SLOTS;
#endif
#ifdef GROUND_ONEPASS
    float4 uvA : TEXCOORD2;
    float4 uvB : TEXCOORD3;
    float4 uvC : TEXCOORD4;
    nointerpolation uint roles : ROLES;
#endif
#ifdef GROUND_WALL
    float wall : WALL;      // Ancaria's light: how steep what the base tile shows is, or below 0 how much it shines when it is wet (surface())
#ifdef GROUND_ONEPASS
    nointerpolation uint gloss : GLOSS;         // the same of every sample, 4 bits each (Cliffs::gloss)
    nointerpolation uint tones : TONES;         // how light the tile of every sample is on the whole, 5 bits each (Cliffs::lightness)
#endif
#endif
#ifdef SKIN_STREAM
    nointerpolation uint4 drawA : DRAWA;
    nointerpolation uint4 drawB : DRAWB;
    nointerpolation uint drawC : DRAWC;
#endif
#ifdef LUCE
    // Ancaria's light (luce.hlsl): the row of the ground under the piece, in target pixels; target pixels per pixel of the
    // 2x relief textures; the kind of the piece (KIND_*); and a model's normal in camera axes (x right, y up, z to the viewer),
    // with its height over the ground in target pixels, and how much it glows (under the cursor).
    // ground.w: the volume of a piece of a house (houseVolume).
    nointerpolation float4 ground : GROUNDROW;
    nointerpolation float4 piece : PIECE;       // the rectangle of the sheet a drawing's piece is cut from (coordinates)
    float4 normal : MODELNORMAL;
    nointerpolation float glow : GLOW;
    // A plant in the wind: the row it stands on (target pixels), how far the wind bends it now, where the wave in its leaves is, and how
    // far that goes (the game's pixels; below zero a bush). 0: it doesn't move.
    nointerpolation float4 wind : WIND;
    float2 went : WENT;         // a model whose last pose is known (ground.w): how far this point of it went since then, in target pixels; a plant: when its leaves stir; a room's wall: how far under here its line of the ground is, and 2 (1: under what its relief says)
#endif
};

float4 unpackColor(uint c)
{
    return float4((c >> 16) & 255, (c >> 8) & 255, c & 255, c >> 24) / 255.0;
}

float4 materialColor(uint source, float4 material, float4 color1, float4 color2)
{
    if ((vsFlags & FLAG_COLORVERTEX) != 0)
    {
        if (source == 1 && (vsFlags & FLAG_DIFFUSE) != 0)
            return color1;
        if (source == 2 && (vsFlags & FLAG_SPECULAR) != 0)
            return color2;
    }
    return material;
}

float2 texCoord(uint stage, VSIn v)
{
    const uint info = texCoords[stage];
    const uint set = (vsFlags & FLAG_SKIN) != 0 ? 0 : info & 0xFFFF;     // a skinned mesh has one set
    float4 tc = set == 0 ? v.tc0 : set == 1 ? v.tc1 : set == 2 ? v.tc2 : v.tc3;
    if (((info >> 16) & 0xFF) != 0)
    {
        // Two coordinates go in as (u, v, 1, 0): the matrix's third row is the translation, as in Direct3D 9.
        float4 t = mul(float4(tc.xy, 1.0, 0.0), vsMatrix(12 + stage * 4));
        if (((info >> 24) & 1) != 0 && t.w != 0.0)
            t.xy /= t.w;
        return t.xy;
    }
    return tc.xy;
}

#ifdef LUCE
#define KIND_OBJECT 1       // a sprite with a relief texture
#define KIND_HOUSE 2        // ... that is a piece of a building
#define KIND_WATER 3
#define KIND_FLAT 4         // painted on the ground: only its color
#define KIND_LAVA 5         // ... and it glows
#define KIND_HOUSE_SHINES 6 // a piece of a building whose relief tells its own light, not its window glass
#define KIND_DECK 7         // the floor of a building, a bridge's or a terrace's: flat, and its own walls cast nothing on it
#define KIND_ROOM 8         // ... of a room the hero is in: it doesn't rain there
#define KIND_INSIDE 9       // added to an object's or a house's kind: a wall of such a room, or what stands in it
#define KIND_CLIFF 12       // as KIND_FLAT, but it shows something upright: a cave's mouth in a cliff (render/cliffs.h)
#define LOWER 100000.0      // on ground.x: not the tile's row, but how much lower the line of the relief lies
#define LEANS_ZERO 1024.0   // ... of a piece of a room's wall (WorldLight::lean)
#define INDOORS_ZERO 2048.0 // ... of what stands in a room: from here, for the floor of a room upstairs meets a wall high over its foot
#define KIND_MODEL 9
#endif

#ifdef GROUND_WALL
// What the ground shows, in one number for the light: above 0 how steep it is (1 a wall of rock), below 0 how much it shines when it is wet,
// 1/15 (sand) .. 1 (polished stone); 0 flat ground of which nothing is told. `gloss`: Cliffs::gloss in the lowest 4 bits.
float surface(float steepness, uint gloss) { return steepness - float(gloss & 15) / 15.0 * saturate(1.0 - 5.0 * steepness); }
#endif

VSOut vsMain(VSIn v)
{
    VSOut o;
#ifdef LUCE
    float3 modelNormal = v.normal, modelAt = v.position.xyz;
#ifdef SHADE
    float over = 0.0;       // how high above its ground it was
#endif
    float4 posed = 0;       // is its last pose known (1; 2 whoever walks; 0 no; -1 no, and it walks); where the bones it had begin; by what part of a pixel it is drawn beside its place
    float2 went = 0;
#endif
#ifdef SKIN_STREAM
    streamed = unpackDraw(v.drawA, v.drawB, v.drawC);
    o.drawA = v.drawA;
    o.drawB = v.drawB;
    o.drawC = v.drawC;
#endif
#ifdef GROUND_ONEPASS
    const float4 color1 = float4((float(v.diffuse & 255u) / 255.0).xxx, 1);     // its other bits are not a color (ground.h)
#else
    const float4 color1 = (vsFlags & FLAG_DIFFUSE) == 0 ? float4(1, 1, 1, 1)
        : (vsFlags & FLAG_SKINCOLOR) != 0 ? skinColor : unpackColor(v.diffuse);
#endif
    const float4 color2 = (vsFlags & FLAG_SPECULAR) != 0 ? unpackColor(v.specular) : float4(0, 0, 0, 0);

    if ((vsFlags & FLAG_RHW) != 0)
    {
        // Screen pixels of the render target, Direct3D 9's pixel centers (integer coordinates) moved to the half pixel
        // of today's APIs; w = 1 / rhw keeps texturing perspective correct. An edge on whole pixels (the game's sprites)
        // runs exactly through pixel centers, and the rounding of the scale to clip space put it a hair to either side:
        // where it fell right of (below) the center, a sprite's first column (row) was left out, a 1-pixel line of
        // what is behind. Two 256ths of a pixel to the left and up (beyond the rasterizer's 1/256 snapping) keep
        // those pixels in, as Direct3D 9's top-left rule did, and leave edges between the centers where they were.
        float4 p = v.position;
        if ((vsFlags & FLAG_GROUND) != 0)
            p = float4(v.position.xy * groundTransform.x + groundTransform.yz, groundTransform.w, 1.0);
#ifdef LUCE
        else if (p.w > 1.5)
            p.zw = float2(0, 1);        // a plant or a window (below): what stands there is not its depth
#endif
        const float w = p.w != 0.0 ? 1.0 / p.w : 1.0;
        const float kCenter = 0.5 - 1.0 / 128.0;
        const float x = (p.x + kCenter) * target.z * 2.0 - 1.0;
        const float y = 1.0 - (p.y + kCenter) * target.w * 2.0;
        o.position = float4(x * w, y * w, p.z * w, w);
        o.diffuse = color1;
        o.specular = color2;
    }
    else
    {
        float3 position = v.position.xyz;
        float3 normal = v.normal;
        if ((vsFlags & FLAG_SKIN) != 0)
        {
            const float4 bind = float4(v.position.xyz, 1.0);
            position = 0;
            normal = 0;
            [unroll] for (uint k = 0; k < 4; ++k)
            {
                const uint b = ((v.boneIndices >> (k * 8)) & 0xFF) * 3;
                const float w = v.weights[k];
                const float4 r0 = boneRow(b), r1 = boneRow(b + 1), r2 = boneRow(b + 2);
                position += w * float3(dot(r0, bind), dot(r1, bind), dot(r2, bind));
                normal += w * float3(dot(r0.xyz, v.normal), dot(r1.xyz, v.normal), dot(r2.xyz, v.normal));
            }
            if ((vsFlags & FLAG_SKINNORMALIZE) != 0 && dot(normal, normal) > 0.0)
                normal = normalize(normal);
#ifdef LUCE
            modelNormal = normal;
            modelAt = position;
            // Before the bones (device.cpp, drawSkinned): where in the frame its places lie, by how much the last frame had them elsewhere, and where
            // the bones of that frame are.
            posed = poseHead(1);
            if (posed.x > 0.5)
            {
                float3 was = 0;
                [unroll] for (uint j = 0; j < 4; ++j)
                {
                    const uint b = ((v.boneIndices >> (j * 8)) & 0xFF) * 3 + (uint)posed.y;
                    was += v.weights[j] * float3(dot(boneRow(b), bind), dot(boneRow(b + 1), bind), dot(boneRow(b + 2), bind));
                }
                const float4 x = poseHead(5), y = poseHead(4);
                went = float2(dot(x.xyz, position - was) + dot(poseHead(3).xyz, was) + x.w, dot(y.xyz, position - was) + dot(poseHead(2).xyz, was) + y.w);
            }
#endif
        }
#ifdef LUCE
        if (veste.y > 0.0)
        {
            const float3 stands = float3(veste.zw, depthMap.x);
            position = stands + (position - stands) * (veste.y - 4.0 * floor(veste.y * 0.25));
            modelAt = position;
        }
#endif
#ifdef SHADE
        // Laid down on the ground it stands on, for its shadow (psShade): away from the sun or the moon, or straight down. How far a step up falls is
        // in the push constants, which say nothing else here: the commands' own come with their instances.
        over = max(position.z - depthMap.x, 0.0);
        position = float3(position.xy - asfloat(uint2(draw.stage0, draw.stage1)) * over, depthMap.x);
#endif
        const float4 viewPos = mul(float4(position, 1.0), worldView);
        o.position = mul(viewPos, projection);
        if ((vsFlags & FLAG_LIGHTING) != 0)
        {
            const float4 mDiffuse = materialColor(materialSources & 3, materialDiffuse, color1, color2);
            const float4 mSpecular = materialColor((materialSources >> 2) & 3, materialSpecular, color1, color2);
            const float4 mAmbient = materialColor((materialSources >> 4) & 3, materialAmbient, color1, color2);
            const float4 mEmissive = materialColor((materialSources >> 6) & 3, materialEmissive, color1, color2);
            float3 n = float3(0, 0, 0);
            if ((vsFlags & FLAG_NORMAL) != 0)
            {
                n = mul(float4(normal, 0.0), normalMatrix).xyz;
                if ((vsFlags & FLAG_NORMALIZE) != 0 && dot(n, n) > 0.0)
                    n = normalize(n);
            }
            const float3 p = viewPos.xyz;
            const float3 eye = (vsFlags & FLAG_LOCALVIEWER) != 0 ? -normalize(p) : float3(0, 0, -1);
            float3 diffuse = float3(0, 0, 0), specular = float3(0, 0, 0), ambientSum = float3(0, 0, 0);
            for (uint i = 0; i < lightCount; ++i)
            {
                const Light l = loadLight(i);
                const uint type = (uint)l.position.w;
                float3 toLight;
                float atten = 1.0;
                if (type == 3)
                {
                    toLight = -l.direction.xyz;
                }
                else
                {
                    const float3 d = l.position.xyz - p;
                    const float dist = length(d);
                    if (dist > l.attenuation.x)
                        continue;
                    toLight = dist > 0.0 ? d / dist : float3(0, 0, 1);
                    const float denom = l.attenuation.y + l.attenuation.z * dist + l.attenuation.w * dist * dist;
                    atten = denom > 0.0 ? 1.0 / denom : 1.0;
                    if (type == 2)
                    {
                        const float rho = dot(-toLight, l.direction.xyz);
                        if (rho <= l.spot.z)
                            atten = 0.0;
                        else if (rho <= l.spot.y)
                        {
                            const float range = l.spot.y - l.spot.z;
                            atten *= range > 0.0 ? pow(saturate((rho - l.spot.z) / range), l.spot.x) : 1.0;
                        }
                    }
                }
                ambientSum += l.ambient.rgb * atten;
                const float ndotl = dot(n, toLight);
                if (ndotl > 0.0)
                {
                    diffuse += l.diffuse.rgb * ndotl * atten;
                    if ((vsFlags & FLAG_SPECULARON) != 0 && power > 0.0)
                    {
                        const float3 h = normalize(toLight + eye);
                        specular += l.specular.rgb * pow(saturate(dot(n, h)), power) * atten;
                    }
                }
            }
            o.diffuse.rgb = saturate(mEmissive.rgb + sceneAmbient.rgb * mAmbient.rgb + ambientSum * mAmbient.rgb + diffuse * mDiffuse.rgb);
            o.diffuse.a = saturate(mDiffuse.a);
            o.specular = float4(saturate(specular * mSpecular.rgb), 0.0);
#ifdef LUCE
            // Lit by luce.hlsl instead: only the material's own color stays.
            o.diffuse.rgb = saturate(mEmissive.rgb + max(mDiffuse.rgb, mAmbient.rgb));
            o.specular = float4(0, 0, 0, 0);
#endif
        }
        else
        {
            o.diffuse = color1;
            o.specular = color2;
        }
    }
    if ((vsFlags & FLAG_DEPTHBAND) != 0)
        o.position.z = o.position.z * depthMap.x + depthMap.y * o.position.w;
#ifdef LUCE
    bool still = false;
    // depthMap.z: target pixels per pixel of the frame; depthMap.w: target pixels per pixel of the game's art.
    o.ground = float4(0, depthMap.w * 0.5, 0, 0);
    o.piece = float4(0, 0, 1, 1);
    o.normal = float4(0, 0, 1, 0);
    o.glow = 0;
    o.wind = 0;
    o.went = 0;
    if ((vsFlags & FLAG_RHW) != 0)
    {
        // The world's own quads (render/world_statics.cpp) say in the specular color, which nothing else uses there, what
        // they are and where they stand: kind << 24 | row of the piece's origin in half pixels of the frame + 0x4000.
        // With 0x40 on the kind the relief knows the line the drawing stands on, the lower 13 bits are how many pixels of the frame that
        // lies lower here, the next one says a wall stands on rocks (in a room: that its line leans, and every corner has its own), and the 13
        // left are a house's volume or how wide a tree's cut is. Of a house in the open the first of those 13 says it has earth around its foot.
        const uint what = (vsFlags & FLAG_SPECULAR) != 0 ? v.specular >> 24 : 0;
        uint kind = (what & 0x40) != 0 ? what & 15 : what;
        const bool cliff = kind == KIND_CLIFF;
        if (cliff)
            kind = KIND_FLAT;
        const bool inside = kind > KIND_INSIDE && kind < 16;
        kind -= inside ? KIND_INSIDE : 0;
        if (kind != 0 && kind < KIND_MODEL)
        {
            if ((what & 0x40) != 0)
                o.ground.w = (float)((v.specular >> 14 & 0x3FF) | (v.specular >> 28 & 3) << 10 | v.specular >> 31 << 12 | (inside ? 0 : v.specular >> 13 & 1) << 13);
            const bool foot = kind == KIND_HOUSE && !inside && (what & 0x40) != 0 && (v.specular & 0x1000) != 0;     // WorldLight::kFoot
            o.ground.w += foot ? 16384.0 : 0.0;
            if (inside && (what & 0x40) != 0 && (v.specular >> 13 & 1) != 0)
                o.went = float2(((float)(v.specular & 0xFFF) - LEANS_ZERO) * depthMap.z, (v.specular >> 12 & 1) != 0 ? 1.0 : 2.0);     // WorldLight::lean
            o.ground.x = (what & 0x40) != 0 ? LOWER + ((float)(v.specular & (foot ? 0xFFF : 0x1FFF)) - (inside ? INDOORS_ZERO : 0.0)) * depthMap.z
                : ((float)(v.specular & 0xFFFF) - 16384.0) * 0.5 * (kind == KIND_WATER ? 1.0 : depthMap.z) + (kind == KIND_WATER ? 0.0 : frameAt.y);
            o.ground.z = (float)kind + (inside ? 0.25 : 0.0);
            // Of the lava's kind the lava, no flame (world_statics.cpp). What only adds its light goes over the newest picture as it is (luce.hlsl's Aria).
            still = kind != KIND_WATER && (kind != KIND_LAVA || (v.specular & 0xFFFF) < 0x3000) && (DRAW.alphaArgs & EXTRA_ADDITIVE) == 0;
            if (still && (what & 0x40) == 0)
                o.ground.x += frameAt.w;
            o.glow = cliff ? 1.0 : 0.0;
            o.specular = float4(0, 0, 0, 0);
            if (kind == KIND_WATER)
            {
                // Its color is white but for the blue, how much of a shore it gets here (world_statics.cpp): none where it is but a film.
                o.wind.xyz = riva.xyz;
                o.normal.w = (float)(v.diffuse & 255) / 255.0;
                o.diffuse.rgb = float3(1, 1, 1);
            }
            if (kind != KIND_WATER && kind != KIND_LAVA)
            {
                // The rectangle rides in the color, which is white here: left << 16 | top << 8 | log2 width << 4 | log2 height,
                // in the game's pixels (sheets of 256).
                const uint2 at = uint2((v.diffuse >> 16) & 255, (v.diffuse >> 8) & 255);
                o.piece = float4(at, at + uint2(1u << ((v.diffuse >> 4) & 15), 1u << (v.diffuse & 15))) / 256.0;
                o.diffuse.rgb = float3(1, 1, 1);
            }
            if (kind == KIND_HOUSE && (vsFlags & FLAG_GROUND) == 0 && v.position.w > 1.5)
                o.glow = (v.position.w - 2.0) / 255.0;      // a window or an open door drawn once more (render/panes.h): how dark it is
            if ((kind == KIND_OBJECT || kind == KIND_FLAT) && (vsFlags & FLAG_GROUND) == 0 && v.position.w > 1.5)
            {
                // WorldLight::bent: the row it stands on (half pixels, 13 bits), when a gust gets there (6) and what it is; its middle is in z, and with
                // it how far who walks past pushes it aside (WorldLight::middle).
                const float passes = floor((v.position.z + 8192.0) / 16384.0), middle = v.position.z - 16384.0 * passes, brushed = passes > 0.0 ? (passes - 64.0) / 60.0 : 0.0;
                const uint code = (uint)(v.position.w + 0.5) - 2, plant = code >> 19;
                const float when = (float)(code >> 13 & 63) * (6.2831853 / 64.0);
                const float gust = 0.62 + 0.38 * sin(vento.w - when), sways = 0.62 * sin(vento.y + 3.0 * when) + 0.38 * sin(vento.z + 5.0 * when);
                o.wind.x = ((float)(code & 8191) * 0.5 - 1024.0) * depthMap.z + frameAt.y + frameAt.w;
                o.wind.y = vento.x * gust * (0.35 + sways) * (plant == 1 ? 1.5 : plant == 4 ? 1.2 : 0.8);
                o.went = float2(2.0 * vento.z + 7.0 * when, brushed * (plant < 3 ? 0.0 : plant == 4 ? 4.5 : 6.0));
                o.wind.z = o.went.x - (middle * depthMap.z + frameAt.x + frameAt.z) * (0.165 / depthMap.w);
                o.wind.w = abs(vento.x) * (0.5 + 0.5 * gust) * (plant == 1 ? 0.35 : plant == 2 ? 0.10 : -0.35) - (plant == 4 ? 8.0 : 0.0) - (plant < 3 ? 0.0 : 0.5 * abs(brushed));     // over 4 below zero: a flower, see bends()
            }
        }
    }
    else if ((vsFlags & (FLAG_NORMAL | FLAG_LIGHTING)) == (FLAG_NORMAL | FLAG_LIGHTING))
    {
        // The game's models come already placed in its world: x right on the screen, y toward the viewer, z up. The ground
        // they stand on is the plane at depthMap.x there, and the foot of every point is straight below it.
        const float4 foot = mul(mul(float4(modelAt.xy, depthMap.x, 1), worldView), projection);
        o.ground.z = KIND_MODEL;
        const float3 n = mul(float4(modelNormal, 0.0), normalMatrix).xyz;
        o.normal.xyz = dot(n, n) > 0.0 ? normalize(n) * float3(1, 1, -1) : float3(0, 0, 1);
        o.normal.w = 0.5 * (o.position.y / o.position.w - foot.y / foot.w) * target.y * depthMap.z;
        const uint outline = (uint)(depthMap.y * 0.5);      // what aura() shows, twice it on the glow (world_light.cpp)
        o.glow = depthMap.y - 2.0 * (float)outline;
        o.wind.z = outline < 0x4000 ? (float)outline : 0.0;
        o.wind.w = outline < 0x4000 ? 0.0 : (float)(outline >> 14 | (outline & 0x3FFF) << 3);       // bladeShines()
        const uint shade = (uint)veste.x;
        o.diffuse.rgb *= float3(shade & 127, shade >> 7 & 127, shade >> 14 & 127) / 64.0;
        o.wind.x = (shade >> 21) > 6 ? -1.0 : (float)(shade >> 21) / 6.0;
        o.wind.y = floor(veste.y * 0.25);
        o.ground.w = posed.x;
        o.went = went;
    }
    else
        o.ground.z = -1.0;      // a particle
#endif
#if defined(LUCE) || defined(GROUND_WALL)
    o.position.xy = o.position.xy * vista.xy + o.position.w * vista.zw;
#ifdef GROUND_WALL
    const bool still = true;
#endif
    // In a world drawn smaller than it is shown, what stands still in it and the characters whose last pose is known go a part of a pixel beside
    // their places, another one every frame (luce.hlsl's faiRiporta).
#ifdef SHADE
    const float2 beside = frameAt.zw;       // it lies on what stands still
#elif defined(LUCE)
    const float2 beside = o.ground.z == KIND_MODEL ? posed.zw : still ? frameAt.zw : 0.0;
#else
    const float2 beside = still ? frameAt.zw : 0.0;
#endif
    o.position.xy += o.position.w * float2(2.0, -2.0) * beside * vista.xy * target.zw / depthMap.z;
#endif
#ifdef SHADE
    o.normal.w = over;
    o.ground.w = 0.0;
    o.position.z = 0.5 * o.position.w;
    if ((DRAW.alphaArgs & EXTRA_ADDITIVE) != 0)
        o.position = float4(-2, -2, 0, 1);      // light, which throws none
#endif
    o.uv0 = texCoord(0, v);
    o.uv1 = texCoord(1, v);
#ifdef GROUND_SLOTS
    o.slots = v.slots;
#endif
#ifdef GROUND_ONEPASS
    // Twice a whole number in the second coordinates is no place (ground.h).
    const float3 toneA = floor((float3(v.uvA.yw, v.uvB.y) + 0.5) * 0.5), toneB = floor((float3(v.uvB.w, v.uvC.yw) + 0.5) * 0.5);
    o.uvA = v.uvA - 2.0 * float4(0, toneA.x, 0, toneA.y);
    o.uvB = v.uvB - 2.0 * float4(0, toneA.z, 0, toneB.x);
    o.uvC = v.uvC - 2.0 * float4(0, toneB.y, 0, toneB.z);
    o.roles = v.roles;
#endif
#if defined(GROUND_WALL) && defined(GROUND_ONEPASS)
    o.gloss = v.diffuse >> 8;
    o.tones = dot(uint3(toneA), uint3(1u, 1u << 5, 1u << 10)) + dot(uint3(toneB), uint3(1u << 15, 1u << 20, 1u << 25));
    o.wall = surface(float((v.roles >> 12) & 15) / 15.0, o.gloss);
#elif defined(GROUND_WALL)
    o.wall = surface(float(v.slots & 15) / 15.0, v.slots >> 4);
#endif
    return o;
}

// D3DTA_*: 0 diffuse, 1 current, 2 texture, 3 texture factor, 4 specular; 0x10 complement, 0x20 alpha replicate.
float4 argument(uint a, float4 current, float4 diffuse, float4 specular, float4 texel)
{
    float4 x;
    switch (a & 0xF)
    {
    case 0: x = diffuse; break;
    case 1: x = current; break;
    case 2: x = texel; break;
    case 3: x = textureFactor; break;
    case 4: x = specular; break;
    default: x = current; break;
    }
    if ((a & 0x10) != 0)
        x = 1.0 - x;
    if ((a & 0x20) != 0)
        x = x.aaaa;
    return x;
}

// D3DTOP_* on one channel set (color or alpha); both arguments already chosen.
float4 operation(uint op, float4 a1, float4 a2, float4 current, float4 diffuse, float4 texel)
{
    switch (op)
    {
    case 2: return a1;                                      // SELECTARG1
    case 3: return a2;                                      // SELECTARG2
    case 4: return a1 * a2;                                 // MODULATE
    case 5: return saturate(a1 * a2 * 2.0);                 // MODULATE2X
    case 6: return saturate(a1 * a2 * 4.0);                 // MODULATE4X
    case 7: return saturate(a1 + a2);                       // ADD
    case 8: return saturate(a1 + a2 - 0.5);                 // ADDSIGNED
    case 9: return saturate((a1 + a2 - 0.5) * 2.0);         // ADDSIGNED2X
    case 10: return saturate(a1 - a2);                      // SUBTRACT
    case 11: return saturate(a1 + a2 - a1 * a2);            // ADDSMOOTH
    case 12: return lerp(a2, a1, diffuse.a);                // BLENDDIFFUSEALPHA
    case 13: return lerp(a2, a1, texel.a);                  // BLENDTEXTUREALPHA
    case 14: return lerp(a2, a1, textureFactor.a);          // BLENDFACTORALPHA
    case 15: return saturate(a1 + a2 * (1.0 - texel.a));    // BLENDTEXTUREALPHAPM
    case 16: return lerp(a2, a1, current.a);                // BLENDCURRENTALPHA
    case 18: return saturate(a1 + a1.a * a2);               // MODULATEALPHA_ADDCOLOR
    case 19: return saturate(a1 * a2 + a1.a);               // MODULATECOLOR_ADDALPHA
    case 20: return saturate((1.0 - a1.a) * a2 + a1);       // MODULATEINVALPHA_ADDCOLOR
    case 21: return saturate((1.0 - a1) * a2 + a1.a);       // MODULATEINVCOLOR_ADDALPHA
    case 24: return saturate(dot(a1.rgb - 0.5, a2.rgb - 0.5) * 4.0).xxxx;  // DOTPRODUCT3
    default: return a1;                                     // PREMODULATE, BUMPENVMAP*: not done
    }
}

// One texture stage: COLOROP 1 (DISABLE) ends the cascade, the caller checks.
float4 stage(uint4 s, uint4 sb, float4 current, float4 diffuse, float4 specular, float4 texel)
{
    const float4 c1 = argument(s.y, current, diffuse, specular, texel);
    const float4 c2 = argument(s.z, current, diffuse, specular, texel);
    const float4 color = operation(s.x, c1, c2, current, diffuse, texel);
    float alpha = current.a;
    if (s.w > 1)
    {
        const float4 a1 = argument(sb.x, current, diffuse, specular, texel);
        const float4 a2 = argument(sb.y, current, diffuse, specular, texel);
        alpha = operation(s.w, a1.aaaa, a2.aaaa, current, diffuse, texel).a;
    }
    return float4(color.rgb, alpha);
}

#ifndef GROUND_ARRAY
// [Render] SpriteFilter: an edge-directed magnification filter in the manner of xBR (level 1), for the game's
// point-sampled 2D art (ground tiles, sprites) in the world view. Each screen pixel looks at the texel it falls in (E)
// and the 5x5 texels around it, mirrored so that the corner of E nearest to the pixel is the lower right one. Where an
// edge runs across that corner (the weighted color distances along it are smaller than across it), the corner is cut
// along the diagonal: the pixel takes the color of the neighbour on the edge's side, blended over one screen pixel at
// the cut. Elsewhere it is E, as point sampling gives. Texels are read with Load (no filtering), clamped to the texture.
float colorDistance(float4 a, float4 b)
{
    const float3 d = a.rgb - b.rgb;
    // Luma weighs most; alpha edges (sprite outlines) count like color.
    return abs(dot(d, float3(0.299, 0.587, 0.114))) * 2.0 + dot(abs(d), float3(0.333, 0.333, 0.333)) + abs(a.a - b.a) * 2.0;
}

float4 texelAt(int2 p, int2 size)
{
    return tex0.Load(int3(clamp(p, int2(0, 0), size - 1), 0));
}

float4 filter2D(float2 uv)
{
    uint w, h;
    tex0.GetDimensions(w, h);
    const int2 size = int2(w, h);
    const float2 t = uv * float2(size);
    const int2 e = int2(floor(t));
    const float2 f = t - float2(e);
    // Mirror so that the nearest corner is (+1, +1).
    const int2 d = int2(f.x >= 0.5 ? 1 : -1, f.y >= 0.5 ? 1 : -1);
    const float2 q = float2(d.x > 0 ? f.x : 1.0 - f.x, d.y > 0 ? f.y : 1.0 - f.y);     // 0.5 .. 1 toward the corner
    const float4 E = texelAt(e, size);
    const float4 F = texelAt(e + int2(d.x, 0), size);
    const float4 H = texelAt(e + int2(0, d.y), size);
    const float4 I = texelAt(e + d, size);
    const float4 D = texelAt(e - int2(d.x, 0), size);
    const float4 B = texelAt(e - int2(0, d.y), size);
    const float4 C = texelAt(e + int2(d.x, -d.y), size);
    const float4 G = texelAt(e + int2(-d.x, d.y), size);
    const float4 F4 = texelAt(e + int2(2 * d.x, 0), size);
    const float4 I4 = texelAt(e + int2(2 * d.x, d.y), size);
    const float4 H5 = texelAt(e + int2(0, 2 * d.y), size);
    const float4 I5 = texelAt(e + int2(d.x, 2 * d.y), size);
    // The edge F-H (across the corner) against E-I (along it).
    const float along = colorDistance(E, C) + colorDistance(E, G) + colorDistance(I, F4) + colorDistance(I, H5) + 4.0 * colorDistance(H, F);
    const float across = colorDistance(H, D) + colorDistance(H, I5) + colorDistance(F, I4) + colorDistance(F, B) + 4.0 * colorDistance(E, I);
    if (!(along < across) || colorDistance(E, F) < 1e-4 || colorDistance(E, H) < 1e-4)
    {
        return E;
    }
    const float4 other = colorDistance(E, F) <= colorDistance(E, H) ? F : H;
    // The cut: the diagonal through the corner's middle (q.x + q.y = 1.5 of the texel), one screen pixel soft.
    const float position = q.x + q.y - 1.5;
    const float width = max(fwidth(t.x) + fwidth(t.y), 1e-4);
    const float cover = saturate(position / width + 0.5);
    return lerp(E, other, cover);
}

#endif

bool alphaPasses(float alpha)
{
    const float a = round(saturate(alpha) * 255.0);
    switch (alphaFunc)
    {
    case 1: return false;                   // NEVER
    case 2: return a < alphaRef;            // LESS
    case 3: return a == alphaRef;           // EQUAL
    case 4: return a <= alphaRef;           // LESSEQUAL
    case 5: return a > alphaRef;            // GREATER
    case 6: return a != alphaRef;           // NOTEQUAL
    case 7: return a >= alphaRef;           // GREATEREQUAL
    default: return true;                   // 0 (test off), ALWAYS
    }
}

// alphaArgs' highest bit (device.cpp): the picture is put together from several frames, each a part of a pixel beside the others (a world drawn
// smaller than it is shown; luce.hlsl's faiRiporta): what they take from the art may be half a size sharper, together they still see all of it.
#define EXTRA_SHARP (1u << 31)
// How wide a pixel of the shown picture is, in those drawn here: 1, or less where the world is drawn smaller than it is shown and Accumula
// brings it back to size. Each of the frames then looks at the art as closely as the finished picture does, and half a pixel is half of one shown.
// (Always times a gradient, before anything else is made of it: where it is 1 the result is the same to the last bit.)
#define FINE (1.0 - float((DRAW.alpha >> 16) & 255) / 256.0)
#if defined(LUCE) && !defined(GROUND_ARRAY)
// A character's own picture is several times finer than the pixels that show it. Four looks at it in four places of the pixel, each as fine as
// half of one: all of it that the pixel has room for, and nothing that glitters when they move.
float4 closely(float2 at)
{
    const float2 x = ddx(at) * FINE, y = ddy(at) * FINE;
    static const float2 kFour[4] = {float2(0.125, 0.375), float2(-0.375, 0.125), float2(0.375, -0.125), float2(-0.125, -0.375)};
    float4 seen = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
        seen += 0.25 * tex0.SampleGrad(samp0, at + kFour[k].x * x + kFour[k].y * y, 0.5 * x, 0.5 * y);
    return seen;
}
#endif
// At the closest zoom a pixel shows one texel, and there a smaller one takes the texel it falls in, not a mix of two: the frames together then
// show the texels as they are. `texels`: how many a pixel drawn here is wide; `at` in texels.
float2 oneTexel(float2 at, float texels)
{
    const float fine = FINE, shows = texels * fine;
    if (fine < 1.0 && shows <= 1.05)
        at = lerp(at, floor(at) + 0.5, saturate(shows * 10.0 - 8.5));
    return at;
}

#ifdef GROUND_ARRAY
// GroundArrays: a ground coordinate carries its sheet's slice as u + 2 * slice (the cell coordinates lie within -0.01 ..
// 1.01, render/ground_mesh.cpp), so neither the vertex format nor the vertex shader changes. Wrap addressing then works
// on the sheet itself.
float3 arrayCoord(float2 uv)
{
    const float slice = floor((uv.x + 0.5) * 0.5);
    return float3(uv.x - 2.0 * slice, uv.y, slice);
}
#ifdef GROUND_WALL
// The game's corners stretch a diamond of the sheet by up to three quarters of a texel, and its pixels fall between two texels: a mix of
// both, the ground a little blurred. From what the corners say (render/ground_mesh.cpp: 48, 0.5 to the left, 23.5 up, 47.5, 0.5 to the right,
// 24 down of a diamond's middle at 50, 24) back to the pixels of the art as it was cut: at the game's zoom steps of 0.5 and 1 a pixel shows
// one texel of the sheet's two sizes, as the pieces that stand on it do.
float2 diamond(float2 texel)
{
    const float2 q = (texel - float2(50, 24)) / float2(52, 25);
    const float2 tile = round(float2(q.x + q.y, q.x - q.y) * 0.5);
    return float2(50, 24) + float2(52, 25) * float2(tile.x + tile.y, tile.x - tile.y);
}
float2 onTexel(float2 uv, float2 gx, float2 gy)
{
    const float2 middle = diamond(uv * 256.0);
    float2 d = uv * 256.0 - middle;
    d.x *= d.x > 0.0 ? 48.0 / 47.5 : 1.0;
    d.y = (d.y - 0.25 + abs(d.x) * (0.75 / 48.0)) * (48.0 / 47.5);
    return (middle + d) / 256.0 + 0.5 * float2(length(gx * FINE), length(gy * FINE));
}
// A sheet is 18 diamonds side by side, and from afar a texel of the smaller levels holds some of the neighbours' too: where snow
// lies beside rock on the sheet, a dotted light line along the tiles' edges on the mountain. A pixel that takes in more than one of
// the game's is the mean of four of them, those of its own tile: the level whose texels are the game's pixels never crosses an edge.
float4 ownTile(Texture2DArray t, SamplerState s, float2 uv, float2 gx, float2 gy)
{
    const float3 at = arrayCoord(uv);
    const float fine = FINE;
    if (max(dot(gx, gx), dot(gy, gy)) * 65536.0 * fine * fine <= 1.05)
    {
        const float sharp = ((DRAW.alphaArgs & EXTRA_SHARP) != 0 ? 0.7071 : 1.0) * fine;
        float2 on = onTexel(at.xy, gx, gy);
        [branch] if (fine < 1.0)
        {
            uint wide, high, slices, sizes;
            t.GetDimensions(0, wide, high, slices, sizes);
            const float2 size = float2(wide, high);
            on = oneTexel(on * size, max(length(gx * size), length(gy * size))) / size;
        }
        return t.SampleGrad(s, float3(on, at.z), gx * sharp, gy * sharp);
    }
    uint w, h, sheets, levels;
    t.GetDimensions(0, w, h, sheets, levels);
    const int level = clamp((int)firstbithigh(w) - 8, 0, (int)levels - 1);
    const float2 corner = at.xy * 256.0, middle = diamond(corner);
    float4 sum = 0;
    float n = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        // The four of a pixel `fine` wide: those of a whole one, drawn together about its middle and that brought back. In these pieces the
        // compiler leaves the first as it was, and for a whole pixel nothing changes.
        const float2 closer = (1.0 - fine) * 256.0 * ((0.25 - 0.5 * float(k & 1)) * gx + (0.25 - 0.5 * float(k >> 1)) * gy);
        const float2 p = floor(corner - (1.0 - fine) * 128.0 * (gx + gy) + 256.0 * ((0.25 + 0.5 * float(k & 1)) * gx + (0.25 + 0.5 * float(k >> 1)) * gy) + closer);
        const float2 d = abs(p + 1.0 / 64.0 - middle);
        if (d.x / 48.0 + d.y / 24.0 < 1.0)
        {
            sum += t.Load(int4((int2)p, (int)at.z, level));
            n += 1.0;
        }
    }
    return n > 0 ? sum / n : t.Load(int4((int2)floor(corner), (int)at.z, level));
}
#define SAMPLE0(uv) ownTile(tex0, samp0, uv, ddx(uv), ddy(uv))
#define SAMPLE1(uv) ownTile(tex1, samp1, uv, ddx(uv), ddy(uv))
#define SAMPLELEVEL(t, uv) ownTile(t, samp0, uv, gx, gy)
#else
#define SAMPLE0(uv) tex0.Sample(samp0, arrayCoord(uv))
#define SAMPLE1(uv) tex1.Sample(samp1, arrayCoord(uv))
// GroundMips: one-pass samples sit in a branch, so their gradients are taken before it (all six, in uniform flow).
#define SAMPLELEVEL(t, uv) t.SampleGrad(samp0, arrayCoord(uv), gx, gy)
#endif
#else
#ifdef HIDDEN
#define PER_PIXEL 0.5       // what a step in the coordinates is worth: that target has half the size (psHidden)
#define SAMPLE0(uv) tex0.SampleGrad(samp0, uv, PER_PIXEL * ddx(uv), PER_PIXEL * ddy(uv))
#else
#define PER_PIXEL 1.0
#define SAMPLE0(uv) tex0.Sample(samp0, uv)
#endif
#define SAMPLE1(uv) tex1.Sample(samp1, uv)
#define SAMPLELEVEL(t, uv) t.SampleLevel(samp0, uv, 0)
#endif

// Level 0's alpha filtered bilinearly (the sprite sampler's minification without levels), whatever the magnification
// filter: the 2x2 the sample falls in and its weights.
float bilinearAlpha0(float2 uv)
{
#ifdef GROUND_ARRAY
    const float3 c = arrayCoord(uv);
    uint w, h, elements, levels;
    tex0.GetDimensions(0, w, h, elements, levels);
    const float2 t = c.xy * float2(w, h) - 0.5;
    const float4 a = tex0.GatherAlpha(samp0, float3((floor(t) + 1.0) / float2(w, h), c.z));
#else
    uint w, h, levels;
    tex0.GetDimensions(0, w, h, levels);
    const float2 t = uv * float2(w, h) - 0.5;
    const float4 a = tex0.GatherAlpha(samp0, (floor(t) + 1.0) / float2(w, h));     // (0,1) (1,1) (1,0) (0,0)
#endif
    const float2 f = frac(t);
    return lerp(lerp(a.w, a.z, f.x), lerp(a.x, a.y, f.x), f.y);
}

#if defined(GROUND_WALL) && defined(GROUND_ARRAY) && defined(BINDLESS)
// What the ground's sheets show: the game paints cliffs, hills and caves on flat tiles. An array beside each array of sheets
// (ddrawrhi/ground.cpp), a slice a sheet: the shown surface's normal over the ground, x right and y away from the viewer; 0 is flat. A
// texel there is what the game's pixel shows whose corner has these coordinates (motore/luce/terra_rilievo.py).
// The page is a tile's, and one wave holds pixels of several: each page's slot by itself, as groundSample does. Taken from the table by the
// page, AMD's cards gave part of a block of 8x8 pixels its neighbor's sheet (specks without snow where two tiles meet).
float2 shapeOf(uint page, float2 uv, float2 gx, float2 gy)
{
    const uint slot0 = boneBase & 0xFFFF, slot1 = boneBase >> 16;
    const float3 at = arrayCoord(uv);
    const float3 where = float3(onTexel(at.xy, gx, gy), at.z);
    float2 shape = 128.0 / 255.0;
    [branch] if (page != 0)
    {
        if (slot1 != 0)
            shape = textureTable[slot1].SampleLevel(samp0, where, 0).rg;
    }
    else if (slot0 != 0)
        shape = textureTable[slot0].SampleLevel(samp0, where, 0).rg;
    return shape * (255.0 / 127.0) - 128.0 / 127.0;
}
#else
float2 shapeOf(uint page, float2 uv, float2 gx, float2 gy) { return 0; }
#endif

#ifdef GROUND_ONEPASS
// Sample j of a one-pass tile: from atlas page 0 (stage 0's texture) or page 1 (stage 1's), bit 16 + j of the roles.
// No mipmaps on the pages: SampleLevel, which also stays valid in the branch (arrays: SampleGrad with the gradients).
float4 groundSample(uint roles, uint j, float2 uv, float2 gx, float2 gy)
{
    float4 t;
    [branch] if (((roles >> (16 + j)) & 1) != 0)
        t = SAMPLELEVEL(tex1, uv);
    else
        t = SAMPLELEVEL(tex0, uv);
    return t;
}

// The game's ground passes for one tile, blended here instead of in the target. Each sample's role (2 bits): 1 a base or
// one-texture layer (texture * light, its alpha * the light's: stage 0 MODULATE for both), 2 a two-texture layer's color
// (texture * light), 3 its mask (alpha of the texture: stage 1 SELECTARG1), 0 the end. Each layer goes over what is
// below with its alpha (SRCALPHA, INVSRCALPHA); the result is premultiplied and drawn with ONE, INVSRCALPHA, so the
// target ends up as it would after the passes (to the rounding of the passes' 8-bit targets).
#if defined(GROUND_WALL) && defined(GROUND_ONEPASS)
static float steep;     // of what groundOnePass has blended, 0 ground .. 1 a wall of rock, below 0 its gloss (surface())
static float2 shown;    // and its shape (shapeOf)
#endif
#if defined(GROUND_WALL) && defined(GROUND_ONEPASS) && defined(GROUND_ARRAY)
#define HEIGHTS

// Where two grounds meet, the game fades one into the other: grass and stones one through the other, like a photograph taken twice. Of the two
// a point shows more of the one that stands higher there (Mishkinis, Advanced Terrain Texture Splatting, 2013): the grass fills the joints
// first, and the stones are the last to go. Full and nothing stay what they are, so the edge lies where the game has it. The edge is as sharp
// as what decides it is rough: snow on sand still fades.
#define HEIGHTS_REACH 0.275
// How high a texel stands is told by how much lighter it is than its tile is on the whole (Cliffs::lightness): what is deep is dark on these
// sheets.
float heightOf(float3 texel, uint tone)
{
    const float root = (float(tone & 31) - 1.0) / 30.0, whole = root * root;
    return clamp((dot(texel, float3(0.30, 0.59, 0.11)) - whole) / (whole + 0.12), -1.0, 1.0);
}
#endif
float4 groundOnePass(VSOut i)
{
    const uint r = i.roles;
    const float4 d = i.diffuse;
    const float2 uv[6] = {i.uvA.xy, i.uvA.zw, i.uvB.xy, i.uvB.zw, i.uvC.xy, i.uvC.zw};
    float2 gx[6], gy[6];
    [unroll] for (uint k = 0; k < 6; ++k)
    {
        gx[k] = ddx(uv[k]);
        gy[k] = ddy(uv[k]);
    }
    float3 color = 0;
    float through = 1;          // how much of the target shows through
    float3 pending = 0;
#ifdef GROUND_WALL
    float2 pendingShape = 0;
    shown = 0;
#endif
#ifdef HEIGHTS
    const bool heights = i.tones != 0;
    float stands = 0, pendingStands = 0;        // how high what is blended so far stands, and the layer that waits for its mask
#endif
    [unroll] for (uint j = 0; j < 6; ++j)
    {
        const uint role = (r >> (2 * j)) & 3;
        if (role == 0)
            break;
        const float4 t = groundSample(r, j, uv[j], gx[j], gy[j]);
#ifdef GROUND_WALL
        if (role != 3)
            pendingShape = shapeOf((r >> (16 + j)) & 1, uv[j], gx[j], gy[j]);
#endif
        if (role == 2)
        {
            pending = t.rgb * d.rgb;
#ifdef HEIGHTS
            pendingStands = heightOf(t.rgb, i.tones >> (5 * j));
#endif
            continue;
        }
        const float3 c = role == 1 ? t.rgb * d.rgb : pending;
        float a = role == 1 ? t.a * d.a : t.a;
#ifdef HEIGHTS
        if (heights)
        {
            const float mine = role == 1 ? heightOf(t.rgb, i.tones >> (5 * j)) : pendingStands;
            if (j > 0)
            {
                const float both = 4.0 * a * (1.0 - a), apart = mine - stands, soft = lerp(0.75, 0.36, saturate(3.0 * abs(apart)));
                a = saturate(0.5 + (a - 0.5 + HEIGHTS_REACH * apart * both) / lerp(1.0, soft, both));
            }
            stands = j > 0 ? lerp(stands, mine, a) : mine;
        }
#endif
        color = color * (1.0 - a) + c * a;
        through *= 1.0 - a;
#ifdef GROUND_WALL
        if (j > 0)
            steep = lerp(steep, surface(float((r >> (20 + 2 * j)) & 3) / 3.0, i.gloss >> (4 * j)), a);
        shown = lerp(shown, pendingShape, a);
#endif
    }
    return float4(color, 1.0 - through);
}
#endif

#ifdef LUCE
static bool ownSheet = false;       // psLuce has sampled stage 0's texture itself
static float4 ownTexel;
static bool stirs = false;          // the wind moves it, or it is drawn between two of its pictures (psMain, at its end)
#endif

#if !defined(LUCE) && !defined(GROUND_ARRAY)
// Ancaria's snow on one of the game's pictures of the land, which the map in the corner and the large one over the world are put together from:
// what lies at its corners is in boneBase. Not on the water, nor in the dark between and under things, whose shapes stay; a red roof shows through.
float3 innevata(float3 c, float2 uv)
{
    const float4 corners = float4((boneBase.xxxx >> uint4(0, 8, 16, 24)) & 255) / 255.0;
    const float2 at = saturate(uv);
    const float lies = lerp(lerp(corners.x, corners.y, at.x), lerp(corners.z, corners.w, at.x), at.y);
    const float light = dot(c, float3(0.30, 0.59, 0.11));
    const float water = smoothstep(0.03, 0.11, c.b - c.r) * smoothstep(-0.05, 0.01, c.b - c.g);
    const float takes = smoothstep(0.06, 0.34, light) * (1.0 - water) * (1.0 - 0.30 * smoothstep(0.08, 0.22, c.r - c.g));
    const float3 snow = min(float3(0.80, 0.85, 0.93) * (0.50 + 0.85 * light), 0.97);
    return lerp(c, snow, 0.86 * lies * takes);
}

// [UI] MapInk: one of those pictures (256 by 256) as a map maker would have left it: washes of colour on old paper, and ink where light meets dark. A
// place has the colour of the calmest of the four quarters around it, so that grass and tiles become flat and an edge stays one. What the game leaves
// black, around the caves and the cellars, is paper nobody has drawn on. A wood is painted, not drawn: leaf by leaf in ink it was a scrawl.
float4 inInk(float2 uv)      // a: how much of it is ink
{
    static const float3 kLight = float3(0.30, 0.59, 0.11), kPaper = float3(0.93, 0.84, 0.66), kInk = float3(0.23, 0.145, 0.075);
    const float texel = 1.0 / 256.0, reach = 0.62 * texel, low = 0.5 * texel, high = 1.0 - low;
    float3 all = 0.0;
    float share = 0.0;
    float4 lights = 0.0;        // of the quarters: top left, top right, bottom left, bottom right
    [unroll] for (int q = 0; q < 4; ++q)
    {
        const float2 way = reach * float2((q & 1) != 0 ? 1.0 : -1.0, (q & 2) != 0 ? 1.0 : -1.0);
        float3 mean = 0.0;
        float squares = 0.0;
        [unroll] for (int k = 0; k < 4; ++k)
        {
            const float3 c = tex0.SampleLevel(samp0, clamp(uv + way * float2((k & 1) != 0 ? 2.0 : 0.5, (k & 2) != 0 ? 2.0 : 0.5), low, high), 0).rgb;
            const float l = dot(c, kLight);
            mean += 0.25 * c;
            squares += 0.25 * l * l;
        }
        lights[q] = dot(mean, kLight);
        const float calm = 1.0 / (0.001 + 60.0 * max(squares - lights[q] * lights[q], 0.0));
        all += calm * calm * mean;
        share += calm * calm;
    }
    // How much goes on around here, and how green it is: two rings of eight. Among leaves every step is another light; a wall or a roof has a calm side.
    static const float2 kRing[16] = {float2(1.0000, 0.0000), float2(0.9239, 0.3827), float2(0.7071, 0.7071), float2(0.3827, 0.9239), float2(0.0000, 1.0000), float2(-0.3827, 0.9239), float2(-0.7071, 0.7071), float2(-0.9239, 0.3827), float2(-1.0000, 0.0000), float2(-0.9239, -0.3827), float2(-0.7071, -0.7071), float2(-0.3827, -0.9239), float2(-0.0000, -1.0000), float2(0.3827, -0.9239), float2(0.7071, -0.7071), float2(0.9239, -0.3827)};
    float ring[16];
    float3 around = 0.0;
    [unroll] for (int i = 0; i < 16; ++i)
    {
        const float3 there = tex0.SampleLevel(samp0, clamp(uv + ((i & 1) != 0 ? 4.2 : 2.2) * texel * kRing[i], low, high), 0).rgb;
        ring[i] = dot(there, kLight);
        around += ((i & 1) != 0 ? 0.04 : 0.085) * there;
    }
    float busy = 0.0;
    [unroll] for (int j = 0; j < 16; ++j)
    {
        busy += min(abs(ring[j] - ring[(j + 2) & 15]), 0.05) / 0.05 + ((j & 1) != 0 ? 0.0 : min(abs(ring[j] - ring[j + 1]), 0.05) / 0.05);
    }
    const float leaves = smoothstep(0.50, 0.78, busy / 24.0) * smoothstep(0.012, 0.045, around.g - 0.5 * (around.r + around.b));
    const float3 c = lerp(all / share, around, 0.68 * leaves);
    const float light = dot(c, kLight);
    // At the picture's edge a quarter reaches less far: what it lacks is made up for, or the lines would end there.
    const float2 span = (min(uv + 1.25 * reach, high) - max(uv - 1.25 * reach, low)) / (2.5 * reach);
    const float2 slope = 0.5 * float2(lights.y + lights.w - lights.x - lights.z, lights.z + lights.w - lights.x - lights.y) / max(span, 0.5);
    const float water = smoothstep(0.03, 0.11, c.b - c.r) * smoothstep(-0.05, 0.01, c.b - c.g);
    float3 wash = kPaper * min(0.40 + 1.15 * light, 1.02) + 0.62 * (c - light);
    wash = lerp(wash, float3(0.56, 0.68, 0.67) * (0.70 + 0.55 * light), 0.85 * water);
    const float brightest = max(max(lights.x, lights.y), max(lights.z, lights.w)), nothing = smoothstep(0.020, 0.006, brightest);
    const float ink = max(0.92 * smoothstep(0.055, 0.19, length(slope)) * (1.0 - 0.86 * leaves), 0.80 * smoothstep(0.17, 0.05, light) * (1.0 - 0.6 * leaves)) * (1.0 - nothing);
    return float4(saturate(lerp(lerp(wash, 0.80 * kPaper, nothing), kInk, ink)), ink);
}
#endif

float4 psMain(VSOut i) : SV_Target
{
#ifdef GROUND_ONEPASS
    return groundOnePass(i);
#endif
#ifdef SKIN_STREAM
    streamed = unpackDraw(i.drawA, i.drawB, i.drawC);
#endif
#ifdef GROUND_SLOTS
    pixelSlots = i.slots;
#endif
    stage0 = (DRAW.stage0.xxxx >> uint4(0, 8, 16, 24)) & 255;
    stage1 = (DRAW.stage1.xxxx >> uint4(0, 8, 16, 24)) & 255;
    stage0b = uint4(DRAW.alphaArgs & 63, (DRAW.alphaArgs >> 6) & 63, (DRAW.alphaArgs >> 12) & 1, 0);
    stage1b = uint4((DRAW.alphaArgs >> 16) & 63, (DRAW.alphaArgs >> 22) & 63, (DRAW.alphaArgs >> 28) & 1, 0);
    textureFactor = unpackColor(DRAW.textureFactor);
    alphaFunc = DRAW.alpha & 15;
    alphaRef = float((DRAW.alpha >> 8) & 255);
    psFlags = ((DRAW.alpha & 16) != 0 ? FLAG_SPECULARON : 0) | ((DRAW.alpha & 32) != 0 ? FLAG_FILTER2D : 0);
    float4 current = i.diffuse;
#if !defined(LUCE) && !defined(GROUND_ARRAY)
    float4 drawn = 0.0;         // inInk's
#endif
    if (stage0.x > 1)
    {
        float4 texel0 = stage0b.z == 0 ? float4(1, 1, 1, 1)
#ifdef GROUND_ARRAY
            : SAMPLE0(i.uv0);
        // SpriteArrays (this shader with a sprite slice array): coverage from level 0, as below.
        if ((DRAW.alpha & 64) != 0 && stage0b.z != 0)
            texel0.a = bilinearAlpha0(i.uv0);
#else
#ifdef LUCE
            : i.ground.z == KIND_MODEL && i.ground.w > 0.5 ? closely(i.uv0)
#endif
            : (psFlags & FLAG_FILTER2D) != 0 ? filter2D(i.uv0) : SAMPLE0(i.uv0);
        // SpriteMips: the color through the levels, the coverage from level 0 as without them. A level's alpha is the
        // mean of 2x2, so a cutout's edge moves in by up to a texel of level 0 where it meets a transparent one: where
        // two pieces meet (a wall above, its continuation below) a gap opens, a line of what lies behind.
        if ((DRAW.alpha & 64) != 0 && stage0b.z != 0)
            texel0.a = bilinearAlpha0(i.uv0);
#endif
#ifdef MOVES
        if (!ownSheet)          // the water: the picture after this one
            texel0 = lerp(texel0, textureTable[data[DRAW.textureFactor].z].Sample(samp0, i.uv0), asfloat(data[DRAW.textureFactor].x));
#endif
#ifdef LUCE
        if (ownSheet)
            texel0 = ownTexel;
#elif !defined(GROUND_ARRAY)
        [branch] if ((DRAW.alpha & 0x10000) != 0)
        {
            drawn = inInk(i.uv0);
            texel0.rgb = drawn.rgb;
        }
        [branch] if ((DRAW.alpha & 128) != 0)
            texel0.rgb = innevata(texel0.rgb, i.uv0);
#endif
        current = stage(stage0, stage0b, current, i.diffuse, i.specular, texel0);
        if (stage1.x > 1)
        {
            const float4 texel1 = stage1b.z != 0 ? SAMPLE1(i.uv1) : float4(1, 1, 1, 1);
            current = stage(stage1, stage1b, current, i.diffuse, i.specular, texel1);
        }
    }
    if ((psFlags & FLAG_SPECULARON) != 0)
        current.rgb = saturate(current.rgb + i.specular.rgb);
#if !defined(LUCE) && !defined(GROUND_ARRAY)
    // The paper hides more of the world than the game's picture would, the ink nearly all of it: at half and half neither can be read. The dark over
    // what nobody has seen is where the paper ends, brown at its edge, with the world beyond.
    if ((DRAW.alpha & 0x10000) != 0)
        current.a = 1.0 - pow(saturate(1.0 - current.a), lerp(2.7, 5.0, drawn.a));
    [branch] if ((DRAW.alpha & 0x20000) != 0)
        current.rgb = lerp(float3(0.30, 0.20, 0.11), tex1.Load(int3(i.position.xy, 0)).rgb, smoothstep(0.50, 0.92, current.a));
#endif
#ifdef LUCE
    // What stirs covers the pixels of its edge a little more or a little less in every frame. By the game's test, nothing up to a quarter of a
    // pixel and from there on all of it, the tips of the leaves went on and off.
    if (stirs && alphaFunc == 5)
    {
        current.a *= smoothstep(0.08, 0.42, current.a);
        if (current.a < 1.0 / 255.0)
            discard;
        return current;
    }
#endif
    if (!alphaPasses(current.a))
        discard;
    return current;
}

#ifdef LUCE
// Ancaria: the same pixel, and beside its color what the light needs of it (luce.hlsl): the relief (normal x and y in camera
// axes, window glass; its alpha, 1 all over, falls a little where a drawing that opens there covers the pixel), the shape (height over the ground, thickness, kind: 0 ground, up to 1 water, 2 object, 2.25 model, 3 building, whose
// fraction is how far back the middle of that thickness lies: houseVolume) and
// the light it gives off itself. The alpha of each output is its blend factor: relief and shape change only where the
// piece is solid, so a painted shadow leaves them to what lies below; the own light of what is behind goes with coverage.
#define EXTRA_SRCALPHA (1u << 14)       // alphaArgs' spare bits (device.cpp), with EXTRA_ADDITIVE: ... scaled by its alpha
#define EXTRA_RELIEF (1u << 15)         // stage 1 is the relief texture of stage 0
#define EXTRA_OPAQUE (1u << 29)         // no blending: the pixel replaces what was there
#define EXTRA_TINT (1u << 30)           // multiplied with the target: a shadow or a tint, nothing of its own
#define AURA_WIDE 0.62                  // a resistance's light: over what turns away, and at the very edge (aura)
#define AURA_THIN 0.60
#define RELIEF_HEIGHT 2720.0            // relief pixels: what 1 stands for in a relief's height (motore/pacchetto/crea_ancaria.py)

struct LuceOut
{
    float4 color : SV_Target0;
    float4 relief : SV_Target1;
    float4 shape : SV_Target2;
    float4 fire : SV_Target3;
};

#if !defined(SKIN_STREAM) && !defined(GROUND_ARRAY)
#define OWN_SHEETS
// The wind bends a plant: what a pixel shows comes from beside it. How far (coordinates of the sheet), nothing at the foot, the more the
// higher: the drawing's pieces, each with its own rectangle, all move by the same rule, so they stay together to the hair.
static float2 blown = float2(0, 0);
float2 bends(VSOut i)
{
    const bool tree = i.wind.w > 0.0, flower = i.wind.w < -4.0;
    const float art = 2.0 * i.ground.y, high = max(i.wind.x - i.position.y, 0.0) / art;     // the game's pixels over the spot it stands on
    const float u = min(high * (tree ? 1.0 / 400.0 : flower ? 1.0 / 16.0 : 1.0 / 90.0), flower ? 1.2 : 1.6);
    const float leaves = (abs(i.wind.w) - (flower ? 8.0 : 0.0)) * saturate((high - (tree ? 80.0 : 6.0)) * (tree ? 1.0 / 110.0 : 1.0 / 30.0));
    const float wave = sin(i.position.x * (0.165 / art) + high * 0.11 + i.wind.z) * (0.65 + 0.35 * sin(high * 0.23 - i.went.x));      // both by the plant, not by the view: the leaves jumped as it scrolled
    // Who walks through pushes the low part as well, not every stalk as far
    const float aside = i.went.y * saturate(high * (flower ? 1.0 / 14.0 : 1.0 / 46.0)) * (0.72 + 0.28 * sin(2.0 * (i.position.x * (0.165 / art) + i.wind.z - i.went.x) + high * 0.19));
    return float2(-clamp(i.wind.y * u * sqrt(u) + leaves * wave + aside, -6.0, 6.0) / 256.0, 0.0);
}

// A piece of one of Ancaria's sheets (two sizes, the smaller the exact half): sampled at the middle of the pixel (the game's
// coordinates are those of its corner) through both sizes, never beyond the piece: its neighbours on the sheet are
// other drawings. At the game's zoom steps (0.5 and 1 with the 2x art) this gives the texel itself.
// `dx`, `dy`: how far the next pixels are (coordinates), `at` the pixel's middle, `corner` its corner.
float4 texelOf(Texture2D sheet, float4 piece, inout float2 at, float2 corner, float2 dx, float2 dy, out float lod)
{
    uint w, h, levels;
    sheet.GetDimensions(0, w, h, levels);
    const float2 size = float2(w, h);
    const float texels = max(length(dx * size), length(dy * size));
    [branch] if (FINE < 1.0)
        at = oneTexel(at * size, texels) / size;
    lod = clamp(log2(max(texels * FINE, 1.0)) - ((DRAW.alphaArgs & EXTRA_SHARP) != 0 ? 0.5 : 0.0), 0.0, levels - 1.0);
    const float low = floor(lod + 1.0 / 256.0), high = min(low + 1.0, levels - 1.0), part = saturate(lod - low);
    const float2 a = 0.5 * exp2(low) / size, b = 0.5 * exp2(high) / size;
    float4 t = sheet.SampleLevel(samp1, clamp(at, piece.xy + a, piece.zw - a), low);
    if (part >= 1.0 / 256.0)
        t = lerp(t, sheet.SampleLevel(samp1, clamp(at, piece.xy + b, piece.zw - b), high), part);
    // From afar a pixel takes in two of the game's. Where a drawing is cut that is half of it and half of nothing, and the
    // next piece only starts with the next pixel: a line of what lies behind. The game looks at one point, the pixel's
    // corner, and never leaves a gap: at least as solid as there. Exactly where the rasterizer looks (1/128 of a pixel after the
    // corner, so never on the edge of a texel at the zoom steps): a hair further, a cut between the two is no longer this
    // drawing's and the next one's quad starts after it, a line through a roof for one place of the camera in 64.
    [branch] if (texels > exp2(low) * (1.0 + 1.0 / 1024.0))
    {
        const float there = sheet.Load(int3(clamp(corner, piece.xy + a, piece.zw - a) * size * exp2(-low), (int)low)).a;
        // Solid only for its corner, a pixel is what lies there: its relief and its light are read there too, for beside the cut there are none.
        if (t.a < 0.55 && there > t.a)
            at = corner;
        t.a = max(t.a, there);
    }
    return t;
}
float4 sheetTexel(VSOut i, out float2 at, out float2 corner, out float lod)
{
    const float2 dx = PER_PIXEL * ddx(i.uv0), dy = PER_PIXEL * ddy(i.uv0);
    at = i.uv0 + blown + (0.5 - 1.0 / 128.0) * (dx * FINE + dy * FINE);
    corner = i.uv0 + blown;
    return texelOf(tex0, i.piece, at, corner, dx, dy, lod);
}
#endif

#ifdef OWN_SHEETS
// The relief's normal as the color is taken: a mix of the four texels around the pixel's middle, without those that have none (0, 0: the
// drawing is cut there). One texel for all a pixel takes in made the light on roofs and walls grainy from afar, and it glittered.
float2 sheetNormal(Texture2D relief, float4 piece, float2 at, int level)
{
    uint w, h, levels;
    relief.GetDimensions((uint)level, w, h, levels);
    const float2 size = float2(w * 0.5, h), low = piece.xy * size, high = piece.zw * size - 1.0, p = at * size - 0.5, f = frac(p);
    float3 sum = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const float2 q = clamp(floor(p) + float2(k & 1, k >> 1), low, high);
        const float2 n = relief.Load(int3((int2)q, level)).rg;
        sum += float3(n, 1.0) * (n.x + n.y > 0.05 ? ((k & 1) != 0 ? f.x : 1.0 - f.x) * (k > 1 ? f.y : 1.0 - f.y) : 0.0);
    }
    return sum.z > 0.01 ? sum.xy / sum.z : float2(0, 0);
}
// Both halves of the relief there: the normal (0, 0: none), the height and the thickness or the light of its own (psLuce).
void reliefOf(Texture2D relief, float4 piece, float2 at, float2 corner, float lod, out float2 n, out float2 r)
{
    n = r = 0;
    const float level = floor(lod + 0.5);
    uint w, h, levels;
    relief.GetDimensions((uint)level, w, h, levels);
    const float2 one = 1.0 / float2(w * 0.5, h);        // the texel the pixel's middle falls in, never a mix: heights jump
    // From afar, where a drawing is cut, that is one beside it, without a relief (0, 0 is no normal): then the pixel's corner.
    for (uint turn = 0; turn < 2 && n.x + n.y < 0.05; ++turn)
    {
        const float2 texel = (floor(clamp(turn ? corner : at, piece.xy + 0.5 * one, piece.zw - 0.5 * one) / one) + 0.5) * one;
        n = relief.SampleLevel(samp1, float2(texel.x * 0.5, texel.y), level).rg;
        r = relief.SampleLevel(samp1, float2(texel.x * 0.5 + 0.5, texel.y), level).rg;
    }
    if (n.x + n.y >= 0.05)
    {
        const float low = floor(lod + 1.0 / 256.0), part = saturate(lod - low);
        float2 mixed = sheetNormal(relief, piece, at, (int)low);
        if (part >= 1.0 / 256.0)
        {
            const float2 more = sheetNormal(relief, piece, at, (int)low + 1);
            mixed = mixed.x + mixed.y < 0.05 ? more : more.x + more.y < 0.05 ? mixed : lerp(mixed, more, part);
        }
        n = mixed.x + mixed.y < 0.05 ? n : mixed;
    }
}
#endif

#ifdef MOVES
// A drawing between two of its pictures (ddrawrhi/moves.h). What it needs lies in `data` from the texture factor on, which no such draw uses for a
// color: how far from the first to the second, how many pieces each has, the sheet of the ways things take, then the pieces. The first texture
// coordinates are places on the drawing, in the game's pixels.
#define MOVES_AT DRAW.textureFactor
static float2 movesNormal = float2(0, 0), movesRest = float2(0, 0);

struct Shown
{
    float4 color;       // its alpha multiplied in
    float2 normal;      // the relief's: (0, 0): none
    float3 rest;        // height, thickness, the light of its own (all 0..1)
};

// What one of its pictures, `count` pieces from `first` on, shows at a place.
Shown pictureAt(uint first, uint count, float2 at, float2 corner, float2 dx, float2 dy)
{
    Shown s = (Shown)0;
    for (uint k = first; k < first + count; ++k)
    {
        const uint4 p = data[k];
        const float2 from = float2((int)(p.x << 16) >> 16, (int)p.x >> 16), to = float2((int)(p.y << 16) >> 16, (int)p.y >> 16);
        if (any(at < from) || any(at >= to))
            continue;
        const float2 lies = float2(p.z & 255, p.z >> 8 & 255), onto = (lies - from) / 256.0;
        const float4 piece = float4(lies, lies + to - from) / 256.0;
        float lod;
        float2 on = at / 256.0 + onto;
        const float4 color = texelOf(textureTable[NonUniformResourceIndex(p.w & 0xFFFF)], piece, on, corner / 256.0 + onto, dx, dy, lod);
        s.color = float4(color.rgb * color.a, color.a);
        if (p.w >> 16 != 0)
        {
            float2 r;
            reliefOf(textureTable[NonUniformResourceIndex(p.w >> 16)], piece, on, corner / 256.0 + onto, lod, s.normal, r);
            s.rest = float3(r.x, r.y > 0.5 ? 24.0 / 510.0 : r.y, saturate((r.y * 255.0 - 132.0) / 123.0));
        }
        break;
    }
    return s;
}

float4 between(VSOut i)
{
    const uint4 head = data[MOVES_AT];
    const float4 map = asfloat(data[MOVES_AT + 1]), lies = asfloat(data[MOVES_AT + 2]);
    const float part = asfloat(head.x);
    const uint a = MOVES_AT + 3, countA = head.y & 255, b = a + countA, countB = head.y >> 8 & 255;
    const float2 right = ddx(i.uv0), down = ddy(i.uv0), dx = right / 256.0, dy = down / 256.0;
    const float2 corner = i.uv0, at = corner + (0.5 - 1.0 / 128.0) * (right * FINE + down * FINE);
    float4 way = 0;         // from half way between the two: to where it was in the first, to where it will be in the second
    if (head.w != 0)
    {
        uint w, h;
        textureTable[head.w].GetDimensions(w, h);
        const float2 one = 1.0 / float2(w, h);
        way = textureTable[head.w].SampleLevel(samp1, map.xy + clamp((at - lies.xy) * lies.z * one, 0.5 * one, map.zw - 0.5 * one), 0);
        way = (way * 255.0 - 128.0) * (2.0 * lies.w / 127.0);
    }
    const float2 back = part * way.xy, on = (1.0 - part) * way.zw;
    const Shown first = pictureAt(a, countA, at + back, corner + back, dx, dy), second = pictureAt(b, countB, at + on, corner + on, dx, dy);
    float4 color = first.color * (1.0 - part) + second.color * part;
    // What moved in from beyond the drawing's edge is in neither: where both pictures are solid there is no hole.
    if (color.a < 0.996 && head.w != 0)
    {
        const float4 here = pictureAt(a, countA, at, corner, dx, dy).color, then = pictureAt(b, countB, at, corner, dx, dy).color;
        const float whole = min(here.a, then.a), missing = whole - color.a;
        if (missing > 0.0)
            color += (here * (1.0 - part) + then * part) * (missing / max(lerp(here.a, then.a, part), 1.0 / 255.0));
    }
    const float2 normals = float2(first.normal.x + first.normal.y > 0.05 ? (1.0 - part) * first.color.a : 0.0,
        second.normal.x + second.normal.y > 0.05 ? part * second.color.a : 0.0);
    const float sum = normals.x + normals.y;
    if (sum > 0.004)
    {
        movesNormal = (first.normal * normals.x + second.normal * normals.y) / sum;
        const float3 rest = (first.rest * normals.x + second.rest * normals.y) / sum;
        movesRest = float2(rest.x, rest.z > 0.004 ? (132.0 + 123.0 * rest.z) / 255.0 : rest.y);
    }
    return color.a > 0.0 ? float4(color.rgb / color.a, color.a) : float4(0, 0, 0, 0);
}
#endif

// A house isn't its front: behind the line it stands on there is a room, and over its walls the roof slants back. For a pixel `high`
// over that line: half of what is solid behind it, and how far behind the line the middle of that lies (target pixels). The
// code (motore/luce/linee_terra.py): depth 0.55 c^2 (5 bits), walls 0.5 c^2 (6), how steep the roof is (2), in the game's pixels.
float2 houseVolume(uint code, float high, float unit)
{
    const float c = (float)(code & 31), w = (float)(code >> 5 & 63), deep = 1.1 * c * c * unit;
    const float back = clamp((high - w * w * unit) * float4(1.0, 0.4, 0.23, 0.14)[code >> 11 & 3], 0.0, deep);
    return float2(0.5 * (deep - back) + 10.0 * unit, 0.5 * (deep + back));
}

#ifndef GROUND_ARRAY
#include "eyes.hlsl"

// The veins of the Bracerta (render/mounts.h, embers): what is painted glowing glows, the hotter the more. The upper fifth of its picture is
// its saddle, with gold and red of its own.
float3 embersGlow(float2 uv)
{
    const float3 painted = tex0.Sample(samp0, uv).rgb;
    const float hot = saturate((painted.r - 0.55) * 3.5) * saturate((painted.r - painted.b - 0.35) * 4.0);
    return painted * (0.75 * hot * step(0.2, frac(uv.y)));
}

// What the merchant with the wagon has of cold fire (WorldLight::stranger): his eyes, the flame in his lantern, the stones on his clasps.
float3 coldGlow(float2 uv)
{
    const float3 painted = tex0.Sample(samp0, uv).rgb;
    const float cold = min(painted.g, painted.b);
    return painted * (saturate((cold - painted.r - 0.16) * 4.0) * saturate(cold * 1.6 - 0.2));
}

// The eyes the game has painted burning, a wolf's, a goblin's, a demon's: in the dark they shine, in their own color. They go out as their
// owner falls to the ground.
float3 eyesShine(VSOut i, float3 painted)
{
    const float2 right = ddx(i.uv0), down = ddy(i.uv0);
    const uint what = (uint)(i.wind.y + 0.5), line2 = (what >> 5) * 2;
    if (line2 == 0 || (what & 31) == 0)
        return 0;
    if (line2 == 126)
        return embersGlow(i.uv0) * ((float)(what & 31) / 31.0);
    if (line2 == 124)
        return coldGlow(i.uv0) * ((float)(what & 31) / 31.0);
    const float4 at = kEyes[line2 - 2], round4 = kEyes[line2 - 1];
    float2 off = frac(i.uv0) - at.xy, turned = float2(1, 1);
    if (at.z > 0.0 && off.x + at.x < at.z)
    {
        off.x = 2.0 * (at.z - at.x) - off.x;
        turned.x = -1.0;
    }
    const float2x2 circle = float2x2(round4.xy, round4.zw);
    const float2 from = mul(circle, off);
    const float far = length(from);
    // How much of the ellipse a pixel is, on the line from its middle: a soft edge of one pixel.
    const float2 way = from / max(far, 1e-4);
    const float pixel = length(float2(dot(way, mul(circle, right * turned)), dot(way, mul(circle, down * turned))));
    const float shows = saturate((1.15 - far) / max(pixel, 0.3) + 0.5);
    if (shows <= 0.0)
        return 0;
    uint w, h, levels;
    tex0.GetDimensions(0, w, h, levels);
    float3 own = tex0.SampleLevel(samp0, at.xy, log2(max((float)w / length(round4.zw), 1.0))).rgb;
    own /= max(max(own.r, own.g), max(own.b, 0.2));
    const float open = smoothstep(0.65, 1.0, i.normal.w / (2.0 * i.ground.y * at.w));
    return own * own * ((0.4 + 0.6 * max(painted.r, max(painted.g, painted.b))) * shows * open * (float)(what & 31) / 31.0);
}
#endif

#ifndef GROUND_ARRAY
// [Render] Aura: who resists blows, fire, magic or poison has a thin light along the outline, in the game's own color for each. The more a
// surface turns away from the viewer the more it shines, so the body stays as it is painted. It breathes, two seconds a breath; more than one
// element pass up the body one after the other, eight seconds a round, so each of them can be told.
// After the Energy Aura of SacredEngineRemake, Copyright (c) 2026 Aytac Kayadelen, MIT (THIRD-PARTY.txt).
static const float3 kElements[4] = { float3(0.75, 0.75, 1.0), float3(1.0, 0.376, 0.251), float3(0.376, 0.251, 1.0), float3(0.251, 1.0, 0.251) };

float3 aura(uint what, float facing, float high)
{
    const uint which = what & 15, many = countbits(which);
    const float when = (float)(what >> 4) / 1024.0, at = frac(high / 96.0 - when) * (float)many;
    float3 color = 0;
    float turn = 0.5;
    for (uint e = 0; e < 4; ++e)
    {
        if ((which >> e & 1) == 0)
            continue;
        const float away = abs(at - turn);
        color += kElements[e] * (many == 1 ? 1.0 : smoothstep(1.0, 0.0, min(away, (float)many - away)));
        turn += 1.0;
    }
    const float edge = saturate(1.0 - facing), square = edge * edge;
    return color * ((AURA_WIDE * square + AURA_THIN * square * square * square) * (0.9 + 0.1 * sin(when * 25.1327412)));
}
#endif

#ifdef SKIN_STREAM
// A weapon that holds an element, or is one of a kind (world_light.cpp, blade): it shines along its metal in that color, in tongues that run over it and never come
// back the same, more on its edges; what it gives off lights the ground, the hand that holds it and whoever stands near (luce.hlsl). what: which, 3 bits, and above
// them where in its 256 seconds it is, 1/64 each.
static const float3 kBlades[6] = { float3(1.0, 0.42, 0.10), float3(0.30, 0.55, 1.0), float3(0.24, 0.64, 0.16), float3(0.66, 0.70, 0.88), float3(1.0, 0.80, 0.38), float3(0.45, 1.0, 0.62) };
float wisp(float2 p)
{
    const float2 i = floor(p), f = frac(p), s = f * f * (3.0 - 2.0 * f);
    const float4 h = frac(sin(float4(dot(i, float2(127.1, 311.7)), dot(i + float2(1, 0), float2(127.1, 311.7)), dot(i + float2(0, 1), float2(127.1, 311.7)), dot(i + 1.0, float2(127.1, 311.7)))) * 43758.5453);
    return lerp(lerp(h.x, h.y, s.x), lerp(h.z, h.w, s.x), s.y);
}
float3 bladeShines(uint what, float2 uv, float facing, float metal, float3 painted)
{
    const uint which = (what & 7) - 1;
    const float t = (float)(what >> 3) / 64.0;
    const float a = wisp(uv * 9.0 + float2(0.35 * t, -0.9 * t)), b = wisp(uv * 21.0 + float2(-0.5 * t, 1.1 * t));
    const float runs = smoothstep(0.50, 1.0, 0.62 * a + 0.38 * b + 0.18), edge = pow(saturate(1.0 - facing), 2.0);
    return kBlades[min(which, 5u)] * (saturate(0.25 + metal) * (0.05 + 0.52 * runs) * (0.45 + 0.9 * dot(painted, float3(0.3, 0.6, 0.1))) + 0.26 * edge);
}
#endif

#ifdef OWN_SHEETS
float dice(int2 v)
{
    uint h = (uint)v.x * 1597334677u ^ (uint)v.y * 3812015801u;
    h = (h ^ h >> 15) * 2246822519u;
    return (float)(h >> 8) / 16777215.0;
}
float cloudy(float2 p)          // 0..1, smooth, the same for the same place
{
    const float2 f = frac(p), s = f * f * (3.0 - 2.0 * f);
    const int2 c = (int2)floor(p);
    return lerp(lerp(dice(c), dice(c + int2(1, 0)), s.x), lerp(dice(c + int2(0, 1)), dice(c + int2(1, 1)), s.x), s.y);
}
// The water's edge. The game lets it fade over a whole tile: the land and the water are one, but the grass far up the bank is in a blue haze. Here it
// thins out to nothing over half of one, uneven like the ground and never still: the small waves run up the bank and back. A line there, with a wet
// rim along it, looked drawn in ink, on the sand above all (25/12). deep: the game's alpha, how deep it is.
// slope: how fast it deepens, per pixel. A bank that falls off within a tile is as rough as a flat one: the edge wanders by pixels, not by depth.
float bank(VSOut i, float deep, float slope)
{
    const float wide = clamp(16.0 * slope, 0.085, 0.36);
    if (deep > 0.46 + 1.1 * (wide - 0.085))
        return deep;
    const float2 p = (i.position.xy + i.wind.xy) / i.ground.y * float2(1.0, 2.0);     // the ground's plane, in the pixels of the 2x art
    const float laps = sin(i.wind.z * 0.9 + 12.6 * cloudy(p / 330.0)) + 0.5 * sin(i.wind.z * 1.7 + 12.6 * cloudy(p / 150.0 + 9.0));
    const float lies = 0.125 + 0.55 * (wide - 0.085) + wide * (cloudy(p / 52.0) - 0.5) + 0.59 * wide * (cloudy(p / 17.0 + 40.0) - 0.5) + 0.012 * laps;
    const float soft = clamp(12.0 * slope, 0.11, 0.19), in_ = smoothstep(lies - soft, lies + soft, deep);
    return deep * lerp(0.30, 1.0, in_);
}
#endif

#ifndef GROUND_ARRAY
// What a character's texture shows as a shape (figures.h): the normal turned by its slope, which is how much higher the next texel lies along the
// texture's two axes. Where those run on the surface is told by how they change from pixel to pixel (Mikkelsen's surface gradients): the models
// need bring nothing for it, and a texture turned or mirrored is right too.
#define WORN 1.8
float3 worn(float3 n, float2 slope, float2 right, float2 down)
{
    const float3 x = float3(1, 0, 0) - n.x * n, y = float3(0, 1, 0) - n.y * n;
    const float3 u = x * right.x - y * down.x, v = x * right.y - y * down.y;
    const float most = max(dot(u, u), dot(v, v));
    return most > 1e-14 ? normalize(n - (u * slope.x + v * slope.y) * (WORN * rsqrt(most))) : n;
}
#endif

// How far a character's pixel went, in one half float (luce.hlsl's andato): 87 steps to each side, of a fiftieth of a pixel at first, of one at 25;
// 0: too far, or not known. Which of the two steps about it falls to chance, others in every frame: a figure is put together from
// many, and what they all round the same way would smear it. Where: the place on the texture, which no two frames have alike.
float packed(float2 went, float2 where)
{
    const float2 l = log2(1.0 + 2.0 * abs(went)) * (87.0 / log2(1.0 + 2.0 * 25.0));
    if (max(l.x, l.y) > 86.0)
        return 0;
    uint2 h = asuint(where) * uint2(0x9E3779B1, 0x85EBCA6B);
    h = (h ^ (h.yx >> 15)) * 0x2C1B3C6D;
    h ^= h.yx >> 12;
    const uint2 steps = (uint2)floor(l * sign(went) + 87.0 + float2(h >> 8) / 16777216.0);
    return f16tof32(1024 + steps.x * 175 + steps.y);
}

#ifndef SKIN_STREAM
// The game opens what is drawn in front of the hero, and of whoever goes with him, about them. It makes a piece's corners fade; here it is round and
// soft wherever the pieces are cut. How much of the drawing is left at a pixel, 0..1.
float leftOf(float2 at)
{
    float left = 1.0;
    [loop] for (uint k = 0; k < OPENINGS; ++k)
    {
        const float4 o = opening(k);
        if (o.z <= 0.0)
            break;
        const float2 d = (at - o.xy) / o.z;
        left = min(left, lerp(o.w, 1.0, smoothstep(0.12, 1.0, length(d))));
    }
    return left;
}
#define OPENS 0.30      // with less of it left than that, the light is that of what lies behind; up to the whole of it, it goes over (luce.hlsl, faiPrepara)
#ifdef OWN_SHEETS
// The drawings reach half of the game's pixels over one another, so that no gap shows where a wall is cut into slices. Seen through, those halves lay
// twice over what is behind: a line down every cut. There a pixel is a drawing's only if the game's own pixel at its corner is: the four texels it is
// made of now, whose mean is 1 inside and 0.53 beyond a straight cut. Nor is it if the drawing only begins in it (world_statics.cpp, from afar).
float ownsPixel(Texture2D sheet, float4 piece, float2 corner)
{
    if (corner.x < piece.x - 1e-5 || corner.y < piece.y - 1e-5)
        return 0.0;
    uint w, h;
    sheet.GetDimensions(w, h);
    const float2 size = float2(w, h);
    const int2 p = (int2)clamp(corner * size, piece.xy * size + 0.5, piece.zw * size - 0.5) & ~1;
    float sum = 0;
    [unroll] for (int k = 0; k < 4; ++k)
        sum += sheet.Load(int3(p + int2(k & 1, k >> 1), 0)).a;
    return sum > 4.0 * 0.65 ? 1.0 : 0.0;
}
#endif
#endif

LuceOut psLuce(VSOut i)
{
    LuceOut o;
#ifdef OWN_SHEETS
    if (i.wind.w != 0.0)
    {
        // The quad is wider than its piece (world_statics.cpp): the pixel is this piece's only where what it shows is.
        blown = bends(i);
        stirs = true;
        const float x = i.uv0.x + blown.x;
        if (x < i.piece.x - 1e-5 || x >= i.piece.z + 1e-5)
            discard;
    }
    float2 sheetAt = i.uv0, sheetCorner = i.uv0;
    float sheetLod = 0;
#ifdef MOVES
    ownSheet = data[MOVES_AT].y != 0;
    stirs = stirs || ownSheet;
    if (ownSheet)
        ownTexel = between(i);
#else
    if ((DRAW.alphaArgs & EXTRA_RELIEF) != 0 && i.ground.z > 0.5 && i.ground.z != KIND_WATER && i.ground.z != KIND_MODEL)
    {
        ownTexel = sheetTexel(i, sheetAt, sheetCorner, sheetLod);
        ownSheet = true;
    }
    else
        i.uv0 += blown;
#endif
#endif
    // One up to 250 says how much of a drawing is there: what comes and goes at the edge of what the game has loaded (render/far_tiles.h).
    const float there = i.ground.z > 0.5 && i.ground.z != KIND_MODEL && i.ground.z != KIND_WATER && i.diffuse.a < 251.0 / 255.0 ? i.diffuse.a * (255.0 / 250.0) : 1.0;
    if (there < 1.0)
        i.diffuse.a = 1.0;
    o.color = psMain(i);
#ifdef OWN_SHEETS
    const float slope = length(float2(ddx(o.color.a), 0.5 * ddy(o.color.a))) * i.ground.y;
    if (i.ground.z == KIND_WATER && i.ground.x > 500.0)
        o.color.a = lerp(o.color.a, bank(i, o.color.a, slope), saturate(i.normal.w));
#endif
    float left = 1.0;
    bool stays = true;      // its shape, for the light: the same in every square of two by two pixels, as the light works at half the size
#ifndef SKIN_STREAM
    [branch] if (there < 1.0)
    {
        left = there;
        // Its shape and its shadow in squares, more and more of them.
        stays = there > frac(52.9829189 * frac(dot(floor(i.position.xy * 0.5), float2(0.06711056, 0.00583715)))) * 0.98 + 0.01;
        o.color.a *= left;
#if defined(OWN_SHEETS) && !defined(MOVES)
        [branch] if (ownSheet)
            o.color.a *= lerp(1.0, ownsPixel(tex0, i.piece, sheetCorner), saturate((1.0 - left) * 5.0));
#endif
    }
    // A drawing the hero may be behind says so with an alpha of 254 (render/world_statics.cpp).
    if (i.ground.z > 0.5 && i.ground.z != KIND_MODEL && i.ground.z != KIND_WATER && abs(i.diffuse.a * 255.0 - 254.0) < 0.25)
    {
        left = leftOf(i.position.xy);
        stays = leftOf(floor(i.position.xy * 0.5) * 2.0 + 1.0) > OPENS;
        o.color.a = saturate(o.color.a * (255.0 / 254.0)) * left;
#if defined(OWN_SHEETS) && !defined(MOVES)
        [branch] if (ownSheet && left < 0.998)
            o.color.a *= lerp(1.0, ownsPixel(tex0, i.piece, sheetCorner), saturate((1.0 - left) * 5.0));
#endif
    }
#endif
    o.relief = float4(0, 0, 0, 0);
    o.shape = float4(0, 0, 0, 0);
    const float cover = (DRAW.alphaArgs & EXTRA_OPAQUE) != 0 ? 1.0 : o.color.a;
    o.fire = float4(0, 0, 0, cover);
    if ((DRAW.alphaArgs & EXTRA_TINT) != 0)
    {
        o.fire.a = 0;
        return o;
    }
    if ((DRAW.alphaArgs & EXTRA_ADDITIVE) != 0)
    {
        o.fire = float4(o.color.rgb * ((DRAW.alphaArgs & EXTRA_SRCALPHA) != 0 ? o.color.a : 1.0), 0);
        o.color = float4(0, 0, 0, 0);
        return o;
    }
    const uint kind = (uint)(i.ground.z + 0.5);
    const bool house = kind == KIND_HOUSE || kind == KIND_HOUSE_SHINES;
    float own = kind == KIND_LAVA ? 1.0 : 0.0;
    if (kind == KIND_LAVA && i.ground.x > 3000.0)       // a face with eyes that burn (world_statics.cpp, drawMiniature)
        own = saturate(6.0 * (o.color.r - 1.6 * max(o.color.g, o.color.b)));
#ifdef OWN_SHEETS
    // Twice as wide as the sheet (crea_ancaria.py). Left: the normal's x and y. Right: the height over the spot where the
    // drawing meets the ground in this column (the tile's row if that is lower: roofs and signs don't touch the ground), and
    // the thickness (up to 127, two relief pixels each) or, from 128 on, a building's window glass or how much it shines by itself.
    float2 n = 0, r = 0;
    if (ownSheet)
    {
#ifdef MOVES
        n = movesNormal;
        r = movesRest;
#else
        reliefOf(tex1, i.piece, sheetAt, sheetCorner, sheetLod, n, r);
#endif
        if (kind != KIND_HOUSE && kind != KIND_LAVA)
            own = saturate((r.y * 255.0 - 132.0) / 123.0);
    }
#endif
    if (own > 0.0)
    {
        // As much of it as shows: a flame's sheet holds specks that are all but transparent around it, and they burned like the flame.
        o.fire = float4(o.color.rgb * (0.8 * own * cover), cover);
        o.color.rgb *= 1.0 - 0.8 * own;     // it shines: the light around it, its own above all, hardly shows on it
    }
    if (kind == KIND_FLAT || kind == KIND_DECK || kind == KIND_ROOM)
    {
        // Something upright painted for the ground, a cave's mouth: its own relief, turned from the camera's axes to the ground's (shapeOf).
        float2 shape = 0;
#ifdef OWN_SHEETS
        const bool upright = kind == KIND_FLAT && i.glow > 0.5 && ownSheet && n.x + n.y > 0.05, small = !ownSheet;
        if (upright)
        {
            n = n * (255.0 / 127.0) - 128.0 / 127.0;
            shape = float2(n.x, n.y * 0.5 - sqrt(saturate(1.0 - dot(n, n))) * 0.866);
        }
#else
        const bool upright = false, small = false;
#endif
        o.relief = float4(shape, own, cover);   // ground, whatever it lies on: a pier isn't the water under it
        // The ground's thickness: something is painted on it. Less for what has no relief of its own, the flowers, mushrooms and pebbles
        // strewn about: snow lies between them, not on all of them (luce.hlsl, imbiancaTerra).
        o.shape = float4(0, kind == KIND_FLAT && !upright ? (small ? 0.4 : 1.0) : 0, kind == KIND_FLAT ? 0 : kind == KIND_DECK ? -1 : -2, cover);
        return o;
    }
    if (kind == 0 || kind == KIND_LAVA)
    {
        if (kind == KIND_LAVA && i.ground.x < -100.0)
            o.shape = float4(0, 2, 0, cover);       // lava and no flame (world_statics.cpp): ground where no snow comes to lie
        else if (i.ground.z < -0.5)
            o.shape.a = cover;      // a particle: nothing but that it moves (device.cpp writes this channel alone)
        return o;
    }
    const float y = i.position.y - 0.5;
    if (kind == KIND_WATER)
    {
        // Mud (100): a thick liquid, little of the water's mirror and waves. Else 1000 and what its depth counts for (world_light.cpp, stillWater)
        const bool mud = i.ground.x < 500.0;
        // Below zero: it is but a film, with no bank to be wet and no foam (luce.hlsl, velo).
        o.shape = float4(mud ? 0.0 : lerp(-1.0, (i.ground.x - 1000.0) * 0.01, saturate(i.normal.w)), 0, mud ? 0.3 : 1, cover);
        o.relief = float4(0, 0, 0, 0);
        return o;
    }
    // A window drawn once more (render/panes.h) only says how dark it is. The color is there: a wall seen through isn't to get thicker.
    const bool again = kind == KIND_HOUSE && i.glow > 0.0;
    if (again && (DRAW.alphaArgs & EXTRA_OPAQUE) == 0)
        o.color.a = o.fire.a = 0;
#ifndef SKIN_STREAM
    const float solid = cover > (again ? 0.5 : 0.55) * left && stays ? 1.0 : 0.0;
#else
    const float solid = cover > (again ? 0.5 : 0.55) ? 1.0 : 0.0;
#endif
    if (kind == KIND_MODEL)
    {
        float3 n = normalize(i.normal.xyz);
        float stuff = 0;            // luce.hlsl's `lustro`: what it is made of, in steps of 1/512 from 5 on (32 each for what is worn, skin, hair); 0: not known
#ifndef GROUND_ARRAY
        const float facing = abs(n.z);
        if ((DRAW.alphaArgs & EXTRA_RELIEF) != 0)
        {
            const float4 wears = tex1.Sample(samp1, i.uv0);
            n = worn(n, wears.rg * (255.0 / 127.0) - 128.0 / 127.0, ddx(i.uv0), ddy(i.uv0));
            const float bare = wears.a * (510.0 / 255.0) - 1.0, much = saturate((abs(bare) - 0.20) / 0.70);
            stuff = (5.0 + (much > 0.0 ? (bare > 0.0 ? 32.0 : 64.0) + round(31.0 * much) : round(31.0 * wears.b))) / 512.0;
        }
#endif
        o.relief = float4(n.xy, i.wind.x, solid);       // where others have their window glass: how much snow stays on it (luce.hlsl, spolvera); -1: a chest
        // Where others have their thickness: how far it went; below zero whoever walks, who is drawn where it is, between the pixels (luce.hlsl, cammina)
        const float gone = i.ground.w > 0.5 ? packed(i.went, i.uv0) : 0.0;
        const bool walks = abs(i.ground.w - 0.5) > 1.0;
        o.shape = float4(max(i.normal.w, 0.0), walks ? -(gone > 0.0 ? gone : f16tof32(31700)) : gone, 2.25 + stuff, solid);
        o.fire = float4(o.color.rgb * (i.glow * cover), cover);
#ifndef GROUND_ARRAY
        o.fire.rgb += eyesShine(i, o.color.rgb) * (0.95 * cover);
#ifdef SKIN_STREAM
        if (i.wind.w > 0.5)
        {
            const float3 light = bladeShines((uint)(i.wind.w + 0.5), i.uv0, facing, smoothstep(5.0 + 12.0, 5.0 + 31.0, stuff * 512.0), o.color.rgb) * cover;
            o.fire.rgb += light;
            o.color.rgb += light * 0.5 * (1.0 - saturate(o.color.rgb));
        }
#endif
        if (i.wind.z > 0.5)
        {
            // By night it shines, by day it colors what the sun shows.
            const float3 light = aura((uint)(i.wind.z + 0.5), facing, i.normal.w / (2.0 * i.ground.y)) * cover;
            o.fire.rgb += light;
            o.color.rgb += light * (1.0 - saturate(o.color.rgb));
        }
#endif
        return o;
    }
    const float unit = i.ground.y;      // target pixels per relief pixel
#ifdef OWN_SHEETS
    if (ownSheet)
    {
        const float stands = y + r.x * RELIEF_HEIGHT * unit;
        const bool leans = i.ground.z > (float)kind + 0.125 && i.went.y > 0.5;
        const float row = leans ? (i.went.y > 1.5 ? y : stands) + i.went.x : i.ground.x > 0.5 * LOWER ? stands + (i.ground.x - LOWER) : max(i.ground.x, stands);
        const bool foot = house && i.ground.w > 16383.5;    // WorldLight::kFoot (luce.hlsl, suolo)
        const bool rocks = house && ((uint)(i.ground.w + 0.5) & 8192) != 0;    // WorldLight::kRocks, for the snow (luce.hlsl, imbiancaCosa): glass below zero
        float glass = kind == KIND_HOUSE ? saturate((r.y * 255.0 - 128.0) / 127.0) * (1.0 - i.glow) : house ? 0.0 : own;    // embers in a thing: the snow stays away
        if ((rocks || foot) && glass < 0.01)
            glass = !foot ? -1.0 : rocks ? -0.9 : -0.48;
        else if (kind == KIND_HOUSE_SHINES)
            glass = -0.45 * own;    // no window: what it gives off itself (luce.hlsl, suaLuce)
        o.relief = float4(n * (255.0 / 127.0) - 128.0 / 127.0, glass, solid);
        o.shape = float4(max(row - y, 0.0), (house ? 140.0 : r.y > 0.5 ? 24.0 : r.y * 510.0) * unit, house ? 3.0 : i.ground.w > 8190.5 ? 2.0957 : i.ground.w > 8000.0 ? 2.0918 : i.ground.w > 7900.0 ? 2.0879 : leans ? 1.95 : 2.0 + min(i.ground.w * 0.0004, 0.085), solid);
        if (house && i.ground.w > 0.5)
        {
            const float2 volume = houseVolume((uint)(i.ground.w + 0.5) & 8191, o.shape.x, unit);
            o.shape.y = min(volume.x, 4000.0);
            o.shape.z = 3.0 + min(volume.y / (1200.0 * unit), 0.998);
        }
    }
    else
#endif
    {
        o.relief = float4(0, 0, 0, solid);
        o.shape = float4(i.ground.x > 0.5 * LOWER ? 0.0 : max(i.ground.x - y, 0.0), (house ? 140.0 : 24.0) * unit, house ? 3 : 2, solid);
    }
#ifndef SKIN_STREAM
    if (left < 0.998)
        o.shape.y = 4096.0 + min(o.shape.y, 4000.0);        // for the light: something lies behind it (luce.hlsl, apre)
    // With less than that nothing of it is there for the light but this mark: something is drawn over the pixel (luce.hlsl, Varchi).
    if (!stays && cover > 0.55 * left)
        o.relief = float4(0, 0, 0, 0.04);
#endif
    if (i.ground.z > (float)kind + 0.125)
        o.shape.y = -max(o.shape.y, 0.5);       // KIND_INSIDE: a thickness below zero
    return o;
}

// A figure laid down on the ground (device.cpp, drawShades), for luce.hlsl's SfumaSagome: how much of the sun it keeps from there, in three parts by how high up what
// does it is (the feet, the legs, the rest: the higher, the softer its shadow); and, straight down, how near the ground it is. Never nothing: the light asks there who
// was drawn.
// Beside it (Luce::tall), how high up what is nearest to the sun there is: what of a character lies lower on the same ray is in its shadow, his own or another's
// (luce.hlsl's Addosso).
#ifdef SHADE
struct ShadeOut
{
    float4 parts : SV_Target0;
#if SHADE == 1
    float high : SV_Target1;
#endif
};
ShadeOut psShade(VSOut i)
{
    ShadeOut o;
    const float seen = psMain(i).a, there = (DRAW.alphaArgs & EXTRA_OPAQUE) != 0 ? 1.0 : seen, high = i.normal.w;
#if SHADE > 1
    const float near = saturate(1.0 - high / 64.0);
    o.parts = float4(0, 0, 0, there * (0.06 + 0.94 * near * near));
#else
    const float legs = saturate(high / 30.0), rest = saturate((high - 30.0) / 60.0);
    o.parts = float4(there * float3(1.0 - legs, legs - rest, rest), 0);
    o.high = there > 0.5 ? max(high, 0.0) + 1.0 : 0.0;
#endif
    return o;
}
#endif

// What an open house hides, its front and its roof (Luce::kHidden): only their shape, on a target of half the size, where a pixel is the one of four that
// the light looks at (luce.hlsl, prepara). What is seen all the same and stands before them says so with its alpha (render/world_statics.cpp), here with 16 more.
#ifdef HIDDEN
float4 psHidden(VSOut i) : SV_Target0
{
    i.position.xy = floor(i.position.xy) * 2.0 + 0.5;
    float4 shape = psLuce(i).shape;
    shape.z += abs(i.diffuse.a * 255.0 - 252.0) < 0.25 ? 16.0 : 0.0;
    return shape;
}
#endif
#endif

#ifdef GROUND_WALL
// The ground under Ancaria's light: the game paints its cliffs on flat tiles, so beside the color what shape that shows (shapeOf) and, in
// the relief's third channel, below 0, how much it shines when it is wet (surface()), blended as the color is. Above 0 is the light of its own
// of what is painted on the ground (psLuce).
struct GroundOut
{
    float4 color : SV_Target0;
    float4 relief : SV_Target1;
};

GroundOut psGround(VSOut i)
{
    GroundOut o;
#ifdef GROUND_ONEPASS
    steep = i.wall;
    o.color = groundOnePass(i);
    o.relief = float4(shown, min(steep, 0), 1);
#else
    o.color = psMain(i);        // a layer more than the quad of its tile holds
    o.relief = float4(shapeOf(0, i.uv0, ddx(i.uv0), ddy(i.uv0)), min(i.wall, 0), o.color.a);
#endif
    return o;
}
#endif
