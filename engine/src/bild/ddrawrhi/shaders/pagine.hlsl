// pagine.hlsl - le altre schermate del menu di Sacra Ancaria (23/12/2026): la scelta dell'eroe, carica partita, le opzioni, la rete. I
// quadri del gioco ridipinti in 4K e fino a 32:9, vivi come la home e con la stessa mano leggera: la foschia che scorre, i raggi che
// cambiano piano, l'acqua con le onde vere, le fiamme sui bracieri, il pulviscolo nella luce.
// Compilato da tools/re/gen_luce_shaders.py, usato da ddrawrhi/pagine.cpp.
//
// Le misure sono nelle unità della pagina del gioco (1024x768), che sta nel mezzo; il quadro è largo LARGO e alto 768.

cbuffer Pagina : register(b0)
{
    uint2 dim; float scala; float tempo;            // lo schermo; pixel per unità; secondi
    float2 origine; float2 topo;                    // il pixel del punto (0, 0) della pagina; il mouse, in unità
    float apre; float livello; float quante; float respiro;     // secondi da quando si vede; il livello da leggere; quante fiamme; la luce che sale e scende
    float4 sorgente;                                // dei raggi: x, y; il ventaglio, da che angolo a che angolo (0 = in giù, positivo a destra)
    float4 raggio;                                  // dei raggi: forza, fin dove, quanto fitti, quanto muovono la luce già dipinta
    float4 tinta;                                   // dei raggi e del pulviscolo; quanto pulviscolo
    float4 nebbia;                                  // la foschia: colore; quanta
    float4 corrente;                                // la foschia: dove va (unità al giro), secondi del giro, quanto scorre quella dipinta
    float4 acqua;                                   // l'orizzonte, quanto si increspa, i riflessi: forza e x di dove viene la luce
    float4 fiamma[4];                               // x, y del piede, altezza, quanto è inclinata
    float4 fuoco[4];                                // quanto arde adesso, quanto illumina attorno, seme, quanto è larga (in altezze)
    float4 cuore, manto;                            // il colore delle fiamme: dentro, e quanto fumo; fuori, e quanto riempie in mezzo
    float4 occhio;                                  // un punto acceso: x, y, raggio, forza
    float4 tocco[8];                                // onde nuove: x, z (celle), raggio, forza
    float4 carico;                                  // il caricamento: quanto è fatto (0-1), quanto brilla il fronte, quanto resta di prima, quanto c'è il sigillo
};
cbuffer Passo : register(b1)
{
    uint4 passo;
};

Texture2D<float4> Quadro : register(t0);            // il quadro (gamma dello schermo)
Texture2D<float4> Mappe : register(t1);             // foschia, aria (dove i raggi si vedono), acqua, lontananza
Texture2D<float> Rum : register(t4);                // nuvole ripetibili
Texture2D<float2> Onda : register(t5);
Texture2D<float4> Prima : register(t5);             // al posto delle onde, per il caricamento: quello che si vedeva prima
SamplerState fermo : register(s0);
SamplerState gira : register(s1);
RWTexture2D<float2> UOnda : register(u0);
RWTexture2D<unorm float4> UF : register(u1);

static const float LARGO = 2736, ALTO = 768;
static const int2 CELLE = int2(1024, 256);
static const float CELLA = 3, FUOCO = 1000, RIVA = 768, PRIMA = -240;

