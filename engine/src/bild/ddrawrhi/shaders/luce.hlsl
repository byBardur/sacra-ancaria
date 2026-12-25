// luce.hlsl - la luce nuova di Sacra Ancaria sulla scheda video (22/12/2026): ombre portate, lampioni, finestre accese, acqua
// che riflette, nebbia, bagliore, curva filmica. Un passo = un compute shader. Questo è il file unico: lo usano il motore
// (ddrawrhi/luce.cpp, compilato da tools/re/gen_luce_shaders.py) e il banco di prova motore\luce (Direct3D 11).
// Nel motore i primi passi (Chiaro, Quota, Prepara) ricavano gli ingressi da quello che il gioco ha disegnato.
//
// Ingressi, a grandezza dello schermo:
//   C   colore senza luce del gioco; alfa 1 = oggetto, 0 = terreno, in mezzo = terreno alla base di un albero: il gioco taglia
//       dritto il tronco e dipinge le radici sul terreno, che lì segue in proporzione la luce del tronco
//   Nt  normale negli assi della telecamera (x destra, y su, z verso chi guarda); w = vetro di finestra; sotto zero (nel motore), quanto
//       di quel pixel si muove da sé: un personaggio, il fumo, una magia
//   G   altezza da terra (pixel), spessore in profondità (alla base di un albero: distanza dalla sua riga di terra), acqua, casa
//       (1 e più una casa, 0,5 un personaggio, -1 il piano di un ponte, -2 il pavimento di una stanza; sul terreno, fino a 0,2: quanto
//       è una pozzanghera). L'acqua di un oggetto: -1 se sta dentro una stanza aperta
// Lo spazio: x = pixel; profondità a terra = 2 x la riga; altezza = riga di terra - riga del pixel.
// Il gioco disegna più mondo di quello che si vede (luce.h, Edges): chi sta appena fuori dall'immagine ci fa già ombra e luce. C, Nt e G e tutto
// quello che ne viene sono larghi così, e lì sono anche le posizioni (lampade, radici, mondo); dalla luce in poi si lavora solo
// sull'immagine, che comincia a finestra.xy.

static const float SU_Y = 0.866, SU_Z = 0.5;
static const float3 FUOCO = float3(1.0, 0.50, 0.17), ACCESO = float3(1.0, 0.56, 0.20);
static const float SOGLIE = 4.6;        // quanto la stanza illumina davanti alla sua porta: poco

cbuffer Ora : register(b0)
{
    uint2 dim; float S; float tempo;
    float3 cielo; float rilievo;
    float3 sole; float lucido;
    float3 verso; float apertura;       // verso la luce: x, sud, su
    float3 dirc; float colori;          // lo stesso negli assi della telecamera
    float3 coloreNebbia; float nebbia;
    float3 riflesso; float specchio;
    float3 tintaAcqua; float scintille;
    float lampade; float vetro; float esposizione; float nubi;
    uint nLamp; float saturo; float zMax; float vetroMedio;        // quante sono: i cicli si fermano comunque al massimo, perché un numero sbagliato in memoria non blocchi la scheda
    float lucciole; float bagliore; float2 mondo;   // mondo: spostamento della vista, per ancorare nebbia e onde
    float alza; float fuoco; float aperto; float vuoto; // aperto: c'è il cielo (sotto terra no); alza: di notte l'occhio si abitua, i colori scuri salgono più dei chiari; fuoco: c'è luce in Fu
#ifndef BANCO
    float pioggia; float bagnato; float vento; float foschia;   // il tempo che fa nel gioco: quanta pioggia cade, quanto è bagnato il mondo (asciuga piano), di quanto pendono le gocce, la nebbia
    float neviga; float manto; float innevato; float farfalle;  // quanta neve cade; quanta se n'è posata; quanto del terreno qui il gioco l'ha già dipinto innevato
    float4 clima;                       // dove si posa: ai quattro angoli della vista (alto sinistra, alto destra, basso sinistra, basso destra)
    int4 finestra;                      // dove sta l'immagine nel mondo disegnato: sinistra, alto, destra, basso
    int4 disegnato;                          // quanto se n'è disegnato
    float4 prima;                       // dov'era un pixel nell'immagine di prima: per x, più y e z; w 1: c'è
    float4 unione;                      // di quanto è spostato questo fotogramma (pixel); quanto è stretto il filtro; il peso minimo del nuovo
    float4 varia;                       // di quanto cambia la grana delle ombre a ogni fotogramma; quanto si rende nitida l'immagine
    float4 orlo;                        // fin dove conta chi fa ombra (metà misura), e uno diviso la fascia in cui, da lì, compare piano
    float4 comparsa;
    float4 focolare[6];                 // i fuochi accesi a terra: x, riga di terra, raggio in cui la neve si è sciolta (0: nessuno)
#endif
    float4 lamp[64];                    // x, riga di terra, altezza, raggio
#ifndef BANCO
    float4 tinta[64];                   // colore per forza; w: fase del tremolio (fino a 9999) più 10000 per il modo, vedi MODO
    float4 radici[160 * 3];              // centro x, riga del taglio, mezze larghezze; riga di terra, mezzo tronco, normali: sinistra; centro, destra
    uint4 orme;                         // le orme nella neve, in Anello: dove sono, i quadretti, gli elenchi dei quadretti; quadretti per riga (0: nessuna orma)
    float4 volo;                        // l'ombra di un rapace: dov'è a terra, pixel per uno del gioco, quanto è scura (0: nessuno)
    float4 ali;                         // il verso in cui va, nel piano del terreno; mezza apertura d'ali adesso
    float4 pesci[24 * 2];               // dov'è, il verso in cui guarda nel piano dell'acqua; lungo quanto, colpo di coda, quanto si piega, quanto è scuro
    float4 anelli[6];                   // i cerchi che lasciano a pelo d'acqua: dove, da quanti secondi, quanto forti
    uint4 quanti;                       // quanti pesci, quanti cerchi, quante porte aperte
    float4 vani[16 * 2];                // le porte delle case: il piede ai due lati (x, y), poi quanto è alto il vano, quanto la soglia sta sopra la terra, quanto sotto quel piede sta la riga del muro, quanto è accesa la stanza
#endif
};
#ifdef SPIRV
struct DatiPasso { uint4 rett; float4 par; };
[[vk::push_constant]] ConstantBuffer<DatiPasso> passo : register(b1);
#define rett passo.rett
#define par passo.par
#else
cbuffer Passo : register(b1)
{
    uint4 rett;                         // la zona del passo, nei suoi pixel: angolo e fine; o angolo e indice della lampada
    float4 par;                         // direzione e sigma della sfocatura; soglia
};
#endif
#ifdef BANCO
#define ZONA(d) uint4(0, 0, d)          // nel banco c'è solo l'immagine
#define finestra int4(0, 0, int2(dim))
#define disegnato int4(0, 0, int2(dim))
#else
#define ZONA(d) rett
#endif
#define schermo (finestra.zw - finestra.xy)
bool fuori(int2 q) { return any(q < disegnato.xy) || any(q >= disegnato.zw); }

Texture2D<float4> C : register(t0);
Texture2D<float4> Nt : register(t1);
Texture2D<float4> G : register(t2);
Texture2D<float> Rum : register(t3);    // nuvole a 8 celle, ripetibili
Texture2D<float4> A0 : register(t4);
Texture2D<float4> A1 : register(t5);
Texture2D<float4> A2 : register(t6);
Texture2D<float4> A3 : register(t7);
Texture2D<float4> A4 : register(t8);
Texture2DArray<float> OL : register(t9);
Texture2D<float4> Fu : register(t11);   // la luce propria di magie e fuochi: intera (Aria) o a 1/8 (Illumina), e a 1/32
Texture2D<float4> Fl : register(t12);
SamplerState fermo : register(s0);
SamplerState gira : register(s1);
RWTexture2D<float4> U0 : register(u0);
RWTexture2D<float3> U1 : register(u1);
RWTexture2D<unorm float> UO : register(u2);
RWTexture2DArray<unorm float> UL : register(u3);
RWTexture2D<unorm float4> UF : register(u4);
RWTexture2D<float> UQ : register(u5);

float oggetto(float a) { return a > 0.99 ? 1 : a / 0.9804; }
bool pieno(float a) { return a > 0.99; }

float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }

float nuvole(float2 p, float scala) { return Rum.SampleLevel(gira, p / (float2(12.0, 8.0) * scala), 0); }
// Come nuvole, per chiazze che si vedono da lontano: Rum si ripete ogni 12 x 8 passi, e si metterebbero in fila. Due trame girate in versi
// diversi, ora l'una ora l'altra
float sparse(float2 p, float scala)
{
    const float2 a = float2(0.829 * p.x - 0.559 * p.y, 0.559 * p.x + 0.829 * p.y), b = float2(0.454 * p.x + 0.891 * p.y, 0.454 * p.y - 0.891 * p.x);
    return lerp(nuvole(a, scala), nuvole(b + 197, 1.37 * scala), smoothstep(0.40, 0.60, nuvole(p + 53, 4.3 * scala)));
}
#define MEZZO (S * 0.5)
// il posto nel mondo di un pixel, in pixel delle texture 2x: nuvole, onde e nebbia non si muovono con la vista né con lo zoom
float2 posto(float2 p) { return (p + mondo) / MEZZO; }
// macchie che si incrociano: metà vanno, metà tornano, e insieme non vanno da nessuna parte
float incrocio(float2 p, float2 passo, float scala) { return 0.5 * (nuvole(p + tempo * passo, scala) + nuvole(p - tempo * passo + 57, scala)); }
uint caso(int2 v)                       // un numero a caso, sempre lo stesso per lo stesso posto
{
    uint h = (uint)v.x * 1664525u + (uint)v.y * 1013904223u;
    h = (h ^ (h >> 16)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return h ^ (h >> 16);
}

// Gli ingressi che finiscono in L, per le schede deboli (luce.h, lighter()): meno raggi, meno passi, meno letture; il resto è uguale.
static bool leggera = false;
static const uint2 SPARSI[4] = { uint2(1, 0), uint2(3, 1), uint2(0, 2), uint2(2, 3) };     // quattro dei sedici punti di un quadretto

float4 morbida(Texture2D<float4> t, float2 uv)      // B-spline cubica con quattro letture: niente quadretti nei bagliori larghi
{
    if (leggera) return t.SampleLevel(fermo, uv, 0);
    float2 d; t.GetDimensions(d.x, d.y);
    float2 p = uv * d - 0.5, i = floor(p), f = p - i, q = 1 - f;
    float2 w0 = q * q * q / 6, w1 = (4 - 6 * f * f + 3 * f * f * f) / 6, w3 = f * f * f / 6, w2 = 1 - w0 - w1 - w3;
    float2 g0 = w0 + w1, g1 = w2 + w3, a = (i - 0.5 + w1 / g0) / d, b = (i + 1.5 + w3 / g1) / d;
    return (t.SampleLevel(fermo, a, 0) * g0.x + t.SampleLevel(fermo, float2(b.x, a.y), 0) * g1.x) * g0.y
         + (t.SampleLevel(fermo, float2(a.x, b.y), 0) * g0.x + t.SampleLevel(fermo, b, 0) * g1.x) * g1.y;
}

#ifdef BANCO
static const float pioggia = 0, bagnato = 0, vento = 0, foschia = 0, neviga = 0;
static const float4 varia = 0;
#else
// ------------------------------------------------------------------------------------------------ la pioggia e la neve
static const float3 SU = float3(0, SU_Y, SU_Z);     // il su del mondo negli assi della telecamera
float caso1(uint h, uint sposta) { return ((h >> sposta) & 255) / 255.0; }

// i cerchi che le gocce aprono sull'acqua: la pendenza in un punto del suo piano (pixel 2x, y verso chi guarda)
float2 cerchi(float2 p)
{
    float2 s = 0;
    for (uint i = 0; i < 3; i++)
    {
        float lato = 62 + 26 * i;
        float2 q = p / lato + i * float2(0.37, 0.71);
        int2 c = int2(floor(q));
        float t = tempo * (1.5 - 0.2 * i) + caso1(caso(c + int(i) * 977), 4), eta = frac(t);
        uint h = caso(int2(c.x * 5 + int(i) * 131, c.y * 7 + int(floor(t)) * 37));
        if (caso1(h, 0) > 0.25 + 0.65 * pioggia) continue;
        float2 d = (q - c - 0.34 - 0.32 * float2(caso1(h, 8), caso1(h, 16))) * lato;
        float r = length(d), R = 0.32 * lato * eta, largo = 2.2 + 3.0 * eta, x = (r - R) / largo;
        s += d / max(r, 0.7) * (x * exp(-x * x) * (1 - eta) * (1 - eta));
    }
    return s;
}

// le gocce che cadono: quanta luce prende il punto q (pixel 2x) dallo strato i, dal più fine al più vicino
float gocce(float2 q, uint i)
{
    float g = 1 + 0.5 * i, alta = 300 * g, larga = 15 * g, lato = (q.x - q.y * vento) / larga;
    int c = int(floor(lato));
    uint h = caso(int2(c, 4001 + int(i)));
    float v = q.y / alta - fmod(tempo, 97) * (7 + 1.5 * caso1(h, 0)) + caso1(h, 8) * 7;
    int r = int(floor(v));
    uint k = caso(int2(c * 3 + int(i), r));
    float dentro = (v - r) * alta / ((34 + 40 * caso1(k, 8)) * g);
    if (dentro > 1 || caso1(k, 0) > 0.12 + 0.62 * pioggia) return 0;
    float sottile = 0.55 + 0.25 * i, largo = max(sottile, 0.65 / MEZZO), x = (lato - c - 0.2 - 0.6 * caso1(k, 16)) * larga / largo;
    return exp(-x * x) * dentro * dentro * sqrt(sottile / largo);
}

// i fiocchi di neve: quanto coprono il punto q (pixel 2x) nello strato i, dal più lontano al più vicino. Scendono piano, dondolando
float fiocchi(float2 q, uint i)
{
    float g = 1 + 0.6 * i, lato = 84 * g, giu = fmod(tempo, 1021) * (62 + 30 * i);
    float2 c = float2(q.x - 2.2 * vento * giu + 14 * g * sin(q.y / (170 * g) + tempo * 0.4 + i * 2), q.y - giu) / lato;
    int2 k = int2(floor(c));
    uint h = caso(k + int2(int(i) * 3571, 911));
    if (caso1(h, 0) > 0.12 + 0.80 * neviga) return 0;
    float t = tempo * (0.7 + 0.8 * caso1(h, 20)) + 6.28 * caso1(h, 12);
    float2 dove = 0.5 + 0.30 * (2 * float2(caso1(h, 8), caso1(h, 16)) - 1) + 0.13 * float2(sin(t), 0.5 * cos(1.7 * t));
    float r = (1.3 + 1.5 * caso1(h, 4)) * g, largo = max(r, 0.75 / MEZZO);
    float2 d = (c - k - dove) * lato / largo;
    return exp(-dot(d, d)) * min(1, r / largo) * (0.95 - 0.15 * i);
}

// dentro una casa aperta non piove: il pixel è di un pavimento, di una parete, di un mobile o di chi ci sta (G è quello preparato)
bool dentro(int2 p) { float4 g = G[int2(p.x, clamp(p.y, 0, int(dim.y) - 1))]; return g.w < -1.5 || g.z < -0.5; }
bool alcoperto(int2 p, float4 g)
{
    if (g.w < -1.5 || g.z < -0.5) return true;
    if (g.w != 0.5) return false;                           // solo per i personaggi: dove poggiano i piedi
    p.y += int(g.x);
    return dentro(p) || dentro(p + int2(0, 24 * S)) || dentro(p - int2(0, 24 * S));
}

// gli schizzi dove toccano: uno spruzzo di un battito
float schizzi(float2 p)
{
    static const float2 cella = float2(21, 12);
    float2 q = p / cella;
    int2 c = int2(floor(q));
    float t = tempo * 5 + caso1(caso(c + 5557), 3) * 9, eta = frac(t);
    uint h = caso(int2(c.x * 3 + int(floor(t)) * 11, c.y * 7));
    if (caso1(h, 0) > 0.05 + 0.15 * pioggia) return 0;
    float2 d = (q - c - 0.3 - 0.4 * float2(caso1(h, 8), caso1(h, 16))) * cella * float2(1, 1.7);
    float x = length(d) / ((0.7 + 2.6 * eta) * max(1.0, 0.6 / MEZZO));
    return (1 - eta) * (1 - eta) * exp(-x * x);
}

// ------------------------------------------------------------------------------------------------ dal gioco agli ingressi
// Qui C, Nt e G sono i bersagli in cui disegna il gioco (ff.hlsl, LUCE): C il colore; Nt = normale x e y di un oggetto, vetro;
// G = altezza da terra, spessore (negativo: sta dentro una stanza aperta), tipo (-2 il pavimento di una stanza; -1 il piano di un ponte o di una terrazza: terreno, ma i suoi muri non gli fanno ombra;
// 0 terreno (lì lo spessore 1 dice che c'è dipinto sopra qualcosa: radici, crepe), fino a 1 acqua (l'altezza dice quanto è fonda per il suo specchio), 2 oggetto, 2.25 personaggio, 3 pezzo di casa; i decimali: di quanto il centro dello
// spessore sta dietro alla linea di terra, su 600 pixel del gioco. Una casa non è la sua facciata: dietro c'è la stanza).
bool terreno(uint2 p) { return G[p].z < 1.5; }

[numthreads(8, 8, 1)] void Chiaro(uint3 id : SV_DispatchThreadID)        // metà misura: luminosità del solo terreno, quanto ce n'è, quanta acqua e quanto è fonda
{
    uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float4 r = 0;
    for (uint i = 0; i < 4; i++)
    {
        uint2 p = q * 2 + uint2(i & 1, i >> 1);
        float m = terreno(p);
        const float fondo = max(G[p].z, 0), acqua = saturate(9 * fondo) * m;
        r += float4(dot(C[p].rgb, 1.0 / 3) * m, m, acqua, acqua * pow(saturate(G[p].x), 4));
    }
    U0[q] = r * 0.25;
}

float media(Texture2D<float4> t, float2 uv) { float2 x = morbida(t, uv).xy; return x.x / max(x.y, 1e-3); }

// il rilievo del terreno viene dalla sua luminosità (chiaro = alto) a tre scale: A0 a 1/4, A1 a 1/8 poco sfocata, A2 a 1/8, A3 a 1/16
void faiQuota(uint3 id)
{
    int2 p = id.xy + rett.xy;
    if (any(p >= int2(rett.zw))) return;
    float2 uv = (p + 0.5) / dim, r = 0;
    if (leggera)                                            // il punto e la metà misura (A4) al posto dei nove
        r = (terreno(p) ? float2(dot(C[p].rgb, 1.0 / 3), 1) : 0) + 1.2 * A4.SampleLevel(fermo, uv, 0).xy;
    else
        for (int y = -1; y <= 1; y++)
            for (int x = -1; x <= 1; x++)
            {
                int2 q = clamp(p + int2(x, y), 0, int2(dim) - 1);
                float w = (x ? 0.458 : 1) * (y ? 0.458 : 1) * (terreno(q) ? 1 : 0);
                r += float2(dot(C[q].rgb, 1.0 / 3), 1) * w;
            }
    float grande = media(A3, uv), alto = 1.6 * grande;
    if (r.y > 0) alto = 1.6 * r.x / r.y + 3 * (media(A0, uv) - media(A2, uv)) + 4 * (media(A1, uv) - grande);
    UQ[p] = alto;
}
[numthreads(8, 8, 1)] void Quota(uint3 id : SV_DispatchThreadID) { faiQuota(id); }
[numthreads(8, 8, 1)] void QuotaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiQuota(id); }

// tra un pezzo e l'altro della stessa casa la terra non fa gradini: la riga di terra delle case, sfumata a 1/8
[numthreads(8, 8, 1)] void Case(uint3 id : SV_DispatchThreadID)
{
    uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float2 r = 0;
    for (uint i = 0; i < 16; i++)
    {
        uint2 p = q * 8 + uint2(i & 3, i >> 2) * 2 + 1;
        float4 g = G[p];
        if (g.z > 2.5) r += float2(p.y + g.x, 1);
    }
    U0[q] = float4(r / 16, 0, 0);
}

// le radici: il gioco taglia dritto il tronco e le dipinge sul terreno, che lì segue la luce del tronco. par inutilizzato; rett:
// angolo della zona, quale radice. U0: quanto, distanza dalla riga di terra dell'albero, inclinazione del tronco
[numthreads(8, 8, 1)] void Radice(uint3 id : SV_DispatchThreadID)
{
    uint2 p = id.xy + rett.xy;
    if (any(p >= dim)) return;
    float4 a = radici[rett.z * 3], b = radici[rett.z * 3 + 1], c = radici[rett.z * 3 + 2];
    float m = saturate((1 - length(float2((p.x - a.x) / a.z, max(p.y - a.y, 0) / a.w))) / 0.62), u = clamp((p.x - a.x) / b.y, -1, 1);
    if (m > 0) U0[p] = float4(m * m * (3 - 2 * m), b.x - p.y, u < 0 ? lerp(c.xy, b.zw, -u) : lerp(c.xy, c.zw, u));
}

RWTexture2D<unorm float4> UC : register(u6);
RWTexture2D<float4> UG : register(u7);
RWTexture2D<float4> UM : register(u1);
float4 mezza(float4 g, float a, float riga);

// quello che trovano i passi dopo; un pixel su quattro anche a metà misura, come lo leggono le ombre
void prepara(int2 p, float4 c, float4 n, float4 g)
{
    UC[p] = c;
    U0[p] = n;
    UG[p] = g;
    [branch] if (((p.x | p.y) & 1) == 0) UM[p / 2] = mezza(g, round(c.a * 255) / 255, p.y);
}
Texture2D<float> Alto : register(t10);          // la quota del terreno
Texture2D<float4> Rad : register(t13);

