/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * monitor.c - v7f (20/12/2026): con Ancaria Reforged la finestra del gioco va sul monitor scelto.
 *             v7g (20/12/2026): anche con SacredBild (kirides/sacred-bild, ddraw.dll con SacredBild.ini).
 *
 * v7g, SacredBild. Aggancia la tabella delle importazioni del gioco DOPO di noi (parte quando gira il codice
 *   del gioco), quindi le sue CreateWindowExA e SetWindowPos stanno davanti alle nostre:
 *   - CreateWindowExA: la lascia com'è (cambia solo lo stile se vuole la cornice), la nostra la crea sul monitor
 *     scelto;
 *   - SetWindowPos: la (0,0) grande SM_CXSCREEN x SM_CXSCREEN di dxDriver7::init diventa la sua risoluzione
 *     centrata sul principale e poi, con [Display] Fullscreen=1, il rettangolo del monitor dove sta la finestra
 *     (MonitorFromWindow): arriva a noi già sul monitor scelto e non va tradotta un'altra volta. Regola: se il
 *     centro del rettangolo chiesto è già sul monitor scelto la chiamata passa com'è, altrimenti si traduce come
 *     con Reforged;
 *   - il dispositivo Direct3D 9 usa l'adattatore del monitor della finestra (ddraw9/gpu.cpp, adapterOf): con la
 *     finestra sull'AW2725DF è la 4090.
 *   Attivo con SacredBild.ini nella cartella del gioco, senza SacredFix.ini, [DDraw] Backend diverso da «chain».
 *
 * Perché serve.
 *   - Sacred crea la sua finestra WS_POPUP in (0,0), grande SM_CXSCREEN x SM_CYSCREEN (0x813C59, CreateWindowExA a
 *     0x813C81): cioè sul monitor principale di Windows. Con l'opzione «win» la crea 0x0 in (0,0). Poi
 *     dxDriver7::init (0x645260) la rimette in (0,0) con SetWindowPos (0x6453C6; in finestra la centra sul
 *     principale, 0x6457EF), subito prima di DirectDrawCreateEx.
 *   - Reforged (Device9.PrepareWindow / FullscreenSize, alla creazione del suo dispositivo) allarga la finestra al
 *     monitor più vicino a essa (MonitorFromWindow): senza questo file il gioco finisce sempre sul principale.
 *   - Il mouse del gioco è relativo alla finestra (0x66E280: GetCursorPos - ClientToScreen; 0x61078D: SetCursorPos
 *     dalla posizione attuale) e il gioco non chiama ClipCursor: su un altro monitor funziona uguale.
 *
 * Cosa fa (solo se attivo, vedi sotto):
 *   1. CreateWindowExA del gioco (tabella delle importazioni): la finestra principale nasce sul monitor scelto,
 *      grande come quel monitor;
 *   2. SetWindowPos e MoveWindow del gioco sulla sua finestra: il gioco ragiona come se il suo schermo fosse il
 *      principale in (0,0) e le posizioni vengono riportate sul monitor scelto (la grandezza del principale
 *      diventa quella del monitor scelto, una finestra centrata resta centrata);
 *   3. alla prima DirectDrawCreateEx, prima che Reforged crei il dispositivo: controllo che la finestra sia sul
 *      monitor scelto (se il punto 1 non l'avesse presa, la cerca e la sposta lì).
 *   Le chiamate di Reforged non passano dalla tabella delle importazioni del gioco e restano come sono.
 *
 * Quando è attivo: solo in «solo texture» con Ancaria Reforged acceso ([General] Enabled) e
 *   - Renderer=d3d11, con qualunque modo (l'esclusiva DXGI va sul monitor della finestra);
 *   - oppure Renderer=d3d9 senza schermo esclusivo (il d3d9 esclusivo di Reforged usa l'adattatore 0, il principale).
 *   Con ddraw, senza Reforged, nel modo completo o con monitor=principale non aggancia nulla.
 *
 * [motore] monitor=
 *   auto           (predefinito) il più veloce: frequenza più alta; a parità il più grande; a parità il principale
 *   principale     non sposta nulla
 *   AW2725DF       il monitor con quel nome, come lo chiama Windows (basta una parte del nome)
 *   \\.\DISPLAY1   il monitor con quel nome di dispositivo
 *   Se il monitor scelto non è collegato (o è già il principale) il gioco resta sul principale.
 * Nota: con Width=auto Reforged calcola la larghezza del gioco dalla forma del principale (Resolution.cs); con due
 * monitor 16:9 non cambia nulla.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void registro(const char *fmt, ...);
int aggancia_iat_pubblico(const char *dll, const char *funz, void *nuova, void **vecchia);

typedef struct {
    char dev[32];
    char nome[64];
    RECT r;
    DWORD hz, w, h;
    int principale;
} Monitor;

static Monitor g_mon[16];
static int g_nmon;
static int g_attivo;              /* opzione applicabile (deciso al caricamento) */
static int g_deciso;              /* monitor già scelto */
static int g_bersaglio = -1;      /* indice in g_mon, -1 = resta sul principale */
static char g_scelta[96] = "auto";
static HWND g_fin;                /* finestra principale del gioco */
static RECT g_dest;               /* monitor di destinazione */
static int g_spostata;            /* la finestra va tenuta su g_dest */
static int g_tradotte;
static int g_sb;                  /* v7g: SacredBild davanti a noi (SetWindowPos passa prima da lui) */
static int g_lasciate;
static HWND (WINAPI *o_cwe)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static BOOL (WINAPI *o_swp)(HWND, HWND, int, int, int, int, UINT);
static BOOL (WINAPI *o_mw)(HWND, int, int, int, int, BOOL);

/* ---------------- elenco dei monitor ---------------- */

static BOOL CALLBACK conta_monitor(HMONITOR h, HDC dc, LPRECT rc, LPARAM p) {
    (void)dc; (void)rc; (void)p;
    if (g_nmon >= 16) return FALSE;
    MONITORINFOEXA mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(h, (MONITORINFO *)&mi)) return TRUE;
    Monitor *m = &g_mon[g_nmon++];
    memset(m, 0, sizeof *m);
    lstrcpynA(m->dev, mi.szDevice, sizeof m->dev);
    m->r = mi.rcMonitor;
    m->principale = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    DEVMODEA dm;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
        m->hz = dm.dmDisplayFrequency;
        m->w = dm.dmPelsWidth;          /* pixel veri, qualunque sia il ridimensionamento di Windows */
        m->h = dm.dmPelsHeight;
    }
    if (!m->w) {
        m->w = (DWORD)(m->r.right - m->r.left);
        m->h = (DWORD)(m->r.bottom - m->r.top);
    }
    return TRUE;
}

/* nome del monitor come lo mostra Windows (dall'EDID: per esempio «AW2725DF») */
static void nomi_monitor(void) {
    UINT32 np = 0, nm = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS || !np) return;
    DISPLAYCONFIG_PATH_INFO *p = (DISPLAYCONFIG_PATH_INFO *)calloc(np, sizeof *p);
    DISPLAYCONFIG_MODE_INFO *mo = (DISPLAYCONFIG_MODE_INFO *)calloc(nm ? nm : 1, sizeof *mo);
    if (p && mo && QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, p, &nm, mo, NULL) == ERROR_SUCCESS) {
        for (UINT32 i = 0; i < np; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME s;
            memset(&s, 0, sizeof s);
            s.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            s.header.size = sizeof s;
            s.header.adapterId = p[i].sourceInfo.adapterId;
            s.header.id = p[i].sourceInfo.id;
            DISPLAYCONFIG_TARGET_DEVICE_NAME t;
            memset(&t, 0, sizeof t);
            t.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            t.header.size = sizeof t;
            t.header.adapterId = p[i].targetInfo.adapterId;
            t.header.id = p[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&s.header) != ERROR_SUCCESS || DisplayConfigGetDeviceInfo(&t.header) != ERROR_SUCCESS)
                continue;
            char dev[32] = "", nome[64] = "";
            WideCharToMultiByte(CP_ACP, 0, s.viewGdiDeviceName, -1, dev, sizeof dev, NULL, NULL);
            WideCharToMultiByte(CP_ACP, 0, t.monitorFriendlyDeviceName, -1, nome, sizeof nome, NULL, NULL);
            for (int k = 0; k < g_nmon; k++)
                if (!lstrcmpiA(g_mon[k].dev, dev) && !g_mon[k].nome[0]) lstrcpynA(g_mon[k].nome, nome, sizeof g_mon[k].nome);
        }
    }
    free(p);
    free(mo);
}