float3 lineare(float3 c) { return c * (c * (c * 0.305306011 + 0.682171111) + 0.012522878); }
float3 schermo(float3 c) { c = max(c, 0); return max(1.055 * pow(c, 0.416666667) - 0.055, 0); }
float luce(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float2 carta(float2 q) { return float2((q.x - 512) / LARGO + 0.5, q.y / ALTO); }
float rumore(float2 p) { return Rum.SampleLevel(gira, p, 0); }
float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float3 quadro(float2 q) { return lineare(Quadro.SampleLevel(fermo, carta(q), livello).rgb); }
float4 mappe(float2 q) { return Mappe.SampleLevel(fermo, carta(q), 0); }
float2 molle(float2 v, float2 m) { return v / (1 + abs(v) / m); }

// ------------------------------------------------------------------------------------------------ le onde (come nella home)
[numthreads(8, 8, 1)] void PagineOnde(uint2 id : SV_DispatchThreadID)
{
    int2 p = int2(id), m = CELLE - 1;
    float2 c = Onda[p];
    float s = Onda[min(p + int2(1, 0), m)].x + Onda[max(p - int2(1, 0), 0)].x + Onda[min(p + int2(0, 1), m)].x + Onda[max(p - int2(0, 1), 0)].x;
    float d = Onda[min(p + int2(1, 1), m)].x + Onda[max(p - int2(1, 1), 0)].x + Onda[clamp(p + int2(1, -1), 0, m)].x + Onda[clamp(p + int2(-1, 1), 0, m)].x;
    float h = 2 * c.x - c.y + 0.052 * ((4 * s + d) / 6 - 20.0 / 6 * c.x);
    h = lerp(h, c.x, 0.012) * 0.9945;
    float2 b = min(float2(p), float2(m - p)) / float2(24, 10);
    h *= saturate(0.90 + 0.10 * min(b.x, p.y > 128 ? b.y : 1));
    if (passo.x == 0)
    {
        for (uint i = 0; i < 8; i++)
        {
            float2 q = (float2(p) - tocco[i].xy) / max(tocco[i].z, 0.5);
            float r = dot(q, q);
            h += r < 9 ? tocco[i].w * (1 - 0.5 * r) * exp(-r) : 0;
        }
    }
    UOnda[p] = float2(h, c.x);
}

float altezza(float2 g)
{
    float2 i = floor(g - 0.5), f = g - 0.5 - i;
    int2 a = clamp(int2(i), 0, CELLE - 1), b = clamp(int2(i) + 1, 0, CELLE - 1);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Onda[a].x, Onda[int2(b.x, a.y)].x, f.x), lerp(Onda[int2(a.x, b.y)].x, Onda[b].x, f.x), f.y);
}

float3 piano(float2 q)
{
    float s = (RIVA - acqua.x) / max(q.y - acqua.x, 24);
    return float3((q.x - 512) * s, FUOCO * (s - 1), s);
}

float3 stagno(float2 e, float3 c0, float w)
{
    float3 P = piano(e);
    float2 g = float2(P.x / CELLA + CELLE.x / 2, (P.y - PRIMA) / CELLA);
    float in_ = saturate(min(min(g.x, CELLE.x - g.x) / 30, (CELLE.y - g.y) / 30));
    float hx = altezza(g + float2(1, 0)) - altezza(g - float2(1, 0)), hz = altezza(g + float2(0, 1)) - altezza(g - float2(0, 1));
    float2 onda = float2(hx, hz) * in_;
    float2 t = P.xy / float2(150, 260);
    const float u = 1.0 / 60;
    float2 a = t + float2(tempo * 0.010, -tempo * 0.014), b = t * 1.9 + float2(-tempo * 0.013, tempo * 0.010) + 0.37;
    float2 fine = float2(rumore(a + float2(u, 0)) - rumore(a - float2(u, 0)), rumore(a + float2(0, u)) - rumore(a - float2(0, u)))
        + 0.6 * float2(rumore(b + float2(u, 0)) - rumore(b - float2(u, 0)), rumore(b + float2(0, u)) - rumore(b - float2(0, u)));
    float2 n = onda + fine * acqua.y;
    float2 o = molle(float2(n.x * 74, n.y * 104) / lerp(1, P.z, 0.7), 10);
    float2 r = e + o;
    r.y = min(r.y, ALTO - 1);
    r = lerp(e, r, smoothstep(0.45, 0.97, mappe(r).b));             // sull'orlo dei sassi non si sposta
    float3 c = quadro(r);
    // la luce della gola sulle onde: scaglie sottili e coricate
    float2 s = float2((e.x - acqua.w) / 230, (e.y - 610) / 130);
    float sotto = exp(-dot(s, s));
    float punte = rumore(P.xy / float2(185, 44) + n * 0.35 + float2(tempo * 0.010, -tempo * 0.031)) * rumore(P.xy / float2(121, 31) - n * 0.35 - float2(tempo * 0.014, tempo * 0.022) + 0.4);
    float scaglie = smoothstep(0.34, 0.64, punte);
    c += tinta.rgb * acqua.z * (sotto * scaglie * scaglie * 0.55 + saturate(n.y * 1.6 + n.x * 0.7 - 0.10) * (0.07 + 0.40 * sotto));
    return lerp(c0, c, w);
}

