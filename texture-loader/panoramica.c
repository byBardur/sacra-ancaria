/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * panoramica.c - vista panoramica (16:9) per Sacred Gold, tutta in memoria.
 *
 * Il gioco ha una sola risoluzione, 1024x768, scritta fissa in ~90 punti del mondo (studio del 19/12,
 * analisi\risoluzione_patch_mondo.json -> panoramica_tab.h). Con panoramica=1 nell'ini la DLL:
 *  1) controlla che il modo LARGHEZZAxALTEZZA a 32 bit esista (dgVoodoo lo deve elencare); se manca non
 *     cambia niente e il gioco resta a 1024x768 (rete di sicurezza);
 *  2) riscrive i punti del mondo (vista, proiezione, ritaglio, centro, luci) con la nuova grandezza;
 *  3) disegna l'interfaccia (layout fisso 1024x768) su una tela scalata s=ALTEZZA/768 e centrata:
 *     durante cUI_Manager::draw (chiamata a 0x60E9D4) i vertici XYZRHW vengono trasformati.
 * Sacred.exe su disco e Settings.cfg non si toccano; panoramica=0 (predefinito) = gioco originale.
 */
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "panoramica_tab.h"

void registro(const char *fmt, ...);
const char *cartella_mod(void);
HRESULT motore_crea_ddraw(void **dd);

static int g_attiva, g_W = 1024, g_H = 768;
static float g_f[8];                       /* W, H, W/2, H/2, 1/W, 1/H, H+50, H+120 */
static float g_s = 1.0f, g_ox, g_oy;        /* trasformazione dell'interfaccia */
volatile LONG pan_in_ui;           /* globali: usate dall'assembly di avvolgi_ui */
DWORD pan_ui_orig, pan_ui_ritorno;