#ifdef PROVA_MONITOR
/* solo per la prova fuori dal gioco: monitor finti da SACRED_PROVA_MONITOR = "dev|nome|x0,y0,x1,y1|hz|principale;..." */
static void monitor_finti(const char *s) {
    char buf[1024];
    lstrcpynA(buf, s, sizeof buf);
    for (char *voce = strtok(buf, ";"); voce && g_nmon < 16; voce = strtok(NULL, ";")) {
        Monitor *m = &g_mon[g_nmon];
        memset(m, 0, sizeof *m);
        char dev[32], nome[64];
        long x0, y0, x1, y1;
        unsigned long hz;
        int pr;
        if (sscanf(voce, "%31[^|]|%63[^|]|%ld,%ld,%ld,%ld|%lu|%d", dev, nome, &x0, &y0, &x1, &y1, &hz, &pr) != 8) continue;
        lstrcpynA(m->dev, dev, sizeof m->dev);
        if (strcmp(nome, "-")) lstrcpynA(m->nome, nome, sizeof m->nome);
        SetRect(&m->r, x0, y0, x1, y1);
        m->hz = hz;
        m->w = (DWORD)(x1 - x0);
        m->h = (DWORD)(y1 - y0);
        m->principale = pr;
        g_nmon++;
    }
}
#endif

