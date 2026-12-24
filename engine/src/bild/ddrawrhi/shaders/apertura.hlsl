// apertura.hlsl - i due marchi con cui si apre Sacred, Ascaron e Nvidia (22/12/2026): non un filmato, ma la stessa scena disegnata dal vivo
// alla risoluzione e alla frequenza dello schermo, di qualunque forma. I tempi sono quelli dei filmati originali (il loro suono resta).
// Compilato da tools/re/gen_luce_shaders.py, usato da ddrawrhi/apertura.cpp.
//
// Ogni marchio scrive due quadri: la luce (Luce, lineare, senza limite: fiamma, scintille, bagliori) e quel che è dipinto (Arte, gamma dello
// schermo, già moltiplicato per quanto copre). Dalla luce nasce l'alone, a livelli; alla fine si mettono insieme, e il dipinto resta esatto.

cbuffer Film : register(b0)
{
    uint2 dim; float S; float t;                    // lo schermo; pixel per unità del filmato; secondi dall'inizio
    float2 cen; float2 mezzo;                       // il pixel del centro; metà schermo in unità
    float4 camera;                                  // Ascaron: scala, x, y, -
    float4 piega;                                   // Ascaron: la prospettiva x, y
    float4 v[8];                                    // gli inviluppi (apertura.cpp)
    float4 anello[3];                               // Nvidia: le colonne della rotazione dell'anello d'argento
    float4 disco[3];                                // e di quella dei dischi
    uint4 conta;                                    // x: quante scintille; y: quale marchio (0 Ascaron, 1 Nvidia)
    float4 sc[512];                                 // due per scintilla: da x, y a x, y; raggio, età del calore, forza
};
cbuffer Passo : register(b1) { float4 par; };

Texture2D<float4> T0 : register(t0);
Texture2D<float4> T1 : register(t1);
Texture2D<float4> T2 : register(t2);
Texture2D<float4> T3 : register(t3);
Texture2D<float4> T4 : register(t4);                // le nuvole ripetibili
Texture2D<float4> T5 : register(t5);                // alla fine: il drago e il suo rilievo
Texture2D<float4> T6 : register(t6);
SamplerState fermo : register(s0);
SamplerState gira : register(s1);
SamplerState fino : register(s2);                   // anisotropo
RWTexture2D<float3> ULuce : register(u0);
RWTexture2D<unorm float4> UArte : register(u1);

static const float PI2 = 6.28318531;

float3 lineare(float3 c) { return c * (c * (c * 0.305306011 + 0.682171111) + 0.012522878); }
float3 schermo(float3 c) { c = max(c, 0); return max(1.055 * pow(c, 0.416666667) - 0.055, 0); }
float3 mappa(float3 h) { return schermo(1 - exp(-1.35 * max(h, 0))); }          // la luce sullo schermo: il bianco solo dove brucia
float luce3(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)) + 0.35 * c.r; }
float rumore(float2 p) { return T4.SampleLevel(gira, p, 0).r; }
float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float4 caso(float2 p)
{
    float4 q = frac(p.xyxy * float4(0.1031, 0.1030, 0.0973, 0.1099) + float4(0.31, 0.47, 0.71, 0.13));
    q += dot(q, q.wzxy + 33.33);
    return frac((q.xxyz + q.yzzw) * q.zywx);
}

// ------------------------------------------------------------------------------------------------ le scintille
groupshared uint lista[40];
groupshared uint quante;

