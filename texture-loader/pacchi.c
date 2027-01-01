/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * pacchi.c - pacchetti di texture "virtuali" a 32 bit compressi (formato TEXZ).
 *
 * Il gioco legge PAK\TEXTUREnn.PAK con fopen/fread (cioÃ¨ CreateFileA, ReadFile, SetFilePointer).
 * Se il file su disco inizia con "TEXZ", questa DLL presenta al gioco un normale pacchetto TEX v3
 * con voci di tipo 6 (A8R8G8B8, che il motore sa giÃ  caricare), ma i dati veri restano compressi
 * su disco (XPRESS Huffman, decompresso con RtlDecompressBufferEx di Windows): ogni lettura del gioco
 * viene servita decomprimendo al volo il pezzo richiesto. Dimensione del file e posizione sono virtuali.
 *
 * Formato TEXZ (little endian):
 *   "TEXZ", u32 versione (1), u32 numero segmenti, u32 dimensione virtuale
 *   segmenti: u32 inizio virtuale, u32 lunghezza virtuale, u32 tipo (0 = byte in chiaro, 1 = XPRESS),
 *             u32 posizione nel file, u32 lunghezza nel file
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "xpress.h"

void registro(const char *fmt, ...);
int aggancia_iat_pubblico(const char *dll, const char *funz, void *nuova, void **vecchia);

typedef struct { DWORD vinizio, vlung, tipo, pos, lung; } Segmento;
typedef struct {
    HANDLE h;
    DWORD vdim, vpos, nseg;
    Segmento *seg;
    int cache_seg;          /* segmento compresso decompresso nella cache */
    BYTE *cache;
    DWORD cache_cap;
    BYTE *tmp;
    DWORD tmp_cap;
} Virtuale;

#define MAXV 16
static Virtuale g_v[MAXV];
static CRITICAL_SECTION g_cs;

/* Registro delle texture lette (traccia_texture=1 in sacred_motore.ini, spento di norma): una riga per ogni
   lettura dai pacchetti di texture (texture.pak e TEXTUREnn.PAK, anche TEXZ): ms dall'avvio di Windows, file,
   posizione, byte e nome della voce quando la lettura parte dall'intestazione di 80 byte di un blocco.
   Serve a sapere quali texture carica il gioco in un punto della mappa; il gioco legge esattamente come prima. */
typedef struct { HANDLE h; char nome[16]; } Tracciato;
#define MAXT 24
static Tracciato g_tr[MAXT];
static FILE *g_traccia;
static DWORD g_traccia_scritto;

static const char *tracciato(HANDLE h) {
    if (!g_traccia || h == INVALID_HANDLE_VALUE || !h) return NULL;
    for (int i = 0; i < MAXT; i++) if (g_tr[i].h == h) return g_tr[i].nome;
    return NULL;
}

/* chiamata dentro g_cs */
static void traccia(const char *file, DWORD pos, DWORD n, const BYTE *buf, DWORD letti) {
    char nome[33] = "";
    if (letti >= 80) {
        int k = 0;
        while (k < 32 && buf[k] >= 33 && buf[k] <= 126) k++;
        if (k >= 3 && k < 32 && buf[k] == 0) { memcpy(nome, buf, k); nome[k] = 0; }
    }
    DWORD t = GetTickCount();
    fprintf(g_traccia, "%lu %s %lu %lu %s\n", t, file, pos, n, nome);
    if (t - g_traccia_scritto > 1000) { fflush(g_traccia); g_traccia_scritto = t; }
}

