/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * patch.c - modifiche al motore in memoria (applicate alla prima DirectDrawCreateEx, quando il codice
 * del gioco è già decifrato) e registro delle prestazioni.
 *
 * Ogni modifica controlla prima i byte originali: se non sono quelli attesi non viene applicata.
 * Impostazioni in <gioco>\remaster\sacred_motore.ini (o accanto alla DLL se non c'è la cartella), [motore]:
 *   gfx32=1              schermo a 32 bit di colore (come GFX32 : 1, senza toccare Settings.cfg)
 *   budget_texture_mb=0  memoria massima delle texture prima che il gioco scarti le inutilizzate
 *                        (0 = valore del gioco, circa 2 volte la memoria video dichiarata)
 *   conta_32bit=1        le texture a 32 bit (tipo 6) contano 4 byte per pixel invece di 2
 *   prestazioni=1        ogni 5 s scrive nel registro FPS, memoria del processo e delle texture
 *   converti_4444=0      (per RTX Remix) texture originali convertite a 32 bit: non ancora disponibile
 *   timer_1ms=1          timer di Windows a 1 ms: il limitatore del gioco nel menu non scende a ~37 FPS
 *                        (v7e: anche in «solo texture»; Reforged chiede 1 ms solo con MaxFps>0 e le richieste
 *                        a Windows si sommano, quindi nessun conflitto)
 *   fps_libero=0         (v7e) toglie il limite interno dei 60 FPS in partita: bit FREEFPS solo in memoria
 *                        (fps.c); il tetto lo mette l'altro ddraw.dll. Lo accende il pannello sopra i 60
 *   monitor=auto         (v7f) con Ancaria Reforged la finestra del gioco va sul monitor scelto: auto = il più
 *                        veloce, principale = non sposta, oppure il nome del monitor (monitor.c)
 *   fuoco_all_avvio=1    porta in primo piano la finestra del gioco all avvio (i video iniziali non si piantano)
 *   attivazione_sicura=1 la finestra riattivata durante i video iniziali o il primo menu non fa crollare il gioco
 *   scena_sicura=1       Alt+Tab o clic su un'altra finestra durante filmati e caricamenti non appende il gioco
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

void registro(const char *fmt, ...);
const char *cartella_mod(void);

static int ini(const char *chiave, int predefinito) {
    char p[MAX_PATH];
    snprintf(p, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    return (int)GetPrivateProfileIntA("motore", chiave, predefinito, p);
}

/* scrive nel codice del gioco solo se i byte presenti sono quelli attesi */
static int scrivi(DWORD indirizzo, const char *nome, const BYTE *attesi, const BYTE *nuovi, int n) {
    BYTE *p = (BYTE *)indirizzo;
    if (IsBadReadPtr(p, n) || memcmp(p, attesi, n)) {
        registro("%s: byte inattesi a %08lX, NON applicata", nome, indirizzo);
        return 0;
    }
    DWORD vp;
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &vp);
    memcpy(p, nuovi, n);
    VirtualProtect(p, n, vp, &vp);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    registro("%s: applicata a %08lX", nome, indirizzo);
    return 1;
}

/* ---------------- modifiche ---------------- */

static void patch_gfx32(void) {
    /* cSettings::getGFX32 (0x81C510, __thiscall senza argomenti) -> mov al,1 ; ret */
    static const BYTE att[] = {0x6A, 0xFF, 0x68}, nuo[] = {0xB0, 0x01, 0xC3};
    scrivi(0x81C510, "GFX32 forzato", att, nuo, 3);
}

static void patch_conta_32bit(void) {
    /* createFromPak, fine: tex+0x18 = w*h*2 per ogni tipo. Deviazione in una funzione mai chiamata
       (decodifica IJL a 32 bit, 0x655F40: nessun riferimento nel codice) che raddoppia per i tipi 6 e 9. */
    static const BYTE grotta_att[26] = {0x00, 0xA3, 0x6C, 0xDB, 0xDD, 0x00, 0x8B, 0x44, 0x24, 0x0C, 0xA3, 0x64,
                                        0xDB, 0xDD, 0x00, 0xB8, 0xFF, 0x00, 0x00, 0x00, 0xA3, 0x78, 0xDB, 0xDD,
                                        0x00, 0xA3};
    static const BYTE grotta_nuo[26] = {0x89, 0x57, 0x10,              /* mov [edi+10h], edx  */
                                        0xD1, 0xE6,                    /* shl esi, 1          */
                                        0x8A, 0x54, 0x24, 0x5C,        /* mov dl, [esp+5Ch]   (tipo voce) */
                                        0x80, 0xFA, 0x06, 0x74, 0x05,  /* cmp dl,6 ; je +5    */
                                        0x80, 0xFA, 0x09, 0x75, 0x02,  /* cmp dl,9 ; jne +2   */
                                        0xD1, 0xE6,                    /* shl esi, 1          */
                                        0xE9, 0x26, 0x13, 0x00, 0x00}; /* jmp 0x6572E0        */
    static const BYTE salto_att[] = {0x89, 0x57, 0x10, 0xD1, 0xE6};
    static const BYTE salto_nuo[] = {0xE9, 0xC0, 0xEC, 0xFF, 0xFF};    /* jmp 0x655FA0        */
    if (scrivi(0x655FA0, "memoria texture 32 bit (codice)", grotta_att, grotta_nuo, 26))
        scrivi(0x6572DB, "memoria texture 32 bit (salto)", salto_att, salto_nuo, 5);
}

static void patch_budget(int mb) {
    /* initApp: mov eax,[esp+24h] ; test eax,eax ; je ; mov esi,eax  ->  mov esi, budget ; nop x5 */
    static const BYTE att[] = {0x8B, 0x44, 0x24, 0x24, 0x85, 0xC0, 0x74, 0x02, 0x8B, 0xF0};
    BYTE nuo[10] = {0xBE, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90};
    DWORD b = (DWORD)mb << 20;
    memcpy(nuo + 1, &b, 4);
    char nome[64];
    snprintf(nome, sizeof nome, "budget texture %d MB", mb);
    scrivi(0x816F82, nome, att, nuo, 10);
}

/* ---------------- finestra riattivata prima che esistano le texture (19/12 notte) ----------------
 * WindowProc_engine, caso WM_ACTIVATEAPP (0x812D71): quando la finestra torna attiva a tutto schermo il gioco fa
 * «restoreSurfaces» e poi «flushTextures» = cResourceMgr::disposeAll (0x65F180, __thiscall, ret 4) sull'oggetto
 * in [0x13E7838], senza controllare che esista. Durante i video iniziali e il primo menu non esiste ancora (NULL):
 * se la finestra viene attivata in quel momento (Alt+Tab, clic dopo un avvio rimasto in secondo piano) il gioco
 * legge l'indirizzo 0xC0024 e crolla (19/12 23:38: Sacred.exe+0x25F19C, 0xC0000005 dentro la procedura della
 * finestra, poi 0xC000041D). Difetto del gioco originale. La chiamata a 0x812E81 passa da flush_sicuro: senza
 * gestore non c'è nessuna texture da scartare e la chiamata si salta; altrimenti va alla funzione originale.
 */
typedef void (__attribute__((thiscall)) *DisposeAll_t)(void *mgr, int a);
static volatile LONG g_flush_saltati;

static void __attribute__((thiscall)) flush_sicuro(void *mgr, int a) {
    if (!mgr) {
        if (InterlockedIncrement(&g_flush_saltati) <= 5)
            registro("finestra riattivata prima che esista il gestore delle texture: flushTextures saltato "
                     "(il gioco originale qui crollava)");
        return;
    }
    ((DisposeAll_t)0x65F180)(mgr, a);
}

static void patch_attivazione(void) {
    /* 0x812E77: mov ecx,[0x13E7838] ; add esp,4 ; push ebx ; call 0x65F180  ->  uguale, ma call flush_sicuro */
    static const BYTE att[15] = {0x8B, 0x0D, 0x38, 0x78, 0x3E, 0x01, 0x83, 0xC4, 0x04, 0x53,
                                 0xE8, 0xFA, 0xC2, 0xE4, 0xFF};
    BYTE nuo[15];
    memcpy(nuo, att, sizeof nuo);
    LONG rel = (LONG)((DWORD)(ULONG_PTR)flush_sicuro - (DWORD)(0x812E81 + 5));
    memcpy(nuo + 11, &rel, 4);
    scrivi(0x812E77, "attivazione sicura (flushTextures senza gestore)", att, nuo, 15);
}

/* ---------------- scena sicura: Alt+Tab durante filmati e caricamenti (20/12 notte) ----------------
   dxDriver7::BeginScene (0x646E20, thiscall, bool in al) del gioco originale: se la scena non parte (superfici
   perse: gioco ridotto a icona dopo Alt+Tab o un clic su un'altra finestra) riprova all'infinito SENZA leggere
   i messaggi di Windows. Menu e mondo non la chiamano a gioco in pausa (bit 0x20000 di [0x182EE38]), ma il ciclo
   dei filmati iniziali e la schermata di caricamento si': il gioco resta appeso per sempre (blocco del 19/12 23:55).
   Qui la stessa funzione riscritta in C, con gli stessi tentativi (RestoreAllSurfaces se le superfici sono perse) e:
   - tra un tentativo e l'altro la finestra resta viva: messaggi inviati (attivazione, WM_ACTIVATEAPP), ripristino
     chiesto dalla barra delle applicazioni e, se Windows ha gia' ridato il primo piano al gioco ma la finestra e'
     ancora a icona, la riapre (mai se il primo piano e' di un altro programma: niente fuoco rubato);
   - filmato, menu e mondo (0x6A123C, 0x60E87E, 0x75719C: chiamanti che sanno saltare il fotogramma, saltando
     anche EndScene e Flip) dopo 50 ms saltano il fotogramma e tornano al loro ciclo, che legge i messaggi;
   - gli altri (schermata di caricamento, che non guarda il risultato) aspettano con la finestra viva finche' la
     scena parte, come prima ma senza appendere il gioco.
   Driver: +0xB0 finestra, +0xB4 IDirectDraw7, +0xCC IDirect3DDevice7, +0x1D4 scena aperta, +0x1D8 annidamento. */
#define ERR_SUPERFICIE_PERSA ((HRESULT)0x887601C2L)
typedef HRESULT (WINAPI *Metodo_t)(void *self);
static DWORD g_scena_persa_da;          /* GetTickCount di inizio del blocco in corso (0 = scena regolare) */
static DWORD g_scena_saltati;           /* fotogrammi saltati nel blocco in corso */
static int g_scena_righe;               /* righe scritte nel registro (al massimo 40) */

static int scena_salta_possibile(DWORD rit) {
    return rit == 0x6A123C || rit == 0x60E87E || rit == 0x75719C;
}

static void scena_tieni_viva(HWND h) {
    MSG m;
    PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);              /* elabora i messaggi inviati (attivazione) */
    if (!h || !IsWindow(h)) return;
    if (PeekMessageA(&m, h, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_NOREMOVE)) {
        UINT c = (UINT)(m.wParam & 0xFFF0);
        if (c == SC_RESTORE || c == SC_MAXIMIZE) {            /* clic sulla barra delle applicazioni */
            PeekMessageA(&m, h, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_REMOVE);
            DispatchMessageA(&m);
        }
    }
    if (IsIconic(h)) {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) ShowWindow(h, SW_RESTORE);
    }
}

