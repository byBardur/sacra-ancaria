/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * motore.c - "motore potenziato" di Sacred Gold: DLL caricata dal gioco come version.dll.
 *
 * Passo 0: inoltra tutte le funzioni alla version.dll di sistema, aggancia DirectDrawCreateEx
 * nella tabella delle importazioni di Sacred.exe (a quel punto il codice del gioco è già decifrato)
 * e scrive un registro. Non modifica nulla su disco: per toglierla basta cancellare version.dll.
 */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static HMODULE g_vero = NULL;
static FARPROC g_fn[17];
static const char *g_nomi[17] = {
    "GetFileVersionInfoA", "GetFileVersionInfoByHandle", "GetFileVersionInfoExA", "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA", "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW", "VerFindFileA", "VerFindFileW", "VerInstallFileA", "VerInstallFileW",
    "VerLanguageNameA", "VerLanguageNameW", "VerQueryValueA", "VerQueryValueW"};

static char g_cartella[MAX_PATH];
static FILE *g_log = NULL;

static char g_cartella_mod[MAX_PATH];

/* cartella del gioco (dove sta version.dll) e cartella del remaster (<gioco>\remaster\, se c'è):
   impostazioni, registro e file del remaster stanno lì, i file originali del gioco non si toccano */
const char *cartella_dll(void) { return g_cartella; }
const char *cartella_mod(void) { return g_cartella_mod; }
/* v7d (20/12): [motore] solo_texture=1 = solo pacchetti TEXZ, cartella del remaster e memoria delle texture, per
 * provare la DLL insieme a un altro ddraw.dll che fa già le sue correzioni (Ancaria Reforged): niente agganci alle
 * finestre, alla vtable di DirectDraw, al timer, al 32 bit forzato, alla scena e alla panoramica */
static int g_solo_texture;
int motore_solo_texture(void) { return g_solo_texture; }

/* v7k (28/12): GameServer.exe, il programma che il gioco avvia per ospitare una partita in rete (o che qualcuno apre a mano). Carica anche
 * lui questa DLL, e deve leggere gli stessi file del gioco: confronta i suoi con quelli di chi entra, e se sono diversi lo manda via */
static int g_server;
int motore_nel_server(void) { return g_server; }

void registro(const char *fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

/* ---------------- inoltro verso la version.dll di sistema ---------------- */

static void carica_vera(void) {
    char p[MAX_PATH];
    GetSystemDirectoryA(p, MAX_PATH);
    strcat(p, "\\version.dll");
    g_vero = LoadLibraryA(p);
    for (int i = 0; i < 17; i++) g_fn[i] = g_vero ? GetProcAddress(g_vero, g_nomi[i]) : NULL;
}

#define INOLTRA(n, idx, firma, chiamata) \
    __declspec(dllexport) BOOL WINAPI Prx_##n firma { typedef BOOL (WINAPI *T) firma; return ((T)g_fn[idx]) chiamata; }

INOLTRA(GetFileVersionInfoA, 0, (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
INOLTRA(GetFileVersionInfoByHandle, 1, (DWORD a, HANDLE b, LPVOID c, DWORD d), (a, b, c, d))
INOLTRA(GetFileVersionInfoExA, 2, (DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
INOLTRA(GetFileVersionInfoExW, 3, (DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
__declspec(dllexport) DWORD WINAPI Prx_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b) { typedef DWORD (WINAPI *T)(LPCSTR, LPDWORD); return ((T)g_fn[4])(a, b); }
__declspec(dllexport) DWORD WINAPI Prx_GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c) { typedef DWORD (WINAPI *T)(DWORD, LPCSTR, LPDWORD); return ((T)g_fn[5])(a, b, c); }
__declspec(dllexport) DWORD WINAPI Prx_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c) { typedef DWORD (WINAPI *T)(DWORD, LPCWSTR, LPDWORD); return ((T)g_fn[6])(a, b, c); }
__declspec(dllexport) DWORD WINAPI Prx_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b) { typedef DWORD (WINAPI *T)(LPCWSTR, LPDWORD); return ((T)g_fn[7])(a, b); }
INOLTRA(GetFileVersionInfoW, 8, (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
__declspec(dllexport) DWORD WINAPI Prx_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h) { typedef DWORD (WINAPI *T)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT); return ((T)g_fn[9])(a, b, c, d, e, f, g, h); }
__declspec(dllexport) DWORD WINAPI Prx_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h) { typedef DWORD (WINAPI *T)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT); return ((T)g_fn[10])(a, b, c, d, e, f, g, h); }
__declspec(dllexport) DWORD WINAPI Prx_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h) { typedef DWORD (WINAPI *T)(DWORD, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT); return ((T)g_fn[11])(a, b, c, d, e, f, g, h); }
__declspec(dllexport) DWORD WINAPI Prx_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h) { typedef DWORD (WINAPI *T)(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT); return ((T)g_fn[12])(a, b, c, d, e, f, g, h); }
__declspec(dllexport) DWORD WINAPI Prx_VerLanguageNameA(DWORD a, LPSTR b, DWORD c) { typedef DWORD (WINAPI *T)(DWORD, LPSTR, DWORD); return ((T)g_fn[13])(a, b, c); }
__declspec(dllexport) DWORD WINAPI Prx_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c) { typedef DWORD (WINAPI *T)(DWORD, LPWSTR, DWORD); return ((T)g_fn[14])(a, b, c); }
INOLTRA(VerQueryValueA, 15, (LPCVOID a, LPCSTR b, LPVOID *c, PUINT d), (a, b, c, d))
INOLTRA(VerQueryValueW, 16, (LPCVOID a, LPCWSTR b, LPVOID *c, PUINT d), (a, b, c, d))