typedef HANDLE (WINAPI *CFA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *RF_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef DWORD (WINAPI *SFP_t)(HANDLE, LONG, PLONG, DWORD);
typedef DWORD (WINAPI *GFS_t)(HANDLE, LPDWORD);
typedef BOOL (WINAPI *CH_t)(HANDLE);
typedef LONG (WINAPI *RDBX_t)(USHORT, PUCHAR, ULONG, PUCHAR, ULONG, PULONG, PVOID);
typedef LONG (WINAPI *RGWS_t)(USHORT, PULONG, PULONG);
static CFA_t o_cfa;
static RF_t o_rf;
static SFP_t o_sfp;
static GFS_t o_gfs;
static CH_t o_ch;
static RDBX_t RtlDecompressBufferEx;      /* NULL dove ntdll non ce l'ha (Wine, Proton): allora c'e' xpress.h */
static PVOID g_spazio;      /* area di lavoro per XPRESS Huffman */

/* un pezzo compresso: con Windows, e se non c'e' o non sa farlo con xpress.h */
static BOOL apri_pezzo(BYTE *out, ULONG cap, BYTE *in, ULONG n)
{
    ULONG fatti = 0;
    if (RtlDecompressBufferEx && RtlDecompressBufferEx(4 /* COMPRESSION_FORMAT_XPRESS_HUFF */, out, cap, in, n, &fatti, g_spazio) == 0 &&
        fatti == cap) return TRUE;
    fatti = 0;
    return xpress_apri(4, out, cap, in, n, &fatti, NULL) == 0 && fatti == cap;
}

static Virtuale *trova(HANDLE h) {
    if (h == INVALID_HANDLE_VALUE || !h) return NULL;
    for (int i = 0; i < MAXV; i++) if (g_v[i].h == h) return &g_v[i];
    return NULL;
}

static BOOL leggi_vero(HANDLE h, DWORD pos, void *buf, DWORD n) {
    DWORD letti = 0;
    o_sfp(h, (LONG)pos, NULL, FILE_BEGIN);
    return o_rf(h, buf, n, &letti, NULL) && letti == n;
}

/* Reindirizzamento: se esiste <gioco>\remaster\<percorso relativo>, il gioco apre quello. L'indice delle
   texture (PAK\Texture.TMP) va sempre nella cartella del remaster, così quello originale resta intatto.
   Senza version.dll il gioco vede solo i suoi file: per togliere il remaster basta cancellare la DLL. */
const char *cartella_dll(void);
const char *cartella_mod(void);
const char *modo_file(const char *rel, char *buf);     /* modi.c (v7h): i file della modalità scelta vengono prima */
void modo_prepara(void);
const char *mod_file(const char *rel, char *buf);      /* modi.c (v7i): poi quelli delle mod accese */
int mod_prepara(void);
const char *sotto_file(const char *rel, char *buf);    /* modi.c (v7j): poi quelli della modalità di sotto */
const char *nascosto(const char *rel, char *buf);      /* modi.c (v7j): nelle modalità senza mod, quello che qualcuno ha aggiunto in Pak\ */
const char *fila_file(const char *rel, char *buf);     /* modi.c (v7i): i pacchetti di immagini aggiunti, in fila */
void fila_prepara(void);
static int g_reindirizza;

static const char *reindirizza(const char *nome, char *buf) {
    if (!g_reindirizza || !nome) return nome;
    char pieno[MAX_PATH];
    DWORD n = GetFullPathNameA(nome, MAX_PATH, pieno, NULL);
    if (!n || n >= MAX_PATH) return nome;
    const char *gioco = cartella_dll();
    size_t lg = strlen(gioco);
    if (_strnicmp(pieno, gioco, lg)) return nome;
    const char *rel = pieno + lg;
    if (!_strnicmp(rel, "remaster\\", 9)) return nome;
    if (fila_file(rel, buf) || modo_file(rel, buf) || mod_file(rel, buf) || sotto_file(rel, buf)) return buf;
    if (snprintf(buf, MAX_PATH, "%s%s", cartella_mod(), rel) >= MAX_PATH) return nome;
    DWORD at = GetFileAttributesA(buf);
    if (at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY)) return buf;
    if (!_stricmp(rel, "Pak\\Texture.TMP")) return buf;
    return nascosto(rel, buf) ? buf : nome;
}

/* per il motore (texture_stream.cpp): quale file apre il gioco con questo nome; buf: MAX_PATH byte */
__declspec(dllexport) const char *WINAPI Prx_AncariaPath(const char *nome, char *buf) { return reindirizza(nome, buf); }

/* la musica: il gioco dà il nome a mss32.dll, che apre il file da sé (v7i, solo con qualche mod accesa) */
typedef void *(WINAPI *Musica_t)(void *, const char *, LONG);
static Musica_t o_musica;
static void *WINAPI v_musica(void *uscita, const char *nome, LONG memoria) { char b[MAX_PATH]; return o_musica(uscita, reindirizza(nome, b), memoria); }