// Il gioco dipinge colline, scogliere e grotte su rombi piatti. Che forma hanno lo dice Nt.xy del terreno (ff.hlsl, shapeOf): la normale
// negli assi del terreno, x a destra, y lontano da chi guarda, z in su; 0, 0 = piano
float3 formaDi(float4 nt) { return float3(nt.xy, sqrt(saturate(1 - dot(nt.xy, nt.xy)))); }
float3 inVista(float3 g) { return float3(g.x, SU_Y * g.z + SU_Z * g.y, SU_Z * g.z - SU_Y * g.y); }     // negli assi della telecamera
static const float FORMA = 0.6;
float3 posata(float3 g, float3 r)                       // il rilievo minuto r (z in su) su una superficie che guarda verso g
{
    float3 t = g + float3(0, 0, 1), u = float3(-r.xy, r.z);
    return normalize(t * dot(t, u) - u * t.z);
}

// La neve posata. Si ferma su quello che guarda in su (il rilievo lo sa: falde, cime dei muri, gradini, foglie in alto) e sul filo alto
// di ogni cosa: staccionate, panche, rami. Sul terreno comincia a chiazze e riempie le fughe; le pietre spuntano per ultime.
static const float3 BIANCO = float3(0.665, 0.705, 0.775);
float3 bianco() { return lerp(BIANCO, float3(0.845, 0.835, 0.85), saturate(7 * innevato)); }     // accanto a quella dipinta dal gioco, più chiara, è la stessa
float quantaNeve(int2 p)
{
    float2 uv = saturate((p - finestra.xy + 0.5) / schermo);
    return manto * lerp(lerp(clima.x, clima.y, uv.x), lerp(clima.z, clima.w, uv.x), uv.y);
}
// Quanto scotta quello che c'è in un punto: braci (ff.hlsl lo scrive dove una casa ha i vetri) e lava. Una magia, l'alone del «?!», la fiamma
// in mano e il mostro sotto il puntatore brillano e basta: sotto di loro la neve resta
float scotta(int2 p)
{
    p = clamp(p, 0, int2(dim) - 1);
    const float4 g = G[p];
    return g.z > 1.5 ? (g.z < 2.2 ? max(Nt[p].z, 0) : 0) : g.y > 1.5 ? 1 : 0;
}
float asciutto(int2 p)      // su quello che scotta no, e intorno a un fuoco largo (non a un lampione) si è sciolta
{
    float intorno = 0;
    for (uint i = 0; i < 12; i += leggera ? 2 : 1)
    {
        const int2 q = p + int2(round(float2(cos(i * 1.0472), 0.75 * sin(i * 1.0472)) * (i < 6 ? 9 : 20) * S));
        const float k = scotta(q);
        if (k > 0) intorno += (leggera ? 2 : 1) * saturate(2.5 * k) * saturate((C[q].r - C[q].b) * 8);      // un cristallo è freddo
    }
    return saturate(1 - 4 * scotta(p)) * saturate(2.3 - 0.6 * intorno);
}
// Intorno ai fuochi da campo. p: x e riga di terra. La neve si dirada piano verso il fuoco, a chiazze, senza un orlo
float sciolta(float2 p, float2 s)
{
    float k = 1;
    for (uint i = 0; i < 6 && focolare[i].z > 0; i++)
        k *= smoothstep(0.20, 2.3, length((p - focolare[i].xy) * float2(1, 1.8)) / focolare[i].z + 0.5 * (nuvole(s + 71, 60) - 0.5) + 0.3 * (nuvole(s + 19, 17) - 0.5));
    return k;
}
// Sotto la neve è inverno: dove lei non arriva (una sponda, sotto un tavolo, l'acqua bassa) l'erba non è verde come d'estate, è spenta e secca
float3 inverno(float3 c, float quanta, float quanto)
{
    const float grande = max(c.r, max(c.g, c.b)), verde = smoothstep(0.88, 1.08, c.g / max(max(c.r, 1.2 * c.b), 0.02)) * smoothstep(0.12, 0.35, 1 - min(c.r, min(c.g, c.b)) / max(grande, 0.02));
    return lerp(c, dot(c, float3(0.30, 0.58, 0.12)) * float3(1.08, 0.96, 0.76), quanto * verde * smoothstep(0, 0.55, quanta));
}
// dove il gioco la neve l'ha già dipinta la nostra non serve: coprirebbe la sua grana
float scoperto(float3 c) { return 1 - smoothstep(0.46, 0.66, min(c.r, min(c.g, c.b))); }

static const float2 GIRO[8] = { float2(1, 0), float2(-1, 0), float2(0, 1), float2(0, -1), float2(0.7, 0.7), float2(-0.7, 0.7), float2(0.7, -0.7), float2(-0.7, -0.7) };
void imbiancaCosa(int2 p, float4 f, float quota, inout float3 c, inout float3 N)     // f: G com'è; quota: sopra la terra
{
    // davanti può passarci del fumo, la scia di una freccia (f.w: quanto coprono): la neve sta dietro a loro
    const float quanta = quantaNeve(p);
    float m = quanta * (1 - saturate(Nt[p].z * 4)) * asciutto(p);
    if (quanta > 0.004 && f.y >= 0 && !(f.z > 2.09 && f.z < 2.1)) c = inverno(c, quanta, 0.45);
    if (m < 0.004 || f.y < 0 || (f.z > 2.09 && f.z < 2.1)) return;       // un lume acceso è caldo: sui suoi ferri si scioglie
    int2 fine = int2(dim) - 1;
    float riga = p.y + f.x, casa = f.z > 2.5;
    float3 largo = N, media3 = c;
    float quanti = 1;
    for (uint i = 0; i < 8; i += leggera ? 2 : 1)           // il rilievo largo: la neve copre le tegole, non le segue una per una
    {
        int2 q = clamp(p + int2(round(GIRO[i] * (i < 4 ? 2.2 : 4.5) * S)), 0, fine);
        float4 g = G[q];
        if (g.z < 1.5 || abs(g.z - f.z) > 0.6 || (casa < 0.5 && abs(q.y + g.x - riga) > 6 * S)) continue;
        float2 n = Nt[q].xy;
        largo += float3(n, sqrt(saturate(1 - dot(n, n))));
        media3 += C[q].rgb;
        quanti++;
    }
    float3 forma = normalize(largo), media9 = media3 / quanti;      // più largo ancora: è un tetto o un muro? la cima di una fronda o il suo sotto?
    float quanti9 = 1;
    for (uint l = leggera ? 4 : 0; l < 8; l++)
    {
        int2 q = clamp(p + int2(round(GIRO[l] * (l < 4 ? 9.0 : 15.0) * S)), 0, fine);
        float4 g = G[q];
        if (g.z < 1.5 || abs(g.z - f.z) > 0.6 || (casa < 0.5 && abs(q.y + g.x - riga) > 6 * S)) continue;
        float2 n = Nt[q].xy;
        forma += float3(n, sqrt(saturate(1 - dot(n, n))));
        media9 += C[q].rgb;
        quanti9++;
    }
    largo = normalize(largo);
    forma = normalize(forma);
    media3 /= quanti;
    media9 /= quanti9;
    float2 s = posto(p);
    m *= sciolta(float2(p.x, riga), s);
    float grana = 0.5 * nuvole(s, 22) + 0.5 * nuvole(s + 311, 80), inclina = dot(forma, SU), roccia = 0;
    // Nei disegni del gioco i muri stanno quasi tutti sotto 0,3, i tetti da 0,37 (la paglia più ripida) in su; in mezzo decide la quota (ff.hlsl, houseVolume): sopra
    // l'altezza dei muri la casa va all'indietro: di quanto, in pixel del rilievo, che sono la metà di quelli del gioco (f.z e f.y insieme lo dicono)
    const float tetto = casa * smoothstep(0.5, 6, (f.z - 3) * 1200 - 2 * f.y / S + 10);
    float pende = smoothstep(lerp(0.33, 0.27, tetto), lerp(0.45, 0.37, tetto), inclina);
    if (casa > 0.5 && pende > 0 && inclina < 0.80)
    {
        // un tetto finisce contro il cielo; se sopra c'è ancora un muro questa è una roccia, una scarpata, un rampicante: ne tiene poca
        float muro = 0;
        for (uint a = 1; a <= 4; a++)
        {
            int2 q = int2(p.x, p.y - int(round((26 + 34 * a) * S)));
            if (q.y < disegnato.y) break;
            float2 n = Nt[q].xy;
            if (G[q].z > 2.5 && n.y * SU_Y + sqrt(saturate(1 - dot(n, n))) * SU_Z < 0.29) muro += 0.34;
        }
        roccia = (1 - smoothstep(0.66, 0.82, inclina)) * max(saturate(muro), saturate((media9.g - 0.5 * (media9.r + media9.b)) * 12 - 0.8));
        pende *= 1 - 0.85 * roccia;
    }
    float luce3 = dot(c - media3, 1.0 / 3), su = dot(normalize(casa > 0.5 ? lerp(N, lerp(largo, forma, 0.55 * pende * m), 0.45 + 0.40 * m) : lerp(N, normalize(largo + forma), 0.45 + 0.20 * m)), SU);
    // su un tetto si posa ovunque, su un muro solo dove sporge qualcosa
    // (vicino a terra una casa non ha tetti: scalini calpestati, porte, le rocce su cui poggia)
    float basso = casa > 0.5 ? 1 - smoothstep(55, 135, quota / S) : 0;
    pende *= 1 - 0.6 * basso;
    float soglia = lerp(0.92, casa > 0.5 ? lerp(0.68, min(inclina - lerp(0.05, 0.16, smoothstep(0.38, 0.66, inclina)), 0.49), pende) + max(0.14 * basso, 0.15 * roccia) : 0.69, m), piano = 0.11;
    if (casa < 0.5)
    {
        // Foglie, rami, sassi: i ciuffi dipinti chiari stanno in alto, i vuoti tra l'uno e l'altro restano scuri; la foglia sola conta
        // meno, se no è una grana. Una chioma, un cespuglio, un covone ne prendono di più verso la cima
        float dritto = 1 - smoothstep(0.08, 0.38, dot(forma, SU));      // un tronco, un palo: la corteccia non la prende
        su += clamp(luce3 * lerp(0.5, 0.75, saturate(S)) + dot(media3 - media9, 1.0 / 3) * 3.4, -0.42, 0.30 * (1 - dritto)) - 0.18 * dritto;
        piano = lerp(0.26, 0.13, saturate(S));
        float sopra = 0;
        for (uint n = 0; n < 4; n++)
        {
            int2 q = int2(p.x, p.y - int(round((14 << n) * S)));
            if (q.y < disegnato.y) { sopra += 0.5; continue; }
            float4 g = G[q];
            sopra += g.z > 1.5 && abs(q.y + g.x - riga) < 6 * S;
        }
        su += (0.15 - 0.035 * sopra) * (1 - dritto);
    }
    else                                                    // le file delle tegole, le fessure delle rocce sotto i muri: lì il bianco si rompe
        su += clamp(luce3 * 0.35 + dot(media3 - media9, 1.0 / 3) * 1.25, -0.30, 0.06);
    float k = smoothstep(soglia - piano, soglia + piano, su + 0.30 * (grana - 0.5));
    // Le rocce su cui poggiano le mura scendono in pendenza fino a terra: sotto non hanno una parete, come ce l'ha un tetto. La neve sta sui
    // ripiani, non cola giù come vernice. Lo stesso il fianco di una scogliera, che è grigio: le foglie hanno sempre un colore
    if (inclina > 0.28 && inclina < 0.95)
    {
        float alto9 = max(media9.r, max(media9.g, media9.b)), tinta9 = (alto9 - min(media9.r, min(media9.g, media9.b))) / max(alto9, 0.03), grigio = 1 - smoothstep(0.30, 0.42, tinta9);
        // (le mura sulle rocce le dice il motore: ff.hlsl, `rocks`)
        float masso = casa > 0.5 ? step(Nt[p].z, -0.5) * smoothstep(0.30, 0.42, inclina) * (1 - smoothstep(0.86, 0.95, inclina)) * smoothstep(3, 12, quota / S)
                                 : grigio * smoothstep(0.28, 0.38, inclina) * (1 - smoothstep(0.58, 0.76, inclina)) * smoothstep(20, 60, f.x / S);
        float ripiano = dot(normalize(N + largo), SU) - inclina - 0.07 + 0.9 * (inclina - 0.80) + clamp(luce3 * 0.35 + dot(media3 - media9, 1.0 / 3) * 0.8, -0.20, 0.06);
        k = lerp(k, smoothstep(-0.09, 0.09, ripiano + 0.30 * (grana - 0.5) - 0.3 * (1 - m)), masso);
    }
    // il filo alto: sopra c'è un'altra cosa, o niente
    float alta = ((casa > 0.5 ? 0.9 : 0.5) + 1.2 * m + 1.4 * (grana - 0.4)) * S, filo = 0;
    for (uint j = 1; j <= 3; j++)
    {
        int2 q = int2(p.x, p.y - int(ceil(alta * j / 3)));
        if (q.y < disegnato.y) break;
        float4 g = G[q];
        if (g.z < 1.5) { filo = (1.15 - 0.25 * j) * smoothstep(0.75, 0.95, formaDi(Nt[q]).z); break; }  // sulla parete dipinta continua la roccia
        if (abs(q.y + g.x - riga) > 5 * S && !(casa > 0.5 && g.z > 2.5))
        {
            if (q.y + g.x > riga) break;                    // sta davanti: questo non è un orlo suo, è dove l'altra lo copre
            // il gioco taglia gli alberi e le rocce alte in pezzi, sempre in orizzontale; un orlo vero qui in orizzontale non va quasi mai
            int lato = int(round(5 * S));
            float4 a = G[int2(max(p.x - lato, 0), q.y)], b = G[int2(min(p.x + lato, fine.x), q.y)], a1 = G[int2(max(p.x - lato, 0), p.y)], b1 = G[int2(min(p.x + lato, fine.x), p.y)];
            bool pari = min(a.z, b.z) > 1.5 && abs(q.y + a.x - riga) > 5 * S && abs(q.y + b.x - riga) > 5 * S && abs(p.y + a1.x - riga) < 5 * S && abs(p.y + b1.x - riga) < 5 * S;
            if (!pari) filo = 1.15 - 0.25 * j;
            break;
        }
    }
    // con poca neve un filo bianco attorno a ogni ciuffo di foglie sarebbe un contorno disegnato: c'è solo dove ce n'è già
    if (casa < 0.5) filo *= lerp(saturate(2.2 * k), 1, smoothstep(0.40, 0.85, m));
    k = max(k, filo * smoothstep(0.02, 0.30, m) * smoothstep(-0.25, 0.10, dot(largo, SU)));
    // Un fiore, un fungo, un sassolino (ff.hlsl non dà loro un rilievo): la neve riempie i vuoti tra gli steli e i colori ne spuntano. Coperti
    // come il resto erano macchie bianche piene di buchi neri
    if (casa < 0.5 && f.z < 2.0002 && all(abs(Nt[p].xy) < 0.004))
    {
        float alto3 = max(media3.r, max(media3.g, media3.b)), vivo = smoothstep(0.15, 0.40, (alto3 - min(media3.r, min(media3.g, media3.b))) / max(alto3, 0.05));
        float vuoto = 1 - smoothstep(0.55, 1.0, dot(c, 1) / max(dot(media9, 1), 0.10));
        k = lerp(k * lerp(1, 0.40, vivo), 0.92, vuoto * (1 - smoothstep(8, 30, f.x / S)) * lerp(0.55, 1, vivo));
    }
    // all'inizio (e mentre si scioglie) è a chiazze anche sulle cose in piano, come sul prato
    float2 chiazze = s * float2(1, 1.4);
    k *= smoothstep(-0.05, 0.25, 1.25 * m - 0.55 * nuvole(chiazze + 71, 150) - 0.35 * sparse(chiazze + 517, 34));
    k *= smoothstep(0, 0.30, m) * (casa > 0.5 ? 0.96 : 0.88) * scoperto(media3) * (1 - saturate(f.w));
    c = lerp(c, bianco() * (0.95 + 0.10 * grana) + (casa > 0.5 ? 0.35 : 0.8) * luce3 * (1 - 0.5 * m), k);
    N = normalize(lerp(N, normalize(lerp(N, largo, 0.75) + 0.20 * SU), k));
}

// Addosso a chi sta fuori ne resta un velo: sulle spalle, sul cappello, sulla groppa. La grana è quella del suo vestito, così cammina con
// lui; quanta ne tiene lo dice il motore (render/variety.h: sui demoni e sul fuoco si scioglie)
void spolvera(int2 p, float4 f, float3 N, inout float3 c)
{
    const float quanta = quantaNeve(p) * saturate(Nt[p].z);
    if (quanta < 0.05) return;
    for (int i = -1; i < 2; i++)        // in una stanza no
        if (G[int2(p.x, clamp(p.y + int(f.x) + int(24 * S) * i, 0, int(dim.y) - 1))].z < -1.5) return;
    const float chiaro = dot(c, float3(0.30, 0.58, 0.12)), su = dot(N, SU) + 0.45 * (chiaro - 0.30);
    const float k = smoothstep(0.66, 0.97, su) * smoothstep(0.10, 0.75, quanta) * sciolta(float2(p.x, p.y + f.x), posto(p));
    c = lerp(c, bianco() * 1.08, 0.55 * k * (1 - saturate(f.w)));
}

// Il gioco taglia gli alberi dritti in basso e dipinge sul terreno quello che manca, rami bassi e radici: se la neve lo coprisse resterebbe
// il taglio. La larghezza del taglio sta nel tipo del pezzo (ff.hlsl): più è largo, più il dipinto scende. Al riparo di quello che sta
// sollevato da terra, assi e ripiani, ne arriva meno
float riparo(int2 p)
{
    float tot = 0;
    const int lato = leggera ? 4 : 5, di = leggera ? 2 : 1;
    for (int j = -lato; j <= lato; j += di)
    {
        int x = clamp(p.x + int(round(j * 10 * S)), 0, int(dim.x) - 1);
        for (int i = 0; i < 9; i++)
        {
            int y = p.y - int(round((3 + i * 11) * S));
            if (y < disegnato.y) break;
            float4 g = G[int2(x, y)];
            if (g.z < 1.5) continue;
            for (float passo = 5.5; passo > 0.6 && i > 0; passo *= 0.5)     // il bordo, più di preciso
            {
                int giu = y + int(round(passo * S));
                float4 h = G[int2(x, giu)];
                if (h.z < 1.5) continue;
                y = giu;
                g = h;
            }
            float taglio = min((g.z - 2) * 2500, 200) * S;
            if (g.z > 2.09) break;
            if (taglio > 4 * S) tot += (1 - smoothstep(0.30, 0.66, (p.y - y) / taglio)) * (1 - smoothstep(0.45, 0.90, g.x / taglio));    // le chiome alte no
            else if (g.x > 12 * S && g.x < 95 * S)          // una panca, un tavolo; le assi strette di una staccionata non riparano
                tot += (1 - smoothstep(0.8, 1.9, (p.y - y) / g.x)) * smoothstep(8.5, 12.5, abs(g.y) / S);
            break;
        }
    }
    return tot / (leggera ? 5 : 11);            // ai lati meno: ne esce un tondo, non un rettangolo
}

// A 1/4, da sfumare: xy la forma del terreno (come Nt) per quanto terreno c'è (w), così tra un rombo e l'altro non fa spigoli; z il riparo
void faiDintorni(uint3 id)
{
    uint2 p = id.xy + rett.xy;
    if (any(p >= rett.zw)) return;
    float3 r = 0;
    const uint punti = leggera ? 4 : 16;
    for (uint i = 0; i < punti; i++)
    {
        uint2 q = p * 4 + (leggera ? SPARSI[i] : uint2(i & 3, i >> 2));
        float z = G[q].z;
        if (z < 1.5) r += float3(z > -0.5 && z < 0.2 ? Nt[q].xy : float2(0, 0), 1);
    }
    U0[p] = float4(r.xy / punti, manto > 0 ? riparo(p * 4 + 2) : 0, r.z / punti);
}
[numthreads(8, 8, 1)] void Dintorni(uint3 id : SV_DispatchThreadID) { faiDintorni(id); }
[numthreads(8, 8, 1)] void DintorniL(uint3 id : SV_DispatchThreadID) { leggera = true; faiDintorni(id); }

// g: la forma di quello che è dipinto qui; larga: quella di qui intorno, senza spigoli
// Quanto è fonda l'acqua qui intorno (0-1). acqua: quella di Chiaro, sfumata; la quarta potenza fa contare di più dove è più fonda
float fondale(float2 acqua) { return sqrt(sqrt(max(acqua.y, 0) / max(acqua.x, 1e-4))); }
// L'acqua aperta sotto la neve: spenta e fredda
float3 dInverno(float3 c) { return lerp(dot(c, float3(0.30, 0.58, 0.12)) * float3(0.84, 0.99, 1.12), c, 0.38) * 0.82; }
// Quanto resta aperta d'inverno (0 gela). Il fondo è rispetto a quello di tutto lo specchio d'acqua (G.x, ff.hlsl): uno stagno è 0, un lago basso no
float aperta(float fonda) { return smoothstep(0.49, 0.58, fonda); }

