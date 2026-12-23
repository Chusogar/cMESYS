// specnext_qlcore.c - the Next's Sinclair QL core as cMESYS's QL (see
// specnext_qlcore.h). Its files come from the card (FAT32, as the Next's).
#include "specnext_qlcore.h"
#include "specnext_core.h"
#include "../ql/ql_core.h"
#include "../ql/ql_windev.h"
#include "../../../video/zx8301.h"
#include "../../../rom/romfs.h"
#include "../../../ports/esp32-cyd/font5x7.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct {
    bool on;
    const char *err;                // the QL could not start: why (snql_error)
    uint8_t *rom, *ipc, *ram[QL_RAM_BLOCKS], *xram;
    // the card's FAT32 volume
    blkfile *card;
    uint64_t part;                  // the volume's first byte
    uint32_t bps, spc, fat, data, root;   // bytes / sector, sectors / cluster, FAT and data (sectors), root cluster
    // QXL.WIN: its clusters
    uint32_t *clus, nclus, csize;
    bool qlkey[64];
    int hold;                       // frames before a key goes down after a modifier
    int16_t audio[QL_AUDIO_MAX * 2];
    uint32_t pal[8];
    uint16_t pal565[8];
} S;

// ---------------------------------------------------------------------------
// FAT32

static bool rd(uint64_t off, void *dst, uint32_t n)
{
    return off + n <= S.card->size && S.card->read(S.card->ctx, (uint32_t)off, (uint8_t *)dst, n);
}
static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool fat32_vbr(uint64_t at)
{
    uint8_t b[512];
    if (!rd(at, b, 512) || b[510] != 0x55 || b[511] != 0xaa) return false;
    uint32_t bps = le16(b + 0x0b), spc = b[0x0d], res = le16(b + 0x0e), nf = b[0x10];
    if (bps != 512 || !spc || (spc & (spc - 1)) || !nf || le16(b + 0x16) || !le32(b + 0x24)) return false;
    S.part = at;
    S.bps = bps;
    S.spc = spc;
    S.fat = res;
    S.data = res + nf * le32(b + 0x24);
    S.root = le32(b + 0x2c);
    return true;
}

static bool fat32_open(void)
{
    if (fat32_vbr(0)) return true;
    uint8_t b[512];
    if (!rd(0, b, 512)) return false;
    for (int i = 0; i < 4; i++) {
        const uint8_t *e = b + 0x1be + i * 16;
        if (e[4] && le32(e + 8) && fat32_vbr((uint64_t)le32(e + 8) * 512)) return true;
    }
    return false;
}

static uint32_t fat_next(uint32_t c)
{
    uint8_t b[4];
    if (!rd(S.part + (uint64_t)S.fat * S.bps + (uint64_t)c * 4, b, 4)) return 0x0fffffff;
    return le32(b) & 0x0fffffff;
}

static uint64_t clus_off(uint32_t c) { return S.part + ((uint64_t)S.data + (uint64_t)(c - 2) * S.spc) * S.bps; }

// The 8.3 entry called name ("NAME    EXT") in the folder at cluster dir
static bool fat_find(uint32_t dir, const char *name, uint32_t *clus, uint32_t *size, bool *isdir)
{
    const uint32_t cb = S.spc * S.bps;
    for (int guard = 0; dir >= 2 && dir < 0x0ffffff8 && guard < 65536; guard++, dir = fat_next(dir)) {
        for (uint32_t o = 0; o < cb; o += 32) {
            uint8_t e[32];
            if (!rd(clus_off(dir) + o, e, 32)) return false;
            if (!e[0]) return false;
            if (e[0] == 0xe5 || e[11] == 0x0f || (e[11] & 0x08)) continue;
            bool same = true;
            for (int i = 0; i < 11 && same; i++) {
                char c = name[i];
                if (c >= 'a' && c <= 'z') c -= 32;
                same = e[i] == (uint8_t)c;
            }
            if (!same) continue;
            *clus = le16(e + 0x1a) | le16(e + 0x14) << 16;
            *size = le32(e + 0x1c);
            *isdir = e[11] & 0x10;
            return true;
        }
    }
    return false;
}

// path: 8.3 names of 11 characters, '/' between them
static bool fat_path(const char *path, uint32_t *clus, uint32_t *size)
{
    uint32_t c = S.root, n = 0;
    bool d = true;
    while (*path) {
        if (!d || !fat_find(c, path, &c, &n, &d)) return false;
        path += 11;
        if (*path == '/') path++;
    }
    *clus = c;
    *size = n;
    return !d;
}