static BYTE __attribute__((thiscall)) scena_sicura(BYTE *drv) {
    DWORD rit = (DWORD)(ULONG_PTR)__builtin_return_address(0);
    DWORD *conta = (DWORD *)(drv + 0x1D8);
    if (*conta) {                                           /* scena gia' aperta: come il gioco (0x646E84) */
        ++*conta;
        return 1;
    }
    void *dev = *(void **)(drv + 0xCC), *dd = *(void **)(drv + 0xB4);
    Metodo_t inizia = (*(Metodo_t **)dev)[5];               /* IDirect3DDevice7::BeginScene */
    HRESULT hr = inizia(dev);
    if (hr < 0) {
        HWND h = *(HWND *)(drv + 0xB0);
        int salta = scena_salta_possibile(rit);
        DWORD t0 = GetTickCount(), giri = 0;
        if (!g_scena_persa_da) {
            g_scena_persa_da = t0 ? t0 : 1;
            g_scena_saltati = 0;
            if (g_scena_righe++ < 40)
                registro("scena non avviata (errore %08lX, chiamante %08lX): %s", (unsigned long)hr,
                         (unsigned long)rit, salta ? "salto i fotogrammi, la finestra resta viva"
                                                   : "aspetto con la finestra viva");
        }
        while (hr < 0) {
            if (hr == ERR_SUPERFICIE_PERSA && dd) (*(Metodo_t **)dd)[25](dd);   /* RestoreAllSurfaces */
            hr = inizia(dev);
            if (hr >= 0) break;
            scena_tieni_viva(h);
            if (salta && GetTickCount() - t0 >= 50) {
                g_scena_saltati++;
                return 0;
            }
            Sleep(++giri < 5 ? 1 : 15);
        }
    }
    if (g_scena_persa_da) {
        LONG ms = (LONG)(GetTickCount() - g_scena_persa_da);
        if (g_scena_righe++ < 40)
            registro("scena ripresa dopo %ld ms (fotogrammi saltati %lu)", ms < 0 ? 0L : ms,
                     (unsigned long)g_scena_saltati);
        g_scena_persa_da = 0;
    }
    *(BYTE *)(drv + 0x1D4) = 1;
    ++*conta;
    return 1;
}