/* ---------------- aggancio di DirectDrawCreateEx ---------------- */

typedef HRESULT (WINAPI *DDCreateEx_t)(GUID *, LPVOID *, REFIID, IUnknown *);
static DDCreateEx_t g_ddcreate = NULL;
extern void motore_applica_patch(void);   /* patch.c */
extern void motore_dopo_ddraw(void *dd);  /* patch.c */
extern void panoramica_dopo_ddraw(void *dd);  /* panoramica.c */

static const GUID IID_DD7 = {0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
/* DirectDraw "di servizio" per la DLL (per esempio per controllare l'elenco dei modi video) */
HRESULT motore_crea_ddraw(void **dd) {
    return g_ddcreate ? g_ddcreate(NULL, dd, &IID_DD7, NULL) : E_FAIL;
}

static HRESULT WINAPI aggancio_DirectDrawCreateEx(GUID *g, LPVOID *dd, REFIID iid, IUnknown *u) {
    static int fatto = 0;
    if (!fatto) {
        fatto = 1;
        registro("DirectDrawCreateEx chiamata: codice del gioco decifrato, applico le modifiche");
        motore_applica_patch();
    }
    {
        extern void monitor_controlla(void);   /* monitor.c (v7f/v7g): finestra sul monitor scelto prima di Reforged o SacredBild */
        monitor_controlla();
    }
    HRESULT r = g_ddcreate(g, dd, iid, u);
    if (r == 0 && dd && !g_solo_texture) {
        motore_dopo_ddraw(*dd);
        panoramica_dopo_ddraw(*dd);
    }
    return r;
}

static int aggancia_iat(HMODULE mod, const char *dll, const char *funz, void *nuova, void **vecchia) {
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress);
    for (; imp->Name; imp++) {
        if (_stricmp((char *)(base + imp->Name), dll)) continue;
        IMAGE_THUNK_DATA *nomi = (IMAGE_THUNK_DATA *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        for (; nomi->u1.AddressOfData; nomi++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(nomi->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *n = (IMAGE_IMPORT_BY_NAME *)(base + nomi->u1.AddressOfData);
            if (strcmp((char *)n->Name, funz)) continue;
            DWORD vecchia_prot;
            VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &vecchia_prot);
            *vecchia = (void *)iat->u1.Function;
            iat->u1.Function = (ULONG_PTR)nuova;
            VirtualProtect(&iat->u1.Function, sizeof(void *), vecchia_prot, &vecchia_prot);
            return 1;
        }
    }
    return 0;
}

int aggancia_iat_pubblico(const char *dll, const char *funz, void *nuova, void **vecchia) {
    return aggancia_iat(GetModuleHandleA(NULL), dll, funz, nuova, vecchia);
}
void traccia_installa(void);
void pacchi_installa(void);
void finestre_installa(void);

BOOL WINAPI DllMain(HINSTANCE inst, DWORD motivo, LPVOID r) {
    (void)r;
    if (motivo == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(inst, g_cartella, MAX_PATH);
        char *s = strrchr(g_cartella, '\\');
        if (s) s[1] = 0;
        char p[MAX_PATH];
        snprintf(g_cartella_mod, MAX_PATH, "%sremaster\\", g_cartella);
        DWORD at = GetFileAttributesA(g_cartella_mod);
        if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) strcpy(g_cartella_mod, g_cartella);
        char chi[MAX_PATH];
        GetModuleFileNameA(NULL, chi, MAX_PATH);
        s = strrchr(chi, '\\');
        g_server = !_stricmp(s ? s + 1 : chi, "GameServer.exe");
        snprintf(p, MAX_PATH, "%ssacred_motore%s.log", g_cartella_mod, g_server ? "_server" : "");
        g_log = fopen(p, "w");
        carica_vera();
        registro("DLL del remaster v7k (28/12/2026)%s", g_server ? ", nel server delle partite in rete" : "");
        registro("version.dll di sistema: %s", g_vero ? "caricata" : "NON TROVATA");
        {
            char ip[MAX_PATH];
            snprintf(ip, MAX_PATH, "%ssacred_motore.ini", g_cartella_mod);
            g_solo_texture = (int)GetPrivateProfileIntA("motore", "solo_texture", 0, ip);
            if (g_solo_texture)
                registro("SOLO TEXTURE: pacchetti, cartella del remaster e memoria delle texture; il resto lo fa l'altro ddraw.dll");
            extern void monitor_prepara(const char *cartella_gioco, const char *ini_mod, int solo);   /* monitor.c (v7f) */
            if (!g_server) monitor_prepara(g_cartella, ip, g_solo_texture);
        }
        int ok = aggancia_iat(GetModuleHandleA(NULL), "DDRAW.dll", "DirectDrawCreateEx",
                              (void *)aggancio_DirectDrawCreateEx, (void **)&g_ddcreate);
        registro("aggancio di DirectDrawCreateEx: %s", ok ? "ok" : "NON RIUSCITO");
#ifdef TRACCIA
        traccia_installa();
#else
        pacchi_installa();
#endif
        if (!g_solo_texture) finestre_installa();
    } else if (motivo == DLL_PROCESS_DETACH) {
        extern void motore_riepilogo(void);
        motore_riepilogo();
        registro("chiusura");
        if (g_log) fclose(g_log);
    }
    return TRUE;
}
