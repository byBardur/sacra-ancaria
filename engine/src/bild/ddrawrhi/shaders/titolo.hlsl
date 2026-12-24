// titolo.hlsl - la home di Sacra Ancaria (22/12/2026): il quadro dell'arco di pietra ridipinto in 4K e fino a 32:9, vivo: la luna che
// le nuvole coprono e scoprono, i raggi nella foschia, il sigillo che pulsa come brace, la cascata in fondo alla gola, lo stagno con
// le onde vere (gocce, foglie, il mouse) e le lettere d'oro sul fondo, poche lucciole, le foglie che cadono.
// Compilato da tools/re/gen_luce_shaders.py, usato da ddrawrhi/titolo.cpp.
//
// Le misure sono nelle «unità» del menu del gioco (la sua pagina di 1024x768): il quadro la contiene e continua attorno, 1024 unità in
// altezza (da CIMA a PIEDE) e `largo` in larghezza. Il gioco disegna sopra le voci, le finestre e il puntatore.

cbuffer Pagina : register(b0)
{
    uint2 dim; float scala; float tempo;            // lo schermo; pixel per unità; secondi
    float2 origine; float2 topo;                    // il pixel del punto (0, 0) della pagina; il mouse, in unità
    float luna; float battito; float apre; float conTopo;   // la luna fra le nuvole; il sigillo; secondi dall'apertura; quanto si vede la luce del mouse
    float2 libero; float largo; float livello;      // -; la larghezza del quadro; il livello da leggere
    float vento; float acceso; float lampo; float riflessi;     // la raffica; quanto è acceso il sigillo; il lampo dell'accensione; il passaggio di luce sull'oro (x, unità del piano)
    float4 tocco[8];                                // onde nuove: x, z (celle), raggio, forza
    float4 goccia[4];                               // gocce che cadono: x, y, lunghezza, forza
    float4 foglia[6];                               // x, y, angolo, quanto è girata verso chi guarda (0: non c'è)
    float4 brace[18];                               // x, y, raggio, forza
    float4 lucciola[6];                             // x, y, raggio, forza
    float4 voce[8];                                 // le voci del menu: la prima e l'ultima riga, quanto brilla (0: il mouse è altrove), -
};
cbuffer Passo : register(b1)
{
    uint4 rett;                                     // x: il passo delle onde (solo il primo mette i tocchi); le voci: il pezzo di schermo
    float4 par;                                     // le voci: quanto affiorano
};

Texture2D<float4> Quadro : register(t0);            // il quadro (gamma dello schermo)
Texture2D<float4> Mappe : register(t1);             // vicinanza, quanto si muove al vento, acqua, cielo
Texture2D<float4> Normali : register(t2);           // x destra, y su
Texture2D<float4> Fondo : register(t3);             // il fondo dello stagno con le lettere; alfa: quanto si vede
Texture2D<float> Rum : register(t4);                // nuvole ripetibili
Texture2D<float2> Onda : register(t5);              // altezza, altezza di prima
Texture2D<float4> Altre : register(t6);             // cascata, foschia della gola, la schiuma ai suoi piedi, -
Texture2D<float4> Lettere : register(t7);           // SACRED: patina, distanza dall'orlo, -, maschera
Texture2D<float4> Alone : register(t8);             // attorno alle voci: l'ombra, il bagliore stretto, quello largo (mezza misura)
SamplerState fermo : register(s0);
SamplerState gira : register(s1);
RWTexture2D<float2> UOnda : register(u0);
RWTexture2D<unorm float4> UF : register(u1);
RWTexture2D<float4> UAlone : register(u2);

static const float CIMA = -128, PIEDE = 896;                         // la prima e l'ultima riga del quadro
static const float2 LUNA = float2(52, 93), SIGILLO = float2(512, 366.82);
static const float RAGGIO_LUNA = 70, RAGGIO_SIGILLO = 188;
static const float SPECCHIO = 1276, SPECCHIO_SIGILLO = 1220;        // nell'acqua la riga y mostra quella SPECCHIO - y (il sigillo sta più indietro)
static const float2 PIEDI = float2(-9.5, 461.3);                    // dove la cascata tocca la pozza
static const float ORIZZONTE = 345, RIVA = 768, FUOCO = 1000;       // il piano dello stagno: l'altezza dell'occhio, la riga a distanza 0, la focale
static const float CELLA = 3, PRIMA = -240;                         // unità del piano per cella delle onde; la z della prima fila
static const int2 CELLE = int2(1024, 256);
static const float4 LETTO = float4(-420, 330, 840, 460);            // il fondo sul piano: x a sinistra, z in alto, largo, alto
static const float3 CHIARORE = float3(0.58, 0.80, 1.00), BRACE = float3(1.0, 0.060, 0.018), SANGUE = float3(1.0, 0.030, 0.014), ALONE = float3(1.0, 0.040, 0.022);