// Le crepe di uno stagno gelato: lunghe, spezzate, una parte soltanto si è aperta. s: il posto a terra (pixel 2x, y verso chi guarda); scala:
// quanto sono lunghe; aperte: quante, 0-1; spesso: quanto si vede in giù nel ghiaccio. x: quanto è bianca la crepa; y: la sua parete, che da lei
// scende nel ghiaccio trasparente e si perde
float2 crepe(float2 s, float scala, float aperte, float spesso)
{
    s += 36 * (float2(nuvole(s + 11, 44), nuvole(s + 211, 44)) - 0.5) + 11 * (float2(nuvole(s + 31, 9), nuvole(s + 97, 9)) - 0.5);
    const float2 q = s / scala, f = frac(q);
    const int2 i = int2(floor(q));
    float2 suo = 0;
    int2 dove = 0;
    uint nome = 0;
    float d = 9;
    for (int a = 0; a < 9; a++)
    {
        const int2 g = int2(a % 3, a / 3) - 1;
        const uint h = caso(i + g);
        const float2 r = g + 0.12 + 0.76 * float2(h & 1023, (h >> 10) & 1023) / 1023 - f;
        if (dot(r, r) < d) { d = dot(r, r); suo = r; dove = g; nome = h; }
    }
    const float punto = 0.8 / MEZZO, grossa = 0.5 + nuvole(s + 503, 24);
    float crepa = 0, su = 9999, forte = 0;
    for (int b = 0; b < 25; b++)
    {
        const int2 g = dove + int2(b % 5, b / 5) - 2;
        if (b == 12) continue;
        const uint h = caso(i + g);
        const float2 r = g + 0.12 + 0.76 * float2(h & 1023, (h >> 10) & 1023) / 1023 - f, n = normalize(r - suo);
        const float e = dot(0.5 * (r + suo), n) * scala;    // quanto è lontano il lato fra le due zolle
        const float quanto = saturate((caso1(caso(int2(min(h, nome), max(h, nome))), 8) - 1 + aperte) / aperte);
        const float largo = (0.5 + 2.4 * quanto * quanto) * grossa, orlo = punto * (1 + abs(n.y));
        if (quanto > 0) crepa = max(crepa, (0.45 + 0.55 * quanto) * smoothstep(largo + orlo, max(largo - orlo, 0), e) * min(1, 1.6 * largo / orlo));
        if (n.y < 0 && e < -n.y * su) { su = e / -n.y; forte = quanto; }
    }
    // la parete ha le sue righe, dritte in giù
    return float2(crepa, forte * exp(-su / (spesso * (0.55 + 0.9 * nuvole(float2(s.x, 0.12 * s.y) + 89, 12)))));
}

// acqua: quanta ce n'è qui intorno, larga e sfumata: il gioco la taglia a rombi, e un orlo che li segue sarebbe a denti di sega
#ifndef BANCO
// Le orme di chi cammina nella neve (render/footprints.cpp). Per ognuna: posto, verso del piede; mezza lunghezza, mezza larghezza, quanto è
// fonda (piano piano si riempie), se è tonda (1: uno zoccolo, una zampa; 2: una zampa enorme, con gli artigli). Dà quanto lì la neve è più su o più giù del suo piano, in pixel, e
// quanto ci si è dentro. Il terreno è visto di scorcio: in giù un pixel ne vale 2,2.
StructuredBuffer<float4> Anello : register(t15);
static const int QUADRETTO = 64, ATTORNO = 16;
// la zampa di una bestia enorme: il cuscino, e quattro dita aperte che finiscono con l'unghia. 1 = l'orlo
float artiglio(float2 q)
{
    const float2 v = q + float2(0.60, 0);
    const float dito = clamp(floor(atan2(v.y, v.x) / 0.52), -2, 1) * 0.52 + 0.26;
    const float2 d = float2(cos(dito), sin(dito)), e = float2(dot(v, d) - 0.90, dot(v, float2(-d.y, d.x)));
    return min(length(float2(q.x + 0.30, q.y) / float2(0.60, 0.64)), length(e / float2(0.70, 0.29 * (1 - 0.60 * saturate(e.x / 0.70)))));
}
float2 calpestata(float2 p, uint da, uint quante, float2 grossi, float mucchi)
{
    float giu = 0, su = 0, dentro = 0;
    for (uint i = 0; i < min(quante, 48u); i++)
    {
        const uint j = da + i, quale = asuint(Anello[orme.z + (j >> 2)][j & 3]);
        const float4 a = Anello[orme.x + 2 * quale], b = Anello[orme.x + 2 * quale + 1];
        const bool enorme = b.w > 1.5;                      // una zampa con gli artigli: i suoi orli sono rotti a pezzi più grossi
        const float2 d = (p - a.xy) * float2(1, 2.2) + (enorme ? 0.22 * b.y * grossi : 0), q = float2(dot(d, a.zw), dot(d, float2(-a.w, a.z))) / b.xy;
        if (dot(q, q) > 9) continue;
        // una suola: larga davanti, stretta in mezzo, poi il tallone
        const float suola = lerp(0.72, 1.0, smoothstep(-0.25, 0.30, q.x)) + 0.10 * smoothstep(-0.35, -0.65, q.x);
        const float r = enorme ? artiglio(q) : length(float2(q.x, q.y / lerp(suola, 1, b.w))), fonda = (enorme ? 0.45 : 0.90) * b.y * b.z;
        giu = max(giu, fonda * (1 - smoothstep(0.50, 1.02, r)));
        dentro = max(dentro, b.z * (1 - smoothstep(0.62, 1.08, r)));
        su = max(su, mucchi * fonda * saturate(1 - abs(r - 1.24) / 0.40));
    }
    return float2(su * (1 - dentro) - giu, dentro);
}
// quante ce ne sono nel quadretto di un punto, e dove comincia il loro elenco
uint2 vicine(int2 p)
{
    if (orme.w == 0) return 0;
    const uint2 q = uint2(max(p - finestra.xy + ATTORNO, 0)) / QUADRETTO;
    const uint i = q.y * orme.w + min(q.x, orme.w - 1), v = asuint(Anello[orme.y + (i >> 2)][i & 3]);
    return uint2(v & 255, v >> 8);
}
// ... e come si vedono: k quanta neve c'è qui, terra quello che c'è sotto, poca quanto se ne vede in fondo
void lasciaOrme(int2 p, float k, float3 larga, float3 terra, float poca, inout float3 c, inout float3 t)
{
    const uint2 passi = vicine(p);
    [branch] if (passi.x == 0 || k <= 0.02) return;
    const float2 s = posto(p) * float2(1, 2);
    // i contorni li sbriciola la neve che ci ricade dentro
    const float2 rotti = float2(nuvole(s + 733, 4.5), nuvole(s.yx + 57, 4.5)) - 0.5, qui = p - finestra.xy + 0.5 - unione.xy + 2.6 * S * rotti * float2(1, 0.5);
    const float sbriciola = smoothstep(0.30, 0.70, nuvole(s + 401, 7));
    const float2 grossi = float2(nuvole(s + 211, 17), nuvole(s.yx + 91, 17)) - 0.5;
    // la neve spinta fuori fa un mucchietto qua e là, non un anello
    const float mucchi = 0.34 * smoothstep(0.42, 0.72, nuvole(s + 877, 9));
    const float2 h = calpestata(qui, passi.y, passi.x, grossi, mucchi);
    const float2 sale = float2(calpestata(qui + float2(1, 0), passi.y, passi.x, grossi, mucchi).x, calpestata(qui + float2(0, 1), passi.y, passi.x, grossi, mucchi).x) - h.x;
    // in fondo è pressata, sta in ombra e prende il colore del cielo; dove ce n'è poca si vede la terra
    c = lerp(c, terra * 0.85, 0.75 * h.y * k * poca);
    c *= lerp(1, float3(0.57, 0.64, 0.76), (0.62 + 0.26 * sbriciola) * h.y * k);
    c *= 1 + 0.09 * saturate(1.5 * h.x / S) * sbriciola * k;
    const float3 bordo = inVista(posata(normalize(lerp(float3(0, 0, 1), larga, 0.8)), normalize(float3(-sale.x, sale.y / 2.2, 0.60))));
    t = normalize(lerp(t, bordo, k * saturate(2.5 * (abs(sale.x) + abs(sale.y)) + h.y)));
}
#endif
static const float3 VIVA = float3(0.90, 0.30, 1.20);      // quella dipinta: quanto chiara, quanto contano le gobbe, quanto i colori
// Quanto la neve dipinta dal gioco lascia scoperto: è chiara tutta intorno e senza giallo, un lichene o la sabbia no
float nonDipinta(float3 c, float intorno) { return lerp(1, scoperto(c), smoothstep(0.50, 0.64, intorno) * (1 - smoothstep(0.04, 0.12, c.r - c.b))); }
void imbiancaTerra(int2 p, inout float4 f, float alto, float intorno, float2 acqua, float radice, float riparato, float3 g, float3 larga, inout float3 c, inout float3 t, out float ghiaccio)
{
    ghiaccio = 0;                                           // quanto se ne vede: lì faiAcqua ci specchia le cose
    const float quanta = quantaNeve(p);
    if (quanta < 0.004 || f.z < -1.5) return;
    float3 dipinto = c;
    c = inverno(c, quanta, 0.72 * (1 - smoothstep(0.10, 0.40, f.z)));
    // sull'acqua non si posa, nemmeno dove è bassa e si vede il fondo
    float2 s = posto(p) * float2(1, 2);
    // Una riva che scende piano, una pozza: un velo d'acqua sull'erba, che gela e si copre di neve. Un fiume, un lago no
    const float fonda = fondale(acqua), tutta = 1 - aperta(fonda + 0.05 * (nuvole(s + 613, 40) - 0.5) + 0.03 * (nuvole(s + 7, 11) - 0.5));
    // A riva gela sempre un orlo, largo uguale dappertutto: segue l'acqua sfumata, non i suoi rombi, e lascia aperti i bracci stretti
    const float orlo = 1 - smoothstep(0.46, 0.62, acqua.x + 0.14 * (nuvole(s + 613, 40) - 0.5) + 0.05 * (nuvole(s + 7, 11) - 0.5));
    float gela = 0, chiusa = 0, lastra = 0, mossa = 0;      // quanto è ghiaccio, quanto il vento ne ha spazzato via la neve, la grana di quella che resta
    [branch] if (f.z > 0.004 && (f.z < 0.9 || f.x < 0.02))  // uno stagno gela anche nel mezzo, al largo di un fiume non c'è da guardare
    {
        gela = max(tutta, orlo * (1 - smoothstep(0.20, 0.42, f.z)));
        gela *= smoothstep(0, 0.22, 1.4 * quanta - 0.12 - 0.62 * smoothstep(0.30, 0.90, acqua.x) - 0.16 * nuvole(s + 97, 90));      // prima a riva, poi nel mezzo
        // dove resta aperta è acqua d'inverno: l'erba sul fondo, dove si vede, è spenta e fredda. L'acqua al largo resta la sua
        const float fredda = smoothstep(0.02, 0.15, f.z) * max(1 - smoothstep(0.55, 0.92, f.x / max(fonda, 0.05)), 0.72) * smoothstep(0, 0.55, quanta);
        c = lerp(c, dInverno(c), fredda);
        // Dove gela è ferma: sotto la neve l'acqua dipinta si muoverebbe ancora. Quanto si è dentro lo dice l'acqua sfumata: il fondo cambia da
        // un rombo all'altro, e se ne vedrebbero i lati
        chiusa = gela * smoothstep(0.02, 0.10, f.z) * smoothstep(0.26, 0.58, acqua.x + 0.44 * (nuvole(s + 419, 48) - 0.5));
        const float mezzo = smoothstep(0.42, 0.80, acqua.x + 0.20 * (nuvole(s + 419, 48) - 0.5)) * (1 - smoothstep(0.08, 0.25, fonda));
        [branch] if (chiusa > 0.01)
        {
            // Azzurro e freddo, scuro dove si vede in fondo, a chiazze di latte dove si è gelato con la neve dentro
            const float latte = smoothstep(0.46, 0.74, 0.62 * nuvole(s * float2(0.7, 1.2) + 341, 170) + 0.38 * nuvole(s + 877, 42));
            float3 suo = lerp(float3(0.33, 0.49, 0.57), float3(0.07, 0.19, 0.27), mezzo * smoothstep(0.10, 0.58, nuvole(s + 641, 210)));
            suo = lerp(suo * (0.84 + 0.32 * nuvole(s + 641, 60)), float3(0.47, 0.60, 0.67), 0.46 * latte);
            float2 rotto = crepe(s, 310, 0.62, 74);
            if (!leggera) rotto = max(rotto, float2(0.62, 0.50) * crepe(s + 5077, 124, 0.42, 26) * smoothstep(0.38, 0.62, nuvole(s + 1301, 150)));
            suo = lerp(suo, float3(0.50, 0.70, 0.78), 0.72 * rotto.y);
            suo = lerp(suo, float3(0.84, 0.91, 0.95), 0.85 * rotto.x);
            c = lerp(c, suo, chiusa);
        }
        dipinto = lerp(dipinto, c, chiusa);
        // verso riva come sull'erba accanto, se no si vede dov'è cominciata l'acqua
        mossa = chiusa * (1 - 0.75 * mezzo) * 0.30 * (0.55 * sparse(s + 877, 34) + 0.45 * sparse(s.yx + 151, 13) - 0.5);
// la neve resta a riva, e nel mezzo a strisce lunghe come il vento
        lastra = chiusa * smoothstep(0.10, 0.42, mezzo + 0.35 * (nuvole(s + 37, 34) - 0.5)) * (1 - smoothstep(0.56, 0.68, 0.66 * nuvole(s * float2(0.55, 1.5) + 701, 150) + 0.34 * nuvole(s * float2(0.7, 1.4) + 37, 36)));
    }
    else if (f.z >= 0.9) c = lerp(c, dInverno(c), 0.72 * smoothstep(0, 0.55, quanta));
    float m = quanta * lerp(1 - smoothstep(0.004, 0.04, f.z), 1, gela) * asciutto(p);
    if (m < 0.004) return;
    // accanto a un fuoco la terra è zuppa e calpestata: più scura e più spenta di un prato, se no la fiamma la fa gialla
    const float resta = sciolta(p, s), zuppa = 0.85 * (1 - resta) * smoothstep(0, 0.3, m);
    c = lerp(c, lerp(dot(c, 1.0 / 3) * float3(1.08, 0.96, 0.82), c, 0.38) * 0.50, zuppa);
    float passo = 0.6 + 0.8 * nuvole(s + 233, 26);
    for (uint i = 0; i < 6 && radice < 0.004; i++)
        radice = Rad[int2(p.x, min(p.y + int((i + passo) * 9 * S), int(dim.y) - 1))].x * (1 - (i + passo) / 7);
    riparato = smoothstep(0.20, 0.85, riparato + 0.30 * (nuvole(s + 59, 24) - 0.5) * smoothstep(0, 0.2, riparato));
    const float vicino = lerp(media(A2, (p + 0.5) / dim), dot(c, 1.0 / 3), chiusa), ombrello = saturate(max(radice, riparato));
    c = lerp(c, inverno(dipinto, quanta, 0.45), ombrello * (1 - zuppa));      // dipinti a terra o no, i rami sono dello stesso colore
    m *= resta;
    const bool assi = f.z < -0.5 || f.y > 0.5;              // un ponte, un pontile: qualcosa di posato in piano
    // un fiore, un fungo, un sassolino del prato (ff.hlsl): la neve riempie i vuoti e si posa in cima, il resto ne spunta coi suoi colori
    const bool cosina = f.y > 0.2 && f.y <= 0.5 && abs(f.z) < 0.5;
    float riva = 0, largo = (5 + 5 * nuvole(s + 613, 40)) * S, solco = 0, piatto = 0, spunta = 0;
    float3 legno = 0, tinta = 0, tinta2 = 0, attorno = dipinto / 9;
    for (uint r = 0; r < 8; r++)
    {
        int2 q = clamp(p + int2(round(GIRO[r] * (assi ? (r < 4 ? 2.5 : 5.5) * S : largo * float2(1.3, 0.9)))), 0, int2(dim) - 1);
        if (assi) { legno += C[q].rgb / 8; float3 h = C[q].rgb / max(dot(C[q].rgb, 1), 0.06); tinta += h / 8; tinta2 += h * h / 8; piatto += G[q].y > 0.5 || abs(G[q].z + 1) < 0.4 ? 0.125 : 0; }
        else { float z = G[q].z; riva += z < 1.5 ? saturate(9 * z) / 8 : 0; attorno += C[q].rgb / 9; }
    }
    riva = max(riva, assi ? 0 : 0.42 * smoothstep(0.13, 0.31, acqua.x + 0.12 * (nuvole(s + 613, 40) - 0.5)));
    riva *= 1 - max(tutta, orlo);
    // un'aiuola ha un disegno suo, come le assi, ma i suoi colori cambiano da un punto all'altro: quelli del legno no
    const float fiorita = assi && f.z > -0.5 ? smoothstep(0.045, 0.085, sqrt(max(dot(tinta2 - tinta * tinta, 1), 0))) : 0;
    if (cosina || fiorita > 0)
    {
        float4 sue = float4(c, 1);
        for (uint n = 0; n < 8; n++)
        {
            int2 q = clamp(p + int2(round(GIRO[n] * (n < 4 ? 3.0 : 7.0) * S)), 0, int2(dim) - 1);
            if (G[q].y > 0.2 && G[q].z < 1.5) sue += float4(C[q].rgb, 1);
        }
        sue.rgb /= sue.a;
        float sotto = 9;                                    // quanto sta sotto il suo filo alto
        for (uint u = 1; u <= 8 && sotto > 8; u++) if (G[int2(p.x, max(p.y - int(round(u * 1.8 * S)), 0))].y < 0.2) sotto = u;
        const float cima = smoothstep(-0.25, 0.25, 0.25 + 0.75 * nuvole(s + 389, 13) - sotto / 9.0), alto3 = max(sue.r, max(sue.g, sue.b));
        const float vivo = max(fiorita, smoothstep(0.16, 0.42, (alto3 - min(sue.r, min(sue.g, sue.b))) / max(alto3, 0.05)));
        const float vuoto = 1 - smoothstep(0.50, 0.95, dot(c, 1) / max(dot(sue.rgb, 1), 0.10));
        spunta = lerp(0.35 + 0.55 * nuvole(s + 157, 30), (0.45 + 0.40 * nuvole(s + 157, 30)) * (1 - vuoto), vivo) * (1 - 0.85 * cima) * (cosina ? 1 : fiorita)
            * lerp(0.2, 1, smoothstep(0.10, 0.21, dot(sue.rgb, 1.0 / 3)));      // foglie secche, scure e piatte: sotto la neve ci restano
        c = lerp(c, dot(c, float3(0.30, 0.58, 0.12)), 0.25 * smoothstep(0, 0.55, quanta) * (cosina ? 1 : fiorita));
    }
    if (assi) solco = clamp(dot(c, 1) / max(dot(legno, 1), 0.06) - 1, -0.6, 0.4) * smoothstep(0.10, 0.28, (legno.r - legno.b) / max(legno.r, 0.03)) * smoothstep(0.6, 0.9, piatto) * (1 - fiorita);     // una foglia caduta no
    // Al piede di una sponda, tra la sua parete e l'acqua, è fradicio: la neve resta sopra. La parete si cerca in su, un po' di qua e un po' di
    // là, perché non è dritta
    float sotto4 = 0, ripa = 0;
    if (f.z > 0.02) sotto4 = 1 - tutta;                     // e nell'acqua lì sotto non si fa una mensola di ghiaccio
    else if (!assi && riva < 0.42)
        for (uint w = 1; w <= 5; w++)
        {
            const int2 q = int2(p.x, min(p.y + int(round(w * 13 * S)), int(dim.y) - 1));
            if (G[q].z > 0.02 && G[q].z < 1.5) { sotto4 = saturate(1.6 - 0.2 * w) * aperta(fondale(A1.SampleLevel(fermo, (q + 0.5) / dim, 0).zw)); break; }
        }
    const float storto = 24 * (nuvole(s + 331, 22) - 0.5);
    [branch] if (sotto4 > 0)
        for (uint h = 0; h < 12; h++)
        {
            const float lontano = 4.0 + (f.z > 0.02 ? 6.5 : 4.0) * h;
            const int2 q = clamp(p + int2(round(float2(((h % 3) - 1.0) * (5 + 0.35 * lontano) + storto, -lontano) * S)), 0, int2(dim) - 1);
            const float2 n = Nt[q].xy;                          // il rilievo del terreno è già rispetto al piano: (0, 0) guarda in su
            if (G[q].z < 1.5) ripa += 0.34 * (1 - smoothstep(0.55, 0.85, sqrt(saturate(1 - dot(n, n)))));
        }
    m *= (1 - smoothstep(0.02, 0.42, riva)) * (1 - sotto4 * smoothstep(f.z > 0.02 ? 0.10 : 0.20, f.z > 0.02 ? 0.45 : 0.70, ripa + 0.3 * (nuvole(s + 271, 18) - 0.5)));
    float verde = saturate((dipinto.g - max(dipinto.r, dipinto.b)) * 9), grana = 0.55 * sparse(s, 190) + 0.45 * sparse(s + 517, 34);
    // sull'erba tiene tutta; dove si cammina (strade, terra battuta) resta a chiazze sottili e lascia vedere le pietre
    float passata = 0.55 * nuvole(s + 97, 420) + 0.45 * sparse(s + 911, 120), dune = 0.6 * nuvole(s, 260) + 0.4 * sparse(s + 43, 70);
    // le pietre si leggono sotto la neve, i fili d'erba no: sul prato la forma del terreno un po' sfocata
    float prato = assi ? 0 : max(smoothstep(0.012, 0.055, dipinto.g - 0.5 * (dipinto.r + dipinto.b)), smoothstep(0.012, 0.040, attorno.g - 0.5 * (attorno.r + attorno.b)));
    float dolce = 0;
    for (int j = 0; j < 9 && prato > 0; j++)
    {
        if (leggera && (j & 1) == 0) continue;              // i quattro accanto
        float2 q = float2(j % 3 - 1, j / 3 - 1);
        q *= (dot(q, q) > 1.5 ? 2.9 : 2.3) * (1 + 0.5 * (nuvole(s + 71 * j, 9) - 0.5)) * S;       // mai la stessa crocetta
        dolce += (Alto[clamp(p + int2(round(q)), 0, int2(dim) - 1)] - Alto[p]) / (leggera ? 5 : 9);
    }
    // accanto alla neve dipinta, tanto più chiara, ogni altra cosa sembra una buca, e una chiazza di sabbia in un prato un'altura: lì conta
    // solo la loro grana minuta
    const float chiaro = dot(c, 1.0 / 3);
    alto = lerp(alto, 1.6 * (chiaro - vicino), max(saturate(4 * innevato) * smoothstep(0.01, 0.07, intorno - vicino), smoothstep(0.02, 0.06, abs(vicino - intorno))));
    alto *= 1 - chiusa;
    dolce = alto + dolce * prato * (1 - chiusa) + mossa;
    // Una collina, una roccia, un arco dipinti: la neve sta dove guardano in su. Le cime sono dipinte più chiare delle fessure lì accanto, e
    // correggono la forma dove è incerta. Prima si imbianca quello che è più in piano
    float pendio = smoothstep(0.01, 0.07, 1 - min(larga.z, g.z));
    float k = smoothstep(0, lerp(0.30, 0.95, assi ? 0 : smoothstep(0.02, 0.30, riva)), m * lerp(0.94 + 0.34 * (passata - 0.5), 1.20, verde) - 0.55 * grana - 0.55 * (1 - pendio) * clamp(lerp(dolce, alto, 0.3), -0.25, 0.30) - 0.10 + 1.1 * min(solco + 0.05, 0));
    // i rami bassi e le radici dipinti a terra ne prendono come il loro albero: sui ciuffi chiari, non nei vuoti scuri. Più in fuori è piena
    // (un prato vivo non è un ramo: lì la neve arriva lo stesso, e ne spunta appena qualche filo)
    const float soffice = smoothstep(0.05, 0.11, dipinto.g - max(dipinto.r, dipinto.b)) * smoothstep(0.09, 0.16, vicino);
    k = lerp(k, min(k, smoothstep(-0.03, 0.09, 0.8 * (chiaro - vicino) + 1.8 * (vicino - intorno) + 0.06 * (grana - 0.5) + 0.27 * soffice)), ombrello);
    if (cosina || fiorita > 0) k = lerp(k, smoothstep(0.1, 0.7, m), cosina ? 1 : fiorita) * (1 - spunta);
    if (pendio > 0)
    {
        float scarto = g.z - larga.z;                       // un muro conta, il poco che cambia tra un rombo e l'altro no
        float q = larga.z + clamp(sign(scarto) * max(abs(scarto) - 0.12, 0), -0.5, 0.04) + 0.22 * clamp((vicino - intorno) / (intorno + 0.12), -0.7, 0.7)
            + 0.12 * clamp((chiaro - vicino) / (vicino + 0.12), -0.8, 0.8) + 0.14 * (grana - 0.5) - 0.20 * (1 - m);
        k *= lerp(1, smoothstep(0.77, 0.88, q), pendio);
    }
    const float libera = nonDipinta(dipinto, intorno);
    k *= smoothstep(0, 0.85, resta);                        // e lì attorno è un velo, non una coperta
    k *= smoothstep(0.045, 0.085, intorno);                 // dentro un portone, una grotta dipinta: lì non ne arriva
    if (dot(c, 1) < 0.10)                                   // il vuoto intorno alle isole è nero, e nero resta; una crepa no
    {
        int2 a = max(p - int(round(11 * S)), 0), b = min(p + int(round(11 * S)), int2(dim) - 1);
        k *= smoothstep(0.02, 0.10, dot(c + 0.25 * (C[int2(a.x, p.y)].rgb + C[int2(b.x, p.y)].rgb + C[int2(p.x, a.y)].rgb + C[int2(p.x, b.y)].rgb), 1));
    }
    k *= 1 - saturate(f.w);                                 // il fumo, una scia, il sangue di chi si muove: la neve sta sotto
    k *= 1 - 0.97 * lastra;
    ghiaccio = chiusa * (1 - k);
    t = normalize(lerp(t, SU, chiusa));
    c *= 1 - 0.9 * k * (1 - k) * libera * (1 - 0.6 * chiusa);                    // dove si scioglie la terra è bagnata; dove comincia quella dipinta no
    k *= max(libera, 0.55 * (1 - saturate(4 * innevato)));   // una macchia dipinta in mezzo a un prato: un velo, se no è un'isola più bianca
    const float3 terra = c;
    c = lerp(c, bianco() * (0.87 + 0.22 * dune) + lerp(lerp(0.50, 0.18, max(verde, prato)), 0.15, pendio) * (1 - 0.5 * saturate(4 * innevato)) * clamp(dolce, -0.2, 0.3) + 0.22 * solco, k * (0.92 + 0.08 * verde));
    float2 e = float2(9, 0), o = float2(nuvole(s + e.xy, 62) - nuvole(s - e.xy, 62), nuvole(s + e.yx, 62) - nuvole(s - e.yx, 62));
    if (!leggera) o += 1.6 * float2(nuvole(s + 4 * e.xy, 260) - nuvole(s - 4 * e.xy, 260), nuvole(s + 4 * e.yx, 260) - nuvole(s - 4 * e.yx, 260));
    float3 morbido = inVista(posata(normalize(lerp(float3(0, 0, 1), larga, 0.8)), float3(-o.x * 0.9, o.y * 0.9, 1)));
    t = normalize(lerp(t, normalize(lerp(t, morbido, 0.85)), k));
#ifndef BANCO
    lasciaOrme(p, k, larga, terra, 1 - smoothstep(0.30, 0.75, quanta), c, t);
#endif
    f.z *= 1 - max(k, gela);                                // sotto la neve, e dov'è ghiaccio, non c'è più acqua che luccica e fa le onde
}