static void elenca_monitor(void) {
    g_nmon = 0;
#ifdef PROVA_MONITOR
    char finti[1024];
    if (GetEnvironmentVariableA("SACRED_PROVA_MONITOR", finti, sizeof finti)) {
        monitor_finti(finti);
        return;
    }
#endif
    EnumDisplayMonitors(NULL, NULL, conta_monitor, 0);
    nomi_monitor();
}

static int contiene(const char *a, const char *b) {   /* b dentro a, senza maiuscole */
    size_t la = strlen(a), lb = strlen(b);
    for (size_t i = 0; lb && i + lb <= la; i++)
        if (!_strnicmp(a + i, b, lb)) return 1;
    return 0;
}

static unsigned long long area_mon(const Monitor *m) { return (unsigned long long)m->w * m->h; }

/* sceglie il monitor una volta sola: g_bersaglio = indice, -1 = resta sul principale */
static void decidi(void) {
    if (g_deciso) return;
    g_deciso = 1;
    elenca_monitor();
    for (int k = 0; k < g_nmon; k++) {
        Monitor *m = &g_mon[k];
        registro("monitor %d: %s «%s» %lux%lu in (%ld,%ld), %lu Hz%s", k, m->dev, m->nome[0] ? m->nome : "?",
                 (unsigned long)m->w, (unsigned long)m->h, m->r.left, m->r.top, (unsigned long)m->hz,
                 m->principale ? ", principale" : "");
    }
    int b = -1;
    if (!_stricmp(g_scelta, "auto")) {
        for (int k = 0; k < g_nmon; k++) {
            Monitor *m = &g_mon[k];
            if (b < 0 || m->hz > g_mon[b].hz ||
                (m->hz == g_mon[b].hz && area_mon(m) > area_mon(&g_mon[b])) ||
                (m->hz == g_mon[b].hz && area_mon(m) == area_mon(&g_mon[b]) && m->principale))
                b = k;
        }
    } else if (!_strnicmp(g_scelta, "\\\\.\\", 4)) {
        for (int k = 0; k < g_nmon && b < 0; k++)
            if (!_stricmp(g_mon[k].dev, g_scelta)) b = k;
    } else {
        for (int k = 0; k < g_nmon && b < 0; k++)
            if (contiene(g_mon[k].nome, g_scelta)) b = k;
    }
    if (b < 0) {
        registro("monitor: «%s» non collegato: il gioco resta sul principale", g_scelta);
        return;
    }
    if (g_mon[b].principale) {
        registro("monitor: scelto %s «%s», che è già il principale: niente da spostare", g_mon[b].dev, g_mon[b].nome);
        return;
    }
    g_bersaglio = b;
    g_dest = g_mon[b].r;
    registro("monitor: scelto %s «%s» %ldx%ld in (%ld,%ld), %lu Hz", g_mon[b].dev, g_mon[b].nome,
             g_dest.right - g_dest.left, g_dest.bottom - g_dest.top, g_dest.left, g_dest.top, (unsigned long)g_mon[b].hz);
}