float3 lineare(float3 c) { return c * (c * (c * 0.305306011 + 0.682171111) + 0.012522878); }
float3 schermo(float3 c) { c = max(c, 0); return max(1.055 * pow(c, 0.416666667) - 0.055, 0); }
float luce(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float2 carta(float2 q) { return float2((q.x - 512) / largo + 0.5, (q.y - CIMA) / (PIEDE - CIMA)); }
float rumore(float2 p) { return Rum.SampleLevel(gira, p, 0); }
float ign(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }
float3 quadro(float2 q) { return lineare(Quadro.SampleLevel(fermo, carta(q), livello).rgb); }
float3 quadro(float2 q, float morbido) { return lineare(Quadro.SampleLevel(fermo, carta(q), livello + morbido).rgb); }
float4 mappe(float2 q) { return Mappe.SampleLevel(fermo, carta(q), 0); }

// ------------------------------------------------------------------------------------------------ le onde dello stagno
[numthreads(8, 8, 1)] void TitoloOnde(uint2 id : SV_DispatchThreadID)
{
    int2 p = int2(id), m = CELLE - 1;
    float2 c = Onda[p];
    float s = Onda[min(p + int2(1, 0), m)].x + Onda[max(p - int2(1, 0), 0)].x + Onda[min(p + int2(0, 1), m)].x + Onda[max(p - int2(0, 1), 0)].x;
    float d = Onda[min(p + int2(1, 1), m)].x + Onda[max(p - int2(1, 1), 0)].x + Onda[clamp(p + int2(1, -1), 0, m)].x + Onda[clamp(p + int2(-1, 1), 0, m)].x;
    float curva = (4 * s + d) / 6 - 20.0 / 6 * c.x;                 // nove punti: i cerchi restano tondi
    float h = 2 * c.x - c.y + 0.052 * curva;
    h = lerp(h, c.x, 0.012) * 0.9945;                               // l'acqua si calma
    float2 b = min(float2(p), float2(m - p)) / float2(24, 10);
    h *= saturate(0.90 + 0.10 * min(b.x, p.y > 128 ? b.y : 1));     // ai lati si spegne
    if (rett.x == 0)
    {
        for (uint i = 0; i < 8; i++)
        {
            float2 q = (float2(p) - tocco[i].xy) / max(tocco[i].z, 0.5);
            float r = dot(q, q);
            h += r < 9 ? tocco[i].w * (1 - 0.5 * r) * exp(-r) : 0;  // una conca col suo bordo: la media resta zero
        }
    }
    UOnda[p] = float2(h, c.x);
}

float altezza(float2 g)                             // bilineare a mano: il formato può non averla
{
    float2 i = floor(g - 0.5), f = g - 0.5 - i;
    int2 a = clamp(int2(i), 0, CELLE - 1), b = clamp(int2(i) + 1, 0, CELLE - 1);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Onda[a].x, Onda[int2(b.x, a.y)].x, f.x), lerp(Onda[int2(a.x, b.y)].x, Onda[b].x, f.x), f.y);
}

float2 molle(float2 v, float2 m) { return v / (1 + abs(v) / m); }     // cresce fino a m, senza gradini

// il piano dello stagno in un punto dello schermo: x e z in unità della riga RIVA, e quanto si allontana (sotto 1: più vicino)
float3 piano(float2 q)
{
    float s = (RIVA - ORIZZONTE) / max(q.y - ORIZZONTE, 24);
    return float3((q.x - 512) * s, FUOCO * (s - 1), s);
}

// ------------------------------------------------------------------------------------------------ la luce
float nuvola(float2 q)                              // titolo.cpp fa lo stesso conto per la luna
{
    float2 a = q / float2(900, 420) + float2(-tempo * 0.0050, 0.13);
    float n = 0.65 * rumore(a) + 0.35 * rumore(a * 2.3 + float2(-tempo * 0.0035, 0.37));
    return smoothstep(0.50, 0.80, n);
}

// quanto la luna illumina qui: le nuvole passano anche sul paesaggio, piano
float chiaro(float2 q)
{
    float n = rumore(q / float2(1500, 900) + float2(-tempo * 0.0060, 0.41));
    return lerp(luna, luna * (0.55 + 0.9 * n), 0.55);
}