// ------------------------------------------------------------------------------------------------ l'aria
// i raggi: un ventaglio dalla sorgente, lame di luce che cambiano piano
float raggi(float2 q)
{
    float2 d = q - sorgente.xy;
    float r = length(d), a = atan2(d.x, d.y);
    float n = rumore(float2(a * raggio.z + tempo * 0.0022, 0.21 + tempo * 0.0031)) * rumore(float2(a * raggio.z * 2.3 - tempo * 0.0029, 0.67 - tempo * 0.0024));
    float f = smoothstep(0.17, 0.50, n);
    f *= smoothstep(sorgente.z - 0.12, sorgente.z + 0.12, a) * smoothstep(sorgente.w + 0.12, sorgente.w - 0.12, a);
    return f * smoothstep(10, 90, r) * exp(-r / raggio.y);
}

float velature(float2 q, float2 v)                  // la foschia che passa: due strati a passo diverso
{
    float2 a = q / float2(520, 170) - v * tempo * 0.00055, b = q / float2(270, 100) - v * tempo * 0.00095 + 0.45;
    return smoothstep(0.28, 0.76, 0.6 * rumore(a) + 0.4 * rumore(b));
}

// il pulviscolo: granelli lontani fra loro, che scendono e vagano; si vedono dove passa la luce
float pulviscolo(float2 q)
{
    float tot = 0;
    for (int s = 0; s < 2; s++)
    {
        float lato = s ? 58 : 96;
        float2 p = q / lato + float2(tempo * (s ? 0.010 : 0.007), -tempo * (s ? 0.022 : 0.014)) + s * 17.3;
        float2 i = floor(p);
        float3 k = frac(sin(float3(dot(i, float2(127.1, 311.7)), dot(i, float2(269.5, 183.3)), dot(i, float2(419.2, 371.9)))) * 43758.5453);
        float2 c = 0.5 + (k.xy - 0.5) * 0.55 + 0.16 * float2(sin(tempo * (0.21 + 0.2 * k.z) + 6.28 * k.x), cos(tempo * (0.17 + 0.2 * k.y) + 6.28 * k.z));
        float2 d = (p - i - c) * lato;
        float g = s ? 0.62 : 0.85, vede = step(0.45, k.z) * (0.45 + 0.55 * sin(tempo * (0.5 + k.x) + 6.28 * k.y));
        tot += saturate(vede) * exp(-dot(d, d) / (g * g));
    }
    return tot;
}

// ------------------------------------------------------------------------------------------------ le fiamme
// Sbuffi morbidi che nascono sul braciere, salgono e si consumano, come nel fuoco vero; l'aria li piega e li arriccia.
// Quanto è caldo (x) e quanto fumo (y) in p: unità dal piede, y in su
float2 arde(float2 p, float h, float seme, float largo)
{
    float x = p.x / h, y = p.y / h, t = tempo;
    if (y < -0.20 || y > 2.5 || abs(x) > 1.0)
    {
        return 0;
    }
    float yy = max(y, 0);
    x += (rumore(float2(seme, 0.26 * yy - t * 0.21)) - 0.5) * 0.42 * yy;            // tutta insieme, chi è più in alto in ritardo
    float2 a = float2(x * 0.80 + seme, yy * 0.50 - t * 0.36), b = float2(x * 2.0 - seme, yy * 1.25 - t * 0.78);
    float2 tu = float2(rumore(a), rumore(a + float2(0.5, 0.31))) - 0.5, tv = float2(rumore(b), rumore(b + float2(0.5, 0.31))) - 0.5;
    float2 z = float2(x, y) + (tu * float2(0.30, 0.34) + tv * float2(0.13, 0.16)) * smoothstep(-0.05, 0.40, y);
    float caldo = 0;
    for (int j = 0; j < 14; j++)
    {
        float f = t * 0.92 + j / 14.0 + seme, giro = floor(f), e = f - giro;        // e: l'età, da 0 a 1
        float3 k = frac(sin(float3(12.9898, 78.233, 37.719) * (j + 1.7) + float3(4.13, 2.71, 7.37) * fmod(giro, 311.0) + seme * 53.1) * 43758.5453);
        float2 c = float2((k.x - 0.5) * largo * 0.85 * (1 - 0.6 * e) + (k.y - 0.5) * 0.16 * e, 0.06 + e * (0.52 + 0.62 * k.z));
        float r = largo * (0.40 + 0.22 * k.y) * (1 - 0.66 * e);
        float2 d = (z - c) / float2(r, r * (1.35 + 0.9 * e));
        caldo += exp(-dot(d, d)) * smoothstep(0, 0.12, e) * pow(1 - e, 0.8);
    }
    caldo *= 0.72 + 0.56 * rumore(float2(x * 3.1 + seme, yy * 1.7 - t * 1.05));
    caldo *= 0.40 * smoothstep(-0.10, 0.06, y);
    // il fumo leggero sopra
    float xs = p.x / h + (rumore(float2(seme + 0.2, 0.30 * yy - t * 0.13)) - 0.5) * 0.70 * yy;
    float s = exp(-pow(xs / (0.45 * largo + 0.11 * yy), 2)) * smoothstep(0.35, 1.0, yy) * smoothstep(2.4, 1.0, yy) * smoothstep(0.22, 0.72, rumore(float2(xs * 0.8 + seme, yy * 0.32 - t * 0.16)));
    return float2(caldo, s);
}

