/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/*
 * modi.c - le modalità del gioco (v7h, 24/12/2026).
 *
 * [motore] modalita=NOME in sacred_motore.ini accende la modalità della cartella remaster\NOME\ (oggi nuova_ancaria):
 *   - ogni file del gioco che esiste in remaster\NOME\<percorso> si apre al posto di quello di remaster\ o del gioco;
 *   - Pak\Texture.TMP e Pak\Models.tmp, gli indici che il gioco si rifà da solo quando cambiano i pacchetti, stanno
 *     sempre lì: cambiare modalità non li fa ricostruire ogni volta, e quelli dell'altra modalità restano buoni;
 *   - la cartella save\ del gioco diventa remaster\NOME\save\: le partite delle due modalità sono separate, e quelle
 *     di sempre (save\) non vengono né lette né scritte.
 * Senza la chiave, o se la cartella manca, il gioco resta com'era (Vanilla) e nessun percorso cambia.
 * Sacred.exe per i file usa solo KERNEL32 (il suo CRT è dentro l'exe) e non importa MoveFile: con CreateFileA, che sta
 * in pacchi.c, le sette funzioni qui sotto sono tutte quelle che prendono un percorso. Se una sola non si aggancia la
 * modalità non parte: meglio Vanilla che una partita salvata nella cartella sbagliata.
 *
 * Le mod degli altri (v7i, 24/12/2026): mod=NOME|NOME sono quelle accese dal launcher, ognuna nella sua cartella
 * remaster\mod\NOME\: un file del gioco che esiste lì si apre al posto dell'originale. Prima viene la modalità, poi le
 * mod nell'ordine scritto, poi remaster\. Le mod che aggiungono file nuovi non passano di qui: stanno al loro posto.
 *
 * I pacchetti di immagini aggiunti (TEXTURE04-15.PAK, v7i): il numero scritto sul disco qui non conta, il gioco li riceve in fila, così
 * due con lo stesso numero ci stanno tutti e due. Prima quelli degli altri, per numero; poi, nell'ordine scritto in
 * pacchetti=texture05.pak|texture04.pak, quelli che il launcher ha acceso: di due immagini con lo stesso nome vale l'ultima. In fondo i
 * nostri, così i numeri delle immagini degli altri restano quelli che avrebbero senza di noi (tiles.pak e mixed.pak di una mod possono
 * contarci); che la skin di una mod vinca sulle nostre lo fa il motore, texture_loader.cpp, giveWay.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

void registro(const char *fmt, ...);
int aggancia_iat_pubblico(const char *dll, const char *funz, void *nuova, void **vecchia);
const char *cartella_dll(void);
const char *cartella_mod(void);

static char g_modo[MAX_PATH];          /* <gioco>\remaster\NOME\ ; "" = Vanilla */

static char g_mod[16][MAX_PATH];       /* <gioco>\remaster\mod\NOME\ */
static int g_nmod;

static int delle_partite(const char *rel) {
    return !_strnicmp(rel, "save", 4) && (!rel[4] || rel[4] == '\\');
}

/* rel = percorso dentro la cartella del gioco; restituisce buf se in questa modalità il file è un altro, se no NULL */
const char *modo_file(const char *rel, char *buf) {
    if (!g_modo[0] || snprintf(buf, MAX_PATH, "%s%s", g_modo, rel) >= MAX_PATH) return NULL;
    if (delle_partite(rel) || !_stricmp(rel, "Pak\\Texture.TMP") || !_stricmp(rel, "Pak\\Models.tmp")) return buf;
    DWORD at = GetFileAttributesA(buf);
    return at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY) ? buf : NULL;
}

/* restituisce buf se una mod accesa ha questo file, se no NULL. Mai le partite, né i file fuori dalle cartelle (Settings.cfg, i programmi) */
const char *mod_file(const char *rel, char *buf) {
    if (delle_partite(rel) || !strchr(rel, '\\')) return NULL;
    for (int i = 0; i < g_nmod; i++) {
        if (snprintf(buf, MAX_PATH, "%s%s", g_mod[i], rel) >= MAX_PATH) continue;
        DWORD at = GetFileAttributesA(buf);
        if (at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY)) return buf;
    }
    return NULL;
}