// i raggi fra i rami: ventaglio dalla luna, che cambia con le nuvole
float raggi(float2 q, float lontano)
{
    float2 d = q - LUNA;
    float r = length(d), a = atan2(d.x, d.y);       // 0 = in giù
    float n = rumore(float2(a * 0.42 + tempo * 0.0016, 0.21 + tempo * 0.0024)) * rumore(float2(a * 1.10 - tempo * 0.0021, 0.67 - tempo * 0.0017));
    float f = smoothstep(0.17, 0.52, n);
    f *= smoothstep(-0.95, -0.25, a) * smoothstep(1.55, 0.75, a);
    return f * smoothstep(60, 190, r) * exp(-r / 620) * lerp(0.30, 1, lontano);
}

float sigilloRosso(float3 c) { return max(0, c.r - 1.7 * max(c.g, c.b)); }

// un punto del quadro con le luci vive. q: dove si legge; v: dove sta la cosa (nell'acqua: il suo specchio); s: lo stesso per il sigillo
float3 illumina(float3 c, float2 q, float2 v, float2 s, float4 m, float3 n)
{
    float l = luce(c);
    float3 tinta = saturate(c / (l + 0.10) * 0.10 + c * 1.35);      // il colore della cosa senza la sua luce, circa
    float r = length(s - SIGILLO), dentro = smoothstep(RAGGIO_SIGILLO, RAGGIO_SIGILLO - 6, r);

    // la luna: quello che è già dipinto chiaro sale e scende con lei; il sigillo no
    float k = chiaro(q);
    c *= lerp(lerp(0.66, 1.10, k), 1, dentro);

    // il sigillo: le linee di brace corrono dal basso in alto, il fondo respira
    float su = saturate((SIGILLO.y + RAGGIO_SIGILLO - s.y) / (2 * RAGGIO_SIGILLO));
    float rosso = sigilloRosso(c);
    float vena = 0.55 + 0.9 * rumore(s / 300 + float2(0.3, tempo * 0.020)) * rumore(s / 120 + float2(tempo * 0.012, tempo * 0.03)) * 2;
    float fronte = saturate((acceso * 1.25 - su) / 0.10);           // all'apertura si accende dal piede
    float bordo = exp(-pow((acceso * 1.25 - su) / 0.05, 2)) * (acceso < 0.99 ? 1 : 0);
    c *= lerp(1, lerp(0.62, 0.155, saturate(rosso * 7)), dentro);      // smalto cupo, da sangue rappreso: la luce delle voci viene avanti
    c += dentro * rosso * (SANGUE * (0.075 * battito * vena + 0.26 * lampo) * fronte + float3(1.0, 0.17, 0.035) * 2.6 * bordo);
    c *= lerp(1, lerp(0.16, 1, fronte), dentro);

    // la sua luce sulle pietre, sui gradini, sulle foglie
    float3 d = float3((SIGILLO - s) * float2(1, -1), 62);
    float dist = length(d);
    float cade = 1 / (1 + pow(max(r - 162, 0) / 84, 2.0));
    float ombra = 1 - 0.88 * saturate(l * 5.0);                     // dove batte già la luna il rosso non si vede
    c += (1 - dentro) * tinta * ALONE * (0.12 + 0.88 * saturate(dot(n, d / dist))) * cade * ombra * (2.3 * battito + 1.1 * lampo) * fronte;
    c += (1 - dentro) * ALONE * 0.0085 * exp(-max(r - RAGGIO_SIGILLO, 0) / 46) * battito * acceso;    // e un alone rosso scuro nell'aria, appena un respiro

    // la luce del mouse: una lanterna piccola e calda che scopre il rilievo
    float3 t = float3((topo - v) * float2(1, -1), 58);
    float lt = length(t);
    c += tinta * float3(1.0, 0.80, 0.50) * conTopo * saturate(dot(n, t / lt)) * exp(-dot(t.xy, t.xy) / (2 * 105 * 105)) * 0.62 * (1 - dentro) * (1 - m.a);      // sul sigillo no: lì brillano le voci
    return c;
}

// quanto le foglie si spostano. Un ramo si muove tutto insieme: la raffica passa da sinistra a destra e lo sfasamento cambia piano, in mezza
// pagina; se ogni foglia va per conto suo la chioma sembra vista sott'acqua.
float2 fruscio(float2 q)
{
    float a = tempo * 0.95 - 0.0034 * q.x - 0.0016 * q.y + 0.9 * sin(q.x / 340 + 0.7);
    return (0.40 + 1.0 * vento) * float2(1.25 * sin(a) + 0.40 * sin(a * 2.3 + 1.1), 0.34 * sin(a * 1.31 + 0.6));
}