/* ---------------- posizioni ---------------- */

/* il gioco calcola le posizioni come se il suo schermo fosse il principale in (0,0): le riporto sul monitor scelto */
static void traduci(int *x, int *y, int *cx, int *cy, UINT fl) {
    int pw = GetSystemMetrics(SM_CXSCREEN), ph = GetSystemMetrics(SM_CYSCREEN);
    int dw = g_dest.right - g_dest.left, dh = g_dest.bottom - g_dest.top;
    int pieno = !(fl & SWP_NOSIZE) && *cx == pw && *cy == ph;
    if (!(fl & SWP_NOMOVE)) {
        int centrata = !(fl & SWP_NOSIZE) && !pieno && *cx > 0 && *cy > 0 &&
                       abs(*x - (pw - *cx) / 2) <= 1 && abs(*y - (ph - *cy) / 2) <= 1;
        if (centrata) {
            *x = g_dest.left + (dw - *cx) / 2;
            *y = g_dest.top + (dh - *cy) / 2;
        } else {
            *x += g_dest.left;
            *y += g_dest.top;
        }
    }
    if (pieno) {
        *cx = dw;
        *cy = dh;
    }
}

/* v7g: con SacredBild la SetWindowPos del gioco passa prima da lui, che a schermo pieno mette già la finestra sul
 * monitor dove si trova: se il centro del rettangolo chiesto è già sul monitor scelto non va tradotta di nuovo */
static int gia_sul_bersaglio(HWND h, int x, int y, int cx, int cy, UINT fl) {
    if (fl & SWP_NOMOVE) return 0;
    if (fl & SWP_NOSIZE) {
        RECT r;
        if (!GetWindowRect(h, &r)) return 0;
        cx = r.right - r.left;
        cy = r.bottom - r.top;
    }
    POINT c;
    c.x = x + cx / 2;
    c.y = y + cy / 2;
    return PtInRect(&g_dest, c);
}

static HWND WINAPI mio_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR nome, DWORD stile, int x, int y, int w, int h, HWND padre,
                                       HMENU menu, HINSTANCE ist, LPVOID par) {
    int pw = GetSystemMetrics(SM_CXSCREEN), ph = GetSystemMetrics(SM_CYSCREEN);
    int principale = !g_fin && !padre && (stile & WS_POPUP) && !(stile & WS_CHILD) && x == 0 && y == 0 &&
                     ((w == pw && h == ph) || (w == 0 && h == 0));
    int x0 = x, y0 = y, w0 = w, h0 = h;
    if (principale) {
        decidi();
        if (g_bersaglio >= 0) {
            x = g_dest.left;
            y = g_dest.top;
            if (w) {
                w = g_dest.right - g_dest.left;
                h = g_dest.bottom - g_dest.top;
            }
        }
    }
    HWND r = o_cwe(ex, cls, nome, stile, x, y, w, h, padre, menu, ist, par);
    if (principale && r) {
        g_fin = r;
        g_spostata = g_bersaglio >= 0;
        registro("monitor: finestra del gioco creata %s (%d,%d %dx%d -> %d,%d %dx%d)",
                 g_spostata ? "sul monitor scelto" : "sul principale", x0, y0, w0, h0, x, y, w, h);
    }
    return r;
}