static void patch_scena(void) {
    static const BYTE att[13] = {0x56, 0x8B, 0xF1, 0x8B, 0x86, 0xD8, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x75, 0x57};
    BYTE nuo[13];
    memcpy(nuo, att, sizeof nuo);
    LONG rel = (LONG)((DWORD)(ULONG_PTR)scena_sicura - (DWORD)(0x646E20 + 5));
    nuo[0] = 0xE9;
    memcpy(nuo + 1, &rel, 4);
    scrivi(0x646E20, "scena sicura (Alt+Tab durante filmati e caricamenti)", att, nuo, 13);
}

/* ---------------- FPS: Flip / Blt verso la superficie primaria ---------------- */

typedef HRESULT (WINAPI *CreaSup_t)(void *, void *, void **, void *);
typedef HRESULT (WINAPI *Flip_t)(void *, void *, DWORD);
typedef HRESULT (WINAPI *Blt_t)(void *, void *, void *, void *, DWORD, void *);
static CreaSup_t o_crea;
static Flip_t o_flip;
static Blt_t o_blt;
static void *g_primaria;
static volatile LONG g_flip, g_blt_primaria;
static LARGE_INTEGER g_freq, g_ultimo;
static volatile LONG g_peggiore_us;        /* fotogramma più lento nella finestra di 5 s (microsecondi) */