float3 cascata(float2 q, float3 c, float w)
{
    // il disegno scorre in giù: due copie che si danno il cambio, e i fili d'acqua che le attraversano
    float a = frac(tempo * 0.85), b = frac(tempo * 0.85 + 0.5), salto = 30;
    float giu = smoothstep(PIEDI.y - 150, PIEDI.y - 34, q.y);         // in cima si legge da sotto (sopra c'è l'edera), ai piedi da sopra
    float3 x = quadro(q + float2(0, (1 - a - giu) * salto)), y = quadro(q + float2(0, (1 - b - giu) * salto));
    float3 s = lerp(x, y, abs(1 - 2 * a));
    float fili = rumore(float2(q.x / 46, (q.y - tempo * 150) / 640)) * 0.6 + rumore(float2(q.x / 19 + 0.3, (q.y - tempo * 205) / 420)) * 0.4;
    s *= 0.60 + 0.95 * smoothstep(0.30, 0.72, fili);
    return lerp(c, s, w);
}

float gorgoglio(float2 v)
{
    return rumore(v / float2(150, 54) + float2(0, tempo * 0.018)) * 0.6 + rumore(v / float2(66, 25) + float2(0.4, -tempo * 0.031)) * 0.4;
}

// la schiuma ai piedi della cascata: si allarga dal punto dove l'acqua cade e ribolle; r: dove si legge il quadro
float3 schiuma(float2 r, float3 c, float w)
{
    float a = frac(tempo * 0.30), b = frac(tempo * 0.30 + 0.5);
    float2 v = r - PIEDI;
    float m = 2.6 * exp(-dot(v / float2(40, 15), v / float2(40, 15)));         // proprio ai piedi i fili del getto non si leggono più
    float3 x = quadro(r - v * 0.20 * a, m), y = quadro(r - v * 0.20 * b, m);
    float3 s = lerp(x, y, abs(1 - 2 * a));
    float bolle = lerp(gorgoglio(v * (1 - 0.34 * a)), gorgoglio(v * (1 - 0.34 * b) + 170), abs(1 - 2 * a));
    return lerp(c, s * (0.78 + 0.50 * smoothstep(0.25, 0.75, bolle)), w);
}

// dove il getto tocca l'acqua: un ribollire basso e chiaro, e un velo di goccioline che sale e si apre. Lo stesso sulla roccia e sull'acqua:
// è lui che copre il punto in cui la cascata finisce
float3 spruzzi(float2 e, float3 c)
{
    float2 v = (e - PIEDI) / float2(58, 30);
    if (dot(v, v) > 4)
    {
        return c;
    }
    float s = rumore(float2(e.x / 88, e.y / 60 + tempo * 0.12)) * 0.6 + rumore(float2(e.x / 39 + 0.3, e.y / 30 + tempo * 0.21)) * 0.4;
    float2 k = (e - PIEDI - float2(0, 1.5)) / float2(23 + 7 * s, 6 + 4 * s), l = (e - PIEDI - float2(0, -8)) / float2(36, 17);
    float bolle = exp(-dot(k, k)), velo = exp(-dot(l, l)) * smoothstep(0.30, 0.78, s);
    float3 bianco = float3(0.60, 0.72, 0.92) * (0.35 + 0.65 * luna);
    return lerp(c, bianco, saturate(0.58 * bolle * (0.7 + 0.6 * s) + 0.20 * velo));
}

float3 paesaggio(float2 e, float4 m, float3 n)
{
    float3 c = quadro(e);
    float4 al = Altre.SampleLevel(fermo, carta(e), 0);
    float w = al.r;
    if (w > 0.01)
    {
        c = cascata(e, c, w);
    }
    if (m.a > 0.01)
    {
        // il cielo: nuvole sottili, orlate di luce vicino alla luna; le stelle tremano
        float r = length(e - LUNA), nu = nuvola(e);
        float3 orlo = float3(0.020, 0.036, 0.060) + CHIARORE * (0.42 * exp(-max(r - 58, 0) / 62) + 0.05 * exp(-r / 300));
        float3 stella = max(c - lineare(Quadro.SampleLevel(fermo, carta(e), livello + 2.0).rgb), 0);
        stella *= smoothstep(230, 420, r) * smoothstep(0.030, 0.075, luce(stella));         // solo i puntini: gli orli delle nuvole stanno fermi
        float3 cielo = c + stella * (3.2 * smoothstep(0.35, 0.75, rumore(e / 61 + tempo * 0.09)) - 0.7);
        cielo = lerp(cielo, orlo, nu * lerp(0.72, 0.50, smoothstep(RAGGIO_LUNA + 4, RAGGIO_LUNA - 8, r)));
        c = lerp(c, cielo, m.a);
    }
    float3 o = illumina(c, e, e, e, m, n);
    return spruzzi(e, o);
}

// ------------------------------------------------------------------------------------------------ la scritta
static const float4 SCRITTA = float4(-244.5, 152.6, 489.0, 222.9);          // x a sinistra, z in alto, larga, alta (unità del piano)