static HANDLE WINAPI v_CreateFileA(LPCSTR nome_gioco, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t) {
    char buf[MAX_PATH];
    LPCSTR nome = reindirizza(nome_gioco, buf);
    if (nome != nome_gioco) {
        static int volte = 0;
        if (volte++ < 64) registro("apro %s al posto di %s", nome, nome_gioco);
    }
    HANDLE h = o_cfa(nome, a, s, sa, c, f, t);
    if (h == INVALID_HANDLE_VALUE || !nome) return h;
    const char *b = strrchr(nome, '\\');
    b = b ? b + 1 : nome;
    if (g_traccia && (!_stricmp(b, "texture.pak") || (!_strnicmp(b, "TEXTURE", 7) && strlen(b) == 13 &&
                                                      !_stricmp(b + 9, ".PAK")))) {
        EnterCriticalSection(&g_cs);
        for (int i = 0; i < MAXT; i++) if (!g_tr[i].h) {
            g_tr[i].h = h;
            snprintf(g_tr[i].nome, sizeof g_tr[i].nome, "%s", b);
            fprintf(g_traccia, "%lu APRO %s\n", GetTickCount(), b);
            break;
        }
        LeaveCriticalSection(&g_cs);
    }
    if (_strnicmp(b, "TEXTURE", 7) || strlen(b) != 13) return h;      /* TEXTUREnn.PAK */
    DWORD testa[4], letti = 0;
    if (!o_rf(h, testa, 16, &letti, NULL) || letti != 16 || memcmp(testa, "TEXZ", 4)) {
        o_sfp(h, 0, NULL, FILE_BEGIN);
        return h;
    }
    EnterCriticalSection(&g_cs);
    Virtuale *v = NULL;
    for (int i = 0; i < MAXV && !v; i++) if (!g_v[i].h) v = &g_v[i];
    if (v) {
        memset(v, 0, sizeof *v);
        v->nseg = testa[2];
        v->vdim = testa[3];
        v->seg = (Segmento *)malloc(v->nseg * sizeof(Segmento));
        v->cache_seg = -1;
        if (v->seg && leggi_vero(h, 16, v->seg, v->nseg * sizeof(Segmento))) {
            v->h = h;
            registro("%s: pacchetto TEXZ, %lu segmenti, %lu byte virtuali", b, v->nseg, v->vdim);
        } else {
            free(v->seg);
            registro("%s: intestazione TEXZ illeggibile", b);
        }
    }
    LeaveCriticalSection(&g_cs);
    return h;
}

/* copia n byte del flusso virtuale da 'pos' in 'out' */
static BOOL leggi_virtuale(Virtuale *v, DWORD pos, BYTE *out, DWORD n) {
    /* ricerca binaria del primo segmento che contiene pos */
    DWORD lo = 0, hi = v->nseg;
    while (lo + 1 < hi) {
        DWORD m = (lo + hi) / 2;
        if (v->seg[m].vinizio <= pos) lo = m; else hi = m;
    }
    for (DWORD i = lo; n && i < v->nseg; i++) {
        Segmento *s = &v->seg[i];
        if (pos < s->vinizio || pos >= s->vinizio + s->vlung) continue;
        DWORD off = pos - s->vinizio, k = s->vlung - off;
        if (k > n) k = n;
        if (s->tipo == 0) {
            if (!leggi_vero(v->h, s->pos + off, out, k)) return FALSE;
        } else {
            if (v->cache_seg != (int)i) {
                v->cache_seg = -1;              /* se qui sotto qualcosa va storto, quello che c'era non vale piu' */
                if (v->cache_cap < s->vlung) { free(v->cache); v->cache = (BYTE *)malloc(s->vlung); v->cache_cap = v->cache ? s->vlung : 0; }
                if (v->tmp_cap < s->lung) { free(v->tmp); v->tmp = (BYTE *)malloc(s->lung); v->tmp_cap = v->tmp ? s->lung : 0; }
                v->cache_seg = -1;
                if (!v->cache || !v->tmp || !leggi_vero(v->h, s->pos, v->tmp, s->lung) ||
                    !apri_pezzo(v->cache, s->vlung, v->tmp, s->lung)) {
                    registro("errore di decompressione nel segmento %lu", i);
                    return FALSE;
                }
                v->cache_seg = (int)i;
            }
            memcpy(out, v->cache + off, k);
        }
        out += k;
        pos += k;
        n -= k;
    }
    return n == 0;
}

