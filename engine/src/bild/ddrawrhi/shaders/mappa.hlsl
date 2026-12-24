// mappa.hlsl - la mappa del mondo a tutto schermo (tasto M): il foglio dipinto di Ancaria, 4 punti per ognuno di quelli del gioco.
// Compilato da tools/re/gen_mappa_shaders.py, usato da ddrawrhi/mappa.cpp.
//
// Il foglio (2048x2816 unità; il nord sono le tessere che il gioco chiama «sotterraneo») è tagliato in 4x6 pezzi da 512 unità
// col bordo ripetuto attorno, così i filtri non trovano giunte. Fino: i pezzi interi, quelli già letti; Grezzo: gli stessi alla misura
// del gioco, che ci sono sempre.

cbuffer Mappa : register(b0)
{
    uint2 dim; float2 origine;          // lo schermo; l'unità del foglio nel suo angolo
    float4 limiti;                      // la parte del foglio che si vede: sinistra, alto, destra, basso
    float scala; uint pronti; float2 riserva;   // pixel per unità; un bit per ogni pezzo fino
};

Texture2DArray<float4> Fino : register(t0);
Texture2DArray<float4> Grezzo : register(t1);
SamplerState fermo : register(s0);
RWTexture2D<unorm float4> UF : register(u0);

static const float LATO = 512, BORDO = 4;       // unità
static const int2 PEZZI = int2(4, 6);

[numthreads(8, 8, 1)] void MappaFoglio(uint2 id : SV_DispatchThreadID)
{
    if (any(id >= dim))
    {
        return;
    }
    float2 p = origine + (float2(id) + 0.5) / scala;
    if (any(p < limiti.xy) || any(p >= limiti.zw))
    {
        UF[id] = float4(0, 0, 0, 1);
        return;
    }
    int2 k = clamp(int2(floor(p / LATO)), 0, PEZZI - 1);
    float2 uv = (p - k * LATO + BORDO) / (LATO + 2 * BORDO);
    int n = k.y * PEZZI.x + k.x;
    bool c = (pronti >> n & 1) != 0;
    float w, h, e, l;
    if (c)
    {
        Fino.GetDimensions(0, w, h, e, l);
    }
    else
    {
        Grezzo.GetDimensions(0, w, h, e, l);
    }
    // Quanti punti del pezzo per un pixel; un quarto di livello più nitido del dovuto.
    float livello = clamp(log2(w / (LATO + 2 * BORDO) / scala) - 0.25, 0, l - 1);
    float3 o = c ? Fino.SampleLevel(fermo, float3(uv, n), livello).rgb : Grezzo.SampleLevel(fermo, float3(uv, n), livello).rgb;
    UF[id] = float4(o, 1);
}