// La scritta com'era nella pagina del gioco: piatta, oro vecchio, stesa sul fondo sotto un palmo d'acqua; i toni vanno da chiaro in alto a
// ambra in basso come nel suo logo, con un filo scuro sull'orlo.
// l: la trama; y: quanto in basso nella scritta; m: la luce della luna qui
float3 doro(float4 l, float y, float2 e, float m, float passa)
{
    static const float3 alto = float3(0.760, 0.600, 0.300), mezzo = float3(0.640, 0.400, 0.115), basso = float3(0.440, 0.205, 0.036);
    float3 c = lerp(lerp(alto, mezzo, smoothstep(0.10, 0.52, y)), basso, smoothstep(0.48, 0.92, y));
    c *= lerp(0.30, 1, smoothstep(0.02, 0.30, l.g)) * lerp(0.84, 1.10, l.r);
    float vicina = conTopo * exp(-dot(topo - e, topo - e) / (2 * 78 * 78));
    return c * float3(0.90, 0.97, 1.0) * (m + 0.9 * vicina + 0.75 * passa);
}

// ------------------------------------------------------------------------------------------------ lo stagno
float3 stagno(float2 e, float4 m)
{
    float3 P = piano(e);
    float2 g = float2(P.x / CELLA + CELLE.x / 2, (P.y - PRIMA) / CELLA);
    float in_ = saturate(min(min(g.x, CELLE.x - g.x) / 30, (CELLE.y - g.y) / 30));
    float h = altezza(g), hx = altezza(g + float2(1, 0)) - altezza(g - float2(1, 0)), hz = altezza(g + float2(0, 1)) - altezza(g - float2(0, 1));
    float2 onda = float2(hx, hz) * in_;

    // l'acqua non è mai ferma del tutto: due tessuti di onde piccole, più mosse sotto la cascata
    float2 w = P.xy / float2(150, 260);
    const float u = 1.0 / 60;
    float2 a = w + float2(tempo * 0.010, -tempo * 0.014), b = w * 1.9 + float2(-tempo * 0.013, tempo * 0.010) + 0.37;
    float2 fine = float2(rumore(a + float2(u, 0)) - rumore(a - float2(u, 0)), rumore(a + float2(0, u)) - rumore(a - float2(0, u)))
        + 0.6 * float2(rumore(b + float2(u, 0)) - rumore(b - float2(u, 0)), rumore(b + float2(0, u)) - rumore(b - float2(0, u)));
    float mossa = exp(-pow((e.x + 8) / 150, 2)) * smoothstep(720, 610, e.y) * smoothstep(470, 600, e.y);       // in fondo è piccola: non si arriccia
    float2 n = onda * 1.0 + fine * (0.085 + 0.25 * mossa + 0.05 * vento);

    // il riflesso: il quadro lo ha già, le onde lo spostano; non si legge mai oltre la riva
    float spuma = Altre.SampleLevel(fermo, carta(e), 0).b;
    float2 o = float2(n.x * 74, n.y * 104) / lerp(1, P.z, 0.7) * (1 - 0.86 * spuma);          // la schiuma non è uno specchio
    float2 r = e + molle(o, 26);
    r.y = min(r.y, PIEDE - 1);
    float dentro = mappe(r).b;
    r = lerp(e, r, smoothstep(0.45, 0.97, dentro));                 // sull'orlo dei sassi non si sposta: se no il sasso si sfrangia
    // lo specchio: a che altezza sta la cosa riflessa (il sigillo, dietro i gradini, più in là)
    float3 letta = quadro(r);
    if (spuma > 0.01)
    {
        letta = schiuma(r, letta, spuma);
    }
    float3 c = illumina(letta, r, float2(r.x, SPECCHIO - r.y), float2(r.x, SPECCHIO_SIGILLO - r.y), m, float3(0, 0.25, 0.97));
    c = spruzzi(e, c);
    float buio = 1 - saturate(luce(c) * 7);
    float specchio = smoothstep(RAGGIO_SIGILLO + 22, RAGGIO_SIGILLO - 34, length(float2(r.x, SPECCHIO_SIGILLO - r.y) - SIGILLO)) * acceso;
    float presso = smoothstep(662, 716, e.y);                       // di taglio l'acqua fa da specchio, da vicino si vede il fondo
    c *= 1 - 0.38 * smoothstep(690, 880, e.y) * smoothstep(0, 1.6, apre - 1.2);

    // il fondo con le lettere d'oro, dove il riflesso è scuro e l'acqua è vicina
    float2 mosso = float2(n.x * 46, n.y * 60), f = P.xy + molle(mosso, float2(4, 5));
    float2 t = float2((f.x - LETTO.x) / LETTO.z, (LETTO.y - f.y) / LETTO.w);
    float letto = smoothstep(0, 1.6, apre - 1.2);
    if (all(t > 0) && all(t < 1))
    {
        float4 q = Fondo.SampleLevel(fermo, t, max(livello - 0.4 + log2(P.z), 0));
        float3 oro = lineare(q.rgb);
        float monete = smoothstep(0.72, 0.95, q.a);
        float cresta = saturate(-10 * (altezza(g + float2(2, 0)) + altezza(g - float2(2, 0)) + altezza(g + float2(0, 2)) + altezza(g - float2(0, 2)) - 4 * h));
        float2 k = f / 95;
        float rete = 1 - abs(2 * rumore(k + float2(tempo * 0.021, 0.1)) - 1);
        rete = pow(rete * (1 - abs(2 * rumore(k * 1.3 + float2(-tempo * 0.017, 0.6)) - 1)), 3);
        float passa = exp(-pow((f.x + 0.6 * f.y - riflessi) / 46, 2));
        float giallo = saturate((oro.r - oro.b) * 5);
        oro = lerp(oro, luce(oro) * float3(0.94, 1.0, 1.06), 0.45 * (1 - giallo));
        oro *= lerp(float3(0.95, 0.98, 1.0), float3(1.45, 1.05, 0.50), giallo) * (0.36 + 0.66 * chiaro(e) + 2.4 * rete + 1.6 * cresta) * lerp(0.25, 1.15, max(presso, 0.8 * monete));     // sotto un palmo d'acqua
        oro *= lerp(1, float3(1.25, 0.30, 0.22) * (0.6 + 0.55 * battito), specchio * (1 - 0.85 * monete));      // davanti al sigillo il fondo è rosso della sua luce
        oro += giallo * float3(1.0, 0.72, 0.30) * passa * 0.55 * lineare(q.rgb).r * 4;
        c += oro * q.a * (0.35 + 0.65 * buio) * letto * smoothstep(1.0, 0.80, t.y);     // verso chi guarda l'acqua si fa fonda

        float2 fs = P.xy + molle(mosso, float2(4.6, 6.2));          // la scritta ondeggia sotto l'acqua, ma si legge sempre
        float2 u = float2((fs.x - SCRITTA.x) / SCRITTA.z, (SCRITTA.y - fs.y) / SCRITTA.w);
        if (all(u > 0) && all(u < 1))
        {
            // la scritta: quattro letture in verticale (il piano è di scorcio), nette
            float lod = max(log2(3.78 * P.z / scala), 0);
            float dv = P.z * P.z * FUOCO / (RIVA - ORIZZONTE) / scala / SCRITTA.w;       // quanto è alto un pixel, nella trama
            float4 k = 0;
            for (int i = 0; i < 4; i++)
            {
                float4 x = Lettere.SampleLevel(fermo, u + float2(0, dv * (i / 4.0 - 0.375)), max(lod - 0.35, 0));
                k += float4(x.rgb * x.a, x.a);
            }
            k.rgb /= max(k.a, 1e-4);
            k.a *= 0.25;
            float fronte = (apre - 1.5) * 330 - 260;            // all'apertura la luce le percorre da sinistra a destra
            float vede = apre > 6 ? 1 : smoothstep(fronte + 30, fronte - 60, f.x);
            float lampo_ = apre > 6 ? 0 : exp(-pow((f.x - fronte + 10) / 34, 2)) * 1.6;
            float ombra = saturate(Lettere.SampleLevel(fermo, u + float2(-0.004, -0.02), lod + 2.6).a * 1.1 - k.a);
            c *= 1 - 0.45 * ombra * vede;
            float m_ = (0.40 + 0.34 * chiaro(e)) * (0.82 + 1.1 * rete + 0.8 * cresta);
            float3 g_ = doro(k, u.y, e, m_, passa + lampo_);
            c = lerp(c, g_ + c * 0.36, k.a * vede * 0.93);          // sopra resta il riflesso dell'acqua
        }
    }

    // i riflessi della luna sulle onde: scaglie sottili e coricate, vive nel mezzo e sfumate attorno
    float2 s = float2((e.x - LUNA.x) / 135, (e.y - 740) / 150);
    float sotto = exp(-dot(s, s));
    float2 mosse = n * 0.35;
    float punte = rumore(P.xy / float2(185, 44) + mosse + float2(tempo * 0.010, -tempo * 0.031)) * rumore(P.xy / float2(121, 31) - mosse - float2(tempo * 0.014, tempo * 0.022) + 0.4);
    float scaglie = smoothstep(0.32, 0.62, punte);
    c += CHIARORE * luna * (sotto * scaglie * scaglie * 0.85 + saturate(n.y * 1.6 + n.x * 0.7 - 0.10) * (0.10 + 0.55 * sotto));
    return c;
}