static void *metti_in_vtable(void *ogg, int indice, void *nuova) {
    void **vt = *(void ***)ogg;
    void *vecchia = vt[indice];
    if (vecchia == nuova) return NULL;
    DWORD vp;
    VirtualProtect(&vt[indice], sizeof(void *), PAGE_READWRITE, &vp);
    vt[indice] = nuova;
    VirtualProtect(&vt[indice], sizeof(void *), vp, &vp);
    return vecchia;
}

static void fotogramma(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    if (g_ultimo.QuadPart) {
        LONG us = (LONG)((t.QuadPart - g_ultimo.QuadPart) * 1000000 / g_freq.QuadPart);
        if (us > g_peggiore_us) g_peggiore_us = us;
    }
    g_ultimo = t;
}

static HRESULT WINAPI mio_flip(void *s, void *t, DWORD f) {
    InterlockedIncrement(&g_flip);
    fotogramma();
    return o_flip(s, t, f);
}

static HRESULT WINAPI mio_blt(void *s, void *r1, void *src, void *r2, DWORD f, void *fx) {
    if (s == g_primaria) {
        InterlockedIncrement(&g_blt_primaria);
        if (!g_flip) fotogramma();          /* senza Flip la presentazione è il Blt sulla primaria */
    }
    return o_blt(s, r1, src, r2, f, fx);
}

/* ---------------- fuoco alla finestra all'avvio ----------------
   Se il gioco parte mentre un'altra finestra ha il fuoco (avvio da script, chat aperta), il video iniziale
   si pianta. Alla SetCooperativeLevel e alla creazione della superficie primaria la DLL porta la finestra
   in primo piano (collegando per un attimo l'input al thread della finestra che ha il fuoco). */
typedef HRESULT (WINAPI *CoopLevel_t)(void *, HWND, DWORD);
static CoopLevel_t o_coop;
static HWND g_finestra;
static int g_fuoco = -1;

static void prendi_fuoco(const char *quando) {
    if (g_fuoco < 0) g_fuoco = ini("fuoco_all_avvio", 1);
    if (!g_fuoco || !g_finestra || !IsWindow(g_finestra)) return;
    HWND fg = GetForegroundWindow();
    if (fg == g_finestra) {
        registro("fuoco (%s): la finestra del gioco lo ha già", quando);
        return;
    }
    DWORD io = GetCurrentThreadId(), lui = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    if (lui && lui != io) AttachThreadInput(io, lui, TRUE);
    if (IsIconic(g_finestra)) ShowWindow(g_finestra, SW_RESTORE);
    BringWindowToTop(g_finestra);
    SetForegroundWindow(g_finestra);
    SetActiveWindow(g_finestra);
    SetFocus(g_finestra);
    if (lui && lui != io) AttachThreadInput(io, lui, FALSE);
    registro("fuoco (%s): %s", quando, GetForegroundWindow() == g_finestra ? "preso" : "NON preso");
}