static BOOL WINAPI mio_SetWindowPos(HWND h, HWND dopo, int x, int y, int cx, int cy, UINT fl) {
    if (g_spostata && h && h == g_fin && (fl & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE)) {
        int x0 = x, y0 = y, cx0 = cx, cy0 = cy;
        if (g_sb && gia_sul_bersaglio(h, x, y, cx, cy, fl)) {
            if (++g_lasciate <= 8)
                registro("monitor: SetWindowPos (%d,%d %dx%d, 0x%X) già sul monitor scelto (l'ha messa SacredBild): lasciata così",
                         x, y, cx, cy, fl);
        } else {
            traduci(&x, &y, &cx, &cy, fl);
            if (++g_tradotte <= 8)
                registro("monitor: SetWindowPos del gioco (%d,%d %dx%d, 0x%X) portata a (%d,%d %dx%d)", x0, y0, cx0, cy0, fl, x,
                         y, cx, cy);
        }
    }
    return o_swp(h, dopo, x, y, cx, cy, fl);
}

static BOOL WINAPI mio_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL ridisegna) {
    if (g_spostata && h && h == g_fin) {
        int x0 = x, y0 = y, cx0 = cx, cy0 = cy;
        if (g_sb && gia_sul_bersaglio(h, x, y, cx, cy, 0)) {
            if (++g_lasciate <= 8)
                registro("monitor: MoveWindow (%d,%d %dx%d) già sul monitor scelto: lasciata così", x, y, cx, cy);
        } else {
            traduci(&x, &y, &cx, &cy, 0);
            if (++g_tradotte <= 8)
                registro("monitor: MoveWindow del gioco (%d,%d %dx%d) portata a (%d,%d %dx%d)", x0, y0, cx0, cy0, x, y, cx, cy);
        }
    }
    return o_mw(h, x, y, cx, cy, ridisegna);
}

/* ---------------- avvio ---------------- */

static void pulisci(char *v) {   /* toglie commenti in fondo alla riga e spazi */
    char *c = strpbrk(v, ";#");
    if (c) *c = 0;
    int l = (int)strlen(v);
    while (l > 0 && (v[l - 1] == ' ' || v[l - 1] == '\t')) v[--l] = 0;
    char *s = v;
    while (*s == ' ' || *s == '\t') s++;
    if (s != v) memmove(v, s, strlen(s) + 1);
}

static void leggi_fix(const char *ini, const char *sez, const char *chiave, const char *pred, char *out, int n) {
    GetPrivateProfileStringA(sez, chiave, pred, out, n, ini);
    pulisci(out);
    CharLowerA(out);
}