// The clusters of a file of size bytes from cluster c (malloc'd)
static uint32_t *fat_chain(uint32_t c, uint32_t size, uint32_t *count)
{
    const uint32_t cb = S.spc * S.bps, n = (size + cb - 1) / cb;
    uint32_t *l = (uint32_t *)malloc((n ? n : 1) * sizeof *l);
    if (!l) return NULL;
    for (uint32_t i = 0; i < n; i++) {
        if (c < 2 || c >= 0x0ffffff8) { free(l); return NULL; }
        l[i] = c;
        c = fat_next(c);
    }
    *count = n;
    return l;
}

static uint8_t *fat_load(const char *path, uint32_t want)
{
    uint32_t c, size, n;
    if (!fat_path(path, &c, &size) || size != want) return NULL;
    uint32_t *l = fat_chain(c, size, &n);
    uint8_t *b = l ? (uint8_t *)malloc(size) : NULL;
    const uint32_t cb = S.spc * S.bps;
    for (uint32_t i = 0; b && i < n; i++) {
        uint32_t k = size - i * cb < cb ? size - i * cb : cb;
        if (!rd(clus_off(l[i]), b + i * cb, k)) { free(b); b = NULL; }
    }
    free(l);
    return b;
}

// win1_: QXL.WIN's bytes, from its clusters on the card
static int win_read(void *u, uint32_t off, void *dst, uint32_t len)
{
    (void)u;
    uint8_t *d = (uint8_t *)dst;
    while (len) {
        uint32_t i = off / S.csize, o = off % S.csize, k = S.csize - o;
        if (i >= S.nclus) return -1;
        if (k > len) k = len;
        if (!rd(clus_off(S.clus[i]) + o, d, k)) return -1;
        d += k; off += k; len -= k;
    }
    return 0;
}

// ---------------------------------------------------------------------------

bool snql_active(void) { return S.on || S.err; }

// Why the QL could not start, on the screen (until a hard reset): the Next
// does not just restart, as if the core had not been chosen
void snql_error(const char *why)
{
    snql_stop();
    S.err = why;
}

static void err_row(int y, uint32_t *o32, uint16_t *o16, int width)
{
    for (int x = 0; x < width; x++) { if (o32) o32[x] = 0x0000aa; else o16[x] = 0x0015; }
    const char *m = S.err;
    int lines = 1;
    for (const char *p = m; *p; p++) lines += *p == '\n';
    static const char back[] = "APAGA Y ENCIENDE PARA VOLVER AL NEXT";
    const int lh = 20, top = (SN_H - (lines + 2) * lh) / 2;
    int l = (y - top) / lh, r = (y - top) % lh / 2;
    if (y < top || r >= 7) return;
    const char *t = NULL;
    int n = 0;
    if (l < lines) {
        t = m;
        for (int i = 0; i < l; i++) t = strchr(t, '\n') + 1;
        const char *e = strchr(t, '\n');
        n = e ? (int)(e - t) : (int)strlen(t);
    } else if (l == lines + 1) {
        t = back;
        n = (int)strlen(back);
    } else {
        return;
    }
    const int x0 = (width - n * 12) / 2;
    for (int i = 0; i < n; i++) {
        unsigned c = (unsigned char)t[i];
        if (c < 32 || c > 90) c = ' ';
        for (int cx = 0; cx < 5; cx++) {
            if (!(font5x7[c - 32][cx] >> r & 1)) continue;
            int x = x0 + i * 12 + cx * 2;
            if (x < 0 || x + 1 >= width) continue;
            if (o32) o32[x] = o32[x + 1] = 0xffffff; else o16[x] = o16[x + 1] = 0xffff;
        }
    }
}

void snql_stop(void)
{
    S.err = NULL;
    if (!S.on) return;
    ql_windev_unmount();
    free(S.rom); free(S.ipc); free(S.xram); free(S.clus);
    for (int i = 0; i < QL_RAM_BLOCKS; i++) free(S.ram[i]);
    memset(&S, 0, sizeof S);
}