// ------------------------------------------------------------------------------------------------ le voci del menu
// Le disegna il gioco (t0 la pagina, t1 lo schermo con le voci sopra). Qui affiorano mentre la pagina si apre, un'ombra morbida le stacca
// appena dallo smalto e quella sotto il mouse si accende con un bagliore che segue le lettere. Il gioco, per farle brillare, ridisegna la
// scritta 36 volte a due unità l'una dall'altra: in grande si vedono i quadretti, e quel disegno non si fa (render/title_page.cpp).
static const float3 LARGHE = float3(4.2, 1.5, 6.5);                  // quanto arrivano, unità: l'ombra, il bagliore stretto, quello largo
static const int PASSI = 14;

float scritta(float2 p)                             // quanta scritta c'è: il giallo dell'oro sullo smalto rosso e nero; p in pixel
{
    float2 t = p / float2(dim);
    return saturate((Mappe.SampleLevel(fermo, t, 0).g - Quadro.SampleLevel(fermo, t, 0).g) * 1.7);
}
float brilla(float y)                               // y in unità della pagina
{
    float b = 0;
    for (uint i = 0; i < 8; i++)
    {
        b += voce[i].z * (y >= voce[i].x && y < voce[i].y);
    }
    return b;
}
float3 pesi(float d)                                // d in unità
{
    float3 q = d / LARGHE;
    return exp(-0.5 * q * q);
}

