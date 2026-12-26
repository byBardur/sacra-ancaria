// ore.h - l'aspetto della luce ora per ora (22/12/2026). La tabella parte dai tre momenti approvati nel prototipo (notte,
// tramonto, giorno) e aggiunge prima luce, alba, pomeriggio e crepuscolo; tra una riga e l'altra si passa morbido.
// Le ore seguono l'orologio del gioco: notte piena prima delle 3:20 e dopo le 22:20.
#pragma once
#include <cmath>

struct Colore { float r, g, b; };

struct Momento
{
    float ora;
    Colore cielo, sole;
    float azimut, pendenza;      // da dove viene la luce: gradi dalla sinistra dello schermo (+ = verso chi guarda), su / orizzontale
    float lampade, nebbia;
    Colore coloreNebbia;
    float esposizione, lucido, apertura, colori, rilievo, vetro;
    Colore riflesso;
    float specchio;
    Colore acqua;
    float scintille, nubi, saturo, lucciole;
    float alza;                  // esponente dei colori: sotto 1 schiarisce gli scuri (di notte l'occhio si abitua)
    int cambio;                  // 1: tra la riga prima e questa cambia l'astro (sole <-> luna): la luce diretta si spegne a metà strada
    float azimutAcqua, pendenzaAcqua;   // lo stesso per le creste delle onde, che non si spengono: gira piano dall'uno all'altro (momento)
};

static const Momento MOMENTI[] = {
//  ora    cielo                sole                 az    pend  lamp  neb    colore nebbia       esp   luc   ap    col   ril   vetro riflesso             spec  acqua               scint nubi  sat   lucc  alza   cambio
  { 0.00f, {.060f,.088f,.155f}, { .33f, .46f, .80f},  -7, .77f, 1.00f, .110f, {.12f, .17f, .29f}, 1.45f, .60f, .035f, .45f, 1.00f, 0.50f, {.050f,.085f,.175f}, .42f, {.42f, .49f, .62f}, 1.6f, 0,    1.08f, 0.55f, 0.88f, 0 },
  { 3.33f, {.060f,.088f,.155f}, { .31f, .43f, .76f},  12, .66f, 1.00f, .130f, {.12f, .17f, .29f}, 1.45f, .60f, .035f, .45f, 1.00f, 0.45f, {.050f,.085f,.175f}, .42f, {.42f, .49f, .62f}, 1.6f, 0,    1.08f, 0.4f, 0.88f, 0 },
  { 4.70f, {.130f,.170f,.280f}, { .30f, .30f, .42f}, -34, .34f, 0.80f, .190f, {.24f, .28f, .38f}, 1.25f, .50f, .060f, .65f, 0.85f, 0.38f, {.200f,.250f,.360f}, .32f, {.62f, .67f, .80f}, 0.8f, 0,    1.05f, 0.05f, 0.92f, 1 },
  { 5.90f, {.290f,.320f,.430f}, {1.50f, 1.08f, .76f}, -28, .36f, 0.25f, .170f, {.62f, .55f, .53f}, 1.00f, .40f, .030f, .92f, 0.70f, 0.20f, {.920f,.680f,.600f}, .30f, {.66f, .78f, .98f}, 0.9f, 0,    1.05f, 0.0f, 0.97f, 0 },
  { 8.60f, {.460f,.510f,.600f}, {1.12f, .99f, .80f}, -12, .82f, 0.00f, .020f, {.80f, .82f, .86f}, 0.98f, .15f, .030f, .92f, 0.38f, 0.00f, {.450f,.580f,.720f}, .18f, {.90f, .94f, .98f}, 0.8f, 1,    0.95f, 0.0f, 1.00f, 0 },
  {12.50f, {.500f,.550f,.630f}, {1.02f, .93f, .76f},   4,1.13f, 0.00f, .000f, {.80f, .85f, .90f}, 0.98f, .12f, .030f, .92f, 0.32f, 0.00f, {.420f,.580f,.740f}, .16f, {.92f, .96f, 1.0f}, 0.8f, 1,    0.92f, 0.0f, 1.00f, 0 },
  {17.00f, {.450f,.480f,.560f}, {1.14f, .96f, .73f},   8, .72f, 0.00f, .010f, {.80f, .70f, .55f}, 0.98f, .18f, .030f, .93f, 0.42f, 0.00f, {.520f,.560f,.640f}, .18f, {.90f, .90f, .92f}, 0.8f, 1,    0.98f, 0.0f, 1.00f, 0 },
  {19.60f, {.300f,.290f,.385f}, {1.72f, 1.18f, .68f},  8, .398f,0.45f, .055f, {.70f, .53f, .40f}, 0.95f, .35f, .030f, .95f, 0.75f, 0.44f, {1.45f,.920f,.520f}, .30f, {.58f, .74f, 1.0f}, 0.9f, 0.2f, 1.00f, 0.0f, 1.00f, 0 },
  {20.90f, {.180f,.200f,.325f}, { .58f, .39f, .41f},  14, .30f, 0.90f, .080f, {.30f, .25f, .37f}, 1.15f, .38f, .060f, .78f, 0.75f, 0.50f, {.900f,.480f,.460f}, .34f, {.55f, .68f, .92f}, 0.7f, 0,    1.03f, 0.18f, 0.94f, 0 },
  {22.33f, {.060f,.088f,.155f}, { .33f, .46f, .80f}, -26, .62f, 1.00f, .100f, {.12f, .17f, .29f}, 1.45f, .60f, .035f, .45f, 1.00f, 0.50f, {.050f,.085f,.175f}, .42f, {.42f, .49f, .62f}, 1.6f, 0,    1.08f, 0.55f, 0.88f, 1 },
  {24.00f, {.060f,.088f,.155f}, { .33f, .46f, .80f},  -7, .77f, 1.00f, .110f, {.12f, .17f, .29f}, 1.45f, .60f, .035f, .45f, 1.00f, 0.50f, {.050f,.085f,.175f}, .42f, {.42f, .49f, .62f}, 1.6f, 0,    1.08f, 0.55f, 0.88f, 0 },
};