/* da DllMain: legge le opzioni e, se serve, aggancia le tre funzioni (niente chiamate pesanti qui) */
void monitor_prepara(const char *cartella_gioco, const char *ini_mod, int solo) {
    char v[96];
    GetPrivateProfileStringA("motore", "monitor", "auto", v, sizeof v, ini_mod);
    pulisci(v);
    lstrcpynA(g_scelta, v[0] ? v : "auto", sizeof g_scelta);
    char fix[MAX_PATH], ren[32], modo[32], acceso[16], perche[160];
    snprintf(fix, MAX_PATH, "%sSacredFix.ini", cartella_gioco);
    leggi_fix(fix, "Display", "Renderer", "ddraw", ren, sizeof ren);
    leggi_fix(fix, "Display", "D3D9Window", "borderless", modo, sizeof modo);
    leggi_fix(fix, "General", "Enabled", "true", acceso, sizeof acceso);
    int esclusiva = !strcmp(modo, "fullscreen") || !strcmp(modo, "0");
    int spento = !strcmp(acceso, "false") || !strcmp(acceso, "0") || !strcmp(acceso, "no");
    /* v7g: SacredBild legge i valori interi (niente commenti in fondo alla riga): d3d9 salvo «nvrhi» o «chain» esatti */
    char sbp[MAX_PATH], backend[32];
    snprintf(sbp, MAX_PATH, "%sSacredBild.ini", cartella_gioco);
    int c_sb = GetFileAttributesA(sbp) != INVALID_FILE_ATTRIBUTES;
    int c_fix = GetFileAttributesA(fix) != INVALID_FILE_ATTRIBUTES;
    GetPrivateProfileStringA("DDraw", "Backend", "d3d9", backend, sizeof backend, sbp);
    CharLowerA(backend);
    if (!solo)
        snprintf(perche, sizeof perche, "solo nel modo «solo texture» con Ancaria Reforged o SacredBild");
    else if (c_sb && c_fix)
        snprintf(perche, sizeof perche, "SacredBild.ini e SacredFix.ini insieme: non so quale ddraw.dll c'è");
    else if (c_sb && !_stricmp(g_scelta, "principale"))
        snprintf(perche, sizeof perche, "scelto il principale di Windows");
    else if (c_sb && !strcmp(backend, "chain"))
        snprintf(perche, sizeof perche, "SacredBild con Backend=chain: lo schermo lo sceglie DirectDraw");
    else if (c_sb) {
        g_attivo = 1;
        g_sb = 1;
        snprintf(perche, sizeof perche, "SacredBild %s", backend);
    } else if (!c_fix)
        snprintf(perche, sizeof perche, "Ancaria Reforged non c'è (manca SacredFix.ini) e nemmeno SacredBild");
    else if (spento)
        snprintf(perche, sizeof perche, "Ancaria Reforged spento ([General] Enabled=%s)", acceso);
    else if (!_stricmp(g_scelta, "principale"))
        snprintf(perche, sizeof perche, "scelto il principale di Windows");
    else if (strcmp(ren, "d3d11") && strcmp(ren, "d3d9"))
        snprintf(perche, sizeof perche, "Reforged con Renderer=%s: lo schermo lo sceglie DirectDraw", ren);
    else if (!strcmp(ren, "d3d9") && esclusiva)
        snprintf(perche, sizeof perche, "Reforged d3d9 in esclusiva usa sempre il principale");
    else {
        g_attivo = 1;
        snprintf(perche, sizeof perche, "Reforged %s %s", ren, modo);
    }
    if (g_attivo) {
        int a = aggancia_iat_pubblico("USER32.dll", "CreateWindowExA", (void *)mio_CreateWindowExA, (void **)&o_cwe);
        int b = aggancia_iat_pubblico("USER32.dll", "SetWindowPos", (void *)mio_SetWindowPos, (void **)&o_swp);
        int c = aggancia_iat_pubblico("USER32.dll", "MoveWindow", (void *)mio_MoveWindow, (void **)&o_mw);
        if (!o_cwe) o_cwe = CreateWindowExA;
        if (!o_swp) o_swp = SetWindowPos;
        if (!o_mw) o_mw = MoveWindow;
        registro("monitor del gioco: scelta «%s», attivo (%s); agganci CreateWindowExA %s, SetWindowPos %s, MoveWindow %s",
                 g_scelta, perche, a ? "ok" : "NO", b ? "ok" : "NO", c ? "ok" : "NO");
    } else
        registro("monitor del gioco: scelta «%s», non attivo (%s)", g_scelta, perche);
}