[numthreads(8, 8, 1)] void TitoloAloneX(uint2 id : SV_DispatchThreadID)
{
    if (any(id * 2 >= rett.zw))
    {
        return;
    }
    float2 p = float2(rett.xy) + float2(id) * 2 + 1;
    float passo = max(2.3 * LARGHE.z * scala / PASSI, 1);           // in pixel
    float3 somma = 0, peso = 0;
    for (int i = -PASSI; i <= PASSI; i++)
    {
        float3 k = pesi(i * passo / scala);
        somma += k * scritta(p + float2(i * passo, 0));
        peso += k;
    }
    float b = brilla((p.y - origine.y) / scala);
    UAlone[id] = float4(somma / peso * float3(1, b, b), 0);
}

[numthreads(8, 8, 1)] void TitoloAloneY(uint2 id : SV_DispatchThreadID)
{
    if (any(id * 2 >= rett.zw))
    {
        return;
    }
    uint2 grande;
    Alone.GetDimensions(grande.x, grande.y);
    float2 p = float2(id) + 0.5, fine = float2(rett.zw) * 0.5 - 0.5;
    float passo = max(2.3 * LARGHE.z * scala / PASSI, 1);
    float3 somma = 0, peso = 0;
    for (int i = -PASSI; i <= PASSI; i++)
    {
        float3 k = pesi(i * passo / scala);
        float2 t = p + float2(0, i * passo * 0.5);
        somma += k * Alone.SampleLevel(fermo, clamp(t, 0.5, fine) / float2(grande), 0).rgb * (t.y > 0 && t.y < fine.y + 0.5);
        peso += k;
    }
    UAlone[id] = float4(somma / peso, 0);
}

[numthreads(8, 8, 1)] void TitoloVoci(uint2 id : SV_DispatchThreadID)
{
    if (any(id >= rett.zw))
    {
        return;
    }
    uint2 grande, p = rett.xy + id;
    Alone.GetDimensions(grande.x, grande.y);
    float3 pagina = Quadro[p].rgb, c = Mappe[p].rgb, a = Alone.SampleLevel(fermo, (float2(id) + 0.5) * 0.5 / float2(grande), 0).rgb;
    float lettera = saturate((c.g - pagina.g) * 1.7);
    float acceso_ = brilla((p.y + 0.5 - origine.y) / scala);
    c *= 1 - 0.55 * saturate(a.x * 1.5) * (1 - lettera);            // un'ombra morbida attorno alle lettere
    c = lerp(c, 1 - (1 - c) * (1 - 0.055 - 0.10 * acceso_), lettera);       // e le lettere un filo più chiare
    float3 oro = float3(1.0, 0.62, 0.20) * (0.42 * a.y + 0.62 * a.z);
    c = 1 - (1 - c) * (1 - saturate(oro));
    c += (ign(float2(p)) - 0.5) / 255;
    UF[p] = float4(lerp(pagina, saturate(c), par.x), 1);
}

float punto(float2 d, float r) { float q = dot(d, d) / (r * r); return exp(-q) + 0.16 / (1 + q * 0.55) * exp(-q / 90); }