/* v7d (20/12): la finestra resta viva anche quando il gioco legge a lungo sul thread principale (ricostruzione delle
 * cache Texture.TMP e Models.tmp al primo avvio, caricamenti lunghi): ogni 250 ms di letture la DLL guarda la coda
 * dei messaggi senza togliere nulla e senza spedire i messaggi inviati (PM_QS_POSTMESSAGE), così Windows non la
 * segna «Non risponde» (niente finestra fantasma) e il codice del gioco non viene richiamato a metà di una lettura.
 * ini [motore] letture_vive=0 (predefinito: la prova del 20/12 01:11 mostra che solo il modo 3, che spedisce i
 * messaggi inviati dentro le letture, evita «Non risponde»; troppo rischioso a metà di un caricamento) e
 * senza_fantasma=1 (predefinito: niente finestra fantasma, verificato fuori dal gioco) */
static DWORD g_filo_principale;
static int g_letture_vive = 0;
static DWORD g_ultima_pompa;
static DWORD g_pompe;

static void pompa_letture(void) {
    if (!g_letture_vive || GetCurrentThreadId() != g_filo_principale) return;
    DWORD ora = GetTickCount();
    if (ora - g_ultima_pompa < 250) return;
    g_ultima_pompa = ora;
    g_pompe++;
    if (g_letture_vive == 2) {                    /* attesa di 0 ms sulla coda: non spedisce nulla */
        MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } else if (g_letture_vive == 3) {             /* come tieni_viva di finestre.c: spedisce i messaggi inviati */
        MSG m;
        PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);
    } else {
        MSG m;
        PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_POSTMESSAGE);
    }
}

DWORD pacchi_pompe(void) { return g_pompe; }

static BOOL WINAPI v_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD letti, LPOVERLAPPED o) {
    pompa_letture();
    Virtuale *v = trova(h);
    if (!v) {
        const char *tn = o ? NULL : tracciato(h);
        if (!tn) return o_rf(h, buf, n, letti, o);
        DWORD pos = o_sfp(h, 0, NULL, FILE_CURRENT), fatti = 0;
        BOOL r = o_rf(h, buf, n, &fatti, o);
        if (letti) *letti = fatti;
        if (r && pos != INVALID_SET_FILE_POINTER) {
            EnterCriticalSection(&g_cs);
            if (g_traccia) traccia(tn, pos, n, (const BYTE *)buf, fatti);
            LeaveCriticalSection(&g_cs);
        }
        return r;
    }
    EnterCriticalSection(&g_cs);
    DWORD k = (v->vpos >= v->vdim) ? 0 : ((n < v->vdim - v->vpos) ? n : v->vdim - v->vpos);
    DWORD pos0 = v->vpos;
    BOOL ok = k ? leggi_virtuale(v, v->vpos, (BYTE *)buf, k) : TRUE;
    if (ok && k && g_traccia) {
        const char *tn = tracciato(h);
        traccia(tn ? tn : "TEXZ", pos0, k, (const BYTE *)buf, k);
    }
    if (ok) v->vpos += k;
    if (letti) *letti = ok ? k : 0;
    LeaveCriticalSection(&g_cs);
    return ok;
}

static DWORD WINAPI v_SetFilePointer(HANDLE h, LONG d, PLONG alto, DWORD modo) {
    Virtuale *v = trova(h);
    if (!v) return o_sfp(h, d, alto, modo);
    LONGLONG base = modo == FILE_BEGIN ? 0 : modo == FILE_CURRENT ? (LONGLONG)v->vpos : (LONGLONG)v->vdim;
    /* parte alta NULL: con FILE_BEGIN la distanza è una posizione senza segno (il CRT del gioco passa un long) */
    LONGLONG dist = alto ? (((LONGLONG)*alto) << 32) | (DWORD)d : (modo == FILE_BEGIN ? (LONGLONG)(DWORD)d : (LONGLONG)d);
    LONGLONG p = base + dist;
    if (p < 0) { SetLastError(ERROR_NEGATIVE_SEEK); return INVALID_SET_FILE_POINTER; }
    v->vpos = (DWORD)p;
    if (alto) *alto = 0;
    return v->vpos;
}

static DWORD WINAPI v_GetFileSize(HANDLE h, LPDWORD alto) {
    Virtuale *v = trova(h);
    if (!v) return o_gfs(h, alto);
    if (alto) *alto = 0;
    return v->vdim;
}