void faiPrepara(uint3 id)      // A0 = la riga di terra delle case, A1 = la luminosità larga del terreno, A2 = quella a 1/4, A3 = i dintorni
{
    int2 p = id.xy + rett.xy, m = int2(dim) - 1;
    if (any(p >= int2(rett.zw))) return;
    float4 forma = G[p];
    float3 c = C[p].rgb, f = forma.xyz;
    float2 n = Nt[p].xy;
    // Fuori dall'immagine basta quello che serve alle ombre e ai bagliori: dov'è ogni cosa, e quanto è chiaro il posto
    const bool lontano = any(p < finestra.xy - 16) || any(p >= finestra.zw + 16);
    if (f.z > 1.5)
    {
        float stanza = f.y < 0 ? -1 : 0;
        f.y = abs(f.y);
        if (f.z > 2.5)
        {
            float2 k = A0.SampleLevel(fermo, (p + 0.5) / dim, 0).xy;
            if (k.y > 0.01) f.x = k.x / k.y - p.y;
        }
        float3 N = float3(n, sqrt(saturate(1 - dot(n, n))));
        [branch] if (manto > 0 && !lontano)
        {
            [branch] if (f.z < 2.1 || f.z > 2.5) imbiancaCosa(p, G[p], f.x, c, N);
            else spolvera(p, G[p], N, c);
        }
        prepara(p, float4(c, 1), float4(N, f.z > 2.5 && Nt[p].z > 0 ? Nt[p].z : -forma.w), float4(max(f.x, 0), f.y, stanza, f.z > 2.5 ? f.z - 2 : f.z > 2.1 ? 0.5 : 0));
        return;
    }
    float4 q = Rad[p];
    [branch] if (lontano)
    {
        prepara(p, float4(lerp(c, BIANCO, 0.9 * smoothstep(0, 0.6, quantaNeve(p)) * (f.z < 0.1 && any(c > 0.008) ? 1 : 0)), q.x * 0.9804), float4(SU, 0),
            q.x > 0.004 ? float4(q.x * max(q.y, 0), q.y, saturate(f.z), 0) : float4(0, 4 * S, saturate(f.z), f.z < -1.5 ? -2 : f.z < -0.5 ? -1 : 0));
        return;
    }
    float2 d = 3 * float2(Alto[min(p + int2(1, 0), m)] - Alto[max(p - int2(1, 0), 0)], Alto[min(p + int2(0, 1), m)] - Alto[max(p - int2(0, 1), 0)]);
    float4 qui = morbida(A3, (p + 0.5) / dim);
    float3 g = float3(0, 0, 1), larga = g;
    if (f.z > -0.5 && f.z < 0.2) { g = formaDi(Nt[p]); larga = formaDi(qui / max(qui.w, 0.05)); }
    // il dipinto ha già le sue ombre: la luce segue la forma a metà, se no sono scure due volte
    float3 r = normalize(float3(-d.x, d.y, 1)), t = inVista(posata(normalize(lerp(float3(0, 0, 1), larga, FORMA)), float3(r.xy, 1)));
    if (q.x > 0.004)
        t = normalize(lerp(t, normalize(float3(q.zw + r.xy * 0.85, sqrt(saturate(1 - dot(q.zw, q.zw))))), q.x));
    // le pozzanghere: quando piove l'acqua si ferma a chiazze, dove il terreno è più basso (più scuro) di quello intorno; nell'erba e
    // sulla neve quasi mai, sulle radici e le cose dipinte a terra no, su una parete nemmeno
    float pozza = 0;
    if (bagnato > 0 && f.z > -0.5)
    {
        float2 s = posto(p) * float2(1, 2);
        float intorno = media(A1, (p + 0.5) / dim), sopra = Alto[p] - 1.6 * intorno, verde = saturate((c.g - max(c.r, c.b)) * 9);
        float dove = 0.62 * nuvole(s, 160) + 0.38 * nuvole(s + float2(371, 113), 46);
        pozza = smoothstep(0, 0.17, dove - 0.675 + 0.13 * bagnato - 0.22 * sopra - 0.13 * verde) * smoothstep(0.55, 0.40, intorno) * (1 - saturate(q.x * 4)) * (1 - saturate(f.z)) * (1 - saturate(2.5 * f.y)) * smoothstep(0.96, 0.995, min(g.z, larga.z));
        // ai piedi di un albero no: il gioco ne dipinge le radici e i rami bassi sul terreno
        for (uint i = 1; i <= 5 && pozza > 0; i++)
        {
            float4 g = G[int2(p.x, max(p.y - int(i * 13 * S), 0))];
            if (abs(g.z - 2) < 0.1 && g.x < 120 * S) pozza *= saturate((i * 13 - 22) / 43.0);
        }
        if (manto > 0) pozza *= saturate(1 - 2.5 * quantaNeve(p));
        t = normalize(lerp(t, SU, pozza));
    }
    float ghiaccio = 0;
    if (manto > 0)
    {
        const float4 ampio = morbida(A1, (p + 0.5) / dim);
        float intorno = ampio.x / max(ampio.y, 1e-3);
        imbiancaTerra(p, forma, Alto[p] - 1.6 * intorno, intorno, ampio.zw, q.x, qui.z, g, larga, c, t, ghiaccio);
        f.z = forma.z;
    }
#ifndef BANCO
    // La neve che ha dipinto il gioco: qui il terreno è chiaro tutto intorno, e freddo
    [branch] if (innevato > 0.02 && f.z > -0.5 && f.z < 0.05 && f.y < 0.2)
    {
        const float3 suo = C[p].rgb;
        const float4 ampio = morbida(A1, (p + 0.5) / dim);
        const float intorno = ampio.x / max(ampio.y, 1e-3), basso = min(suo.r, min(suo.g, suo.b));
        float neve = saturate(8 * innevato) * smoothstep(0.38, 0.52, intorno) * smoothstep(0.20, 0.40, basso) * (1 - smoothstep(0.10, 0.20, suo.r - suo.b)) * (1 - saturate(3 * q.x)) * (1 - saturate(forma.w));
        neve = lerp(neve, min(neve, 1 - nonDipinta(suo, intorno)), saturate(3 * quantaNeve(p)));       // dove c'è la nostra ci pensa lei
        // Al sole sarebbe un foglio bianco: un po' più scura, con le sue ombre azzurre e le sue gobbe
        const float chiaro = dot(c, 1.0 / 3), piana = media(A2, (p + 0.5) / dim);
        c = lerp(c, max(chiaro * VIVA.x + VIVA.y * clamp(chiaro - piana, -0.25, 0.12) + VIVA.z * (c - chiaro), 0), neve);
        // Le orme si vedono anche lì, pure quando della nostra non ce n'è
        lasciaOrme(p, 0.92 * neve, larga, c, 0, c, t);
    }
#endif
    prepara(p, float4(c, q.x * 0.9804), float4(t, -forma.w),
        q.x > 0.004 ? float4(q.x * max(q.y, 0), q.y, saturate(f.z), 0) : float4(0, 4 * S, saturate(f.z), f.z < -1.5 ? -2 : f.z < -0.5 ? -1 : ghiaccio > 0 ? -0.4 * ghiaccio : 0.2 * pozza));
}
[numthreads(8, 8, 1)] void Prepara(uint3 id : SV_DispatchThreadID) { faiPrepara(id); }
[numthreads(8, 8, 1)] void PreparaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiPrepara(id); }

[numthreads(8, 8, 1)] void Tinta(uint3 id : SV_DispatchThreadID)         // colore medio del terreno a 1/32 (a: ce n'è): dice alle lucciole dov'è l'erba, e com'è la polvere
{
    uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float4 r = 0;
    for (uint i = 0; i < 16; i++)
    {
        uint2 p = q * 32 + uint2(i & 3, i >> 2) * 8 + 4;
        if (all(p < dim) && terreno(p)) r += float4(C[p].rgb, 1);
    }
    U0[q] = float4(r.rgb / max(r.a, 1), r.a > 0);
}
#endif

// ------------------------------------------------------------------------------------------------ geometria a metà misura
float4 mezza(float4 g, float a, float riga)
{
    return pieno(a) ? float4((riga + g.x) * 0.5, g.x * 0.5, g.y * 0.5, g.w > 0.5 ? 1 + g.w : 1)
                    : float4((riga + (a > 0 ? g.y : 0)) * 0.5, g.x * 0.5, 0, g.w < -0.5 ? -1 : min(oggetto(a), 0.99));
}
#ifdef BANCO                            // nel motore la scrive Prepara
[numthreads(8,8,1)] void Geometria(uint3 id : SV_DispatchThreadID)
{
    uint2 p = min(id.xy * 2, dim - 1);
    if (any(id.xy >= (dim + 1) / 2)) return;
    U0[id.xy] = mezza(G[p], C[p].a, p.y);
}
#endif
// da dove parte un raggio: alla base di un albero dal terreno vero, non dal tronco
float2 partenza(float4 g, float riga) { return g.w > 0 && g.w < 1 ? float2(riga, 0) : g.xy; }

// di quanto il centro dello spessore di un pezzo di casa sta dietro alla sua linea di terra (metà misura)
float dietro(float4 c) { return c.w >= 2 ? (c.w - 2) * 300 * S : 0; }

// quanto il punto s ferma un raggio che lì sta alla profondità t: niente se è lo stesso pezzo da cui parte o un'altra casa (da.w: 2 e
// più una casa, -1 il piano di un ponte), poco se parte dalla base dipinta di quell'albero
// Chi sta fuori dall'immagine comincia a far ombra piano, da dove finisce il mondo disegnato in dentro: niente ombre che nascono di colpo
#ifdef BANCO
#define COMPARSO(q) 1
#else
float COMPARSO(float2 q)
{
    float4 d = saturate(float4(q - orlo.xy, orlo.zw - q) * comparsa);
    d *= d * (3 - 2 * d);
    return d.x * d.y * d.z * d.w;
}
#endif
float coperto(float2 s, float t, float4 da, float2 d2, out float4 c)
{
    int2 q = int2(round(s));
    c = 0;
    if (any(q < 0) || any(q >= int2(d2))) return 0;
    c = A0[q];
    if (c.w < 1 || abs(c.x - dietro(c) - t) >= c.z || (c.w > 1.5 && (da.w > 1.5 || da.w < -0.5))) return 0;
    if (abs(c.x - da.x) > 7 * MEZZO) return COMPARSO(q);
    return da.w >= 1 ? (da.y < 2 * MEZZO ? 1 : 0) : 1 - max(da.w, 0);
}

// ------------------------------------------------------------------------------------------------ ombre del sole e della luna
void faiOmbraSole(uint3 id)
{
    const uint RAGGI = leggera ? 1 : 2, PASSI = leggera ? 18 : 34;
    float2 d2; A0.GetDimensions(d2.x, d2.y);
    const uint4 zona = ZONA(uint2(d2));
    const uint2 qui = id.xy + zona.xy;
    if (any(qui >= zona.zw)) return;
    float2 p = qui;
    float4 g = A0[qui], c;
    float2 da = partenza(g, p.y);
    float n1 = ign(p + varia.x), n2 = ign(p + float2(47.0, 17.0) + varia.x), n3 = ign(p + float2(11.0, 83.0) + varia.x), tot = 0;
    float az = atan2(verso.y, verso.x), pend = verso.z / length(verso.xy), k = pow(140.0, 1.0 / PASSI);
    for (uint i = 0; i < RAGGI; i++)
    {
        float a = az + apertura * 4 * ((i + n1) / RAGGI - 0.5), su = pend * (1 + 2.4 * apertura * (n3 - 0.5));
        float2 u; sincos(a, u.y, u.x);
        float q = 3 * pow(k, frac(n2 + i * 0.5)), preso = 0;
        for (uint j = 0; j < PASSI; j++, q *= k)
        {
            float t = da.x + u.y * q * 0.5, z = da.y + su * q * SU_Y;
            if (z > zMax * 0.5 || preso >= 1) break;
            preso = max(preso, coperto(float2(p.x + u.x * q, t - z), t, g, d2, c));
        }
        tot += preso;
    }
    UO[qui] = 1 - tot / RAGGI;
}
[numthreads(8, 8, 1)] void OmbraSole(uint3 id : SV_DispatchThreadID) { faiOmbraSole(id); }
[numthreads(8, 8, 1)] void OmbraSoleL(uint3 id : SV_DispatchThreadID) { leggera = true; faiOmbraSole(id); }

// sfuma le ombre senza passare da un oggetto all'altro (par.xy = direzione)
[numthreads(8, 8, 1)] void SfumaOmbra(uint3 id : SV_DispatchThreadID)
{
    float2 d2; A0.GetDimensions(d2.x, d2.y);
    const int4 zona = ZONA(uint2(d2));
    const int2 qui = int2(id.xy) + zona.xy;
    if (any(qui >= zona.zw)) return;
    float4 g = A0[qui];
    float tot = 0, pesi = 0, t0 = partenza(g, qui.y).x;
    for (int i = -4; i <= 4; i++)
    {
        int2 q = clamp(qui + int2(par.xy) * i, zona.xy, zona.zw - 1);
        float4 c = A0[q];
        float w = exp(-i * i / 7.0) * (abs(partenza(c, q.y).x - t0) < 12 * max(MEZZO, 0.5) && (c.w >= 1) == (g.w >= 1) ? 1 : 0);
        tot += w * A1[q].x; pesi += w;
    }
    UO[qui] = tot / max(pesi, 1e-3);
}

// ------------------------------------------------------------------------------------------------ dove stanno le lampade
#ifdef BANCO
#define TINTA(i) FUOCO
#define MODO(i) 0
#define FASE(i) (i * 7.31)
#define LAMPADA(i) lamp[i]
#define FORZA(i) 1
#define SCOPERTA(i) 1
#define DENTRO(i) 0
#else
#define TINTA(i) tinta[i].rgb
// 0 una fiamma da disegnare qui; 1 la fiamma l'ha disegnata il gioco, qui solo l'alone; 2 una magia o un fuoco: niente alone, il
// colore viene da quello che brilla lì (Fl); 3 ferma e senza fiamma (la luce dell'eroe); 4 un oggetto che brilla da sé: niente alone,
// ce l'ha già (Fu)
#define MODO(i) ((uint)(tinta[i].w / 10000))
#define FASE(i) fmod(tinta[i].w, MODO(i) == 2 ? 1000 : 10000)
#define FALO(i) (floor(fmod(tinta[i].w, 10000) / 1000) / 9)     // modo 2: quanto è un fuoco a terra (luce.cpp, constants)
#define LAMPADA(i) Lam[uint2(i, 0)]
#define FORZA(i) Lam[uint2(i, 1)].x     // sulla neve e sulla sabbia chiara la stessa fiamma brucerebbe tutto: l'occhio si abitua
#define SCOPERTA(i) Lam[uint2(i, 1)].y  // quanto la fiamma si vede: dietro a un muro niente alone
#define DENTRO(i) Lam[uint2(i, 1)].z    // quanto sta dentro una casa (un portico, un androne, una tenda): lì la casa è vuota
Texture2D<float4> Lam : register(t14);  // in Posa quella del fotogramma di prima
#define APERTA(i) Lam[uint2(i, 3)].x    // quanto è aperta la porta di una casa
// di quanto il muro di una porta può scostarsi dalla sua riga: di più se sta in alto, perché scale e terrazze ne hanno una sola per tutto
float scarto(float muro) { return 16 * S + max(muro - 40 * S, 0); }
// Quanto è aperta ogni porta: la metà bassa di Lam. Lo dice l'immagine: l'anta è un oggetto del gioco disegnato davanti alla stanza, e chiusa la copre
// tutta. La stanza si riconosce perché è accesa, o, dove la si vede attraverso il muro, perché il suo pavimento sta più indietro. Chi passa davanti alla
// porta non la chiude: quei punti non contano, e se il vano è quasi tutto coperto vale quello di prima. L'anta è un modello come i personaggi: la dice
// solo la riga, che è quella del muro
void posaVano(uint i)
{
    float ora = 0;
    float2 dove = 0;
    const bool viva = i < min(quanti.z, 16u);
    if (viva)
    {
        const float4 v = vani[2 * i], d = vani[2 * i + 1];
        float visti = 0, aperti = 0;
        for (uint n = 0; n < 48; n++)
        {
            const float2 piede = lerp(v.xy, v.zw, (n % 6 + 0.5) / 6);
            const float alto = d.x * (n / 6 + 0.5) / 8;
            const int2 q = int2(round(piede - float2(0, alto)));
            if (fuori(q)) continue;
            const float riga = q.y + G[q].x - piede.y;
            if (pieno(C[q].a) && riga > d.z + scarto(d.z)) continue;
            visti++;
            if (Nt[q].w > 0.02 || riga < -0.5 * alto) aperti++;
        }
        ora = smoothstep(0.12, 0.60, aperti / max(visti, 1));
        dove = posto(0.5 * (v.xy + v.zw));
        const bool vale = visti >= 12;
        bool nota = false;
        for (uint a = 0; a < 16 && !nota; a++)
        {
            const float4 era = Lam[uint2(a, 4)];
            const float da = tempo - era.w;
            if (era.w <= 0 || da <= 0 || da > 0.5 || any(abs(era.xy - dove) > 8)) continue;
            ora = vale ? lerp(APERTA(a), ora, 1 - exp(-da / 0.22)) : APERTA(a);
            nota = true;
        }
        if (!nota && !vale) ora = 0;
    }
    U0[uint2(i, 3)] = float4(ora, 0, 0, 0);
    U0[uint2(i, 4)] = float4(dove, 0, viva ? tempo : 0);
}