// il fumo del demone: volute che salgono e si piegano una sull'altra, non veli distesi
float fumo(float2 q)
{
    float2 piega = float2(rumore(q / 520 + float2(0.21, tempo * 0.013)), rumore(q / 520 + float2(0.67, tempo * 0.011 + 0.4))) - 0.5;
    q += piega * 210;
    return rumore(float2(q.x / 610, q.y / 520 + tempo * 0.020)) * 0.62 + rumore(float2(q.x / 270 + 0.4, q.y / 230 + tempo * 0.047)) * 0.38;
}

[numthreads(8, 8, 1)] void PagineScena(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float2 q = (float2(p) + 0.5 - origine) / scala;
    float4 m = mappe(q);
    float3 c = quadro(q);

    // la foschia dipinta scorre: due copie del quadro che si danno il cambio lungo la corrente
    float w = m.r * corrente.w;
    if (w > 0.01)
    {
        float2 v = corrente.xy * (0.55 + 0.9 * rumore(q / 700 + 0.31));
        v.x *= clamp((q.x - 512) / 260, -1, 1) * 0.6 + 0.4 * sign(q.x - 512);       // si apre dai due lati
        float a = frac(tempo / corrente.z), b = frac(tempo / corrente.z + 0.5);
        float2 qa = q - v * (a - 0.5), qb = q - v * (b - 0.5);
        qa = lerp(q, qa, smoothstep(0.1, 0.7, mappe(qa).r)), qb = lerp(q, qb, smoothstep(0.1, 0.7, mappe(qb).r));     // mai i sassi
        c = lerp(c, lerp(quadro(qa), quadro(qb), abs(1 - 2 * a)), w);
    }
    if (m.b > 0.005)
    {
        c = stagno(q, c, m.b);
    }

    // le fiamme illuminano quello che hanno attorno
    float l = luce(c);
    float3 cosa = saturate(c / (l + 0.10) * 0.10 + c * 1.35);
    uint quante_ = (uint)quante;
    for (uint i = 0; i < quante_; i++)
    {
        float2 d = q - (fiamma[i].xy - float2(0, 0.42 * fiamma[i].z));
        float r2 = dot(d, d) / (fiamma[i].z * fiamma[i].z);
        c += (cosa * 1.15 + 0.010) * manto.rgb * fuoco[i].y * fuoco[i].x / (1 + 1.4 * r2) * exp(-r2 / 9);
    }

    // l'aria
    float ra = raggi(q);
    c *= 1 + raggio.w * m.g * (ra * 2.2 - 0.42);
    float velo = 1 - saturate(l * 1.1);
    c += tinta.rgb * ra * raggio.x * m.g * velo;
    float ve = carico.w > 0 ? fumo(q) : velature(q, corrente.xy + float2(14, 0));
    c *= 1 + (ve - 0.5) * 0.30 * m.r;
    c = lerp(c, nebbia.rgb * respiro, saturate(nebbia.w * ve * m.a));
    c += tinta.rgb * tinta.a * pulviscolo(q) * saturate(0.10 + 1.3 * m.g * (0.35 + ra)) * velo;

    for (uint i = 0; i < quante_; i++)
    {
        float2 d = float2(q.x - fiamma[i].x, fiamma[i].y - q.y);
        d.x -= fiamma[i].w * max(d.y, 0);
        float2 f = arde(d, fiamma[i].z, fuoco[i].z, fuoco[i].w);
        c = c * (1 - 0.30 * f.y * cuore.w) + lerp(manto.rgb, cuore.rgb, 0.22) * 0.105 * f.y * cuore.w;
        float caldo = f.x * fuoco[i].x, orlo = 1 - exp(-2.6 * caldo), mezzo = smoothstep(0.28, 1.05, caldo), dentro = smoothstep(0.80, 1.75, caldo);
        c = c * (1 - 0.55 * orlo) + manto.rgb * pow(orlo, 1.5) * 0.80 + lerp(manto.rgb, cuore.rgb, 0.55) * mezzo * manto.w + cuore.rgb * dentro;
    }
    if (occhio.w > 0)
    {
        float2 d = (q - occhio.xy) / occhio.z;
        float r2 = dot(d, d);
        c += manto.rgb * occhio.w * (exp(-r2) + 0.10 / (1 + 0.6 * r2) * exp(-r2 / 40));
    }

    if (carico.w > 0)
    {
        // il demone del caricamento: la nebbia si accende dietro di lui man mano, il fiato esce e va in giù, gli occhi si aprono alla luce
        float fatto = carico.x, bianco = min(c.r, min(c.g, c.b));
        c *= lerp(0.42, 1.0, smoothstep(0, 1, fatto)) + 0.10 * m.r * fatto * respiro;
        float2 b = (q - float2(516, 262)) / float2(66, 52);
        float bocca = exp(-dot(b, b)), giu = tempo * 0.21;
        float soffio = rumore(float2(q.x / 210 + 0.13, q.y / 150 - giu)) * 0.62 + rumore(float2(q.x / 92 + 0.57, q.y / 64 - giu * 2.3)) * 0.38;
        c *= 1 + bocca * smoothstep(0.10, 0.45, bianco) * (soffio - 0.52) * 1.5;
        c += float3(0.30, 0.46, 0.47) * bocca * smoothstep(0.50, 0.85, soffio) * (0.10 + 0.30 * smoothstep(232, 262, q.y)) * (0.4 + 0.6 * fatto);
        float2 s = (q - float2(488.5, 199.0)) / float2(7.5, 4.0), d = (q - float2(543.5, 197.5)) / float2(7.5, 4.0);
        float2 r = float2(dot(s, s), dot(d, d));
        float2 vivi = exp(-r) + 0.16 / (1 + 0.5 * r) * exp(-r / 60);
        c += float3(0.80, 1.0, 0.98) * (vivi.x + vivi.y) * carico.x * (0.34 + 0.22 * rumore(float2(tempo * 0.13, 0.4)));
    }

    c *= smoothstep(0, carico.w > 0 ? 0.25 : 0.45, apre);            // entra in un attimo
    float3 oltre = max(c - 0.72, 0);
    c += oltre / (1 + 1.6 * oltre) - oltre;                          // le luci forti non bruciano
    float2 bordo = (float2(p) + 0.5) / float2(dim) * 2 - 1;
    c *= 1 - 0.16 * dot(bordo * bordo, bordo * bordo);
    c *= smoothstep(-70, 0, q.y) * smoothstep(ALTO + 70, ALTO, q.y);        // schermi più alti del 4:3
    float3 fuori = schermo(c);
    fuori += (ign(float2(p)) + ign(float2(p) + 47.3 + 17 * frac(tempo)) - 1) / 255;
    UF[p] = float4(saturate(fuori), 1);
}

