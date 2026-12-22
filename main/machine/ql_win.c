// ql_win.c - QXL.WIN containers to QLAY microdrive cartridges (ql_win.h).
//
// QXL.WIN (as SMSQ/E writes it): groups of qwa_sctg x 512 bytes; the 64-byte
// 'QLWA' header, then the group map (a word a group: the next group of its
// chain, 0 = the end). The root directory and every file are chains: 64
// reserved bytes, then the data (a directory: a 64-byte entry a file, the
// QDOS header: length counting the 64 bytes, access, type, dataspace, extra,
// name, update date, version, first group). Type $FF: a folder (level 2:
// the names in it are the whole path).
//
// QLAY .mdv: 255 sectors of 686 bytes in tape order (sector 0, then 254 down
// to 1); sector 0 the map (file $F8: a (file, block) pair a sector, FD 00
// free; the last word twice the sector last allocated), the directory file 0
// (a 64-byte header, then each file's header), a file's block 0 starting
// with its header. Allocation as QDOS on an empty cartridge: the directory in
// sector 254, then every 9th sector down the tape. (As tools/mkmdv.py of the
// QL port of La Abadia del Crimen, checked there against cartridges QDOS
// wrote.)
#include "ql_win.h"
#include "ql_mdv.h"
#include <stdlib.h>
#include <string.h>

#define HDR 64
#define NAME_MAX_QL 36
#define MAX_FILES 240                   // a cartridge's file numbers 1..240
#define BLOCKS_PER_CART 254             // sectors 1..254
#define MAX_BLOCKS_FILE 255

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }

bool ql_win_is(const uint8_t *d, size_t n)
{
    return d && n >= 0x40 && memcmp(d, "QLWA", 4) == 0;
}

// ---- reading the container ----

typedef struct {
    const uint8_t *d;
    size_t n;
    uint32_t gsize, ngroups;
} win_t;

// A chain's first `len` bytes (malloc'd), NULL when it leaves the container
static uint8_t *chain(const win_t *w, unsigned first, uint32_t len)
{
    if (len == 0 || len > 64u * 1024 * 1024) return NULL;
    uint8_t *out = (uint8_t *)malloc(len);
    if (!out) return NULL;
    uint32_t off = 0, steps = 0;
    unsigned g = first;
    while (off < len) {
        if (g == 0 && off) break;                       // the chain ended early
        if (g >= w->ngroups || ++steps > w->ngroups) break;
        size_t at = (size_t)g * w->gsize;
        if (at + w->gsize > w->n) break;
        uint32_t take = len - off < w->gsize ? len - off : w->gsize;
        memcpy(out + off, w->d + at, take);
        off += take;
        if (0x40 + 2 * (size_t)g + 2 > w->n) break;
        g = be16(w->d + 0x40 + 2 * g);
    }
    if (off < len) { free(out); return NULL; }
    return out;
}

typedef struct {
    uint8_t hdr[HDR];       // the QDOS header (as on the cartridge)
    uint8_t *data;
    uint32_t len;           // the data's bytes
    int cart;               // -1 left out
} file_t;

typedef struct {
    file_t *f;
    int n, cap, total;
} list_t;

static void add_file(list_t *l, const uint8_t *e, uint8_t *body, uint32_t len)
{
    l->total++;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 32;
        file_t *f = (file_t *)realloc(l->f, cap * sizeof *f);
        if (!f) { free(body); return; }
        l->f = f;
        l->cap = cap;
    }
    file_t *f = &l->f[l->n++];
    // the cartridge's header: length, access, type, dataspace, extra, name; the rest 0
    memset(f->hdr, 0, HDR);
    memcpy(f->hdr, e, 0x0e);
    unsigned nl = be16(e + 0x0e);
    if (nl > NAME_MAX_QL) nl = NAME_MAX_QL;
    f->hdr[0x0e] = 0;
    f->hdr[0x0f] = (uint8_t)nl;
    memcpy(f->hdr + 0x10, e + 0x10, nl);
    f->data = body;
    f->len = len;
    f->cart = -1;
}

static void walk(const win_t *w, unsigned first, uint32_t len, list_t *l, int depth)
{
    if (depth > 8 || len < HDR) return;
    uint8_t *dir = chain(w, first, len);
    if (!dir) return;
    for (uint32_t o = HDR; o + HDR <= len; o += HDR) {
        const uint8_t *e = dir + o;
        uint32_t flen = be32(e);
        unsigned nl = be16(e + 0x0e), g = be16(e + 0x3a);
        if (flen < HDR || nl == 0 || nl > NAME_MAX_QL) continue;        // deleted / empty
        if (e[5] == 0xff) {                                             // a folder
            walk(w, g, flen, l, depth + 1);
            continue;
        }
        uint8_t *body = chain(w, g, flen);
        if (!body) continue;
        uint32_t dl = flen - HDR;
        memmove(body, body + HDR, dl);
        add_file(l, e, body, dl);
    }
    free(dir);
}