/* quante mod accese */
int mod_prepara(void) {
    char ini[MAX_PATH], t[1024], *resto = NULL;
    if (!strcmp(cartella_mod(), cartella_dll())) return 0;
    snprintf(ini, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    GetPrivateProfileStringA("motore", "mod", "", t, sizeof t, ini);
    for (char *n = strtok_s(t, "|", &resto); n && g_nmod < 16; n = strtok_s(NULL, "|", &resto)) {
        char *c = g_mod[g_nmod];
        DWORD at = INVALID_FILE_ATTRIBUTES;
        if (n[0] && strspn(n, "abcdefghijklmnopqrstuvwxyz0123456789_") == strlen(n) &&
            snprintf(c, MAX_PATH, "%smod\\%s\\", cartella_mod(), n) <= MAX_PATH - 80) at = GetFileAttributesA(c);
        if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) { registro("mod «%s»: non c'è, salto", n); continue; }
        g_nmod++;
        registro("mod accesa: %s", c);
    }
    registro("mod di remaster\\mod accese: %d", g_nmod);      /* il launcher cerca «remaster\mod» in questo file per sapere se le mod passano di qui */
    return g_nmod;
}

static char g_fila[12][MAX_PATH];
static int g_nfila = -1;                /* -1: ognuno col suo numero */

static int esiste(const char *f) { DWORD at = GetFileAttributesA(f); return at != INVALID_FILE_ATTRIBUTES && !(at & FILE_ATTRIBUTE_DIRECTORY); }

/* se rel è uno dei pacchetti aggiunti, buf con quello che sta in quel posto della fila (oltre la fine: un file che non c'è); se no NULL */
const char *fila_file(const char *rel, char *buf) {
    if (g_nfila < 0 || _strnicmp(rel, "Pak\\TEXTURE", 11) || strlen(rel) != 17 || _stricmp(rel + 13, ".PAK") || strspn(rel + 11, "0123456789") != 2) return NULL;
    int n = (rel[11] - '0') * 10 + rel[12] - '0' - 4;
    if (n < 0 || n > 11) return NULL;
    snprintf(buf, MAX_PATH, "%s%s", n < g_nfila ? g_fila[n] : cartella_mod(), n < g_nfila ? "" : "Pak\\nessuno.pak");
    return buf;
}

/* L'indice delle immagini (Texture.TMP) dice in quale posto della fila sta ognuna, ma il gioco lo rifà solo quando cambia la somma
 * delle misure dei pacchetti. Qui accanto resta scritto da quale fila è nato: se la fila è un'altra si butta, e il gioco lo rifà. */
static void indice_controlla(void) {
    static char ora[12 * (MAX_PATH + 48)], prima[sizeof ora];
    char tmp[MAX_PATH], lista[MAX_PATH];
    if (!modo_file("Pak\\Texture.TMP", tmp) && snprintf(tmp, MAX_PATH, "%sPak\\Texture.TMP", cartella_mod()) >= MAX_PATH) return;
    int k = 0;
    for (int i = 0; i < g_nfila; i++) {
        WIN32_FILE_ATTRIBUTE_DATA d = {0};
        GetFileAttributesExA(g_fila[i], GetFileExInfoStandard, &d);
        k += snprintf(ora + k, sizeof ora - k, "%s %lu %08lx%08lx\r\n", g_fila[i], d.nFileSizeLow, d.ftLastWriteTime.dwHighDateTime, d.ftLastWriteTime.dwLowDateTime);
    }
    strcpy(lista, tmp);
    strcpy(strrchr(lista, '.'), ".lst");
    FILE *f = fopen(lista, "rb");
    size_t letti = f ? fread(prima, 1, sizeof prima, f) : 0;
    if (f) fclose(f);
    if (f && letti == (size_t)k && !memcmp(ora, prima, k)) return;
    int via = !esiste(tmp) || DeleteFileA(tmp);
    if (via && (f = fopen(lista, "wb"))) { fwrite(ora, 1, k, f); fclose(f); }
    registro("pacchetti di immagini cambiati: %s", via ? "il gioco rifà l'indice" : "l'indice vecchio non si lascia togliere");
}