// Sotto terra non ci sono ore: niente sole né luna, un filo di luce fredda, e le fiamme fanno il resto.
static const Momento SOTTERRANEO =
  { 0.00f, {.230f,.250f,.300f}, {   0,    0,    0},   0,1.00f, 1.00f, .050f, {.10f, .11f, .14f}, 1.20f, .50f, .030f, .80f, 1.00f, 0.47f, {.060f,.070f,.090f}, .35f, {.60f, .66f, .75f}, 0,    0,    1.06f, 0,    0.94f, 0 };

inline Momento momento(float ora)
{
    ora = std::fmod(std::fmod(ora, 24.0f) + 24.0f, 24.0f);
    const int n = sizeof(MOMENTI) / sizeof(*MOMENTI);
    int i = 1;
    while (i < n - 1 && MOMENTI[i].ora <= ora) i++;
    const Momento &a = MOMENTI[i - 1], &b = MOMENTI[i];
    const float l = (ora - a.ora) / (b.ora - a.ora), w = l * l * (3 - 2 * l);
    auto m = [w](float x, float y) { return x + (y - x) * w; };
    auto c = [m](Colore x, Colore y) { return Colore{m(x.r, y.r), m(x.g, y.g), m(x.b, y.b)}; };
    Momento r = a;
    r.ora = ora;
    r.cielo = c(a.cielo, b.cielo); r.sole = c(a.sole, b.sole);
    r.azimut = r.azimutAcqua = m(a.azimut, b.azimut); r.pendenza = r.pendenzaAcqua = m(a.pendenza, b.pendenza);
    r.lampade = m(a.lampade, b.lampade); r.nebbia = m(a.nebbia, b.nebbia); r.coloreNebbia = c(a.coloreNebbia, b.coloreNebbia);
    r.esposizione = m(a.esposizione, b.esposizione); r.lucido = m(a.lucido, b.lucido); r.apertura = m(a.apertura, b.apertura);
    r.colori = m(a.colori, b.colori); r.rilievo = m(a.rilievo, b.rilievo); r.vetro = m(a.vetro, b.vetro);
    r.riflesso = c(a.riflesso, b.riflesso); r.specchio = m(a.specchio, b.specchio); r.acqua = c(a.acqua, b.acqua);
    r.scintille = m(a.scintille, b.scintille); r.nubi = m(a.nubi, b.nubi); r.saturo = m(a.saturo, b.saturo); r.lucciole = m(a.lucciole, b.lucciole); r.alza = m(a.alza, b.alza);
    if (b.cambio)
    {
        const Momento& q = w < 0.5f ? a : b;
        const float s = std::fabs(2 * w - 1);
        r.azimut = q.azimut; r.pendenza = q.pendenza;
        r.sole = Colore{q.sole.r * s, q.sole.g * s, q.sole.b * s};
        r.scintille = q.scintille * s;
    }
    return r;
}