// win1_ -> mdv1_, WIN2_ -> MDV2_ (the case kept)
static void rename_device(uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i + 5 <= n; i++) {
        if ((p[i] | 0x20) != 'w' || (p[i + 1] | 0x20) != 'i' || (p[i + 2] | 0x20) != 'n') continue;
        if ((p[i + 3] != '1' && p[i + 3] != '2') || p[i + 4] != '_') continue;
        const bool up = p[i] == 'W';
        p[i] = up ? 'M' : 'm';
        p[i + 1] = up ? 'D' : 'd';
        p[i + 2] = up ? 'V' : 'v';
    }
}

// ---- writing a cartridge ----

static unsigned cks(const uint8_t *p, int n)
{
    unsigned s = 0x0f0f;
    while (n--) s += *p++;
    return s & 0xffff;
}

static void put_sector(uint8_t *o, int num, const uint8_t name[10], unsigned rnd, int fil, int blk, const uint8_t *data)
{
    memset(o, 0, QL_MDV_SECTOR_BYTES);
    o[10] = o[11] = 0xff;
    uint8_t *h = o + 12;
    h[0] = 0xff;
    h[1] = (uint8_t)num;
    memcpy(h + 2, name, 10);
    h[12] = (uint8_t)(rnd >> 8);
    h[13] = (uint8_t)rnd;
    unsigned c = cks(h, 14);
    o[26] = (uint8_t)c;
    o[27] = (uint8_t)(c >> 8);
    o[38] = o[39] = 0xff;
    o[40] = (uint8_t)fil;
    o[41] = (uint8_t)blk;
    c = cks(o + 40, 2);
    o[42] = (uint8_t)c;
    o[43] = (uint8_t)(c >> 8);
    o[50] = o[51] = 0xff;
    if (data) memcpy(o + 52, data, 512);
    c = cks(o + 52, 512);
    o[564] = (uint8_t)c;
    o[565] = (uint8_t)(c >> 8);
    for (int i = 0; i < 42; i++) { o[566 + 2 * i] = 0xaa; o[567 + 2 * i] = 0x55; }
    o[650] = 0x19;
    o[651] = 0x3b;
}

static int blocks_of(uint32_t bytes) { return (int)((bytes + 511) / 512); }

static uint8_t *make_cart(file_t *const *files, int nf, const uint8_t name[10])
{
    uint8_t *img = (uint8_t *)malloc(QL_MDV_IMAGE_BYTES);
    uint8_t *dir = (uint8_t *)calloc(HDR + HDR * nf, 1);
    uint8_t (*data)[512] = (uint8_t(*)[512])calloc(255, 512);
    uint8_t own_f[255], own_b[255];
    if (!img || !dir || !data) { free(img); free(dir); free(data); return NULL; }
    const uint32_t dlen = HDR + HDR * nf;
    dir[0] = (uint8_t)(dlen >> 24); dir[1] = (uint8_t)(dlen >> 16); dir[2] = (uint8_t)(dlen >> 8); dir[3] = (uint8_t)dlen;
    for (int i = 0; i < nf; i++) memcpy(dir + HDR * (i + 1), files[i]->hdr, HDR);
    bool used[255] = { false };
    memset(own_f, 0xfd, sizeof own_f);
    memset(own_b, 0, sizeof own_b);
    own_f[0] = 0xf8;
    used[0] = true;
    int pos = 254, dsec = 254;
    for (int fno = 0; fno <= nf; fno++) {
        const uint8_t *hdr = fno ? files[fno - 1]->hdr : NULL;
        const uint8_t *body = fno ? files[fno - 1]->data : dir;
        const uint32_t blen = fno ? files[fno - 1]->len : dlen;
        const uint32_t total = fno ? blen + HDR : blen;     // a file's block 0 starts with its header
        const int nb = blocks_of(total);
        for (int b = 0; b < nb; b++) {
            int s = pos, tries = 0;
            for (;; s--, tries++) {                          // the first free sector at or below pos
                if (s < 1) s += 254;
                if (!used[s] || tries > 255) break;
            }
            used[s] = true;
            own_f[s] = (uint8_t)fno;
            own_b[s] = (uint8_t)b;
            if (fno == 0 && b == 0) dsec = s;
            for (int k = 0; k < 512; k++) {                  // the block's bytes
                uint32_t at = (uint32_t)b * 512 + k;
                uint8_t v = 0;
                if (at < total) v = hdr ? (at < HDR ? hdr[at] : body[at - HDR]) : body[at];
                data[s][k] = v;
            }
            pos = s - 9;
        }
    }
    uint8_t map[512] = { 0 };
    for (int s = 0; s < 255; s++) { map[2 * s] = own_f[s]; map[2 * s + 1] = own_b[s]; }
    map[510] = (uint8_t)((2 * dsec) >> 8);
    map[511] = (uint8_t)(2 * dsec);
    memcpy(data[0], map, 512);
    const unsigned rnd = 0x2026;
    for (int i = 0; i < 255; i++) {
        const int s = i == 0 ? 0 : 255 - i;                  // tape order: 0, 254 .. 1
        put_sector(img + (size_t)i * QL_MDV_SECTOR_BYTES, s, name, rnd, s == 0 ? 0x80 : own_f[s], own_b[s],
                   data[s]);
    }
    free(dir);
    free(data);
    return img;
}