static BOOL CALLBACK trova_finestra(HWND h, LPARAM p) {
    HWND *meglio = (HWND *)p;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || GetWindow(h, GW_OWNER) || !IsWindowVisible(h)) return TRUE;
    if (GetWindowLongA(h, GWL_STYLE) & WS_CHILD) return TRUE;
    RECT r, rm;
    if (!GetWindowRect(h, &r) || (long long)(r.right - r.left) * (r.bottom - r.top) < 640LL * 480) return TRUE;
    if (*meglio && GetWindowRect(*meglio, &rm) &&
        (long long)(rm.right - rm.left) * (rm.bottom - rm.top) >= (long long)(r.right - r.left) * (r.bottom - r.top))
        return TRUE;
    *meglio = h;
    return TRUE;
}

/* monitor su cui sta la finestra (come MonitorFromWindow, anche con i monitor finti della prova) */
static void monitor_della_finestra(HWND h, RECT *out) {
#ifdef PROVA_MONITOR
    char finti[8];
    if (GetEnvironmentVariableA("SACRED_PROVA_MONITOR", finti, sizeof finti)) {
        RECT r, in;
        long long meglio = -1;
        GetWindowRect(h, &r);
        SetRectEmpty(out);
        for (int k = 0; k < g_nmon; k++) {
            long long a = IntersectRect(&in, &r, &g_mon[k].r) ? (long long)(in.right - in.left) * (in.bottom - in.top) : 0;
            if (a > meglio) { meglio = a; *out = g_mon[k].r; }
        }
        return;
    }
#endif
    MONITORINFO mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) *out = mi.rcMonitor;
    else SetRectEmpty(out);
}

/* nell'aggancio di DirectDrawCreateEx, prima di passare la chiamata a Reforged */
void monitor_controlla(void) {
    static int fatto = 0;
    if (fatto || !g_attivo) return;
    if (!g_fin) {
        /* CreateWindowExA non l'ha presa (finestra diversa dal solito): la cerco */
        HWND h = NULL;
        EnumWindows(trova_finestra, (LPARAM)&h);
        if (!h) return;                    /* ancora nessuna finestra: riprovo alla prossima DirectDrawCreateEx */
        fatto = 1;
        decidi();
        g_fin = h;
        if (g_bersaglio < 0) return;
        RECT r;
        GetWindowRect(h, &r);
        int dw = g_dest.right - g_dest.left, dh = g_dest.bottom - g_dest.top;
        if (!SetWindowPos(h, NULL, g_dest.left, g_dest.top, dw, dh, SWP_NOZORDER | SWP_NOACTIVATE)) {
            registro("monitor: finestra del gioco trovata ma non spostata (%lu): resta sul principale", GetLastError());
            return;
        }
        g_spostata = 1;
        registro("monitor: finestra del gioco trovata a DirectDrawCreateEx e spostata da (%ld,%ld %ldx%ld) a (%ld,%ld %dx%d)",
                 r.left, r.top, r.right - r.left, r.bottom - r.top, g_dest.left, g_dest.top, dw, dh);
        return;
    }
    fatto = 1;
    if (!g_spostata) return;
    RECT m, r;
    monitor_della_finestra(g_fin, &m);
    GetWindowRect(g_fin, &r);
    if (EqualRect(&m, &g_dest)) {
        registro("monitor: a DirectDrawCreateEx la finestra è sul monitor scelto (%ld,%ld %ldx%ld): %s",
                 r.left, r.top, r.right - r.left, r.bottom - r.top,
                 g_sb ? "SacredBild userà l'adattatore di quel monitor" : "Reforged userà quello");
        return;
    }
    int dw = g_dest.right - g_dest.left, dh = g_dest.bottom - g_dest.top;
    BOOL ok = SetWindowPos(g_fin, NULL, g_dest.left, g_dest.top, dw, dh, SWP_NOZORDER | SWP_NOACTIVATE);
    registro("monitor: a DirectDrawCreateEx la finestra era in (%ld,%ld %ldx%ld): rimessa sul monitor scelto %s", r.left, r.top,
             r.right - r.left, r.bottom - r.top, ok ? "ok" : "NON RIUSCITO");
}