// ------------------------------------------------------------------------------------------------ la pagina
[numthreads(8, 8, 1)] void TitoloScena(uint2 p : SV_DispatchThreadID)
{
    if (any(p >= dim))
    {
        return;
    }
    float2 q = (float2(p) + 0.5 - origine) / scala;

    float2 e = q;                                   // il quadro sta fermo: niente parallasse col mouse
    float4 m = mappe(e);
    float2 f = fruscio(e) * m.g;
    e += f;
    float2 nn = Normali.SampleLevel(fermo, carta(e), 0).xy * 2 - 1;
    float3 n = float3(nn, sqrt(saturate(1 - dot(nn, nn))));

    float3 c = 0;
    if (m.b < 0.995)
    {
        c = paesaggio(e, m, n);
    }
    if (m.b > 0.005)
    {
        c = lerp(c, stagno(e, m), m.b);
    }

    // l'aria: i raggi, la foschia della gola e quella bassa sull'acqua, che prende il rosso davanti al sigillo
    float lontano = Altre.SampleLevel(fermo, carta(q), 0).g;
    float k = chiaro(q);
    float r = length(q - SIGILLO), dentro = smoothstep(RAGGIO_SIGILLO + 8, RAGGIO_SIGILLO - 8, r);
    float velo = 1 - saturate(luce(c) * 1.2);
    c += CHIARORE * raggi(q, lontano) * (0.05 + 0.95 * luna) * 0.34 * velo * (1 - 0.85 * dentro);
    float2 a1 = q / float2(620, 190) + float2(-tempo * 0.0085, tempo * 0.0020), a2 = q / float2(330, 120) + float2(tempo * 0.0060, 0.45);
    float bassa = smoothstep(0.30, 0.74, 0.6 * rumore(a1) + 0.4 * rumore(a2));
    float riga = exp(-pow((q.y - 648) / 46, 2)) * (0.35 + 0.65 * smoothstep(120, 420, abs(q.x - 512))) + 0.55 * lontano * smoothstep(150, 560, q.y) * smoothstep(720, 600, q.y);
    float3 nebbia = CHIARORE * float3(0.92, 0.98, 1) * (0.022 + 0.105 * k) + BRACE * 0.10 * battito * acceso / (1 + pow(r / 210, 4));
    c = lerp(c, nebbia, saturate(0.62 * bassa * riga) * (1 - dentro));

    // le cose piccole
    for (uint i = 0; i < 4; i++)
    {
        float2 d = q - goccia[i].xy;
        c += CHIARORE * goccia[i].w * exp(-d.x * d.x / 0.5) * saturate(1 + d.y / goccia[i].z) * (d.y < 0) * 0.5;
    }
    for (uint i = 0; i < 6; i++)
    {
        float4 l = foglia[i];
        float2 d = q - l.xy;
        if (l.w > 0 && dot(d, d) < 90)
        {
            float s, o;
            sincos(l.z, s, o);
            d = float2(d.x * o + d.y * s, d.y * o - d.x * s) / 6.2;
            float largo_ = 0.40 * (1 - d.x * d.x) * (0.22 + 0.78 * l.w) * (1 - 0.25 * d.x);
            float copre = smoothstep(0.10, -0.06, abs(d.y) - largo_) * step(abs(d.x), 1);
            float3 verde = float3(0.030, 0.055, 0.022) * (0.5 + 1.9 * k * l.w) + CHIARORE * 0.05 * k * smoothstep(0.10, 0.0, abs(d.y));
            c = lerp(c, verde, copre);
        }
    }
    for (uint i = 0; i < 18; i++)
    {
        c += float3(1.0, 0.30, 0.055) * brace[i].w * punto(q - brace[i].xy, brace[i].z);
    }
    for (uint i = 0; i < 2; i++)
    {
        float2 d = q - lucciola[i].xy, s = q - float2(lucciola[i].x, 2 * 640 - lucciola[i].y + 16);
        c += float3(0.62, 1.0, 0.30) * lucciola[i].w * (punto(d, lucciola[i].z) + 0.35 * m.b * exp(-dot(s, s) / 14));
    }

    // l'apertura: la luce si allarga dalla luna; poi si accende il sigillo
    float rl = length(q - LUNA);
    c *= smoothstep(0, 1, saturate(apre * 0.85 - rl / 1500));
    float3 oltre = max(c - 0.72, 0);
    c += oltre / (1 + 1.6 * oltre) - oltre;                          // le luci forti non bruciano
    float2 bordo = (float2(p) + 0.5) / float2(dim) * 2 - 1;
    c *= 1 - 0.16 * dot(bordo * bordo, bordo * bordo);
    float3 fuori = schermo(c);
    fuori += (ign(float2(p)) + ign(float2(p) + 47.3 + 17 * frac(tempo)) - 1) / 255;     // niente gradini nel buio
    UF[p] = float4(saturate(fuori), 1);
}
