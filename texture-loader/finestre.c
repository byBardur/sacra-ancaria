/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * finestre.c - finestre di dialogo del gioco: le registra nel registro e le porta in primo piano.
 * Se il gioco mostra un messaggio o una finestra di dialogo mentre un'altra applicazione ha il fuoco,
 * la finestra resta nascosta dietro e il gioco sembra bloccato. Qui ogni MessageBoxA e DialogBoxParamA
 * viene annotata (testo o modello) e mostrata sopra le altre finestre.
 */
#include <windows.h>
#include <stdio.h>

void registro(const char *fmt, ...);
int aggancia_iat_pubblico(const char *dll, const char *funz, void *nuova, void **vecchia);
const char *cartella_mod(void);

typedef int (WINAPI *MBA_t)(HWND, LPCSTR, LPCSTR, UINT);
typedef INT_PTR (WINAPI *DBP_t)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static MBA_t o_mba;
static DBP_t o_dbp;
static DLGPROC g_proc_gioco;

static int WINAPI mio_messagebox(HWND h, LPCSTR testo, LPCSTR titolo, UINT tipo) {
    registro("MessageBox del gioco: [%s] %s", titolo ? titolo : "", testo ? testo : "");
    int r = o_mba(h, testo, titolo, tipo | MB_SETFOREGROUND | MB_TOPMOST);
    registro("MessageBox chiusa con %d", r);
    return r;
}

static INT_PTR CALLBACK mia_dlgproc(HWND d, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetWindowPos(d, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetForegroundWindow(d);
        char t[128] = "";
        GetWindowTextA(d, t, sizeof t);
        registro("finestra di dialogo del gioco aperta: '%s'", t);
    }
    return g_proc_gioco ? g_proc_gioco(d, msg, w, l) : FALSE;
}

static INT_PTR WINAPI mio_dialogbox(HINSTANCE i, LPCSTR modello, HWND padre, DLGPROC proc, LPARAM p) {
    if (IS_INTRESOURCE(modello)) registro("DialogBoxParamA: modello n. %u", (unsigned)(ULONG_PTR)modello);
    else registro("DialogBoxParamA: modello '%s'", modello);
    g_proc_gioco = proc;
    INT_PTR r = o_dbp(i, modello, padre, proc ? mia_dlgproc : NULL, p);
    registro("finestra di dialogo chiusa con %d", (int)r);
    return r;
}

/* ---------------- attesa del primo piano all'avvio (19/12 sera) ----------------
 * Prima del menu Sacred chiama due volte una funzione (0x811440) che aspetta, SENZA limite di tempo e senza leggere
 * i messaggi di Windows, che la sua finestra sia in primo piano e abbia il fuoco della tastiera. Se in quel momento
 * un'altra finestra ha il primo piano (una chat, l'avviso di un altro programma, un clic altrove durante l'avvio),
 * Windows non lo cede: dopo 5 s la finestra risulta «Non risponde», Windows mette al suo posto una copia fantasma
 * che si prende il primo piano e il gioco resta appeso per sempre (19/12 18:39, thread fermo a 0x81148D).
 * Nel gioco GetForegroundWindow, SetForegroundWindow e GetFocus sono usate SOLO da quella funzione (0x811474,
 * 0x811487, 0x8114A5, 0x8114AF, 0x8114DC): agganciarle nella tabella delle importazioni di Sacred.exe tocca solo
 * l'attesa, non la logica del gioco. Durante l'attesa la DLL:
 *  - legge la coda dei messaggi senza toglierli (PeekMessage PM_NOREMOVE): la finestra resta viva, niente fantasma;
 *  - chiama la vera SetForegroundWindow al massimo 5 volte al secondo invece che di continuo;
 *  - dopo attesa_primo_piano_ms (ini, predefinito 2500; 0 = attesa originale senza limite) fa finire l'attesa:
 *    il gioco prosegue anche in secondo piano (alla SetCooperativeLevel prendi_fuoco riprova a portarlo davanti)
 *    e comunque viene davanti appena si clicca la sua finestra.
 */
static HWND (WINAPI *o_gfw)(void);
static BOOL (WINAPI *o_sfw)(HWND);
static HWND (WINAPI *o_getfocus)(void);
static HWND g_att_finestra;            /* finestra che il gioco vuole davanti (argomento di SetForegroundWindow) */
static DWORD g_att_pp, g_att_fuoco;    /* inizio dell'attesa del primo piano e del fuoco (0 = nessuna attesa) */
static DWORD g_att_ultima_sfw;
static int g_att_ms = 2500;

static void tieni_viva(void) {
    MSG m;
    PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);
}