int ql_win_to_mdv(const uint8_t *d, size_t n, uint8_t *mdv[2], ql_win_info *info, const char **why)
{
    static const char *dummy;
    if (!why) why = &dummy;
    mdv[0] = mdv[1] = NULL;
    if (info) memset(info, 0, sizeof *info);
    if (!ql_win_is(d, n)) { *why = "not a QXL.WIN container"; return 0; }
    win_t w = { d, n, be16(d + 0x22) * 512u, be16(d + 0x2a) };
    if (w.gsize == 0 || w.ngroups == 0 || 0x40 + 2 * (size_t)w.ngroups > n) {
        *why = "a damaged QXL.WIN header";
        return 0;
    }
    list_t l = { 0 };
    walk(&w, be16(d + 0x34), be32(d + 0x36), &l, 0);
    if (l.n == 0) {
        free(l.f);
        *why = "no files in the QXL.WIN";
        return 0;
    }
    // the BOOT first, then as the directories list them
    for (int i = 0; i < l.n; i++) {
        const uint8_t *h = l.f[i].hdr;
        if (h[0x0f] == 4 && (h[0x10] | 0x20) == 'b' && (h[0x11] | 0x20) == 'o' && (h[0x12] | 0x20) == 'o' &&
            (h[0x13] | 0x20) == 't' && i) {
            file_t t = l.f[i];
            memmove(&l.f[1], &l.f[0], i * sizeof t);
            l.f[0] = t;
            break;
        }
    }
    // to the cartridges: each takes what fits (its directory grows with it)
    file_t *on[2][MAX_FILES];
    int cnt[2] = { 0, 0 }, blk[2] = { 0, 0 };
    for (int i = 0; i < l.n; i++) {
        file_t *f = &l.f[i];
        rename_device(f->data, f->len);
        const int nb = blocks_of(f->len + HDR);
        if (nb > MAX_BLOCKS_FILE) continue;
        for (int c = 0; c < 2; c++) {
            const int dir_after = blocks_of(HDR + HDR * (cnt[c] + 1));
            if (cnt[c] < MAX_FILES && blk[c] + nb + dir_after <= BLOCKS_PER_CART) {
                on[c][cnt[c]++] = f;
                blk[c] += nb;
                f->cart = c;
                break;
            }
        }
    }
    uint8_t name[10];
    memset(name, ' ', sizeof name);
    unsigned nl = be16(d + 4);
    for (unsigned i = 0; i < nl && i < 10; i++) name[i] = d[6 + i];
    int made = 0;
    for (int c = 0; c < 2; c++) {
        if (!cnt[c]) continue;
        mdv[c] = make_cart(on[c], cnt[c], name);
        if (mdv[c]) made = c + 1;
    }
    if (info) {
        info->files = l.n;
        for (int i = 0; i < l.n; i++) {
            if (l.f[i].cart >= 0) info->copied++;
            else info->skipped++;
        }
    }
    for (int i = 0; i < l.n; i++) free(l.f[i].data);
    free(l.f);
    if (!mdv[0]) {
        free(mdv[1]);
        mdv[1] = NULL;
        *why = made ? "out of memory" : "the files do not fit on a cartridge";
        return 0;
    }
    return mdv[1] ? 2 : 1;
}