static int ini(const char *chiave, int predefinito) {
    char p[MAX_PATH];
    snprintf(p, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    return (int)GetPrivateProfileIntA("motore", chiave, predefinito, p);
}

/* ---------------- 1) il modo esiste? ---------------- */

typedef struct { DWORD w, h; int trovato; } CercaModo;
typedef HRESULT (WINAPI *EnumModes_t)(void *, DWORD, void *, void *, void *);

static HRESULT WINAPI conta_modo(void *desc, void *ctx) {
    DWORD *d = (DWORD *)desc;                   /* DDSURFACEDESC2: dwHeight [2], dwWidth [3], pixel format da [18] */
    CercaModo *c = (CercaModo *)ctx;
    DWORD bpp = d[21];                          /* ddpfPixelFormat.dwRGBBitCount (offset 84) */
    if (d[3] == c->w && d[2] == c->h && bpp == 32) c->trovato = 1;
    return 1;                                   /* DDENUMRET_OK */
}

static int modo_esiste(DWORD w, DWORD h) {
    void *dd = NULL;
    if (motore_crea_ddraw(&dd) != 0 || !dd) return 0;
    CercaModo c = {w, h, 0};
    void **vt = *(void ***)dd;
    ((EnumModes_t)vt[8])(dd, 0, NULL, &c, (void *)conta_modo);
    typedef ULONG (WINAPI *Rel_t)(void *);
    ((Rel_t)vt[2])(dd);
    return c.trovato;
}

/* ---------------- 2) punti del mondo ---------------- */

static int scrivi_codice(DWORD ind, const BYTE *orig, int n, int off, const void *val, int dim) {
    BYTE *p = (BYTE *)ind;
    if (IsBadReadPtr(p, n) || memcmp(p, orig, n)) return 0;
    DWORD vp;
    VirtualProtect(p + off, dim, PAGE_EXECUTE_READWRITE, &vp);
    memcpy(p + off, val, dim);
    VirtualProtect(p + off, dim, vp, &vp);
    FlushInstructionCache(GetCurrentProcess(), p + off, dim);
    return 1;
}

static int applica_mondo(void) {
    g_f[0] = (float)g_W; g_f[1] = (float)g_H; g_f[2] = g_W / 2.0f; g_f[3] = g_H / 2.0f;
    g_f[4] = 1.0f / g_W; g_f[5] = 1.0f / g_H; g_f[6] = g_H + 50.0f; g_f[7] = g_H + 120.0f;
    int ok = 0, n = (int)(sizeof g_punti / sizeof g_punti[0]);
    /* prima si controllano tutti: se anche uno solo non torna, non si cambia niente */
    for (int i = 0; i < n; i++) {
        const PuntoPan *q = &g_punti[i];
        if (IsBadReadPtr((void *)q->ind, q->n) || memcmp((void *)q->ind, q->orig, q->n)) {
            registro("panoramica: byte inattesi a %08lX, NON applicata", q->ind);
            return 0;
        }
    }
    for (int i = 0; i < n; i++) {
        const PuntoPan *q = &g_punti[i];
        if (q->tipo == 0) {
            int v = q->formula == 0 ? g_W : q->formula == 1 ? g_H : q->formula == 2 ? g_W / 2 : g_H / 2;
            ok += scrivi_codice(q->ind, q->orig, q->n, q->off, &v, q->dim);
        } else {
            DWORD a = (DWORD)(ULONG_PTR)&g_f[q->formula];
            ok += scrivi_codice(q->ind, q->orig, q->n, q->off, &a, 4);
        }
    }
    registro("panoramica: %d punti del mondo su %d portati a %dx%d", ok, n, g_W, g_H);
    return ok == n;
}

/* ---------------- 3) interfaccia su tela scalata ---------------- */

typedef HRESULT (WINAPI *DrawPrim_t)(void *, DWORD, DWORD, void *, DWORD, DWORD);
typedef HRESULT (WINAPI *DrawIdx_t)(void *, DWORD, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
typedef HRESULT (WINAPI *CreaDev_t)(void *, REFCLSID, void *, void **);
typedef HRESULT (WINAPI *QI_t)(void *, REFIID, void **);
static DrawPrim_t o_draw;
static DrawIdx_t o_drawidx;
static CreaDev_t o_creadev;
static QI_t o_qi;
static BYTE *g_buf;
static DWORD g_buf_cap;

static DWORD dim_vertice(DWORD fvf) {
    DWORD d = 16;                                          /* XYZRHW */
    if (fvf & 0x040) d += 4;                               /* diffuse */
    if (fvf & 0x080) d += 4;                               /* specular */
    DWORD nt = (fvf >> 8) & 0xF;
    for (DWORD t = 0; t < nt; t++) {
        DWORD f = (fvf >> (16 + 2 * t)) & 3;                /* D3DFVF_TEXCOORDSIZEn: 0=2, 1=3, 2=4, 3=1 */
        d += (f == 0 ? 2 : f == 1 ? 3 : f == 2 ? 4 : 1) * 4;
    }
    return d;
}

static void *trasforma(DWORD fvf, void *v, DWORD n) {
    DWORD d = dim_vertice(fvf), tot = d * n;
    if (tot > g_buf_cap) {
        free(g_buf);
        g_buf = (BYTE *)malloc(tot);
        g_buf_cap = g_buf ? tot : 0;
        if (!g_buf) return v;
    }
    memcpy(g_buf, v, tot);
    for (DWORD i = 0; i < n; i++) {
        float *p = (float *)(g_buf + i * d);
        p[0] = p[0] * g_s + g_ox;
        p[1] = p[1] * g_s + g_oy;
    }
    return g_buf;
}

static HRESULT WINAPI mio_draw(void *dev, DWORD tipo, DWORD fvf, void *v, DWORD n, DWORD fl) {
    if (pan_in_ui && (fvf & 0x00E) == 0x004 && v && n) v = trasforma(fvf, v, n);
    return o_draw(dev, tipo, fvf, v, n, fl);
}

static HRESULT WINAPI mio_drawidx(void *dev, DWORD tipo, DWORD fvf, void *v, DWORD n, WORD *idx, DWORD ni, DWORD fl) {
    if (pan_in_ui && (fvf & 0x00E) == 0x004 && v && n) v = trasforma(fvf, v, n);
    return o_drawidx(dev, tipo, fvf, v, n, idx, ni, fl);
}

static void *metti(void *ogg, int i, void *nuova) {
    void **vt = *(void ***)ogg;
    void *v = vt[i];
    if (v == nuova) return NULL;
    DWORD vp;
    VirtualProtect(&vt[i], sizeof(void *), PAGE_READWRITE, &vp);
    vt[i] = nuova;
    VirtualProtect(&vt[i], sizeof(void *), vp, &vp);
    return v;
}

static HRESULT WINAPI mia_creadev(void *d3d, REFCLSID clsid, void *sup, void **dev) {
    HRESULT r = o_creadev(d3d, clsid, sup, dev);
    if (r == 0 && dev && *dev && !o_draw) {
        o_draw = (DrawPrim_t)metti(*dev, 25, (void *)mio_draw);
        o_drawidx = (DrawIdx_t)metti(*dev, 26, (void *)mio_drawidx);
        registro("panoramica: dispositivo 3D agganciato, interfaccia scalata %.4f e spostata di %.0f,%.0f", g_s, g_ox, g_oy);
    }
    return r;
}

static const GUID IID_D3D7 = {0xf5049e77, 0x4861, 0x11d2, {0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};

static HRESULT WINAPI mio_qi(void *dd, REFIID riid, void **out) {
    HRESULT r = o_qi(dd, riid, out);
    if (r == 0 && out && *out && !memcmp(riid, &IID_D3D7, sizeof(GUID)) && !o_creadev)
        o_creadev = (CreaDev_t)metti(*out, 4, (void *)mia_creadev);
    return r;
}

/* cUI_Manager::draw: la chiamata a 0x60E9D4 passa da qui, che alza e abbassa pan_in_ui.
   ecx (this) e gli argomenti sulla pila restano quelli del gioco; eax del ritorno non si tocca. */
__attribute__((naked)) static void avvolgi_ui(void) {
    __asm__ volatile(
        "movl $1, _pan_in_ui\n\t"
        "popl _pan_ui_ritorno\n\t"
        "call *_pan_ui_orig\n\t"
        "movl $0, _pan_in_ui\n\t"
        "pushl _pan_ui_ritorno\n\t"
        "ret\n\t");
}

static int aggancia_disegno_ui(void) {
    BYTE *p = (BYTE *)0x60E9D4;
    static const BYTE att[] = {0xE8, 0xF7, 0xA4, 0x14, 0x00};
    if (IsBadReadPtr(p, 5) || memcmp(p, att, 5)) {
        registro("panoramica: chiamata dell'interfaccia inattesa a 0060E9D4");
        return 0;
    }
    pan_ui_orig = 0x60E9D9 + *(LONG *)(p + 1);
    LONG rel = (LONG)((DWORD)(ULONG_PTR)avvolgi_ui - 0x60E9D9);
    DWORD vp;
    VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &vp);
    *(LONG *)(p + 1) = rel;
    VirtualProtect(p + 1, 4, vp, &vp);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

/* chiamata alla prima DirectDrawCreateEx, prima che il gioco scelga il modo video */
void panoramica_applica(void) {
    g_attiva = ini("panoramica", 0);
    if (!g_attiva) return;
    g_W = ini("larghezza", 1280);
    g_H = ini("altezza", 720);
    if (g_W < 640 || g_H < 480 || g_W > 4096 || g_H > 2304) {
        registro("panoramica: %dx%d fuori misura, resto a 1024x768", g_W, g_H);
        g_attiva = 0;
        return;
    }
    if (!modo_esiste(g_W, g_H)) {
        registro("panoramica: il modo %dx%d a 32 bit non c'è nell'elenco: resto a 1024x768", g_W, g_H);
        g_attiva = 0;
        return;
    }
    if (!applica_mondo()) {
        g_attiva = 0;
        return;
    }
    g_s = g_H / 768.0f;
    g_ox = (g_W - 1024.0f * g_s) / 2.0f;
    g_oy = (g_H - 768.0f * g_s) / 2.0f;
    aggancia_disegno_ui();
}

/* chiamata dopo ogni DirectDrawCreateEx riuscita: aggancia QueryInterface per trovare il dispositivo 3D */
void panoramica_dopo_ddraw(void *dd) {
    if (!g_attiva || !dd || o_qi) return;
    o_qi = (QI_t)metti(dd, 0, (void *)mio_qi);
}
