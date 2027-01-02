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
// Per le schede deboli il mondo e la sua luce si disegnano più piccoli di come si mostrano: Accumula li riporta a misura, e da lì in poi un
// passo lavora sui pixel mostrati (mostrata). nelMondo() dice dove stanno nel mondo disegnato.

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
    float lampade_; float vetro_; float esposizione; float nubi;
    uint nLamp; float saturo; float zMax; float vetroMedio;        // quante sono: i cicli si fermano comunque al massimo, perché un numero sbagliato in memoria non blocchi la scheda
    float lucciole; float bagliore; float2 mondo;   // mondo: spostamento della vista, per ancorare nebbia e onde
    float alza; float fuoco; float aperto; float deriva; // aperto: c'è il cielo (sotto terra no); alza: di notte l'occhio si abitua, i colori scuri salgono più dei chiari; fuoco: c'è luce in Fu; deriva: quanto il vento ha portato di lato i fiocchi, da quando il loro orologio cammina
#ifndef BANCO
    float pioggia_; float bagnato_; float vento; float foschia;   // il tempo che fa nel gioco: quanta pioggia cade, quanto è bagnato il mondo (asciuga piano), di quanto pendono le gocce, la nebbia
    float neviga_; float manto_; float innevato_; float farfalle;  // quanta neve cade; quanta se n'è posata; quanto del terreno qui il gioco l'ha già dipinto innevato
    float4 clima;                       // dove si posa: ai quattro angoli della vista (alto sinistra, alto destra, basso sinistra, basso destra)
    int4 finestra;                      // dove sta l'immagine nel mondo disegnato: sinistra, alto, destra, basso
    int4 disegnato;                          // quanto se n'è disegnato
    float4 prima;                       // dov'era un pixel nell'immagine di prima: per x, più y e z; w: c'è (più di 0), e quanta se ne va, in un fotogramma, di quella che non c'è più
    float4 unione;                      // di quanto è spostato questo fotogramma (pixel); quanto è stretto il filtro; il peso minimo del nuovo
    float4 varia;                       // di quanto cambia la grana delle ombre a ogni fotogramma; quanto si rende nitida l'immagine; quanto più del bianco splende; quanto rimbalza la luce
    float4 griglia;                     // dove comincia, nell'immagine, la griglia della luce che rimbalza: adesso, e nel fotogramma di prima
    float4 figura;                      // unione.xy, per i personaggi; quanto è stretto il filtro su di loro (0: si prendono com'è adesso); il peso minimo del nuovo
    float4 orlo;                        // fin dove conta chi fa ombra (metà misura), e uno diviso la fascia in cui, da lì, compare piano
    float4 comparsa;
    float4 dettaglio;                   // x: quanto si rende nitido il terreno (varia.y: tutto il resto); y: 1 dove un pixel mostrato è un punto solo delle immagini (Accumula); z: quanto i chiari del giorno tengono il loro colore (faiFinale); w: di quanto riportare le gocce, se il vento è cambiato (gocce)
    float4 uscita;                      // l'immagine mostrata: larga, alta; quanto è largo un suo pixel in quelli del mondo (1: uguali); quanto pesa in media un fotogramma su un suo pixel
    float4 focolare[6];                 // i fuochi accesi a terra: x, riga di terra, raggio in cui la neve si è sciolta (0: nessuno)
#endif
    float4 lamp[64];                    // x, riga di terra, altezza, raggio
#ifndef BANCO
    float4 tinta[64];                   // colore per forza; w: fase del tremolio (fino a 9999) più 10000 per il modo, vedi MODO
    float4 muri[16];                    // quattro lampade per volta: di quanto stanno davanti alla loro riga, in pixel del gioco, più 128 se stanno dentro una casa; sotto zero: lo dice l'immagine (Posa); 256 in più per volta, o -1 in più: dove resta la sua luce (restaIn)
    float4 radici[512 * 3];              // centro x, riga del taglio, mezze larghezze; riga di terra, mezzo tronco, normali: sinistra; centro, destra
    uint4 orme;                         // le orme nella neve, in Anello: dove sono, i quadretti, gli elenchi dei quadretti; quadretti per riga (0: nessuna orma)
    float4 volo;                        // l'ombra di un rapace: dov'è a terra, pixel per uno del gioco, quanto è scura (0: nessuno)
    float4 ali;                         // il verso in cui va, nel piano del terreno; mezza apertura d'ali adesso
    float4 pesci[24 * 2];               // dov'è, il verso in cui guarda nel piano dell'acqua; lungo quanto, colpo di coda, quanto si piega, quanto è scuro
    float4 anelli[6];                   // i cerchi che lasciano a pelo d'acqua: dove, da quanti secondi, quanto forti
    uint4 quanti;                       // quanti pesci, quanti cerchi, quante porte aperte, quanti varchi (256 in più: Dietro c'è)
    float4 vani[16 * 2];                // le porte delle case: il piede ai due lati (x, y), poi quanto è alto il vano, quanto la soglia sta sopra la terra, quanto sotto quel piede sta la riga del muro, quanto è accesa la stanza (sotto zero: la casa è aperta, il suo davanti non si disegna)
    uint4 chiome;                       // le ombre degli alberi, in Anello: dove cominciano, quante sono; quanto sono lunghe al massimo, a metà misura (asfloat)
    uint4 tetti;                        // il terreno che sta sotto un tetto (render/roofs.h), in Anello, un bit per quadretto: dove comincia, parole per riga, righe (0: qui non ce n'è); dopo quante parole la tenda con la lampada accesa (0: nessuna)
    float4 tettoia;                     // dove comincia il primo quadretto, uno diviso il suo lato
    float4 onde;                        // `verso` per le creste dell'acqua: dal sole alla luna gira piano, non salta (ore.h); w: quanto si vedono le orme nella sabbia
    float4 varchi[8];                   // dove i disegni si aprono davanti a qualcuno: dov'è, fin dove arriva (pixel del mondo disegnato)
    float4 volta;                       // x: quanto si vede l'ombra larga del cielo (0: spenta); i fiocchi quando il vento è forte: y: quanti secondi hanno già caduto in più del loro tempo;
                                        // z e w: quanto il vento aggiunge adesso, al secondo, alla `deriva` e a y
    float4 avanzo;                      // il mondo si disegna su pixel interi e, mentre la vista scorre, si mostra dov'è davvero (spostata): di quanti pixel più in là; z: quanto (0: fermo)
    float4 sagome;                      // quanto si sfuma ogni parte delle sagome dei personaggi stese a terra (SfumaSagome), in pixel a metà misura (0: non ce n'è)
    float4 addosso;                     // quanto la luce fa di più per i personaggi, 0..1: x la loro ombra addosso, y il buio fra le parti, z di che cosa sono fatti, w il filo di luce
#endif
};
// Un passo che ne ha bisogno esiste anche asciutto (A: niente pioggia, neve, terra bagnata), asciutto di giorno (G: nemmeno lampade né finestre accese)
// e sottoterra (S: asciutto, e i muri fatti di pezzi, taglio()):
// lì questi valori sono zero già per chi compila, e quello che ne dipende non c'è. luce.cpp sceglie quale, fotogramma per fotogramma
static float lampade = lampade_, vetro = vetro_;
#ifndef BANCO
static float pioggia = pioggia_, bagnato = bagnato_, neviga = neviga_, manto = manto_, innevato = innevato_;
void asciutto() { pioggia = bagnato = neviga = manto = innevato = 0; }
void giorno() { asciutto(); lampade = vetro = 0; }
#endif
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
#ifdef BANCO
#define mostrata schermo
float2 nelMondo(float2 q) { return q; }
#else
#define mostrata int2(uscita.xy)
float2 nelMondo(float2 q) { return (q + 0.5) * uscita.z - 0.5 + finestra.xy; }      // il mezzo di un pixel mostrato, dove uno del mondo ha per mezzo il suo numero
#endif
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
Texture2D<float4> Muri : register(t9);  // in Prepara: la riga di terra dei muri delle stanze aperte, a 1/8 (Stanze)
Texture2D<float4> Fu : register(t11);   // la luce propria di magie e fuochi: intera (Aria) o a 1/8 (Illumina), e a 1/32
Texture2D<float4> Fl : register(t12);
SamplerState fermo : register(s0);
SamplerState gira : register(s1);
RWTexture2D<float4> U0 : register(u0);
RWTexture2D<float3> U1 : register(u1);
RWTexture2D<float4> UM : register(u1);
RWTexture2D<unorm float> UO : register(u2);
RWTexture2DArray<unorm float> UL : register(u3);
RWTexture2D<unorm float4> UF : register(u4);
RWTexture2D<float> UQ : register(u5);

float oggetto(float a) { return a > 0.99 ? 1 : a / 0.9804; }
bool pieno(float a) { return a > 0.99; }

float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
// La grana delle ombre, per un pixel a metà misura (parte: quanto è grande). Ferma nel mondo: cambiandola a ogni fotogramma, dove l'ombra la fa un ramo sottile la media non bastava,
// e una chiazza di sedici pixel andava su e giù di dieci livelli anche a vista ferma; sotto le lampade formicolava il bordo. Ferma non trema niente, e gli
// SfumaOmbra la tolgono (27/12/2026). Un mondo più piccolo dello schermo guarda ogni volta in un altro posto: lì cambia, e la toglie la media
#ifdef BANCO
#define grano(p, parte) (p)
#else
float2 grano(float2 p, float parte)
{
    if (uscita.z < 1) return p + varia.x;
    const float2 qui = floor(mondo * parte);
    return fmod(p + qui - 512 * floor(qui / 512), 512);
}
#endif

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

static const float3 BRACE = float3(1, 0.88, 0.64);         // il bianco che le fiamme del 2004 hanno al piede, nel fuoco vero è giallo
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
static const float STRISCIA = 9;        // quanto è forte la striscia di un lampione sul selciato bagnato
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
        if (caso1(h, 0) > (0.25 + 0.65 * pioggia) * saturate(10 * pioggia)) continue;       // comincia dalle prime gocce, non già a un quarto
        float2 d = (q - c - 0.34 - 0.32 * float2(caso1(h, 8), caso1(h, 16))) * lato;
        float r = length(d), R = 0.32 * lato * eta, largo = 2.2 + 3.0 * eta, x = (r - R) / largo;
        s += d / max(r, 0.7) * (x * exp(-x * x) * (1 - eta) * (1 - eta));
    }
    return s;
}

// le gocce che cadono: quanta luce prende il punto q (pixel 2x) dallo strato i, dal più fine al più vicino
float gocce(float2 q, uint i)
{
    float g = 1 + 0.5 * i, alta = 300 * g, larga = 15 * g, lato = (q.x - q.y * vento + dettaglio.w) / larga;
    int c = int(floor(lato));
    uint h = caso(int2(c, 4001 + int(i)));
    float v = q.y / alta - fmod(tempo, 97) * (7 + 1.5 * caso1(h, 0)) + caso1(h, 8) * 7;
    int r = int(floor(v));
    uint k = caso(int2(c * 3 + int(i), r));
    float dentro = (v - r) * alta / ((34 + 40 * caso1(k, 8)) * g);
    if (dentro > 1 || caso1(k, 0) > (0.12 + 0.62 * pioggia) * saturate(10 * pioggia)) return 0;
    float sottile = 0.55 + 0.25 * i, largo = max(sottile, 0.65 / MEZZO), x = (lato - c - 0.2 - 0.6 * caso1(k, 16)) * larga / largo;
    return exp(-x * x) * dentro * dentro * sqrt(sottile / largo);
}

// i fiocchi di neve: quanto coprono il punto q (pixel 2x) nello strato i, dal più lontano al più vicino. Scendono piano, dondolando; nella bufera
// corrono, e l'occhio li vede allungati nel verso in cui vanno
float fiocchi(float2 q, uint i)
{
    float g = 1 + 0.6 * i, lato = 84 * g, giu = (fmod(tempo, 1021) + volta.y) * (62 + 30 * i);
    const float bufera = saturate(volta.w);
    float2 c = float2(q.x - 2.2 * (62 + 30 * i) * deriva + 14 * g * sin(q.y / (170 * g) + tempo * 0.4 + i * 2), q.y - giu) / lato;
    int2 k = int2(floor(c));
    uint h = caso(k + int2(int(i) * 3571, 911));
    // Comincia da nessuno; e chi si aggiunge, o se ne va, non compare di colpo a mezz'aria
    const float quanti = (0.155 + 0.80 * neviga) * saturate(10 * neviga);
    float sta = saturate((quanti - caso1(h, 0)) * 14);
    if (sta <= 0) return 0;
    float t = tempo * (0.7 + 0.8 * caso1(h, 20)) + 6.28 * caso1(h, 12);
    float2 dove = 0.5 + (0.30 - 0.10 * bufera) * (2 * float2(caso1(h, 8), caso1(h, 16)) - 1) + (0.13 - 0.07 * bufera) * float2(sin(t), 0.5 * cos(1.7 * t));
    float r = (1.3 + 1.5 * caso1(h, 4)) * g, largo = max(r, 0.75 / MEZZO);
    float2 d = (c - k - dove) * lato / largo;
    if (bufera > 0)
    {
        const float2 va = float2(2.2 * volta.z, 1 + volta.w);
        const float corre = length(va), lunga = 1 + 0.010 * bufera * corre * (62 + 30 * i) / g;
        d = float2(dot(d, va) / (corre * lunga), dot(d, float2(-va.y, va.x)) / corre);
        sta /= sqrt(lunga);
    }
    return exp(-dot(d, d)) * min(1, r / largo) * (0.95 - 0.15 * i) * sta;
}

// dentro una casa aperta non piove: il pixel è di un pavimento, di una parete, di un mobile o di chi ci sta (G è quello preparato)
#ifndef BANCO
// Dove resta la luce di una lampada: 0 dappertutto. 1 nella sua stanza: c'è solo a casa aperta; la facciata in quel momento non è disegnata, ma c'è: di fuori
// la luce arriva dalla porta (daVano), e non sulla terra, sui tetti e sugli alberi accanto, che entrando si accendevano di colpo (29/12/2026). 2 in una
// tenda, che per pavimento ha la terra del mondo: lì si guarda dov'è (nellaTenda)
uint restaIn(uint i) { const float m = muri[i >> 2][i & 3]; return m < 0 ? uint(-0.5 - m) : uint(m) >> 8; }
#endif
bool dentro(int2 p) { float4 g = G[int2(p.x, clamp(p.y, 0, int(dim.y) - 1))]; return g.w < -1.5 || g.z < -0.5; }
bool alcoperto(int2 p, float4 g)
{
    if (g.w < -1.5 || g.z < -0.5) return true;
    if (g.w < 0.25 || g.w > 0.75) return false;             // solo per i personaggi: dove poggiano i piedi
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
    if (caso1(h, 0) > (0.05 + 0.15 * pioggia) * saturate(10 * pioggia)) return 0;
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
// Davanti all'eroe un disegno si apre (ff.hlsl, leftOf): quanto ne resta. Sotto SPARISCE la forma che si vede è quella di quello che c'è dietro
#ifdef BANCO
float traspare(uint2 p) { return 0; }
#else
static const float SPARISCE = 0.30;                         // ff.hlsl, OPENS
float quantoResta(float2 p)
{
    float r = 1;
    [loop] for (uint i = 0; i < min(quanti.w & 255u, 8u); i++)
        r = min(r, lerp(varchi[i].w, 1, smoothstep(0.12, 1, length(p - varchi[i].xy) / max(varchi[i].z, 1))));
    return r;
}
bool apre(float4 g) { return abs(g.y) > 4050 && (g.z > 2.5 || (g.z > 1.5 && g.z < 2.2)); }     // un disegno che si apre: lo dice lo spessore, 4096 in più (ff.hlsl)
float traspare(uint2 p) { return apre(G[p]) ? saturate((1 - quantoResta(p + 0.5)) / (1 - SPARISCE)) : 0; }      // quanto si vede del terreno dietro, 0-1
#endif
// Quanto è solo un velo d'acqua, senza un fondo lì vicino (0-1): il greto del canyon, i prati umidi (ff.hlsl, G.x sotto zero). Non ha una riva
float velo(float4 f) { return f.z > 0.004 && f.z < 1.5 ? saturate(-f.x / f.z) : 0; }

[numthreads(8, 8, 1)] void Chiaro(uint3 id : SV_DispatchThreadID)        // metà misura: luminosità del solo terreno, quanto ce n'è, quanta acqua e quanto è fonda
{
    uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float4 r = 0;
    for (uint i = 0; i < 4; i++)
    {
        uint2 p = q * 2 + uint2(i & 1, i >> 1);
        const float m = terreno(p), vista = m > 0 ? 1 : traspare(p);
        const float fondo = max(G[p].z, 0), acqua = saturate(9 * fondo) * m;
        r += float4(dot(C[p].rgb, 1.0 / 3) * vista, vista, acqua, acqua * (pow(saturate(G[p].x), 4) - velo(G[p])));
    }
    U0[q] = r * 0.25;
}

float media(Texture2D<float4> t, float2 uv) { float2 x = morbida(t, uv).xy; return x.x / max(x.y, 1e-3); }

// Il rilievo del terreno viene dalla sua luminosità (chiaro = alto) a tre scale. La parte larga non ha niente di più fine di quattro pixel, e si fa a
// metà misura: quanto è chiaro il posto, e quanto sta più in alto di lì intorno. A0 a 1/4, A1 a 1/8 poco sfocata, A2 a 1/8, A3 a 1/16
void faiLarga(uint3 id)
{
    const uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    const float2 uv = (q * 2 + 1.0) / dim;
    const float grande = media(A3, uv);
    U0[q] = float4(grande, 3 * (media(A0, uv) - media(A2, uv)) + 4 * (media(A1, uv) - grande), 0, 0);
}
[numthreads(8, 8, 1)] void Larga(uint3 id : SV_DispatchThreadID) { faiLarga(id); }
[numthreads(8, 8, 1)] void LargaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiLarga(id); }
// Quella fine: ogni pixel coi suoi otto. Otto pixel per otto leggono quello che hanno intorno una volta sola. A0: Larga
groupshared float terra100[100];        // la luminosità; -1: non è terreno
void faiQuota(uint3 id, uint3 gruppo, uint3 qui, uint n)
{
    for (uint k = n; k < 100; k += 64)
    {
        const int2 q = clamp(int2(gruppo.xy * 8 + rett.xy) - 1 + int2(k % 10, k / 10), 0, int2(dim) - 1);
        terra100[k] = terreno(q) || traspare(q) > 0 ? dot(C[q].rgb, 1.0 / 3) : -1;
    }
    GroupMemoryBarrierWithGroupSync();
    const int2 p = id.xy + rett.xy;
    if (any(p >= int2(rett.zw))) return;
    float2 r = 0;
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++)
        {
            const float l = terra100[(qui.y + y) * 10 + qui.x + x];
            r += l < 0 || (leggera && x != 1 && y != 1) ? 0 : float2(l, 1) * ((x != 1 ? 0.458 : 1) * (y != 1 ? 0.458 : 1));
        }
    const float2 larga = A0.SampleLevel(fermo, (p + 0.5) / dim, 0).xy;
    UQ[p] = r.y > 0 ? 1.6 * r.x / r.y + larga.y : 1.6 * larga.x;
}
[numthreads(8, 8, 1)] void Quota(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex) { faiQuota(id, gruppo, qui, n); }
[numthreads(8, 8, 1)] void QuotaL(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex) { leggera = true; faiQuota(id, gruppo, qui, n); }

bool parete(float4 g) { return g.y < 0 && (g.z > 2.5 || (g.z > 1.9 && g.z < 1.97)); }      // un muro di una stanza aperta, prima di Prepara (ff.hlsl)

// tra un pezzo e l'altro della stessa casa la terra non fa gradini: la riga di terra delle case, sfumata a 1/8; a parte quella dei muri di dentro
[numthreads(8, 8, 1)] void Case(uint3 id : SV_DispatchThreadID)
{
    uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float2 r = 0, dentro = 0;
    for (uint i = 0; i < 16; i++)
    {
        uint2 p = q * 8 + uint2(i & 3, i >> 2) * 2 + 1;
        float4 g = G[p];
        if (parete(g)) dentro += float2(p.y + g.x, 1);
        else if (g.z > 2.5) r += float2(p.y + g.x, 1);
    }
    U0[q] = float4(r / 16, 0, 0);
    UM[q] = float4(dentro / 16, 0, 0);
}

#ifndef BANCO
// Lo stesso con le case chiuse (Chiusa). A0: i pezzi che una casa aperta nasconde, e quelli che si vedono come sempre e ne coprono uno, con 16 in più nella z
// (ff.hlsl, psHidden: la forma com'è disegnata, a metà misura; alfa: uno è nascosto). g: quello che si vede; dentro: c'è solo a casa aperta. Se è n che conta, e n
// senza il 16: chi cammina, e la roba piccola, sta davanti con la riga di terra più avanti; e uno che si vede come sempre è g, mosso dal vento com'è adesso,
// se il gioco a casa aperta non gli disegna sopra qualcos'altro (il camminamento di una palizzata, davanti ai suoi alberi)
int genere(float z) { return z < 1.5 ? 0 : z < 2.5 ? 1 : 2; }
bool nascosto(inout float4 n, float4 g, bool dentro)
{
    const bool visto = n.z > 8;
    n.z -= visto ? 16 : 0;
    return n.a > 0.5 && (dentro || !(visto && genere(n.z) == genere(g.z) || genere(g.z) == 1 && n.x + 2 < g.x));
}
[numthreads(8, 8, 1)] void CaseChiuse(uint3 id : SV_DispatchThreadID)
{
    const uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float2 r = 0;
    for (uint i = 0; i < 16; i++)
    {
        const uint2 p = q * 4 + uint2(i & 3, i >> 2);
        const float4 g = G[p * 2 + 1];                      // gli stessi punti di Case, o fra due torri la riga si sposta
        float4 n = A0[p];
        const bool suo = nascosto(n, g, parete(g));
        if (suo ? n.z > 2.5 : g.z > 2.5 && !parete(g)) r += float2(p.y * 2 + (suo ? n.x : g.x + 1), 1);
    }
    U0[q] = float4(r / 16, 0, 0);
}
#endif