static HRESULT WINAPI mio_coop(void *dd, HWND h, DWORD flags) {
    HRESULT r = o_coop(dd, h, flags);
    if (h && IsWindow(h)) {
        g_finestra = h;
        prendi_fuoco("SetCooperativeLevel");
    }
    return r;
}

static HRESULT WINAPI mia_crea_superficie(void *dd, void *desc, void **sup, void *u) {
    HRESULT r = o_crea(dd, desc, sup, u);
    if (r == 0 && sup && *sup && desc && (((DWORD *)desc)[26] & 0x200)) {   /* ddsCaps.dwCaps & PRIMARYSURFACE */
        g_primaria = *sup;
        if (!o_flip) o_flip = (Flip_t)metti_in_vtable(*sup, 11, (void *)mio_flip);
        if (!o_blt) o_blt = (Blt_t)metti_in_vtable(*sup, 5, (void *)mio_blt);
        registro("superficie primaria creata: conteggio FPS attivo");
        prendi_fuoco("superficie primaria");
    }
    return r;
}

void motore_dopo_ddraw(void *dd) {
    if (!dd) return;
    if (!o_coop) o_coop = (CoopLevel_t)metti_in_vtable(dd, 20, (void *)mio_coop);   /* SetCooperativeLevel */
    if (o_crea || !ini("prestazioni", 1)) return;
    o_crea = (CreaSup_t)metti_in_vtable(dd, 6, (void *)mia_crea_superficie);
}

/* ---------------- registro delle prestazioni ---------------- */

static DWORD leggi_dword(DWORD indirizzo) {
    DWORD v = 0;
    SIZE_T n = 0;
    ReadProcessMemory(GetCurrentProcess(), (void *)indirizzo, &v, 4, &n);
    return n == 4 ? v : 0;
}

/* memoria delle texture usata dal gioco in MB (oltre 60 = in partita) */
DWORD motore_texture_mb(void) {
    DWORD mgr = leggi_dword(0x13E7838);
    return mgr ? leggi_dword(mgr + 0xC001C) >> 20 : 0;
}

/* riepilogo per la chiusura: media e minimo dei soli intervalli «in partita» (texture caricate > 60 MB) */
static double g_somma_fps, g_min_fps = 1e9;
static int g_finestre;
static DWORD g_max_spazio, g_max_texture;