// Una torcia appesa a un muro, o una luce invisibile accanto a un muro, sta davanti al muro, non dentro: se no il muro si fa ombra da
// solo. Il muro si legge intorno alla fiamma; sullo schermo la fiamma resta dov'è
[numthreads(64, 1, 1)] void Posa(uint3 id : SV_DispatchThreadID)
{
    if (id.x < 16) posaVano(id.x);
    float4 l = lamp[id.x];
    uint modo = MODO(id.x);
    float spinta = 0;
    if (id.x < nLamp && (modo == 1 || modo == 2 || modo == 4))
    {
        float muro = l.y - 1000 * S;
        for (int j = -3; j <= 1; j++)
            for (int i = -1; i <= 1; i++)
            {
                int2 q = int2(round(float2(l.x + i * 5 * S, l.y - l.z + j * 11 * S)));
                if (fuori(q) || !pieno(C[q].a)) continue;
                float T = q.y + G[q].x;
                if (T < l.y + 60 * S) muro = max(muro, T);
            }
        // un fuoco a terra sta in mezzo alle sue pietre, non davanti
        spinta = max(muro + 14 * S - l.y, 0) * smoothstep(45, 75, l.z / S);
        l.yz += spinta;
    }
    float2 terra = 0, vista = 0;
    for (int v = -3; v <= 3; v++)
        for (int u = -3; u <= 3; u++)
        {
            int2 q = int2(round(float2(l.x + u * 34 * S, l.y + v * 17 * S)));
            if (!fuori(q) && !pieno(C[q].a)) terra += float2(pow(dot(C[q].rgb, 1.0 / 3), 2.2), 1);
            if (abs(u) > 1 || abs(v) > 1) continue;
            q = int2(round(float2(l.x + u * 4 * S, l.y - l.z + v * 4 * S)));
            if (!fuori(q)) vista += float2(pieno(C[q].a) && q.y + G[q].x > l.y + 24 * S ? 0 : 1, 1);
        }
    float m = terra.x / max(terra.y, 1) / 0.3, dentro = 0;
    for (int k = 0; k < 5; k++)
    {
        int2 q = int2(round(float2(l.x, l.y - l.z - k * 22 * S)));
        if (fuori(q) || !pieno(C[q].a) || G[q].w < 1) continue;
        if (abs(q.y + G[q].x - (G[q].w - 1) * 600 * S - l.y) < G[q].y) dentro = 1;
    }
    // dove c'è già luce, quella che accompagna l'eroe si ritira
    float vicine = 0;
    if (modo == 3)
        for (uint j = 0; j < min(nLamp, 64u); j++)
            if (MODO(j) != 3)
                vicine += saturate(1.3 - 1.3 * length(float2(lamp[j].x - l.x, 2 * (lamp[j].y - l.y))) / lamp[j].w);
    float forza = clamp(1.2 / (1 + m * m), 0.32, 1) / (1 + 1.5 * vicine);
    // Tutto questo lo dicono pochi pixel, che da un fotogramma all'altro cambiano: sulla neve la forza saltava del 5%, e mentre si cammina
    // le luci tremavano. La stessa lampada si ritrova tra quelle di prima e ci arriva piano
    float4 ora = float4(forza, vista.y > 0 ? vista.x / vista.y : 1, dentro, spinta / S);
    const float3 chi = float3(posto(lamp[id.x].xy), 10000 * modo + FASE(id.x));
    for (uint a = 0; a < 64; a++)
    {
        const float4 era = Lam[uint2(a, 2)];
        const float da = tempo - era.w;
        if (era.w <= 0 || da <= 0 || da > 0.5 || abs(era.z - chi.z) > 0.02 || (modo != 3 && any(abs(era.xy - chi.xy) > 120))) continue;
        ora = lerp(Lam[uint2(a, 1)], ora, 1 - exp(-da / float4(0.35, 0.15, 0.25, 0.25)));
        break;
    }
    l = lamp[id.x];
    l.yz += ora.w * S;
    U0[uint2(id.x, 0)] = l;
    U0[uint2(id.x, 1)] = ora;
    U0[uint2(id.x, 2)] = float4(chi, id.x < nLamp ? tempo : 0);
}
#endif

// ------------------------------------------------------------------------------------------------ ombre di un lampione
void faiOmbraLampada(uint3 id)
{
    float2 d2; A0.GetDimensions(d2.x, d2.y);
    uint2 p = id.xy + rett.xy;
    if (any(p >= uint2(d2))) return;
    float4 g = A0[p], c, l = LAMPADA(rett.z) * 0.5;
    float2 pf = p;
    float n1 = ign(pf + rett.z * 5.3 + varia.x), n2 = ign(pf + float2(31.0, 57.0) + rett.z * 3.1 + varia.x), tot = 0;
    float2 da = partenza(g, pf.y);
    float dist = length(float2(l.x - pf.x, 2 * (l.y - da.x)));
    uint raggi = leggera ? 1 : 2;
    uint passi = leggera ? (uint)clamp(dist / 11, 6, 18) : (uint)clamp(dist / 7, 8, 30);
    float2 largo = float2(30, 16) * MEZZO;                  // il palo della lampada non fa ombra; né l'eroe con la sua luce
    // Un fuoco a terra è alto e largo, e basso com'è allungherebbe l'ombra di una panca fino in fondo alla sua luce: le sue ombre sono
    // morbide e si perdono a pochi passi da chi le fa. Le pietre e il treppiede che ha intorno non ne fanno
    float falo = 0;
#ifndef BANCO
    if (MODO(rett.z) == 3) largo = float2(60, 34) * MEZZO;
    else if (MODO(rett.z) != 0) falo = 1 - smoothstep(45, 75, lamp[rett.z].z / S);
    largo = lerp(largo, float2(64, 38) * MEZZO, falo);
    if (falo > 0 && !leggera) raggi = 4;
#endif
    for (uint r = 0; r < raggi; r++)
    {
        float a = 6.2832 * (n2 + r * 0.5);
        float3 v = float3(l.x + 5 * MEZZO * cos(a), l.y, l.z + 4 * MEZZO * sin(a));     // la fiamma non è un punto
        if (falo > 0)
        {
            float2 qui = frac(float2(n2, n1) + r * float2(0.7549, 0.5698));
            v = lerp(v, float3(l.x + (qui.x - 0.5) * 44 * MEZZO, l.y, l.z * 0.5 + qui.y * 95 * MEZZO), falo);
        }
        float preso = 0;
        for (uint j = 0; j < passi; j++)
        {
            float f = 0.03 + 0.92 * (j + frac(n1 + r * 0.5)) / passi;
            float t = lerp(da.x, v.y, f), z = lerp(da.y, v.z, f);
            float2 s = float2(lerp(pf.x, v.x, f), t - z);
            float o = coperto(s, t, g, d2, c);
            if (c.w >= 2 && abs(c.x - dietro(c) - l.y) < c.z) o *= 1 - DENTRO(rett.z);
            // quello che si vede di un oggetto è la sua faccia: chi le passa davanti non è coperto (un muro in diagonale, se no, si
            // farebbe ombra da solo a due passi dalla sua torcia)
            if (o > 0 && c.x - t > 6 * MEZZO)
                preso = max(preso, o * saturate(1.25 * max(abs(s.x - l.x) / largo.x, abs(c.x - l.y) / largo.y) - 1)
                    * (1 - falo * smoothstep(20, 150, f * dist / MEZZO)));
            if (preso >= 1) break;
        }
        tot += preso;
    }
#ifdef BANCO
    UL[uint3(p, rett.z)] = 1 - tot / raggi;
#else
    UL[uint3(p, rett.z)] = 1 - par.x * tot / raggi;         // par.x: l'ultima delle lampade che fanno ombra la perde piano, prima che un'altra prenda il suo posto
#endif
}
[numthreads(8, 8, 1)] void OmbraLampada(uint3 id : SV_DispatchThreadID) { faiOmbraLampada(id); }
[numthreads(8, 8, 1)] void OmbraLampadaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiOmbraLampada(id); }

// ------------------------------------------------------------------------------------------------ piramidi e sfocature
void faiMaschere(uint3 id)      // a 1/4: contatto a terra, vetri accesi, non è il vuoto nero,
{                                                                         // quanto è chiaro il posto
    const uint4 zona = ZONA((dim + 3) / 4);
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float4 r = 0;
    const uint punti = leggera ? 4 : 16;
    for (uint i = 0; i < punti; i++)
    {
        uint2 p = min(q * 4 + (leggera ? SPARSI[i] : uint2(i & 3, i >> 2)), dim - 1);
        r += float4(pieno(C[p].a) && G[p].x < 10 * S, max(Nt[p].w, 0), any(C[p].rgb > 0.008), pow(dot(C[p].rgb, float3(0.25, 0.65, 0.10)), 2.2));
    }
    U0[q] = r / punti;
}
[numthreads(8, 8, 1)] void Maschere(uint3 id : SV_DispatchThreadID) { faiMaschere(id); }
[numthreads(8, 8, 1)] void MaschereL(uint3 id : SV_DispatchThreadID) { leggera = true; faiMaschere(id); }

[numthreads(8, 8, 1)] void Riduci(uint3 id : SV_DispatchThreadID)        // metà misura; par.w = soglia (bagliore), par.z = tetto
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const uint4 zona = ZONA((uint2(d) + 1) / 2);
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float2 uv = (q * 2 + 1) / d, e = 0.5 / d;
    float4 r = 0;
    for (uint i = 0; i < 4; i++)
    {
        float4 x = A0.SampleLevel(fermo, uv + float2(i & 1 ? e.x : -e.x, i & 2 ? e.y : -e.y), 0);
        r += par.w > 0 ? max(x - par.w, 0) : x;
    }
    r *= 0.25;
    U0[q] = par.z > 0 ? min(r, par.z) : r;
}

[numthreads(8, 8, 1)] void Sfoca(uint3 id : SV_DispatchThreadID)         // gaussiana: par.xy direzione, par.z sigma
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const int4 zona = ZONA(uint2(d));
    const int2 q = int2(id.xy) + zona.xy;
    if (any(q >= zona.zw)) return;
    int R = (int)ceil(par.z * 2.6);
    float4 tot = 0; float pesi = 0;
    for (int i = -R; i <= R; i++)
    {
        float w = exp(-i * i / (2 * par.z * par.z));
        tot += w * A0[clamp(q + int2(par.xy) * i, zona.xy, zona.zw - 1)]; pesi += w;
    }
    U0[q] = tot / pesi;
}

// ------------------------------------------------------------------------------------------------ la luce
// A0 ombra del sole (metà), A1 maschere a 1/8, A2 a 1/16, A3 a 1/32, OL ombre dei lampioni
float fiamma(uint i)
{
#ifndef BANCO
    if (MODO(i) == 3) return 1;
#endif
    float f = FASE(i), t = tempo * 1.7 + f;
#ifndef BANCO
    if (MODO(i) == 4) return 0.92 + 0.08 * sin(t * 0.7);
#endif
    return 0.90 + 0.10 * (0.6 * sin(t * 2.1 + sin(t * 1.3) * 1.7) + 0.4 * sin(t * 5.3 + f / 7.31));
}

#ifndef BANCO
// La luce della stanza che da una porta aperta cade davanti alla casa. Una lampada in mezzo alla stanza passa dal vano e disegna in terra la sua
// forma, sempre più larga e sfumata; e il vano intero, che brilla, rischiara appena lì intorno (il conto è quello esatto di un rettangolo). Negli assi
// del mondo: x, verso chi guarda, su. 1: per terra sulla soglia. Contro il muro stesso niente, di là dal muro nemmeno
float3 spigolo(float3 a, float3 b)
{
    const float3 c = cross(a, b);
    const float s = length(c);
    return c * (atan2(s, dot(a, b)) / max(s, 1e-4));
}
float daVano(uint i, float2 p, float Z, float3 N, bool casa, bool cosa)
{
    const float4 v = vani[2 * i], d = vani[2 * i + 1];
    const float quanta = APERTA(i) * d.w, alta = d.x / SU_Y, arriva = 3 * alta;
    if (quanta < 0.004 || abs(p.x - 0.5 * (v.x + v.z)) > arriva) return 0;
    const float riga = p.y + Z - v.y - (p.x - v.x) * (v.w - v.y) / (v.z - v.x);       // dal piede della porta, su questa colonna, alla terra di questo punto
    float su = d.y - Z, bordo = 1, altro = 0;               // di quanto la soglia sta sopra questo punto; altro: quanto è il muro di un'altra casa
    if (casa)
    {
        // Del muro della porta e di quello che gli sporge davanti il disegno sa una riga sola: sotto al piede sono i gradini, che stanno alti come la
        // soglia. Più in là è un altro muro; dall'uno all'altro si passa piano, se no la luce finisce su una riga dritta
        altro = smoothstep(0.6, 1, abs(riga - d.z) / scarto(d.z));
        su *= altro;
        if (riga <= Z) bordo = altro;
    }
    else if (cosa && riga > 0 && riga < d.y) su = d.y > 60 * S ? -Z : riga - Z - S;      // chi sta sulla scala, o sulla soglia
    else bordo = 1 - smoothstep(60 * S, 180 * S, d.y);      // la terra sotto a una terrazza resta all'ombra del suo orlo
    const float3 a = float3(v.x - p.x, 2 * (v.y - p.y + su), su / SU_Y), b = float3(v.z - p.x, 2 * (v.w - p.y + su), a.z), h = float3(0, 0, alta);
    const float3 mezzo = 0.5 * (a + b), lungo = b - a;
    const float lontano = dot(mezzo, mezzo) / (arriva * arriva), largo = length(lungo.xy);
    const float3 esce = float3(-lungo.y, lungo.x, 0) / largo;
    const float davanti = -dot(a, esce);
    bordo *= lerp(1, smoothstep(6 * S, 24 * S, davanti), altro);
    if (lontano >= 1 || davanti <= 0 || bordo <= 0) return 0;
    const float3 F = (spigolo(a, b) + spigolo(b, b + h) + spigolo(b + h, a + h) + spigolo(a + h, a)) / 6.2832;
    const float l = length(F);
    // chi sta di sbieco ne vede solo una parte: come per una sfera larga uguale (Heitz e Hill, 2017)
    const float brilla = max((l * l + dot(F, N)) / (l + 1), 0);
    const float2 sta = float2(1.6, 1.0) * alta;             // la lampada: quanto è dentro, quanto è alta
    const float3 L = mezzo - esce * sta.x + float3(0, 0, sta.y);
    const float t = davanti / (davanti + sta.x), d2 = dot(L, L), d0 = dot(sta, sta), sfuma = (0.05 + 0.45 * t) * alta;
    const float passa = lerp(-a.z, sta.y, t), sotto = -min(d.y, 40 * S) / SU_Y;       // dove il raggio passa il vano, dalla soglia in su
    const float lampada = (1 - smoothstep(0.5 * largo - sfuma, 0.5 * largo + sfuma, abs(dot(mezzo, lungo)) / largo * (1 - t)))
        * (1 - smoothstep(alta - sfuma, alta + sfuma, passa)) * saturate((dot(N, L) / sqrt(d2) + 0.12) / 1.12) * d0 * sqrt(d0) / (d2 * sta.y);
    return quanta * (lampada + 0.5 * brilla) * smoothstep(sotto - 2 * sfuma, sotto, passa) * (1 - lontano) * bordo;
}
#endif

void faiIllumina(uint3 id)
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy + finestra.xy;
    float2 uv = (p + 0.5) / dim, px = 1.0 / dim;
    float4 c = C[p], g = G[p], nt = Nt[p];
    float ogg = oggetto(c.a);
    float Z = g.x, T = p.y + Z, v = max(nt.w, 0);
    float3 N = normalize(nt.xyz), base = pow(c.rgb, 2.2 * alza);
#ifndef BANCO
    // I personaggi non hanno luce dipinta addosso: il volume glielo dà tutto la luce, e con i loro colori chiari ne basta meno
    bool persona = g.w > 0.25 && g.w < 0.75;
    float rilievo = persona ? 1 : ::rilievo;
    if (persona) base *= 0.78;
    // bagnati, la terra, il legno e la pietra sono più scuri e lucidi: di più dove l'acqua si posa, meno sui muri; la neve no
    float w = 0;
    if (bagnato > 0 && !alcoperto(p, g))
    {
        w = bagnato * (1 - smoothstep(0.30, 0.55, morbida(A3, uv).w)) * (1 - saturate(g.z))
            * (persona ? 0.4 : lerp(1, 0.25 + 0.75 * saturate(dot(N, SU) * 1.25), ogg));
        base = pow(base, 1 + 0.15 * w) * (1 - 0.20 * w - 0.40 * (ogg < 0.01 ? saturate(g.w * 5) : 0));
    }
#else
    static const float w = 0;
#endif
    // cielo: chi guarda in su ne prende di più; vicino a terra e agli oggetti meno
    float su = clamp(0.62 + 0.38 * dot(N, float3(0, SU_Y, SU_Z)), 0.2, 1);
    float4 m8 = A1.SampleLevel(fermo, uv, 0);
    float ao = lerp(1 - 0.75 * clamp(m8.x * 1.6, 0, 0.8), 1 - 0.45 * exp(-Z / (9 * S)), ogg);
    // cavità: dove il rilievo si chiude (fughe tra tegole e pietre)
    float2 e = 1.3 * px;
    float2 n00 = Nt.SampleLevel(fermo, uv - e, 0).xy, n11 = Nt.SampleLevel(fermo, uv + e, 0).xy;
    float2 n10 = Nt.SampleLevel(fermo, uv + float2(e.x, -e.y), 0).xy, n01 = Nt.SampleLevel(fermo, uv + float2(-e.x, e.y), 0).xy;
    float conv = ((n10.x + n11.x - n00.x - n01.x) - (n01.y + n11.y - n00.y - n10.y)) / 5.2;
    float cav = 1 + (clamp(1 + 0.55 * clamp(conv * 3, -1, 0.35), 0.35, 1.2) - 1) * rilievo;
    float3 luce = cielo * su * ao * cav * lerp(1.0, 1.45, ogg);
    float om = A0.SampleLevel(fermo, uv, 0).x, intera1 = om;
    om = lerp(om, 1, 0.35 * ogg);
    float giro = lerp(0.06, 0.34, ogg), ndl = saturate((dot(N, dirc) + giro) / (1 + giro));
    ndl = lerp(0.80, ndl, rilievo);
    float nube = lerp(1, 0.72 + 0.28 * saturate((nuvole(posto(p) + float2(tempo * 26, tempo * 9), 900) - 0.35) * 4), nubi);
    float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b));
    float luc = lucido * (0.25 + 0.75 * (1 - saturate((hi - lo) / (hi + 0.05) * 1.6)));
    luc = lerp(luc, 1, 0.75 * w);
    luc *= smoothstep(0.01, 0.05, hi);                      // sul vuoto nero sotto terra non luccica niente
    float3 spec = sole * pow(saturate(dot(N, normalize(dirc + float3(0, 0, 1)))), lerp(28, 90, w)) * om * luc * lerp(0.55, 1.6, w);
    float3 calda = 0, forte1 = 0, giunta = cielo;           // giunta: la luce che arriva qui, senza il rilievo
    if (lampade > 0)
        for (uint i = 0; i < min(nLamp, 64u); i++)
        {
            float4 l = LAMPADA(i);
            float dx = l.x - p.x, ds = 2 * (l.y - T), dz = (l.z - Z) / SU_Y, r2 = dx * dx + ds * ds * 0.6 + dz * dz, R2 = l.w * l.w;
            if (r2 >= R2) continue;
            float att = (1 - r2 / R2) * (1 - r2 / R2) / (1 + r2 / (0.16 * R2)) * fiamma(i) * FORZA(i) * lampade;
            float3 L = float3(dx, -SU_Z * ds + SU_Y * dz, SU_Y * ds + SU_Z * dz) / sqrt(dx * dx + ds * ds + dz * dz + 1);
            float o = 1;
            if (leggera)
                o = i < 8 ? OL.SampleLevel(fermo, float3(uv, i), 0) : 1;
            else if (i < 16)
            {
                float2 h = 1.5 * px;
                o = 0.25 * (OL.SampleLevel(fermo, float3(uv + h, i), 0) + OL.SampleLevel(fermo, float3(uv - h, i), 0)
                    + OL.SampleLevel(fermo, float3(uv + float2(h.x, -h.y), i), 0) + OL.SampleLevel(fermo, float3(uv + float2(-h.x, h.y), i), 0));
            }
            float3 tinge = TINTA(i);
#ifndef BANCO
            if (MODO(i) == 2 && fuoco > 0)
            {
                // Quello che brilla lì dice il colore, non la forza. Un fuoco a terra però fa sempre la stessa luce di fiamma: la brace è
                // rossa da vicino e gialla da lontano, cambia da un momento all'altro, e la neve intorno non deve cambiare colore con lei
                float3 brilla = Fl.SampleLevel(fermo, float2(l.x, l.y - l.z) / dim, 0).rgb;
                float forte = max(brilla.r, max(brilla.g, brilla.b));
                brilla /= max(forte, 1e-5);
                float falo = FALO(i) * smoothstep(0.10, 0.45, brilla.r - brilla.b) * smoothstep(-0.05, 0.10, brilla.r - brilla.g);
                tinge = lerp(tinge, pow(brilla, 1.5) * max(tinge.r, max(tinge.g, tinge.b)), saturate(forte * 400) * (1 - falo));
            }
#endif
            float3 sua = tinge * (att * saturate((dot(N, L) + 0.12) / 1.12) * o * 8.5);
            calda += sua;
            giunta += tinge * (att * o * 8.5);
            forte1 = max(forte1, sua);
            spec += tinge * (att * pow(saturate(dot(N, normalize(L + float3(0, 0, 1)))), lerp(24, 70, w)) * o * luc * lerp(5.0, 14.0, w));
        }