// Un muro di una stanza è fatto di strisce larghe 96 pixel, e ognuna ha la sua riga di terra, qualche passo più avanti o più indietro della vicina: la luce ci
// si fermava contro, giuntura per giuntura (29/12/2026). Per la luce diventa un muro solo. Due rette, quella che passa meglio per le righe alla sua sinistra e
// quella di destra, e in mezzo la loro media: un muro dritto resta dritto, e l'angolo fra due muri resta al suo posto (con una retta sola veniva avanti, e le
// candele lì accanto gli finivano dietro). Chi sta molto più avanti o più indietro è un altro muro, o una colonna, e non conta. A0: quella di Case
[numthreads(8, 8, 1)] void Stanze(uint3 id : SV_DispatchThreadID)
{
    const int2 q = id.xy + rett.xy;
    if (any(q >= int2(rett.zw))) return;
    const float2 qui = A0[q].xy;
    float2 esce = 0;
    [branch] if (qui.y > 0)
    {
        const float riga = qui.x / qui.y, passo = 8 / S;    // in pixel del gioco
        const int lato = clamp(int(144 / passo), 4, 60);
        // quanto pende qui: dei due vicini quello della stessa striscia. Ci sono case coi muri due volte più ripidi delle altre (TH06INNENWANDOBEN1)
        const float2 sx = A0[q - int2(1, 0)].xy, dx = A0[q + int2(1, 0)].xy;
        const float psx = sx.y > 0 ? riga - sx.x / sx.y : 1e3, pdx = dx.y > 0 ? dx.x / dx.y - riga : 1e3;
        const float pende = clamp((abs(psx) < abs(pdx) ? psx : pdx) / (S * passo), -1.2, 1.2);
        float2 media = 0;
        for (int v = -1; v <= 1; v += 2)
        {
            float n = 0, x1 = 0, x2 = 0, r1 = 0, xr = 0;
            for (int i = 0; i <= lato; i++)
            {
                const float2 c = A0[q + int2(v * i, 0)].xy;
                if (c.y <= 0) continue;
                const float x = i * passo, r = (c.x / c.y - riga) / S;
                const float w = c.y * exp(-0.5 * x * x / (64.0 * 64.0)) * (1 - smoothstep(24, 48, min(abs(r) - 0.6 * x, abs(r - v * pende * x) - 0.2 * x)));
                n += w; x1 += w * x; x2 += w * x * x; r1 += w * r; xr += w * x * r;
            }
            x1 /= n; r1 /= n;
            media += float2(r1 - clamp((xr / n - x1 * r1) / (x2 / n - x1 * x1 + 64), -1.2, 1.2) * x1, 1) * n;
        }
        esce = float2(riga + media.x / media.y * S, 1) * qui.y;
    }
    U0[q] = float4(esce, 0, 0);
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
float4 mezza(float4 g, float a, float riga);
static const float VIVO = 7.0 / 1024;   // un personaggio, a metà misura (Prepara): da 1 più questo in su, e di quanto in più dice quanto è grosso

// quello che trovano i passi dopo; un pixel su quattro anche a metà misura, come lo leggono le ombre
static bool sfondo = false;     // si guarda quello che c'è dietro a un disegno che si apre (Dietro)
// Quanto un pixel si muove da sé, dall'alfa della forma: sotto zero è il segno sopra la testa di uno (luce.h, kSign). A settimi il 3 è suo, e nessun altro lo
// prende: una nube di polvere sull'orlo copre a metà, lì la luce delle magie e dei fuochi le mancava, e le restava attorno una riga scura (30/12/2026)
float daSe(float w)
{
    const float s = floor(saturate(w) * 7 + 0.5);
    return w < -0.2 ? 3.0 / 7 : s == 3 ? (w * 7 < 3 ? 2.0 : 4.0) / 7 : max(w, 0);
}
void prepara(int2 p, float4 c, float4 n, float4 g)
{
#ifndef BANCO
    [branch] if (sfondo)
    {
        if (all(p >= finestra.xy) && all(p < finestra.zw)) U0[p - finestra.xy] = float4(c.rgb, g.w);
        return;
    }
#endif
    UC[p] = c;
    U0[p] = n;
    UG[p] = g;
    [branch] if (((p.x | p.y) & 1) == 0) UM[p / 2] = mezza(g, round(c.a * 255) / 255, 0);      // la riga contando da qui: aMeta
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

#ifndef BANCO
StructuredBuffer<float4> Anello : register(t15);
// Il terreno che sta sotto un tetto (render/roofs.h): il pavimento di una stalla visto dal portone, una tettoia, sotto i camminamenti delle mura.
// Un bit per quadretto di 8 pixel del gioco, sfumato fra l'uno e l'altro
float quadretto(int2 c, uint da)
{
    if (any(c < 0) || c.x >= int(tetti.y) * 32 || c.y >= int(tetti.z)) return 0;
    const uint i = da + uint(c.y) * tetti.y + (uint(c.x) >> 5);
    return float((asuint(Anello[tetti.x + (i >> 2)][i & 3]) >> (uint(c.x) & 31)) & 1);
}
float sottoTetto(float2 p, uint da = 0)
{
    const float2 q = (p + 0.5 - tettoia.xy) * tettoia.z - 0.5, f = frac(q);
    const int2 c = int2(floor(q));
    return lerp(lerp(quadretto(c, da), quadretto(c + int2(1, 0), da), f.x), lerp(quadretto(c + int2(0, 1), da), quadretto(c + int2(1, 1), da), f.x), f.y);
}
// Quanto un punto a terra è al riparo (0-1): dalla soglia il vento porta dentro neve e pioggia a lingue, non fin lungo una riga
float alChiuso(float2 p)
{
    [branch] if (tetti.z == 0) return 0;
    const float2 s = posto(p), via = float2(0.6 * nuvole(s + 823, 40) + 0.4 * nuvole(s + 271, 14), 0.6 * nuvole(s.yx + 119, 40) + 0.4 * nuvole(s.yx + 653, 14)) - 0.5;
    return smoothstep(0.08, 0.92, sottoTetto(p + via * float2(64, 40) * S));
}
// Quanto un punto a terra è dentro una tenda (0-1), per la sua lampada: fino all'orlo di stoffa, e sulla porta si spegne piano
float nellaTenda(float2 p)
{
    [branch] if (tetti.w == 0) return 1;
    const float2 e = float2(20, 12) * S;
    return smoothstep(0.55, 1, 0.25 * (sottoTetto(p + e, tetti.w) + sottoTetto(p - e, tetti.w) + sottoTetto(p + float2(e.x, -e.y), tetti.w) + sottoTetto(p + float2(-e.x, e.y), tetti.w)));
}
#else
float alChiuso(float2 p) { return 0; }
#endif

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
float verde(float3 c)                                       // il colore delle foglie: la paglia, il legno e la pietra hanno più rosso, o sono grigi
{
    const float alto = max(max(c.r, max(c.g, c.b)), 0.03);
    return smoothstep(0.10, 0.19, (c.g - 0.5 * (c.r + c.b)) / alto) * smoothstep(-0.10, 0.0, (c.g - c.r) / alto);
}

// Verde, in pendenza e più in basso di dove finiscono i muri della casa: è un rampicante, o il muschio in fondo a un tetto? Lo dice quello che ha
// sopra: il muro il primo, la falda alta (o il cielo) il secondo. Di una casa senza un volume (ff.hlsl, houseVolume) non si sa: resta un tetto
float rampicante(int2 p, float4 f)
{
    if (f.z < 3.002) return 0;
    float ripido = 0;
    for (uint a = 1; a <= 9 && ripido < 2; a++)
    {
        const int2 q = int2(p.x, p.y - int(round(42 * a * S)));
        if (q.y < disegnato.y) return 1;
        const float4 g = G[q];
        if (g.z < 2.5 || (g.z - 3) * 1200 - 2 * g.y / S + 10 > 3) return 0.5 * ripido;
        float3 n = 0;
        for (uint i = 0; i < 5; i++)
        {
            const float2 v = Nt[i < 4 ? clamp(q + int2(round(GIRO[i] * 9 * S)), 0, int2(dim) - 1) : q].xy;
            n += float3(v, sqrt(saturate(1 - dot(v, v))));
        }
        ripido += dot(normalize(n), SU) < 0.30;
    }
    return 1;
}

// Il gioco taglia una roccia larga in pezzi dritti, e l'ultimo finisce contro la terra dipinta, che la continua. Quanto ci è vicino: 1 sul taglio, 0 a
// sessanta punti. Un lato suo vero non sta mai sulla stessa colonna per venti righe
float taglioDritto(int2 p)
{
    const int2 fine = int2(dim) - 1;
    float vicino = 0;
    for (int l = -1; l <= 1; l += 2)
    {
        int x = p.x, prima = p.x;
        uint i = 1;
        for (; i <= 10; i++)
        {
            prima = x;
            x = clamp(p.x + l * int(round(6 * i * S)), 0, fine.x);
            if (G[int2(x, p.y)].z < 1.5) break;
        }
        if (i > 10) continue;
        for (uint j = 0; j < 6 && abs(x - prima) > 1; j++)
        {
            const int mezzo = (x + prima) / 2;
            if (G[int2(mezzo, p.y)].z < 1.5) x = mezzo; else prima = mezzo;
        }
        uint pari = 0;
        for (int r = -2; r <= 2; r++)
        {
            const int y = clamp(p.y + int(round(r * 5 * S)), 0, fine.y);
            pari += G[int2(prima, y)].z > 1.5 && G[int2(x, y)].z < 1.5;
        }
        if (pari > 2) vicino = max(vicino, saturate(1.5 - abs(x - p.x) / (40 * S)));
    }
    return vicino;
}

void imbiancaCosa(int2 p, float4 f, float quota, inout float3 c, inout float3 N)     // f: G com'è; quota: sopra la terra
{
    // davanti può passarci del fumo, la scia di una freccia (f.w: quanto coprono): la neve sta dietro a loro. Un carro in una stalla non ne ha
    const float quanta = quantaNeve(p) * (f.z > 2.5 ? 1 : 1 - alChiuso(float2(p.x, p.y + f.x)));
    float m = quanta * (1 - saturate(Nt[p].z * 4)) * asciutto(p);
    if (quanta > 0.004 && f.y >= 0 && !(f.z > 2.09 && f.z < 2.1)) c = inverno(c, quanta, 0.45);
    if (m < 0.004 || f.y < 0 || (f.z > 2.09 && f.z < 2.1)) return;       // un lume acceso è caldo: sui suoi ferri si scioglie
    int2 fine = int2(dim) - 1;
    float riga = p.y + f.x, casa = f.z > 2.5;
    float3 largo = N, media3 = c;
    float quanti = 1;
    float2 salita = 0;                  // verso dove il dipinto si fa più chiaro: assi, listelli e tegole sono chiari in cima e scuri nelle fughe
    for (uint i = 0; i < 8; i += leggera ? 2 : 1)           // il rilievo largo: la neve copre le tegole, non le segue una per una
    {
        int2 q = clamp(p + int2(round(GIRO[i] * (i < 4 ? 2.2 : 4.5) * S)), 0, fine);
        float4 g = G[q];
        if (g.z < 1.5 || abs(g.z - f.z) > 0.6 || (casa < 0.5 && abs(q.y + g.x - riga) > 6 * S)) continue;
        float2 n = Nt[q].xy;
        largo += float3(n, sqrt(saturate(1 - dot(n, n))));
        media3 += C[q].rgb;
        salita += GIRO[i] * dot(C[q].rgb, 1.0 / 3);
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
        // Un tetto finisce contro il cielo; se sopra c'è ancora un muro questa è una roccia, una scarpata, un rampicante: ne tiene poca. Non il muro
        // della casa di dietro, che comincia più in su: il tetto davanti restava nudo, con un taglio dritto dove quella finisce
        float muro = 0;
        for (uint a = 1; a <= 4; a++)
        {
            int2 q = int2(p.x, p.y - int(round((26 + 34 * a) * S)));
            if (q.y < disegnato.y) break;
            float2 n = Nt[q].xy;
            const float4 g = G[q];
            if (g.z > 2.5 && q.y + g.x > riga - 60 * S && n.y * SU_Y + sqrt(saturate(1 - dot(n, n))) * SU_Z < 0.29) muro += 0.34;
        }
        roccia = (1 - tetto) * (1 - smoothstep(0.66, 0.82, inclina)) * max(saturate(muro), saturate((media9.g - 0.5 * (media9.r + media9.b)) * 12 - 0.8));
        pende *= 1 - 0.85 * roccia;
    }
    const float alto9 = max(media9.r, max(media9.g, media9.b));
    if (casa > 0.5 && pende > 0 && inclina < 0.92)
    {
        // Un rampicante su un muro: le sue foglie sono mosse, e il rilievo le prende per una falda; si imbiancava tutto come un tetto. È verde, sopra
        // ha ancora il muro (rampicante): di neve ne tiene un velo, sulle foglie che sporgono
        float foglie = (1 - tetto) * verde(media9);
        [branch] if (tetto < 0.99 && foglie < 0.99 && f.z > 3.002)          // le pietre che spuntano tra le foglie: attorno è verde
        {
            float3 tinte = 0;                               // (ognuna per la sua luce: le foglie sono scure, le pietre chiare)
            for (uint i = 0; i < 8; i++)
            {
                const float3 t = C[clamp(p + int2(round(GIRO[i] * (i < 4 ? 24 : 40) * S)), 0, fine)].rgb;
                tinte += t / max(max(t.r, max(t.g, t.b)), 0.03);
            }
            foglie = max(foglie, (1 - tetto) * verde(tinte / 8));
        }
        foglie *= 1 - smoothstep(0.80, 0.92, inclina);
        [branch] if (foglie > 0.01) foglie *= rampicante(p, f);
        pende *= 1 - 0.85 * foglie;
        roccia = max(roccia, 0.6 * foglie);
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
        float tinta9 = (alto9 - min(media9.r, min(media9.g, media9.b))) / max(alto9, 0.03), grigio = 1 - smoothstep(0.30, 0.42, tinta9);
        // (le mura sulle rocce le dice il motore: ff.hlsl, `rocks`)
        float masso = casa > 0.5 ? step(Nt[p].z, -0.5) * smoothstep(0.30, 0.42, inclina) * (1 - smoothstep(0.86, 0.95, inclina)) * smoothstep(3, 12, quota / S)
                                 : grigio * smoothstep(0.28, 0.38, inclina) * (1 - smoothstep(0.58, 0.76, inclina)) * smoothstep(20, 60, f.x / S);
        // (contro un taglio il rilievo, che di là non vede niente, scende come un fianco che non c'è: restava un pezzo nudo in mezzo alla neve)
        [branch] if (casa < 0.5 && masso > 0.01) masso *= 1 - taglioDritto(p);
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
        if (g.z < 1.5) { filo = (1.15 - 0.25 * j) * smoothstep(0.75, 0.95, formaDi(Nt[q]).z) * (1 - alChiuso(q)); break; }  // sulla parete dipinta continua la roccia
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
    k *= smoothstep(0, 0.30, m) * (casa > 0.5 ? 0.96 : 0.88) * scoperto(media3) * (1 - saturate(abs(f.w)));
    float3 neve = bianco() * (0.95 + 0.10 * grana) + (casa > 0.5 ? 0.35 : 0.8) * luce3 * (1 - 0.5 * m), posa = lerp(N, largo, 0.75) + 0.20 * SU;
    const float falda = casa * pende * (1 - roccia) * (1 - basso);
    if (falda > 0.02)
    {
        // Su un tetto ne sta un palmo, non un lenzuolo: sotto si leggono ancora le assi, i listelli, le file delle tegole. Un'onda bassa, con la sua
        // luce e la sua ombra; e nelle fughe più scure, qua e là, e verso la gronda, dove scivola, il legno ne spunta
        const float chiaro3 = max(dot(media3, 1.0 / 3), 0.04), fuga = saturate(-luce3 / chiaro3);
        const float2 onda = clamp(salita / (chiaro3 * quanti), -0.45, 0.45);
        posa += falda * 1.1 * float3(-onda.x, onda.y, 0);
        neve *= 1 + falda * clamp(0.55 * luce3 / chiaro3 + 0.45 * dot(media3 - media9, 1.0 / 3) / chiaro3, -0.24, 0.07);
        float gronda = 0;
        for (uint o = 1; o <= 3; o++)
        {
            const int2 q = int2(p.x, min(p.y + int(round(o * 9 * S)), fine.y));
            const float2 n = Nt[q].xy;
            if (G[q].z < 2.5 || abs(q.y + G[q].x - riga) > 14 * S || n.y * SU_Y + sqrt(saturate(1 - dot(n, n))) * SU_Z < 0.30) { gronda = 1.15 - 0.3 * o; break; }
        }
        const float rada = 0.6 * nuvole(s + 443, 34) + 0.4 * nuvole(s + 97, 12);
        k *= 1 - falda * saturate(smoothstep(0.16, 0.50, fuga) * (0.25 + 0.75 * smoothstep(0.40, 0.66, rada + 0.25 * gronda)) + gronda * smoothstep(0.02, 0.30, fuga) * smoothstep(0.42, 0.64, rada) * 0.5);
    }
    c = lerp(c, neve, k);
    N = normalize(lerp(N, normalize(posa), k));
}

// Una cassa in una stanza aperta copre il pavimento su cui sta, e contro il muro non glielo lascia vedere nemmeno sotto. Allora si guarda dal suo piede ai
// lati e in giù, fin dove finisce lei: il pavimento o un mobile della stanza, o la terra di fuori. Un muro ferma lo sguardo: di là è un altro posto.
bool inStanza(float2 piede)
{
    static const float2 VIE[5] = { float2(-1, 0), float2(1, 0), float2(-0.8, 0.5), float2(0.8, 0.5), float2(0, 0.6) };
    int dentro = 0;
    for (uint i = 0; i < 5; i++)
        for (uint j = 1; j <= 12; j++)
        {
            const float4 g = G[clamp(int2(piede + VIE[i] * (j * 7 * S)), 0, int2(dim) - 1)];
            if (g.z > 2.2 && g.z < 2.5) continue;           // lei, o qualcuno che le passa accanto
            if (g.z < 2.5) dentro += g.z < -1.5 || (g.z > 1.5 && g.y < 0) ? 1 : -1;
            break;
        }
    return dentro > 0;
}

// Addosso a chi sta fuori ne resta un velo: sulle spalle, sul cappello, sulla groppa. La grana è quella del suo vestito, così cammina con
// lui; quanta ne tiene lo dice il motore (render/variety.h: sui demoni e sul fuoco si scioglie). Un barile, un forziere, un cartello stanno
// fermi (sotto zero): su di loro si posa come sulle casse dipinte che hanno accanto. (f.w qui non dice niente del fumo: un modello la riempie
// da solo, è quello che si muove, device.cpp)
void spolvera(int2 p, float4 f, inout float3 N, inout float3 c)
{
    const bool fermo3D = Nt[p].z < -0.5;
    const float quanta = quantaNeve(p) * (fermo3D ? 1 : saturate(Nt[p].z)) * (1 - alChiuso(float2(p.x, p.y + f.x)));
    if (quanta < (fermo3D ? 0.004 : 0.05)) return;
    for (int i = -1; i < 2; i++)        // in una stanza no
        if (G[int2(p.x, clamp(p.y + int(f.x) + int(24 * S) * i, 0, int(dim.y) - 1))].z < -1.5) return;
    if (fermo3D) { imbiancaCosa(p, float4(f.x, 14 * S, f.z, 0), f.x, c, N); return; }
    const float chiaro = dot(c, float3(0.30, 0.58, 0.12)), su = dot(N, SU) + 0.45 * (chiaro - 0.30);
    const float k = smoothstep(0.66, 0.97, su) * smoothstep(0.10, 0.75, quanta) * sciolta(float2(p.x, p.y + f.x), posto(p));
    c = lerp(c, bianco() * 1.08, 0.55 * k);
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
            float taglio = g.z > 2.087 ? 0 : min((g.z - 2) * 2500, 200) * S;       // un gradone di roccia: non è un tronco
            if (g.z > 2.09) break;
            if (taglio > 4 * S) tot += (1 - smoothstep(0.30, 0.66, (p.y - y) / taglio)) * (1 - smoothstep(0.45, 0.90, g.x / taglio));    // le chiome alte no
            else if (g.x > 12 * S && g.x < 95 * S)          // una panca, un tavolo; le assi strette di una staccionata non riparano
                tot += (1 - smoothstep(0.8, 1.9, (p.y - y) / g.x)) * smoothstep(8.5, 12.5, abs(g.y) / S);        // (uno che si apre davanti all'eroe ha 4096 in più: qui è solo spesso)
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
    for (uint i = 0; i < 4; i++)
    {
        if (leggera)
        {
            const uint2 q = p * 4 + SPARSI[i];
            const float z = G[q].z;
            if (z < 1.5) r += float3(z > -0.5 && z < 0.2 ? Nt[q].xy : float2(0, 0), 1);
            continue;
        }
        const float2 uv = float2(p * 4 + uint2(i & 1, i >> 1) * 2 + 1) / dim;      // quattro punti con una lettura
        const float4 z = G.GatherBlue(fermo, uv), nudo = float4(z > -0.5) * float4(z < 0.2);
        r.z += dot(float4(z < 1.5), 1);
        [branch] if (any(nudo > 0)) r.xy += float2(dot(Nt.GatherRed(fermo, uv), nudo), dot(Nt.GatherGreen(fermo, uv), nudo));
    }
    U0[p] = float4(r.xy / punti, manto > 0 ? riparo(p * 4 + 2) : 0, r.z / punti);
}
[numthreads(8, 8, 1)] void Dintorni(uint3 id : SV_DispatchThreadID) { faiDintorni(id); }
[numthreads(8, 8, 1)] void DintorniL(uint3 id : SV_DispatchThreadID) { leggera = true; faiDintorni(id); }

// g: la forma di quello che è dipinto qui; larga: quella di qui intorno, senza spigoli
// Quanto è fonda l'acqua qui intorno (0-1). acqua: quella di Chiaro, sfumata; la quarta potenza fa contare di più dove è più fonda
// (sotto zero è solo un velo: vedi velo)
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
// fonda (piano piano si riempie), se è tonda (1: uno zoccolo, una zampa; 2: una zampa enorme, con gli artigli; 3: quella di un uccello). Dà quanto lì la neve è più su o più giù del suo piano, in pixel, e
// quanto ci si è dentro. Il terreno è visto di scorcio: in giù un pixel ne vale 2,2.
static const int QUADRETTO = 64, ATTORNO = 16;
// la zampa di una bestia enorme: il cuscino, e quattro dita aperte che finiscono con l'unghia. 1 = l'orlo
float artiglio(float2 q)
{
    const float2 v = q + float2(0.60, 0);
    const float dito = clamp(floor(atan2(v.y, v.x) / 0.52), -2, 1) * 0.52 + 0.26;
    const float2 d = float2(cos(dito), sin(dito)), e = float2(dot(v, d) - 0.90, dot(v, float2(-d.y, d.x)));
    return min(length(float2(q.x + 0.30, q.y) / float2(0.60, 0.64)), length(e / float2(0.70, 0.29 * (1 - 0.60 * saturate(e.x / 0.70)))));
}
// ... e di un uccello: tre dita sottili aperte in avanti e una dietro, da un punto solo; si stringono verso l'unghia
float dita(float2 q)
{
    const float2 v = q + float2(0.36, 0);
    float r = 9;
    for (int i = 0; i < 4; i++)
    {
        const float verso = i < 3 ? (i - 1) * 0.74 : 3.1415927, lungo = i == 1 ? 1.32 : i < 3 ? 1.24 : 0.62;
        const float2 d = float2(cos(verso), sin(verso));
        const float t = clamp(dot(v, d), 0, lungo);
        r = min(r, length(v - d * t) / lerp(0.150, 0.085, t / lungo));
    }
    return r;
}
float2 calpestata(float2 p, uint da, uint quante, float2 grossi, float mucchi)
{
    float giu = 0, su = 0, dentro = 0;
    for (uint i = 0; i < min(quante, 48u); i++)
    {
        const uint j = da + i, quale = asuint(Anello[orme.z + (j >> 2)][j & 3]);
        const float4 a = Anello[orme.x + 2 * quale], b = Anello[orme.x + 2 * quale + 1];
        const bool enorme = b.w > 1.5, uccello = b.w > 2.5; // una zampa con gli artigli: i suoi orli sono rotti a pezzi più grossi
        const float2 d = (p - a.xy) * float2(1, 2.2) + (enorme ? (uccello ? 0.07 : 0.22) * b.y * grossi : 0), q = float2(dot(d, a.zw), dot(d, float2(-a.w, a.z))) / b.xy;
        if (dot(q, q) > 9) continue;
        // una suola: larga davanti, stretta in mezzo, poi il tallone
        const float suola = lerp(0.72, 1.0, smoothstep(-0.25, 0.30, q.x)) + 0.10 * smoothstep(-0.35, -0.65, q.x);
        const float r = uccello ? dita(q) : enorme ? artiglio(q) : length(float2(q.x, q.y / lerp(suola, 1, b.w))), fonda = (uccello ? 0.24 : enorme ? 0.45 : 0.90) * b.y * b.z;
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
static const float3 PRESSATA = float3(0.57, 0.64, 0.76), SMOSSA = float3(0.70, 0.66, 0.62);      // il fondo di un'orma: nella neve, nella sabbia
void lasciaOrme(int2 p, float k, float3 larga, float3 terra, float poca, float3 fondo, inout float3 c, inout float3 t)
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
    c *= lerp(1, fondo, (0.62 + 0.26 * sbriciola) * h.y * k);
    c *= 1 + 0.09 * saturate(1.5 * h.x / S) * sbriciola * k;
    const float3 bordo = inVista(posata(normalize(lerp(float3(0, 0, 1), larga, 0.8)), normalize(float3(-sale.x, sale.y / 2.2, 0.60))));
    t = normalize(lerp(t, bordo, k * saturate(2.5 * (abs(sale.x) + abs(sale.y)) + h.y)));
}
#endif
static const float3 VIVA = float3(0.90, 0.30, 1.20);      // quella dipinta: quanto chiara, quanto contano le gobbe, quanto i colori
// Quanto la neve dipinta dal gioco lascia scoperto: è chiara tutta intorno e senza giallo, un lichene o la sabbia no
float nonDipinta(float3 c, float intorno) { return lerp(1, scoperto(c), smoothstep(0.50, 0.64, intorno) * (1 - smoothstep(0.04, 0.12, c.r - c.b))); }
static const float2 GROSSI[6] = { float2(-11, 0), float2(11, 0), float2(-24, 3), float2(24, -3), float2(4, -11), float2(-4, 11) };

void imbiancaTerra(int2 p, inout float4 f, float alto, float intorno, float2 acqua, float radice, float riparato, float3 g, float3 larga, inout float3 c, inout float3 t, out float ghiaccio)
{
    ghiaccio = 0;                                           // quanto se ne vede: lì faiAcqua ci specchia le cose
    const float quanta = quantaNeve(p), arriva = 1 - alChiuso(p);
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
    float m = quanta * arriva * lerp(1 - smoothstep(0.004, 0.04, f.z), 1, gela) * asciutto(p);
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
    float riva = 0, largo = (5 + 5 * nuvole(s + 613, 40)) * S, solco = 0, piatto = 0, spunta = 0, chiari = 0, chiari2 = 0;
    float3 legno = 0, tinta = 0, tinta2 = 0, attorno = dipinto / 9;
    for (uint r = 0; r < 8; r++)
    {
        int2 q = clamp(p + int2(round(GIRO[r] * (assi ? (r < 4 ? 2.5 : 5.5) * S : largo * float2(1.3, 0.9)))), 0, int2(dim) - 1);
        if (assi) { legno += C[q].rgb / 8; float3 h = C[q].rgb / max(dot(C[q].rgb, 1), 0.06); tinta += h / 8; tinta2 += h * h / 8; piatto += G[q].y > 0.5 || abs(G[q].z + 1) < 0.4 ? 0.125 : 0; }
        else { float z = G[q].z, l = dot(C[q].rgb, 1.0 / 3); riva += z < 1.5 ? saturate(9 * z) / 8 : 0; attorno += C[q].rgb / 9; chiari += l / 8; chiari2 += l * l / 8; }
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
    // Un muretto di lastre, una frana di sassi dipinti nel prato: per un rombo così piccolo il rilievo è quasi piatto, ma la roccia si riconosce:
    // è grigia, e da un punto all'altro cambia tanto. Ci si posa come sugli stessi sassi quando sono un oggetto (imbiancaCosa), che spesso li
    // continua: sulle cime chiare, non nelle fessure né sulle facce in ombra
    const float3 misto = 0.25 * dipinto + 0.75 * attorno;
    const float acceso = max(misto.r, max(misto.g, misto.b)), grigio = 1 - smoothstep(0.40, 0.58, (acceso - min(misto.r, min(misto.g, misto.b))) / max(acceso, 0.03));
    float sasso = assi ? 0 : grigio * smoothstep(0.26, 0.42, sqrt(max(chiari2 - chiari * chiari, 0)) / (chiari + 0.04)) * (1 - saturate(4 * innevato)) * (1 - chiusa);
    [branch] if (sasso > 0)
    {
        // Le foglie di un sottobosco, una ghiaia sono grigie e mosse anche loro, ma minute: sotto la neve erano una grana di puntini. Un sasso è grande
        // come un passo: qui intorno c'è qualcosa di molto più chiaro o più scuro anche visto sfocato
        float grosso = abs(vicino - intorno), nero = vicino;
        for (uint o = 0; o < 6; o++) { const float v = media(A2, (clamp(p + GROSSI[o] * S, 0, dim - 1.0) + 0.5) / dim); grosso = max(grosso, abs(v - intorno)); nero = min(nero, v); }
        // Il vuoto intorno alle isole e una crepa della terra sono neri, e accanto a loro qualsiasi prato pareva un sasso
        sasso *= smoothstep(0.24, 0.38, grosso / (intorno + 0.12)) * smoothstep(0.05, 0.11, nero);
    }
    if (sasso > 0)
        k = lerp(k, min(k, smoothstep(-0.22, 0.10, 0.9 * (vicino - intorno) / (intorno + 0.12) + 0.5 * (chiaro - vicino) / (vicino + 0.12) + 0.3 * (grana - 0.5) + 0.6 * (min(g.z, larga.z) - 0.97))), sasso);
    const float libera = nonDipinta(dipinto, intorno);
    k *= smoothstep(0, 0.85, resta);                        // e lì attorno è un velo, non una coperta
    k *= smoothstep(0.045, 0.085, intorno);                 // dentro un portone, una grotta dipinta: lì non ne arriva
    if (dot(c, 1) < 0.10)                                   // il vuoto intorno alle isole è nero, e nero resta; una crepa no
    {
        int2 a = max(p - int(round(11 * S)), 0), b = min(p + int(round(11 * S)), int2(dim) - 1);
        k *= smoothstep(0.02, 0.10, dot(c + 0.25 * (C[int2(a.x, p.y)].rgb + C[int2(b.x, p.y)].rgb + C[int2(p.x, a.y)].rgb + C[int2(p.x, b.y)].rgb), 1));
    }
    k *= 1 - saturate(abs(f.w));                            // il fumo, una scia, il sangue di chi si muove: la neve sta sotto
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
    lasciaOrme(p, k, larga, terra, 1 - smoothstep(0.30, 0.75, quanta), PRESSATA, c, t);
#endif
    f.z *= 1 - max(k, gela);                                // sotto la neve, e dov'è ghiaccio, non c'è più acqua che luccica e fa le onde
}

#ifndef BANCO
// Quanto è grossa una creatura in quel punto, in righe di terra. Della sua figura si vede solo il davanti: un corpo però è tondo, e dietro è profondo quanto
// il punto dista dall'orlo. Una persona resta com'è (14 S), un drago arriva a cento e più: se no il sole gli passa attraverso e l'ombra è a brandelli
float grossa(int2 p)
{
    const float riga = p.y + G[p].x;
    float orlo1 = 110 * S;
    [loop] for (uint i = 0; i < 8; i++)
        [loop] for (float d = 13 * S; d < orlo1; d *= 1.45)
        {
            const int2 q = p + int2(round(GIRO[i] * d));
            const float4 f = G[q];
            if (!pieno(C[q].a) || f.z < 2.2 || f.z > 2.5 || abs(q.y + f.x - riga) > 24 * S + 1.6 * d) { orlo1 = d; break; }
        }
    return max(1.35 * orlo1, 14 * S);
}
#endif

// La terra disegnata insieme a una roccia, o ai piedi di una casa, è terra: il suo rilievo guarda in su, e così tutto quello che ha sotto, fino alla riga su
// cui sta (il piano di un gradino o di un piedistallo ha sotto la sua faccia davanti). Presa per roccia, l'ombra di quella accanto la saltava, e restava
// chiara, coi bordi a denti, come ritagliata (31/12/2026)
float inSu(float2 n) { return n.y * SU_Y + sqrt(saturate(1 - dot(n, n))) * SU_Z; }
bool suolo(int2 p, float4 g)
{
    const float3 n = Nt[p].xyz;                             // n.z: ne ha, e lo dice render/feet.inc (ff.hlsl, foot)
    float r = inSu(n.xy);
    if (g.z < 2.5 || g.y < 0 || g.x > 90 * S || r < 0.75 || n.z > -0.47 || n.z < -0.95) return false;
    const int2 fine = int2(dim) - 1;
    [loop] for (uint i = 4; i < 8; i++)
    {
        const int2 q = clamp(p + int2(round(GIRO[i] * float2(4.5, 3) * S)), 0, fine);
        r += G[q].z > 2.5 ? inSu(Nt[q].xy) : 1;
    }
    if (r < 5 * 0.84) return false;
    [loop] for (uint k = 1; k <= 8; k++)
    {
        const int2 q = clamp(p + int2((k & 1 ? 2 : -2) * S, round((g.x + 2 * S) * k / 8)), 0, fine);
        const float4 v = G[q];
        if (v.z > 2.5 && q.y + v.x < p.y + g.x + 12 * S && inSu(Nt[q].xy) < 0.70) return false;      // più in giù c'è un altro pezzo, che gli sta davanti
    }
    return true;
}

void faiPrepara(uint3 id)      // A0 = la riga di terra delle case, A1 = la luminosità larga del terreno, A2 = quella a 1/4, A3 = i dintorni
{
    int2 p = id.xy + rett.xy, m = int2(dim) - 1;
    if (any(p >= int2(rett.zw))) return;
    float4 forma = G[p];
#ifndef BANCO
    float resta = 1;
    [branch] if (apre(forma))
    {
        if (!sfondo) resta = 1 - traspare(p);
        forma.y -= sign(forma.y) * 4096;
    }
#endif
    float3 c = C[p].rgb, f = forma.xyz;
    float2 n = Nt[p].xy;
    // Fuori dall'immagine basta quello che serve alle ombre e ai bagliori: dov'è ogni cosa, e quanto è chiaro il posto
    const bool lontano = any(p < finestra.xy - 16) || any(p >= finestra.zw + 16);
    if (f.z > 1.5)
    {
        const bool vivo = f.z > 2.2 && f.z < 2.5;
        if (vivo) f.y = 14 * S;                             // un personaggio: lì sta scritto di quanto si è mosso (andato)
        float stanza = f.y < 0 ? f.z < 1.97 ? -1.25 : -1 : 0;     // -1.25: un muro della stanza (stessoMuro)
        [branch] if (vivo && Nt[p].z < -0.5 && !lontano && inStanza(float2(p.x, p.y + f.x))) stanza = -1;
        const bool interno = parete(float4(f, 0));
        f.y = abs(f.y);
        [branch] if (interno && !sfondo)
        {
            // Dei quattro punti qui intorno, quelli del suo muro
            const float2 k = (p + 0.5) / 8 - 0.5, u = frac(k);
            float2 r = float2(f.x, 1) * 0.01;
            for (uint i = 0; i < 4; i++)
            {
                const int2 d = int2(i & 1, i >> 1);
                const float2 c = Muri[int2(floor(k)) + d].xy;
                const float liscia = c.x / max(c.y, 0.01) - p.y;
                r += float2(liscia, 1) * c.y * abs(1 - d.x - u.x) * abs(1 - d.y - u.y) * (1 - smoothstep(32, 64, abs(liscia - f.x) / S));
            }
            f.x = r.x / r.y;
        }
        else if (f.z > 2.5 && !sfondo)
        {
            float2 k = A0.SampleLevel(fermo, (p + 0.5) / dim, 0).xy;
            if (k.y > 0.01) f.x = k.x / k.y - p.y;
        }
        // L'acqua che cade (WorldLight::kFalls) è fatta di pezzi, ognuno con la sua riga di terra: con quelle, l'ombra al piede e l'ombra della parete
        // accanto cambiavano da un pezzo all'altro, e la schiuma sembrava di lastre. Prende la luce come l'acqua in cui finisce: tutta poco sopra
        // la terra, guarda in su, e non fa ombra (l'aveva sulla sua stessa schiuma)
        float3 N = float3(n, sqrt(saturate(1 - dot(n, n))));
        if (f.z > 2.0905 && f.z < 2.0928)       // 2.0918 a mezza precisione; un lume, 2.0957, la scheda lo arrotonda in giù a 2.09375
        {
            const float schiuma = smoothstep(0.40, 0.85, min(c.r, min(c.g, c.b)));
            f.xy = float2(24 * S, 0.5);
            N = normalize(SU + float3(0.5 * n * (1 - schiuma), 0));
            // un foglio bianco no: è schiuma, più chiara e più scura a chiazze che scendono
            const float2 s = posto(p) - float2(0, tempo * 34);
            c *= 1 - schiuma * (0.10 + 0.16 * saturate(0.6 * nuvole(s, 46) + 0.4 * nuvole(s + float2(371, 113), 17)));
        }
        [branch] if (manto > 0 && !lontano)
        {
            [branch] if (f.z < 2.1 || f.z > 2.5) imbiancaCosa(p, forma, f.x, c, N);
            else if (stanza > -0.5) spolvera(p, G[p], N, c);
        }
#ifndef BANCO
        // Fumo e polvere davanti a una cosa dritta stanno per aria: prendono la luce come sopra la terra che c'è intorno, non come la cosa. Un cactus, dietro alla
        // polvere, era una sagoma liscia più chiara di lei. (0.15: un disegno che si muove da sé, Luce::kStirs; di un personaggio quel numero dice altro)
        if (!vivo) N = normalize(lerp(N, SU, saturate((forma.w - 0.15) / 0.85)));
        [branch] if (resta < 0.999)
        {
            // Quello che c'è dietro, con la sua neve o la sua acqua (Dietro). Quando è asciutto è già nel colore che si vede
            float4 sotto = float4(C[p].rgb, 0);
            [branch] if ((quanti.w & 256u) != 0 && all(p >= finestra.xy) && all(p < finestra.zw)) sotto = A4[p - finestra.xy];
            // Il suo rilievo svanisce con lui; quanto c'è di ghiaccio o di pozza lì dietro lo dice la z, e che si apre l'alfa (faiAcqua)
            if (stanza > -0.5) stanza = (sotto.a > 0 && sotto.a < 0.25 ? sotto.a : sotto.a < 0 && sotto.a > -0.45 ? 0.5 - sotto.a : 0) * (1 - resta);
            prepara(p, float4(lerp(sotto.rgb, c, resta), 254 / 255.0), float4(normalize(lerp(SU, N, resta)), f.z > 2.5 && Nt[p].z > 0 ? Nt[p].z * resta : -daSe(forma.w)),
                float4(max(f.x, 0), f.y, stanza, f.z > 2.5 ? f.z - 2 : f.z > 2.1 ? 0.3 + 2 * (f.z - 2.25) : f.z > 2.087 && f.z < 2.089 ? 0.1 : 0));
            return;
        }
#endif
        [branch] if (suolo(p, forma))
        {
            prepara(p, float4(c, 0), float4(N, -daSe(forma.w)), float4(0, 4 * S, 0, 0));
            return;
        }
        prepara(p, float4(c, 1), float4(N, f.z > 2.5 && Nt[p].z > 0 ? Nt[p].z : -daSe(forma.w)), float4(max(f.x, 0), f.y, stanza, f.z > 2.5 ? f.z - 2 : f.z > 2.1 ? 0.3 + 2 * (f.z - 2.25) : f.z > 2.087 && f.z < 2.089 ? 0.1 : 0));
#ifndef BANCO
        [branch] if (!sfondo && vivo && ((p.x | p.y) & 1) == 0)
        {
            const float altro = min(0.5 * (grossa(p) - 14 * S), 290 * S);       // sta tutto dietro a quello che si vede (dietro)
            // I primi numeri dopo l'1 dicono altro (mezza: un muro, chi sta in una stanza, un gradone). Quanto è grossa una persona, 1.00296, cadeva su quello
            // della stanza, e fuori nessuno faceva più ombra, né al sole né ai lampioni: solo chi è grosso, come un cavallo (30/12/2026)
            // Chi sta fuori si riconosce da 7/1024 in su (vivo): è da lì che conta quanto è grosso (1/1/2027)
            const float grosso = altro / (600 * S);
            // Chi sta davvero in una casa aperta, invece, si guarda dal pavimento che ha intorno: a casa chiusa non lo si vede, e fuori non fa ombra
            bool sua = stanza < -0.5;
            [branch] if (!sua && (quanti.w & 512u) != 0) sua = inStanza(float2(p.x, p.y + f.x));
            UM[p / 2] = float4(max(f.x, 0) * 0.5, max(f.x, 0) * 0.5, (f.y + altro) * 0.5, grosso > 6.0 / 1024 ? 1 + VIVO + grosso : sua ? 1 + 3.0 / 1024 : 1 + VIVO);
        }
#endif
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
    d *= 1 - saturate(1.35 * f.z);      // l'acqua è piana: i riflessi dipinti e il fondo che si vede sotto non sono gobbe
    float4 qui = morbida(A3, (p + 0.5) / dim);
    float3 g = float3(0, 0, 1), larga = g;
    if (f.z > -0.5 && f.z < 0.2) { g = formaDi(Nt[p]); larga = formaDi(qui / max(qui.w, 0.05)); }
    // il dipinto ha già le sue ombre: la luce segue la forma a metà, se no sono scure due volte
    float3 r = normalize(float3(-d.x, d.y, 1)), t = inVista(posata(normalize(lerp(float3(0, 0, 1), larga, FORMA)), float3(r.xy, 1)));
    if (q.x > 0.004)
        t = normalize(lerp(t, normalize(float3(q.zw + r.xy * 0.85, sqrt(saturate(1 - dot(q.zw, q.zw))))), q.x));
#ifndef BANCO
    // La riva: la terra che l'acqua ha appena lasciato, e quella che si vede sotto un velo d'acqua, è bagnata: più scura e più liscia
    [branch] if (f.z > -0.5 && f.z < 0.5 && q.x < 0.33 && A1.SampleLevel(fermo, (p + 0.5) / dim, 0).z > 0.002)
    {
        float umida = 0;
        for (uint i = 0; i < 8; i++)
            umida += A2.SampleLevel(fermo, (p + 0.5 + GIRO[i] * float2(13, 6.5) * MEZZO) / dim, 0).z + A2.SampleLevel(fermo, (p + 0.5 + GIRO[i].yx * float2(31, 15.5) * MEZZO) / dim, 0).z;
        const float2 acqua = A1.SampleLevel(fermo, (p + 0.5) / dim, 0).zw;
        umida = saturate(1 + acqua.y / acqua.x) * smoothstep(0.03, 0.50, umida / 16) * (1 - 3 * q.x) * (1 - smoothstep(0.03, 0.30, f.z)) * (1 - saturate(3 * f.y));     // sotto l'acqua bassa la sabbia resta chiara; le ninfee non sono riva
        const float bianca = smoothstep(0.52, 0.76, min(c.r, min(c.g, c.b))) * smoothstep(-0.16, -0.06, c.b - c.r);       // la neve e il ghiaccio, bagnati, si scuriscono appena; la sabbia chiara, che è calda, no
        c = lerp(c, max(lerp(dot(c, float3(0.30, 0.58, 0.12)), c, 1.10 - 0.20 * bianca), 0) * lerp(float3(0.78, 0.79, 0.81), float3(0.92, 0.94, 0.96), bianca), umida);
        t = normalize(lerp(t, SU, 0.45 * umida));
    }
#endif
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
        if (pozza > 0) pozza *= 1 - alChiuso(p);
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
        float neve = saturate(8 * innevato) * smoothstep(0.38, 0.52, intorno) * smoothstep(0.20, 0.40, basso) * (1 - smoothstep(0.10, 0.20, suo.r - suo.b)) * (1 - saturate(3 * q.x)) * (1 - saturate(abs(forma.w)));
        neve = lerp(neve, min(neve, 1 - nonDipinta(suo, intorno)), saturate(3 * quantaNeve(p)));       // dove c'è la nostra ci pensa lei
        // Al sole sarebbe un foglio bianco: un po' più scura, con le sue ombre azzurre e le sue gobbe
        const float chiaro = dot(c, 1.0 / 3), piana = media(A2, (p + 0.5) / dim);
        c = lerp(c, max(chiaro * VIVA.x + VIVA.y * clamp(chiaro - piana, -0.25, 0.12) + VIVA.z * (c - chiaro), 0), neve);
        // Le orme si vedono anche lì, pure quando della nostra non ce n'è
        lasciaOrme(p, 0.92 * neve, larga, c, 0, PRESSATA, c, t);
    }
    // Anche nella sabbia: quale terreno lo è lo sa la mappa (render/footprints.cpp)
    [branch] if (onde.w > 0.01 && f.z > -0.5 && f.z < 0.05 && f.y < 0.2)
        lasciaOrme(p, onde.w * (1 - saturate(3 * quantaNeve(p))) * (1 - saturate(3 * q.x)) * (1 - saturate(abs(forma.w))), larga, c, 0, SMOSSA, c, t);
#endif
    prepara(p, float4(c, q.x * 0.9804), float4(t, -daSe(forma.w)),
        q.x > 0.004 ? float4(q.x * max(q.y, 0), q.y, saturate(f.z), 0) : float4(0, 4 * S, saturate(f.z), f.z < -1.5 ? -2 : f.z < -0.5 ? -1 : ghiaccio > 0 ? -0.4 * ghiaccio : 0.2 * pozza));
}
[numthreads(8, 8, 1)] void Prepara(uint3 id : SV_DispatchThreadID) { faiPrepara(id); }
[numthreads(8, 8, 1)] void PreparaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiPrepara(id); }
#ifndef BANCO
// Dove un disegno si apre: Nt e G sono quello che c'era prima che lui ci passasse sopra (Luce::behind), e ne viene il colore, a: ghiaccio o pozza.
// Solo con la neve o l'acqua: si posano su quello che c'è dietro, un selciato o il tetto di un'altra casa, e non su quello che gli sta davanti
[numthreads(8, 8, 1)] void Dietro(uint3 id : SV_DispatchThreadID) { sfondo = true; faiPrepara(id); }
[numthreads(8, 8, 1)] void DietroL(uint3 id : SV_DispatchThreadID) { leggera = true; sfondo = true; faiPrepara(id); }
#endif
[numthreads(8, 8, 1)] void PreparaA(uint3 id : SV_DispatchThreadID) { asciutto(); faiPrepara(id); }
[numthreads(8, 8, 1)] void PreparaLA(uint3 id : SV_DispatchThreadID) { leggera = true; asciutto(); faiPrepara(id); }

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
    return pieno(a) ? float4((riga + g.x) * 0.5, g.x * 0.5, g.y * 0.5, g.w > 0.75 ? 1 + g.w : g.z < -1.1 ? 1 + 1.0 / 1024 : g.z < -0.5 ? 1 + 3.0 / 1024 : g.w > 0.05 && g.w < 0.2 ? 1 + 5.0 / 1024 : 1)
                    : float4((riga + (a > 0 ? g.y : 0)) * 0.5, g.x * 0.5, 0, g.w < -1.5 ? -2 : g.w < -0.5 ? -1 : min(oggetto(a), 0.99));
}
#ifdef BANCO                            // nel motore la scrive Prepara
[numthreads(8,8,1)] void Geometria(uint3 id : SV_DispatchThreadID)
{
    uint2 p = min(id.xy * 2, dim - 1);
    if (any(id.xy >= (dim + 1) / 2)) return;
    U0[id.xy] = mezza(G[p], C[p].a, p.y);
}
#endif
// Com'è un punto a metà misura (mezza): che riga di terra ha, quanto sta alto, quanto è spesso, che cos'è. La riga sta scritta contando dalla sua: contando
// dal bordo del mondo disegnato, oltre la millesima un numero a 16 bit si arrotonda il doppio, e andando in su o in giù le ombre in fondo a uno schermo
// alto facevano un salto quando le cose passavano di lì (27/12/2026)
// Quando l'eroe è in una casa il gioco non ne disegna la facciata e il tetto. Stanno ancora lì, però, e a chi sta fuori fanno la stessa ombra: entrando,
// quella della casa spariva dal prato tutta insieme (29/12/2026). Il motore ne disegna la forma, solo per la luce (render/world_statics.cpp, hidden), e Chiusa
// ne fa la geometria a metà misura come sarebbe con la casa chiusa: A3 dei passi delle ombre. chiusa: è quella che si guarda
#ifdef BANCO
float4 aMeta(int2 q) { return A0[q]; }
#else
static bool chiusa = false;
float4 aMeta(int2 q)
{
    float4 c;
    [branch] if (chiusa) c = A3[q];
    else c = A0[q];
    c.x += q.y;
    return c;
}
#endif
// da dove parte un raggio: alla base di un albero dal terreno vero, non dal tronco
float2 partenza(float4 g, float riga) { return g.w > 0 && g.w < 1 ? float2(riga, 0) : g.xy; }

// di quanto il centro dello spessore di un pezzo di casa, o di una creatura grossa, sta dietro alla sua linea di terra (metà misura)
float dietro(float4 c) { return c.w >= 2 ? (c.w - 2) * 300 * S : max(c.w - 1 - VIVO, 0) * 300 * S; }
bool vivo(float4 c) { return c.w > 1 + 0.9 * VIVO && c.w < 1.75; }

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
    c = aMeta(q);
    // Su di sé, e su chi le sta accanto, una creatura fa ombra solo con quello che si vede di lei
    const float indietro = dietro(c), meno = c.w < 1.5 && da.w >= 1 ? indietro : 0;
    if (c.w < 1 || abs(c.x - indietro + meno - t) >= c.z - meno || (c.w > 1.5 && (da.w > 1.5 || da.w < -0.5))) return 0;
    if (abs(c.x - da.x) > 7 * MEZZO) return COMPARSO(q);
    return da.w >= 1 ? (da.y < 2 * MEZZO ? 1 : 0) : 1 - max(da.w, 0);
}

// Quello che si vede solo a casa aperta (mezza: le pareti di dentro, i mobili, chi ci sta) non fa ombra a chi sta fuori: a casa chiusa lì c'era la facciata,
// ed entrando ne nascevano sulla neve e sul prato dove un momento prima non ce n'erano (29/12/2026)
bool interno(float4 c) { return c.w > 1.0005 && c.w < 1.0035; }
bool fuori(float4 g) { return g.w > -1.5 && !interno(g); }                   // -2: il pavimento di una stanza; -1: un cortile, un ponte
bool nonLoVede(float4 da, float4 c) { return interno(c) && fuori(da); }
#ifdef BANCO
#define guardaChiusa(g, x, riga)
#else
// Per chi sta fuori le case sono tutte chiuse. In una tenda si sta dentro, anche se per pavimento ha la terra del mondo. x, riga: dove posa (metà misura)
void guardaChiusa(float4 g, float x, float riga)
{
    chiusa = (quanti.w & 512u) != 0 && fuori(g);
    [branch] if (chiusa && tetti.w > 0) chiusa = sottoTetto(2 * float2(x, riga), tetti.w) < 0.5;
}
#endif

#ifndef BANCO
// Il mondo a metà misura come sarebbe con la casa chiusa: i pezzi nascosti stanno davanti alle stanze e alla terra, e dietro a chi sta più avanti di loro; di
// quello che c'è solo a casa aperta non resta niente. A0: i pezzi nascosti; A1: la riga di terra delle case (CaseChiuse); A2: metà misura
[numthreads(8, 8, 1)] void Chiusa(uint3 id : SV_DispatchThreadID)
{
    const int2 q = id.xy + rett.xy;
    if (any(q >= int2(rett.zw))) return;
    float4 n = A0[q], c = A2[q];                        // la riga contando da qui, come la scrive Prepara
    if (nascosto(n, G[min(2 * q, int2(dim) - 1)], interno(c)))
        c = n.z > 1.5 ? mezza(float4(n.x, abs(n.y), 0, n.z > 2.5 ? n.z - 2 : 0), 1, 0) : float4(0, 0, 0, n.z < -0.5 ? -1 : 0);
    else if (interno(c)) c = 0;
    if (c.w >= 2)
    {
        const float2 k = A1.SampleLevel(fermo, (2 * q + 0.5) / dim, 0).xy;
        if (k.y > 0.01) c.xy = max(0.5 * (k.x / k.y - 2 * q.y), 0);
    }
    U0[q] = c;
}
#endif

// Un gradone di roccia (WorldLight::kStep) è dipinto coi sassi della terra che ha sopra, e il suo rilievo guarda in su come lei. Di notte, a camminarci sopra,
// il lume dell'eroe passava attraverso la parete a righe, una per ogni tratto della sua riga di terra; e fra un pezzo e l'altro restavano strisce nere
// (29/12/2026). Da dietro non gli arriva niente, e uno non fa ombra all'altro. Quanto sta dietro la fiamma: la riga corre in diagonale, continuata verso di
// lei. da, x: chi prende la luce (metà misura); q: il suo pixel
bool gradone(float4 c) { return c.w > 1.0042 && c.w < 1.0055; }
#define ROCCIA (260 * MEZZO)     // e dietro la parete, per la terra che ha sotto, è tutta roccia: i suoi pezzi si incastrano a denti, e di lì passava
float alleSpalle(int2 q, float4 da, float x, float4 l)
{
    const float4 a = aMeta(q - int2(24, 0)), b = aMeta(q + int2(24, 0));
    const float pende = gradone(a) && gradone(b) ? clamp((b.x - a.x) / 48, -1, 1) : 0;
    float piede = da.x;                                     // nel dente di un incastro la riga è il taglio del dente: quella vera ce l'ha il pezzo che ha sopra o sotto
    [loop] for (int k = -3; k < 4; k++)
    {
        const float4 v = aMeta(q + int2(0, int(k * 22 * MEZZO)));
        if (gradone(v) && v.x > piede && v.x - da.x < 110 * MEZZO) piede = v.x;
    }
    return smoothstep(16, 64, (piede + pende * clamp(l.x - x, -120 * MEZZO, 120 * MEZZO) - l.y) / MEZZO);
}

// Un muro di una stanza è fatto di strisce, ognuna con la sua riga di terra: dove una finisce un poco più avanti della vicina le faceva ombra, e la luce
// si fermava lungo la giuntura (29/12/2026). Chi ha un muro fra sé e la fiamma sta dietro alla sua riga, continuata fin lì: di poco, è lo stesso muro
// (0: niente ombra); di molto, è un'altra stanza (1). c: il muro, letto in q; da: chi prende la luce, in x
float stessoMuro(int2 q, float4 c, float4 da, float x)
{
    const bool muro = c.w > 1 && c.w < 1.002, suo = da.w > 1 && da.w < 1.002;
    if (da.w < 1 || !(muro || (suo && c.w > 1.5))) return 1;
    const float a = (c.x - aMeta(q - int2(6, 0)).x) / 6, b = (aMeta(q + int2(6, 0)).x - c.x) / 6;
    return smoothstep(20, 44, (c.x + clamp(abs(a) < abs(b) ? a : b, -1.2, 1.2) * (x - q.x) - da.x) / MEZZO);
}

// ------------------------------------------------------------------------------------------------ dove un raggio può trovare qualcosa
// Quasi tutti i passi di un raggio cadono nel vuoto. A metà misura, di ogni quadretto di 8 pixel (e di 16, 32 e 64) si tiene fra quali profondità sta
// quello che fa ombra: x e y le cose, z e w le case. Otto pixel per otto guardano insieme quali tratti del raggio possono incontrarne, e gli altri li
// saltano tutti: l'ombra è la stessa. I quattro disegni stanno in uno: il primo in alto, gli altri in fila sotto
static const float4 NESSUNO = float4(1e9, -1e9, 1e9, -1e9);
float4 insieme(float4 a, float4 b) { return float4(min(a.x, b.x), max(a.y, b.y), min(a.z, b.z), max(a.w, b.w)); }
int2 quadretti(int2 d2, uint l) { return (d2 + int(8u << l) - 1) >> (3 + l); }
int2 dovSta(int2 d2, uint l) { return l == 0 ? int2(0, 0) : int2((l > 1 ? quadretti(d2, 1).x : 0) + (l > 2 ? quadretti(d2, 2).x : 0), quadretti(d2, 0).y); }
#ifdef BANCO
#define incontra(d2, da, a, t, conta) true
#else
groupshared float4 fasce8[64];
groupshared float2 alti8[64];           // per l'acqua (Specchi): a che altezza da terra sta tutto quello che è pieno, col suo spessore
float2 alti(float2 a, float2 b) { return float2(min(a.x, b.x), max(a.y, b.y)); }
[numthreads(8, 8, 1)] void Fasce(uint3 id : SV_DispatchThreadID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex)      // A0 = metà misura; rett in quadretti di 8, da un multiplo di 8
{
    int2 d2; A0.GetDimensions(d2.x, d2.y);
    const int2 q = id.xy + rett.xy;
    float4 f = NESSUNO;
    float2 h = NESSUNO.xy;
    for (uint i = 0; i < 64; i++)
    {
        const float4 c = aMeta(q * 8 + int2(i & 7, i >> 3));
        if (c.w < 1) continue;
        h = alti(h, 2 * (c.y + float2(-c.z - dietro(c), c.z)));
        if (c.z <= 0) continue;
        const float2 suo = c.x - dietro(c) + float2(gradone(c) ? -ROCCIA : -c.z, c.z);
        f = insieme(f, c.w > 1.5 ? float4(1e9, -1e9, suo) : float4(suo, 1e9, -1e9));
    }
    [branch] if ((quanti.w & 512u) != 0)                // e quello che fa ombra solo a chi sta fuori
    {
        chiusa = true;
        for (uint i = 0; i < 64; i++)
        {
            const float4 c = aMeta(q * 8 + int2(i & 7, i >> 3));
            if (c.w < 1 || c.z <= 0) continue;
            const float2 suo = c.x - dietro(c) + float2(gradone(c) ? -ROCCIA : -c.z, c.z);
            f = insieme(f, c.w > 1.5 ? float4(1e9, -1e9, suo) : float4(suo, 1e9, -1e9));
        }
    }
    fasce8[n] = f;
    alti8[n] = h;
    if (all(q < quadretti(d2, 0))) { U0[q] = f; UM[q] = float4(clamp(h, -30000, 30000), 0, 0); }
    GroupMemoryBarrierWithGroupSync();
    for (uint l = 1; l < 4; l++)
    {
        const int2 z = ((q - int2(qui.xy)) >> l) + int2(qui.xy);
        if (any(qui.xy >= (8u >> l)) || any(z >= quadretti(d2, l))) break;
        float4 g = NESSUNO;
        h = NESSUNO.xy;
        for (uint k = 0; k < (1u << (2 * l)); k++)
        {
            const uint m = ((qui.y << l) + (k >> l)) * 8 + (qui.x << l) + (k & ((1u << l) - 1));
            g = insieme(g, fasce8[m]);
            h = alti(h, alti8[m]);
        }
        U0[dovSta(d2, l) + z] = g;
        UM[dovSta(d2, l) + z] = float4(clamp(h, -30000, 30000), 0, 0);
    }
}
// C'è qualcosa che fa ombra fra i pixel da e a (metà misura), fra le profondità t? conta: anche le case. A1: Fasce
bool incontra(int2 d2, float2 da, float2 a, float2 t, bool conta)
{
    const float lato = max(a.x - da.x, a.y - da.y);
    const uint l = lato > 32 ? 3 : lato > 16 ? 2 : lato > 8 ? 1 : 0;
    const int2 c0 = max(int2(floor(da)) >> (3 + l), 0), c1 = min(int2(floor(a)) >> (3 + l), quadretti(d2, l) - 1), qui = dovSta(d2, l);
    [loop] for (int y = c0.y; y <= c1.y; y++)
        [loop] for (int x = c0.x; x <= c1.x; x++)
        {
            const float4 f = A1[qui + int2(x, y)];
            if ((f.x < t.y && f.y > t.x) || (conta && f.z < t.y && f.w > t.x)) return true;
        }
    return false;
}
#endif
// quello che gli otto pixel per otto sanno insieme: fra quali righe di terra stanno, se su qualcuno conta l'ombra delle case, i tratti da guardare
groupshared int terraMin, terraMax;
groupshared uint conCase, tratti[4];
#ifndef BANCO
// Gli alberi. Un albero è un foglio di carta, e il sole, che viene di lato, lo prende di taglio: la sua ombra sarebbe una riga. Il gioco però ne ha la
// sagoma, che stende per terra sempre dallo stesso verso (render/world_statics.cpp). Qui gira col sole: si guarda dove il raggio passa accanto al
// tronco, a che altezza e di quanto più in là, e lì si cerca nella sagoma, come se l'albero si voltasse sempre verso il sole
static const uint CHIOME = 128;                         // quante può averne un quadretto
static const float SNELLA = 1.0;                        // quanto è alta una sagoma, vista di qui, per la sua larghezza
float vicina(float mezza) { return min(45 * MEZZO, 0.4 * mezza + 4 * MEZZO); }      // di quanto la riga di terra del disegno può non essere quella della sagoma
groupshared float4 chiomeQui[CHIOME];
groupshared uint quanteChiome;
#endif
void azzera(uint n)
{
    if (n == 0) { terraMin = 1 << 30; terraMax = -(1 << 30); conCase = 0; tratti[0] = tratti[1] = tratti[2] = tratti[3] = 0; }
    GroupMemoryBarrierWithGroupSync();
}
void segnaTerra(float2 da, float tipo)
{
    InterlockedMin(terraMin, int(floor(da.x)));
    InterlockedMax(terraMax, int(ceil(da.x)));
    if (!(tipo > 1.5 || tipo < -0.5)) InterlockedOr(conCase, 1);
}
float2 fra(float2 a, float2 b) { const float4 p = float4(a.xx * b, a.yy * b); return float2(min(min(p.x, p.y), min(p.z, p.w)), max(max(p.x, p.y), max(p.z, p.w))); }    // il prodotto di due intervalli

#ifndef BANCO
// le chiome che possono arrivare agli otto pixel per otto: terra e alto sono i loro intervalli
void cercaChiome(uint n, float2 angolo, float2 verso1, float su)
{
    for (uint i = n; i < min(chiome.y, 2048u) && terraMin <= terraMax; i += 64)
    {
        const float4 a = 0.5 * Anello[chiome.x + i];    // metà misura
        const float2 x = float2(angolo.x, angolo.x + 8) - a.x, y = 2 * (float2(terraMin, terraMax) - a.y);
        const float2 q = fra(-verso1.xx, x) + fra(-verso1.yy, y), lato = fra(verso1.yy, x) + fra(-verso1.xx, y);
        // Anche dove arriva solo il suo disegno: un quadretto che non sapesse di lei le farebbe fare l'ombra che haSagoma le toglie, e quello accanto no
        const float in_ = 1.2 * a.z + 2 * vicina(a.z), largo = 1.3 * a.z + 2 * vicina(a.z) + 0.1 * q.y;
        if (q.y < -in_ || lato.x > largo || lato.y < -largo || su * max(q.x - in_, 0) * SU_Y > 2.6 * SNELLA * a.z) continue;
        if (q.x - in_ > max(asfloat(chiome.z), 420 * uscita.z)) continue;       // fin lì arriva la sua ombra, o quella del disegno che haSagoma toglie
        uint posto1;
        InterlockedAdd(quanteChiome, 1, posto1);
        if (posto1 < CHIOME) chiomeQui[posto1] = a;
    }
}
// quanto fermano il raggio che parte da qui
float ombraChiome(float2 p, float2 da, float4 g, float2 u, float su)
{
    float passa = 1;
    for (uint k = 0; k < min(quanteChiome, CHIOME); k++)
    {
        const float4 a = chiomeQui[k];                  // metà misura
        const float2 v = float2(p.x - a.x, 2 * (da.x - a.y));
        if (g.w >= 1 && g.w <= 1.5 && abs(v.y) < 90 * MEZZO && abs(v.x) < 1.2 * a.z) continue;      // l'albero stesso: su di sé l'ombra ce l'ha dipinta
        const float q = -dot(v, u);
        const float2 s = float2((v.x * u.y - v.y * u.x) / (2 * a.z) + 0.5, 1 - (da.y + su * q * SU_Y) / (2 * a.z * SNELLA));
        if (q < 0 || any(s < 0) || any(s > 1)) continue;
        const uint c = uint(2 * a.w + 0.5);
        const float l = clamp(floor(log2(128 / a.z)), 0, 2), orlo = 0.5 * exp2(l) / 128;      // più piccola è disegnata, meno fine la si legge
        const float2 uv = (float2(c & 15, c >> 4) + clamp(s, orlo, 1 - orlo)) / float2(16, 4);
        const float presente = 1 - saturate(frac(2 * a.w) / 0.49);       // un albero ai confini di ciò che il gioco ha in memoria viene e va piano (far_tiles.h)
        passa *= 1 - presente * A2.SampleLevel(fermo, uv, l).x * (1 - smoothstep(0.8, 1, q / asfloat(chiome.z)));
    }
    return 1 - passa;
}
// Chi ha la sua sagoma l'ombra la fa con quella: a cercarla nel disegno, che è piatto, veniva una chiazza senza forma (26/12/2026). In basso no: lì
// ci sono anche i cespugli ai piedi del tronco. E nemmeno più in alto di lui: è un altro, un cactus grande dietro a uno piccolo. Chi è piccolo non la
// toglie a nessuno: a quello grande restava l'ombra della cima, staccata (27/12/2026)
bool haSagoma(float x, float alto, float riga)
{
    for (uint k = 0; k < min(quanteChiome, CHIOME); k++)
    {
        const float4 a = chiomeQui[k];                  // metà misura
        if (a.z > 40 * MEZZO && alto > 0.5 * a.z && alto < 2.3 * SNELLA * a.z && abs(x - a.x) < 1.2 * a.z && abs(riga - a.y) < vicina(a.z)) return true;
    }
    return false;
}
#endif

// ------------------------------------------------------------------------------------------------ ombre del sole e della luna
#ifndef BANCO
// L'ombra dei personaggi sulla terra non si cerca nell'immagine, dove di loro si vede solo il davanti e ne veniva una macchia: il motore li disegna una volta
// in più, stesi sulla terra su cui stanno (device.cpp, drawShades; ff.hlsl, psShade), e l'ombra è la loro sagoma vera, con le gambe, le armi, le ali. r, g, b: quanto
// sole toglie quello che sta ai piedi, alle gambe, più su; a: chi sta dritto sopra, e quanto vicino. Il sole non è un punto: più una parte è alta più la sua ombra
// è morbida, e così ai piedi è netta e verso la testa si perde (1/1/2027)
// Dove ce n'è: un quadretto ogni sedici pixel interi, così la sfumatura salta gli altri, che sono quasi tutti. A0: le sagome; una lettura in mezzo a quattro pixel li vede tutti
[numthreads(8, 8, 1)] void TrovaSagome(uint3 id : SV_DispatchThreadID)
{
    const uint2 q = id.xy + rett.xy;
    if (any(q >= rett.zw)) return;
    float4 c = 0;
    [loop] for (uint i = 0; i < 64; i++) c = max(c, A0.SampleLevel(fermo, float2(q * 16 + 2 * uint2(i & 7, i >> 3) + 1) / dim, 0));
    U0[q] = any(c > 0) ? 1 : 0;
}
int portata(float4 larga) { return min(int(ceil(2.3 * max(max(larga.x, larga.y), max(larga.z, larga.w)))), 20); }
groupshared bool sagomeQui;
// par.xy: il verso. A0: prima le sagome, a misura intera, poi metà del lavoro; A1: TrovaSagome
[numthreads(8, 8, 1)] void SfumaSagome(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint g : SV_GroupIndex)
{
    const uint2 qui = id.xy + rett.xy;
    const float4 larga = max(sagome * (par.y > 0 ? 0.5 : 1), 0.5), giu = -0.5 / (larga * larga);     // in giù, sullo schermo, la terra è metà
    const int n = portata(larga);
    if (g == 0)
    {
        // di lato, e poi anche quello che di lato è già arrivato fin lì
        int2 quanti2; A1.GetDimensions(quanti2.x, quanti2.y);
        const int2 primo = gruppo.xy * 8 + rett.xy, oltre = par.y > 0 ? int2(portata(max(sagome, 0.5)), n) : int2(n, 0);
        const int2 da = max((primo - oltre) >> 3, 0), a = min((primo + 7 + oltre) >> 3, quanti2 - 1);
        bool c = false;
        [loop] for (int y = da.y; y <= a.y; y++)
            [loop] for (int x = da.x; x <= a.x; x++) c = c || A1[int2(x, y)].x > 0;
        sagomeQui = c;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(qui >= rett.zw)) return;
    [branch] if (!sagomeQui) { U0[qui] = 0; return; }
    const float2 uv = (qui + 0.5) * 2 / dim, passo = par.xy * 2 / dim;
    float4 tot = 0, pesi = 0;
    [loop] for (int i = -n; i <= n; i++)
    {
        const float4 w = exp(giu * (i * i));
        tot += w * A0.SampleLevel(fermo, uv + i * passo, 0);
        pesi += w;
    }
    U0[qui] = tot / pesi;
}
// Se quel personaggio (il punto, a metà misura, in cui la sua figura tocca terra) è fra quelli disegnati così: dritto sotto di lui c'è qualcosa; su una scheda
// debole, che al sole li disegna una volta sola, l'ombra dei suoi piedi. A4: le sagome intere
bool haLaSua(float2 q)
{
    const float2 uv = (q + 0.5) * 2 / dim, d = 3 / float2(dim);
    const float4 c = A4.SampleLevel(fermo, uv, 0) + A4.SampleLevel(fermo, uv + d, 0) + A4.SampleLevel(fermo, uv - d, 0)
        + A4.SampleLevel(fermo, uv + float2(d.x, -d.y), 0) + A4.SampleLevel(fermo, uv + float2(-d.x, d.y), 0);
    return (leggera ? c.x + c.w : c.w) > 0.01;
}

// ------------------------------------------------------------------------------------------------ la luce addosso ai personaggi
// Di un pixel di un personaggio si sa tutto: quanto sta sopra la sua terra (G.x) e dove quella sta, quindi dov'è nello spazio. Da lì due cose, su di lui
// soltanto e a misura intera: x quanto sole gli arriva, passando fra le braccia, il mantello e chi gli sta davanti; y quanto cielo vede fra una parte e l'altra.
// Il sole lo dice A0 (ff.hlsl, psShade): le figure stese a terra lungo la luce, e di ogni raggio quanto sta in alto il primo che incontra, in unità del gioco più
// uno. Un punto alto h cade a terra a `verso.xy / verso.z * h` da sotto di sé: se lì c'è scritto qualcosa di più alto, è in ombra.
static const float P_NITIDO = 1.1;
static const float P_VELOCE = 0.3;
static const float P_NITIDOVA = 0.6;
static const float P_LARGO = 11.0;
static const float P_ALONE = 0.8;
static const float P_FONDO = 2.9;
static const float P_ORLO = 1.5;
static const float ALTA = 1.72, LARGA = 1.92, FONDA = 0.86;     // pixel del gioco per una sua unità: in su, di lato, verso chi guarda
bool personaggio(float4 g) { return g.w > 0.25 && g.w < 0.75; }
float3 dovE(float2 q, float Z) { return float3(q.x, -q.y, 2.309 * Z + 1.732 * q.y); }       // negli assi della telecamera, z verso chi guarda
static const float2 DISCO[16] = { float2(0.0, 0.0), float2(0.54, 0.12), float2(-0.22, 0.52), float2(-0.50, -0.26), float2(0.20, -0.56), float2(0.86, 0.50), float2(0.30, 0.92), float2(-0.38, 0.90),
    float2(-0.90, 0.38), float2(-0.96, -0.18), float2(-0.62, -0.76), float2(-0.04, -0.98), float2(0.62, -0.78), float2(0.98, -0.16), float2(0.44, 0.50), float2(-0.52, 0.16) };
float alSole(float2 p, float T, float Z, float3 N)
{
    const float3 M = float3(N.x, SU_Y * N.z - SU_Z * N.y, dot(N, SU));         // la normale nel mondo: x, verso chi guarda, su
    const float3 L = normalize(verso);
    const float verso1 = dot(M, L);
    if (verso1 < -0.25) return 0;                           // gli volta le spalle
    // Un filo fuori dalla pelle, se no si fa ombra da sé
    const float fuori1 = 1.1 + 0.5 * (1 - saturate(verso1));
    const float h = (Z + M.z * fuori1 * SU_Y) / (ALTA * S);
    const float2 via = verso.xy / max(verso.z, 0.05), base = float2(p.x + M.x * fuori1 - via.x * h * LARGA * S, T + M.y * fuori1 * 0.5 - via.y * h * FONDA * S);
    // quanto sale la sua superficie per un pixel più in là nell'ombra: un filtro largo su un piano inclinato non deve vederne uno davanti
    const float2 sale = clamp(-float2(M.x / LARGA, M.y / FONDA) * (L.z / max(verso1, 0.18)) / S, -1.6 / S, 1.6 / S);
    const float2 uno = 1.0 / float2(dim);
    float alto1 = 0, quanti1 = 0;
    const float cerca = 3.2 * S;
    for (uint i = 0; i < 16; i += leggera ? 2 : 1)
    {
        const float2 d = DISCO[i] * cerca * float2(1, 0.6);
        const float H = A0.SampleLevel(fermo, (base + d + 0.5) * uno, 0).x - 1, di = H - h - dot(sale, d) - 1.2;
        if (di > 0) { alto1 += di; quanti1++; }
    }
    if (quanti1 == 0) return 1;
    // Mai più stretta di un pixel e mezzo della mappa: chi cammina ci cade ogni volta un po' spostato, e l'orlo dell'ombra gli saltava addosso. Per lo stesso motivo i
    // quattro pixel della mappa intorno a ogni punto si confrontano uno per uno, e poi se ne fa la media: la media delle altezze non vuol dire niente
    const float largo1 = clamp((alto1 / quanti1) * ALTA * S * apertura * 0.9 / max(verso.z, 0.2), P_ORLO, max(3.2 * S, P_ORLO));
    float luce1 = 0;
    for (uint k = 0; k < 16; k += leggera ? 2 : 1)
    {
        const float2 d = DISCO[k] * largo1 * float2(1, 0.75), t = base + d, f = frac(t);
        const float4 H = A0.GatherRed(fermo, (floor(t) + 1) * uno) - 1;
        luce1 += dot(1 - saturate((H - h - dot(sale, d) - 0.8) / 1.4), float4((1 - f.x) * f.y, f.x * f.y, f.x * (1 - f.y), (1 - f.x) * (1 - f.y)));
    }
    return luce1 / (leggera ? 8 : 16);
}
float fraLeParti(int2 p, float Z, float3 N)
{
    const float3 P = dovE(p, Z);
    const float R = 15 * S;
    float chiuso = 0;
    const uint VERSI = leggera ? 5 : 8, PASSI1 = leggera ? 2 : 4;
    for (uint i = 0; i < VERSI; i++)
    {
        float2 u;
        sincos(6.2831853 * (i + 0.35) / VERSI, u.y, u.x);
        // La media dei passi, non il più alto: con quello, mentre uno cammina, un verso alla volta passava da niente a tutto, e sotto il mento il buio saltava
        float piu = 0;
        for (uint j = 0; j < PASSI1; j++)
        {
            const float d = R * (j + 0.5 + 0.25 * (i & 1)) / PASSI1;
            const int2 q = clamp(int2(round(p + u * d)), disegnato.xy, disegnato.zw - 1);
            const float4 g = G[q];
            if (!personaggio(g)) continue;
            const float3 v = dovE(q, g.x) - P;
            const float l2 = dot(v, v), l = sqrt(l2);
            piu += saturate(dot(N, v) / max(l, 0.5) - 0.12) * saturate(1.15 - l2 / (R * R));
        }
        chiuso += piu / PASSI1;
    }
    return saturate(1 - P_FONDO * chiuso / VERSI);
}
// Quanto è sul bordo verso la luce di dietro (in alto, e dalla parte opposta al sole): lì accanto lui finisce, o c'è una parte di lui molto più indietro. La larghezza
// è sempre quella, un paio di pixel del gioco: le normali di figure fatte di pochi triangoli un bordo così non lo sanno fare
static const float3 ORLO[12] = { float3(0.24, -0.66, 0.07), float3(0.56, -0.40, 0.07), float3(0.70, 0.04, 0.07), float3(0.36, -1.12, 0.11), float3(0.95, -0.72, 0.11), float3(1.18, 0.02, 0.11),
    float3(0.34, -1.66, 0.09), float3(1.28, -1.12, 0.09), float3(1.70, -0.05, 0.09), float3(0.30, -2.20, 0.0633), float3(1.62, -1.46, 0.0633), float3(2.20, -0.10, 0.0633) };
float sulBordo(int2 p, float Z)
{
    const float lato = verso.x > 0 ? -1 : 1, P = dovE(p, Z).z;
    float r = 0;
    for (uint i = 0; i < 12; i += leggera ? 2 : 1)
    {
        const int2 q = clamp(int2(round(p + ORLO[i].xy * float2(lato, 1) * (0.95 * S))), disegnato.xy, disegnato.zw - 1);
        const float4 g = G[q];
        r += (leggera ? 2 : 1) * ORLO[i].z * (personaggio(g) ? smoothstep(9 * S, 22 * S, P - dovE(q, g.x).z) : 1);
    }
    return saturate(r);
}
// Il contrario, per quello che un personaggio ha dietro: lì accanto lui gli copre un po' di cielo, e la terra e i muri intorno alla sua figura si scuriscono di un
// soffio. È quello che lo stacca da un selciato o da un prato pieni di disegno
static const float2 INTORNO[12] = { float2(0.38, 0.92), float2(-0.92, 0.38), float2(-0.38, -0.92), float2(0.92, -0.38), float2(0.50, 0.28), float2(-0.28, 0.50), float2(-0.50, -0.28), float2(0.28, -0.50),
    float2(0.20, 0.10), float2(-0.10, 0.20), float2(-0.20, -0.10), float2(0.10, -0.20) };
float gliStaDavanti(int2 p, float Z)
{
    const float P = dovE(p, Z).z;
    float r = 0;
    for (uint i = 0; i < 12; i += leggera ? 2 : 1)
    {
        const int2 q = clamp(int2(round(p + INTORNO[i] * (P_LARGO * S))), disegnato.xy, disegnato.zw - 1);
        const float4 g = G[q];
        if (personaggio(g)) r += smoothstep(0, 26 * S, dovE(q, g.x).z - P);
    }
    return r / (leggera ? 6 : 12);
}
groupshared uint chiCe;
void faiAddosso(uint3 id, uint3 gruppo, uint n)
{
    if (n == 0) chiCe = 0;
    GroupMemoryBarrierWithGroupSync();
    const int2 angolo = gruppo.xy * 8 + finestra.xy, p = id.xy + finestra.xy;
    // Dove non c'è nessuno, che è quasi dappertutto, non si fa niente: si guarda il quadretto, quattro pixel con una lettura, e due giri intorno, fin dove un
    // personaggio scurisce quello che ha dietro
    [branch] if (n < 48)
    {
        float2 v = float2(angolo + int2(n & 3, n >> 2) * 2 + 1);
        if (n >= 16)
        {
            float2 giro;
            sincos(0.3926991 * (n & 15) + (n >= 32 ? 0.19635 : 0), giro.y, giro.x);
            v = floor(angolo + 4 + giro * (4 + P_LARGO * S * (n >= 32 ? 0.95 : 0.5)));
        }
        const float4 w = G.GatherAlpha(fermo, clamp(v, disegnato.xy + 1, disegnato.zw - 1) / dim);
        if (any(and(w > 0.25, w < 0.75))) InterlockedOr(chiCe, 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(int2(id.xy) >= schermo)) return;
    [branch] if (chiCe == 0) { UF[id.xy] = float4(1, 1, 0, 0); return; }
    const float4 g = G[p];
    [branch] if (!personaggio(g)) { UF[id.xy] = float4(1, 1, 0, gliStaDavanti(p, g.x)); return; }
    const float3 N = normalize(Nt[p].xyz);
    UF[id.xy] = float4(alSole(p, p.y + g.x, g.x, N), fraLeParti(p, g.x, N), sulBordo(p, g.x), 0);
}
[numthreads(8, 8, 1)] void Addosso(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { faiAddosso(id, gruppo, n); }
[numthreads(8, 8, 1)] void AddossoL(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { leggera = true; faiAddosso(id, gruppo, n); }
#endif
void faiOmbraSole(uint3 id, uint3 gruppo, uint n)
{
    const uint RAGGI = leggera ? 1 : 2, PASSI = leggera ? 18 : 34;
    int2 d2; A0.GetDimensions(d2.x, d2.y);
    const uint4 zona = ZONA(uint2(d2));
    const uint2 qui = id.xy + zona.xy;
    const bool vale = all(qui < zona.zw);
    float2 p = qui;
    float4 g = aMeta(qui), c;
    float2 da = partenza(g, p.y);
    guardaChiusa(g, p.x, da.x);
#ifdef BANCO
    const float az = atan2(verso.y, verso.x), pend = verso.z / length(verso.xy), passo2 = log2(140.0) / PASSI;
#else
    // Fino a 840 pixel di quelli mostrati: lo stesso pezzo di mondo anche quando si disegna più piccolo
    const float az = atan2(verso.y, verso.x), pend = verso.z / length(verso.xy), passo2 = log2(140.0) / PASSI + log2(uscita.z) / PASSI;
#endif
    azzera(n);
#ifndef BANCO
    if (n == 0) quanteChiome = 0;
#endif
    if (vale) segnaTerra(da, g.w);
    GroupMemoryBarrierWithGroupSync();
#ifndef BANCO
    cercaChiome(n, float2(gruppo.xy * 8 + zona.xy), float2(cos(az), sin(az)), pend);
#endif
    for (uint k = n; k < RAGGI * PASSI && terraMin <= terraMax; k += 64)
    {
        const uint i = k / PASSI, j = k % PASSI;
        const float a0 = az + apertura * 4 * (float(i) / RAGGI - 0.5), a1 = a0 + apertura * 4 / RAGGI;
        const float2 su = pend * (1 + float2(-1.2, 1.2) * apertura) * SU_Y, q = 3 * exp2(float2(j, j + 1) * passo2);
        if (su.x * q.x > zMax * 0.5) continue;
        float2 u0, u1; sincos(a0, u0.y, u0.x); sincos(a1, u1.y, u1.x);
        const float2 curva = float2(-0.13, 0.13) * (a1 - a0) * (a1 - a0), ux = float2(min(u0.x, u1.x), max(u0.x, u1.x)) + curva, uy = 0.5 * (float2(min(u0.y, u1.y), max(u0.y, u1.y)) + curva);
        const float2 dx = fra(ux, q), dy = fra(uy - su.yx, q), dt = fra(uy, q), t = float2(terraMin, terraMax) + dt + float2(-1, 1);
        const float2 angolo = float2(gruppo.xy * 8 + zona.xy);
        if (incontra(d2, angolo + float2(dx.x, dy.x) - 2, angolo + float2(dx.y, dy.y) + 9, t, conCase != 0)) InterlockedOr(tratti[i * 2 + j / 32], 1u << (j % 32));
    }
    GroupMemoryBarrierWithGroupSync();
    if (!vale) return;
    const float2 mio = grano(p, 0.5);
    float n1 = ign(mio), n2 = ign(mio + float2(47.0, 17.0)), n3 = ign(mio + float2(11.0, 83.0)), tot = 0;
    for (uint i = 0; i < RAGGI; i++)
    {
        float a = az + apertura * 4 * ((i + n1) / RAGGI - 0.5), su = pend * (1 + 2.4 * apertura * (n3 - 0.5));
        float2 u; sincos(a, u.y, u.x);
        float dopo = frac(n2 + i * 0.5), preso = 0;
        uint2 resta = uint2(tratti[i * 2], tratti[i * 2 + 1]);
        [loop] while (any(resta != 0))
        {
            const uint j = resta.x ? firstbitlow(resta.x) : 32 + firstbitlow(resta.y);
            if (resta.x) resta.x &= resta.x - 1; else resta.y &= resta.y - 1;
            const float q = 3 * exp2((j + dopo) * passo2);
            float t = da.x + u.y * q * 0.5, z = da.y + su * q * SU_Y;
            if (z > zMax * 0.5 || preso >= 1) break;
            const float suo = coperto(float2(p.x + u.x * q, t - z), t, g, d2, c);
            if (nonLoVede(g, c)) continue;
#ifndef BANCO
            if (suo > preso && c.w <= 1.5 && haSagoma(p.x + u.x * q, z, c.x)) continue;
            [branch] if (suo > preso && (g.w < 1 || vivo(g)) && sagome.x > 0 && vivo(c) && haLaSua(float2(p.x + u.x * q, c.x))) continue;     // ... e chi sta addosso a lui o a un altro, Addosso
#endif
            preso = max(preso, suo);
        }
        tot += preso;
    }
    tot = 1 - tot / RAGGI;
#ifndef BANCO
    if (tot > 0) tot *= 1 - ombraChiome(p, da, g, float2(cos(az), sin(az)), pend);
#endif
    UO[qui] = tot;
}
[numthreads(8, 8, 1)] void OmbraSole(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { faiOmbraSole(id, gruppo, n); }
[numthreads(8, 8, 1)] void OmbraSoleL(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { leggera = true; faiOmbraSole(id, gruppo, n); }

// sfuma le ombre senza passare da un oggetto all'altro (par.xy = direzione)
[numthreads(8, 8, 1)] void SfumaOmbra(uint3 id : SV_DispatchThreadID)
{
    float2 d2; A0.GetDimensions(d2.x, d2.y);
    const int4 zona = ZONA(uint2(d2));
    const int2 qui = int2(id.xy) + zona.xy;
    if (any(qui >= zona.zw)) return;
    float4 g = aMeta(qui);
    float tot = 0, pesi = 0, t0 = partenza(g, qui.y).x;
    for (int i = -4; i <= 4; i++)
    {
        int2 q = clamp(qui + int2(par.xy) * i, zona.xy, zona.zw - 1);
        float4 c = aMeta(q);
        float w = exp(-i * i / 7.0) * (abs(partenza(c, q.y).x - t0) < 12 * max(MEZZO, 0.5) && (c.w >= 1) == (g.w >= 1) ? 1 : 0);
        tot += w * A1[q].x; pesi += w;
    }
    UO[qui] = tot / max(pesi, 1e-3);
}

#ifndef BANCO
// ------------------------------------------------------------------------------------------------ l'ombra larga del cielo
// Dove un muro, un tetto, una chioma coprono un pezzo di cielo arriva meno luce: ai piedi delle case, fra l'una e l'altra, sotto le tettoie, dietro gli
// steccati. Otto raggi in su da un pixel ogni quattro, larghi quanto è alta una casa; sedici pixel vicini ne tirano in sedici versi diversi, e
// SfumaVolta mette insieme proprio quei sedici: di loro non resta traccia, e non c'è niente che cambi da un fotogramma all'altro.
// I raggi vanno di più dove il cielo conta di più: tanti sotto un'altezza quanta è la luce che da lì arriva a terra (il quadrato del seno)
static const uint RAGGI_CIELO = 4, PASSI_CIELO = 7;
static const float LARGA_CIELO = 170;   // fin dove arrivano, in pixel del gioco
int2 dispari() { return int2(floor(mondo * 0.5)) & 1; }     // i quattro pixel di cui uno tira i raggi stanno fermi nel mondo, non sullo schermo
// Quanto di quel raggio si ferma lì. t: da che profondità a che profondità è andato dall'ultima volta: così anche uno steccato, sottile, lo ferma
float chiude(float2 s, float2 t, float4 g, float2 da, int2 d2)
{
    const int2 q = int2(round(s));
    if (any(q < 0) || any(q >= d2)) return 0;
    const float4 c = aMeta(q);
    // Le case fanno ombra alle cose, le cose alla terra e alle case; fra cose no: una siepe, fatta di tanti pezzi, si riempirebbe di righe
    if (c.w < 1 || (c.w > 1.5 ? g.w > 1.5 || g.w < -0.5 : g.w >= 1 && g.w <= 1.5)) return 0;
    const float mezzo = c.x - dietro(c);
    if (t.x > mezzo + c.z || t.y < mezzo - c.z) return 0;
    return abs(c.x - da.x) > 7 * MEZZO ? COMPARSO(q) : g.w >= 1 ? 0 : 1 - max(g.w, 0);      // sé stesso no
}
[numthreads(8, 8, 1)] void Volta(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex)      // A0 = metà misura, A1 = Fasce
{
    int2 d2; A0.GetDimensions(d2.x, d2.y);
    const uint4 zona = rett;
    const uint2 q = id.xy + zona.xy;
    const int2 qui = clamp(int2(q) * 2 - dispari(), 0, d2 - 1);
    const bool vale = all(q < zona.zw);
    const float4 g = aMeta(qui);
    const float2 da = partenza(g, qui.y);
    guardaChiusa(g, qui.x, da.x);
    const float largo = LARGA_CIELO * MEZZO;                // metà misura
    azzera(n);
    if (vale) segnaTerra(da, g.w);
    GroupMemoryBarrierWithGroupSync();
    if (n == 0 && terraMin <= terraMax)                     // qui intorno c'è qualcosa?
    {
        const float2 angolo = 2 * float2(gruppo.xy * 8 + zona.xy);
        if (incontra(d2, angolo - float2(largo, 0.5 * largo + min(zMax * 0.5, 3.9 * largo)), angolo + 16 + float2(largo, 0.5 * largo), float2(terraMin, terraMax) + float2(-0.5, 0.5) * largo, conCase != 0)) InterlockedOr(tratti[0], 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!vale) return;
    float preso = 0;
    if (tratti[0] != 0)
    {
        const int2 fermi = (int2(q) * 2 - dispari() + int2(floor(mondo * 0.5))) >> 1;
        const uint k = (fermi.x & 3) * 4 + (fermi.y & 3), misto = ((k & 1) << 3) | ((k & 2) << 1) | ((k & 4) >> 1) | ((k & 8) >> 3);
        for (uint r = 0; r < RAGGI_CIELO; r++)
        {
            float2 u; sincos(6.2831853 * (r + (misto + 0.5) / 16) / RAGGI_CIELO, u.y, u.x);
            const float seno2 = (((r * 3 + k) & 7) + (((k * 5 + r * 3) & 15) + 0.5) / 16) / 8, su = sqrt(seno2 / (1 - seno2)) * SU_Y;
            const float dopo = (((k * 7 + r * 11) & 15) + 0.5) / 16;
            float t0 = da.x;
            [loop] for (uint j = 0; j < PASSI_CIELO; j++)
            {
                const float f = (j + dopo) / PASSI_CIELO, lontano = largo * f * f + 2 * MEZZO, z = da.y + su * lontano, t = da.x + 0.5 * u.y * lontano;
                if (z > zMax * 0.5) break;
                const float o = chiude(float2(qui.x + u.x * lontano, t - z), float2(min(t0, t), max(t0, t)), g, da, d2);
                if (o > 0)
                {
                    preso += o * (1 - f * f * f * f);       // chi è lontano ne copre meno, e non c'è un punto dove l'ombra finisce di colpo
                    break;
                }
                t0 = t;
            }
        }
        preso /= RAGGI_CIELO;
    }
    UO[q] = 1 - preso;
}
[numthreads(8, 8, 1)] void SfumaVolta(uint3 id : SV_DispatchThreadID)    // A0 = metà misura, A1 = Volta. A metà misura: i sedici pixel intorno, senza passare da una cosa all'altra
{
    int2 d2; A0.GetDimensions(d2.x, d2.y);
    const int2 qui = int2(id.xy + rett.xy);
    if (any(qui >= int2(rett.zw))) return;
    const float4 g = aMeta(qui);
    const float t0 = partenza(g, qui.y).x;
    const int2 meta = qui + dispari(), da = (meta >> 1) - 2 + (meta & 1), primo = int2(rett.xy) >> 1, ultimo = ((int2(rett.zw) + 1) >> 1) - 1;
    float2 tot = 0;
    for (int i = 0; i < 16; i++)
    {
        const int2 q = clamp(da + int2(i & 3, i >> 2), primo, ultimo), suo = clamp(q * 2 - dispari(), 0, d2 - 1);
        const float4 c = aMeta(suo);
        const float w = abs(partenza(c, suo.y).x - t0) < 16 * max(MEZZO, 0.5) && (c.w >= 1) == (g.w >= 1) ? 1 : 0.002;
        tot += w * float2(A1[q].x, 1);
    }
    UO[qui] = tot.x / tot.y;
}
#endif

// ------------------------------------------------------------------------------------------------ dove stanno le lampade
#ifdef BANCO
#define TINTA(i) FUOCO
#define MODO(i) 0
#define SEME(i) (i)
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
#define SEME(i) (0.1 * fmod(tinta[i].w, 1000))    // della sua grana: del posto che ha nell'elenco no, o quando una lampada ne esce le altre la cambiano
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
    // Di quelle della mappa si sa già (render/lamp_walls.inc). Leggendolo dall'immagine, un muro che ci entrava insieme alla sua torcia la spostava, e la luce
    // faceva un salto (27/12/2026). Le altre: oltre quello che si disegna intorno all'immagine non si vede niente, e quello che se n'è saputo una volta resta
    const float noto = muri[id.x >> 2][id.x & 3] < 0 ? -1 : fmod(muri[id.x >> 2][id.x & 3], 256);
    const float2 fiamma = float2(l.x, l.y - l.z);
    const bool nota = all(fiamma > 2 * orlo.xy) && all(fiamma < 2 * orlo.zw);
    const float alta = smoothstep(45, 75, l.z / S);         // un fuoco a terra sta in mezzo alle sue pietre, non davanti
    if (id.x < nLamp && modo == 2)
    {
        // Una luce invisibile sta sempre avanti uguale, tanto quanto si guarda qui sotto: così resta davanti agli stessi muri. A leggerli, un muro che entrava
        // nell'immagine o la lava che ci passava la spostavano (27/12/2026)
        spinta = 60 * S * alta;
        l.yz += spinta;
    }
    else if (id.x < nLamp && noto >= 0 && (modo == 1 || modo == 4))
    {
        spinta = fmod(noto, 128) * S;
        l.yz += spinta;
    }
    else if (id.x < nLamp && (modo == 1 || modo == 4))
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
        spinta = nota ? max(muro + 14 * S - l.y, 0) * alta : 0;
        l.yz += spinta;
    }
    float2 terra = 0, vista = 0;
    // La terra che ha intorno, sette punti per sette; se sta fuori da quella disegnata, la più vicina a lui, sempre negli stessi posti del mondo, e chi esce lascia
    // il posto piano a chi entra. Dove non se ne vedeva niente la forza era tutta, e una lampada appena oltre il bordo si accendeva e si spegneva mentre
    // si camminava (27/12/2026)
    const float2 passo1 = float2(34, 17) * S, sposta = (clamp(l.xy, 2 * orlo.xy + 4 * passo1 + 1, 2 * orlo.zw - 4 * passo1 - 2) - l.xy) / passo1, interi = round(sposta);
    for (int v = -4; v <= 4; v++)
        for (int u = -4; u <= 4; u++)
        {
            const float2 conta = saturate(4 - abs(float2(u, v) - (sposta - interi)));
            int2 q = int2(round(l.xy + (interi + float2(u, v)) * passo1));
            if (conta.x * conta.y > 0 && !fuori(q) && !pieno(C[q].a)) terra += conta.x * conta.y * float2(pow(dot(C[q].rgb, 1.0 / 3), 2.2), 1);
            if (abs(u) > 1 || abs(v) > 1) continue;
            q = int2(round(float2(l.x + u * 4 * S, l.y - l.z + v * 4 * S)));
            if (!fuori(q)) vista += float2(pieno(C[q].a) && q.y + G[q].x > l.y + 24 * S ? 0 : 1, 1);
        }
    // Lontano dalla sua terra a pochi punti si crede poco
    float m = terra.x / max(terra.y, 1 + 11 * saturate(max(abs(sposta.x), abs(sposta.y)))) / 0.3, dentro = 0;
    for (int k = 0; k < 5; k++)
    {
        int2 q = int2(round(float2(l.x, l.y - l.z - k * 22 * S)));
        if (fuori(q) || !pieno(C[q].a) || G[q].w < 1 || (G[q].z > 2.2 && G[q].z < 2.5)) continue;       // chi le passa davanti non è una casa
        if (abs(q.y + G[q].x - (G[q].w - 1) * 600 * S - l.y) < G[q].y) dentro = 1;
    }
    if (id.x < nLamp && noto >= 0) dentro = noto >= 128 ? 1 : 0;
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
        const float4 prima = Lam[uint2(a, 1)];
        if (!nota && noto < 0) ora.zw = modo == 2 ? float2(prima.z, ora.w) : prima.zw;
        ora = lerp(prima, ora, 1 - exp(-da / float4(0.35, 0.15, 0.25, 0.25)));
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
// La luce dell'eroe cammina con lui, e sotto gli alberi gli sta tra i rami: una chiazza a terra si accendeva e si spegneva in sei fotogrammi, e di notte
// camminando era tutto uno sfarfallio. L'ombra di quello che sta fermo le viene dietro in un quarto di secondo (par.w: quanto in un fotogramma, 0 le altre
// lampade; A2 e UQ: com'era nel fotogramma di prima e com'è adesso, sotto zero dove non c'è; par.yz: dov'era lì questo posto del mondo). Quella di chi
// cammina no: va con lui (27/12/2026)
void faiOmbraLampada(uint3 id, uint3 gruppo, uint n)
{
    int2 d2; A0.GetDimensions(d2.x, d2.y);
    uint2 p = id.xy + rett.xy;
    const float4 intera = LAMPADA(rett.z);
    float4 g = aMeta(p), c, l = intera * 0.5;
    float2 pf = p;
    float2 da = partenza(g, pf.y);
    guardaChiusa(g, pf.x, da.x);
    const float3 via = float3(l.x - pf.x, 2 * (l.y - da.x), (l.z - da.y) / SU_Y);
    // più in là la sua luce non arriva (Illumina): un'ombra non si vedrebbe
    const bool dentro = all(p < uint2(d2)), vale = dentro && dot(via * via, float3(1, 0.6, 1)) < 1.25 * l.w * l.w;
    // Un fuoco a terra è alto e largo, e basso com'è allungherebbe l'ombra di una panca fino in fondo alla sua luce: le sue ombre sono
    // morbide e si perdono a pochi passi da chi le fa. Le pietre e il treppiede che ha intorno non ne fanno
    float2 largo = float2(30, 16) * MEZZO;                  // il palo della lampada non fa ombra; né l'eroe con la sua luce
    float falo = 0;
#ifndef BANCO
    if (MODO(rett.z) == 3) largo = float2(60, 34) * MEZZO;
    else if (MODO(rett.z) != 0) falo = 1 - smoothstep(45, 75, lamp[rett.z].z / S);
    largo = lerp(largo, float2(64, 38) * MEZZO, falo);
#endif
    const uint raggi = leggera ? 1 : falo > 0 ? 4 : 2;
    azzera(n);
    if (vale) segnaTerra(da, g.w);
    GroupMemoryBarrierWithGroupSync();
    if (n < 32 && terraMin <= terraMax)                     // la strada fino alla fiamma, in 32 tratti
    {
        const float2 f = 0.03 + 0.92 * float2(n, n + 1) / 32, angolo = float2(int2(gruppo.xy * 8 + rett.xy));
        const float2 vx = l.x + float2(-1, 1) * (falo > 0 ? 22 : 5) * MEZZO;
        const float2 vz = falo > 0 ? float2(min(l.z - 4 * MEZZO, l.z * 0.5), max(l.z, l.z * 0.5 + 91 * MEZZO) + 4 * MEZZO) : l.z + float2(-4, 4) * MEZZO;
        const float2 x0 = lerp(angolo.x, vx.x, f), x1 = lerp(angolo.x + 7, vx.y, f), y0 = lerp(angolo.y, l.y - vz.y, f), y1 = lerp(angolo.y + 7, l.y - vz.x, f);
        const float2 t0 = lerp(terraMin, l.y, f), t1 = lerp(terraMax, l.y, f);
        if (incontra(d2, float2(min(x0.x, x0.y), min(y0.x, y0.y)) - 2, float2(max(x1.x, x1.y), max(y1.x, y1.y)) + 2, float2(min(t0.x, t0.y) - 1, max(t1.x, t1.y) + 1), conCase != 0))
            InterlockedOr(tratti[0], 1u << n);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!dentro) return;
    const float2 mio = grano(pf, 0.5);
    float n1 = ign(mio + SEME(rett.z) * 5.3), n2 = ign(mio + float2(31.0, 57.0) + SEME(rett.z) * 3.1), tot = 0, vivi = 0;
    float dist = length(via.xy);
    uint passi = leggera ? (uint)clamp(dist / 11, 6, 18) : (uint)clamp(dist / 7, 8, 30);
    const float inCasa = DENTRO(rett.z);
    const bool roccia = gradone(g);
    float ai_piedi = -1;                                     // la terra ai piedi di un gradone, anche dove la parete gira e più in là scende: non si sa ancora
    for (uint r = 0; r < raggi && vale && tratti[0] != 0; r++)
    {
        float a = 6.2832 * (n2 + r * 0.5);
        float3 v = float3(l.x + 5 * MEZZO * cos(a), l.y, l.z + 4 * MEZZO * sin(a));     // la fiamma non è un punto
        if (falo > 0)
        {
            float2 qui = frac(float2(n2, n1) + r * float2(0.7549, 0.5698));
            v = lerp(v, float3(l.x + (qui.x - 0.5) * 44 * MEZZO, l.y, l.z * 0.5 + qui.y * 95 * MEZZO), falo);
        }
        float preso = 0, vivo = 0;
        const float dopo = frac(n1 + r * 0.5);
        uint resta = tratti[0];
        [loop] while (resta)
        {
            const uint k = firstbitlow(resta);              // in un tratto cade un passo solo, o nessuno: sono al massimo 30
            resta &= resta - 1;
            const float j = max(ceil(k * passi / 32.0 - dopo), 0);
            if (j >= passi || (j + dopo) * 32 >= (k + 1) * passi) continue;
            float f = 0.03 + 0.92 * (j + dopo) / passi;
            float t = lerp(da.x, v.y, f), z = lerp(da.y, v.z, f);
            float2 s = float2(lerp(pf.x, v.x, f), t - z);
            float o = coperto(s, t, g, d2, c);
            if (c.w >= 2 && abs(c.x - dietro(c) - l.y) < c.z) o *= 1 - inCasa;
            if (inCasa < 0.5 && nonLoVede(g, c)) continue;
            [branch] if (gradone(c))
            {
                if (roccia) continue;
                if (c.x > t && c.x - t < ROCCIA)
                {
                    [loop] for (uint k = 1; k < 7 && ai_piedi < 0; k++)
                    {
                        const float4 su = aMeta(int2(p) - int2(0, int(k * 24 * MEZZO)));
                        ai_piedi = gradone(su) && su.x < da.x + 12 * MEZZO ? 1 : k == 6 ? 0 : -1;
                    }
                    if (ai_piedi > 0 || da.x > c.x - 12 * MEZZO) o = COMPARSO(s);
                }
            }
            // quello che si vede di un oggetto è la sua faccia: chi le passa davanti non è coperto (un muro in diagonale, se no, si
            // farebbe ombra da solo a due passi dalla sua torcia)
            if (o > 0 && c.x - t > 6 * MEZZO)
            {
                o *= stessoMuro(int2(round(s)), c, float4(da, g.zw), pf.x);
                o *= saturate(1.25 * max(abs(s.x - l.x) / largo.x, abs(c.x - l.y) / largo.y) - 1) * (1 - falo * smoothstep(20, 150, f * dist / MEZZO));
#ifndef BANCO
                const float chi = par.w > 0 ? G[min(uint2(int2(round(s)) * 2), dim - 1)].w : 0;
                if (chi > 0.25 && chi < 0.75) vivo = max(vivo, o);
                else
#endif
                    preso = max(preso, o);
            }
            if (preso >= 1) break;
        }
        tot += preso;
        vivi += vivo;
    }
#ifdef BANCO
    UL[uint3(p, rett.z)] = 1 - tot / raggi;
#else
    tot /= raggi;
    [branch] if (par.w > 0)
    {
        const int2 q = int2(p) + int2(round(par.yz));
        const float era = vale && all(q >= 0) && all(q < d2) ? A2[q].x : -1;
        tot = era < 0 ? tot : lerp(era, tot, par.w);
        UQ[p] = vale ? tot : -1;
        tot = max(tot, vivi / raggi);
    }
    [branch] if (roccia && vale) tot = max(tot, alleSpalle(int2(p), float4(da, g.zw), pf.x, l));
    UL[uint3(p, rett.z)] = 1 - par.x * tot;                 // par.x: l'ultima delle lampade che fanno ombra la perde piano, prima che un'altra prenda il suo posto
#endif
}
[numthreads(8, 8, 1)] void OmbraLampada(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { faiOmbraLampada(id, gruppo, n); }
[numthreads(8, 8, 1)] void OmbraLampadaL(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { leggera = true; faiOmbraLampada(id, gruppo, n); }

// ------------------------------------------------------------------------------------------------ piramidi e sfocature
void faiMaschere(uint3 id)      // a 1/4: contatto a terra, vetri accesi, non è il vuoto nero,
{                                                                         // quanto è chiaro il posto
    const uint4 zona = ZONA((dim + 3) / 4);
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float4 r = 0;
    const uint punti = leggera ? 4 : 16;
    // Una texture alla volta, e quattro punti con una lettura: tutte e tre insieme non stanno nella memoria veloce di una scheda piccola
    uint pieni = 0;
    [loop] for (uint i = 0; i < punti; i++)
    {
        const float4 c = C[min(q * 4 + (leggera ? SPARSI[i] : uint2(i & 3, i >> 2)), dim - 1)];
        pieni |= pieno(c.a) ? 1u << i : 0;
        r.zw += float2(any(c.rgb > 0.008), pow(dot(c.rgb, float3(0.25, 0.65, 0.10)), 2.2));
    }
    static const uint4 QUARTO[4] = { uint4(4, 5, 1, 0), uint4(6, 7, 3, 2), uint4(12, 13, 9, 8), uint4(14, 15, 11, 10) };   // i punti nell'ordine di Gather
    [loop] for (uint j = 0; j < 4; j++)
        r.x += leggera ? float((pieni >> j) & 1 && G[min(q * 4 + SPARSI[j], dim - 1)].x < 10 * S)
            : dot(float4((pieni >> QUARTO[j]) & 1), float4(G.GatherRed(fermo, float2(q * 4 + uint2(j & 1, j >> 1) * 2 + 1) / dim) < 10 * S));
    [loop] for (uint k = 0; k < 4; k++)
        r.y += leggera ? max(Nt[min(q * 4 + SPARSI[k], dim - 1)].w, 0) : dot(max(Nt.GatherAlpha(fermo, float2(q * 4 + uint2(k & 1, k >> 1) * 2 + 1) / dim), 0), 1);
    U0[q] = r / punti;
}
[numthreads(8, 8, 1)] void Maschere(uint3 id : SV_DispatchThreadID) { faiMaschere(id); }
[numthreads(8, 8, 1)] void MaschereL(uint3 id : SV_DispatchThreadID) { leggera = true; faiMaschere(id); }

[numthreads(8, 8, 1)] void Riduci(uint3 id : SV_DispatchThreadID)        // metà misura; par.w = soglia (bagliore), par.z = tetto, par.y = dai bordi del disegnato comincia piano (COMPARSO)
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const uint4 zona = ZONA((uint2(d) + 1) / 2);
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float4 r = 0;
    [branch] if (par.w > 0)
    {
        for (uint i = 0; i < 4; i++) r += max(A0[min(q * 2 + uint2(i & 1, i >> 1), uint2(d) - 1)] - par.w, 0);
        r *= 0.25;
    }
    else r = A0.SampleLevel(fermo, (q * 2 + 1) / d, 0);     // in mezzo ai quattro: la loro media, con una lettura
    if (par.y > 0)                                          // la luce propria: in a quanta ce n'è di troppo, dove le fiamme cadono una sull'altra (Rogo)
    {
        r.a = max(max(r.r, max(r.g, r.b)) - 0.85, 0);
        r *= COMPARSO(q);
    }
    U0[q] = par.z > 0 ? min(r, par.z) : r;
}

#ifndef BANCO
// Il colore di una fiamma: giallo verso l'arancio. L'oro di una guarigione, l'azzurro di un lampo, il verde di un veleno no
float fiammante(float3 l)
{
    const float m = max(l.r, max(l.g, l.b));
    return m <= 0 ? 0 : smoothstep(0.25, 0.45, 1 - l.b / m) * smoothstep(0.07, 0.14, (l.r - l.g) / m);
}
// A0, la luce propria a 1/32, com'è; e in a quanto c'è vicino un fuoco grande: anche l'orlo delle fiamme, e il prato che hanno davanti, sono suoi. Grande è dove
// le fiamme cadono una sull'altra (Riduci): la lava, una torcia, un falò, una lanterna stanno sotto, e restano come sono
[numthreads(8, 8, 1)] void Rogo(uint3 id : SV_DispatchThreadID)
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const uint4 zona = ZONA(uint2(d));
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float quanto = 0;
    for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++)
    {
        const float4 l = A0.SampleLevel(fermo, (q + 0.5 + 2 * float2(x, y)) / d, 0);
        quanto = max(quanto, (1 - smoothstep(0.35, 2.3, length(float2(x, y)))) * smoothstep(0.03, 0.30, l.a) * fiammante(l.rgb));
    }
    U0[q] = float4(A0[q].rgb, quanto);
}
float splendore(float a) { return a < 0 ? -1 - a : a; }                 // quanto di quello che si vede splende da sé (Aria)
[numthreads(8, 8, 1)] void Quarto(uint3 id : SV_DispatchThreadID)        // due volte Riduci in una, dall'immagine intera
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const uint4 zona = ZONA((uint2(d) + 3) / 4);
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    float4 r = 0;
    for (uint i = 0; i < 4; i++)
    {
        const uint2 mezzo = min(q * 2 + uint2(i & 1, i >> 1), (uint2(d) + 1) / 2 - 1);
        float4 s = 0;
        [branch] if (par.w > 0) for (uint j = 0; j < 4; j++)                 // in a quanto è di ciò che splende da sé (Aria), per SfocaOltre
        {
            const float4 v = A0[min(mezzo * 2 + uint2(j & 1, j >> 1), uint2(d) - 1)];
            const float3 oltre = max(v.rgb - par.w, 0);
            s += 0.25 * float4(oltre, splendore(v.a) * max(oltre.r, max(oltre.g, oltre.b)));
        }
        else s = A0.SampleLevel(fermo, (mezzo * 2 + 1) / d, 0);
        r += par.z > 0 ? min(s, par.z) : s;
    }
    U0[q] = 0.25 * r;
}
#endif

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
static float spalancate = 0;            // per la vista di prova: la luce delle porte come se fossero tutte aperte
float daVano(uint i, float2 p, float Z, float3 N, float4 g, bool cosa, inout float2 colma)
{
    const bool casa = g.w >= 1, stanza = g.w < -1.5 || g.z < -0.5;       // stanza: di un pavimento o di una parete di dentro, come in dentro()
    const float4 v = vani[2 * i], d = vani[2 * i + 1];
    const float quanta = max(APERTA(i), spalancate) * abs(d.w), alta = d.x / SU_Y, arriva = 3 * alta;
    if (quanta < 0.004 || abs(p.x - 0.5 * (v.x + v.z)) > arriva) return 0;
    const float giu = p.y - v.y - (p.x - v.x) * (v.w - v.y) / (v.z - v.x), riga = giu + Z;      // dal piede della porta, su questa colonna, a questo punto e alla sua terra
    float su = d.y - Z, bordo = 1, altro = 0;               // di quanto la soglia sta sopra questo punto; altro: quanto è il muro di un'altra casa
    // Nella casa in cui si è entrati la facciata non c'è, e si vede l'ingresso. La luce che esce c'è già lì: sul gradino, che è dipinto col pavimento
    // ma alto come la soglia (con la sua riga stava dietro alla porta, e fra le due luci restava una fascia nera), e da lì si spegne piano verso la
    // stanza, che ha le sue lampade: `colma` porta solo quello che manca (x), e quanto ne cade sul gradino (y)
    // Nel vano di una tenda si vede la terra del mondo, non una stanza dipinta: anche a tenda chiusa la luce comincia già lì, se no sulla soglia
    // restava una riga dritta, scura di qua e chiara di là (30/12/2026)
    const bool fra = p.x > min(v.x, v.z) && p.x < max(v.x, v.z), entrati = d.w < 0;
    const bool terra = !casa && !cosa && !stanza && riga < 0 && (entrati ? tetti.w != 0 : fra && riga > -d.x);
    [branch] if (terra || entrati && (casa ? fra && giu < d.y && giu > -0.5 * d.x : cosa ? riga <= 0 : stanza && riga < d.y))
    {
        const float2 a = float2(v.x - p.x, 2 * (v.y - p.y - Z)), b = float2(v.z - p.x, 2 * (v.w - p.y - Z)), lungo = b - a;
        const float largo = length(lungo), t = dot(a, float2(-lungo.y, lungo.x)) / (largo * alta);
        const float s = max(abs(dot(a + b, lungo)) - largo * largo, 0) / (2 * largo * alta);
        const float qui = quanta * 1.15 * exp(-1.4 * t * t - 20 * s * s) * saturate(0.4 + 0.6 * N.z) * saturate(1 - Z / (1.5 * d.x));
        colma += float2(qui, giu > 0 ? qui : 0);
        return 0;
    }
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

#ifndef BANCO
// Per ogni quadretto di 16 pixel dell'immagine: quali lampade ci arrivano (xy, un bit per una) e davanti a quali porte sta (z); nella metà bassa, di
// quali lampade ci si vede l'alone. E di ogni lampada quello che è uguale per tutti: in U0, il colore e la forza, poi lo stesso per l'alone
static const int LATO = 16;
Texture2D<uint4> Quali : register(t10);
Texture2D<float4> Sue : register(t13);
RWTexture2D<uint4> UR : register(u8);
uint righe() { return uint(schermo.y + LATO - 1) / LATO; }
[numthreads(8, 8, 1)] void Riquadri(uint3 id : SV_DispatchThreadID)
{
    const uint quante = min(nLamp, 64u);
    if (id.y < 1 && id.x < quante)
    {
        const uint i = id.x;
        const float4 l = LAMPADA(i);
        float3 tinge = TINTA(i);
        if (MODO(i) == 2 && fuoco > 0)
        {
            // Quello che brilla lì dice il colore, non la forza. Un fuoco a terra però fa sempre la stessa luce di fiamma: la brace è
            // rossa da vicino e gialla da lontano, cambia da un momento all'altro, e la neve intorno non deve cambiare colore con lei
            const float4 lume = Fl.SampleLevel(fermo, float2(l.x, l.y - l.z) / dim, 0);
            const float rogo = lume.a;                      // quanto c'è lì un fuoco grande (Rogo)
            float3 brilla = lume.rgb;
            float forte = max(brilla.r, max(brilla.g, brilla.b));
            brilla /= max(forte, 1e-5);
            float falo = FALO(i) * smoothstep(0.10, 0.45, brilla.r - brilla.b) * smoothstep(-0.05, 0.10, brilla.r - brilla.g);
            tinge = lerp(tinge, pow(brilla, lerp(1.5, 3.5, rogo)) * max(tinge.r, max(tinge.g, tinge.b)), saturate(forte * 400) * (1 - falo));
        }
        const float viva = lampade * fiamma(i);
        U0[uint2(i, 0)] = float4(tinge, viva * FORZA(i));
        U0[uint2(i, 1)] = float4(TINTA(i) * viva, SCOPERTA(i));
    }
    const uint alte = righe();
    if (id.y >= alte || id.x >= uint(schermo.x + LATO - 1) / LATO) return;
    const float2 da = finestra.xy + int2(id.xy) * LATO, a = da + LATO - 1;
    uint3 luci = 0;
    uint2 aloni = 0;
    if (lampade > 0)
        for (uint i = 0; i < quante; i++)
        {
            const uint2 bit = uint2(i < 32 ? 1u << i : 0, i < 32 ? 0 : 1u << (i - 32));
            const float4 l = LAMPADA(i);
            // La distanza che conta in Illumina, per l'altezza da terra che la fa più corta
            const float2 d = max(max(da - float2(l.x, l.y - l.z), float2(l.x, l.y - l.z) - a), 0);
            if (d.x * d.x + 0.857 * d.y * d.y < l.w * l.w) luci.xy |= bit;
            const float2 f = float2(lamp[i].x, lamp[i].y - lamp[i].z), e = max(max(da - f, f - a), 0);
            if (MODO(i) <= 1 && dot(e, e) <= 430 * 430 * S * S) aloni |= bit;       // più in là non è un duecentocinquantacinquesimo
        }
    if (vetro > 0)
        for (uint v = 0; v < min(quanti.z, 16u); v++)       // lo stesso conto per daVano: qui ne esce un cerchio
        {
            const float2 mezzo = 0.5 * (vani[2 * v].xy + vani[2 * v].zw), d = max(max(da - mezzo, mezzo - a - 1), 0);
            const float arriva = 3 * vani[2 * v + 1].x / SU_Y;
            if (APERTA(v) * abs(vani[2 * v + 1].w) >= 0.004 && dot(d, d) < arriva * arriva) luci.z |= 1u << v;
        }
    UR[id.xy] = uint4(luci, 0);
    UR[uint2(id.x, id.y + alte)] = uint4(aloni, 0, 0);
}
uint2 lampadeQui(uint2 q) { return nLamp ? Quali[q / LATO].xy : 0; }      // senza lampade e porte quel passo non gira
uint portiQui(uint2 q) { return Quali[q / LATO].z; }
uint2 aloniQui(uint2 q) { return nLamp ? Quali[uint2(q.x / LATO, q.y / LATO + righe())].xy : 0; }
#define SUA(i) Sue[uint2(i, 0)]
#define ALONE(i) Sue[uint2(i, 1)]
#else
uint2 lampadeQui(uint2 q) { uint2 r = 0; for (uint i = 0; i < min(nLamp, 64u); i++) if (i < 32) r.x |= 1u << i; else r.y |= 1u << (i - 32); return r; }
#define aloniQui lampadeQui
#define SUA(i) float4(FUOCO, lampade * fiamma(i))
#define ALONE(i) float4(FUOCO * lampade * fiamma(i), 1)
#endif
uint prossima(inout uint2 resta)        // la prima di quelle segnate, che se ne va
{
    const uint i = resta.x ? firstbitlow(resta.x) : 32 + firstbitlow(resta.y);
    if (resta.x) resta.x &= resta.x - 1; else resta.y &= resta.y - 1;
    return i;
}

#ifndef BANCO
Texture2D<float4> Dipinto : register(t17);      // il rilievo com'è disegnato: sul terreno z, sotto zero, è quanto luccica da bagnato (ff.hlsl, surface); sopra, la luce propria
Texture2D<float> Piede : register(t16);         // quanto la terra lì tocca il piede di qualcosa, a 1/4
Texture2D<float> Scoperto : register(t18);      // quanto cielo vede: SfumaVolta, a metà misura
Texture2D<float4> Addosso1 : register(t20);     // quanto sole e quanto cielo arrivano su ogni punto dei personaggi: Addosso
Texture2D<float4> Stese : register(t19);        // le ombre dei personaggi sulla terra: SfumaSagome, a metà misura
// ------------------------------------------------------------------------------------------------ la luce che rimbalza
// La terra illuminata rischiara a sua volta quello che ci sta sopra: i muri in ombra, il fianco delle rocce, il sotto delle chiome. Da un piano la luce
// arriva a un'altezza h da una macchia larga quanto h, spostata verso dove guarda la superficie: basta una lettura della terra già illuminata,
// sfocata di altrettanto. La terra illuminata è quella del fotogramma di prima (prima, griglia), a quattro misure: quadrati di 16, 32, 64 e 128 pixel del
// piano (metà in alto), uno sopra l'altro e fermi nel mondo, perché scorrendo non tremi niente. Conta solo la terra che si vede: a dice quanta ce n'è
static const float2 QUADRO = float2(16, 8);
int2 grande(Texture2D<float4> t) { uint2 d; t.GetDimensions(d.x, d.y); return int2(d.x, d.y / 3 * 2); }     // la prima misura; le altre le stanno sotto
int2 angoloDi(int2 m, uint l) { return l == 0 ? int2(0, 0) : int2(l > 1 ? m.x / 2 : 0, m.y + (l > 2 ? m.y / 4 : 0)); }
groupshared float4 terra8[64];
[numthreads(8, 8, 1)] void Rimbalza(uint3 id : SV_DispatchThreadID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex)      // A0 = la scena illuminata
{
    const int2 m = int2(rett.zw), angolo = int2(griglia.xy) + int2(id.xy) * int2(QUADRO);
    float4 r = 0;
    for (uint i = 0; i < 8; i++)            // due ciuffi di quattro per quattro pixel, come stanno in memoria: a una scheda piccola costa leggere, non contare
    {
        const int2 q = ((angolo + int(i >> 2) * int2(8, 4) + 2) & ~3) + int2(i & 1, (i >> 1) & 1) * 2;
        if (any(q < 0) || any(q >= schermo)) continue;
        const float4 c = C[q + finestra.xy + int2(i >> 1, i) % 2];
        if (c.a < 0.5 && any(c.rgb > 0.008)) r += float4(min(A0.SampleLevel(fermo, float2(q + 1) / schermo, 0).rgb, 6), 1);
    }
    r /= 8;
    terra8[n] = r;
    U0[id.xy] = r;
    GroupMemoryBarrierWithGroupSync();
    for (uint l = 1; l < 4; l++)
    {
        if (any(qui.xy >= (8u >> l))) break;
        r = 0;
        for (uint k = 0; k < (1u << (2 * l)); k++) r += terra8[((qui.y << l) + (k >> l)) * 8 + (qui.x << l) + (k & ((1u << l) - 1))];
        U0[angoloDi(m, l) + ((int2(id.xy) - int2(qui.xy)) >> l) + int2(qui.xy)] = r / (1u << (2 * l));
    }
}
[numthreads(8, 8, 1)] void SfumaRimbalzo(uint3 id : SV_DispatchThreadID)
{
    const int2 m = grande(A0), q = id.xy;
    const uint l = q.y < m.y ? 0 : q.x < m.x / 2 ? 1 : q.y < m.y + m.y / 4 ? 2 : 3;
    const int2 da = angoloDi(m, l), qui = q - da;
    if (any(qui >= (m >> l))) return;
    float4 tot = 0;
    float pesi = 0;
    for (int y = -2; y <= 2; y++)
        for (int x = -2; x <= 2; x++)
        {
            const float w = exp(-0.5 * (x * x + y * y));
            const int2 p = qui + int2(x, y);
            if (all(p >= 0) && all(p < (m >> l))) tot += w * A0[da + p];
            pesi += w;
        }
    U0[q] = tot / pesi;
}
float4 daTerra(float2 c, uint l)        // A4, in quadrati della prima misura
{
    const int2 m = grande(A4);
    return A4.SampleLevel(fermo, (angoloDi(m, l) + clamp(c / (1u << l), 0.5, (m >> l) - 0.5)) / float2(m.x, m.y * 1.5), 0);
}
// fuoriCasa: chi la riceve sta di fuori. Quella accesa dentro una tenda non gli arriva: in mezzo c'è la stoffa, anche se in quel momento non è disegnata
float3 rimbalzo(float2 p, float Z, float3 N, bool fuoriCasa)
{
    const float su = dot(N, SU), h = max(Z / SU_Y, 12 * S);
    const float2 guarda = float2(N.x, SU_Y * N.z - SU_Z * N.y);         // il verso della superficie sul piano: x, verso chi guarda
    const float2 q = float2(p.x, p.y + Z) - finestra.xy + 1.6 * h * (1 + su) * (1 + su) * guarda * float2(1, 0.5);
    const float2 c = ((q + 0.5) * prima.x + prima.yz - griglia.zw) / QUADRO;
    const float l = clamp(log2(h * (0.9 + 0.5 * su) * prima.x / 16), 0, 2.999);
    float4 r = lerp(daTerra(c, uint(l)), daTerra(c, uint(l) + 1), frac(l));
    [branch] if (fuoriCasa && tetti.w > 0 && sottoTetto(float2(p.x, p.y + Z), tetti.w) < 0.5)
    {
        const float2 o = q + finestra.xy, e = h * (0.9 + 0.5 * su) * float2(1, 0.5) + 12 * S;
        r.rgb *= 1 - max(sottoTetto(o, tetti.w), max(max(sottoTetto(o + float2(e.x, 0), tetti.w), sottoTetto(o - float2(e.x, 0), tetti.w)),
            max(sottoTetto(o + float2(0, e.y), tetti.w), sottoTetto(o - float2(0, e.y), tetti.w))));
    }
    // I colori del gioco sono dipinti più scuri del vero, tranne la neve: la terra ne rende di più di quanto dicano, la neve quello che è
    const float3 rende = r.rgb / (0.85 * r.a + 0.15);
    return rende * (2.5 / (1 + 0.85 * dot(rende, float3(0.25, 0.65, 0.10)))) * (0.5 - 0.5 * su) * varia.w;
}
#endif

// Un muro è fatto di pezzi, e la riga di terra di uno finisce spesso più in alto o più in basso di quella del vicino: la stessa lampada stava davanti
// all'uno e dietro all'altro, e la luce si fermava di netto sul taglio (26/12/2026). Succede nei sotterranei, vicino alle lampade appese. Qui si guarda a
// coppie, ai due lati, se il taglio è vicino (lungo un muro in diagonale la riga sale da una parte quanto scende dall'altra: lì non cambia niente), e la
// luce passa piano da quella di uno a quella dell'altro. x: quanto è vicino, 1 sul taglio; y: di quanto è diversa la riga dell'altro; `altra`: dove sta
// Quando fra i due c'è molto di più (il piede di uno è in fondo a una fossa; z), si spegne piano solo la parte illuminata, e l'altra resta com'è
static bool sotto = false;              // solo negli ingressi che finiscono in S: all'aperto non costa niente
#ifndef BANCO
float3 taglio(int2 p, float T, out int4 altra)
{
    altra = 0;
    float3 r = 0;
    const float caso1 = leggera ? 0.5 : ign(grano(p, 1));
    for (uint i = 0; i < 4; i++)
    {
        const int d = max((int)round((4 - i - caso1) * 11 * S), 1);
        const int2 a = max(p - int2(d, 0), disegnato.xy), b = min(p + int2(d, 0), disegnato.zw - 1);
        const float2 t = p.y + float2(G[a].x, G[b].x) - T, l = abs(t);     // da una parte c'è ancora lui, dall'altra il vicino
        const float salto = t.x + t.y, tanto = max(l.x, l.y) - 0.6 * d;
        [branch] if (abs(salto) > 8 * S && min(l.x, l.y) < 0.6 * d + 6 * S && tanto < 420 * S && pieno(C[a].a) && pieno(C[b].a))
        {
            r += float3(0.25, salto, tanto > 140 * S ? 1 : 0);
            altra[i] = l.y > l.x ? d : -d;
        }
        if (i == 0 && r.x == 0) return 0;                   // il più lontano non trova niente: qui di tagli non ce n'è
    }
    r.y /= 4 * r.x;
    return r;
}
// quanta ne arriva di una lampada a un punto che sta su quella riga di terra
float arrivaDa(float4 l, float2 p, float T, float Z, float3 N)
{
    const float dx = l.x - p.x, ds = 2 * (l.y - T), dz = (l.z - Z) / SU_Y, k = (dx * dx + ds * ds * 0.6 + dz * dz) / (l.w * l.w);
    if (k >= 1) return 0;
    const float3 L = float3(dx, -SU_Z * ds + SU_Y * dz, SU_Y * ds + SU_Z * dz) / sqrt(dx * dx + ds * ds + dz * dz + 1);
    return (1 - k) * (1 - k) / (1 + k / 0.16) * saturate((dot(N, L) + 0.12) / 1.12);
}
#endif

#ifndef BANCO
static const float P_PELLE = 0.94;
static const float P_OGNUNO = 0.5;
static const float P_ALPIU = 2.1;
static const float P_MANTO = 1.3;
static const float P_DORO = 0.84;
static const float P_MANTOE = 24.0;
static const float P_MANTOPIU = 1.05;
static const float P_MANTOT = 0.98;
static const float P_ROSSO = 0.26;
static const float P_ROSSO2 = 0.92;
static const float P_STINGE = 0.2;
static const float P_ALPIUN = 1.2;
static const float P_TETTON = 0.52;
static const float P_RESTAN = 0.22;
static const float P_TETTO = 0.72;
static const float P_VERSO = 0.85;
static const float P_FORMA = 1.5;
static const float P_SOTTO = 0.25;
static const float P_SOPRA = 1.3;
static const float P_PIEDI = 0.68;
static const float P_TESTA = 1.1;
static const float P_FREDDO = 0.3;
static const float P_CALDO = 0.1;
static const float P_GIRO = 0.0;
static const float P_BASE = 2.0;
static const float P_STACCO = 1.12;
static const float P_TINTE = 1.05;
static const float P_CIELO = 0.38;
static const float P_SOLE = 3.5;
static const float P_FILOG = 0.7;
static const float P_FILO = 1.7;
static const float P_LAMPADE = 1.35;
static const float P_LUCIDO = 1.0;
static const float P_MOLLE = 0.85;
static const float P_VELO = 0.5;
static const float P_LISCIO = 0.7;
// Quello che un personaggio porta, e lui: il metallo ha un luccichio stretto dentro uno largo e specchia di netto cielo e terra; il cuoio ne ha uno largo e fiacco; la
// stoffa si rischiara sui bordi, dove si vede il pelo; la pelle è appena lucida; i capelli hanno una fascia di luce che gira intorno alla testa, di traverso al
// loro verso, e si rompe ciocca per ciocca. Quello che c'era già (spec, intorno) resta sotto
float pelliccia(float capelli) { return 1 - saturate(abs(capelli - 0.855) * 25 - 0.6); }       // il pelo di una bestia è 0,84-0,87 dappertutto (figures.cpp, ff.hlsl); i capelli di una persona, 1
float3 suaMateria(float3 base, float3 N, float lustro, float metallo, float pelle, float capelli, float chiaro1, float om, float fra1, float3 calda, float3 daSotto)
{
    const float3 L = dirc, H = normalize(L + float3(0, 0, 1)), R = float3(2 * N.z * N.xy, 2 * N.z * N.z - 1);
    const float nh = saturate(dot(N, H)), nl = saturate(dot(N, L)), bordo = pow(1 - saturate(N.z), 3);
    const float cuoio = smoothstep(0.10, 0.24, lustro) * (1 - metallo) * (1 - pelle) * (1 - capelli), panno = (1 - smoothstep(0.08, 0.20, lustro)) * (1 - pelle) * (1 - capelli);
    const float3 tutta = calda + cielo;
    float3 r = 0;
    // metallo
    const float suR = dot(R, SU), specchio = smoothstep(-0.05, 0.35, suR);
    r += metallo * (sole * om * (1.1 * pow(nh, 90) + 0.35 * pow(nh, 14)) * (0.25 + 1.4 * base) + (0.03 + 1.1 * base) * fra1 * (cielo * (1.5 * specchio - 0.5) + sole * (0.30 * specchio * om) + calda * (0.5 * specchio)));
    // cuoio
    r += cuoio * (sole * om * 0.22 * pow(nh, 16) * nl + cielo * 0.10 * smoothstep(0.1, 0.9, suR) * fra1) * (0.12 + 1.3 * base);
    // stoffa
    r += panno * bordo * 0.35 * base * (tutta + sole * (0.6 * om)) * fra1;
    // pelle
    r += pelle * (sole * om * 0.16 * pow(nh, 22) * nl + tutta * bordo * 0.10 * float3(1, 0.75, 0.62)) * (0.10 + base);
    // capelli
    [branch] if (capelli > 0)
    {
        const float3 giu = normalize(SU - N * dot(SU, N) + N * (0.9 * (chiaro1 - 0.35)));
        const float a = dot(giu, H), b = dot(giu, normalize(float3(0, 0.5, 1)));
        r += capelli * (0.10 + 1.5 * base) * (sole * om * (0.55 * pow(saturate(1 - a * a), 26) * saturate(0.3 + nl)) + tutta * (0.30 * pow(saturate(1 - b * b), 14)) * fra1);
        // il pelo di una bestia: un velo largo e morbido, del suo colore appena più dorato, dove guarda il sole e dove guarda il cielo
        r += pelliccia(capelli) * P_MANTO * (0.06 + 1.2 * base) * float3(1.05, 1.0, P_DORO) * (sole * om * (pow(nh, P_MANTOE) * saturate(0.2 + nl)) + cielo * (0.10 * pow(saturate(dot(N, normalize(SU + float3(0, 0, 0.6)))), 5)) * fra1);
    }
    return r;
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
    // Di che cosa è fatto quello che porta (figures.h): da 0, stoffa, a 1, metallo. Il metallo ha i riflessi del suo colore, e specchia quello che ha
    // intorno: il cielo dove guarda in su, la terra dove guarda in giù
    const bool vestito = persona && g.w > 0.31;
    const uint che = vestito ? (uint)max(round((g.w - 0.3) * 256) - 5, 0) : 0;      // ff.hlsl, `stuff`
    const float tanto1 = (che & 31) / 31.0, pelle = (che >> 5) == 1 ? tanto1 : 0, capelli = (che >> 5) == 2 ? tanto1 : 0;
    const float lustro = che < 32 ? tanto1 : 0.08, metallo = smoothstep(0.40, 0.95, lustro), fatto = vestito ? addosso.z : 0;
    float cresce3 = 1;                                      // di quanto il suo colore è più chiaro di prima
    [branch] if (fatto > 0)
    {
        N = normalize(lerp(N, normalize(float3(N.xy * P_FORMA, max(N.z, 0.05))), fatto));
        // Il suo colore ha un po' più di stacco fra chiari e scuri, e tinte più piene: da lì in giù si vede a grandezza di gioco
        const float l1 = dot(base, float3(0.25, 0.65, 0.10));
        cresce3 = lerp(P_BASE, 1.2, saturate(lampade)) * pow(max(l1, 1e-4) / 0.12, P_STACCO - 1) / (1 + 0.6 * l1);
        base = lerp(base, max(lerp(l1.xxx, base, lerp(lerp(P_TINTE, P_PELLE, pelle), P_MANTOT, pelliccia(capelli))), 0) * cresce3, fatto);
    }
    // bagnati, la terra, il legno e la pietra sono più scuri e lucidi: di più dove l'acqua si posa, meno sui muri; la neve no
    float w = 0, lustra = 1, punta = 90, velo = 0.5, specchia = 0;     // quanto luccica, quanto è stretto il riflesso, quanto cielo ci si specchia; quanto è uno specchio
    if (bagnato > 0 && !alcoperto(p, g))
    {
        w = bagnato * (g.w > 0.9 ? 1 : 1 - alChiuso(float2(p.x, T))) * (1 - smoothstep(0.30, 0.55, morbida(A3, uv).w)) * (1 - saturate(g.z))
            * (persona ? lerp(0.4, P_MOLLE, fatto) : lerp(1, 0.25 + 0.75 * saturate(dot(N, SU) * 1.25), ogg));
        float scuro = 0.20;
        // Il terreno, secondo di che cosa è fatto lì (render/cliffs.h): il selciato è uno specchio opaco; la terra e la sabbia l'acqua se la
        // bevono, e si scuriscono di più; l'erba quasi niente. Fra un rombo e l'altro sfuma
        [branch] if (ogg < 0.01 && !persona)
        {
            float liscio = 0;
            for (uint i = 0; i < 4; i++)
                liscio += 0.25 * saturate(-Dipinto.SampleLevel(fermo, uv + float2(i & 1 ? 1 : -1, i & 2 ? 0.5 : -0.5) * (7 * S / dim), 0).z);
            if (liscio > 0)
            {
                const float verde = saturate((c.g - max(c.r, c.b)) * 9);
                liscio *= 1 - 0.7 * verde;
                scuro = lerp(lerp(0.30, 0.34, liscio), 0.12, verde);
                lustra = lerp(0.20, 1.6, liscio);
                punta = lerp(50, 110, liscio);
                velo = lerp(0.15, 0.85, liscio);
                specchia = w * smoothstep(0.40, 0.90, liscio);
            }
        }
        [branch] if (fatto > 0)
        {
            // Chi è bagnato: la stoffa beve e si fa scura e piena, i capelli di più, il cuoio meno; il metallo e la pelle restano com'erano, con l'acqua sopra
            const float beve = (1 - metallo) * (1 - 0.75 * pelle) * lerp(1, 0.55, smoothstep(0.10, 0.24, lustro) * (1 - capelli));
            base = lerp(base, pow(base, 1 + 0.22 * w * beve) * (1 - 0.34 * w * beve), fatto);
            scuro *= 1 - fatto;
            punta = 60;
            lustra = 0.35 + 0.45 * max(pelle, max(capelli, smoothstep(0.10, 0.24, lustro)));
        }
        base = pow(base, 1 + 0.15 * w * (persona ? 1 - fatto : 1)) * (1 - scuro * w - 0.40 * (ogg < 0.01 ? saturate(g.w * 5) : 0));
    }
#else
    static const float w = 0, lustra = 1, punta = 90;
#endif
    // cielo: chi guarda in su ne prende di più; vicino a terra e agli oggetti meno
    float su = clamp(0.62 + 0.38 * dot(N, float3(0, SU_Y, SU_Z)), 0.2, 1);
    float4 m8 = A1.SampleLevel(fermo, uv, 0);
    float ao = lerp(1 - 0.75 * clamp(m8.x * 1.6, 0, 0.8), 1 - 0.45 * exp(-Z / (9 * S)), ogg);
#ifndef BANCO
    // quella larga comincia dove finisce quella stretta: vale la più scura delle due, non tutte e due. Dove il cielo è coperto da ogni parte (la terra fra
    // le rocce) non scende oltre la metà: i sassi disegnati con la roccia, che quest'ombra non la prendono, sembrerebbero accesi
    [branch] if (volta.x > 0)
    {
        const float visto = Scoperto.SampleLevel(fermo, uv, 0);
        ao = min(ao, 1 - 0.5 * volta.x * (1 - visto * visto));
    }
#endif
    // cavità: dove il rilievo si chiude (fughe tra tegole e pietre)
    float2 e = 1.3 * px;
    float2 n00 = Nt.SampleLevel(fermo, uv - e, 0).xy, n11 = Nt.SampleLevel(fermo, uv + e, 0).xy;
    float2 n10 = Nt.SampleLevel(fermo, uv + float2(e.x, -e.y), 0).xy, n01 = Nt.SampleLevel(fermo, uv + float2(-e.x, e.y), 0).xy;
    float conv = ((n10.x + n11.x - n00.x - n01.x) - (n01.y + n11.y - n00.y - n10.y)) / 5.2;
    float cav = 1 + (clamp(1 + 0.55 * clamp(conv * 3, -1, 0.35), 0.35, 1.2) - 1) * rilievo;
    float3 luce = cielo * su * ao * cav * lerp(1.0, 1.45, ogg);
#ifndef BANCO
    const float3 daSotto = varia.w > 0 ? rimbalzo(p, Z, N, !(g.w < -1.5 || g.z < -0.5)) : 0;
    luce += daSotto * cav;
#endif
    float om = A0.SampleLevel(fermo, uv, 0).x, intera1 = om;
#ifndef BANCO
    float suo1 = 1, fra1 = 1, filo1 = 0;                    // quanto è sul bordo; quanto sole gli lasciano le sue braccia, il mantello, chi gli sta davanti; quanto cielo fra una parte e l'altra
    float4 qui = sagome.x > 0 ? Addosso1[id.xy] : float4(1, 1, 0, 0);
    [branch] if (persona)
    {
        // Lui e i pixel intorno: da un fotogramma all'altro chi cammina cade un po' più in qua o in là, e con un pixel solo gli orli gli brulicavano addosso
        [branch] if (sagome.x > 0)
        {
            float2 sue; Addosso1.GetDimensions(sue.x, sue.y);
            const float2 a = (id.xy + 0.5) / sue, d = P_LISCIO / sue;
            qui.xyz = 0.25 * (Addosso1.SampleLevel(fermo, a + d, 0).xyz + Addosso1.SampleLevel(fermo, a - d, 0).xyz + Addosso1.SampleLevel(fermo, a + float2(d.x, -d.y), 0).xyz
                + Addosso1.SampleLevel(fermo, a + float2(-d.x, d.y), 0).xyz);
        }
        filo1 = qui.z * addosso.w;
        suo1 = lerp(1, qui.x, addosso.x);
        fra1 = lerp(1, qui.y, addosso.y);
        luce *= fra1;
    }
#endif
#ifndef BANCO
    // Fumo e polvere stanno per aria: l'orlo dell'ombra di una roccia, che hanno dietro, li tagliava in due come carta. Prendono il sole che c'è in media lì intorno.
    // (nt.w, daSe: 1 su 7 è un disegno che si muove, 3 il segno sopra una testa)
    const float quanto = saturate(-nt.w) * 7, perAria = persona || abs(quanto - 3) < 0.1 ? 0 : smoothstep(1.5, 4.5, quanto);
    [branch] if (perAria > 0)
    {
        float intorno = 0;
        [loop] for (uint k = 0; k < 20; k++)
        {
            float sn, cs;
            sincos(2.39996 * k, sn, cs);
            intorno += A0.SampleLevel(fermo, uv + float2(cs, 0.8 * sn) * (75 * S * sqrt((k + 0.5) / 20)) * px, 0).x;
        }
        om = lerp(om, intorno / 20, perAria);
        intera1 = om;
    }
#endif
#ifndef BANCO
    float sopra = 0, perso = 0;                             // quanto gli sta vicino qualcuno, dritto sopra; quanto sole gli toglie
    [branch] if (sagome.x > 0 && ogg < 1)
    {
        const float4 stesa = Stese.SampleLevel(fermo, uv, 0) * (1 - ogg);
        const float toglie = saturate(stesa.x + stesa.y + stesa.z);
        luce *= 1 - 0.22 * toglie * om;                     // chi gli sta davanti gli copre anche un po' di cielo; dov'è già ombra no, se no si vedrebbe la sagoma
        perso = om * toglie;
        om -= perso;
        intera1 = min(intera1, om);
        sopra = saturate(1.5 * max(stesa.w, leggera ? 0.7 * stesa.x : 0));
    }
#endif
    om = lerp(om, 1, 0.35 * ogg);
#ifndef BANCO
    om *= suo1;
    const float dietro1 = 1 - P_ALONE * addosso.y * qui.w;  // chi gli sta davanti gli copre il cielo
    luce *= dietro1;
    om *= 0.5 + 0.5 * dietro1;
    // al piede di quello che ci poggia la terra è più scura, anche al sole: un filo, che lo tiene fermo dov'è
    const float tocca = max(varia.w > 0 ? (1 - ogg) * smoothstep(0.03, 0.60, Piede.SampleLevel(fermo, uv, 0)) * varia.w : 0, sopra);
    om *= 1 - 0.55 * tocca;
    luce *= 1 - 0.50 * tocca;
#endif
    float giro = lerp(0.06, 0.34, ogg), ndl = saturate((dot(N, dirc) + giro) / (1 + giro));
    ndl = lerp(0.80, ndl, rilievo);
    float nube = lerp(1, 0.72 + 0.28 * saturate((nuvole(posto(p) + float2(tempo * 26, tempo * 9), 900) - 0.35) * 4), nubi);
#ifndef BANCO
    // Chi è vivo ha più forma: il sole conta di più e il cielo di meno. Sulla pelle la luce passa sotto e sbuca più in là, più rossa
    float3 ndl3 = ndl;
    const float3 era3 = luce;
    [branch] if (fatto > 0)
    {
        // Dove il sole arriva il cielo conta la metà, così il lato in ombra è in ombra davvero; dove non arriva no, se no sarebbe più scuro di quello che ha intorno
        // Il cielo è più chiaro dalla parte del sole (P_VERSO): anche all'ombra e sotto le nuvole ognuno ha un lato chiaro e uno scuro
        const float su1 = dot(N, SU), sole1 = intera1 * nube * (1 - 0.6 * saturate(lampade));
        luce = lerp(luce, (cielo * (lerp(1.0, P_CIELO, sole1) * lerp(P_SOTTO, P_SOPRA, saturate(0.5 + 0.5 * su1)) * max(1 + P_VERSO * dot(N, dirc) - 0.35 * P_VERSO, 0.28)) * lerp(1, float3(0.80, 0.97, 1.28), P_FREDDO * sole1 * (1 - 0.5 * pelle)) * ao + 0.7 * daSotto) * (cav * pow(fra1, 1.6)), fatto);
        const float3 avvolge = float3(P_ROSSO, 0.23, 0.19);
        ndl3 = lerp(ndl, lerp(saturate((dot(N, dirc) + P_GIRO) / (1 + P_GIRO)), saturate((dot(N, dirc) + avvolge) / (1 + avvolge)), pelle) * lerp(P_SOLE, 1.35, saturate(lampade)), fatto);
        ndl3 *= lerp(1, pow(max(suo1, 1e-3), float3(P_ROSSO2, 1.02, 1.08)) / max(suo1, 1e-3), pelle * fatto * step(1e-3, suo1));
        // Dai piedi alla testa: vicino a terra il cielo è coperto da tutto quello che c'è intorno, le spalle e il viso lo vedono intero
        const float alto2 = lerp(1, lerp(P_TESTA, P_PIEDI, exp(-Z / (22 * S))), fatto);
        luce *= alto2;
        ndl3 *= alto2 * lerp(1, float3(1.07, 1.0, 0.88), P_CALDO * fatto * (1 - pelle));
    }
#endif
    float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b));
    float luc = lucido * (0.25 + 0.75 * (1 - saturate((hi - lo) / (hi + 0.05) * 1.6)));
#ifndef BANCO
    if (vestito) luc = lucido * (0.20 + 0.80 * lustro + 1.6 * metallo);
#else
    static const float metallo = 0;
#endif
    luc = lerp(luc, lustra, 0.75 * w);
    luc *= smoothstep(0.01, 0.05, hi);                      // sul vuoto nero sotto terra non luccica niente
    float3 spec = sole * pow(saturate(dot(N, normalize(dirc + float3(0, 0, 1)))), lerp(lerp(28, punta, w), 44, metallo)) * om * luc * lerp(0.55, 1.6, w);
    float3 calda = 0, forte1 = 0, giunta = cielo;           // giunta: la luce che arriva qui, senza il rilievo
    [branch] if (lampade > 0)
    {
        uint2 resta = lampadeQui(id.xy);
#ifndef BANCO
        const bool fuoriCasa = !(g.w < -1.5 || g.z < -0.5);
        float tenda = -1;                                   // quanto si è in una tenda: si guarda solo se una lampada lo chiede
        float3 vicino = 0;                                  // il taglio fra due pezzi di muro
        int4 altra = 0;
        [branch] if (sotto && any(resta != 0) && ogg > 0.99 && !persona) vicino = taglio(p, T, altra);
#endif
        [loop] for (; any(resta != 0);)
        {
            const uint i = prossima(resta);
#ifndef BANCO
            float arriva = 1;
            [branch] if (fuoriCasa && restaIn(i) > 0)
            {
                if (restaIn(i) == 1) continue;
                [branch] if (tenda < 0) tenda = nellaTenda(float2(p.x, T));
                arriva = tenda;
                if (arriva <= 0) continue;
            }
#endif
            float4 l = LAMPADA(i);
            float dx = l.x - p.x, ds = 2 * (l.y - T), dz = (l.z - Z) / SU_Y, r2 = dx * dx + ds * ds * 0.6 + dz * dz, R2 = l.w * l.w;
#ifdef BANCO
            if (r2 >= R2) continue;
#else
            if (r2 >= R2 && !(sotto && vicino.x > 0)) continue;
            r2 = min(r2, R2);
#endif
            const float4 suo = SUA(i);
            float att = (1 - r2 / R2) * (1 - r2 / R2) / (1 + r2 / (0.16 * R2)) * suo.w;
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
#ifndef BANCO
            o *= arriva;
#endif
            const float3 tinge = suo.rgb;
            float mia = att * saturate((dot(N, L) + 0.12) / 1.12) * o;
#ifndef BANCO
            [branch] if (sotto && vicino.x > 0)
            {
                float buio = 0;
                for (uint k = 0; k < 4; k++)
                    if (altra[k] != 0) buio += i < (leggera ? 8 : 16) ? OL.SampleLevel(fermo, float3(uv + float2(altra[k] * px.x, 0), i), 0) : 1;
                const float sua1 = arrivaDa(l, p, T + vicino.y, Z + vicino.y, N) * suo.w * arriva * buio / (4 * vicino.x), prima1 = mia;
                mia = vicino.z > 0 ? lerp(mia, min(mia, sua1), vicino.x) : lerp(mia, sua1, 0.5 * vicino.x);
                o *= min(1, mia / max(prima1, 1e-5));       // il luccichio si spegne con lei
            }
#endif
            float3 sua = tinge * (mia * 7.2);
            calda += sua;
            giunta += tinge * (att * o * 7.2);
            forte1 = max(forte1, sua);
#ifndef BANCO
            // Sul selciato bagnato la fiamma si allunga verso chi guarda, rotta dalle pietre; dove la lampada non arriva più è già sfumata, se no finiva con una riga
            [branch] if (specchia > 0)
            {
                const float2 d = float2(dx - 60 * S * N.x, p.y - l.y - l.z);
                spec += tinge * (specchia * STRISCIA * suo.w * o * smoothstep(0, 0.45, 1 - r2 / R2) * exp(-abs(d.x) / (13 * S) - (d.y < 0 ? -d.y / (0.55 * l.z + 8 * S) : d.y / (0.40 * l.z + 8 * S))));
            }
#endif
            spec += tinge * (att * pow(saturate(dot(N, normalize(L + float3(0, 0, 1)))), lerp(lerp(24, 7 * punta / 9, w), 34, metallo)) * o * luc * lerp(5.0, 14.0, w));
        }
    }
#ifndef BANCO
    calda = forte1 + 0.40 * (calda - forte1);               // tante candele insieme non fanno giorno: l'occhio si abitua
    if (persona) calda *= (1 + (P_LAMPADE - 1) * fatto) / (1 + 0.55 * max(calda.r, max(calda.g, calda.b)));       // accanto a un lampione non bruciano
    if (vetro > 0 && quanti.z > 0)
    {
        const float3 M = float3(N.x, SU_Y * N.z - SU_Z * N.y, dot(N, SU));
        float esce = 0, aperta = 0;                         // aperta: quella che esce dalla casa in cui si è entrati
        float2 colma = 0;                                   // sul suo pavimento e sul gradino
        [loop] for (uint resta = portiQui(id.xy); resta; resta &= resta - 1)
        {
            const uint i = firstbitlow(resta);
            const float da = daVano(i, p + 0.5, Z, M, g, pieno(c.a), colma);
            esce += da;
            aperta += vani[2 * i + 1].w < 0 ? da : 0;
        }
        aperta += colma.y;
        const float forza = min(vetro, 1) * SOGLIE;
        const float3 porte = ACCESO * (forza * esce);
        // Di quella casa il tetto e il davanti non si disegnano, e con loro se n'andava l'ombra che fanno lì in terra: il cielo e la luna ci arrivavano
        // e scolorivano questa luce. Dove cade, l'ombra resta; ma non toglie mai più di quello che la porta dà, se no al tramonto si vedrebbe una macchia
        [branch] if (aperta > 0)
        {
            const float resta1 = 1 - saturate(0.6 * forza * aperta / (0.45 * max(luce.r, max(luce.g, luce.b)) + om * max(sole.r, max(sole.g, sole.b)) + 1e-4));
            luce *= lerp(0.55, 1, resta1);
            om *= resta1;
            intera1 *= resta1;
        }
        calda = max(calda + porte, ACCESO * (forza * colma.x));
        giunta += porte;
    }
#endif
    om += (1 - om) * 0.75 * saturate(max(calda.r, max(calda.g, calda.b)) / 1.6);
#ifndef BANCO
    if (persona) calda *= lerp(1, fra1, 0.6);
    luce += sole * (ndl3 * (om * nube));
    [branch] if (fatto > 0)
    {
        // Il lato in ombra si scurisce quanto vuole; quello al sole non si schiarisce oltre un tanto (P_ALPIU) rispetto a com'era: il dorso di un cavallo
        // sauro diventava un'arancia e i capelli biondi bianchi
        const float3 K3 = float3(0.25, 0.65, 0.10);
        // Con la neve per terra è già tutto chiaro: quello che è chiaro addosso a qualcuno, capelli, lame, il metallo con la neve sopra, lì non lo diventa di più
        const float pallido3 = smoothstep(0.30, 0.60, dot(c.rgb, K3)) * (1 - smoothstep(0.15, 0.45, max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)))), neve3 = saturate(manto) * pallido3;
        const float piu3 = dot(luce, K3) * cresce3 / max(dot(era3 + sole * (ndl * om * nube), K3), 1e-4) - 1, tetto3 = lerp(lerp(lerp(P_ALPIU, P_ALPIUN, neve3), P_MANTOPIU, pelliccia(capelli)), 4, saturate(lampade)) - 1;
        if (piu3 > 0) luce *= lerp(1, (1 + tetto3 * (1 - exp(-piu3 / tetto3))) / (1 + piu3), fatto);
    }
#else
    luce += sole * (ndl * om * nube);
#endif
#ifndef BANCO
    // Al chiaro di luna l'ombra di qualcuno tiene il colore che ha intorno e perde solo luce: sulla neve restava la lucina dell'eroe, e pareva una macchia marrone
    [branch] if (perso * lampade > 0)
    {
        const float3 W = float3(0.30, 0.58, 0.12), tutta = luce + calda + sole * (ndl * perso * nube);
        luce = lerp(luce, max(tutta * (dot(luce + calda, W) / max(dot(tutta, W), 1e-5)) - calda, 0), saturate(lampade));
    }
    // al chiaro di luna le cose chiare non abbagliano: la neve resta la più chiara, ma è notte; di giorno basta un terzo, perché se ne
    // veda il disegno. Conta quanto è chiaro il posto più del singolo punto, se no la neve si appiattisce
    float chiaroQui = 0.3 * dot(base, float3(0.25, 0.65, 0.10)) + 0.7 * morbida(A3, uv).w;
    luce *= lerp(1, min(1, 1.35 / (1 + 3.5 * chiaroQui)), max(lampade, 0.35 + 0.25 * neviga));
#endif
    // l'erba e le foglie restano verdi anche sotto il sole basso: lì la luce conta per quanto è forte più che per il colore
    const float verde = saturate((c.g - max(c.r, c.b)) * 6) * saturate(2 - 2 * lampade);
    luce = lerp(luce, dot(luce, float3(0.30, 0.58, 0.12)).xxx, 0.45 * verde);
    float3 fuori = lerp(dot(base, float3(0.25, 0.65, 0.10)).xxx, base, colori) * luce + base * calda + spec * lerp(0.10 + 0.55 * base, 0.05 + 1.5 * base, metallo);
#ifndef BANCO
    [branch] if (metallo > 0)
    {
        const float alto = 2 * N.z * dot(N, SU) - SU_Z;     // dove va a finire lo sguardo, riflesso
        const float3 intorno = lerp(0.30 * cielo + daSotto, lerp(cielo, riflesso, 0.5) * 1.5 + sole * (0.25 * om), smoothstep(-0.35, 0.60, alto));
        fuori = lerp(fuori, 0.70 * fuori + 1.1 * base * intorno * cav, metallo);
    }
    // il velo d'acqua specchia un poco il cielo; sul terreno riempie il rilievo più fine
    if (w > 0)
        fuori += lerp(cielo, riflesso, 0.5) * (w * ao * velo * min(0.02 + 0.98 * pow(1 - saturate(normalize(lerp(SU, N, lerp(lerp(0.30, 0.62, specchia), 0.70, ogg))).z), 5), 0.16 + 0.08 * specchia));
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
        fuori += (0.35 * base + 0.03 * (1 - fatto)) * (orlo * (1 - 0.5 * fatto)) * (cielo * 1.1 + sole * (1.6 * lato * om) + calda * 0.5);
        [branch] if (fatto > 0) fuori += suaMateria(base, N, lustro, metallo, pelle, capelli, dot(c.rgb, float3(0.3, 0.59, 0.11)), om, fra1, calda, daSotto) * (P_LUCIDO * fatto);
        [branch] if (fatto > 0 && w > 0)
        {
            // L'acqua che gli cola addosso: dove il suo riflesso va in alto ci sta il cielo, sulle spalle, sulla testa e sul bordo
            const float alto1 = 2 * N.z * dot(N, SU) - SU_Z;
            fuori += lerp(cielo, riflesso, 0.5) * (fatto * w * P_VELO * fra1 * smoothstep(0.30, 0.95, alto1) * (0.10 + 0.90 * pow(1 - saturate(N.z), 3)));
        }
        [branch] if (addosso.w > 0)
        {
            // La luce di dietro, da sopra la spalla e dalla parte opposta al sole: il cielo che chi guarda non vede
            fuori += (1.1 * base + 0.018) * (lerp(P_FILOG, P_FILO, saturate(lampade)) * filo1) * (cielo * 1.5 + sole * 0.45 + calda * 0.6);
        }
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
#ifndef BANCO
    const float mosso = floor(saturate(-nt.w) * 7 + 0.5);   // per Accumula: quanto il pixel si muove da sé, a settimi (il 5 è dell'acqua)
    // Il segno sopra la testa di uno (luce.h, kSign: 3) la luce del suo lampo non la prende: lampeggia solo quella (Aria), e lui sotto resta sempre uguale
    if (fuoco > 0 && mosso != 3)
#else
    if (fuoco > 0)                                          // la luce di lava e fuochi intorno: accanto a un lago di lava non brucia tutto
#endif
    {
        const float4 vicino = morbida(Fl, uv);
        float3 arde = Fu.SampleLevel(fermo, uv, 0).rgb * 2.4 + vicino.rgb * 5;
        const float tanto = max(arde.r, max(arde.g, arde.b)), rogo = vicino.a;
        [branch] if (rogo > 0)                              // un prato lo illumina d'arancio, non di verde limone
        {
            const float verde = arde.g;
            arde = tanto * pow(arde / max(tanto, 1e-6) * lerp(1, BRACE, rogo), 1 + 2 * rogo);
            arde.g = max(arde.g, min(verde, 0.24 * tanto));
        }
        giunta += arde * fuoco;
#ifndef BANCO
        // Un personaggio la prende da dove viene: si guarda da che parte la luce sfocata cresce. Un falò, una magia, la spada che brilla in mano gli fanno un lato
        // chiaro e uno scuro, e il metallo luccica del loro colore
        float3 riluce = 0;
        [branch] if (fatto > 0 && tanto > 0.004)
        {
            const float2 vic = 18 * S * px, lon = 56 * S * px;
            const float3 K = float3(0.4, 0.4, 0.2);
            const float4 a1 = float4(dot(Fu.SampleLevel(fermo, uv + float2(vic.x, 0), 0).rgb, K), dot(Fu.SampleLevel(fermo, uv - float2(vic.x, 0), 0).rgb, K),
                dot(Fu.SampleLevel(fermo, uv + float2(0, vic.y), 0).rgb, K), dot(Fu.SampleLevel(fermo, uv - float2(0, vic.y), 0).rgb, K));
            const float4 b1 = leggera ? 0 : float4(dot(morbida(Fl, uv + float2(lon.x, 0)).rgb, K), dot(morbida(Fl, uv - float2(lon.x, 0)).rgb, K),
                dot(morbida(Fl, uv + float2(0, lon.y)).rgb, K), dot(morbida(Fl, uv - float2(0, lon.y)).rgb, K));
            const float4 t = a1 * 2.4 + b1 * 5;
            const float2 cresce = float2(t.x - t.y, t.z - t.w) / max(dot(t, 0.25), 1e-4);
            const float quanto1 = length(cresce);
            const float2 v = cresce / max(quanto1, 1e-4);
            const float3 L = normalize(float3(v.x, -SU_Z * 1.2 * v.y + SU_Y * 0.30, SU_Y * 1.2 * v.y + SU_Z * 0.30));
            const float sicuro = saturate(1.5 * quanto1) * fatto;
            arde *= lerp(1, (0.18 + 1.9 * saturate((dot(N, L) + 0.22) / 1.22)) * lerp(1, fra1, 0.7), sicuro);
            riluce = arde * (sicuro * (0.06 + 0.5 * lustro + 1.4 * metallo) * pow(saturate(dot(N, normalize(L + float3(0, 0, 1)))), lerp(18, 40, metallo)) * (0.10 + 1.3 * base));
        }
        fuori += (base * arde + riluce) * (fuoco / (1 + lerp(0.28, 0.45, rogo) * tanto));
#else
        fuori += base * arde * (fuoco / (1 + lerp(0.28, 0.45, rogo) * tanto));
#endif
    }
#ifdef BANCO
    U0[id.xy] = float4(fuori, 1);
#else
    [branch] if (fatto > 0)
    {
        const float alto3 = max(fuori.r, max(fuori.g, fuori.b)) * esposizione, resta3 = lerp(lerp(0.28, 0.60, metallo), P_RESTAN, saturate(manto)), tetto2 = lerp(P_TETTO, P_TETTON, saturate(manto));
        if (alto3 > tetto2)
        {
            // ... e lì ogni colore si ferma anche per conto suo (P_OGNUNO), come su una pellicola: l'arancio schiarito tende al giallo. Stinto verso il
            // grigio (1/1/2027) diventava rosa: i capelli del gladiatore, il dorso di un cavallo sauro
            const float meno3 = lerp(1, (tetto2 + resta3 * (1 - exp((tetto2 - alto3) / resta3))) / alto3, fatto);
            const float3 x3 = fuori * esposizione, suoi3 = lerp(x3, tetto2 + min(x3 - tetto2, resta3 * (1 - exp(-max(x3 - tetto2, 0) / resta3))), fatto);
            fuori = lerp(lerp(dot(fuori, float3(0.25, 0.65, 0.10)) * float3(1.04, 1.0, 0.80), fuori, 1 - P_STINGE * (1 - meno3)) * meno3, suoi3 / max(esposizione, 1e-3), P_OGNUNO);
        }
    }
#ifdef MOSTRA_CHE
    if (persona) fuori = float3(pelle, capelli, lustro) * 0.5 / esposizione;
#endif
    // ... e dopo la virgola quanta luce arriva qui
    float arriva = dot(giunta + sole * (intera1 * nube), float3(0.25, 0.65, 0.10)) * esposizione;
    U0[id.xy] = float4(fuori, mosso - (mosso == 5) + min(arriva / (1 + arriva), 0.99));
#endif
    U1[id.xy] = min(luce + calda, 6);
}
[numthreads(8, 8, 1)] void Illumina(uint3 id : SV_DispatchThreadID) { faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiIllumina(id); }
#ifndef BANCO
[numthreads(8, 8, 1)] void IlluminaA(uint3 id : SV_DispatchThreadID) { asciutto(); faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaLA(uint3 id : SV_DispatchThreadID) { leggera = true; asciutto(); faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaS(uint3 id : SV_DispatchThreadID) { sotto = true; asciutto(); faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaLS(uint3 id : SV_DispatchThreadID) { leggera = true; sotto = true; asciutto(); faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaG(uint3 id : SV_DispatchThreadID) { giorno(); faiIllumina(id); }
[numthreads(8, 8, 1)] void IlluminaLG(uint3 id : SV_DispatchThreadID) { leggera = true; giorno(); faiIllumina(id); }
#endif

// ------------------------------------------------------------------------------------------------ acqua
// La pendenza dell'acqua in un punto del suo piano (x a destra, y verso chi guarda, in pixel 2x). Somma di onde a cresta: cime strette
// e conche larghe (esponenziale di un seno), da tre metri a una mano; ognuna sposta quelle più corte, così il disegno non si ripete.
// Quelle più fitte dei pixel dello schermo si spengono. Una va e la seguente torna: l'acqua si muove sul posto, come quella dipinta del gioco,
// che non ha un verso (tranne una). Tutte dalla stessa parte, metà dei fiumi sembrava risalire.
// I versi: tutti verso chi guarda, chi più a destra e chi più a sinistra; le più lunghe sono più basse, e mai due vicine dalla stessa parte: viste
// da lontano facevano righe
static const float VERSI[13] = { 1.52, 0.98, 2.13, 1.27, 1.86, 0.80, 2.36, 1.57, 1.10, 2.02, 1.40, 0.91, 2.22 };
float2 pendio(float2 p)
{
    float2 s = 0;
    float lungo = 310, peso = 1;
    // Le creste piegano, larghe e strette: dritte, viste da lontano, facevano righe, e al sole basso una trama come di tela
    p += 80 * (float2(nuvole(p + 211, 420), nuvole(p + 87, 420)) - 0.5) + 34 * (float2(nuvole(p + 31, 85), nuvole(p + 317, 85)) - 0.5);
    float raffica = 1.0 + 1.54 * (incrocio(p, float2(14, 9), 170) - 0.5);      // chiazze di vento e chiazze ferme
    for (uint i = 0; i < 13; i++)
    {
        float2 d;
        sincos(VERSI[i], d.y, d.x);
        d *= i & 1 ? -1 : 1;
        float k = 6.2832 / lungo, f = dot(p, d) * k + tempo * 17 * sqrt(k) + i * 1.9;
        float c = exp(1.4 * (sin(f) - 1)) * 1.4 * cos(f);
        s += d * (c * peso * min(0.45 + 0.14 * i, 1) * saturate(lungo * MEZZO / 4 - 1));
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

// Quello che si specchia si cerca all'insù, un passo dopo l'altro: gli intervalli si toccano, non serve grana. k: quanto sta in alto da terra quello che
// quel passo può trovare. Quasi tutti cadono nel vuoto: Specchi dice, per ogni quadretto di 16 pixel, quali possono trovare qualcosa (un bit per uno),
// da a che altezza sta quello che c'è lassù (Fasce)
#define PASSI (leggera ? 24u : 46u)
float passo_(uint j) { return S * exp2(j * (7.8454901 / PASSI)); }       // fino a 230
float2 sposta(float k) { return float2(3 * MEZZO + 0.22 * k, 2 * MEZZO + 0.10 * k); }     // di quanto le onde muovono l'immagine, per una pendenza di uno
static const float2 PENDENZA = float2(0.6, 2.6);        // le più ripide: una su diecimila
#ifdef BANCO
uint2 passiQui(uint2 q) { return leggera ? uint2(0xffffff, 0) : uint2(0xffffffff, 0x3fff); }
#else
void faiSpecchi(uint3 id)               // A0 = le altezze di Fasce
{
    const int2 da = finestra.xy + int2(id.xy) * LATO, a = min(da + LATO, finestra.zw) - 1, d2 = int2(dim + 1) / 2;
    if (any(da >= finestra.zw)) return;
    uint2 quali = 0;
    for (uint j = 0; j < PASSI; j++)
    {
        const float k = passo_(j);
        const float2 onda = PENDENZA * sposta(k) + 1;
        const int2 q0 = int2(clamp(da.x - onda.x, disegnato.x, disegnato.z - 1), da.y - 2 * k - onda.y);
        const int2 q1 = int2(clamp(a.x + onda.x, disegnato.x, disegnato.z - 1), a.y - 2 * k + onda.y) + 1;
        if (q1.y < disegnato.y) break;
        const int lato = max(q1.x - q0.x, q1.y - q0.y);
        const uint l = lato > 64 ? 3 : lato > 32 ? 2 : lato > 16 ? 1 : 0;
        const int2 c0 = max(q0, 0) >> (4 + l), c1 = min(q1 >> (4 + l), quadretti(d2, l) - 1), qui = dovSta(d2, l);
        const float2 alto = k + float2(-1, 1) * (onda.y + max(3 * S, 0.06 * k) + 1);
        bool trova = false;
        [loop] for (int y = c0.y; y <= c1.y && !trova; y++)
            [loop] for (int x = c0.x; x <= c1.x && !trova; x++)
            {
                const float2 f = A0[qui + int2(x, y)].xy;
                trova = f.x < alto.y && f.y > alto.x;
            }
        if (trova) quali |= uint2(j < 32 ? 1u << j : 0, j < 32 ? 0 : 1u << (j - 32));
    }
    UR[id.xy] = uint4(quali, 0, 0);
}
[numthreads(8, 8, 1)] void Specchi(uint3 id : SV_DispatchThreadID) { faiSpecchi(id); }
[numthreads(8, 8, 1)] void SpecchiL(uint3 id : SV_DispatchThreadID) { leggera = true; faiSpecchi(id); }
uint2 passiQui(uint2 q) { return Quali[q / LATO].xy; }
#endif

#ifndef BANCO
// ------------------------------------------------------------------------------------------------ dove un disegno si apre davanti all'eroe
// La luce di quello che c'è dietro e quella del disegno possono essere lontane: la notte il selciato sotto un lampione, e il tetto al buio. Di ogni pixel
// se ne sa una sola, e dove si passava dall'uno all'altro si vedeva un cerchio, come appoggiato sopra. Tutte e due, senza il colore, si raccolgono a 1/8
// (Varchi), si allargano dove non si sanno e in Acqua si mescolano quanto si vede dell'uno e dell'altro
// Sul confine, dove la forma che si vede smette di essere quella di uno e comincia quella dell'altro, l'ombra, che è a metà misura, e le cavità prendono
// un po' di tutti e due: lì la luce di un pixel non è di nessuno
bool confine(Texture2D<float4> rilievo_, Texture2D<float4> forma_, int2 p, bool suo)
{
    bool r = false;
    for (uint i = 0; i < 4; i++)
    {
        const int2 k = p + int2(GIRO[i] * 3);
        r = r || (apre(forma_[k]) != suo && (!suo || rilievo_[k].w < 0.985));
    }
    return r;
}
[numthreads(8, 8, 1)] void Varchi(uint3 id : SV_DispatchThreadID)        // A0 = la scena illuminata, A1 e A2 il rilievo e la forma come sono disegnati
{
    const int2 q = int2(id.xy) + int2(rett.xy);
    if (any(q >= int2(rett.zw))) return;
    float2 d; U0.GetDimensions(d.x, d.y);
    float4 dietro_ = 0, davanti = 0;
    [branch] if (quantoResta(q * 8 + 4 + finestra.xy) < 0.9999)
        for (uint i = 0; i < 16; i++)
        {
            const int2 s = q * 8 + 2 * int2(i & 3, i >> 2) + int2(i >> 2 & 1, i & 1), p = s + finestra.xy;
            const float tipo = A2[p].z;
            // Chi ci sta dietro ha la luce sua, i vetri accesi pure
            if (any(s >= schermo) || (tipo > 2.2 && tipo < 2.5) || Nt[p].w > 0.02) continue;
            const float4 l = float4(min(A0[s].rgb / max(pow(C[p].rgb, 2.2 * alza), 0.02), 8), 1);
            const bool suo = apre(A2[p]);
            if ((!suo && tipo > 1.5 && A1[p].w > 0.985) || confine(A1, A2, p, suo)) continue;
            if (suo) davanti += l; else dietro_ += l;
        }
    U0[q] = dietro_ / 16;
    U0[q + int2(int(d.x) / 2, 0)] = davanti / 16;
}
// Una delle due luci: da vicino dove si sa, da lontano dove no. A2 e A3: strette e larghe, dietro a sinistra e davanti a destra
float4 luceVarco(float2 qui, float lato)
{
    float2 d; A2.GetDimensions(d.x, d.y);
    const float mezzo = 0.5 * d.x;
    const float2 dove = float2(clamp(qui.x / 8, 0.5, mezzo - 0.5) + lato * mezzo, qui.y / 8) / d;
    const float4 v = A2.SampleLevel(fermo, dove, 0), l = A3.SampleLevel(fermo, dove, 0);
    const float sa = smoothstep(0.02, 0.35, v.a);
    return float4(lerp(l.rgb / max(l.a, 1e-5), v.rgb / max(v.a, 1e-3), sa), max(sa, smoothstep(0.0002, 0.004, l.a)));
}
#endif

// La foschia sta in basso: quanta ne prende quello che si vede, secondo quanto è alto da terra. Dove un disegno si apre (Varchi) si vede per lo più quello che
// c'è dietro, e la sua altezza si legge più in là verso l'eroe, dove del disegno non resta che un velo: se no la foschia ridisegnava il cerchio
float inBasso(int2 p, float scala)
{
    const float4 g = G[p];
#ifndef BANCO
    [branch] if ((quanti.w & 511u) != 0 && apre(Fl[p]))               // Fl: la forma com'è disegnata
    {
        float resta = 1, h = g.x;
        [loop] for (uint i = 0; i < min(quanti.w & 255u, 8u); i++)
        {
            const float2 v = p + 0.5 - varchi[i].xy;
            const float l = max(length(v), 1), poco = varchi[i].w, r = lerp(poco, 1, smoothstep(0.12, 1, l / max(varchi[i].z, 1)));
            if (r >= resta) continue;
            resta = r;
            if (poco >= SPARISCE) continue;
            const float orlo = 0.12 + 0.88 * (0.5 - sin(asin(1 - 2 * (SPARISCE - poco) / (1 - poco)) / 3));     // dove quantoResta fa SPARISCE
            const int2 q = int2(varchi[i].xy + v * min(1, (orlo * varchi[i].z - 3) / l));
            const float4 altro = G[q];
            h = altro.z < 1.5 ? altro.x : altro.z > 2.2 && altro.z < 2.5 ? 0 : max(altro.x + q.y - p.y, 0);
        }
        const float visto = saturate((resta - 0.1) / 0.9);
        return lerp(exp(-h / scala), exp(-g.x / scala), visto * visto);
    }
#endif
    return exp(-g.x / scala);
}
// La foschia su quello che si vede in p. aperto_: quanto qui intorno non è il vuoto nero (le maschere, z, non le più strette: anche fra i tronchi della palude il
// disegno è nero, e la nebbia si riempiva di macchie scure; nemmeno le più larghe: un baratro resta nero); larga: la luce del posto. Sta prima di Accumula: sul bordo di un
// palo c'è una volta lui, che ne esce, e una volta la terra, che ci sta dentro, e stesa dopo ogni bordo vibrava
float3 velata(float3 fuori, int2 p, float aperto_, float3 larga)
{
    const float2 q = posto(p);
    const float n = nuvole(q + tempo * float2(16, 5), 620) * 0.65 + nuvole(q + tempo * float2(-10, 7), 230) * 0.35;
    float dens = nebbia * saturate((n - 0.30 + 0.10 * foschia) * 2.4) * inBasso(p, (55 + 120 * foschia) * S) * saturate(1.5 * aperto_);
#ifndef BANCO
    if (alcoperto(p, G[p])) dens *= 0.15;                   // la nebbia resta fuori dalla porta
#endif
    return lerp(fuori, coloreNebbia + larga * 0.20, dens);
}

#ifndef BANCO
// Quanto splende una luce propria (Fu, com'è scritta): fino a 0,85 (la lava, le fiamme, le lanterne) resta com'è; oltre si ferma poco più su, vedi raccolta
float3 raccolta(float3 a);
// Un fuoco grande e fitto, il soffio di un drago: le sue scintille, dieci una sull'altra, per la curva di tono erano una macchia bianca, nel 2004 come da noi
// (31/12/2026). Il fuoco vero è arancio dov'è rado, giallo dov'è pieno, e chiaro solo nel cuore: il colore è il suo, tanto più carico quanto meno è fitto
float3 soffio(float3 a)
{
    const float m = max(a.r, max(a.g, a.b));
    if (m <= 0) return 0;
    const float fitto = saturate(log2(1 + m) / 4), cuore = smoothstep(0.35, 1, fitto), giallo = lerp(0.04, 0.22, cuore);
    float3 tinta = pow(a / m * BRACE, lerp(7, 5, cuore));
    tinta.g = sqrt(tinta.g * tinta.g + giallo * giallo);    // anche una fiamma già arancio ha l'orlo più scuro e il cuore d'oro, mai rosso puro
    return min(pow(m / 0.85, 1.8), 1) * lerp(1.3, 2.0, fitto) * tinta;
}
// Cristalli, braci, lanterne: un respiro appena, e di giorno la loro luce si vede poco
float respiro(float2 p) { return lerp(0.85, 1.15, smoothstep(0.25, 0.75, nuvole(posto(p) + tempo * float2(23, 31), 70))) * lerp(0.42, 1.0, saturate(lampade)); }
// La lava non è uguale dappertutto: zone più calde che scorrono piano (e la trama ripetuta non si nota)
float calda(float2 p)
{
    const float2 q = posto(p);
    return lerp(0.38, 1.50, smoothstep(0.30, 0.70, nuvole(q + tempo * float2(11, 4), 260) * 0.6 + nuvole(q - tempo * float2(7, 9), 90) * 0.4));
}
// La luce propria (Fu) di quello che sta fermo, il vetro di una lanterna, un cristallo, le braci, la lava: il suo disegno, che ne è stato scurito, dice quanta ne
// ha (ff.hlsl, own; com'è dipinto: il rilievo). Il resto di Fu è di chi si muove, una fiamma o una magia, anche quando gli passa davanti. Quella ferma si mette
// insieme coi fotogrammi di prima (Acqua, Accumula): messa sopra a ogni fotogramma com'è, il vetro di una lanterna vibrava, e la riva della lava
bool lava(int2 p) { return abs(Fl[p].z) < 0.2 && Fl[p].y > 1.02; }
float quantaSua(Texture2D<float4> dipinto, int2 p)
{
    const float tipo = Fl[p].z, z = dipinto[p].z;
    return tipo > 2.5 ? (z > -0.46 ? z / -0.45 : 0) : tipo > 2.2 ? 0 : z;       // una casa: sotto zero, che sopra è il vetro delle finestre
}
float4 suaLuce(Texture2D<float4> dipinto, int2 p)       // a: è di quella che scorre, la lava e le sue rive
{
    const float3 luce = Fu[p].rgb;
    const float tipo = Fl[p].z;
    if (!any(luce > 0) || (tipo > 2.2 && tipo < 2.5)) return 0;
    float propria = quantaSua(dipinto, p), scorre = pieno(C[p].a) ? 0 : 1;
    // La fiammella di un lampione sta ferma, i suoi ferri nel mondo disegnato più piccolo no (ff.hlsl, beside): nelle fessure si vedeva un fotogramma sì e uno no
    [branch] if (uscita.z < 1 && propria < 0.02)
    {
        bool dentro = false;
        for (int i = 0; i < 6; i++)
        {
            const float2 v = i < 4 ? float2(i & 1 ? 1 : -1, 0) * (i < 2 ? 2.5 : 5) : float2(0, i & 1 ? 4 : -4);
            const float f = Fl[p + int2(sign(v) * max(round(abs(v) * S), 1) * (v != 0))].z;
            dentro = dentro || (f > 2.0928 && f < 2.1);
        }
        if (dentro) return float4(luce, scorre);
    }
    // un orlo sfumato: del disegno accanto qui c'è già la luce, e non ancora la forma
    [branch] if (propria < 0.02) propria = max(max(quantaSua(dipinto, p + int2(1, 0)), quantaSua(dipinto, p - int2(1, 0))), max(quantaSua(dipinto, p + int2(0, 1)), quantaSua(dipinto, p - int2(0, 1))));
    // la lava, e il bordo di quello che le sta davanti, da cui traspare
    [branch] if (lava(p) || (propria < 0.02 && (lava(p + int2(1, 0)) || lava(p - int2(1, 0)) || lava(p + int2(0, 1)) || lava(p - int2(0, 1))))) propria = scorre = 1;
    return propria < 0.02 ? 0 : float4(min(luce, C[p].rgb * (1.04 * propria / (1 - 0.8 * propria)) + 0.05), scorre);
}
// In un punto fra i pixel, sfumate: quanto splende quello che sta fermo, e la luce del resto
float3 splendeFermo(Texture2D<float4> dipinto, float2 dove, out float3 resto)
{
    float3 tot = 0;
    resto = 0;
    [branch] if (any(Fu.SampleLevel(fermo, (dove + 0.5) / dim, 0).rgb > 0))
    {
        const float2 fra = frac(dove);
        [loop] for (uint i = 0; i < 4; i++)
        {
            const uint2 verso_ = uint2(i & 1, i >> 1);
            const float quanto = (verso_.x ? fra.x : 1 - fra.x) * (verso_.y ? fra.y : 1 - fra.y);
            if (quanto < 0.004) continue;
            const int2 q = clamp(int2(floor(dove)) + int2(verso_), 0, int2(dim) - 1);
            const float4 sua = suaLuce(dipinto, q);
            resto += quanto * max(Fu[q].rgb - sua.rgb, 0);
            [branch] if (any(sua.rgb > 0)) tot += quanto * raccolta(sua.rgb) * (2.6 * fuoco * (sua.a > 0 ? calda(q) : respiro(q)));
        }
    }
    return tot;
}
#endif

static const float2 DIFIANCO[8] = { float2(-1.5, 0), float2(1.5, 0), float2(-3.5, 0), float2(3.5, 0), float2(-2.5, -3), float2(2.5, -3), float2(0, -3.5), float2(0, -7) };

void faiAcqua(uint3 id)         // A0 = la scena illuminata
{
    if (any(int2(id.xy) >= schermo)) return;
    uint2 p = id.xy + finestra.xy;
    float3 fuori = A0[id.xy].rgb;
    float mosso = A0[id.xy].a;
#ifndef BANCO
    // A2 e A3 = le due luci di un'apertura (Varchi); A4 e Fl il rilievo e la forma come sono disegnati
    [branch] if ((quanti.w & 511u) != 0)
    {
        const bool suo = apre(Fl[p]);
        // Che sopra sia passato un disegno che lì è sparito lo dice la a del rilievo, un po' meno di 1 (ff.hlsl). Ma ce l'ha anche l'orlo sfumato di un sasso o di
        // un fiore posato a terra: fuori da dove i disegni spariscono (lo stesso conto di ff.hlsl, stays) prendeva tutta la luce di quello davanti, e il suo
        // contorno si accendeva o diventava nero (visto giocando, 27/12/2026)
        [branch] if (suo || (A4[p].w < 0.985 && quantoResta(floor((p + 0.5) * 0.5) * 2 + 1) < SPARISCE + 0.005))
        {
            const float visto = saturate((quantoResta(p + 0.5) - 0.1) / 0.9), quanto = visto * visto;    // dove se ne vede appena un velo la luce è di quello che c'è dietro
            const float4 dietro_ = luceVarco(id.xy + 0.5, 0), davanti = luceVarco(id.xy + 0.5, 1);
            const float3 mista = lerp(dietro_.rgb, davanti.rgb, quanto);
            const float3 nuova = confine(A4, Fl, p, suo) ? mista * pow(C[p].rgb, 2.2 * alza) : fuori * clamp(mista / max(suo ? davanti.rgb : dietro_.rgb, 1e-3), 0.02, 50);
            fuori = lerp(fuori, nuova, min(dietro_.a, davanti.a) * (1 - smoothstep(0.02, 0.3, Nt[p].w)));       // un vetro acceso ha la luce sua
        }
    }
#endif
    float a = pieno(C[p].a) ? 0 : G[p].z, pozza = 0;        // pozza: quanto è una pozzanghera e quanto un fiume
    float gelo = 0;                                         // il ghiaccio: fermo, liscio, ma smerigliato
#ifndef BANCO
    const bool dietroVede = pieno(C[p].a) && C[p].a < 0.998 && G[p].z > 0;      // un disegno che si apre: l'acqua sta lì dietro (faiPrepara)
    if (dietroVede && G[p].z > 0.5) { gelo = 2.5 * (G[p].z - 0.5); a = gelo; pozza = 1; }
    else if (bagnato > 0 && (dietroVede || !pieno(C[p].a)))
    {
        pozza = saturate((dietroVede ? G[p].z : G[p].w) * 5);
        a += pozza;
        pozza /= max(a, 1e-3);
    }
#endif
#ifndef BANCO
    if (G[p].w < 0 && G[p].w > -0.45 && !pieno(C[p].a)) { gelo = -2.5 * G[p].w; a = gelo; pozza = 1; }
#endif
    if (a > 0.02)
    {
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
        const float2 w = clamp(onda * float2(0.9, 3.0), -PENDENZA, PENDENZA);
        float3 tintaQui = lerp(tintaAcqua, 1, pozza);
        float specchioQui = gelo > 0 ? max(1.5 * specchio, 0.32) : lerp(specchio, max(1.3 * specchio, 0.25), pozza);
        float3 N = normalize(float3(-onda, 1)), V = float3(0, SU_Y, SU_Z), su = normalize(verso);
#ifdef BANCO
        const float3 suOnde = su;
#else
        const float3 suOnde = normalize(onde.xyz);
#endif
        // l'acqua specchia due cieli: le creste girate verso il sole quello dell'orizzonte, il resto quello alto. Al tramonto restano
        // il blu del fondo e l'oro delle creste; un arancio steso dappertutto, sul blu, fa grigio
        float3 rif = lerp(lerp(riflesso, cielo, aperto), riflesso, smoothstep(0.0, 0.62, dot(2 * dot(N, V) * N - V, suOnde)));
        const bool ferma = pozza > 0 && gelo <= 0;
        if (ferma)                                          // nuvole basse nell'acqua ferma, e i cerchi delle gocce
            rif *= lerp(1, (0.10 + 1.7 * nuvole(qui * float2(1, 2) + onda * 160 + tempo * float2(9, 4), 240)) * (1 + clamp(2.6 * (onda.y - onda.x), -0.45, 0.8)), pozza);
        float preso = 0, buio = 0;                          // quanto di quello che si specchia qui non è cielo, e quanto è più scuro del cielo
        [loop] for (uint2 resta = passiQui(id.xy); any(resta != 0);)
        {
            const float k = passo_(prossima(resta));
            int2 q = int2(round(float2(pf.x, pf.y - 2 * k) + w * sposta(k)));
            if (q.y < disegnato.y) break;
            q.x = clamp(q.x, disegnato.x, disegnato.z - 1);
            if (!pieno(C[q].a)) continue;
            float4 g = G[q];
            if (g.z > 2.2 && g.z < 2.5) g.y = 2;            // un personaggio: lì sta scritto di quanto si è mosso (andato), e il suo riflesso cambiava coi suoi passi
            float tq = q.y + g.x;
            // l'acqua dietro alla linea di terra di una casa o di una nave le sta sotto (la poppa sporge): ne specchia il fondo
            bool sotto = tq > pf.y && g.w >= 1 && abs(tq - (g.w - 1) * 600 * S - (pf.y - k)) < g.y;
            if (!sotto && abs(tq - (pf.y - k)) >= max(3 * S, 0.06 * k + 0.5 * g.y)) continue;
            // trovato il pezzo: la riga giusta è quella specchiata rispetto alla sua terra, senza la grana dei passi
            float ke = pf.y - tq;
            float2 e = clamp(float2(pf.x, pf.y - 2 * ke) + w * sposta(ke), float2(disegnato.xy), float2(disegnato.zw) - 1.0);
            // Lì non c'è niente: è una cosa grossa, che tocca l'acqua più indietro della sua terra, o una sottile che sta appesa. Se ne specchia il
            // bordo di sotto, cercato al pixel fra questo passo e quello prima: la riga dove cade il passo cambia da un pixel all'altro, e sotto le
            // corde lasciava un pettine. Quanto può stare lontana dal posto giusto lo dice la sua grossezza, mai più di quanto lì è alta
            float peso = 1;
            if (ke <= 0 || !pieno(C[int2(e)].a))
            {
                int su = q.y, giu = q.y + int((leggera ? 0.41 : 0.23) * k) + 2;
                for (uint b = 0; b < 5; b++) { const int fra = (su + giu) >> 1; if (pieno(C[int2(q.x, fra)].a)) su = fra; else giu = fra; }
                const float grosso = min(abs(g.y) > 4050 ? abs(g.y) - 4096 : abs(g.y), 60 * S);
                float alta = 0;
                for (uint r = 1; r <= 4 && pieno(C[int2(q.x, max(su - 0.25 * r * grosso, disegnato.y))].a); r++) alta = 0.25 * r * grosso;
                if (!sotto) peso = 1 - smoothstep(0.35, 1, abs(2 * tq - pf.y - su) / (alta + 4 * S));
                if (peso <= 0) continue;
                e = float2(q.x, sotto ? max(2.0 * su - pf.y, su - alta) : su - min(2.5 * S, 0.5 * alta));       // la chiglia di una nave: specchiata lì
            }
            float3 cosa = specchiato(e);
            if (gelo > 0)                                   // sfumato, e di più per quello che sta più in alto
                for (uint x = 0; x < 8; x++) cosa = lerp(cosa, specchiato(clamp(e + GIRO[x] * (2 * MEZZO + 0.07 * ke), float2(disegnato.xy), float2(disegnato.zw) - 1)), 1.0 / (x + 2));
            if (fuoco > 0) cosa += pow(Fu[int2(e)].rgb, 2.2) * (2.6 * fuoco * lerp(0.42, 1.0, saturate(lampade)) / max(esposizione, 0.1));
            // I fianchi sfumano, e i pezzetti sparsi (la schiuma ai piedi di una cascata) non lasciano un ricamo di puntini. Si guarda di lato e in
            // su, mai in giù: dove uno scafo tocca l'acqua il riflesso comincia pieno
            float solido = 0;
            for (uint y = 0; y < 8; y++) solido += pieno(C[clamp(int2(e + DIFIANCO[y] * S), int2(disegnato.xy), int2(disegnato.zw) - 1)].a) ? 0.125 : 0;
            preso = peso * exp(-k / (190 * S)) * smoothstep(0.30, 0.90, solido);
            buio = 1 - saturate(dot(cosa, float3(0.30, 0.58, 0.12)) / max(0.62 * dot(cielo * 1.15 + sole * 0.45, float3(0.30, 0.58, 0.12)), 1e-3));
            rif = lerp(rif, cosa * (sotto ? 0.5 : 0.8), 0.78 * preso);
            break;
        }
        float lampo = pow(saturate(dot(normalize(float3(-4.1 * onda, 1)), normalize(su + V))), 70) * (0.10 + 5.5 * saturate(incrocio(qui * float2(1, 2), float2(21, 8), 15) - 0.48));
        float fres = clamp(specchioQui * (0.02 + 0.98 * pow(1 - saturate(dot(N, V)), 5)) / 0.066, 0.03, 0.85);
        // L'acqua dipinta ha già il chiaro del cielo. Dove si specchia uno scafo, un ponte o una canna quel chiaro non c'è: senza toglierlo non si
        // leggeva niente, e le navi sembravano posate sopra un foglio
        preso *= 1 - pozza;
        fres = lerp(fres, max(fres, 0.21), preso * lerp(0.30, 1, buio));        // una cascata, chiara, ci metterebbe un velo
        fuori *= 1 - 0.60 * preso * buio;
        // una pozzanghera è bassa: ai bordi se ne vede il fondo, bagnato e più scuro, e solo verso il mezzo ci sta il cielo
        if (ferma) { fres *= lerp(1, lerp(0.30, 1.0, smoothstep(0.35, 0.95, a)), pozza); fuori *= lerp(1, 0.60, pozza); }
        fuori *= 1 - 0.9 * dot(onda, suOnde.xy);            // le creste prendono luce da un lato: l'acqua ha un volume
        // il colore dell'acqua resta: il cielo ci si posa sopra come luce, non come latte
        float3 nuova = fuori * tintaQui * (1 - 0.5 * fres) + rif * fres + sole * (lampo * scintille);
        if (lampade > 0)                                    // le fiamme si allungano sull'acqua
            for (uint i = 0; i < min(nLamp, 64u); i++)
            {
                if (MODO(i) == 2 || MODO(i) == 3) continue;
                float2 d = abs(float2(pf.x + w.x * 9 * MEZZO - lamp[i].x, pf.y - lamp[i].y - lamp[i].z));
                // Chi sta fuori dall'immagine c'è finché la sua luce ci arriva (world_light.cpp, add): la striscia finisce piano con lei, o spariva di colpo
                const float2 f = float2(lamp[i].x, lamp[i].y - lamp[i].z), via = max(max(finestra.xy - f, f - finestra.zw), 0);
                const float resta = saturate(4 - 4 * sqrt(via.x * via.x + 0.857 * via.y * via.y) / lamp[i].w);
                nuova += TINTA(i) * (resta * lampade * fiamma(i) * lerp(1.5, 3, pozza) * fres * exp(-d.x / (lerp(6, 9, pozza) * S) - d.y / (lerp(42, 75, pozza) * S)));
            }
#ifndef BANCO
        const float3 asciutta = A0[id.xy].rgb;
        fuori = lerp(fuori, nuova, a);
        // Dove l'acqua finisce, un filo di schiuma: rotto, che va e viene, e in certi tratti non c'è
        [branch] if (gelo <= 0 && pozza < 0.5 && a > 0.07 && a < 0.55)
        {
            float riva_ = 0, piana = 0;                     // quanta terra asciutta c'è a una spanna (non dove l'acqua è bassa e basta), e se è una riva o una roccia
            for (uint x = 0; x < 16; x++)
            {
                const int2 q = int2(p) + int2(round(GIRO[x & 7] * (x < 8 ? 5 : 12) * float2(1, 0.5) * MEZZO));
                const float secca = !pieno(C[q].a) && G[q].w >= 0 && G[q].y < 0.3 ? 1 - smoothstep(0.02, 0.09, G[q].z) : 0;
                riva_ += secca;
                piana += secca * dot(Nt[q].xyz, SU) * (1 - saturate(4 * C[q].a));
            }
            piana = smoothstep(0.70, 0.88, piana / max(riva_, 0.01));
            riva_ *= (1 - velo(G[p])) / 16;
            const float2 s = qui * float2(1, 2);
            const float rotta = smoothstep(0.44, 0.66, 0.55 * incrocio(s, float2(3, 5), 13) + 0.45 * incrocio(s + 91, float2(4, -3), 5.5) + 0.10 * sin(tempo * 0.9 + 12.6 * nuvole(s, 330)));
            const float3 chiaro = cielo * 1.15 + sole * 0.45, conta = float3(0.30, 0.58, 0.12);
            // la luce del posto, dal terreno; su una roccia quasi nera non si legge, e la schiuma si accendeva come un filo di neon
            const float3 luce = chiaro * min(dot(asciutta, conta) / max(max(dot(pow(C[p].rgb, 2.2 * alza), conta), 0.05) * dot(chiaro, conta), 1e-4), 1.4);
            fuori = lerp(fuori, 0.70 * luce, 0.55 * smoothstep(0, 0.45, riva_) * piana * rotta * smoothstep(0.34, 0.58, nuvole(s + 137, 260)));
        }
#else
        fuori = lerp(fuori, nuova, a);
#endif
        if (gelo <= 0) mosso = max(mosso, 5 + frac(mosso)); // le onde corrono: di prima se ne tiene poco
    }
#ifndef BANCO
    [branch] if (nebbia > 0) fuori = velata(fuori, p, 1.6 * morbida(Rad, (p + 0.5) / dim).z, morbida(Dipinto, (id.xy + 0.5) / schermo).rgb);
    [branch] if (fuoco > 0)
    {
        float3 resto;
        fuori += splendeFermo(A4, p, resto) / max(esposizione, 0.1);
    }
#endif
    U0[id.xy] = float4(fuori, mosso);
}
[numthreads(8, 8, 1)] void Acqua(uint3 id : SV_DispatchThreadID) { faiAcqua(id); }
[numthreads(8, 8, 1)] void AcquaL(uint3 id : SV_DispatchThreadID) { leggera = true; faiAcqua(id); }

#ifndef BANCO
// ------------------------------------------------------------------------------------------------ il mondo fermo, da più fotogrammi
// Il mondo è piatto e la vista ci scorre e ci si avvicina: di ogni punto si sa esattamente dov'era nell'immagine di prima. I fotogrammi si
// mettono insieme, e la grana della luce non si vede più. Ognuno disegna le cose al loro posto, tale e quale quello di prima: spostate di una
// parte di pixel ogni volta (fino alla 0.9.5) gli orli venivano un filo più morbidi, ma dovunque un fotogramma non si può mettere con gli altri
// (il vento nelle foglie, una luce che cambia, una bandiera) lo spostamento si vedeva, e tremavano. Si spostano solo quando il mondo è disegnato
// più piccolo di come si mostra (faiRiporta). Di un personaggio si sa punto per punto quanto si è mosso dal fotogramma di prima (device.cpp,
// drawSkinned): anche lui si mette insieme, seguendolo. Quello che non si sa (una magia, chi compare) si prende com'è adesso.
// La luce si somma compressa (0..1): un riflesso non pesa più di tutto il resto
float3 dolce(float3 c) { return c / (1 + max(c.r, max(c.g, c.b))); }
float3 intera(float3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 1.0 / 512); }
float3 chiaroCroma(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), 0.5 * (c.r - c.b), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 daChiaroCroma(float3 y) { float t = y.x - y.z; return float3(t + y.y, y.x + y.z, t - y.y); }

// Le immagini messe insieme stanno in numeri da 0 a 1 di 65.536 gradini, tutti uguali (quelli con la virgola, nei chiari, ne hanno trenta volte di meno, e
// quello che si perdeva a scriverli si vedeva come una grana). Se il fotogramma nuovo conta per un centesimo cambia meno di un gradino: un caso diverso ogni
// volta (c: 0..1) in media rende quello che si taglia. Nella a, a bit: 1 se è un personaggio (o il suo bordo), 4 i fotogrammi contati (0: non vale), 2 per
// faiRiporta (da quanti di fila la luce non è più quella; di un personaggio fermo, per quanti ancora lì può non vedersi), 9 la luce che arrivava
float4 riposta(float3 colore, bool suo, float n, uint fila, float luce, float c)
{
    return float4(colore + (c - 0.5) / 65535, ((suo ? 1u << 15 : 0) | uint(n) << 11 | fila << 9 | min(uint(luce * 512 + frac(c + 0.5)), 511)) / 65535.0);
}
uint segnata(float a) { return uint(a * 65535 + 0.5); }
float contati(uint segni, bool suo) { return (segni >> 15 != 0) == suo ? float(segni >> 11 & 15) : 0; }     // col mondo un personaggio non si scambia niente
float arrivata(uint segni) { return float(segni & 511) / 512; }

float3 storia(float2 h)                 // l'immagine di prima in un punto fra i pixel: Catmull-Rom con cinque letture, resta nitida
{
    if (leggera) return A1.SampleLevel(fermo, h / mostrata, 0).rgb;
    const float2 c = floor(h - 0.5) + 0.5, f = h - c, f2 = f * f, f3 = f2 * f;
    const float2 w0 = f2 - 0.5 * (f3 + f), w1 = 1.5 * f3 - 2.5 * f2 + 1, w3 = 0.5 * (f3 - f2), w2 = 1 - w0 - w1 - w3, w12 = w1 + w2;
    const float2 a = (c - 1) / mostrata, b = (c + w2 / w12) / mostrata, d = (c + 2) / mostrata;
    float4 s = float4(A1.SampleLevel(fermo, b, 0).rgb, 1) * (w12.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(b.x, a.y), 0).rgb, 1) * (w12.x * w0.y);
    s += float4(A1.SampleLevel(fermo, float2(a.x, b.y), 0).rgb, 1) * (w0.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(d.x, b.y), 0).rgb, 1) * (w3.x * w12.y);
    s += float4(A1.SampleLevel(fermo, float2(b.x, d.y), 0).rgb, 1) * (w12.x * w3.y);
    return max(s.rgb / s.w, 0);
}

// A0 = la scena di adesso (a: Illumina); A1 = quella messa insieme finora, compressa (a: riposta; i fotogrammi fino a 7, che vuol dire tanti).
// A2 = la forma come l'ha scritta ff.hlsl. UO: dove gli orli si levigano ancora
bool cammina(float4 f) { return f.y < 0 && f.z > 2.2 && f.z < 2.5; }        // un personaggio che si muove: è disegnato dov'è davvero, il mondo no (avanzo)
bool andato(float4 f, out float2 d)     // un personaggio, e di quanti pixel si è mosso (ff.hlsl, packed)
{
    d = 0;
    if (f.y == 0 || f.z < 2.2 || f.z > 2.5) return false;
    const uint c = f32tof16(abs(f.y)) - 1024;
    if (c >= 175 * 175) return false;                       // cammina, ma da dove viene non si sa
    const float2 l = float2(c / 175, c % 175) - 87;
    d = sign(l) * (exp2(abs(l) * (log2(51.0) / 87)) - 1) / 2;
    // Chi nel mondo sta fermo scorre insieme a lui, e di quanto si sa esatto (prima): con quello che dicono i passi, quasi sempre fra un pixel e l'altro, gli orli
    // di una cassa o di chi aspetta tremavano mentre la vista scorreva
    const float2 lui = -prima.yz * uscita.z;
    [flatten] if (prima.w > 0 && prima.x == 1 && all(abs(sign(lui) * log2(1 + 2 * abs(lui)) * (87 / log2(51.0)) - l) < 1)) d = lui;
    return true;
}
groupshared float4 vicini[100];         // otto pixel per otto e un pixel tutto intorno: si leggono una volta sola per tutti
// Qui, o a due passi da questo pixel, c'è una cosa che non è una persona: se la luce è un'altra può darsi che il vento abbia spostato una foglia, e
// non che sia cambiata lei
bool cosaQui(int2 p)
{
    const int2 dove[13] = {int2(0, 0), int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1), int2(-2, -1), int2(-1, -2), int2(1, -2), int2(2, -1), int2(-2, 1), int2(-1, 2), int2(1, 2), int2(2, 1)};
    for (int k = 0; k < 13; k++)
    {
        const float tipo = A2[p + dove[k]].z;
        if (tipo > 1.5 && tipo < 2.2) return true;
    }
    return false;
}
void faiAccumula(uint3 id, uint3 gruppo, uint3 qui, uint n0)
{
    for (uint i = n0; i < 100; i += 64)
    {
        const float4 s = A0[clamp(int2(gruppo.xy * 8 + uint2(i % 10, i / 10)) - 1, 0, schermo - 1)];
        vicini[i] = float4(chiaroCroma(dolce(s.rgb)), s.a);
    }
    GroupMemoryBarrierWithGroupSync();
    const int2 q = id.xy;
    if (any(q >= schermo)) return;
    const uint mio = (qui.y + 1) * 10 + qui.x + 1;
    const float4 ora = vicini[mio];
    const bool vivo = ora.a >= 7;                           // un personaggio: com'è adesso
    float3 media1 = 0, media2 = 0;
    float accanto = 0, quanti1 = 0, poca = 1, tanta = 0;    // poca, tanta: fra quanta luce e quanta, qui intorno
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
        {
            if (leggera && x != 0 && y != 0) continue;
            const float4 s = vicini[int(mio) + y * 10 + x];
            if (s.a >= 7) { accanto = 1; continue; }        // chi si muove non entra nel conto di quello che gli sta accanto
            poca = min(poca, frac(s.a));
            tanta = max(tanta, frac(s.a));
            media1 += s.rgb; media2 += s.rgb * s.rgb; quanti1 += 1;
        }
    // Un personaggio, o il pixel accanto se lui gli sta davanti: il bordo è fatto di tutti e due, e va con lui
    float2 via = 0;
    bool segue = false;
    [branch] if (accanto > 0 && figura.z > 0)
    {
        const int2 p = q + finestra.xy;
        const float4 mia = A2[p];
        if (vivo) segue = andato(mia, via);
        else
        {
            float davanti = mia.z > 1.5 ? p.y + mia.x - 1 : -1e6;
            for (int y = -1; y <= 1; y++)
                for (int x = -1; x <= 1; x++)
                {
                    if ((leggera && x != 0 && y != 0) || vicini[int(mio) + y * 10 + x].a < 7) continue;
                    const float4 f = A2[p + int2(x, y)];
                    float2 d;
                    if (!andato(f, d) || p.y + y + f.x < davanti) continue;
                    davanti = p.y + y + f.x;
                    via = d;
                    segue = true;
                }
        }
        if (segue)
        {
            media1 = media2 = 0; quanti1 = 0;
            for (int y = -1; y <= 1; y++)
                for (int x = -1; x <= 1; x++)
                {
                    if (leggera && x != 0 && y != 0) continue;
                    const float3 c = vicini[int(mio) + y * 10 + x].rgb;
                    media1 += c; media2 += c * c; quanti1 += 1;
                }
        }
    }
    float4 fatto = float4(max(daChiaroCroma(ora.rgb), 0), 0);
    [branch] if (!vivo || segue)
    {
        const float adesso = frac(ora.a);
        float3 nuovo = ora.rgb;
        float n = 1, arrivava = adesso;
        const float2 h = segue ? q + 0.5 - via : (q + 0.5) * prima.x + prima.yz;
        [branch] if (prima.w > 0 && all(h >= 0) && all(h < float2(schermo)))
        {
            // Quello che si muove da sé: 1, un disegno fra una sua immagine e l'altra (device.cpp), o un velo di fumo. Lì non si arriva mai a sette
            const float muove = floor(ora.a) == 3 ? 0 : floor(ora.a), tetto = muove == 1 ? 6 : 7;       // 3: il segno sopra la testa, che sta fermo
            const uint segni = segnata(A1[int2(h)].a);
            const float era = arrivata(segni), quanti = segue ? contati(segni, true) : min(contati(segni, false), muove == 1 ? 6 : 7 - muove);
            if (quanti >= 1)
            {
                // un'ombra che passa, una porta che si apre: se la luce cambia, quella di prima non vale più. Sul bordo di un palo illuminato cambia
                // a ogni fotogramma, secondo da che parte cade: conta se quella di prima non c'è più da nessuna parte qui intorno, o il bordo vibra
                // Quella di prima, riletta fra un pixel e l'altro, ogni volta si ammorbidisce un po': di chi si muove così se ne tiene meno
                const float2 fra = frac(via), mezzo = 4 * fra * (1 - fra);
                // ... ma il corpo di chi cammina, mentre la vista lo segue, sullo schermo sta quasi fermo: è solo la griglia dei pixel che gli scorre sotto, e con pochi
                // fotogrammi gli orli di una lama o di un colletto gli brulicavano addosso. Di lui se ne tengono di più; delle gambe che corrono no, si impasterebbero
                const float corre = smoothstep(0.9, 2.5, length(via)), m1 = max(mezzo.x, mezzo.y);
                const float minimo = segue ? lerp(lerp(0.10, 0.14, m1), lerp(figura.w, 0.25, m1), corre) : unione.w;
                const bool quieto = !segue && quanti >= 7;          // da sette fotogrammi qui non succede niente, se non che soffia il vento
                float a = quanti >= tetto ? minimo : max(1 / (quanti + 1), segue ? minimo : 0);
                float cambia = segue ? saturate((abs(adesso - era) - 0.10) * 5) : saturate((max(poca - era, era - tanta) - 0.004) * 16);
                bool piano = false;
                [branch] if (quieto && cambia > min(prima.w, 0.14) && cosaQui(q + finestra.xy))
                {
                    piano = true;
                    cambia = min(cambia, prima.w);
                }
                a = max(a, cambia);
                media1 /= quanti1;
                const float3 largo = (segue ? lerp(1.6, 1.25, corre) : 1.25) * sqrt(max(media2 / quanti1 - media1 * media1, 0)) + 1e-4;
                const float3 vecchio = chiaroCroma(storia(h)), e = vecchio - media1;
                const float3 k = abs(e) / largo;            // più lontano di così da quello che c'è intorno è qualcosa che non c'è più
                const float troppo = max(k.x, max(k.y, k.z));
                // ... e se ne va in un attimo (prima.w), non di colpo: una foglia mossa dal vento passa da un pixel all'altro, e tremava. Di chi si muove
                // davvero, e dell'acqua, subito
                float resta = 1;
                [branch] if (quieto && troppo > 1)
                {
                    const float tipo = A2[q + finestra.xy].z;
                    if (tipo < 0.2 || tipo > 1.5) resta = prima.w;
                }
                nuovo = lerp(lerp(vecchio, media1 + e / max(troppo, 1), resta), nuovo, a);
                n = piano ? 7 : min(min(quanti + 1, tetto), max(floor(1 / a + 0.5), 1));
                arrivava = lerp(era, adesso, max(a, 0.0625));           // al passo dell'immagine: dice la luce che c'è in quella
            }
        }
        const float caso = ign(q + varia.x);
        fatto = riposta(max(daChiaroCroma(nuovo), 0), segue, min(n, 7), 0, arrivava, caso);
    }
    U0[q] = fatto;
    // Lui, e il bordo fra lui e il mondo, si leviga ancora (smaa.hlsl): gli orli del mondo sono dipinti, i suoi no. 1 dove sta fermo o si muove piano, giù fino a 0,6
    // dove da un fotogramma all'altro si sposta di due pixel o più, o non si sa
    UO[q] = accanto * (segue ? 1 - 0.4 * smoothstep(0.9, 2.5, length(via)) : 0.6);
}
[numthreads(8, 8, 1)] void Accumula(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex) { faiAccumula(id, gruppo, qui, n); }
[numthreads(8, 8, 1)] void AccumulaL(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint3 qui : SV_GroupThreadID, uint n : SV_GroupIndex) { leggera = true; faiAccumula(id, gruppo, qui, n); }

#ifndef LARGO
#define LARGO 4                         // quanto può scostarsi da quello che c'è intorno l'immagine messa insieme, che è più nitida
#endif
// Il mondo disegnato più piccolo di come si mostra (uscita.z, meno di 1), riportato a misura: ogni fotogramma lo guarda un po' spostato
// (unione.xy), e in quelli messi insieme ogni pixel mostrato finisce per essere stato visto. Uno solo ne vede il mezzo solo ogni tanto: conta
// quanto gli è passato vicino (peso), e di quello che ha visto lontano si tiene poco. A0, A1, A2, UO e la a come in Accumula; i fotogrammi si
// contano fino a 15.
// Gira su tutti i pixel mostrati, e per le schede deboli è fatto di poco: contano i quattro pixel del mondo intorno al mezzo, e per sapere fin
// dove può stare quello di prima bastano il suo e i quattro accanto.
// Quanto conta quello che sta a `d` pixel mostrati dal mezzo, per ogni verso. Dove un pixel mostra un punto solo delle immagini (dettaglio.y)
// conta solo chi ci è caduto dentro, tutto uguale: messi insieme danno quel punto, com'è.
float4 peso(float4 d, float stretto) { return dettaglio.y > 0 ? lerp(exp(-d * d * stretto), saturate((0.5 - abs(d)) * 12 + 0.5), dettaglio.y) : exp(-d * d * stretto); }
// Quanti fotogrammi ci sono dentro, da come sta scritto: uno per uno fino a 8, poi ogni gradino una volta e mezza quello di prima (15: 137), e si
// sale ogni tanto, a caso
float insieme(float n) { return n <= 8 ? n : 8 * exp2(0.58496 * (n - 8)); }
void faiRiporta(uint3 id, uint3 gruppo, uint n0)
{
    const float z = uscita.z, grande = 1 / z;
    // Da dove a dove, nel mondo, stanno i pixel del gruppo in questo fotogramma, e uno in più tutto intorno
    const int2 angolo = int2(floor((gruppo.xy * 8 + 0.5) * z + unione.xy)) - 1;
    const uint riga = uint(7 * z) + 4;
    for (uint i = n0; i < riga * riga; i += 64)
    {
        const float4 s = A0[clamp(angolo + int2(i % riga, i / riga), 0, schermo - 1)];
        vicini[i] = float4(chiaroCroma(dolce(s.rgb)), s.a);
    }
    GroupMemoryBarrierWithGroupSync();
    const int2 q = id.xy;
    if (any(q >= mostrata)) return;
    const float2 centro = (q + 0.5) * z + unione.xy;        // il suo mezzo, dove l'ha messo questo fotogramma
    const int2 lui = int2(floor(centro));                   // il pixel del mondo che lo mostra adesso
    const float2 dista = lui + 0.5 - centro;                // e quanto ne è lontano il mezzo: dall'altra parte (lato) c'è il secondo più vicino
    const int2 lato = int2(dista.x > 0 ? -1 : 1, dista.y > 0 ? -1 : 1);
    const int mio = (lui.y - angolo.y) * int(riga) + lui.x - angolo.x, passo = lato.y * int(riga);
    const float4 ora = vicini[mio], accX = vicini[mio + lato.x], accY = vicini[mio + passo], accXY = vicini[mio + passo + lato.x],
        oltreX = vicini[mio - lato.x], oltreY = vicini[mio - passo];
    const bool vivo = ora.a >= 7;                           // un personaggio: com'è adesso
    // I colori, da qui in poi, rispetto al suo
    const float3 c1 = accX.rgb - ora.rgb, c2 = accY.rgb - ora.rgb, c3 = accXY.rgb - ora.rgb, c4 = oltreX.rgb - ora.rgb, c5 = oltreY.rgb - ora.rgb;
    const float4 quattro = float4(ora.a, accX.a, accY.a, accXY.a), arriva4 = frac(quattro);
    const bool4 figura4 = quattro >= 7;
    const bool accanto = any(figura4) || oltreX.a >= 7 || oltreY.a >= 7;
    const float4 lungo = float4(dista.x, dista.x + lato.x, dista.y, dista.y + lato.y);      // i due per verso
    const float4 w2 = peso(lungo * grande, unione.z);
    const float4 w4 = w2.xyxy * w2.zzww;
    float4 p4 = select(figura4, 0, w4);                 // chi si muove non entra nel conto di quello che gli sta accanto
    float4 quali = float4(!figura4.yz, oltreX.a < 7, oltreY.a < 7);
    float2 via = 0, suoPasso = 0;                           // di quanto si è mosso: in pixel mostrati, e in quelli disegnati
    const float2 scorre = prima.x == 1 ? prima.yz : 0;      // e di quanto, al contrario, è scorso il mondo
    bool segue = false, passa = accanto;                    // un personaggio, o il pixel accanto se lui gli sta davanti (Accumula); qui accanto c'è chi non sta fermo
    [branch] if (accanto && figura.z > 0)
    {
        const int2 p = lui + finestra.xy;
        const float4 mia = A2[p];
        if (vivo) segue = andato(mia, via);
        else
        {
            const int2 dove[5] = {int2(lato.x, 0), int2(0, lato.y), lato, int2(-lato.x, 0), int2(0, -lato.y)};
            const bool suoi[5] = {figura4.y, figura4.z, figura4.w, oltreX.a >= 7, oltreY.a >= 7};
            float davanti = mia.z > 1.5 ? p.y + mia.x - 1 : -1e6;
            passa = false;
            for (int k = 0; k < 5; k++)
            {
                if (!suoi[k]) continue;
                const float4 f = A2[p + dove[k]];
                float2 d;
                const bool sa = andato(f, d);
                passa = passa || !sa || min(dot(d, d) * grande * grande, dot(d * grande + scorre, d * grande + scorre)) >= 0.0625;
                if (k > 2 || !sa || p.y + dove[k].y + f.x < davanti) continue;
                davanti = p.y + dove[k].y + f.x;
                via = d;
                segue = true;
            }
        }
        if (segue)
        {
            suoPasso = via;
            via *= grande;
            const float2 da = lui + 0.5 - (q + 0.5) * z - figura.xy;
            const float4 f2 = exp(-pow(float4(da.x, da.x + lato.x, da.y, da.y + lato.y) * grande, 2) * figura.z);
            p4 = select(figura4, f2.xyxy * f2.zzww, w4);
            quali = 1;
        }
    }
    // Il contorno di chi sta fermo: spostandosi, il pixel vede una volta lui e una volta il mondo. Quello che se n'è visto vale per tutti e due, e resta suo anche nei
    // fotogrammi in cui lui lì non si vede (tre di fila: poi se n'è andato). Di chi cammina no: lascerebbe una scia. Fermo è chi non si sposta sullo schermo, e chi non
    // si sposta nel mondo: mentre la vista scorreva una porta, una cassa, chi aspetta diventavano uno che cammina, con la metà dei fotogrammi, e la loro luce scattava
    const bool sosta = segue && min(dot(via, via), dot(via + scorre, via + scorre)) < 0.0625;
    // L'acqua corre, e di prima se ne tiene poco: guardandola ogni volta un po' spostata, brulicava. In mezzo si ricava da tutti e quattro, che è sempre lo stesso
    // valore da qualunque parte li si guardi; dove tocca qualcosa, e il pixel vede ora lei e ora la terra, si mette insieme come la terra
    const bool onda = floor(ora.a) == 5, largo_ = onda && all(floor(quattro) == 5) && all(floor(float2(oltreX.a, oltreY.a)) == 5);
    float bassa = 0;                                        // quanti fotogrammi se ne tengono: quattro, e fino a dodici dove è bassa e si vede il fondo, che sta fermo
    [branch] if (largo_)
    {
        p4 = uscita.w * float4(1 - abs(dista.x), abs(dista.x), 1 - abs(dista.x), abs(dista.x)) * float4(1 - abs(dista.yy), abs(dista.yy));
        bassa = round(lerp(9, 4, smoothstep(0.25, 0.75, G[lui + finestra.xy].z)));
    }
    // Davanti a una fiamma, a una magia, sotto il lampo del segno sopra la testa di uno: la loro luce su quello che c'è lì cambia a ogni fotogramma. Dei quattro pixel
    // del gruppetto uno solo la vedeva subito, e il segno era a puntini. Si mette insieme come l'acqua; quello che splende sempre uguale no, e nemmeno il segno, che
    // il suo lampo non lo prende (Illumina)
    const bool segno = floor(ora.a) == 3;
    float brucia = 0;
    [branch] if (fuoco > 0 && !largo_ && !segno && (!vivo || segue) && segue == sosta)
    {
        const int2 p = lui + finestra.xy;
        const float3 arde = Fu[p].rgb;
        [branch] if (any(arde > 0.004))
        {
            const float3 sola = arde - suaLuce(A4, p).rgb;
            brucia = smoothstep(0.004, 0.03, max(sola.r, max(sola.g, sola.b)));
            p4 = lerp(p4, uscita.w * float4(1 - abs(dista.x), abs(dista.x), 1 - abs(dista.x), abs(dista.x)) * float4(1 - abs(dista.yy), abs(dista.yy)), brucia);
        }
    }
    const float pesi = dot(p4, 1) + 1e-4;
    const float3 misto = (c1 * p4.y + c2 * p4.z + c3 * p4.w) / pesi;
    // Mentre lo zoom cambia, la storia si rilegge fra un pixel e l'altro e si ammorbidisce: appena si ferma deve contare poco
    const bool intera1 = prima.x == 1 && all(prima.yz == round(prima.yz));
    const float adesso = segue ? arriva4.x : min((dot(arriva4, p4) + arriva4.x * 1e-4) / pesi, 0.99);
    const float2 h = segue ? q + 0.5 - via : (q + 0.5) * prima.x + prima.yz;
    const float4 storia1 = (!vivo || segue) && prima.w > 0 && all(h >= 0) && all(h < float2(mostrata)) ? A1[int2(h)] : 0;
    const uint segni = segnata(storia1.a), attesa = segni >> 9 & 3;
    const bool era_ = segni >> 15 != 0, suo = segue || (era_ && attesa > 1), lascia = !segue && era_ && attesa == 1;
    const float tanti = segue && !sosta ? 7 : intera1 ? 15 : 3;
    const float quanti = segue ? era_ || sosta ? float(segni >> 11 & 15) : 0 : era_ && !attesa ? 0 : min(float(segni >> 11 & 15), quattro.x < 1 || segno || (onda && !largo_) ? round(lerp(15, 4, brucia)) : largo_ ? bassa : 7 - floor(quattro.x));
    float3 nuovo;
    float n = 1, arrivava = adesso;
    uint fila = sosta ? 3 : 0;
    [branch] if (quanti >= 1)
    {
        // Quella di prima, riletta fra un pixel e l'altro, ogni volta si ammorbidisce un po': di chi si muove così se ne tiene meno
        const float2 fra = frac(via), mezzo = 4 * fra * (1 - fra);
        // ... ma di chi cammina mentre la vista lo segue, che sullo schermo sta quasi fermo, di più (Accumula)
        const float corre = sosta ? 1 : smoothstep(0.9, 2.5, length(via)), m1 = max(mezzo.x, mezzo.y);
        const float minimo = segue ? lerp(lerp(0.10, 0.14, m1), lerp(sosta ? unione.w : figura.w, 0.25, m1), corre) : unione.w;
        float a = quanti >= tanti ? minimo : max(1 / (insieme(quanti) + 1), minimo);
        // Se la luce cambia, quella di prima non vale più: se non è più da nessuna parte qui intorno, e nemmeno quella che c'era lì accanto (un lampo), o per
        // quattro fotogrammi di fila. Spostandosi, vicino a un orlo ne cade ora quella della cosa e ora quella della terra dietro: ricominciando ogni volta,
        // tremava
        const float era = arrivata(segni);
        const bool2 figura2 = float2(oltreX.a, oltreY.a) >= 7;
        const float2 arriva2 = frac(float2(oltreX.a, oltreY.a)), sotto2 = select(figura2, 1, arriva2), sopra2 = select(figura2, 0, arriva2);
        const float4 sotto = select(figura4, 1, arriva4), sopra = select(figura4, 0, arriva4);
        const float poca = min(min(min(sotto.x, sotto.y), min(sotto.z, sotto.w)), min(sotto2.x, sotto2.y)), tanta = max(max(max(sopra.x, sopra.y), max(sopra.z, sopra.w)), max(sopra2.x, sopra2.y));
        float cambia = suo || lascia ? saturate((abs(adesso - era) - (all(figura4) || (segue && !sosta) ? 0.10 : 0.35)) * 5) : saturate((max(poca - era, era - tanta) - 0.03) * 12);
        if (suo) fila = segue ? sosta ? 3 : 0 : attesa - 1;
        else if (!lascia)
        {
            fila = cambia > 0 ? min(attesa + 1, 3) : 0;
            [branch] if (cambia > 0 && attesa < 3)
            {
                float meno = era, piu = era;
                const int via4 = int(1.5 * grande + 0.5);
                static const int2 kIntorno[8] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1), int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1)};
                for (int k = 0; k < 8; k++)
                {
                    const uint s = segnata(A1[clamp(int2(h) + via4 * kIntorno[k], 0, mostrata - 1)].a);
                    if (contati(s, false) < 1) continue;
                    meno = min(meno, arrivata(s));
                    piu = max(piu, arrivata(s));
                }
                cambia = saturate((max(poca - piu, meno - tanta) - 0.07) * 25);
            }
        }
        n = quanti + ((segue && !sosta) || quanti < 8 || ign(q + varia.x + 37) * (insieme(quanti + 1) - insieme(quanti)) < 1);
        if (cambia > a)
        {
            a = cambia;
            n = max(min(n, 1 / a <= 8 ? floor(1 / a + 0.5) : floor(8 + log2(1 / (8 * a)) / 0.58496)), 1);
        }
        a = pesi / (uscita.w * (1 / a - 1) + pesi);
        const float uno = 1 / (1 + dot(quali, 1));
        const float3 media = (c1 * quali.x + c2 * quali.y + c4 * quali.z + c5 * quali.w) * uno;
        const float3 due = (c1 * c1 * quali.x + c2 * c2 * quali.y + c4 * c4 * quali.z + c5 * c5 * quali.w) * uno;
        const bool cammina = segue && !sosta;
        const float3 largo = (cammina ? lerp(1.6, 1.25, corre) : LARGO) * sqrt(max(due - media * media, 0)) + 1e-3;
        float3 vecchio = storia1.rgb;
        [branch] if (segue || !intera1) vecchio = storia(h);
        const float3 e = chiaroCroma(vecchio) - ora.rgb - media, k = abs(e) / largo;          // più lontano di così da quello che c'è intorno è qualcosa che non c'è più
        const float troppo = max(k.x, max(k.y, k.z));
        float3 di_prima = lerp(e, e / max(troppo, 1), !cammina && !lascia && quanti >= 8 ? prima.w : 1) + media, di_adesso = misto;
        // Dove uno che cammina ha ora la gonna, prima c'era lo scudo; e dove chi sta fermo ha tolto la mano ora c'è la veste. Dei quattro pixel del gruppetto uno solo
        // ha il mezzo vicino: gli altri tre restavano a quello di prima, e il personaggio era tutto a puntini. Prendono insieme quello che si vede adesso, fra i
        // quattro. Se di prima non c'è più niente lo dicono i quattro pixel dell'immagine lì intorno, presi come uno: lo stesso per tutti e quattro
        [branch] if (segue)
        {
            const float2 tra = abs(dista);
            const float4 b = float4(1 - tra.x, tra.x, 1 - tra.x, tra.x) * float4(1 - tra.yy, tra.yy);
            const float3 liscia = c1 * b.y + c2 * b.z + c3 * b.w;
            const float3 salto = abs(chiaroCroma(A1.SampleLevel(fermo, round(h) / mostrata, 0).rgb) - ora.rgb - liscia) / (1.5 * sqrt(max(due - media * media, 0)) + 0.03);
            float falso = saturate(2 * max(cammina ? troppo : 0, max(salto.x, max(salto.y, salto.z))) - 2);
            // Lo dice anche il passo: qui accanto c'è qualcosa di lui che si è mosso altrimenti, e un fotogramma fa era qui davanti
            [branch] if (vivo && falso < 1)
                [loop] for (int k = 0; k < 25; k++)
                {
                    const int2 o = int2(k % 5, k / 5) - 2;
                    float2 d;
                    if (k != 12 && andato(A2[lui + finestra.xy + o], d) && any(abs(d - suoPasso) > 0.3) && all(abs(o - d + suoPasso) < 0.75)) falso = 1;
                }
            di_prima = lerp(di_prima, liscia, falso);
            di_adesso = lerp(di_adesso, liscia, falso);
            n = max(floor(lerp(n, 1, falso) + 0.5), 1);
        }
        nuovo = lerp(di_prima, di_adesso, a);
        arrivava = lerp(era, adesso, max(a, 0.0625));           // al passo dell'immagine (Accumula)
    }
    else
    {
        // Il primo fotogramma, e quello che non si mette insieme: un pixel visto da lontano farebbe quadretti, qui sta fra i quattro
        const float2 tra = abs(vivo ? lui + 0.5 - (q + 0.5) * z : dista);
        const float4 b = (figura4 == vivo) * float4(1 - tra.x, tra.x, 1 - tra.x, tra.x) * float4(1 - tra.yy, tra.yy) + float4(1e-3, 0, 0, 0);
        const float3 liscia = (c1 * b.y + c2 * b.z + c3 * b.w) / dot(b, 1);
        nuovo = lerp(liscia, misto, vivo && !segue ? 0 : saturate(pesi / uscita.w - 1));
    }
    const float3 fatto = max(daChiaroCroma(nuovo + ora.rgb), 0);
    U0[q] = vivo && !segue ? float4(fatto, 0) : riposta(fatto, suo, min(n, tanti), fila, arrivava, ign(q + varia.x));
    UO[q] = (suo ? n < 4 : passa) ? 0.6 : 0;                // il bordo fra lui e il mondo si leviga ancora (smaa.hlsl)
}
[numthreads(8, 8, 1)] void AccumulaR(uint3 id : SV_DispatchThreadID, uint3 gruppo : SV_GroupID, uint n : SV_GroupIndex) { faiRiporta(id, gruppo, n); }

// La nitidezza del mondo (varia.y, 0..1; [Render] Sharpness), prima di pioggia, nebbia e aloni: più stacco dai quattro pixel attorno, mai
// oltre quello che c'è fra loro (niente bordi chiari), e meno dove un pixel è solo diverso da tutti gli altri: quello è grana. Il limite è
// quello di FidelityFX RCAS (AMD, MIT)
float3 vista2(int2 q) { return sqrt(A0[clamp(q, 0, mostrata - 1)].rgb); }
// Il terreno ne ha di meno (dettaglio.x): i fili d'erba e i sassi restano, ma chi ci cammina sopra stacca di più
float3 nitida(int2 p, int2 lui)         // lui: il pixel del mondo
{
    if (varia.y <= 0) return A0[p].rgb;
    float quanta = varia.y;
    // Nel mondo disegnato più piccolo una sola misura, quella di mezzo: ogni fotogramma lo guarda un po' spostato, e sul bordo di un palo il pixel sotto era ora il
    // palo e ora la terra: più nitido e meno nitido a fotogrammi alterni, tremava
    [branch] if (dettaglio.x != varia.y)
    {
        if (uscita.z < 1) quanta = 0.5 * (dettaglio.x + varia.y);
        else if (C[lui].a < 0.5 && abs(G[lui].z) < 0.02) quanta = dettaglio.x;
    }
    // Chi è vivo è la cosa da guardare. Nel mondo disegnato più piccolo no: lì i suoi orli sono meno fermi, e più nitidi brulicavano
    // Da fermo. Chi si muove cade ogni volta fra altri pixel, e più è nitido più gli si accendono e si spengono addosso: lì ne ha meno, e non trema più di prima
    [branch] if (uscita.z >= 1 && addosso.z > 0 && personaggio(G[lui]))
    {
        float2 passo;
        const float va = andato(Fl[lui], passo) ? smoothstep(0.02, P_VELOCE, length(passo)) : cammina(Fl[lui]) ? 1 : 0;
        quanta = lerp(quanta, min(lerp(P_NITIDO, P_NITIDOVA, va) * max(quanta, 0.5), 1.4), addosso.z);
    }
    const float3 e = vista2(p), b = vista2(p + int2(0, -1)), d = vista2(p + int2(-1, 0)), f = vista2(p + int2(1, 0)), h = vista2(p + int2(0, 1));
    const float3 basso = min(min(b, d), min(f, h)), alto = max(max(b, d), max(f, h));
    const float3 a = -min(basso, e) / max(4 * alto, 1e-4), z = (1 - max(alto, e)) / min(4 * basso - 4, -1e-4);
    const float3 l3 = max(a, z), P = float3(0.25, 0.65, 0.10);
    const float grande = max(dot(max(alto, e), P) - dot(min(basso, e), P), 1e-4);
    const float solo = saturate(abs(dot(0.25 * (b + d + f + h) - e, P)) / grande);
    const float l = clamp(max(l3.r, max(l3.g, l3.b)), -0.1875, 0) * quanta * (1 - 0.5 * solo);
    const float3 o = saturate((l * (b + d + f + h) + e) / (4 * l + 1));
    return o * o;
}
#else
float3 intera(float3 c) { return c; }
#endif

// ------------------------------------------------------------------------------------------------ nebbia, aloni, lucciole
// A0 scena (par.x 1: compressa, da Accumula), A1 maschere a 1/8, A4 il rilievo com'è disegnato (nel banco A2, la luce sfocata a 1/32). Scrive anche quanta parte della luce che si vede lì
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

// Una magia, o il soffio di un drago, sono cento scintille una sull'altra, e il gioco le somma: dal bianco dello schermo in su la somma diceva solo «bianco», e
// l'alone copriva mezzo schermo. Fino a 0,85 (la lava, le fiamme, le lanterne) resta com'è; oltre, la forza si ferma poco più su e il colore resta il suo,
// che schiarisce appena dov'è più fitta. Quello che torna è già luce, non più colore dello schermo; l'arancio, che da luce è quasi rosso, lì resta arancio
float3 raccolta(float3 a)
{
    const float m = max(a.r, max(a.g, a.b));
    if (m <= 0.85) return pow(a, 2.2);
    const float n = 0.85 + 0.40 * (1 - exp(-(m - 0.85) / 1.6));
    const float3 tinta = lerp(a / m, min(a / n, 1), 0.36 * (1 - exp(-0.18 * (m - 0.85))));
    return pow(n, 2.2) * pow(tinta, lerp(2.2, 1.7, smoothstep(0.85, 2.5, m)));
}

#ifndef BANCO
// La fiamma di una torcia che un abitante porta in giro (render/crowd.cpp). q: dalla sua testa, in pixel del gioco, y in giù; f: la sua fase. Una lingua
// larga al piede che si assottiglia, si piega e guizza: gialla nel mezzo, arancio ai bordi e in punta
float3 fiammaTorcia(float2 q, float f)
{
    const float t = tempo * 1.9 + f, alta = 17 * (0.88 + 0.12 * sin(t * 3.1 + 1.7 * sin(t * 1.9))), h = (4 - q.y) / alta;
    if (h <= -0.15 || h >= 1.1) return 0;
    const float piega = h * h * (22 * vento + 1.6 * sin(t * 4.3 - 5.5 * h)) + 0.9 * h * sin(t * 7.9 - 9 * h);
    const float mezza = 4.1 * smoothstep(-0.15, 0.22, h) * pow(saturate(1.08 - h), 0.75), d = abs(q.x - piega) / max(mezza, 0.4);
    const float c = smoothstep(1.25, 0.45, d) * smoothstep(-0.15, 0.05, h) * smoothstep(1.1, 0.75, h), cuore = saturate(1.1 - d) * saturate(1.15 - 0.95 * h);
    return c * lerp(float3(1.5, 0.42, 0.06), float3(3.2, 1.9, 0.62), cuore);
}
#endif

void faiAria(uint3 id)
{
    if (any(int2(id.xy) >= mostrata)) return;
    const float2 pf = nelMondo(id.xy);
    const uint2 p = uint2(pf + 0.5);
    float2 uv = (pf + 0.5) / dim;
#ifdef BANCO
    float3 fuori = A0[id.xy].rgb;
#else
    float3 fuori = par.x > 0 ? intera(nitida(id.xy, p)) : A0[id.xy].rgb;
#endif
#ifndef BANCO
    [branch] if (volo.w > 0 && G[p].z > -1.5)
    {
        // Su quello che sta in alto l'ombra cade più indietro, lungo la luce. A3: dove arriva il sole
        const float alto = G[p].x;
        const float2 d = (float2(pf.x, pf.y + alto) + 0.5 - alto / SU_Y * float2(verso.x, 0.5 * verso.y) / max(verso.z, 0.3) - volo.xy) / volo.z * float2(1, 2);
        [branch] if (dot(d, d) < 56 * 56) fuori *= 1 - volo.w * rapace(float2(dot(d, ali.xy), dot(d, float2(-ali.y, ali.x)))) * A3.SampleLevel(fermo, uv, 0).x;
    }
#endif
#ifdef BANCO
    if (nebbia > 0) fuori = velata(fuori, p, A1.SampleLevel(fermo, uv, 0).z, morbida(A2, (id.xy + 0.5) / mostrata).rgb);
#endif
    float3 nellaria = 0, propria = 0;                       // la luce delle lampade che le gocce e i fiocchi incontrano cadendo; quella che brilla
    [branch] if (lampade > 0)
        [loop] for (uint2 resta = aloniQui(p - finestra.xy); any(resta != 0);)
        {
            const uint i = prossima(resta);
            const float d = length(pf - float2(lamp[i].x, lamp[i].y - lamp[i].z));
            if (d > 430 * S) continue;
            const float4 suo = ALONE(i);
            const float viva = 2.85 * exp(-d * d / (40.5 * S * S));
            if (pioggia + neviga > 0) nellaria += suo.rgb * (FORZA(i) * exp(-d / (75 * S)));
#ifndef BANCO
            const bool torcia = tinta[i].w >= 7000 && tinta[i].w < 10000;
            [branch] if (torcia && d < 30 * S)
                fuori += fiammaTorcia((pf - float2(lamp[i].x, lamp[i].y - lamp[i].z)) / S, FASE(i)) * (suo.a * fiamma(i) * (0.45 + 0.55 * lampade));
#else
            const bool torcia = false;
#endif
            fuori += suo.rgb * (suo.a * ((MODO(i) == 0 && !torcia ? viva : 0) + 0.24 * exp(-d / (24 * S)) + 0.05 * exp(-d / (85 * S))));
            propria += suo.rgb * (suo.a * viva);            // anche del vetro di un lampione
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
        if (G[p].z < 0.02) fuori += nellaria * (0.45 * schizzi(q) * (G[p].w > 0.9 ? 1 : 1 - alChiuso(float2(p.x, p.y + G[p].x))) * saturate(dot(Nt[p].xyz, SU) * 1.6 - 0.5));
    }
#endif
    fuori *= esposizione;
    propria *= esposizione;
    float3 acceso = 0;
#ifdef BANCO
    acceso = Fu[p].rgb;
#else
    [branch] if (fuoco > 0)
    {
        // Quello che sta fermo, e un personaggio, questo fotogramma li ha messi un po' più in là (ff.hlsl, beside): la loro luce si rilegge lì, o vibra. Una
        // fiamma, una magia non le sposta nessuno: rilette là, vibrano loro
        // (Il lampo del segno sopra la testa di chi sta fermo invece sì: device.cpp, setSign. Fl.w: luce.h, kSign)
        const bool segno = Fl[p].w < -0.2, lui = !segno && Fl[p].z > 2.2 && Fl[p].z < 2.5;
        float3 resto;
        splendeFermo(A4, pf + (segno ? unione.xy : lui && figura.z > 0 ? figura.xy : 0), acceso);
        [branch] if (!lui) propria += splendeFermo(A4, pf + unione.xy, resto);
    }
#endif
    [branch] if (fuoco > 0 && any(acceso > 0))
    {
        // la lava non è uguale dappertutto: zone più calde che scorrono piano (e la trama ripetuta non si nota)
        float2 q = posto(pf);
        float caldo = nuvole(q + tempo * float2(11, 4), 260) * 0.6 + nuvole(q - tempo * float2(7, 9), 90) * 0.4;
        float vivo = lerp(0.38, 1.50, smoothstep(0.30, 0.70, caldo));
#ifdef BANCO
        // cristalli, braci, lanterne: un respiro appena, e di giorno la loro luce si vede poco
        if (pieno(C[p].a)) vivo = lerp(0.85, 1.15, smoothstep(0.25, 0.75, nuvole(q + tempo * float2(23, 31), 70))) * lerp(0.42, 1.0, saturate(lampade));
#else
        if (pieno(C[p].a)) vivo = respiro(pf);
#endif
#ifdef BANCO
        const float grande = 0;
        const float3 splende = raccolta(acceso) * (2.6 * fuoco * vivo);
#else
        // A2: Fl di Illumina. Una fiamma intorno alla quale non brilla niente di verde o d'azzurro è fuoco anche dov'è bianca
        const float mio = max(acceso.r, max(acceso.g, acceso.b)), grande = saturate(morbida(A2, uv).a * 1.5) * smoothstep(-0.10, 0, (acceso.r - max(acceso.g, acceso.b)) / mio);
        const float3 splende = lerp(raccolta(acceso) * (2.6 * fuoco * vivo), soffio(acceso) * fuoco, grande);
#endif
        // Dov'è fitta copre quello che ha dietro: sommata alla sabbia chiara una fiamma diventava color crema
        fuori *= 1 - lerp(0.55, 0.85, grande) * smoothstep(0.85, 3.5, max(acceso.r, max(acceso.g, acceso.b)));
        fuori += splende;
        propria += splende;
    }
    float brilla = max(propria.r, max(propria.g, propria.b)) / max(max(fuori.r, max(fuori.g, fuori.b)), 1e-3);
#ifdef BANCO
    U0[id.xy] = float4(fuori, saturate(brilla));
#else
    U0[id.xy] = float4(fuori, cammina(Fl[p]) ? -1 - saturate(brilla) : saturate(brilla));       // sotto zero: chi cammina (spostata)
#endif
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

// Quello che un piede in corsa alza dalla neve, uno sbuffo basso e una manciata di briciole che ricadono; o dall'acqua: un cerchio che si allarga a terra e
// poche gocce sottili, più svelte, che si vedono allungate nel verso in cui vanno.
// a: dov'è il piede, fin dove arriva; b: quanto, da quanti secondi, seme, 4 (neve) o 5 (acqua) più il verso in cui va
float spruzzo(float2 p, float4 a, float4 b)
{
    const float2 q = (p - a.xy) * 40 / a.w;
    if (any(abs(q) > 40)) return 0;
    const float t = b.y, va = 1 - exp(-4 * t);
    float2 v;
    sincos(6.2832 * frac(b.w), v.y, v.x);
    [branch] if (b.w >= 5)
    {
        const float2 o = q / float2(1, 0.5);
        const float l = (length(o) - 4 - 17 * va) / (1.3 + 2.2 * va);
        float gocce1 = 0.36 * exp(-l * l) * saturate(1 - t / 0.5);
        for (int j = 0; j < 9; j++)
        {
            const uint h = caso(int2(j, int(b.z * 977)));
            const float su = 48 + 84 * caso1(h, 0), alto = su * t - 250 * t * t;
            if (alto < 0) continue;
            const float2 va1 = v * -(4 + 46 * caso1(h, 8)) + float2(-v.y, v.x) * (caso1(h, 16) - 0.5) * 74, corre = float2(va1.x, 0.45 * va1.y - su + 500 * t);
            const float2 d = q - float2(va1.x * t, 0.45 * va1.y * t - alto), dir = corre / max(length(corre), 1);
            const float g = 0.50 + 0.35 * caso1(h, 4), lunga = 1 + 0.022 * length(corre);
            const float2 f = float2(dot(d, dir) / lunga, dot(d, float2(-dir.y, dir.x))) / g;
            gocce1 += 0.80 * exp(-dot(f, f));
        }
        return b.x * min(gocce1, 1);
    }
    const float2 e = (q - float2(-v.x * 13 * va, -0.45 * v.y * 13 * va - 5 * va)) / ((6 + 13 * va) * float2(1, 0.62));
    const float n = 0.66 * nuvole(e + float2(9.7, 4.1) * b.z, 0.60) + 0.34 * nuvole(e + float2(3.1, 7.7) * b.z, 0.26);
    float somma = 0.55 * smoothstep(0.0, 1.25, (1 - dot(e, e)) * 1.55 - 1.05 * (1 - n) + 0.10) * saturate(1 - t / 0.8);
    for (int i = 0; i < 14; i++)
    {
        const uint h = caso(int2(i, int(b.z * 977)));
        const float alto = (38 + 60 * caso1(h, 0)) * t - 130 * t * t;
        if (alto < 0) continue;
        const float2 va2 = (v * -(6 + 52 * caso1(h, 8)) + float2(-v.y, v.x) * (caso1(h, 16) - 0.5) * 66) * t;
        const float2 d = q - float2(va2.x, 0.45 * va2.y - alto);
        const float g = 0.55 + 0.65 * caso1(h, 4);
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

// Il portale degli orchi (render/smoke.cpp, gate): in piedi sulla sua riga un anello di fuoco, dentro un gorgo scuro che gira. a: il mezzo, la riga di terra (due
// volte) e mezza larghezza; b: quanto è aperto (0..1), il lampo di quando si apre o si chiude, il seme, 10. Dà la luce che manda; w: quanto copre quello che sta dietro
float4 portale(float2 p, float4 a, float4 b)
{
    const float t = tempo + 7.3 * b.z;
    // Si apre come uno squarcio: prima alto e stretto, poi largo
    const float2 mezzi = a.w * float2(lerp(0.05, 1, smoothstep(0.22, 1.0, b.x)), 1.62 * smoothstep(0.0, 0.5, b.x)) + 0.5;
    const float2 q = (p - float2(a.x, a.z - mezzi.y)) / mezzi, g = (p - float2(a.x, a.z)) / a.w;       // sull'anello q è lungo 1; g: uguale in tutti e due i versi
    const float r = length(q);
    // Le lingue salgono: chi sta sopra l'orlo guarda in giù, quanto lo dice un rumore che va verso l'alto
    const float grosso = nuvole(g * float2(6.5, 3.9) + float2(5.1 * b.z, 3.9 * t), 1), fine = nuvole(g * float2(15, 9.5) + float2(-3.7 * b.z, 7.1 * t), 1);
    const float n = 0.60 * grosso + 0.40 * fine, lingua = saturate(2.6 * n - 0.80);
    const float2 giu = q + float2(0.15 * (fine - 0.5), 0.62 * lingua * lingua) * smoothstep(0.62, 1.0, r);
    const float d = length(giu) - 1;
    const float fuoco = exp(-d * d / (d > 0 ? 0.0075 : 0.0180)) * lerp(0.32, 1.30, smoothstep(0.25, 0.75, n)) + 0.42 * exp(-d * d / 0.0012);
    // Il gorgo: due trame che girano, quella vicina al mezzo più storta; in mezzo il buio
    const float storto = 3.8 * (1 - r) * (1 - r);
    float2 v, w;
    sincos(0.42 * t + storto, v.y, v.x);
    sincos(-0.23 * t + 1.7 * storto + 1, w.y, w.x);
    const float2 q1 = float2(q.x * v.x - q.y * v.y, q.x * v.y + q.y * v.x), q2 = float2(q.x * w.x - q.y * w.y, q.x * w.y + q.y * w.x);
    const float nubi = saturate(2.3 * (0.6 * nuvole(q1 * 3.4 + 31 * b.z, 1) + 0.4 * nuvole(q2 * 7.0 + 17, 1)) - 0.90);
    const float dentro = 1 - smoothstep(0.93, 1.01, r), orlo = exp(-max(1 - r, 0) / 0.075);
    const float3 gorgo = float3(0.200, 0.020, 0.006) * nubi * smoothstep(0.18, 0.95, r) + float3(0.55, 0.095, 0.014) * orlo * (0.20 + 0.8 * n) + float3(0.0016, 0.0008, 0.0014);
    const float3 brace = lerp(float3(0.50, 0.030, 0.005), float3(1.0, 0.27, 0.035), smoothstep(0.10, 0.70, fuoco)), vivo = lerp(brace, float3(1.0, 0.70, 0.27), smoothstep(0.85, 1.60, fuoco));
    const float alone = 0.075 * exp(-abs(r - 1) / 0.16) * b.x * lerp(0.6, 1, lampade) + b.y * exp(-2.1 * dot(g + float2(0, 1.6), g + float2(0, 1.6)) / 2.6);
    return float4(gorgo * dentro + vivo * fuoco * 2.6 + float3(1.0, 0.30, 0.07) * alone, saturate(max(dentro, 0.85 * fuoco)));
}

// Le sue scintille: nascono sull'anello e salgono girando
float favilleAnello(float2 p, float4 a, float4 b)
{
    const float2 q = float2(p.x - a.x, a.z - p.y) / a.w;
    float somma = 0;
    for (int i = 0; i < 26; i++)
    {
        const float t = tempo / (1.3 + 1.3 * frac(i * 0.618 + b.z)) + 0.37 * i + b.z, giro = floor(t), u = t - giro;
        const uint h = caso(int2(int(giro) + 977, i + 64 * int(b.z)));
        const float ang = 6.2832 * caso1(h, 0);
        const float2 nasce = float2(cos(ang), 1.62 * (1 + sin(ang)));
        const float2 d = (q - nasce - float2(0.10 * sin(6.2832 * (caso1(h, 8) + 1.3 * u)) + 0.25 * nasce.x * u, (0.45 + 1.25 * caso1(h, 16)) * u)) * a.w / S;
        const float grande = lerp(1.65, 0.75, u);
        somma += exp(-dot(d, d) / (grande * grande)) * sqrt(1 - u) * (0.65 + 0.35 * sin(37 * u + 2 * i));
    }
    return somma * b.x;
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
        somma += float2(dot(A0[int2((s + 0.5) / uscita.z)].rgb, PESI), 1);
    }
    if (somma.y < 1) return 0.35;
    const float luce1 = somma.x / somma.y / max(dot(pow(t.rgb / t.a, 2.2 * alza), PESI) * esposizione, 1e-3);
    return saturate((luce1 - 0.85 * dot(cielo, PESI)) / max(0.75 * dot(sole, PESI), 1e-3));
}

// Il sole (di notte la luna) che entra dalla finestra di una casa aperta (render/sunbeams.cpp): quella dipinta sulla parete in fondo a sinistra, che sale
// di uno ogni due. a: il mezzo della finestra, il piede del muro lì sotto, mezza larghezza, fin dove arriva la stanza; b: il davanzale e l'architrave da
// terra, quanta. x, riga, h: un punto della stanza, dove sta a terra e quanto è alto, in pixel; via: di quanto va a destra e in giù la luce per ogni passo,
// z: di quanto scende, w: quanti passi per ogni pixel dal muro. Dà quanta ce ne arriva (0..1), e in u la strada che ha fatto
float finestrata(float x, float riga, float h, float4 a, float4 b, float4 via, out float u)
{
    u = via.w * (riga - a.y + 0.5 * (x - a.x));
    const float X = x - a.x - u * via.x, Y = h + u * via.z, m = 1.8 * S + 0.045 * max(u, 0);
    // In mezzo ha il suo montante, che da vicino si legge e lontano si perde
    const float asta = 1 - 0.55 * exp(-X * X / pow(1.3 * S + 0.02 * max(u, 0), 2)) * saturate(1.3 - u / (150 * S));
    return smoothstep(-m, m, a.z - abs(X)) * smoothstep(-m, m, Y - b.x) * smoothstep(-m, m, b.y - Y) * asta * smoothstep(2 * S, 12 * S, u) * saturate((a.w + 8 * S - u) / (16 * S));
}

// Il fascio che si vede da qui: a terra e sulle cose (x), l'aria che attraversa lo sguardo, col suo pulviscolo (y, z), i vetri da cui entra (w)
float4 fascio(float2 s, float riga, float4 a, float4 b, float4 via)
{
    const float h = riga - s.y, muro = a.y - 0.5 * (s.x - a.x), alto = muro - s.y, r = 1.5 * S;
    float u;
    float4 f = float4(finestrata(s.x, riga, h, a, b, via, u), 0, 0, 0);
    f.w = abs(riga - muro) < 30 * S ? smoothstep(-r, r, a.z - abs(s.x - a.x)) * smoothstep(-r, r, alto - b.x) * smoothstep(-r, r, b.y - alto) : 0;
    // Verso chi guarda si sale e si viene avanti insieme: finché si è fra i due lati della finestra, e dentro la stanza
    const float X = s.x - a.x - u * via.x, passo = via.w * via.x, m = 6 * S;
    const float2 t = float2(max(max((X - a.z - m) / passo, -u / via.w), 0), min((X + a.z + m) / passo, (a.w - u) / via.w));
    if (t.y <= t.x) return f;
    float aria1 = 0;
    for (int k = 0; k < 8; k++)
    {
        const float z = lerp(t.x, t.y, (k + 0.5) / 8);
        float v;
        const float q = finestrata(s.x, riga + z, h + z, a, b, via, v);
        aria1 += q * exp(-v / (260 * S));
    }
    f.y = aria1 / 8 * (t.y - t.x) / (1.4 * a.z);
    // Poco pulviscolo, che si gira piano e si accende a tratti: uno ogni tanti riquadri, ancorati al mondo
    const float2 w = (s + finestra.xy + mondo) / S + float2(-1.1, 1.7) * tempo;
    const int2 c = int2(floor(w / 13));
    const uint h1 = caso(c);
    const float2 d = w - (c + 0.5) * 13 - 3.6 * float2(sin(tempo * (0.31 + 0.3 * caso1(h1, 0)) + 6.3 * caso1(h1, 8)), cos(tempo * (0.23 + 0.3 * caso1(h1, 4)) + 6.3 * caso1(h1, 16)));
    const float luccica = pow(saturate(0.5 + 0.5 * sin(tempo * (0.7 + caso1(h1, 12)) + 6.3 * caso1(h1, 20))), 3);
    f.z = caso1(h1, 2) < 0.55 ? exp(-dot(d, d) / 0.42) * luccica * saturate(3 * f.y) : 0;
    return f;
}

[numthreads(8, 8, 1)] void Fumo(uint3 id : SV_DispatchThreadID)
{
    const int2 visto = int2(id.xy + rett.xy);
    if (any(visto >= mostrata)) return;
    const float2 s = nelMondo(visto) - finestra.xy;         // nell'immagine, in pixel del mondo
    const int2 p = int2(s + 0.5) + finestra.xy;
    const float4 prima_ = A0[visto];
    float3 fuori = prima_.rgb;
    const float riga = s.y + G[p].x;                        // dove sta a terra quello che si vede qui
    const bool cosa = pieno(C[p].a);
    const float3 aria = cielo * 1.02 + sole * 0.33 + morbida(A2, (visto + 0.5) / mostrata).rgb * 0.30;
    float vede = 1, arde = 0;
    // In casa il sole viene un po' da dietro, verso chi guarda: la luce della finestra cade in mezzo alla stanza, a ogni ora
    const float gradi = 0.5 * atan2(verso.y, -verso.x) - radians(18), scende = 0.42 + 0.20 * saturate(verso.z / max(length(verso.xy), 0.01) - 0.3);
    const float4 via = float4(cos(gradi), -0.5 * sin(gradi), SU_Y * scende, 2 / (cos(gradi) - sin(gradi)));
    float4 entra = 0;
    for (uint i = 0; i < min(rett.w, 120u); i++)
    {
        const float4 a = Anello[rett.z + 2 * i], b = Anello[rett.z + 2 * i + 1];
        float terra = a.z;
        [branch] if (b.w > 9.5)
        {
            const float2 f = float2(s.x + 0.5 - a.x, s.y + 0.5 - a.z) / a.w;
            if (abs(f.x) > 2.1 || f.y > 1.05 || f.y < -5.2) continue;
            // La terra sotto è bruciata; chi sta davanti lo copre, e chi ne esce sta davanti
            const float bruciata = cosa ? 0 : b.x * smoothstep(0.12, 0.62, exp(-1.35 * (f.x * f.x * 0.42 + f.y * f.y * 1.75)) * (0.45 + 1.10 * nuvole(f * float2(6, 11), 1)));
            const float libero = cosa ? 1 - smoothstep(1 * S, 7 * S, riga - terra) : 1;
            const float4 e = portale(s + 0.5, a, b);
            const float forza = lerp(0.70, 0.62, lampade) * esposizione * libero;
            fuori = lerp(fuori * lerp(1, 0.17, bruciata), 0, e.a * libero) + (e.rgb * 3.1 + FUOCO * (17 * favilleAnello(s + 0.5, a, b))) * forza;
            vede *= 1 - e.a * libero;
            // Splende da sé: la curva di tono lo tratta come i fuochi del gioco anche a mezzogiorno, col cuore giallo
            arde = max(arde * (1 - e.a * libero), libero * saturate(0.9 * max(e.r, max(e.g, e.b))));
            continue;
        }
        [branch] if (b.w > 8.5)
        {
            const float2 f = float2(s.x + 0.5 - a.x, s.y - a.y);
            if (f.x < -a.z - 12 * S || f.x > a.w + a.z + 12 * S || f.y < -b.y - 0.5 * a.z - 12 * S || f.y > 0.5 * a.z + 0.36 * a.w + 12 * S) continue;
            entra = max(entra, b.z * fascio(s + 0.5, riga + 0.5, a, b, via));
            continue;
        }
        [branch] if (b.w > 6.5)
        {
            if (any(abs(s + 0.5 - a.xy) > a.w) || (cosa && riga - terra > 7 * S)) continue;
            const float4 f = foglia(s + 0.5, a, b);
            if (f.a < 0.01) continue;
            const float faccia = frac(b.w);
            fuori = lerp(fuori, pow(f.rgb, 2.2 * alza) * (cielo * 1.10 + sole * (lerp(0.22, 0.72, faccia) * solePresso(float2(a.x, a.z))) + morbida(A2, (visto + 0.5) / mostrata).rgb * 0.35) * esposizione, f.a);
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
                (cielo * lerp(0.95, 1.25, chiaro) + sole * lerp(0.25, 1.25, chiaro) + morbida(A2, (visto + 0.5) / mostrata).rgb * 0.35);
        }
        fuori = lerp(fuori, tinta * esposizione, q);
        vede *= 1 - q;
    }
    [branch] if (any(entra > 0.002))
    {
        // Dove arriva, il sole si aggiunge alla luce che c'è già, col colore di quello che tocca; i vetri della finestra si accendono
        const float3 suo = pow(C[p].rgb, 2.2 * alza) * sole;
        const float pieno_ = saturate(3 * dot(sole, float3(0.2126, 0.7152, 0.0722)) - 1.65);     // di giorno la stanza è chiara: il raggio lo è di più
        fuori += (suo * (lerp(0.95, 1.45, pieno_) * entra.x + 4.5 * entra.w) * vede + sole * (lerp(0.075, 0.15, pieno_) * min(entra.y, 1.2) + lerp(0.55, 0.85, pieno_) * entra.z)) * esposizione;
    }
    const float splende = saturate(splendore(prima_.a) * vede + arde);
    U0[visto] = float4(fuori, prima_.a < 0 ? -1 - splende : splende);
}
#endif

// lucciole: il mondo è diviso in celle di 286 x 143 pixel delle texture 2x, ognuna con la sua; ogni gruppo ne disegna una sopra la
// scena. Stanno sull'erba e si accendono piano. A0 = la scena prima delle lucciole
static const float2 CELLA = float2(286, 143);
#ifdef BANCO
#define MOSTRATO 1
#else
#define MOSTRATO uscita.z               // quanto è largo un pixel mostrato in quelli del mondo
#endif
float lucciola(float2 cella, out int2 visto)                                // quanto brilla quella di una cella, e dov'è (pixel mostrati, nel mondo disegnato così grande)
{
    visto = 0;
    float4 h = frac(sin(float4(dot(cella, float2(12.9898, 78.233)), dot(cella, float2(39.425, 11.135)), dot(cella, float2(93.989, 67.345)), dot(cella, float2(26.651, 47.153))) + 3.7) * 43758.5453);
    // Poche: sono una sorpresa. A gruppetti, in un prato su quattro, e lì una cella su sette: due o tre accese insieme, non cento per tutto lo schermo
    if (frac(sin(dot(floor(cella / 8), float2(17.17, 63.73)) + 1.3) * 43758.5453) > 0.25 || frac(h.z * 57.31) > 0.14) return 0;
    float t = tempo * (0.25 + 0.2 * h.z) + h.w * 60;
    float2 terra = ((cella + h.xy) * CELLA + float2(sin(t * 1.1 + h.x * 9) * 60 + sin(t * 0.37) * 90, cos(t * 0.8 + h.y * 9) * 25 + sin(t * 0.29 + 2) * 40)) * MEZZO - mondo;
    float alta = (14 + 16 * h.z + 6 * sin(t * 1.9)) * S;
    const int2 q = int2(terra.x, terra.y - alta);
    visto = int2(floor((float2(terra.x, terra.y - alta) - finestra.xy) / MOSTRATO));
    if (any(q < finestra.xy - 12) || any(q >= finestra.zw + 12) || terra.y >= disegnato.w - 1.0) return 0;
    float3 sotto = A1.SampleLevel(fermo, terra / dim, 0).rgb;               // solo dove a terra c'è erba, non sull'acqua, le case o la pietra
    if (pieno(C[int2(terra)].a) || G[int2(terra)].z > 0.3 || sotto.g < 0.02 || sotto.g < sotto.b * 1.18 || sotto.g < sotto.r * 0.86) return 0;
    float4 g = G[q];
    if (pieno(C[q].a) && q.y + g.x > terra.y + 4 * S) return 0;            // dietro a qualcosa
    return lucciole * pow(saturate(0.5 + 0.5 * sin(tempo * (0.9 + h.z) + h.w * 40)), 3);
}

// Un gruppo ne disegna una in sessantaquattro: ogni filo un punto ogni otto per otto, sempre lo stesso filo per lo stesso punto. Uno solo per tutti teneva
// ferma la scheda. Dei punti da q in poi, il primo che gli tocca:
int2 primo(int2 q, uint3 qui) { return q + ((int2(qui.xy) - q) & 7); }

[numthreads(8, 8, 1)] void Lucciole(uint3 id : SV_GroupID, uint3 qui : SV_GroupThreadID)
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
    float k = 1 / max(MEZZO * MEZZO / (MOSTRATO * MOSTRATO), 0.3);          // da lontano sono più piccole
    const int2 da = primo(dove[0] - R, qui);
    for (int y = da.y; y <= dove[0].y + R; y += 8)
        for (int x = da.x; x <= dove[0].x + R; x += 8)
        {
            int2 s = int2(x, y);
            float somma = 0;
            for (uint i = 0; i < quante; i++)
            {
                int2 e = s - dove[i];
                float d = dot(float2(e), float2(e)) * k;
                if (all(abs(e) <= R)) somma += forza[i] * (3.6 * exp(-d / 2.4) + 0.07 * exp(-d / 30.0));
            }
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

[numthreads(8, 8, 1)] void Farfalle(uint3 id : SV_GroupID, uint3 qui : SV_GroupThreadID)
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
        const int largo = min(int(ceil(3.6 * S)), 14);
        const int2 c = int2(floor(o)), da = primo(c - largo, qui);
        for (int j = da.y; j <= c.y + largo; j += 8)
            for (int i = da.x; i <= c.x + largo; i += 8)
            {
                const int2 s = int2(i, j);
                if (any(s < finestra.xy) || any(s >= finestra.zw) || pieno(C[s].a)) continue;
                const float2 d = (float2(s) + 0.5 - o) / (grande * float2(0.7 + 1.5 * abs(ca), 1.05));
                const float buio = 0.34 * forza * exp(-dot(d, d));
                if (buio > 0.01) U0[s - finestra.xy] = float4(A0[s - finestra.xy].rgb * (1 - buio), A0[s - finestra.xy].a);
            }
    }
    const uint tipo = caso1(h1, 4) * 4.99;
    const float3 luce3 = (cielo * 1.05 + sole * (0.35 + 0.60 * abs(ca))) * esposizione, tinta = TINTE[tipo] * luce3, orlo3 = float3(0.020, 0.016, 0.013) * luce3;
    const int2 mezzo = int2(floor(q)), suoi = primo(mezzo - raggio, qui);
    for (int y = suoi.y; y <= mezzo.y + raggio; y += 8)
        for (int x = suoi.x; x <= mezzo.x + raggio; x += 8)
        {
            const int2 s = int2(x, y);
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
// A0 scena, A1 il bagliore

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

#ifndef BANCO
// Il bagliore a ridosso dei bordi (A0: a 1/8, 1/16 o 1/64 dell'immagine). Di là la scena non c'è, ma nel margine disegnato lava, fuochi e lanterne sì (Fl: la loro
// luce, ridotta), e qui splendono come in Aria: il loro alone arriva sulle rocce prima di loro. Ripetendo l'ultima riga, come fa Sfoca, l'alone di un lago di lava
// nasceva tutto in due passi appena toccava il bordo (27/12/2026). Il resto, la neve e la sabbia al sole, si ripete come prima.
// par: quanti pixel mostrati è largo un punto, quante righe ci sono in più sopra e sotto, sigma, quante letture di Fl per lato
float3 alone(int2 q, int2 d)
{
    const float4 v = A0[clamp(q, 0, d - 1)];
    [branch] if (all(q >= 0) && all(q < d)) return v.rgb;
    float3 r = v.rgb * (1 - saturate(v.a / max(max(v.r, max(v.g, v.b)), 1e-4))), tot = 0;
    [branch] if (fuoco > 0)
    {
        const int n = int(par.w);
        [loop] for (int i = 0; i < n * n; i++)
        {
            const float2 w = (q + (float2(i % n, i / n) + 0.5) / n) * par.x * uscita.z + finestra.xy;
            const float3 luce = Fl.SampleLevel(fermo, w / dim, 0).rgb;
            [branch] if (any(luce > 0)) tot += clamp(lerp(raccolta(luce) * (2.6 * fuoco * (pieno(C[clamp(int2(w), 0, int2(dim) - 1)].a) ? respiro(w) : calda(w))), soffio(luce) * fuoco, fiammante(luce) * smoothstep(0.9, 2, max(luce.r, max(luce.g, luce.b)))) - 0.85, 0, 40);
        }
        r += tot / (n * n);
    }
    return r;
}
[numthreads(8, 8, 1)] void SfocaOltre(uint3 id : SV_DispatchThreadID)
{
    int2 d; A0.GetDimensions(d.x, d.y);
    if (any(id.xy >= rett.zw)) return;
    const int2 q = int2(id.x, int(id.y) - int(par.y));
    const int R = (int)ceil(par.z * 2.6);
    float3 tot = 0; float pesi = 0;
    [loop] for (int i = -R; i <= R; i++)
    {
        const float w = exp(-i * i / (2 * par.z * par.z));
        tot += w * alone(q + int2(i, 0), d); pesi += w;
    }
    U0[id.xy] = float4(tot / pesi, 0);
}
[numthreads(8, 8, 1)] void SfocaGiu(uint3 id : SV_DispatchThreadID)        // ... e in verticale
{
    if (any(id.xy >= rett.zw)) return;
    const int R = int(par.y);
    float3 tot = 0; float pesi = 0;
    for (int i = -R; i <= R; i++)
    {
        const float w = exp(-i * i / (2 * par.z * par.z));
        tot += w * A0[int2(id.xy) + int2(0, R + i)].rgb; pesi += w;
    }
    U0[id.xy] = float4(tot / pesi, 0);
}
#endif

// Il bagliore tutto insieme, a 1/8: quello stretto, quello medio e quello largo. Sono già sfumati: qui dentro non perdono niente
[numthreads(8, 8, 1)] void Bagliore(uint3 id : SV_DispatchThreadID)         // A0 a 1/8, A1 a 1/16, A2 a 1/64
{
    float2 d; A0.GetDimensions(d.x, d.y);
    const uint4 zona = ZONA(uint2(d));
    const uint2 q = id.xy + zona.xy;
    if (any(q >= zona.zw)) return;
    const float2 uv = (q + 0.5) / d;
    U0[q] = float4(0.30 * A0[q].rgb + 0.22 * morbida(A1, uv).rgb + 0.14 * morbida(A2, uv).rgb, 0);
}

float3 curva(float3 x) { return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14)); }

#ifndef BANCO
// Il mondo si disegna su pixel interi (render/world_light.cpp, placeCamera): così i fotogrammi si mettono insieme senza sfumare. Ma la vista scorre di frazioni di pixel,
// e il mondo mostrato lì faceva un passo di uno, di uno, di nessuno: tremava, e più da lontano si guardava più si notava (28/12/2026). Mentre scorre si mostra dov'è
// davvero, riletto fra un pixel e l'altro. Il filtro (Mitchell e Netravali, B 0,2 e C 0,8) non passa giusto per i punti: chi lo fa è nitido quando il pezzo è zero e
// morbido quando è mezzo, e quella nitidezza che va e viene si vede ancora. Si somma compressa, come in Accumula. Chi cammina è già disegnato dov'è: resta com'è, con
// il pixel che ha intorno, e nella somma degli altri non entra
float4 pesi4(float f)                   // dei quattro punti intorno a uno che sta a `f` dal secondo
{
    const float4 d = float4(1 + f, f, 1 - f, 2 - f), d2 = d * d;
    const float4 dentro = d2 * (0.9 * d - 1.8) + 0.9333333, fuori_ = d2 * (4.2 - 0.8333333 * d) - 6.8 * d + 3.4666667;
    return float4(fuori_.x, dentro.y, dentro.z, fuori_.w);
}
float3 spostata(int2 p, float3 qui)
{
    const float2 h = p - avanzo.xy, c = floor(h), f = h - c;
    const float4 wx = pesi4(f.x), wy = pesi4(f.y);
    const int2 fine = mostrata - 1;
    float3 tot = 0;
    float pesi = 0;
    [branch] if (leggera)
    {
        // Cinque letture fra i pixel al posto di sedici, senza gli angoli
        const float2 w12 = float2(wx.y + wx.z, wy.y + wy.z), b = (c + float2(wx.z, wy.z) / w12 + 0.5) / mostrata, a = (c - 0.5) / mostrata, d = (c + 2.5) / mostrata;
        const float4 s0 = A0.SampleLevel(fermo, b, 0), s1 = A0.SampleLevel(fermo, float2(b.x, a.y), 0), s2 = A0.SampleLevel(fermo, float2(a.x, b.y), 0),
            s3 = A0.SampleLevel(fermo, float2(d.x, b.y), 0), s4 = A0.SampleLevel(fermo, float2(b.x, d.y), 0);
        if (min(min(s0.a, min(s1.a, s2.a)), min(s3.a, s4.a)) < -0.02) return qui;
        const float w0 = w12.x * w12.y, w1 = w12.x * wy.x, w2 = wx.x * w12.y, w3 = wx.w * w12.y, w4 = w12.x * wy.w;
        tot = w0 * dolce(s0.rgb) + w1 * dolce(s1.rgb) + w2 * dolce(s2.rgb) + w3 * dolce(s3.rgb) + w4 * dolce(s4.rgb);
        pesi = w0 + w1 + w2 + w3 + w4;
    }
    else
        for (int y = 0; y < 4; y++)
            for (int x = 0; x < 4; x++)
            {
                const int2 q = int2(c) + int2(x, y) - 1;
                const float4 s = A0[clamp(q, 0, fine)];
                if (s.a < 0)
                {
                    if (all(abs(q - p) <= 1)) return qui;
                    continue;
                }
                const float w = wx[x] * wy[y];
                tot += w * dolce(s.rgb);
                pesi += w;
            }
    if (pesi < 0.5) return qui;
    return intera(clamp(lerp(dolce(qui), tot / pesi, avanzo.z), 0, 0.998));
}
#endif

void faiFinale(uint3 id, bool oltre = false)
{
    if (any(int2(id.xy) >= mostrata)) return;
    uint2 p = id.xy;
    float2 uv = (p + 0.5) / mostrata;
    float3 x = A0[p].rgb;
#ifndef BANCO
    const float splende = splendore(A0[p].a);
    [branch] if (avanzo.z > 0 && A0[p].a >= 0)
    {
        x = spostata(p, x);
        uv -= avanzo.xy / mostrata;
    }
#endif
#ifdef BANCO
    if (bagliore > 0) x += bagliore * (0.30 * morbida(A1, uv).rgb + 0.22 * morbida(A2, uv).rgb + 0.14 * morbida(A3, uv).rgb);
#else
    if (bagliore > 0) x += bagliore * morbida(A1, uv).rgb;
#endif
    const float3 scena = x;
    x = curva(x);
    float vivo = 0;
#ifndef BANCO
    // La curva passa un colore per volta: nei chiari i tre si avvicinano e la sabbia arancione diventa crema. Lì, dove un colore c'è, il più forte fa la strada e gli
    // altri lo seguono in proporzione; non di notte, né sotto terra, né su ciò che splende, né sulla neve
    const float piu = max(scena.r, max(scena.g, scena.b)), cima = curva(piu.xxx).r;
    vivo = dettaglio.z * smoothstep(0.6, 0.9, pow(cima, 1 / 2.2)) * smoothstep(0.15, 0.5, 1 - min(scena.r, min(scena.g, scena.b)) / max(piu, 1e-4))
        * saturate(1 - 2 * lampade) * (1 - saturate(splende));
    x = lerp(x, scena * (cima / max(piu, 1e-4)), vivo);
#endif
    x = pow(x, 1 / 2.2);
    x = lerp(dot(x, 1.0 / 3).xxx, x, lerp(saturo, 1, vivo));
#ifndef BANCO
    if (oltre)
    {
        const float2 qf = nelMondo(p);
        const uint2 q = uint2(qf + 0.5);
        const float3 fuochi = Fl.SampleLevel(fermo, (qf + 0.5) / dim, 0).rgb;
        U1[p] = oltreIlBianco(scena, pow(saturate(x), 2.2), splende, pieno(C[q].a) ? 0 : G[q].z, 6 * max(fuochi.r, max(fuochi.g, fuochi.b)));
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
// 5 spessore, 6 tipo (rosso casa, verde oggetto, blu acqua o stanza) e vetro; con 10 in più tutto il mondo disegnato, rimpicciolito nell'immagine;
// 7: in alto a sinistra una riga per lampada, gli otto numeri di Posa a 16 bit per volta (motore/luce/lampade.py li legge); accanto le porte aperte;
// 8: la luce che esce dalle porte da sola, a 16 bit (rosso e verde), come se tutto guardasse in su; 9: l'ombra del sole e della luna da sola;
// 20 e 21: la geometria a metà misura con le case chiuse, la riga di terra e lo spessore a 16 bit (rosso e verde), in blu che cos'è
[numthreads(8, 8, 1)] void Vista(uint3 id : SV_DispatchThreadID)
{
    if (any(int2(id.xy) >= mostrata)) return;
    uint2 p = uint2(nelMondo(id.xy) + 0.5);
    uint cosa = uint(par.x);
    if (cosa == 7)
    {
        uint n = id.x / 2, b = id.x < 32 && id.y < 64 ? asuint(Lam[uint2(id.y, n < 8 ? n / 4 : n / 4 + 1)][n % 4]) >> (id.x % 2 ? 0 : 16) : 0;
        UF[id.xy] = float4(((b >> 8) & 255) / 255.0, (b & 255) / 255.0, 0, 1);
        return;
    }
    if (cosa == 29)                                         // la luce propria (Fu), un sedicesimo
    {
        UF[id.xy] = float4(saturate(Fu[p].rgb / 16), 1);
        return;
    }
    if (cosa >= 20)
    {
        const float4 c = (quanti.w & 512u) != 0 ? A1[p / 2] : A2[p / 2];
        const uint n = (uint)clamp(round(cosa == 20 ? c.x * 4 + 64 : abs(c.z) * 4), 0, 65535);
        UF[id.xy] = float4((n >> 8) / 255.0, (n & 255) / 255.0, interno(c) ? 1 : c.w < 0 ? 0 : 0.1 + 0.25 * c.w, 1);
        return;
    }
    bool intero = cosa > 10;
    if (intero)
    {
        float2 grande = disegnato.zw - disegnato.xy;
        float2 q = (id.xy + 0.5) * max(grande.x / mostrata.x, grande.y / mostrata.y);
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
    else if (cosa == 6) x = float3(g.w, pieno(C[p].a) ? 1 : 0, dentro(int2(p)) ? 1 : g.z) * 0.6 + n.w * 0.4;
    else if (cosa == 9) x = A0.SampleLevel(fermo, (p + 0.5) / dim, 0).x;
    else if (cosa == 8)
    {
        float esce = 0;
        float2 colma = 0;
        spalancate = 1;
        for (uint i = 0; i < min(quanti.z, 16u); i++) esce += daVano(i, p + 0.5, g.x, float3(0, 0, 1), g, pieno(C[p].a), colma);
        esce = saturate(max(esce, colma.x) * SOGLIE / 8) * 255;
        x = float3(floor(esce) / 255, frac(esce), 0);
    }
    if (intero && (any(int2(p) < finestra.xy) || any(int2(p) >= finestra.zw))) x *= 0.6;
    UF[id.xy] = float4(saturate(x), 1);
}
#endif