static void titolo_di(HWND h, char *t, int n) {
    t[0] = 0;
    if (h) GetWindowTextA(h, t, n);
    if (!t[0]) snprintf(t, n, "%s", h ? "senza titolo" : "nessuna");
}

static BOOL WINAPI mio_sfw(HWND h) {
    DWORD ora = GetTickCount();
    tieni_viva();
    if (!g_att_pp || h != g_att_finestra) {
        char t[96];
        titolo_di(o_gfw(), t, sizeof t);
        g_att_finestra = h;
        g_att_pp = ora ? ora : 1;
        g_att_ultima_sfw = 0;
        registro("attesa del primo piano: davanti c'e' [%s]; la DLL tiene viva la finestra e la sblocca dopo %d ms",
                 t, g_att_ms);
    }
    if (g_att_ultima_sfw && ora - g_att_ultima_sfw < 200) {
        Sleep(10);
        return FALSE;
    }
    g_att_ultima_sfw = ora;
    return o_sfw(h);
}

static HWND WINAPI mio_gfw(void) {
    HWND r = o_gfw();
    if (!g_att_pp) return r;                       /* primo controllo della funzione: nessuna attesa in corso */
    DWORD passati = GetTickCount() - g_att_pp;
    if ((LONG)passati < 0) passati = 0;          /* v7c: 4294967295 ms con «ora | 1» */
    if (r == g_att_finestra) {
        registro("attesa del primo piano: preso dopo %lu ms", (unsigned long)passati);
        g_att_pp = 0;
        return r;
    }
    if (g_att_ms > 0 && passati >= (DWORD)g_att_ms) {
        char t[96];
        titolo_di(r, t, sizeof t);
        registro("attesa del primo piano SBLOCCATA dopo %lu ms (davanti c'e' [%s]): il gioco prosegue",
                 (unsigned long)passati, t);
        g_att_pp = 0;
        return g_att_finestra;
    }
    return r;
}

static HWND WINAPI mio_getfocus(void) {
    HWND r = o_getfocus();
    HWND g = g_att_finestra;
    if (!g) {
        HWND fg = o_gfw();
        if (fg && GetWindowThreadProcessId(fg, NULL) == GetCurrentThreadId()) g = fg;
    }
    if (!g || r == g) {
        if (g_att_fuoco) registro("attesa del fuoco: preso dopo %lu ms", (unsigned long)(GetTickCount() - g_att_fuoco));
        g_att_fuoco = 0;
        return r;
    }
    DWORD ora = GetTickCount();
    if (!g_att_fuoco) {                            /* primo controllo (0x8114AF): ora il gioco prova SetFocus */
        g_att_fuoco = ora ? ora : 1;
        return r;
    }
    tieni_viva();
    DWORD limite = g_att_ms < 1000 ? (DWORD)g_att_ms : 1000;
    if ((LONG)(ora - g_att_fuoco) < 0) ora = g_att_fuoco;
    if (g_att_ms > 0 && ora - g_att_fuoco >= limite) {
        registro("attesa del fuoco SBLOCCATA dopo %lu ms: il gioco prosegue", (unsigned long)(ora - g_att_fuoco));
        g_att_fuoco = 0;
        return g;
    }
    Sleep(5);
    return r;
}

static void primo_piano_installa(void) {
    char p[MAX_PATH];
    snprintf(p, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    g_att_ms = (int)GetPrivateProfileIntA("motore", "attesa_primo_piano_ms", 2500, p);
    if (g_att_ms <= 0) {
        registro("attesa del primo piano: originale, senza limite (attesa_primo_piano_ms=0)");
        return;
    }
    int a = aggancia_iat_pubblico("USER32.dll", "GetForegroundWindow", (void *)mio_gfw, (void **)&o_gfw);
    int b = aggancia_iat_pubblico("USER32.dll", "SetForegroundWindow", (void *)mio_sfw, (void **)&o_sfw);
    int c = aggancia_iat_pubblico("USER32.dll", "GetFocus", (void *)mio_getfocus, (void **)&o_getfocus);
    registro("attesa del primo piano: agganci %s (limite %d ms)", a && b && c ? "ok" : "INCOMPLETI", g_att_ms);
}

void finestre_installa(void) {
    int a = aggancia_iat_pubblico("USER32.dll", "MessageBoxA", (void *)mio_messagebox, (void **)&o_mba);
    int b = aggancia_iat_pubblico("USER32.dll", "DialogBoxParamA", (void *)mio_dialogbox, (void **)&o_dbp);
    registro("finestre di dialogo: agganci %s", a && b ? "ok" : "INCOMPLETI");
    primo_piano_installa();
}