#ifndef BANCO
    calda = forte1 + 0.55 * (calda - forte1);               // tante candele insieme non fanno giorno: l'occhio si abitua
    if (persona) calda /= 1 + 0.55 * max(calda.r, max(calda.g, calda.b));       // accanto a un lampione non bruciano
    if (vetro > 0 && quanti.z > 0)
    {
        const float3 M = float3(N.x, SU_Y * N.z - SU_Z * N.y, dot(N, SU));
        float esce = 0;
        [loop] for (uint i = 0; i < min(quanti.z, 16u); i++) esce += daVano(i, p + 0.5, Z, M, g.w >= 1, pieno(c.a));
        const float3 porte = ACCESO * (min(vetro, 1) * SOGLIE * esce);
        calda += porte;
        giunta += porte;
    }
#endif
    om += (1 - om) * 0.75 * saturate(max(calda.r, max(calda.g, calda.b)) / 1.6);
    luce += sole * (ndl * om * nube);
#ifndef BANCO
    // al chiaro di luna le cose chiare non abbagliano: la neve resta la più chiara, ma è notte; di giorno basta un terzo, perché se ne
    // veda il disegno. Conta quanto è chiaro il posto più del singolo punto, se no la neve si appiattisce
    float chiaroQui = 0.3 * dot(base, float3(0.25, 0.65, 0.10)) + 0.7 * morbida(A3, uv).w;
    luce *= lerp(1, min(1, 1.35 / (1 + 3.5 * chiaroQui)), max(lampade, 0.35 + 0.25 * neviga));
#endif
    float3 fuori = lerp(dot(base, float3(0.25, 0.65, 0.10)).xxx, base, colori) * luce + base * calda + spec * (0.10 + 0.55 * base);
#ifndef BANCO
    // il velo d'acqua specchia un poco il cielo; sul terreno riempie il rilievo più fine
    if (w > 0)
        fuori += lerp(cielo, riflesso, 0.5) * (w * ao * 0.5 * min(0.02 + 0.98 * pow(1 - saturate(normalize(lerp(SU, N, lerp(0.30, 0.70, ogg))).z), 5), 0.16));
    // la neve luccica: granelli fermi al loro posto che ogni tanto prendono la luce
    float neve = (1 - ogg) * smoothstep(0.30, 0.55, chiaroQui) * saturate(1.4 - (hi - lo) / (hi + 0.05) * 4) * (g.z > 0 ? 0 : g.w < 0 && g.w > -0.45 ? 1 + 2.5 * g.w : 1);     // sul ghiaccio no
    if (neve > 0)
    {
        float2 q = posto(p) / 9;
        uint h = caso(int2(floor(q)));
        float2 da = (frac(q) - 0.2 - 0.6 * float2(h & 255, (h >> 8) & 255) / 255) * 9 * MEZZO;
        float f = (h >> 16) / 65536.0, gira1 = sin(6.2832 * (f * 7 + tempo * (0.05 + 0.10 * frac(f * 31))));
        if (frac(f * 97) > 0.91) fuori *= 1 + neve * (1 + 5 * om) * pow(saturate(gira1), 50) * exp(-0.9 * dot(da, da));
    }
    if (persona)                                            // un filo di cielo, di sole o di luna sul bordo: li stacca dallo sfondo
    {
        float orlo = pow(1 - saturate(N.z), 2.5), lato = saturate(0.25 + dot(N.xy, normalize(dirc.xy)));
        fuori += (0.35 * base + 0.03) * orlo * (cielo * 1.1 + sole * (1.6 * lato * om) + calda * 0.5);
    }
#endif
    if (vetro > 0)                                          // vetri accesi e la loro luce sul tetto e sul prato
    {
        float trama = pow(clamp(0.55 + 0.45 * dot(c.rgb, 1.0 / 3) / vetroMedio, 0.3, 1.5), 1.5);
        float3 acceso = ACCESO * min(vetro, 1);
        fuori = lerp(fuori, acceso * (trama * vetro), v);       // quanto è accesa ogni finestra lo dice il disegno (render/panes.h)
        float chiaro = A2.SampleLevel(fermo, uv, 0).y * 3 + morbida(A3, uv).y * 3.2;
        fuori += base * acceso * min(chiaro, 1);
    }
    if (fuoco > 0)                                          // la luce di lava e fuochi intorno: accanto a un lago di lava non brucia tutto
    {
        float3 arde = Fu.SampleLevel(fermo, uv, 0).rgb * 2.4 + morbida(Fl, uv).rgb * 5;
        giunta += arde * fuoco;
        fuori += base * arde * (fuoco / (1 + 0.28 * max(arde.r, max(arde.g, arde.b))));
    }
#ifdef BANCO
    U0[id.xy] = float4(fuori, 1);
#else
    // per Accumula: quanto il pixel si muove da sé, a settimi, e dopo la virgola quanta luce arriva qui
    float arriva = dot(giunta + sole * (intera1 * nube), float3(0.25, 0.65, 0.10)) * esposizione;
    U0[id.xy] = float4(fuori, floor(saturate(-nt.w) * 7 + 0.5) + min(arriva / (1 + arriva), 0.99));
#endif
    U1[id.xy] = min(luce + calda, 6);
}
[numthreads(8, 8, 1)] void Illumina(uint3 id : SV_DispatchThreadID) { faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiIllumina(id); }

// ------------------------------------------------------------------------------------------------ acqua
// La pendenza dell'acqua in un punto del suo piano (x a destra, y verso chi guarda, in pixel 2x). Somma di onde a cresta: cime strette
// e conche larghe (esponenziale di un seno), da tre metri a una mano; ognuna sposta quelle più corte, così il disegno non si ripete.
// Quelle più fitte dei pixel dello schermo si spengono. Una va e la seguente torna: l'acqua si muove sul posto, come quella dipinta del gioco,
// che non ha un verso (tranne una). Tutte dalla stessa parte, metà dei fiumi sembrava risalire.
float2 pendio(float2 p)
{
    float2 s = 0;
    float lungo = 310, peso = 1;
    float raffica = 1.0 + 1.54 * (incrocio(p, float2(14, 9), 170) - 0.5);      // chiazze di vento e chiazze ferme
    for (uint i = 0; i < 13; i++)
    {
        float2 d;
        sincos(0.45 + 1.3 * sin(i * 2.3 + 0.4), d.y, d.x);
        d *= i & 1 ? -1 : 1;
        float k = 6.2832 / lungo, f = dot(p, d) * k + tempo * 17 * sqrt(k) + i * 1.9;
        float c = exp(1.4 * (sin(f) - 1)) * 1.4 * cos(f);
        s += d * (c * peso * saturate(lungo * MEZZO / 4 - 1));
        p += d * (c * lungo * 0.045);
        lungo *= 0.79; peso *= 0.94;
    }
    return s * (0.17 * raffica);
}

#ifndef BANCO
// Un pesce visto dall'alto, sotto il pelo dell'acqua. d: dal suo mezzo, in lunghezze sue, in avanti e di lato; sfuma: quanto è sfocato
float pesce(float2 d, float coda, float piega, float sfuma)
{
    const float u = d.x, dietro = saturate(0.30 - u);
    const float v = abs(d.y + piega * dietro * dietro - 0.20 * dietro * dietro * sin(coda + 5.0 * u));       // la schiena si piega, la coda batte
    const float t = saturate((0.5 - u) / 0.82), s = saturate((-0.29 - u) / 0.21);
    float largo = max(0.128 * 2.42 * pow(t, 0.55) * pow(1 - t, 0.75), 0.018);
    largo += 0.050 * exp(-pow((u - 0.13) / 0.055, 2));                      // le pinne
    largo = u < -0.29 ? 0.017 + 0.085 * s : largo;                          // la coda
    return (1 - smoothstep(largo - sfuma, largo + sfuma, v)) * smoothstep(-0.5 - sfuma, -0.5 + sfuma, u) * (1 - smoothstep(0.5 - sfuma, 0.5 + sfuma, u));
}
// Quanto un pesce scurisce l'acqua in quel punto; onda: la pendenza, che lo fa tremolare; sfoca: dietro il ghiaccio se ne vede l'ombra
float pesciQui(float2 p, float2 onda, float sfoca)
{
    float q = 0;
    [loop] for (uint i = 0; i < min(quanti.x, 24u); i++)
    {
        const float4 a = pesci[2 * i], b = pesci[2 * i + 1];
        float2 d = float2(p.x - a.x, 2 * (p.y - a.y));
        if (dot(d, d) > b.x * b.x * 0.42) continue;
        d = (d + onda * (5 * S)) / b.x;
        q = max(q, b.w * pesce(float2(dot(d, a.zw), dot(d, float2(-a.w, a.z))), b.y, b.z, max(0.8 / b.x, 0.030) + sfoca));
    }
    return q;
}
// Il cerchio che uno lascia quando viene a galla: la sua pendenza (pixel di schermo, nel piano dell'acqua)
float2 anelliQui(float2 p)
{
    float2 s = 0;
    [loop] for (uint i = 0; i < min(quanti.y, 6u); i++)
    {
        const float2 d = float2(p.x - anelli[i].x, 2 * (p.y - anelli[i].y)) / S;
        const float r = length(d), t = anelli[i].z, passa = saturate(1 - t / 2.4);
        if (r > 60) continue;
        const float x = (r - 3 - 19 * t) / (1.8 + 1.5 * t), y = (r - 1 - 11 * t) / (1.6 + 1.2 * t);
        s += d / max(r, 0.7) * (x * exp(-x * x) + 0.6 * saturate(3 * t) * y * exp(-y * y)) * (anelli[i].w * passa * passa * saturate(0.25 + 5 * t));
    }
    return s;
}
#endif

// il colore di quello che l'acqua specchia: sopra l'immagine nessuno l'ha illuminato, e lì ci si va vicino
float3 specchiato(float2 e)
{
    float2 dentro = e - finestra.xy + 0.5;
    float3 cosa = A0.SampleLevel(fermo, dentro / schermo, 0).rgb;
    float2 oltre = max(-dentro, dentro - schermo);
    float k = saturate(1 + max(oltre.x, oltre.y) / (12 * S));
    return k > 0 ? lerp(cosa, pow(C[int2(e)].rgb, 2.2 * alza) * (cielo * 1.15 + sole * 0.45), k) : cosa;
}

void faiAcqua(uint3 id)         // A0 = la scena illuminata
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy + finestra.xy;
    float3 fuori = A0[id.xy].rgb;
    float mosso = A0[id.xy].a;
    float a = pieno(C[p].a) ? 0 : G[p].z, pozza = 0;        // pozza: quanto è una pozzanghera e quanto un fiume
#ifndef BANCO
    if (bagnato > 0 && !pieno(C[p].a))
    {
        pozza = saturate(G[p].w * 5);
        a += pozza;
        pozza /= max(a, 1e-3);
    }
#endif
    float gelo = 0;                                         // il ghiaccio: fermo, liscio, ma smerigliato
#ifndef BANCO
    if (G[p].w < 0 && G[p].w > -0.45 && !pieno(C[p].a)) { gelo = -2.5 * G[p].w; a = gelo; pozza = 1; }
#endif
    if (a > 0.02)
    {
        const uint PASSI = leggera ? 24 : 46;
        float2 pf = p, qui = posto(pf);
        float2 onda = pozza < 1 ? pendio(qui * float2(1, 2)) * (1 - pozza) : 0;
        if (gelo > 0)
        {
            const float2 s = qui * float2(1, 2);
            onda = 0.11 * (float2(nuvole(s + 17, 70), nuvole(s + 419, 70)) - 0.5);
        }
#ifndef BANCO
        if (pioggia > 0 && gelo <= 0) onda += cerchi(qui * float2(1, 2)) * lerp(0.36, 0.50, pozza);
        [branch] if (quanti.y > 0 && gelo <= 0 && pozza < 0.5) onda += 1.25 * anelliQui(pf + 0.5);
        [branch] if (quanti.x > 0 && (gelo > 0 || pozza < 0.5))
        {
            const float q = pesciQui(pf + 0.5, onda, gelo > 0 ? 0.045 : 0) * (gelo > 0 ? 0.85 * smoothstep(0.08, 0.40, a) : smoothstep(0.16, 0.60, a));
            fuori *= lerp(1, float3(0.23, 0.29, 0.34), q);
        }
#endif
        float2 w = onda * float2(0.9, 3.0);
        float3 tintaQui = lerp(tintaAcqua, 1, pozza);
        float specchioQui = gelo > 0 ? max(1.5 * specchio, 0.32) : lerp(specchio, max(1.3 * specchio, 0.25), pozza);
        float3 N = normalize(float3(-onda, 1)), V = float3(0, SU_Y, SU_Z), su = normalize(verso);
        // l'acqua specchia due cieli: le creste girate verso il sole quello dell'orizzonte, il resto quello alto. Al tramonto restano
        // il blu del fondo e l'oro delle creste; un arancio steso dappertutto, sul blu, fa grigio
        float3 rif = lerp(lerp(riflesso, cielo, aperto), riflesso, smoothstep(0.0, 0.62, dot(2 * dot(N, V) * N - V, su)));
        const bool ferma = pozza > 0 && gelo <= 0;
        if (ferma)                                          // nuvole basse nell'acqua ferma, e i cerchi delle gocce
            rif *= lerp(1, (0.10 + 1.7 * nuvole(qui * float2(1, 2) + onda * 160 + tempo * float2(9, 4), 240)) * (1 + clamp(2.6 * (onda.y - onda.x), -0.45, 0.8)), pozza);
        float r = pow(230.0, 1.0 / PASSI), k = S;           // passi fissi: gli intervalli si toccano, non serve grana
        for (uint j = 0; j < PASSI; j++, k *= r)
        {
            int2 q = int2(round(float2(pf.x + w.x * (3 * MEZZO + 0.22 * k), pf.y - 2 * k + w.y * (2 * MEZZO + 0.10 * k))));
            if (q.y < disegnato.y) break;
            q.x = clamp(q.x, disegnato.x, disegnato.z - 1);
            if (!pieno(C[q].a)) continue;
            float4 g = G[q];
            float tq = q.y + g.x;
            // l'acqua dietro alla linea di terra di una casa o di una nave le sta sotto (la poppa sporge): ne specchia il fondo
            bool sotto = tq > pf.y && g.w >= 1 && abs(tq - (g.w - 1) * 600 * S - (pf.y - k)) < g.y;
            if (!sotto && abs(tq - (pf.y - k)) >= max(3 * S, 0.06 * k + 0.5 * g.y)) continue;
            // trovato il pezzo: la riga giusta è quella specchiata rispetto alla sua terra, senza la grana dei passi
            float ke = pf.y - tq;
            float2 e = float2(q.x, clamp(pf.y - 2 * ke + w.y * (2 * MEZZO + 0.10 * ke), disegnato.y, disegnato.w - 1.0));
            if (ke <= 0 || !pieno(C[int2(e)].a)) e = q;
            float3 cosa = specchiato(e);
            if (gelo > 0)                                   // sfumato, e di più per quello che sta più in alto
                for (uint x = 0; x < 8; x++) cosa = lerp(cosa, specchiato(clamp(e + GIRO[x] * (2 * MEZZO + 0.07 * ke), float2(disegnato.xy), float2(disegnato.zw) - 1)), 1.0 / (x + 2));
            if (fuoco > 0) cosa += pow(Fu[int2(e)].rgb, 2.2) * (2.6 * fuoco * lerp(0.42, 1.0, saturate(lampade)) / max(esposizione, 0.1));
            rif = lerp(rif, cosa * (sotto ? 0.6 : 1), 0.78 * exp(-k / (190 * S)));
            break;
        }
        float lampo = pow(saturate(dot(normalize(float3(-3.4 * onda, 1)), normalize(su + V))), 70) * (0.25 + 4.5 * saturate(incrocio(qui * float2(1, 2), float2(21, 8), 15) - 0.5));
        float fres = clamp(specchioQui * (0.02 + 0.98 * pow(1 - saturate(dot(N, V)), 5)) / 0.066, 0.03, 0.85);
        // una pozzanghera è bassa: ai bordi se ne vede il fondo, bagnato e più scuro, e solo verso il mezzo ci sta il cielo
        if (ferma) { fres *= lerp(1, lerp(0.30, 1.0, smoothstep(0.35, 0.95, a)), pozza); fuori *= lerp(1, 0.60, pozza); }
        fuori *= 1 - 0.9 * dot(onda, su.xy);                // le creste prendono luce da un lato: l'acqua ha un volume
        // il colore dell'acqua resta: il cielo ci si posa sopra come luce, non come latte
        float3 nuova = fuori * tintaQui * (1 - 0.5 * fres) + rif * fres + sole * (lampo * scintille);
        if (lampade > 0)                                    // le fiamme si allungano sull'acqua
            for (uint i = 0; i < min(nLamp, 64u); i++)
            {
                if (MODO(i) == 2 || MODO(i) == 3) continue;
                float2 d = abs(float2(pf.x + w.x * 9 * MEZZO - lamp[i].x, pf.y - lamp[i].y - lamp[i].z));
                nuova += TINTA(i) * (lampade * fiamma(i) * lerp(1.5, 3, pozza) * fres * exp(-d.x / (lerp(6, 9, pozza) * S) - d.y / (lerp(42, 75, pozza) * S)));
            }
        fuori = lerp(fuori, nuova, a);
        if (gelo <= 0) mosso = max(mosso, 5 + frac(mosso)); // le onde corrono: di prima se ne tiene poco
    }
    U0[id.xy] = float4(fuori, mosso);
}
[numthreads(8, 8, 1)] void Acqua(uint3 id : SV_DispatchThreadID) { faiAcqua(id); }
[numthreads(8, 8, 1)] void AcquaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiAcqua(id); }

#ifndef BANCO
// ------------------------------------------------------------------------------------------------ il mondo fermo, da più fotogrammi
// Il mondo è piatto e la vista ci scorre e ci si avvicina: di ogni punto si sa esattamente dov'era nell'immagine di prima. Ogni fotogramma
// guarda le cose ferme spostate di una parte di pixel (luce.cpp, begin; ff.hlsl), e messe insieme vedono tutto quello che un pixel
// abbraccia: niente sfarfallio e niente grana mentre si cammina e si zooma. Chi si muove da sé si prende com'è adesso.
// La luce si somma compressa (0..1): un riflesso non pesa più di tutto il resto
float3 dolce(float3 c) { return c / (1 + max(c.r, max(c.g, c.b))); }
float3 intera(float3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 1.0 / 512); }
float3 chiaroCroma(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), 0.5 * (c.r - c.b), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 daChiaroCroma(float3 y) { float t = y.x - y.z; return float3(t + y.y, y.x + y.z, t - y.y); }

float3 storia(float2 h)                 // l'immagine di prima in un punto fra i pixel: Catmull-Rom con cinque letture, resta nitida
{
    if (leggera) return A1.SampleLevel(fermo, h / schermo, 0).rgb;
    const float2 c = floor(h - 0.5) + 0.5, f = h - c, f2 = f * f, f3 = f2 * f;
    const float2 w0 = f2 - 0.5 * (f3 + f), w1 = 1.5 * f3 - 2.5 * f2 + 1, w3 = 0.5 * (f3 - f2), w2 = 1 - w0 - w1 - w3, w12 = w1 + w2;
    const float2 a = (c - 1) / schermo, b = (c + w2 / w12) / schermo, d = (c + 2) / schermo;
    float4 s = float4(A1.SampleLevel(fermo, b, 0).rgb, 1) * (w12.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(b.x, a.y), 0).rgb, 1) * (w12.x * w0.y);
    s += float4(A1.SampleLevel(fermo, float2(a.x, b.y), 0).rgb, 1) * (w0.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(d.x, b.y), 0).rgb, 1) * (w3.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(b.x, d.y), 0).rgb, 1) * (w12.x * w3.y);
    return max(s.rgb / s.w, 0);
}