/* il pacchetto TEXTUREn.PAK nostro, o degli altri; 0: non c'è */
static int pacchetto(int n, int nostri, char *b) {
    char rel[24];
    snprintf(rel, sizeof rel, "Pak\\TEXTURE%02d.PAK", n);
    return (nostri ? modo_file(rel, b) : mod_file(rel, b)) || (snprintf(b, MAX_PATH, "%s%s", nostri ? cartella_mod() : cartella_dll(), rel) < MAX_PATH && esiste(b));
}

void fila_prepara(void) {
    char ini[MAX_PATH], t[256], b[MAX_PATH], *resto = NULL;
    int ultimi[12], loro[12], nu = 0, dopo = 0, nl = 0, nostri = 0, fuori;
    snprintf(ini, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    GetPrivateProfileStringA("motore", "pacchetti", "", t, sizeof t, ini);
    for (char *p = strtok_s(t, "|", &resto); p && nu < 12; p = strtok_s(NULL, "|", &resto)) {
        int n = !_strnicmp(p, "texture", 7) && strspn(p + 7, "0123456789") == 2 && !_stricmp(p + 9, ".pak") ? (p[7] - '0') * 10 + p[8] - '0' : 0;
        if (n < 4 || n > 15 || dopo >> n & 1) continue;
        dopo |= 1 << n;
        ultimi[nu++] = n;
    }
    for (int n = 4; n < 16; n++) if (!(dopo >> n & 1) && pacchetto(n, 0, b)) loro[nl++] = n;
    for (int i = 0; i < nu; i++) if (pacchetto(ultimi[i], 0, b)) loro[nl++] = ultimi[i];
    for (int n = 4; n < 16; n++) nostri += pacchetto(n, 1, b);
    fuori = nl + nostri - 12;                                  /* i posti sono dodici: restano fuori i primi della fila, che valgono meno */
    g_nfila = 0;
    for (int i = 0; i < nl; i++) {
        pacchetto(loro[i], 0, b);
        if (i < fuori) { registro("pacchetti di immagini: più di 12, resta fuori %s", b); continue; }
        strcpy(g_fila[g_nfila++], b);
        registro("pacchetto di immagini %d: %s (di una mod: vince sulle nostre)", g_nfila, b);
    }
    for (int n = 4; n < 16 && g_nfila < 12; n++) if (pacchetto(n, 1, b)) {
        strcpy(g_fila[g_nfila++], b);
        registro("pacchetto di immagini %d: %s", g_nfila, b);
    }
    indice_controlla();
}

/* per le funzioni qui sotto conta solo la cartella delle partite: tutto il resto passa com'è */
static const char *partita(const char *nome, char *buf) {
    char pieno[MAX_PATH];
    if (!g_modo[0] || !nome) return nome;
    DWORD n = GetFullPathNameA(nome, MAX_PATH, pieno, NULL);
    size_t lg = strlen(cartella_dll());
    if (!n || n >= MAX_PATH || _strnicmp(pieno, cartella_dll(), lg) || !delle_partite(pieno + lg)) return nome;
    return modo_file(pieno + lg, buf) ? buf : nome;
}

static HANDLE (WINAPI *o_trova)(LPCSTR, LPWIN32_FIND_DATAA);
static BOOL (WINAPI *o_cancella)(LPCSTR);
static BOOL (WINAPI *o_copia)(LPCSTR, LPCSTR, BOOL);
static DWORD (WINAPI *o_segni)(LPCSTR);
static BOOL (WINAPI *o_segni_ex)(LPCSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
static BOOL (WINAPI *o_metti_segni)(LPCSTR, DWORD);
static BOOL (WINAPI *o_cartella)(LPCSTR, LPSECURITY_ATTRIBUTES);

static HANDLE WINAPI m_trova(LPCSTR n, LPWIN32_FIND_DATAA d) { char b[MAX_PATH]; return o_trova(partita(n, b), d); }
static BOOL WINAPI m_cancella(LPCSTR n) { char b[MAX_PATH]; return o_cancella(partita(n, b)); }
static BOOL WINAPI m_copia(LPCSTR da, LPCSTR a, BOOL c) { char b[MAX_PATH], d[MAX_PATH]; return o_copia(partita(da, b), partita(a, d), c); }
static DWORD WINAPI m_segni(LPCSTR n) { char b[MAX_PATH]; return o_segni(partita(n, b)); }
static BOOL WINAPI m_segni_ex(LPCSTR n, GET_FILEEX_INFO_LEVELS l, LPVOID i) { char b[MAX_PATH]; return o_segni_ex(partita(n, b), l, i); }
static BOOL WINAPI m_metti_segni(LPCSTR n, DWORD s) { char b[MAX_PATH]; return o_metti_segni(partita(n, b), s); }
static BOOL WINAPI m_cartella(LPCSTR n, LPSECURITY_ATTRIBUTES s) { char b[MAX_PATH]; return o_cartella(partita(n, b), s); }

void modo_prepara(void) {
    char ini[MAX_PATH], nome[32], c[MAX_PATH];
    snprintf(ini, MAX_PATH, "%ssacred_motore.ini", cartella_mod());
    GetPrivateProfileStringA("motore", "modalita", "", nome, sizeof nome, ini);
    if (!nome[0] || !_stricmp(nome, "vanilla")) { registro("modalità: Vanilla"); return; }
    if (strspn(nome, "abcdefghijklmnopqrstuvwxyz0123456789_") != strlen(nome) || !strcmp(cartella_mod(), cartella_dll())) {
        registro("modalità «%s»: non valida, resto in Vanilla", nome);
        return;
    }
    /* il nome più lungo che il gioco usa lì dentro è scripts\us\global.res: con meno spazio di così si resta in Vanilla */
    if (snprintf(c, MAX_PATH, "%s%s\\", cartella_mod(), nome) > MAX_PATH - 40) {
        registro("modalità «%s»: percorso troppo lungo, resto in Vanilla", nome);
        return;
    }
    DWORD at = GetFileAttributesA(c);
    if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) {
        registro("modalità «%s»: manca la cartella %s, resto in Vanilla", nome, c);
        return;
    }
    static const char *const K = "KERNEL32.dll";
    int ok = aggancia_iat_pubblico(K, "FindFirstFileA", (void *)m_trova, (void **)&o_trova) &
             aggancia_iat_pubblico(K, "DeleteFileA", (void *)m_cancella, (void **)&o_cancella) &
             aggancia_iat_pubblico(K, "CopyFileA", (void *)m_copia, (void **)&o_copia) &
             aggancia_iat_pubblico(K, "GetFileAttributesA", (void *)m_segni, (void **)&o_segni) &
             aggancia_iat_pubblico(K, "GetFileAttributesExA", (void *)m_segni_ex, (void **)&o_segni_ex) &
             aggancia_iat_pubblico(K, "SetFileAttributesA", (void *)m_metti_segni, (void **)&o_metti_segni) &
             aggancia_iat_pubblico(K, "CreateDirectoryA", (void *)m_cartella, (void **)&o_cartella);
    if (!ok) {
        registro("modalità «%s»: agganci incompleti, resto in Vanilla", nome);
        return;
    }
    snprintf(ini, MAX_PATH, "%ssave", c);
    CreateDirectoryA(ini, NULL);
    snprintf(ini, MAX_PATH, "%sPak", c);
    CreateDirectoryA(ini, NULL);
    strcpy(g_modo, c);
    registro("modalità: %s (partite in %ssave\\)", nome, g_modo);
}