static BOOL WINAPI v_CloseHandle(HANDLE h) {
    EnterCriticalSection(&g_cs);
    Virtuale *v = trova(h);
    if (v) {
        free(v->seg); free(v->cache); free(v->tmp);
        memset(v, 0, sizeof *v);
    }
    if (g_traccia && h && h != INVALID_HANDLE_VALUE) {
        for (int i = 0; i < MAXT; i++) if (g_tr[i].h == h) {
            fprintf(g_traccia, "%lu CHIUDO %s\n", GetTickCount(), g_tr[i].nome);
            fflush(g_traccia);
            g_tr[i].h = NULL;
        }
    }
    LeaveCriticalSection(&g_cs);
    return o_ch(h);
}

void pacchi_installa(void) {
    InitializeCriticalSection(&g_cs);
    g_filo_principale = GetCurrentThreadId();
    g_reindirizza = strcmp(cartella_mod(), cartella_dll()) != 0;
    {
        char ip[MAX_PATH], tp[MAX_PATH];
        snprintf(ip, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
        g_letture_vive = (int)GetPrivateProfileIntA("motore", "letture_vive", 0, ip);
        /* v7d: niente finestra fantasma di Windows per Sacred (se il gioco resta occupato oltre 5 s, Windows la metteva
         * al posto della finestra vera e si prendeva il primo piano). Vale solo per questo processo. */
        extern int motore_solo_texture(void);
        if (!motore_solo_texture() && GetPrivateProfileIntA("motore", "senza_fantasma", 1, ip)) {
            DisableProcessWindowsGhosting();
            registro("finestra fantasma di Windows: disattivata per questo processo");
        }
        if (GetPrivateProfileIntA("motore", "traccia_texture", 0, ip)) {
            snprintf(tp, MAX_PATH, "%sletture_texture.log", cartella_mod());
            g_traccia = fopen(tp, "a");
            if (g_traccia) {
                SYSTEMTIME st;
                GetLocalTime(&st);
                setvbuf(g_traccia, NULL, _IOFBF, 1 << 16);
                fprintf(g_traccia, "# avvio %lu = %04d-%02d-%02d %02d:%02d:%02d.%03d\n", GetTickCount(), st.wYear, st.wMonth,
                        st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
                fflush(g_traccia);
            }
            registro("traccia delle texture lette: %s", g_traccia ? tp : "NON APERTA");
        }
    }
    registro("cartella del remaster: %s", g_reindirizza ? cartella_mod() : "assente (nessun reindirizzamento)");
    if (g_reindirizza) {
        modo_prepara();
        if (mod_prepara()) registro("musica delle mod: aggancio %s", aggancia_iat_pubblico("mss32.dll", "_AIL_open_stream@12", (void *)v_musica, (void **)&o_musica) ? "ok" : "NON RIUSCITO");
        fila_prepara();
    }
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    /* ANCARIA_XPRESS=1: come dove la funzione di Windows manca, per provarlo qui */
    RtlDecompressBufferEx = GetEnvironmentVariableA("ANCARIA_XPRESS", NULL, 0) ? NULL : (RDBX_t)GetProcAddress(nt, "RtlDecompressBufferEx");
    RGWS_t RtlGetCompressionWorkSpaceSize = (RGWS_t)GetProcAddress(nt, "RtlGetCompressionWorkSpaceSize");
    ULONG ws = 0, fs = 0;
    if (RtlGetCompressionWorkSpaceSize) RtlGetCompressionWorkSpaceSize(4, &ws, &fs);
    g_spazio = malloc(ws ? ws : 65536);
    int ok = aggancia_iat_pubblico("KERNEL32.dll", "CreateFileA", (void *)v_CreateFileA, (void **)&o_cfa) &
             aggancia_iat_pubblico("KERNEL32.dll", "ReadFile", (void *)v_ReadFile, (void **)&o_rf) &
             aggancia_iat_pubblico("KERNEL32.dll", "SetFilePointer", (void *)v_SetFilePointer, (void **)&o_sfp) &
             aggancia_iat_pubblico("KERNEL32.dll", "GetFileSize", (void *)v_GetFileSize, (void **)&o_gfs) &
             aggancia_iat_pubblico("KERNEL32.dll", "CloseHandle", (void *)v_CloseHandle, (void **)&o_ch);
    registro("pacchetti TEXZ: agganci %s, decompressore %s; finestra viva durante le letture: %s", ok ? "ok" : "INCOMPLETI",
             RtlDecompressBufferEx ? "di Windows" : "nostro", g_letture_vive ? "si'" : "no");
}