// A0 = la scena di adesso (a: Illumina); A1 = quella messa insieme finora, compressa; dopo la virgola di a la luce che arrivava, prima
// quanti fotogrammi ci sono dentro (fino a 7, che vuol dire tanti; 0: non vale). UO: dove l'immagine è solo quella di adesso
void faiAccumula(uint3 id)
{
    const int2 q = id.xy;
    if (any(q >= schermo)) return;
    const float4 ora = A0[q];
    const bool vivo = ora.a >= 7;                           // un personaggio: com'è adesso
    float3 somma = 0, media1 = 0, media2 = 0;
    float pesi = 1e-4, accanto = 0, quanti1 = 0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
        {
            if (leggera && x != 0 && y != 0) continue;
            const float4 s = A0[clamp(q + int2(x, y), 0, schermo - 1)];
            if (s.a >= 7) { accanto = 1; continue; }        // chi si muove non entra nel conto di quello che gli sta accanto
            const float3 c = chiaroCroma(dolce(s.rgb));
            const float2 d = float2(x, y) - unione.xy;      // quello che si vede lì sta spostato di tanto
            const float w = exp(-dot(d, d) * unione.z);
            somma += c * w; pesi += w; media1 += c; media2 += c * c; quanti1 += 1;
        }
    somma += chiaroCroma(dolce(ora.rgb)) * 1e-4;
    float4 fatto = float4(dolce(ora.rgb), 0);
    [branch] if (!vivo)
    {
        const float adesso = frac(ora.a);
        float3 nuovo = somma / pesi;
        float n = 1, arrivava = adesso;
        const float2 h = (q + 0.5) * prima.x + prima.yz;
        [branch] if (prima.w > 0 && all(h >= 0) && all(h < float2(schermo)))
        {
            const float v = A1[int2(h)].a, quanti = min(floor(v), 7 - floor(ora.a));
            if (quanti >= 1)
            {
                // un'ombra che passa, una porta che si apre: se la luce cambia, quella di prima non vale più
                float a = quanti >= 7 ? unione.w : 1 / (quanti + 1);
                a = max(a, saturate((abs(adesso - frac(v)) - 0.03) * 12));
                media1 /= quanti1;
                const float3 largo = 1.25 * sqrt(max(media2 / quanti1 - media1 * media1, 0)) + 1e-4;
                const float3 vecchio = chiaroCroma(storia(h)), e = vecchio - media1;
                const float3 k = abs(e) / largo;            // più lontano di così da quello che c'è intorno è qualcosa che non c'è più
                nuovo = lerp(media1 + e / max(max(k.x, max(k.y, k.z)), 1), nuovo, a);
                n = min(quanti + 1, max(floor(1 / a + 0.5), 1));
                arrivava = lerp(frac(v), adesso, 0.25);
            }
        }
        fatto = float4(max(daChiaroCroma(nuovo), 0), min(n, 7) + clamp(arrivava, 0, 0.99));
    }
    U0[q] = fatto;
    UO[q] = accanto;                                        // il bordo fra lui e il mondo si leviga ancora (smaa.hlsl)
}
[numthreads(8, 8, 1)] void Accumula(uint3 id : SV_DispatchThreadID) { faiAccumula(id); }
[numthreads(8, 8, 1)] void AccumulaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiAccumula(id); }

// La nitidezza del mondo (varia.y, 0..1; [Render] Sharpness), prima di pioggia, nebbia e aloni: più stacco dai quattro pixel attorno, mai
// oltre quello che c'è fra loro (niente bordi chiari), e meno dove un pixel è solo diverso da tutti gli altri: quello è grana. Il limite è
// quello di FidelityFX RCAS (AMD, MIT)
float3 vista2(int2 q) { return sqrt(A0[clamp(q, 0, schermo - 1)].rgb); }
float3 nitida(int2 p)
{
    if (varia.y <= 0) return A0[p].rgb;
    const float3 e = vista2(p), b = vista2(p + int2(0, -1)), d = vista2(p + int2(-1, 0)), f = vista2(p + int2(1, 0)), h = vista2(p + int2(0, 1));
    const float3 basso = min(min(b, d), min(f, h)), alto = max(max(b, d), max(f, h));
    const float3 a = -min(basso, e) / max(4 * alto, 1e-4), z = (1 - max(alto, e)) / min(4 * basso - 4, -1e-4);
    const float3 l3 = max(a, z), P = float3(0.25, 0.65, 0.10);
    const float grande = max(dot(max(alto, e), P) - dot(min(basso, e), P), 1e-4);
    const float solo = saturate(abs(dot(0.25 * (b + d + f + h) - e, P)) / grande);
    const float l = clamp(max(l3.r, max(l3.g, l3.b)), -0.1875, 0) * varia.y * (1 - 0.5 * solo);
    const float3 o = saturate((l * (b + d + f + h) + e) / (4 * l + 1));
    return o * o;
}
#else
float3 intera(float3 c) { return c; }
float3 nitida(int2 p) { return A0[p].rgb; }
#endif

// ------------------------------------------------------------------------------------------------ nebbia, aloni, lucciole
// A0 scena (par.x 1: compressa, da Accumula), A1 maschere a 1/8, A2 luce sfocata a 1/32. Scrive anche quanta parte della luce che si vede lì
// è di quello che brilla (una fiamma, la lava) e non di quello che è illuminato: serve a FinaleH
#ifndef BANCO
// Quanto copre un rapace che passa alto, sfumato: q in pixel del gioco nel piano del terreno, in avanti e di lato
float rapace(float2 q)
{
    static const float SFUMA = 3.5;
    // l'ala larga fino alla punta, un po' avanti al polso, l'orlo dietro quasi dritto; il corpo; la coda a ventaglio
    const float w = abs(q.y) / ali.z, mezzo = 3.5 + 3.0 * sin(3.0 * w) - 5.0 * w * w, corda = lerp(7.4, 4.6, w) * sqrt(saturate(1.02 - w * w * w * w * w * w));
    const float ala = smoothstep(SFUMA, -SFUMA, abs(q.x - mezzo) - corda) * smoothstep(1.08, 0.92, w);
    const float corpo = smoothstep(1.35, 0.70, length(float2((q.x - 2) / 17, q.y / 5)));
    const float coda = smoothstep(SFUMA, -SFUMA, abs(q.x + 17) - 7) * smoothstep(SFUMA, -SFUMA, abs(q.y) - (5.0 - 0.45 * (q.x + 17)));
    return max(ala, max(corpo, coda));
}
#endif

void faiAria(uint3 id)
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy + finestra.xy;
    float2 uv = (p + 0.5) / dim, pf = p;
    float3 fuori = par.x > 0 ? intera(nitida(id.xy)) : A0[id.xy].rgb;
#ifndef BANCO
    [branch] if (volo.w > 0 && G[p].z > -1.5)
    {
        // Su quello che sta in alto l'ombra cade più indietro, lungo la luce. A3: dove arriva il sole
        const float alto = G[p].x;
        const float2 d = (float2(pf.x, pf.y + alto) + 0.5 - alto / SU_Y * float2(verso.x, 0.5 * verso.y) / max(verso.z, 0.3) - volo.xy) / volo.z * float2(1, 2);
        [branch] if (dot(d, d) < 56 * 56) fuori *= 1 - volo.w * rapace(float2(dot(d, ali.xy), dot(d, float2(-ali.y, ali.x)))) * A3.SampleLevel(fermo, uv, 0).x;
    }
#endif
    if (nebbia > 0)
    {
        float2 q = posto(pf);
        float n = nuvole(q + tempo * float2(16, 5), 620) * 0.65 + nuvole(q + tempo * float2(-10, 7), 230) * 0.35;
        float dens = nebbia * saturate((n - 0.30 + 0.10 * foschia) * 2.4) * exp(-G[p].x / ((55 + 120 * foschia) * S)) * saturate(1.5 * A1.SampleLevel(fermo, uv, 0).z);
#ifndef BANCO
        if (alcoperto(p, G[p])) dens *= 0.15;               // la nebbia resta fuori dalla porta
#endif
        fuori = lerp(fuori, coloreNebbia + morbida(A2, (id.xy + 0.5) / schermo).rgb * 0.20, dens);
    }
    float3 nellaria = 0, propria = 0;                       // la luce delle lampade che le gocce e i fiocchi incontrano cadendo; quella che brilla
    if (lampade > 0)
        for (uint i = 0; i < min(nLamp, 64u); i++)
        {
            float d = length(pf - float2(lamp[i].x, lamp[i].y - lamp[i].z));
            if (d > 430 * S || MODO(i) > 1) continue;       // più in là non è un duecentocinquantacinquesimo
            if (pioggia + neviga > 0) nellaria += TINTA(i) * (lampade * fiamma(i) * FORZA(i) * exp(-d / (75 * S)));
            fuori += TINTA(i) * (SCOPERTA(i) * lampade * fiamma(i) * ((MODO(i) == 0 ? 2.85 * exp(-d * d / (40.5 * S * S)) : 0) + 0.24 * exp(-d / (24 * S)) + 0.05 * exp(-d / (85 * S))));
            propria += TINTA(i) * (SCOPERTA(i) * lampade * fiamma(i) * 2.85 * exp(-d * d / (40.5 * S * S)));      // anche del vetro di un lampione
        }
    if (vetro > 0) fuori += ACCESO * (min(vetro, 1) * A1.SampleLevel(fermo, uv, 0).y * 0.15);
#ifndef BANCO
    if (neviga > 0 && !alcoperto(p, G[p]))
    {
        float2 q = posto(pf);
        float vuoto1 = (1 - fiocchi(q, 0)) * (1 - fiocchi(q, 1)) * (1 - fiocchi(q, 2));
        fuori = lerp(max(nellaria * 2.0 + cielo * 1.7 + sole * 0.40, fuori * 1.15), fuori, vuoto1);
    }
    if (pioggia > 0 && !alcoperto(p, G[p]))
    {
        float2 q = posto(pf);
        nellaria = nellaria * 2.2 + cielo * 1.15 + sole * 0.12;
        float cade = 0.45 * gocce(q, 0) + 0.65 * gocce(q, 1) + 0.90 * gocce(q, 2);
        fuori = lerp(fuori, max(nellaria, fuori * 1.1), min(0.42 * cade, 0.7));
        if (G[p].z < 0.02) fuori += nellaria * (0.45 * schizzi(q) * saturate(dot(Nt[p].xyz, SU) * 1.6 - 0.5));
    }
#endif
    fuori *= esposizione;
    propria *= esposizione;
    if (fuoco > 0)
    {
        // la lava non è uguale dappertutto: zone più calde che scorrono piano (e la trama ripetuta non si nota)
        float2 q = posto(pf);
        float caldo = nuvole(q + tempo * float2(11, 4), 260) * 0.6 + nuvole(q - tempo * float2(7, 9), 90) * 0.4;
        float vivo = lerp(0.38, 1.50, smoothstep(0.30, 0.70, caldo));
        // cristalli, braci, lanterne: un respiro appena, e di giorno la loro luce si vede poco
        if (pieno(C[p].a)) vivo = lerp(0.85, 1.15, smoothstep(0.25, 0.75, nuvole(q + tempo * float2(23, 31), 70))) * lerp(0.42, 1.0, saturate(lampade));
        fuori += pow(Fu[p].rgb, 2.2) * (2.6 * fuoco * vivo);
        propria += pow(Fu[p].rgb, 2.2) * (2.6 * fuoco * vivo);
    }
    float brilla = max(propria.r, max(propria.g, propria.b)) / max(max(fuori.r, max(fuori.g, fuori.b)), 1e-3);
    U0[id.xy] = float4(fuori, saturate(brilla));
}
[numthreads(8, 8, 1)] void Aria(uint3 id : SV_DispatchThreadID) { faiAria(id); }
[numthreads(8, 8, 1)] void AriaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiAria(id); }

#ifndef BANCO
// Il fumo dei comignoli e dei fuochi, e il fiato di chi è vivo quando gela (render/smoke.cpp; in Anello, uno ogni due: bocca, riga di terra, mezza
// larghezza; quanto è fitto, di quanto pende, seme, tipo), e quello che alzano i piedi di chi corre. Ogni pennacchio disegna il suo pezzo dell'immagine; dove due si toccano ci scrivono
// tutti e due la stessa cosa. rett: angolo, primo, quanti; A0: la scena prima; A1: il colore del terreno; A2: luce sfocata a 1/32
// Dà quanto copre in un punto dell'immagine; alto: quanto è vecchio lì (0..1); chiaro: quanto è rivolto in su, verso il cielo (0..1)
float pennacchio(float2 p, float4 a, float4 b, out float alto, out float chiaro)
{
    alto = 0;
    chiaro = 0.6;
    [branch] if (b.w > 1.5)
    {
        // una nuvoletta più lunga che larga, nel verso in cui è uscita (b.y)
        float2 v;
        sincos(b.y, v.y, v.x);
        const float2 d = (p - a.xy) / a.w, e = float2(dot(d, v), dot(d, float2(-v.y, v.x)) * 1.45);
        const float r = dot(e, e);
        if (r >= 1) return 0;
        const float n = 0.66 * nuvole(e + float2(9.7, 4.1) * b.z, 0.60) + 0.34 * nuvole(e + float2(3.1, 7.7) * b.z, 0.26);
        chiaro = saturate(0.6 - 0.5 * d.y);
        return b.x * smoothstep(0.0, 1.25, (1 - r) * 1.55 - 1.05 * (1 - n) + 0.10);
    }
    // Sbuffi: ne esce uno dietro l'altro, salgono sempre più piano, si allargano e si disfano, piegati dal vento. Misure in pixel del gioco
    const bool fuoco = b.w > 0.5;
    static const int SBUFFI = 24;
    const float quanto = fuoco ? 120 : 170, vita = fuoco ? 6.5 : 10, bocca = a.w / S, raggio = bocca + 1.2, largo = fuoco ? 0.17 : 0.15;
    const float2 q = float2(p.x - a.x, a.y - p.y) / S;
    if (q.y < -5 || q.y > 1.15 * quanto) return 0;
    const float ora = tempo * SBUFFI / vita + b.z * 7, f = frac(ora);
    const int ultimo = int(floor(ora));
    // solo quelli che possono arrivare fin qui
    const float2 limiti = saturate(float2((q.y - 2 * raggio) / (1 + 2 * largo), (q.y + 2 * raggio) / (1 - 2 * largo)) / quanto);
    const float2 quali = -log(1 - 0.7981 * limiti) / 1.6 * SBUFFI - f;
    float somma = 0, eta = 0, su = 0;
    for (int i = max(int(quali.x) - 1, 0); i <= min(int(quali.y) + 1, SBUFFI - 1); i++)
    {
        const float u = (i + f) / SBUFFI, sale = quanto * (1 - exp(-1.6 * u)) / 0.7981;
        const uint h = caso(int2(ultimo - i, int(b.z * 977)));
        const float r = (raggio + largo * sale) * (0.82 + 0.36 * caso1(h, 0));
        const float2 d = (q - float2((caso1(h, 8) - 0.5) * (0.5 * bocca + 0.17 * sale) + b.y * sale * (0.5 + 0.75 * u), sale)) / r;
        const float dd = dot(d, d);
        if (dd > 1.7) continue;
        const float2 dentro = d + float2(h & 511, (h >> 9) & 511) * 0.37;
        const float grana = 0.68 * nuvole(dentro, 0.62) + 0.32 * nuvole(dentro + 5.3, 0.27);
        const float peso = smoothstep(1.0, 0.0, dd + (1.3 + 1.7 * u) * (0.5 - grana) + 0.35 * u) * pow(1 - u, 0.95) * (fuoco ? saturate(sale / 30) : 1);
        somma += peso;
        eta += peso * u;
        su += peso * d.y;
    }
    if (somma < 0.002) return 0;
    alto = eta / somma;
    chiaro = saturate(0.55 + 0.55 * su / somma);
    return (1 - exp(-1.05 * b.x * somma)) * saturate((q.y + 5) / 5);
}

// Quello che un piede in corsa alza dalla neve, uno sbuffo basso e una manciata di briciole che ricadono; o dall'acqua, solo gocce, più svelte.
// a: dov'è il piede, fin dove arriva; b: quanto, da quanti secondi, seme, 4 (neve) o 5 (acqua) più il verso in cui va
float spruzzo(float2 p, float4 a, float4 b)
{
    const float2 q = (p - a.xy) * 40 / a.w;
    if (any(abs(q) > 40)) return 0;
    const float t = b.y, va = 1 - exp(-4 * t);
    float2 v;
    sincos(6.2832 * frac(b.w), v.y, v.x);
    const float2 e = (q - float2(-v.x * 13 * va, -0.45 * v.y * 13 * va - 5 * va)) / ((6 + 13 * va) * float2(1, 0.62));
    const float n = 0.66 * nuvole(e + float2(9.7, 4.1) * b.z, 0.60) + 0.34 * nuvole(e + float2(3.1, 7.7) * b.z, 0.26);
    const bool acqua = b.w >= 5;
    float somma = (acqua ? 0.16 : 0.55) * smoothstep(0.0, 1.25, (1 - dot(e, e)) * 1.55 - 1.05 * (1 - n) + 0.10) * saturate(1 - t / 0.8);
    for (int i = 0; i < 14; i++)
    {
        const uint h = caso(int2(i, int(b.z * 977)));
        const float alto = acqua ? (40 + 75 * caso1(h, 0)) * t - 210 * t * t : (38 + 60 * caso1(h, 0)) * t - 130 * t * t;
        if (alto < 0) continue;
        const float2 va2 = (v * -(6 + 52 * caso1(h, 8)) + float2(-v.y, v.x) * (caso1(h, 16) - 0.5) * 66) * t;
        const float2 d = q - float2(va2.x, 0.45 * va2.y - alto);
        const float g = (acqua ? 0.45 : 0.55) + 0.65 * caso1(h, 4);
        somma += 0.95 * exp(-dot(d, d) / (g * g));
    }
    return b.x * min(somma, 1);
}

// Le faville di un fuoco: poche, piccole, salgono col fumo e si spengono; a volte per un momento non ce n'è nessuna
float faville(float2 p, float4 a, float4 b)
{
    const float2 q = float2(p.x - a.x, a.y - p.y) / S;
    if (abs(q.x) > 48 || q.y < -6 || q.y > 118) return 0;
    float somma = 0;
    for (int i = 0; i < 9; i++)
    {
        const float t = tempo / (1.7 + 1.5 * frac(i * 0.618 + b.z)) + 0.37 * i + b.z, giro = floor(t), u = t - giro;
        const uint h = caso(int2(int(giro), i + 64 * int(b.z)));
        if (caso1(h, 0) > 0.58) continue;
        const float sale = (34 + 72 * caso1(h, 8)) * (1 - exp(-2.2 * u)) / 0.889;
        const float2 d = q - float2((caso1(h, 16) - 0.5) * (8 + 0.24 * sale) + b.y * sale * 0.9 + 3.0 * u * sin(6.2832 * (caso1(h, 4) + 1.7 * u)), sale - 2);
        const float r = lerp(1.10, 0.62, u);
        somma += exp(-dot(d, d) / (r * r)) * sqrt(1 - u) * (0.70 + 0.30 * sin(43 * u + 2 * i));
    }
    return somma;
}

// Una foglia che cade da un albero (render/smoke.cpp). a: dov'è, la riga di terra, mezza misura del suo quadrato; b: quanto c'è, il verso in cui è
// lunga, il colore (0xRRGGBB), 7 più quanto mostra della sua faccia (0,3 quasi di taglio, 1 piatta). Dà il colore dipinto e quanto copre
float4 foglia(float2 p, float4 a, float4 b)
{
    const uint c = uint(b.z);
    const float faccia = max(frac(b.w), 0.12), lunga = (a.w - 1) * 0.60;
    float2 H;
    sincos(b.y, H.y, H.x);
    float dentro = 0, nervo = 0;
    for (int k = 0; k < 9; k++)
    {
        const float2 d = (p + 0.36 * (float2(k % 3, k / 3) - 1) - a.xy) / lunga;
        const float u = dot(d, H), v = dot(d, float2(-H.y, H.x)) / faccia;
        // larga dietro il mezzo, a punta davanti; in coda il picciolo
        const float largo = u > -0.75 && u < 1 ? 0.62 * pow(saturate(1 - u), 0.75) * pow(saturate((u + 0.75) / 0.75), 0.5) : 0;
        const float qui = max(abs(v) < largo ? 1 : 0, u > -1.15 && u <= -0.6 && abs(v) * faccia < 0.10 ? 0.7 : 0);
        dentro += qui / 9;
        nervo += qui / 9 * saturate(1 - abs(v) / 0.16);
    }
    return float4(float3(c >> 16 & 255, c >> 8 & 255, c & 255) / 255 * (1 - 0.22 * nervo), dentro * b.x);
}

// Quanto sole c'è a terra lì (0..1): quello che si vede, diviso per il colore del terreno. Sotto un albero una foglia sta all'ombra come l'erba
float solePresso(float2 q)
{
    const float3 PESI = float3(0.30, 0.58, 0.12);
    const float4 t = A1.SampleLevel(fermo, (q + finestra.xy) / dim, 0);
    if (t.a < 0.02) return 0.5;
    float2 somma = 0;
    for (int k = 0; k < 8; k++)
    {
        const int2 s = int2(q + GIRO[k] * 11 * S);
        if (any(s < 0) || any(s >= schermo) || pieno(C[s + finestra.xy].a)) continue;
        somma += float2(dot(A0[s].rgb, PESI), 1);
    }
    if (somma.y < 1) return 0.35;
    const float luce1 = somma.x / somma.y / max(dot(pow(t.rgb / t.a, 2.2 * alza), PESI) * esposizione, 1e-3);
    return saturate((luce1 - 0.85 * dot(cielo, PESI)) / max(0.75 * dot(sole, PESI), 1e-3));
}