static DWORD WINAPI prestazioni(LPVOID x) {
    (void)x;
    typedef BOOL (WINAPI *GPMI_t)(HANDLE, void *, DWORD);
    GPMI_t gpmi = (GPMI_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    QueryPerformanceFrequency(&g_freq);
    DWORD t0 = GetTickCount();
    LONG f0 = 0, b0 = 0;
    extern LONG fps_fotogrammi_gioco(void);
    extern int fps_liberi_attivi(void);
    extern int motore_solo_texture(void);
    LONG g0 = fps_fotogrammi_gioco();
    for (;;) {
        Sleep(5000);
        DWORD t = GetTickCount();
        LONG f = g_flip, b = g_blt_primaria;
        LONG peggiore = InterlockedExchange(&g_peggiore_us, 0);
        double sec = (t - t0 ? t - t0 : 1) / 1000.0;
        double fps = ((f - f0) ? (f - f0) : (b - b0)) / sec;
        /* v7e: senza agganci a DirectDraw gli FPS si contano dal timer del gioco (aggiornamenti in [timer+0x30]) */
        LONG g = fps_fotogrammi_gioco();
        double fps_gioco = (g0 >= 0 && g >= g0) ? (g - g0) / sec : 0;
        g0 = g;
        if (motore_solo_texture()) fps = fps_gioco;
        double fps_min = peggiore > 0 ? 1e6 / peggiore : 0;
        LONG df = f - f0, db = b - b0;
        t0 = t;
        f0 = f;
        b0 = b;
        MEMORYSTATUSEX ms = {sizeof ms};
        GlobalMemoryStatusEx(&ms);
        DWORD spazio = (DWORD)((ms.ullTotalVirtual - ms.ullAvailVirtual) >> 20);
        if (spazio > g_max_spazio) g_max_spazio = spazio;
        DWORD pm[11] = {sizeof pm};        /* PROCESS_MEMORY_COUNTERS_EX: PrivateUsage all'indice 10 */
        DWORD privata = (gpmi && gpmi(GetCurrentProcess(), pm, sizeof pm)) ? pm[10] >> 20 : 0;
        DWORD mgr = leggi_dword(0x13E7838);
        DWORD usata = mgr ? leggi_dword(mgr + 0xC001C) >> 20 : 0, budget = mgr ? leggi_dword(mgr + 0xC0020) >> 20 : 0;
        if (usata > g_max_texture) g_max_texture = usata;
        if (usata > 60 && fps > 0) {
            g_somma_fps += fps;
            g_finestre++;
            if (fps < g_min_fps) g_min_fps = fps;
        }
        if (motore_solo_texture())       /* niente agganci a DirectDraw: FPS dal timer del gioco, memoria e texture */
            registro("FPS %.1f (timer del gioco%s) | spazio indirizzi %lu MB (max %lu di 2048) | privata %lu MB | "
                     "texture %lu / %lu MB", fps_gioco, fps_liberi_attivi() ? ", FPS liberi" : ", limite del gioco a 60",
                     spazio, g_max_spazio, privata, usata, budget);   /* formato letto da foto_esterne.py e dal pannello */
        else
            registro("FPS %.1f (fotogramma più lento %.1f ms = %.0f FPS; flip %ld, blt primaria %ld) | spazio indirizzi %lu MB "
                     "(max %lu di 2048) | privata %lu MB | texture %lu / %lu MB",
                     fps, peggiore / 1000.0, fps_min, df, db, spazio, g_max_spazio, privata, usata, budget);
    }
    return 0;
}

void motore_riepilogo(void) {
    if (g_finestre)
        registro("RIEPILOGO in partita: FPS medi %.1f, minimo su 5 s %.1f (%d finestre) | spazio indirizzi max %lu MB | "
                 "texture max %lu MB", g_somma_fps / g_finestre, g_min_fps, g_finestre, g_max_spazio, g_max_texture);
    else
        registro("RIEPILOGO: nessun intervallo in partita | spazio indirizzi max %lu MB", g_max_spazio);
}

void motore_applica_patch(void) {
    registro("Sacred.exe caricato a %p", GetModuleHandleA(NULL));
    extern int motore_solo_texture(void);
    int solo = motore_solo_texture();
    extern void panoramica_applica(void);
    if (!solo) panoramica_applica();
#ifdef CON_FOTO   /* v6: foto con aggancio a Direct3D 11, tolte nella v7 (si scontrano con l'overlay di Steam) */
    extern void foto_prepara(void);
    foto_prepara();
#endif
    if (!solo && ini("gfx32", 1)) patch_gfx32();
    if (ini("conta_32bit", 1)) patch_conta_32bit();
    if (ini("attivazione_sicura", 1)) patch_attivazione();
    if (!solo && ini("scena_sicura", 1)) patch_scena();
    int mb = ini("budget_texture_mb", 0);
    if (mb > 0) patch_budget(mb);
    if (ini("converti_4444", 0)) registro("converti_4444: non ancora disponibile, ignorato");
    /* Il limitatore del gioco (0x60A9F0) aspetta i 60 FPS con Sleep(0), ma in alcune schermate (menu) usa
       Sleep(1): con il timer di Windows a 15,6 ms il menu scende a ~37 FPS. Timer a 1 ms = attese precise. */
    if (ini("timer_1ms", 1)) {       /* v7e: anche in «solo texture» (Reforged lo chiede solo con MaxFps>0) */
        typedef UINT (WINAPI *TBP_t)(UINT);
        HMODULE w = LoadLibraryA("winmm.dll");
        TBP_t tbp = w ? (TBP_t)GetProcAddress(w, "timeBeginPeriod") : NULL;
        registro("timer di Windows a 1 ms: %s", tbp && tbp(1) == 0 ? "ok" : "NON riuscito");
    }
    extern int fps_liberi_avvia(void);
    extern const char *fps_funzioni(void);
    registro("funzioni della DLL: %s | FPS liberi %s", fps_funzioni(), ini("fps_libero", 0) ? "richiesti" : "spenti (limite del gioco a 60)");
    if (ini("fps_libero", 0)) fps_liberi_avvia();
    if (ini("prestazioni", 1)) CloseHandle(CreateThread(NULL, 0, prestazioni, NULL, 0, NULL));
}