void raccogli(uint2 gruppo, uint i)                                             // quelle che toccano questi 8x8 pixel
{
    if (i == 0)
    {
        quante = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    float2 a = (float2(gruppo * 8) + 4 - cen) / S;
    for (uint k = i; k < conta.x; k += 64)
    {
        float4 s = sc[2 * k];
        float2 d = a - 0.5 * (s.xy + s.zw);
        float r = 0.5 * length(s.zw - s.xy) + 2.6 * max(sc[2 * k + 1].x, 0.7 / S) + 5.7 / S;
        if (dot(d, d) < r * r)
        {
            uint n;
            InterlockedAdd(quante, 1, n);
            if (n < 40)
            {
                lista[n] = k;
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
}

float3 calore(float eta)                                                        // il colore di ciò che è rovente, da quanti secondi si raffredda
{
    static const float4 C[6] = {float4(9.0, 7.9, 6.4, 0), float4(6.2, 3.5, 0.95, 0.30), float4(4.4, 0.95, 0.035, 0.75), float4(3.1, 0.235, 0.005, 1.4),
        float4(2.3, 0.042, 0.001, 2.3), float4(1.7, 0.012, 0.0004, 3.4)};
    float3 c = C[0].rgb;
    [unroll] for (uint i = 1; i < 6; i++)
    {
        c = lerp(c, C[i].rgb, smoothstep(C[i - 1].w, C[i].w, eta));
    }
    return c;
}

float3 scintille(float2 q)
{
    float3 c = 0;
    uint n = min(quante, 40);
    for (uint i = 0; i < n; i++)
    {
        float4 s = sc[2 * lista[i]], k = sc[2 * lista[i] + 1];
        float2 l = s.zw - s.xy, d = q - s.xy;
        float a = saturate(dot(d, l) / max(dot(l, l), 1e-6));
        d -= l * a;
        float r = max(k.x, 0.7 / S);                                            // mai più sottile di un pixel: si affievolisce, non sfarfalla
        c += calore(k.y) * (k.z * (k.x * k.x) / (r * r) * exp(-dot(d, d) / (r * r)) * (0.25 + 0.75 * a));   // la testa è più viva della coda
    }
    return c;
}

// ------------------------------------------------------------------------------------------------ Ascaron
// t0 Tracciato (distanza dal contorno, istante della penna), t1 Drago, t2 Rilievo, t3 Lettere
// v0: rilievo che affiora, corpo rovente, lampo, pagina bianca; v1: il drago dipinto, fronte delle lettere, passaggio del riflesso, sovraesposizione
// v2: la penna x, y, quanto è viva, la linea
static const float2 REG0 = float2(204, 8), REG = float2(248, 344), SCR0 = float2(116, 120), SCR = float2(432, 152);

float2 campo(float2 e)
{
    float2 u = (e - REG0) / REG, k = T0.SampleLevel(fermo, u, 0).rg;
    float4 g = T0.GatherGreen(fermo, u);                                        // fra due rami l'istante salta: vale il più tardo, non la media
    float dopo = max(max(g.x, g.y), max(g.z, g.w)), prima = min(min(g.x, g.y), min(g.z, g.w));
    return float2((k.x * 2 - 1) * 16, (dopo - prima > 0.02 ? dopo : k.y) * 4);
}
float2 marchio(float2 q)                                                        // dallo schermo (unità dal centro) al marchio
{
    float2 u = (q - camera.yz) / camera.x;
    return u / (1 - dot(piega.xy, u)) + float2(320, 180);
}

[numthreads(8, 8, 1)] void AperturaAscaron(uint2 p : SV_DispatchThreadID, uint2 gruppo : SV_GroupID, uint indice : SV_GroupIndex)
{
    raccogli(gruppo, indice);
    if (any(p >= dim))
    {
        return;
    }
    float2 q = (float2(p) + 0.5 - cen) / S;
    float2 e = marchio(q);                                                      // in unità del filmato (640x360)
    float finezza = 6 / (S * camera.x);                                         // punti del drago per pixel
    float lod = max(log2(finezza) - 0.35, 0);
    float2 ud = (e - REG0) / REG;
    float3 L = 0;
    float4 A = 0;

    float4 d4 = T1.SampleLevel(fermo, ud, lod);
    d4.a *= all(abs(ud - 0.5) < 0.5) ? 1 : 0;
    float3 n = float3(T2.SampleLevel(fermo, ud, max(lod - 1, 0)).rg * 2 - 1, 0);
    n.y = -n.y;
    n.z = sqrt(saturate(1 - dot(n.xy, n.xy)));

    if (v[0].w < 1)
    {
        float3 tinta = lineare(d4.rgb);
        [branch] if (v[2].w > 0)
        {
            // la linea di metallo fuso
            float2 k = campo(e);
            k = t < k.y ? float2(length(e - float2(263.4, 62.4)), 0.12) : k;     // dove non è ancora passata: il capo tondo da cui è partita
            float eta = t - k.y;
            float n1 = rumore(e / 83 + float2(t * 0.05, -t * 0.31)), n2 = rumore(e / 29 + float2(-t * 0.13, -t * 0.83));
            float w = (lerp(0.60, 1.30, smoothstep(0.1, 2.2, eta)) + 0.75 * smoothstep(2.4, 5.0, eta)) * (0.70 + 0.60 * n1);
            float d = abs(k.x + (n2 - 0.5) * 1.1 * smoothstep(2.6, 0.4, eta));  // freme finché è calda
            float acceso = smoothstep(0, 0.05, eta) * v[2].w;
            float3 cal = lerp(calore(eta), float3(7.5, 2.4, 0.22), v[0].y * v[0].y);
            float crosta = smoothstep(0.44, 0.60, rumore(e / 41 + 0.3)) * smoothstep(1.4, 3.0, eta) * (1 - v[0].y);
            float presso = saturate(1 - abs(k.x) / 13);                         // la distanza è nota fino a 16 unità
            L += cal * acceso * (exp(-d * d / (w * w)) * (1 - 0.62 * crosta) + 0.13 * exp(-d / (2.2 * w)) * presso * presso);

            // le fiammelle che ne salgono
            [unroll] for (uint i = 1; i <= 4; i++)
            {
                float h = i * 2.7 * (0.55 + 0.9 * n1);
                float2 o = e + float2((rumore(float2(e.x / 53 + i * 0.37, e.y / 71 + t * 0.95)) - 0.5) * 1.9 * h, h);
                float2 kk = campo(o);
                float et = t - kk.y;
                float f = exp(-kk.x * kk.x / (1.0 + 0.22 * h)) * smoothstep(0.03, 0.14, et) * smoothstep(1.9, 0.45, et);
                L += calore(et + 0.25 * i) * (f * v[2].w * 0.55 / i * smoothstep(0.42, 0.72, rumore(float2(o.x / 37, o.y / 57 + t * 1.25))));
            }
        }

        // il drago affiora, si scalda, diventa luce
        float3 chiave = normalize(float3(-0.50, -0.62, 0.60));
        float3 m = normalize(chiave + float3(0, 0, 1));
        float nl = saturate(dot(n, chiave)), orlo = pow(1 - n.z, 1.5);
        L += d4.a * v[0].x * (luce3(tinta) * (0.05 + 1.0 * nl) + 0.55 * pow(saturate(dot(n, m)), 36)) * float3(2.3, 0.075, 0.022);
        float caldo = v[0].y;
        L += d4.a * (lerp(float3(3.4, 0.36, 0.20), float3(8, 5.4, 2.2), smoothstep(0.42, 0.80, caldo)) + float3(9, 9, 9) * smoothstep(0.78, 1, caldo)) * smoothstep(0, 0.34, caldo) * (0.45 + 0.45 * nl + 0.4 * orlo);

        // il lampo
        float r2 = dot(q, q);
        L += v[0].z * float3(1, 0.95, 0.88) * (11 / (1 + r2 / 9000) + 3.5 * v[0].z);
        L += scintille(q);
    }

    // la pagina bianca col marchio
    [branch] if (v[0].w > 0)
    {
        // il riflesso che passa sullo smalto e sulle lettere
        float b = (e.x + 0.42 * (e.y - 180) - v[1].z) / 34;
        float3 l = normalize(float3(-b, -0.42, 0.95));
        float lucido = pow(saturate(dot(n, normalize(l + float3(0, 0, 1)))), 70) * exp(-0.30 * b * b);
        float3 col = d4.rgb;
        col = 1 - (1 - col) * (1 - 0.62 * lucido * float3(1, 0.93, 0.90));
        float3 c = lerp(1, col, d4.a * v[1].x);

        float2 ul = (e - SCR0) / SCR;
        [branch] if (all(abs(ul - 0.5) < 0.5) && v[1].y > SCR0.x)
        {
            float4 s = T3.SampleLevel(fermo, ul, lod);
            float vede = smoothstep(v[1].y, v[1].y - 70, e.x);
            float ombra = 0.42 * s.a * (1 - s.g);
            c *= 1 - ombra * vede;
            c = lerp(c, 1, s.g * vede);
            float striscia = exp(-5.5 * b * b);
            float3 nero = s.b * (1 + 1.6 * exp(-0.5 * b * b)) + 0.22 * striscia;
            c = lerp(c, saturate(nero), s.r * vede);
        }
        c = 1 - (1 - c) * (1 - v[1].w);
        A = float4(c, 1) * v[0].w;
    }
    ULuce[p] = min(L, 400);
    UArte[p] = A;
}

// ------------------------------------------------------------------------------------------------ Nvidia
// t0 Bollo (anello e disco dipinti), t1 Sopra (occhio e scritta), t2 Parole
// v0: lampo verde, il suo raggio, anello rovente, le parole; v1: raggio del bollo (unità), scala dei dischi, anello nero, disco bianco
// v2: quanto è staccato il disco (dietro), l'occhio, la scritta (davanti), quanto si vedono; v3: in posa, battito, alone verde, giro del riflesso
static const float DISCO = 0.6133, NERO = 0.8701, LASTRA = 1.02, OCCHIO = 7.0;

float3 studio(float3 r)                                                         // quel che si riflette nell'argento e nello smalto
{
    float su = -r.y;
    float c = 0.09 + 0.62 * smoothstep(-0.10, 0.95, su);
    c += 1.9 * smoothstep(0.78, 0.93, dot(r, normalize(float3(-0.55, -0.60, 0.58))));
    c += 0.9 * smoothstep(0.86, 0.96, dot(r, normalize(float3(0.85, -0.12, 0.50))));
    c += 0.35 * smoothstep(0.80, 0.95, dot(r, normalize(float3(0.10, 0.85, 0.52))));
    c *= 1 - 0.80 * smoothstep(0.03, -0.06, su) * smoothstep(-0.42, -0.10, su);
    return c * float3(0.97, 0.985, 1.0);
}

float3 parole(float2 q)
{
    float r = length(q), giro = atan2(q.y, q.x) / PI2;
    float3 c = 0;
    [branch] if (v[0].w <= 0 || r < 8)
    {
        return c;
    }
    static const float LETTERA = 0.078;                                         // alta quanto, in radianti
    [loop] for (uint i = 0; i < 6; i++)
    {
        float N = 19 + 2 * i, a = giro * N + i * 0.37, k = floor(a);
        float4 h = caso(float2(fmod(k + 4 * N, N) + 3, i * 17 + 5));
        bool prima = i < 2;                                                     // due ondate col lampo, poi alla spicciolata
        float vita = prima ? (t - 0.12 - 0.26 * h.x) / (0.62 + 0.40 * h.y) : (t - 0.16 - 1.42 * h.x) / (0.85 + 0.35 * h.y);
        float y = (a - k - 0.5 - (h.z - 0.5) * 0.55) / N * PI2 / LETTERA;       // di traverso, in altezze di lettera
        [branch] if (vita <= 0 || vita > 1.15 || abs(y) > 0.9)
        {
            continue;
        }
        float z = 285 / r, testa = (prima ? 3.1 : 5.6) * (1 - vita);                            // le parole stanno sulle pareti di un pozzo e ci vengono incontro
        float s = (z - testa) / 0.066;
        [branch] if (s < -3 || s > 17)
        {
            continue;
        }
        float riga = floor(h.w * 15.99);
        float passo = 285 / (r * r) / 0.066 * 66, alto = 96 * 0.80 / (LETTERA * r);   // punti della parola per unità, in lungo e di traverso
        float2 dx = float2(passo / S / 1024, 0), dy = float2(0, alto / S / 1536);
        float punti = max(passo, alto) / S, lettera = 0;
        [unroll] for (uint j = 0; j < 4; j++)                                   // il mosso, solo nel verso della corsa
        {
            float x = 34 + (s + (j - 1.5) * 0.050) * 66;
            float2 uv = float2(x / 1024, (riga + 0.5 - 0.80 * y) / 16);
            float2 f = T2.SampleGrad(fino, uv, dx, dy).rg;
            float netto = saturate((f.x - 0.5) * 16 / max(punti, 0.6) + 0.5);
            lettera += (x > 4 && x < 1020 && abs(y) < 0.58) ? lerp(netto, f.y, smoothstep(0.8, 1.6, punti)) * 0.25 : 0;
        }
        float vicino = smoothstep(0.16, 0.62, z), nasce = smoothstep(0, 0.10, vita);
        float coda = exp(-max(s, 0) / 8.0);
        float g = (s - 0.35) / (s < 0.35 ? 0.62 : 0.95);
        float cometa = exp(-g * g - y * y * 11);
        float scia = exp(-y * y * 90) * (s > 0 ? exp(-s / 5.0) : exp(s * 3)) * 0.16;
        float forza = lettera * (0.25 + 1.15 * coda) * (1 + 1.6 * cometa) + 0.55 * cometa + scia;
        float3 tinta = frac(h.w * 7.3) < (q.y > 0 && q.x < 0 ? 0.55 : 0.22) ? float3(0.80, 1.0, 0.34) : float3(1, 1, 1);
        c += tinta * (forza * vicino * nasce * (0.45 + 0.85 * h.y));
    }
    return c * v[0].w;
}

float3 dentro(float4 m[3], float3 a) { return float3(dot(m[0].xyz, a), dot(m[1].xyz, a), dot(m[2].xyz, a)); }

void metti(inout float4 a, float4 b) { a = b + a * (1 - b.a); }                 // b sopra a (già moltiplicati)

// Un raggio per il bollo: rgb dipinto (gamma dello schermo) e quanto copre; la luce dell'anello rovente in fuoco.
float4 bollo(float2 q, float pixel, float lod, out float fuoco)
{
    float3 O = float3(0, 0, OCCHIO), D = normalize(float3(q, -OCCHIO));
    float4 a = 0;
    fuoco = 0;
    float posa = v[3].x;

    // l'anello d'argento
    float4 argento = 0;
    float quando = 1e6;
    if (posa < 1)
    {
        float3 o = dentro(anello, O), d = dentro(anello, D);
        const float R = 0.935, r = 0.065;
        float b = dot(o, d), k = b * b - dot(o, o) + 1.003;
        if (k > 0)
        {
            float s = -b - sqrt(k), fine = -b + sqrt(k), minimo = 1e3, dove = s;
            bool preso = false;
            for (uint i = 0; i < 30 && s < fine; i++)
            {
                float3 x = o + d * s;
                float g = length(float2(length(x.xy) - R, x.z)) - r;
                if (g < minimo)
                {
                    minimo = g;
                    dove = s;
                }
                if (g < 0.0006)
                {
                    preso = true;
                    break;
                }
                s += g;
            }
            float copre = preso ? 1 : saturate(1 - minimo / pixel);
            if (copre > 0)
            {
                float3 x = o + d * dove;
                float3 n = normalize(x - float3(normalize(x.xy) * R, 0));
                n = anello[0].xyz * n.x + anello[1].xyz * n.y + anello[2].xyz * n.z;
                float3 rif = reflect(D, n);
                float giro = atan2(x.y, x.x);
                float3 c = studio(rif) * (0.86 + 0.28 * rumore(float2(giro * 1.3, dot(n, float3(0.3, 0.2, 0.9)) * 0.35)));
                c += 0.35 * pow(1 - saturate(-dot(n, D)), 3);
                argento = float4(lerp(schermo(saturate(c)), 1, saturate(v[0].z * 1.4)), 1) * copre;
                fuoco = copre;
                quando = dove;
            }
        }
    }

    // i dischi, dal più lontano al più vicino, con l'anello dove gli tocca
    float3 o = dentro(disco, O), d = dentro(disco, D);
    float3 norma = disco[2].xyz;
    float k = v[1].y;
    bool messo = false;
    float3 sm = studio(reflect(D, norma)) * (0.020 + 0.5 * pow(1 - saturate(-dot(norma, D)), 5)) * (1 - posa);
    float luceD = lerp(0.52 + 0.48 * saturate(dot(norma, normalize(float3(-0.35, -0.45, 0.82)))) / 0.82, 1, posa);
    [branch] if (v[1].z + v[1].w > 0 && d.z < -0.02)
    {
        // il disco bianco, che arriva da dietro
        float s = (-v[2].x - o.z) / d.z;
        float2 x = (o.xy + d.xy * s) / k;
        float r = length(x);
        float copre = saturate((DISCO + 0.004 - r) / pixel + 0.5) * v[1].w;
        if (copre > 0)
        {
            if (!messo && quando > s) { metti(a, argento * (1 - posa)); messo = true; }
            float3 c = T0.SampleLevel(fino, x / (2 * LASTRA) + 0.5, lod).rgb;
            // le ombre di quel che gli sta davanti
            float2 y = x / (2 * DISCO) + 0.5, alza = float2(0.10, 0.17);
            float su = v[2].x + v[2].y, giu = v[2].x + v[2].z;
            float o1 = T1.SampleLevel(fermo, y - alza * su, lod + 1 + 4 * saturate(3 * su)).a * (y.y - alza.y * su < 0.527) * smoothstep(0, 0.05, su);
            float o2 = T1.SampleLevel(fermo, y - alza * giu, lod + 1 + 4 * saturate(3 * giu)).a * (y.y - alza.y * giu >= 0.527) * smoothstep(0, 0.05, giu);
            float anelloO = smoothstep(0.10, -0.05, DISCO - 0.02 - length(x - float2(0.25, 0.42) * v[2].x)) * smoothstep(0, 0.10, v[2].x);
            c *= luceD * (1 - 0.40 * max(o1, o2) * v[2].w) * (1 - 0.45 * anelloO);
            c = 1 - (1 - c) * (1 - schermo(saturate(sm)));
            metti(a, float4(c, 1) * copre);
        }
        // lo spessore dell'anello nero: la parete fuori e quella dentro
        const float ALTO = 0.085 * (1 - posa);
        if (v[1].z > 0 && ALTO > 0.001)
        {
            float A2 = dot(d.xy, d.xy), B2 = dot(o.xy, d.xy) , C2 = dot(o.xy, o.xy);
            for (uint i = 0; i < 2; i++)
            {
                float R = (i == 0 ? DISCO + 0.006 : NERO) * k;
                float q2 = B2 * B2 - A2 * (C2 - R * R);
                if (q2 > 0)
                {
                    float s2 = (-B2 + (i == 0 ? 1 : -1) * sqrt(q2)) / A2, z = o.z + d.z * s2;
                    float dentroZ = saturate(-z / pixel + 0.5) * saturate((z + ALTO) / pixel + 0.5) * v[1].z;
                    if (dentroZ > 0)
                    {
                        float2 xy = (o.xy + d.xy * s2) / R * (i == 0 ? -1 : 1);
                        float3 nn = disco[0].xyz * xy.x + disco[1].xyz * xy.y;
                        float3 c = 0.012 + studio(reflect(D, nn)) * 0.11 + 0.05 * saturate(dot(nn, normalize(float3(-0.5, -0.6, 0.6))));
                        if (!messo && quando > s2) { metti(a, argento * (1 - posa)); messo = true; }
                        metti(a, float4(schermo(c), 1) * dentroZ);
                    }
                }
            }
        }
        // l'anello nero con la scritta
        s = -o.z / d.z;
        x = (o.xy + d.xy * s) / k;
        r = length(x);
        float bordo = lerp(NERO, 1.0, posa);
        copre = saturate((r - DISCO) / pixel + 0.5) * saturate((bordo - r) / pixel + 0.5) * v[1].z;
        if (copre > 0)
        {
            if (!messo && quando > s) { metti(a, argento * (1 - posa)); messo = true; }
            float3 c = T0.SampleLevel(fino, x / (2 * LASTRA) + 0.5, lod).rgb * lerp(luceD, 1, 0.4);
            c = 1 - (1 - c) * (1 - schermo(saturate(sm)));
            metti(a, float4(c, 1) * copre);
        }
        // la scritta e l'occhio, sospesi davanti
        [unroll] for (uint i = 0; i < 2; i++)
        {
            s = ((i == 0 ? v[2].z : v[2].y) - o.z) / d.z;
            x = (o.xy + d.xy * s) / k;
            float2 y = x / (2 * DISCO) + 0.5;
            if (all(abs(y - 0.5) < 0.5) && (y.y < 0.527) == (i == 1))
            {
                float4 c = T1.SampleLevel(fino, y, lod - 0.23);
                c.a *= v[2].w;
                if (c.a > 0)
                {
                    if (!messo && quando > s) { metti(a, argento * (1 - posa)); messo = true; }
                    c.rgb = 1 - (1 - c.rgb * lerp(luceD, 1, 0.55)) * (1 - 0.6 * schermo(saturate(sm)));
                    metti(a, float4(c.rgb, 1) * c.a);
                }
            }
        }
    }
    if (!messo)
    {
        metti(a, argento * (1 - posa));
    }
    return a;
}

[numthreads(8, 8, 1)] void AperturaNvidia(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float2 q = (float2(p) + 0.5 - cen) / S;
    float r = length(q), giro = atan2(q.y, q.x) / PI2;
    float3 L = 0;
    float4 A = 0;

    // il lampo verde coi raggi
    [branch] if (v[0].x > 0)
    {
        float raggi = rumore(float2(giro * 5, 0.10 + t * 0.07)) * 0.55 + rumore(float2(giro * 13, 0.62 - t * 0.10)) * 0.45;     // tanti e sottili
        raggi = 0.72 + 1.9 * pow(smoothstep(0.34, 0.76, raggi), 1.8);
        float limite = smoothstep(v[0].y, v[0].y * 0.62, r);
        float f = v[0].x * limite * raggi / (1 + pow(r / 88, 1.7));
        L += float3(0.42, 0.66, 0.018) * f;
        L += float3(1.0, 1.0, 0.66) * v[0].x * (11 * exp(-r * r / 210) + 1.1 * exp(-r / 20));
    }
    float3 w = parole(q);

    float R = v[1].x;
    [branch] if (R > 1 && r < R * 1.32)
    {
        float2 x = q / R;
        float pixel = 1 / (S * R), fuoco = 0;
        float lod = max(log2(1536 * pixel / (2 * LASTRA * v[1].y)) - 0.6, 0);
        static const float2 G[4] = {float2(-0.125, -0.375), float2(0.375, -0.125), float2(-0.375, 0.125), float2(0.125, 0.375)};
        [unroll] for (uint i = 0; i < 4; i++)
        {
            float f;
            A += bollo(x + G[i] * pixel, pixel * 0.6, lod, f) * 0.25;
            fuoco += f * 0.25;
        }
        float caldo = v[0].z;
        L += fuoco * caldo * float3(4.4, 4.7, 4.0);
        // il battito: l'anello d'argento diventa luce, e un riflesso gli corre intorno
        float corona = saturate((length(x) - NERO) / pixel + 0.5) * saturate((1 - length(x)) / pixel + 0.5) * v[3].x;
        float corre = frac(giro - v[3].w + 0.5) - 0.5;
        float lampo = v[3].y * 0.85 + 1.0 * exp(-corre * corre * 900) * v[3].y;
        A.rgb = lerp(A.rgb, A.a, corona * saturate(v[3].y));
        L += corona * lampo * float3(1.1, 1.35, 0.66);
    }
    // l'alone verde dietro il bollo
    float fuori = max(r / max(R, 1) - 0.97, 0);
    L += v[3].z * float3(0.30, 0.56, 0.030) * (0.95 * exp(-fuori / 0.065) + 0.20 * exp(-fuori / 0.17)) * step(0.9, r / max(R, 1));
    L = (L + w * (1 - A.a)) ;
    ULuce[p] = min(L, 400);
    UArte[p] = A;
}

// ------------------------------------------------------------------------------------------------ l'alone: giù e su per i livelli
float3 preso(float2 uv) { return min(T0.SampleLevel(fermo, uv, 0).rgb, 60); }

[numthreads(8, 8, 1)] void AperturaGiu(uint2 p : SV_DispatchThreadID)           // par.xy: un pixel di chi legge; par.zw: uno di chi scrive
{
    float2 uv = (float2(p) + 0.5) * par.zw, h = par.xy;
    float3 e = preso(uv);
    float3 a = preso(uv + h * float2(-1, -1)) + preso(uv + h * float2(1, -1)) + preso(uv + h * float2(-1, 1)) + preso(uv + h * float2(1, 1));
    float3 b = preso(uv + h * float2(-2, -2)) + preso(uv + h * float2(2, -2)) + preso(uv + h * float2(-2, 2)) + preso(uv + h * float2(2, 2));
    float3 c = preso(uv + h * float2(-2, 0)) + preso(uv + h * float2(2, 0)) + preso(uv + h * float2(0, -2)) + preso(uv + h * float2(0, 2));
    ULuce[p] = e * 0.125 + a * 0.125 + b * 0.03125 + c * 0.0625;
}

[numthreads(8, 8, 1)] void AperturaSu(uint2 p : SV_DispatchThreadID)            // t0 il livello sotto, già allargato; t1 questo; par.x: quanto passa
{
    float2 uv = (float2(p) + 0.5) * par.zw, h = par.zw * 2;
    float3 s = 4 * preso(uv);
    s += 2 * (preso(uv + float2(h.x, 0)) + preso(uv - float2(h.x, 0)) + preso(uv + float2(0, h.y)) + preso(uv - float2(0, h.y)));
    s += preso(uv + h) + preso(uv - h) + preso(uv + float2(h.x, -h.y)) + preso(uv + float2(-h.x, h.y));
    ULuce[p] = lerp(T1[p].rgb, s / 16, par.x);
}

[numthreads(8, 8, 1)] void AperturaRaggi(uint2 p : SV_DispatchThreadID)         // i raggi: la luce tirata dal centro verso fuori; par.xy: il centro
{
    float2 uv = (float2(p) + 0.5) * par.zw, verso = (par.xy - uv) * (0.92 / 48);
    float3 c = 0;
    float peso = 1, tutto = 0;
    uv += verso * ign(float2(p));
    for (uint i = 0; i < 48; i++)
    {
        c += T0.SampleLevel(fermo, uv, 0).rgb * peso;
        tutto += peso;
        peso *= 0.965;
        uv += verso;
    }
    ULuce[p] = c / tutto;
}

// ------------------------------------------------------------------------------------------------ tutto insieme
// t0 la luce, t1 il dipinto, t2 l'alone, t3 i raggi; v7: raggi, alone, fumo, alone sopra il dipinto; v6.w: la dissolvenza
[numthreads(8, 8, 1)] void AperturaFine(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float2 uv = (float2(p) + 0.5) / float2(dim), q = (float2(p) + 0.5 - cen) / S;
    float3 L = T0[p].rgb, G = T2.SampleLevel(fermo, uv, 0).rgb, R = 0;
    float4 A = T1[p];
    if (v[7].x > 0)
    {
        float2 h = 2.5 / float2(dim);
        R = (T3.SampleLevel(fermo, uv + h, 0).rgb + T3.SampleLevel(fermo, uv - h, 0).rgb + T3.SampleLevel(fermo, uv + float2(h.x, -h.y), 0).rgb +
            T3.SampleLevel(fermo, uv + float2(-h.x, h.y), 0).rgb) * 0.25 * v[7].x;
    }
    // il fumo si vede dove la luce lo prende
    float2 z = q / float2(760, 980) + float2(0.13, t * 0.022);
    float piega_ = rumore(z * 0.9 + float2(-t * 0.006, 0.4)) - 0.5;              // le volute: le nuvole piegate da altre nuvole
    float fumo = T4.SampleLevel(gira, z + float2(piega_ * 0.42, piega_ * 0.20), 0).r;
    float3 h = L + G * (v[7].y + v[7].z * (smoothstep(0.34, 0.72, fumo) - 0.35)) + R;
    // il drago ancora al buio: il suo rilievo prende la luce da dove l'alone cresce
    float2 e = marchio(q), ud = (e - REG0) / REG;
    [branch] if (conta.y == 0 && v[0].w < 1 && all(abs(ud - 0.5) < 0.5))
    {
        float lod = max(log2(6 / (S * camera.x)) - 0.35, 0);
        float4 d4 = T5.SampleLevel(fermo, ud, lod);
        float3 n = float3(T6.SampleLevel(fermo, ud, max(lod - 1, 0)).rg * 2 - 1, 0);
        n.y = -n.y;
        n.z = sqrt(saturate(1 - dot(n.xy, n.xy)));
        static const float3 K = float3(0.45, 0.40, 0.15);
        float2 b = 4.5 * S / float2(dim);
        float2 cresce = float2(dot(T2.SampleLevel(fermo, uv + float2(b.x, 0), 0).rgb - T2.SampleLevel(fermo, uv - float2(b.x, 0), 0).rgb, K),
            dot(T2.SampleLevel(fermo, uv + float2(0, b.y), 0).rgb - T2.SampleLevel(fermo, uv - float2(0, b.y), 0).rgb, K)) / (dot(G, K) + 0.002);
        float3 l = normalize(float3(cresce * 1.6, 0.42));
        float bagna = 1 - v[0].y;
        h += G * (d4.a * bagna * (1.5 * lineare(d4.rgb) * saturate(dot(n, l)) + 0.30 * pow(saturate(dot(n, normalize(l + float3(0, 0, 1)))), 26)));
    }
    float3 c = A.rgb + (1 - A.a) * mappa(h);
    c = 1 - (1 - c) * (1 - A.a * mappa(G * v[7].w + R));
    c *= v[6].w;
    float grana = max(1 - A.a, v[6].w < 1 ? 1 : 0);
    c += grana * (ign(float2(p)) + ign(float2(p) + 47.3 + 17 * frac(t * 7.3)) - 1) / 255;      // niente gradini nel buio
    UArte[p] = float4(saturate(c), 1);
}