const char *snql_start(blkfile *card)
{
    snql_stop();
    if (!card || !card->read) return "NUCLEO QL: NO HAY TARJETA SD";
    S.card = card;
    if (!fat32_open()) return "NUCLEO QL: LA TARJETA SD NO ES FAT32";
    // the system ROM: the core's from the card, else the QL's own
    static const char *const roms[] = {
        "MACHINES   /QL         /MIN198A1ROM", "MACHINES   /QL         /JS4M    ROM", NULL };
    for (int i = 0; roms[i] && !S.rom; i++) S.rom = fat_load(roms[i], QL_ROM_BYTES);
    static const char *const sets[] = { "specnext", "ql", NULL };
    if (!S.rom) {
        static const romfs_cand c[] = {{"minerva.rom", 0}, {"js.rom", 0}, {"ql_js.rom", 0}, {NULL, 0}};
        uint32_t n = 0;
        S.rom = romfs_get_any(sets, c, &n, NULL);
        if (S.rom && n < QL_ROM_BYTES) { free(S.rom); S.rom = NULL; }
    }
    static const romfs_cand ipc[] = {{"ipc8049.ic24", 0x6a0d1f20}, {"ipc.rom", 0}, {NULL, 0}};
    uint32_t n = 0;
    S.ipc = romfs_get_any(sets, ipc, &n, NULL);
    if (S.ipc && n < QL_IPC_BYTES) { free(S.ipc); S.ipc = NULL; }
    romfs_release();
    const char *why = !S.rom ? "NUCLEO QL: FALTA LA ROM DEL QL\nMACHINES/QL/MIN198A1.ROM EN LA TARJETA"
                    : !S.ipc ? "NUCLEO QL: FALTA LA ROM DEL IPC DEL QL\nIPC8049.IC24 (2 KB) O QL.ZIP\nEN LA CARPETA DE ROMS" : NULL;
    for (int i = 0; !why && i < QL_RAM_BLOCKS; i++)
        if (!(S.ram[i] = (uint8_t *)calloc(1, 0x8000))) why = "NUCLEO QL: SIN MEMORIA";
    if (!why && !(S.xram = (uint8_t *)calloc(1, QL_XRAM_896K))) why = "NUCLEO QL: SIN MEMORIA";
    if (why) { S.on = true; snql_stop(); return why; }

    S.on = true;
    S.card = card;
    ql_init(S.rom, S.ipc, S.ram, (uint32_t)time(NULL));
    ql_set_ram_expansion(S.xram, QL_XRAM_896K);
    ql_windev_install_next();
    uint32_t c, size;
    if (fat_path("QXL     WIN", &c, &size) && (S.clus = fat_chain(c, size, &S.nclus))) {
        S.csize = S.spc * S.bps;
        const char *w = NULL;
        if (!ql_windev_mount(win_read, NULL, size, &w)) { free(S.clus); S.clus = NULL; }
    }
    for (int i = 0; i < 8; i++) {
        uint32_t v = zx8301_rgb(i);
        S.pal[i] = v;
        S.pal565[i] = (uint16_t)(((v >> 8) & 0xf800) | ((v >> 5) & 0x07e0) | ((v >> 3) & 0x1f));
    }
    ql_reset();
    ql_autoboot();
    return NULL;
}

// ---------------------------------------------------------------------------
// Keys: the Next's (as the PC's: specnext_sdl.c) to the QL's

static int qlkey_of(int nk, int *also)
{
    static const int8_t m[NK_COUNT] = {
        [NK_A] = QLK_A, [NK_B] = QLK_B, [NK_C] = QLK_C, [NK_D] = QLK_D, [NK_E] = QLK_E, [NK_F] = QLK_F,
        [NK_G] = QLK_G, [NK_H] = QLK_H, [NK_I] = QLK_I, [NK_J] = QLK_J, [NK_K] = QLK_K, [NK_L] = QLK_L,
        [NK_M] = QLK_M, [NK_N] = QLK_N, [NK_O] = QLK_O, [NK_P] = QLK_P, [NK_Q] = QLK_Q, [NK_R] = QLK_R,
        [NK_S] = QLK_S, [NK_T] = QLK_T, [NK_U] = QLK_U, [NK_V] = QLK_V, [NK_W] = QLK_W, [NK_X] = QLK_X,
        [NK_Y] = QLK_Y, [NK_Z] = QLK_Z, [NK_0] = QLK_0, [NK_1] = QLK_1, [NK_2] = QLK_2, [NK_3] = QLK_3,
        [NK_4] = QLK_4, [NK_5] = QLK_5, [NK_6] = QLK_6, [NK_7] = QLK_7, [NK_8] = QLK_8, [NK_9] = QLK_9,
        [NK_ENTER] = QLK_ENTER, [NK_SPACE] = QLK_SPACE, [NK_CAPS_SHIFT] = QLK_SHIFT, [NK_SYM_SHIFT] = QLK_CTRL,
        [NK_SEMICOLON] = QLK_SEMICOLON, [NK_QUOTE] = QLK_QUOTE, [NK_COMMA] = QLK_COMMA, [NK_PERIOD] = QLK_PERIOD,
        [NK_UP] = QLK_UP, [NK_DOWN] = QLK_DOWN, [NK_LEFT] = QLK_LEFT, [NK_RIGHT] = QLK_RIGHT,
        [NK_DELETE] = QLK_LEFT, [NK_EDIT] = QLK_F1, [NK_BREAK] = QLK_ESC, [NK_INV_VIDEO] = QLK_F3,
        [NK_TRUE_VIDEO] = QLK_F2, [NK_GRAPH] = QLK_ALT, [NK_CAPS_LOCK] = QLK_CAPS, [NK_EXTEND] = QLK_TAB,
        [NK_MINUS] = QLK_MINUS, [NK_EQUALS] = QLK_EQUALS, [NK_PLUS] = QLK_EQUALS, [NK_SLASH] = QLK_SLASH,
        [NK_ASTERISK] = QLK_8,
    };
    *also = nk == NK_DELETE ? QLK_CTRL : (nk == NK_PLUS || nk == NK_ASTERISK) ? QLK_SHIFT : -1;
    if (nk < 0 || nk >= NK_COUNT) return -1;
    return m[nk] ? m[nk] : -1;          // (QLK_F4, 0, is not used)
}