[numthreads(8, 8, 1)] void Fumo(uint3 id : SV_DispatchThreadID)
{
    const int2 s = int2(id.xy + rett.xy);
    if (any(s >= schermo)) return;
    const int2 p = s + finestra.xy;
    const float4 prima_ = A0[s];
    float3 fuori = prima_.rgb;
    const float riga = s.y + G[p].x;                        // dove sta a terra quello che si vede qui
    const bool cosa = pieno(C[p].a);
    const float3 aria = cielo * 1.02 + sole * 0.33 + morbida(A2, (s + 0.5) / schermo).rgb * 0.30;
    float vede = 1;
    for (uint i = 0; i < min(rett.w, 120u); i++)
    {
        const float4 a = Anello[rett.z + 2 * i], b = Anello[rett.z + 2 * i + 1];
        float terra = a.z;
        [branch] if (b.w > 6.5)
        {
            if (any(abs(s + 0.5 - a.xy) > a.w) || (cosa && riga - terra > 7 * S)) continue;
            const float4 f = foglia(s + 0.5, a, b);
            if (f.a < 0.01) continue;
            const float faccia = frac(b.w);
            fuori = lerp(fuori, pow(f.rgb, 2.2 * alza) * (cielo * 1.10 + sole * (lerp(0.22, 0.72, faccia) * solePresso(float2(a.x, a.z))) + morbida(A2, (s + 0.5) / schermo).rgb * 0.35) * esposizione, f.a);
            vede *= 1 - f.a;
            continue;
        }
        [branch] if (b.w < 0.5)
        {
            // dove poggia il comignolo lo sa il rilievo della casa: la riga del disegno è più indietro
            const int2 m = clamp(int2(a.xy) + finestra.xy, 0, int2(dim) - 1);
            if (pieno(C[m].a)) terra = max(terra, m.y - finestra.y + G[m].x);
        }
        [branch] if (b.w < 0.5 && cosa && riga - terra < 26 * S)
        {
            // La neve non resta sulla bocca di un comignolo acceso
            const float2 o = (s + 0.5 - a.xy) / (a.w * float2(1.35, 0.95));
            const float buca = 1 - smoothstep(0.55, 1.0, length(o) + 0.45 * (nuvole(o * 4 + b.z, 1.6) - 0.5));
            [branch] if (buca > 0) fuori = lerp(fuori, aria * float3(0.050, 0.044, 0.040) * esposizione, buca * saturate(4 * quantaNeve(p)));
        }
        // Chi sta più avanti lo copre; il treppiede e la pentola sopra un fuoco ci stanno dentro
        const float2 davanti = b.w > 1.5 ? float2(4, 10) : b.w > 0.5 ? float2(18, 46) : float2(26, 32);
        const float libero = cosa ? 1 - smoothstep(davanti.x * S, davanti.y * S, riga - terra) : 1;
        [branch] if (b.w > 0.5 && b.w < 1.5) fuori += FUOCO * (11 * libero * min(b.x * 3.4, 1) * lerp(0.35, 1, lampade) * faville(s + 0.5, a, b)) * esposizione;
        float alto, chiaro;
        float q;
        [branch] if (b.w > 3.5)
        {
            q = spruzzo(s + 0.5, a, b) * libero;
            alto = 0;
            chiaro = 0.8;
        }
        else q = pennacchio(s + 0.5, a, b, alto, chiaro) * libero;
        if (q < 0.003) continue;
        float3 tinta = b.w >= 5 ? aria * 0.62 + riflesso * 0.35 : b.w > 1.5 ? aria * lerp(1.20, 1.50, chiaro) : aria * lerp(float3(0.68, 0.68, 0.70), float3(0.84, 0.88, 0.94), saturate(2.2 * alto)) * lerp(0.72, 1.18, chiaro);
        if (b.w > 0.5 && b.w < 1.5) tinta = tinta * lerp(0.72, 0.92, saturate(2.2 * alto)) + FUOCO * (0.55 * lampade * exp(-14 * alto));
        [branch] if (b.w > 2.5 && b.w < 3.5)
        {
            // La polvere è del colore della terra che c'è lì: l'erba e il selciato ne fanno poca
            const float4 t = A1.SampleLevel(fermo, (float2(a.x, a.z) + finestra.xy) / dim, 0);
            const float3 suolo = t.rgb / max(t.a, 0.02);
            q *= t.a < 0.02 ? 0 : lerp(0.10, 1, smoothstep(0.02, 0.17, (suolo.r - suolo.g) / max(suolo.r, 0.04)));
            const float3 terra3 = pow(suolo, 2.2 * alza);
            tinta = (lerp(terra3, dot(terra3, float3(0.30, 0.58, 0.12)), 0.18) * 1.40 + 0.03) *
                (cielo * lerp(0.95, 1.25, chiaro) + sole * lerp(0.25, 1.25, chiaro) + morbida(A2, (s + 0.5) / schermo).rgb * 0.35);
        }
        fuori = lerp(fuori, tinta * esposizione, q);
        vede *= 1 - q;
    }
    U0[s] = float4(fuori, prima_.a * vede);
}
#endif

// lucciole: il mondo è diviso in celle di 286 x 143 pixel delle texture 2x, ognuna con la sua; ogni gruppo ne disegna una sopra la
// scena. Stanno sull'erba e si accendono piano. A0 = la scena prima delle lucciole
static const float2 CELLA = float2(286, 143);
float lucciola(float2 cella, out int2 q)                                    // quanto brilla quella di una cella, e dov'è (pixel)
{
    q = 0;
    float4 h = frac(sin(float4(dot(cella, float2(12.9898, 78.233)), dot(cella, float2(39.425, 11.135)), dot(cella, float2(93.989, 67.345)), dot(cella, float2(26.651, 47.153))) + 3.7) * 43758.5453);
    if (frac(h.z * 57.31) > 0.4) return 0;                                  // poche: sono una sorpresa, non una nevicata
    float t = tempo * (0.25 + 0.2 * h.z) + h.w * 60;
    float2 terra = ((cella + h.xy) * CELLA + float2(sin(t * 1.1 + h.x * 9) * 60 + sin(t * 0.37) * 90, cos(t * 0.8 + h.y * 9) * 25 + sin(t * 0.29 + 2) * 40)) * MEZZO - mondo;
    float alta = (14 + 16 * h.z + 6 * sin(t * 1.9)) * S;
    q = int2(terra.x, terra.y - alta);
    if (any(q < finestra.xy - 12) || any(q >= finestra.zw + 12) || terra.y >= disegnato.w - 1.0) return 0;
    float3 sotto = A1.SampleLevel(fermo, terra / dim, 0).rgb;               // solo dove a terra c'è erba, non sull'acqua, le case o la pietra
    if (pieno(C[int2(terra)].a) || G[int2(terra)].z > 0.3 || sotto.g < 0.02 || sotto.g < sotto.b * 1.18 || sotto.g < sotto.r * 0.86) return 0;
    float4 g = G[q];
    if (pieno(C[q].a) && q.y + g.x > terra.y + 4 * S) return 0;            // dietro a qualcosa
    return lucciole * pow(saturate(0.5 + 0.5 * sin(tempo * (0.9 + h.z) + h.w * 40)), 3);
}

[numthreads(1, 1, 1)] void Lucciole(uint3 id : SV_DispatchThreadID)
{
    static const int R = 11;
    float2 cella = floor(posto(finestra.xy) / CELLA) - 1 + id.xy;
    int2 dove[6], w;
    float forza[6];
    uint quante = 1;
    forza[0] = lucciola(cella, dove[0]);
    if (forza[0] < 0.02) return;
    // dove i quadrati di due vicine si toccano, tutte e due ci scrivono la stessa somma: nessuna cancella l'altra
    for (int v = -2; v <= 2; v++)
        for (int u = -2; u <= 2; u++)
        {
            if ((u == 0 && v == 0) || quante >= 6) continue;
            float f = lucciola(cella + float2(u, v), w);
            if (f < 0.02 || any(abs(w - dove[0]) > 2 * R)) continue;
            forza[quante] = f;
            dove[quante++] = w;
        }
    float k = 1 / max(MEZZO * MEZZO, 0.3);                                  // da lontano sono più piccole
    for (int y = -R; y <= R; y++)
        for (int x = -R; x <= R; x++)
        {
            int2 s = dove[0] + int2(x, y);
            float somma = 0;
            for (uint i = 0; i < quante; i++)
            {
                int2 e = s - dove[i];
                float d = dot(float2(e), float2(e)) * k;
                if (all(abs(e) <= R)) somma += forza[i] * (3.6 * exp(-d / 2.4) + 0.07 * exp(-d / 30.0));
            }
            s -= finestra.xy;
            U0[s] = float4(A0[s].rgb + float3(0.95, 1.0, 0.28) * somma, A0[s].a);
        }
}

#ifndef BANCO
// farfalle: col bel tempo e di giorno, sopra l'erba; poche, una ogni due o tre schermate di prato per lato. Girano, ogni tanto si posano, e sotto
// hanno la loro ombra. A0 = la scena prima; A1 = il colore del terreno
static const float2 PRATO = float2(560, 280);
float2 giro(float4 h, float t)              // pixel delle texture 2x
{
    return float2(sin(t * 0.53 + h.x) * 95 + sin(t * 1.31 + h.y) * 38 + sin(t * 3.7 + h.z) * 7, cos(t * 0.47 + h.z) * 48 + sin(t * 1.17 + h.w) * 22 + sin(t * 4.3 + h.x) * 5);
}
// Un'ala vista dalla telecamera: H e W dove vanno, nell'immagine, un passo in avanti e uno verso la punta. x: quanto è verso l'orlo (0..1); -1: qui non c'è
float ala(float2 d, float2 H, float2 W)
{
    const float det = H.x * W.y - H.y * W.x;
    if (abs(det) < 0.05) return -1;         // di taglio
    const float2 p = float2(d.x * W.y - d.y * W.x, H.x * d.y - H.y * d.x) / det;
    if (p.y < 0) return -1;
    const float2 a = p - float2(1.0, 1.7), b = p - float2(-0.9, 1.25);      // davanti è lunga, dietro più tonda
    const float2 a1 = float2(0.5 * a.x + 0.866 * a.y, 0.866 * a.x - 0.5 * a.y) / float2(2.0, 1.05), b1 = float2(-0.5 * b.x + 0.866 * b.y, 0.866 * b.x + 0.5 * b.y) / float2(1.45, 1.05);
    const float e = min(dot(a1, a1), dot(b1, b1));
    return e < 1 ? e : -1;
}

[numthreads(1, 1, 1)] void Farfalle(uint3 id : SV_DispatchThreadID)
{
    static const float3 TINTE[5] = { float3(0.62, 0.62, 0.55), float3(0.66, 0.52, 0.07), float3(0.55, 0.16, 0.025), float3(0.11, 0.20, 0.60), float3(0.64, 0.60, 0.46) };
    static const float ORLO[5] = { 0.25, 0.0, 0.92, 0.75, 0.12 };
    const float2 cella = floor(posto(finestra.xy) / PRATO) - 1 + id.xy;
    const uint h0 = caso(int2(cella) + 311), h1 = caso(int2(cella) + 7919);
    if (caso1(h0, 0) > 0.22) return;
    const float4 h = 6.2832 * float4(caso1(h0, 8), caso1(h0, 16), caso1(h1, 0), caso1(h1, 8));
    // Il suo tempo ora corre ora quasi si ferma: allora è posata
    const float t = tempo * (0.85 + 0.30 * caso1(h1, 16)), suo = t + 3.2 * sin(0.31 * t + h.w), posa = 1 - smoothstep(0.04, 0.30, 1 + 0.992 * cos(0.31 * t + h.w));
    const float2 dove = giro(h, suo), poi = giro(h, suo + 0.05) - dove;
    const float2 terra = ((cella + float2(caso1(h0, 24), caso1(h1, 24))) * PRATO + dove) * MEZZO - mondo;
    const float alta = lerp(19 + 7 * sin(suo * 0.9 + h.y) + 1.6 * sin(t * 13), 2.5, posa) * S;
    const float2 q = float2(terra.x, terra.y - alta);
    const float grande = S * 1.4;
    const int raggio = min(int(ceil(4.4 * grande)), 22);
    if (any(q < finestra.xy - raggio) || any(q >= finestra.zw + raggio) || any(terra < disegnato.xy) || any(terra >= disegnato.zw - 1)) return;
    float4 sotto = A1.SampleLevel(fermo, terra / dim, 0);
    sotto.rgb /= max(sotto.a, 0.02);
    const float forza = farfalle * saturate((sotto.g - max(0.90 * sotto.r, 1.15 * sotto.b)) / 0.03) * step(0.02, sotto.a);
    if (forza < 0.02) return;
    // Il verso in cui va, nel piano del terreno; le ali battono in fretta, o si aprono e chiudono piano
    const float2 va = normalize(float2(poi.x, 2 * poi.y) + 1e-4);
    const float angolo = lerp(0.25 + 1.05 * sin(52 * t), 1.30 - 0.55 * (1 + sin(1.9 * t + h.x)), posa);
    float ca, sa;
    sincos(angolo, sa, ca);
    const float2 H = float2(va.x, 0.5 * va.y), destra = float2(-va.y * ca, 0.5 * va.x * ca - 0.866 * sa), sinistra = float2(va.y * ca, -0.5 * va.x * ca - 0.866 * sa);
    // l'ombra, dalla parte opposta al sole
    const float chiaro = max(sole.r, max(sole.g, sole.b));
    [branch] if (chiaro > 0.05 && verso.z > 0.15)
    {
        const float2 o = terra - alta * float2(verso.x, 0.5 * verso.y) / max(verso.z, 0.35);
        const int2 c = int2(floor(o));
        const int largo = min(int(ceil(3.6 * S)), 14);
        for (int j = -largo; j <= largo; j++)
            for (int i = -largo; i <= largo; i++)
            {
                const int2 s = c + int2(i, j);
                if (any(s < finestra.xy) || any(s >= finestra.zw) || pieno(C[s].a)) continue;
                const float2 d = (float2(s) + 0.5 - o) / (grande * float2(0.7 + 1.5 * abs(ca), 1.05));
                const float buio = 0.34 * forza * exp(-dot(d, d));
                if (buio > 0.01) U0[s - finestra.xy] = float4(A0[s - finestra.xy].rgb * (1 - buio), A0[s - finestra.xy].a);
            }
    }
    const uint tipo = caso1(h1, 4) * 4.99;
    const float3 luce3 = (cielo * 1.05 + sole * (0.35 + 0.60 * abs(ca))) * esposizione, tinta = TINTE[tipo] * luce3, orlo3 = float3(0.020, 0.016, 0.013) * luce3;
    const int2 mezzo = int2(floor(q));
    for (int y = -raggio; y <= raggio; y++)
        for (int x = -raggio; x <= raggio; x++)
        {
            const int2 s = mezzo + int2(x, y);
            if (any(s < finestra.xy) || any(s >= finestra.zw)) continue;
            if (pieno(C[s].a) && s.y + G[s].x > terra.y + 4 * S) continue;     // dietro a qualcosa
            float4 somma = 0;
            for (int k = 0; k < 4; k++)
            {
                const float2 d = (float2(s) + float2(k & 1 ? 0.75 : 0.25, k & 2 ? 0.75 : 0.25) - q) / grande;
                const float u = clamp(dot(d, H) / dot(H, H), -1.7, 1.6);
                if (length(d - H * u) < 0.34) { somma += float4(orlo3 * 1.6, 1); continue; }
                const float e = max(ala(d, H, destra), ala(d, H, sinistra));
                if (e >= 0) somma += float4(lerp(tinta, orlo3, ORLO[tipo] * smoothstep(0.35, 0.70, e)), 1);
            }
            if (somma.a > 0) U0[s - finestra.xy] = float4(lerp(A0[s - finestra.xy].rgb, somma.rgb / somma.a, 0.25 * somma.a * forza), A0[s - finestra.xy].a);
        }
}
#endif

// ------------------------------------------------------------------------------------------------ bagliore e curva di tono
// A0 scena, A1 bagliore a 1/8, A2 a 1/16, A3 a 1/64

#ifndef BANCO
// Per uno schermo in HDR: la luce che si aggiunge a quella mostrata da ogni altro schermo, in bianchi. Solo di ciò che brilla (Aria), che lì è
// davvero acceso, e dei lampi del sole sull'acqua; quello che un fuoco illumina e la neve al sole restano com'erano. varia.z: quante volte il
// bianco arriva a fare lo schermo. x: la scena; visto: com'è mostrata, lineare; intorno: quanta luce propria c'è tutt'attorno (una fiamma
// piccola può abbagliare, un lago di lava no)
float3 oltreIlBianco(float3 x, float3 visto, float brilla, float acqua, float intorno)
{
    float m = max(x.r, max(x.g, x.b)), alto = max(varia.z, 1.001);
    float3 tinta = lerp(x / max(m, 1e-4), visto / max(max(visto.r, max(visto.g, visto.b)), 1e-4), 0.5);
    float3 acceso = max(tinta * (alto * (1 - exp(-lerp(2.5, 1.6, saturate(intorno)) * m / alto))) - visto, 0) * (brilla * smoothstep(0.15, 0.6, m));
    float t = max(m - 1, 0) * acqua;
    t = t * t / (t + 0.5);
    return max(acceso, tinta * ((alto - 1) * (1 - exp(-0.8 * t / (alto - 1)))));
}
#endif

void faiFinale(uint3 id, bool oltre = false)
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy;
    float2 uv = (p + 0.5) / schermo;
    float3 x = A0[p].rgb;
    if (bagliore > 0) x += bagliore * (0.30 * morbida(A1, uv).rgb + 0.22 * morbida(A2, uv).rgb + 0.14 * morbida(A3, uv).rgb);
    const float3 scena = x;
    x = saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
    x = pow(x, 1 / 2.2);
    x = lerp(dot(x, 1.0 / 3).xxx, x, saturo);
#ifndef BANCO
    if (oltre)
    {
        const uint2 q = p + finestra.xy;
        const float3 fuochi = Fl.SampleLevel(fermo, (q + 0.5) / dim, 0).rgb;
        U1[p] = oltreIlBianco(scena, pow(saturate(x), 2.2), A0[p].a, pieno(C[q].a) ? 0 : G[q].z, 6 * max(fuochi.r, max(fuochi.g, fuochi.b)));
    }
#endif
    x += (ign(float2(p)) - 0.5) / 255;                      // niente scalini nelle sfumature scure
    UF[p] = float4(saturate(x), 1);
}
[numthreads(8, 8, 1)] void Finale(uint3 id : SV_DispatchThreadID) { faiFinale(id); }
[numthreads(8, 8, 1)] void FinaleL(uint3 id : SV_DispatchThreadID) { leggera = true; faiFinale(id); }
#ifndef BANCO
[numthreads(8, 8, 1)] void FinaleH(uint3 id : SV_DispatchThreadID) { faiFinale(id, true); }
#endif

#ifndef BANCO
// per le prove, al posto dell'immagine finita: cosa legge la luce. par.x: 1 colore, 2 normali, 3 altezza da terra, 4 riga di terra,
// 5 spessore, 6 tipo (rosso casa, verde oggetto, blu acqua) e vetro; con 10 in più tutto il mondo disegnato, rimpicciolito nell'immagine;
// 7: in alto a sinistra una riga per lampada, gli otto numeri di Posa a 16 bit per volta (motore/luce/lampade.py li legge); accanto le porte aperte;
// 8: la luce che esce dalle porte da sola, a 16 bit (rosso e verde), come se tutto guardasse in su
[numthreads(8, 8, 1)] void Vista(uint3 id : SV_DispatchThreadID)
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy + finestra.xy;
    uint cosa = uint(par.x);
    if (cosa == 7)
    {
        uint n = id.x / 2, b = id.x < 32 && id.y < 64 ? asuint(Lam[uint2(id.y, n < 8 ? n / 4 : n / 4 + 1)][n % 4]) >> (id.x % 2 ? 0 : 16) : 0;
        UF[id.xy] = float4(((b >> 8) & 255) / 255.0, (b & 255) / 255.0, 0, 1);
        return;
    }
    bool intero = cosa > 10;
    if (intero)
    {
        float2 grande = disegnato.zw - disegnato.xy;
        float2 q = (id.xy + 0.5) * max(grande.x / schermo.x, grande.y / schermo.y);
        if (any(q >= grande)) { UF[id.xy] = 0; return; }
        p = uint2(q) + disegnato.xy;
        cosa -= 10;
    }
    float4 n = Nt[p], g = G[p];
    float3 x = C[p].rgb;
    if (cosa == 2) x = n.xyz * 0.5 + 0.5;
    else if (cosa == 3) x = float3(g.x / 1200, frac(g.x / 100), 0);
    else if (cosa == 4) x = frac((p.y + g.x) / float3(4000, 400, 40));
    else if (cosa == 5) x = g.y / 600;
    else if (cosa == 6) x = float3(g.w, pieno(C[p].a) ? 1 : 0, g.z) * 0.6 + n.w * 0.4;
    else if (cosa == 8)
    {
        float esce = 0;
        for (uint i = 0; i < min(quanti.z, 16u); i++) esce += daVano(i, p + 0.5, g.x, float3(0, 0, 1), g.w >= 1, pieno(C[p].a));
        esce = saturate(esce * SOGLIE / 8) * 255;
        x = float3(floor(esce) / 255, frac(esce), 0);
    }
    if (intero && (any(int2(p) < finestra.xy) || any(int2(p) >= finestra.zw))) x *= 0.6;
    UF[id.xy] = float4(saturate(x), 1);
}
#endif
