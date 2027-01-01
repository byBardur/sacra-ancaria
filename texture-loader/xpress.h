/* Sacra Ancaria, version.dll. Copyright (C) 2026 Bardur. GPL-3.0-or-later, see LICENSE. */
/* xpress.h - legge i pezzi XPRESS Huffman dei pacchetti TEXZ senza Windows (1/1/2027, segnalazione 7).
 *
 * Su Windows li apre RtlDecompressBufferEx di ntdll. In Wine e Proton quella funzione puo' mancare, e i pacchetti
 * compressi restavano chiusi: qui c'e' la stessa cosa, scritta dalla descrizione pubblica del formato (MS-XCA, 2.2).
 * Ogni blocco da 64 KB comincia con 256 byte (le lunghezze in bit dei 512 simboli, quattro bit l'una), poi vengono i
 * simboli: fino a 255 e' un byte, da 256 in su una copia di cio' che e' gia' uscito. Non e' rientrante: chi la chiama
 * tiene g_cs.
 */
#pragma once
#include <windows.h>

#define XPRESS_ROTTO ((LONG)0xC0000242L)    /* STATUS_BAD_COMPRESSION_BUFFER */

static WORD g_xpress[32768];                /* per ogni gruppo di 15 bit: simbolo per 16 piu' la sua lunghezza */

static DWORD xpress_due(const BYTE *in, DWORD n, DWORD p)
{
    return p + 1 < n ? (DWORD)in[p] | (DWORD)in[p + 1] << 8 : p < n ? in[p] : 0;
}

static BOOL xpress_tavola(const BYTE *lunghezze)
{
    DWORD k = 0;
    for (int l = 1; l <= 15; l++)
        for (int s = 0; s < 512; s++) {
            const int b = s & 1 ? lunghezze[s / 2] >> 4 : lunghezze[s / 2] & 15;
            if (b != l) continue;
            DWORD c = 1u << (15 - l);
            if (k + c > 32768) return FALSE;
            while (c--) g_xpress[k++] = (WORD)(s << 4 | l);
        }
    return k == 32768;
}

static LONG WINAPI xpress_apri(USHORT formato, PUCHAR out, ULONG cap, PUCHAR in, ULONG n, PULONG fatti, PVOID spazio)
{
    DWORD p = 0, o = 0;
    (void)formato; (void)spazio;
    while (o < cap) {
        if (p + 260 > n || !xpress_tavola(in + p)) return XPRESS_ROTTO;
        p += 256;
        DWORD bit = xpress_due(in, n, p) << 16 | xpress_due(in, n, p + 2);
        int avanzo = 16;                    /* bit gia' presi oltre i primi sedici */
        const DWORD fine = cap - o > 65536 ? o + 65536 : cap;
        p += 4;
        while (o < fine) {
            const WORD v = g_xpress[bit >> 17];
            const int l = v & 15;
            DWORD s = v >> 4;
            bit <<= l; avanzo -= l;
            if (avanzo < 0) { bit |= xpress_due(in, n, p) << -avanzo; p += 2; avanzo += 16; }
            if (s < 256) { out[o++] = (BYTE)s; continue; }
            s -= 256;
            DWORD lung = s & 15;
            const int b = (int)(s >> 4);
            if (lung == 15) {
                if (p >= n) return XPRESS_ROTTO;
                lung = in[p++];
                if (lung == 255) {
                    lung = xpress_due(in, n, p); p += 2;
                    if (!lung) { lung = xpress_due(in, n, p) | xpress_due(in, n, p + 2) << 16; p += 4; }
                    if (lung < 15) return XPRESS_ROTTO;
                } else lung += 15;
            }
            lung += 3;
            const DWORD dist = (b ? bit >> (32 - b) : 0) + (1u << b);
            bit <<= b; avanzo -= b;
            if (avanzo < 0) { bit |= xpress_due(in, n, p) << -avanzo; p += 2; avanzo += 16; }
            if (dist > o || lung > cap - o) return XPRESS_ROTTO;
            for (; lung; lung--, o++) out[o] = out[o - dist];
        }
    }
    *fatti = o;
    return 0;
}