// (a key that goes down with its Shift, as PLUS: Shift first, the key a few
// frames later, or the IPC may see the key without it)
static void keys_from(const bool *held)
{
    bool now[64] = { false };
    for (int k = 0; k < NK_COUNT; k++) {
        if (!held[k]) continue;
        int also, q = qlkey_of(k, &also);
        if (q >= 0) now[q] = true;
        if (also >= 0) now[also] = true;
    }
    static const int mods[3] = { QLK_SHIFT, QLK_CTRL, QLK_ALT };
    for (int i = 0; i < 3; i++) {
        int q = mods[i];
        if (now[q] != S.qlkey[q]) {
            S.qlkey[q] = now[q];
            ql_key(q, now[q]);
            if (now[q]) S.hold = 4;
        }
    }
    if (S.hold) S.hold--;
    for (int q = 0; q < 64; q++) {
        if (now[q] == S.qlkey[q] || q == QLK_SHIFT || q == QLK_CTRL || q == QLK_ALT) continue;
        if (now[q] && S.hold) continue;
        S.qlkey[q] = now[q];
        ql_key(q, now[q]);
    }
}

int snql_run_frame(const bool *held, const int16_t **audio, int rate)
{
    if (!S.on) {                        // (the error screen: silence)
        memset(S.audio, 0, sizeof S.audio);
        if (audio) *audio = S.audio;
        int n = rate / 50;
        return n < (int)(sizeof S.audio / sizeof S.audio[0]) ? n : (int)(sizeof S.audio / sizeof S.audio[0]);
    }
    keys_from(held);
    const int16_t *a = NULL;
    int n = ql_run_frame(&a);
    if (rate >= QL_AUDIO_RATE * 2 && a) {
        for (int i = 0; i < n; i++) S.audio[2 * i] = S.audio[2 * i + 1] = a[i];
        n *= 2;
    } else if (a) {
        memcpy(S.audio, a, (size_t)n * sizeof *a);
    }
    if (audio) *audio = S.audio;
    return a ? n : 0;
}

// The QL's 512 dots in the middle of the Next's 640
void snql_render_row(int y, uint32_t *out, int width)
{
    if (!S.on) { err_row(y, out, NULL, width); return; }
    uint8_t row[QL_W];
    zx8301_render_row(ql_screen(), ql_video_control(), ql_flash(), y, row);
    const int x0 = (width - QL_W) / 2;
    for (int x = 0; x < width; x++) {
        int i = x - x0;
        out[x] = i >= 0 && i < QL_W ? S.pal[row[i] & 7] : 0;
    }
}

void snql_render_row565(int y, uint16_t *out, int width)
{
    if (!S.on) { err_row(y, NULL, out, width); return; }
    uint8_t row[QL_W];
    zx8301_render_row(ql_screen(), ql_video_control(), ql_flash(), y, row);
    const int x0 = (width - QL_W) / 2;
    for (int x = 0; x < width; x++) {
        int i = x - x0;
        out[x] = i >= 0 && i < QL_W ? S.pal565[row[i] & 7] : 0;
    }
}
