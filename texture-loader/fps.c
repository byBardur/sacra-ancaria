/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * fps.c - v7e (20/12/2026): FPS liberi in partita e conteggio dei fotogrammi, senza agganci.
 *
 * Limite interno dei 60 FPS. Il ciclo principale del gioco (0x60E350) chiama il limitatore 0x60A9F0 (attesa fino
 * a 1/60 s) solo se il bit 0x4000 del dword dei flag [0x182EE3C] è spento:
 *     0x60EA42  A1 3C EE 82 01   mov eax, [0x182EE3C]
 *     0x60EA47  F6 C4 40         test ah, 0x40
 *     0x60EA4A  75 25            jne 0x60EA71          (salta il limitatore)
 * Nel gioco quel bit lo accendono solo il comando FREEFPS della console (0x614977, xor) e l'opzione di avvio
 * «filter» (0x8162DC), e lo legge solo il punto qui sopra. Le funzioni di Settings.cfg (0x7EDEA0, 0x7EEE70,
 * 0x817B30) non toccano quel dword: il bit sta solo in memoria e sparisce togliendo la DLL. Il menu ha un suo
 * limitatore (0x757060), che resta a 60. L'avvio del gioco azzera il dword (0x81602F), quindi il bit si
 * controlla ogni secondo e si rimette con un OR atomico: gli altri bit del gioco non si perdono mai.
 * Il tetto vero lo mette Ancaria Reforged ([Display] MaxFps) o la sincronia verticale dello schermo.
 * v7g: con SacredBild mai (il suo limitatore aggancia 0x60A9F0 e fa [Display] FpsLimit, 0 = libero: il nostro
 * bit farebbe saltare il suo limitatore in partita).
 *
 * Fotogrammi. Il timer del gioco ([0xCD7A4C], creato a 0x6413E0) conta gli aggiornamenti in [timer+0x30]
 * (0x6415A8: inc edx): letto ogni 5 s dà gli FPS veri anche quando lo schermo lo fa un altro ddraw.dll.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

void registro(const char *fmt, ...);

/* funzioni nuove annunciate al pannello (lo legge dai byte della DLL) */
__attribute__((used)) const char g_funzioni_remaster[] = "SACRED_REMASTER_FUNZIONI:fps_libero,monitor,sacredbild";

#define FLAG_GIOCO   ((volatile LONG *)0x182EE3C)
#define BIT_FREEFPS  0x4000L
#define LIMITATORE   0x60EA42
#define TIMER_GIOCO  0xCD7A4C
static const BYTE ATTESI[] = {0xA1, 0x3C, 0xEE, 0x82, 0x01, 0xF6, 0xC4, 0x40, 0x75, 0x25};
static volatile LONG g_attivi;

static DWORD leggi(DWORD indirizzo) {
    DWORD v = 0;
    SIZE_T n = 0;
    ReadProcessMemory(GetCurrentProcess(), (void *)indirizzo, &v, 4, &n);
    return n == 4 ? v : 0;
}

static DWORD WINAPI tieni_bit(LPVOID x) {
    (void)x;
    LONG rimessi = 0;
    for (;;) {
        Sleep(1000);
        if (!(*FLAG_GIOCO & BIT_FREEFPS)) {
            InterlockedOr(FLAG_GIOCO, BIT_FREEFPS);
            if (++rimessi <= 5)
                registro("FPS liberi: bit rimesso (%ld, azzerato dall'avvio del gioco o dalla console)", rimessi);
        }
    }
    return 0;
}

/* toglie il limite interno dei 60 in partita; 0 se il codice del gioco non è quello atteso */
int fps_liberi_avvia(void) {
    {
        extern const char *cartella_dll(void);
        char sb[MAX_PATH];
        snprintf(sb, MAX_PATH, "%sSacredBild.ini", cartella_dll());
        if (GetFileAttributesA(sb) != INVALID_FILE_ATTRIBUTES) {
            registro("FPS liberi: NON attivati, c'è SacredBild: il limite in partita lo fa lui ([Display] FpsLimit, 0 = libero)");
            return 0;
        }
    }
    BYTE c[sizeof ATTESI];
    SIZE_T n = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (void *)LIMITATORE, c, sizeof c, &n) || n != sizeof c ||
        memcmp(c, ATTESI, sizeof c)) {
        registro("FPS liberi: codice del limitatore diverso dal previsto a %08X, NON attivati (il gioco resta a 60)",
                 LIMITATORE);
        return 0;
    }
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)FLAG_GIOCO, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) {
        registro("FPS liberi: flag del gioco a %08X non scrivibili, NON attivati", (DWORD)(ULONG_PTR)FLAG_GIOCO);
        return 0;
    }
    InterlockedOr(FLAG_GIOCO, BIT_FREEFPS);
    g_attivi = 1;
    HANDLE h = CreateThread(NULL, 0, tieni_bit, NULL, 0, NULL);
    if (h) CloseHandle(h);
    registro("FPS liberi: limite interno dei 60 tolto in partita (bit FREEFPS solo in memoria, mai in Settings.cfg); "
             "il tetto lo mette l'altro ddraw.dll");
    return 1;
}

int fps_liberi_attivi(void) { return g_attivi; }

/* aggiornamenti del timer del gioco dall'avvio; -1 se il timer non c'è ancora */
LONG fps_fotogrammi_gioco(void) {
    DWORD t = leggi(TIMER_GIOCO);
    if (!t) return -1;
    SIZE_T n = 0;
    DWORD v = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (void *)(ULONG_PTR)(t + 0x30), &v, 4, &n) || n != 4) return -1;
    return (LONG)v;
}

const char *fps_funzioni(void) { return g_funzioni_remaster + 25; }