// ------------------------------------------------------------------------------------------------ il caricamento
// Il sigillo di pietra che il gioco mostra quando carica e quando salva (pak\loadgame.bmp), rifatto da menu\carico.py: le rune dell'anello si
// accendono in senso orario man mano che il mondo è pronto, i quattro segni quando il giro li raggiunge, e la loro luce sfiora la pietra.
// Quadro: la pietra, LATO unità di lato; Mappe: dove si accende (r), quanto ne arriva intorno (g).
static const float LATO = 544, DISCO = 261;

[numthreads(8, 8, 1)] void PagineCarico(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float2 q = (float2(p) + 0.5 - origine) / scala - float2(512, 384);
    float r = length(q), a = atan2(q.x, -q.y) / 6.2831853;
    a = frac(a + 0.0076);                                            // 0 in alto, nel vuoto fra due parole; in senso orario fino a 1
    float giro = carico.x * 1.06, segno = round(a * 4) / 4;
    segno = segno < 0.125 ? 1 : segno;                               // il segno in alto chiude il giro
    float acceso = r > 223 ? smoothstep(a, a + 0.020, giro) : smoothstep(segno - 0.010, segno + 0.022, giro);
    // quello che le rune spargono intorno: sfumato dove il giro comincia e dove è arrivato
    float sparge = r > 223 ? smoothstep(a - 0.035, a + 0.045, giro) * lerp(smoothstep(-0.012, 0.040, a), 1, smoothstep(0.96, 1.05, giro)) : acceso;
    float fronte = r > 223 ? carico.y * exp(-pow((a + 0.010 - giro) / 0.017, 2)) : 0;
    float vivo = 0.84 + 0.32 * rumore(float2(a * 5.0 + r * 0.0021, tempo * 0.045));      // la luce delle rune non è mai del tutto ferma

    float2 e = q / LATO + 0.5;
    float2 m = Mappe.SampleLevel(fermo, e, livello).rg * (all(abs(e - 0.5) < 0.5) ? 1 : 0);
    // l'alone dietro il sigillo, nel buio
    float d = max(r - DISCO, 0);
    float alone = 0.76 * exp(-d / 11) + 0.24 * exp(-d / 40);
    float3 c = nebbia.rgb * alone * (0.78 + 0.34 * carico.x) * respiro + tinta.rgb * 0.026 * sparge * vivo * exp(-d / 15);

    if (r < DISCO + 1)
    {
        float3 s = lineare(Quadro.SampleLevel(fermo, e, livello).rgb);
        float l = luce(s);
        float3 cosa = saturate(s / (l + 0.055) * 0.13 + s * 1.5);     // di che colore è la pietra, anche dove è in ombra
        float3 pietra = s * lerp(0.74, 1.0, carico.x);
        pietra += cosa * tinta.rgb * m.g * (sparge * vivo * 2.6 + fronte * 2.4);
        float mezzo = smoothstep(0.70, 1.15, m.g) * m.r;                // il mezzo del tratto arde di più dell'orlo
        float3 runa = tinta.rgb * (0.46 + 1.6 * l) * vivo + cuore.rgb * mezzo * 0.40 * vivo;
        pietra = lerp(pietra, runa, saturate(m.r * acceso * 0.94)) + cuore.rgb * m.r * fronte * 0.80;
        c = lerp(c, pietra, saturate((DISCO - r) * scala + 0.5));
    }
    c += tinta.rgb * m.g * (sparge * vivo * 0.085 + fronte * 0.11);  // e un velo nell'aria

    float3 oltre = max(c - 0.72, 0);
    c += oltre / (1 + 1.6 * oltre) - oltre;
    // quello che si vedeva prima (la lista delle partite, il mondo) si spegne dietro il sigillo
    float copre = saturate((DISCO - r) * scala + 0.5) * carico.w;
    c = c * carico.w + (carico.z > 0 ? lineare(Prima.Load(int3(p, 0)).rgb) * carico.z * (1 - copre) : 0);
    float3 fuori = schermo(c);
    fuori += (ign(float2(p)) + ign(float2(p) + 47.3 + 17 * frac(tempo)) - 1) / 255 * smoothstep(0, 0.004, luce(c));
    UF[p] = float4(saturate(fuori), copre);
}

// Finito il caricamento: il gioco (Mappe, il suo fotogramma) riaffiora sotto l'ultima immagine del sigillo (Quadro) che svanisce.
[numthreads(8, 8, 1)] void PagineSvela(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float t = passo.x / 65535.0, resta = 1 - smoothstep(0.10, 1.0, t);
    float4 q = Quadro.Load(int3(p, 0));
    float3 c = lineare(Mappe.Load(int3(p, 0)).rgb) * smoothstep(0, 0.75, t) * (1 - q.a * resta) + lineare(q.rgb) * resta;
    UF[p] = float4(saturate(schermo(c) + (ign(float2(p)) - 0.5) / 255), 1);
}
