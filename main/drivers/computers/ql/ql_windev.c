// ql_windev.c - the QL's disk devices (ql_windev.h): win1_, flp1_, flp2_.
//
// QXL.WIN (as SMSQ/E writes it): groups of qwa_sctg x 512 bytes; the 64-byte
// 'QLWA' header (+$22 sectors a group, +$2A groups, +$34 the root's first
// group, +$36 its length), then the group map (a word a group: the next
// group of its chain, 0 the end). The root directory and every file are
// chains: 64 reserved bytes, then the data; a directory's data is a 64-byte
// entry a file (the QDOS header: length counting the 64 bytes, access, type,
// dataspace, extra, name, date, version, first group); type $FF a folder.
#include "ql_windev.h"
#include "ql_core.h"
#include "ql_windev_rom.h"
#include "m68k.h"
#include <stdlib.h>
#include <string.h>

unsigned int cpu_read_byte(unsigned int a);
void cpu_write_byte(unsigned int a, unsigned int v);

enum { ERR_NF = -7, ERR_BO = -5, ERR_EF = -10, ERR_BP = -15, ERR_RO = -20, ERR_OM = -3 };
#define HDR 64
#define NAME_MAX_QL 36
#define MAX_FILES 1024
#define MAX_CHANS 16
enum { V_WIN, V_FLP1, V_FLP2, NVOL };
static const char *const vol_dev[NVOL] = { "win1_", "flp1_", "flp2_" };

typedef struct {
    char name[NAME_MAX_QL + 1];
    uint8_t hdr[HDR];               // the directory entry
    uint32_t len;                   // the data's bytes (without the 64)
    uint16_t first;                 // WIN: the first group; FLP: the file number
} wfile_t;

typedef struct {
    bool used;
    int vol;
    int file;                       // -1: the directory
    uint32_t pos, len;
    uint32_t *sect;                 // the file's 512-byte sectors in the container (with the header)
    uint32_t nsect;
} chan_t;

typedef struct { const uint8_t *d; uint32_t n; } mem_t;

typedef struct {
    bool on;
    ql_windev_read_fn read;
    void *user;
    uint32_t size;
    char medium[10];
    wfile_t *f;
    int nf, cap;
    // WIN
    uint32_t gsize;
    uint16_t ngroups, *map;
    // FLP: QL5A / QL5B
    unsigned spt, spc, spb, skew, cyls;
    uint8_t ltp[36];                // logical sector of a cylinder -> side << 7 | sector
    uint32_t nblocks;
    uint16_t *bfile, *bseq;         // each block's file and its place in it
} vol_t;

static struct {
    vol_t v[NVOL];
    chan_t ch[MAX_CHANS];
    int pend_vol, pend_file;        // the open in progress (call 1 to call 2)
    bool pend_dir;
} W;

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }

bool ql_windev_is(const uint8_t *h, size_t n) { return h && n >= 4 && memcmp(h, "QLWA", 4) == 0; }
bool ql_windev_mounted(void) { return W.v[V_WIN].on; }
int ql_windev_files(void) { return W.v[V_WIN].nf; }
bool ql_flp_is(const uint8_t *h, size_t n) { return h && n >= 4 && memcmp(h, "QL5", 3) == 0 && (h[3] == 'A' || h[3] == 'B'); }
bool ql_flp_mounted(int drive) { return drive >= 1 && drive <= 2 && W.v[V_WIN + drive].on; }
int ql_flp_files(int drive) { return ql_flp_mounted(drive) ? W.v[V_WIN + drive].nf : 0; }

static int mem_read(void *u, uint32_t off, void *dst, uint32_t len)
{
    const mem_t *m = (const mem_t *)u;
    if (off > m->n || len > m->n - off) return -1;
    memcpy(dst, m->d + off, len);
    return 0;
}

static int vread(const vol_t *v, uint32_t off, void *dst, uint32_t len) { return v->read(v->user, off, dst, len); }

static bool add_file(vol_t *v, const uint8_t *e, unsigned first)
{
    uint32_t flen = be32(e);
    unsigned nl = be16(e + 0x0e);
    if (flen < HDR || nl == 0 || nl > NAME_MAX_QL) return false;        // empty / deleted
    if (v->nf == v->cap) {                                              // (as many as there are)
        int cap = v->cap ? v->cap * 2 : 16;
        wfile_t *nfv = (wfile_t *)realloc(v->f, sizeof *nfv * cap);
        if (!nfv) return false;
        v->f = nfv;
        v->cap = cap;
    }
    wfile_t *f = &v->f[v->nf++];
    memcpy(f->name, e + 0x10, nl);
    f->name[nl] = 0;
    memcpy(f->hdr, e, HDR);
    f->len = flen - HDR;
    f->first = (uint16_t)first;
    return true;
}

// ---- WIN: QXL.WIN ----

// A chain's sectors (malloc'd), enough for len bytes
static uint32_t *win_sectors(const vol_t *v, unsigned first, uint32_t len, uint32_t *n)
{
    const uint32_t per = v->gsize / 512;
    uint32_t want = (len + v->gsize - 1) / v->gsize;
    if (want == 0) want = 1;
    uint32_t *s = (uint32_t *)malloc(sizeof *s * want * per);
    if (!s) return NULL;
    unsigned at = first;
    uint32_t k = 0;
    while (k < want && at && at < v->ngroups) {
        for (uint32_t i = 0; i < per; i++) s[k * per + i] = at * per + i;
        k++;
        at = v->map[at];
    }
    if (k < want) { free(s); return NULL; }
    *n = want * per;
    return s;
}

// len bytes at pos of the sectors' data
static int sect_read(const vol_t *v, const uint32_t *s, uint32_t ns, uint32_t pos, uint8_t *dst, uint32_t len)
{
    while (len) {
        uint32_t si = pos / 512, o = pos % 512, take = 512 - o;
        if (si >= ns) return -1;
        if (take > len) take = len;
        if (vread(v, s[si] * 512u + o, dst, take)) return -1;
        dst += take;
        pos += take;
        len -= take;
    }
    return 0;
}

static void win_walk(vol_t *v, unsigned first, uint32_t len, int depth)
{
    if (depth > 8 || len < HDR || len > 1u << 20) return;
    uint32_t ns = 0;
    uint32_t *s = win_sectors(v, first, len, &ns);
    uint8_t *dir = s ? (uint8_t *)malloc(len) : NULL;
    if (!dir || sect_read(v, s, ns, 0, dir, len)) { free(s); free(dir); return; }
    free(s);
    for (uint32_t o = HDR; o + HDR <= len && v->nf < MAX_FILES; o += HDR) {
        const uint8_t *e = dir + o;
        if (be32(e) >= HDR && be16(e + 0x0e) && e[5] == 0xff) {         // a folder
            win_walk(v, be16(e + 0x3a), be32(e), depth + 1);
            continue;
        }
        add_file(v, e, be16(e + 0x3a));
    }
    free(dir);
}

static void vol_free(vol_t *v)
{
    for (int i = 0; i < MAX_CHANS; i++)
        if (W.ch[i].used && &W.v[W.ch[i].vol] == v) {
            free(W.ch[i].sect);
            memset(&W.ch[i], 0, sizeof W.ch[i]);
        }
    free(v->map);
    free(v->f);
    free(v->bfile);
    free(v->bseq);
    memset(v, 0, sizeof *v);
}

void ql_windev_unmount(void) { vol_free(&W.v[V_WIN]); }

bool ql_windev_mount(ql_windev_read_fn fn, void *user, uint32_t size, const char **why)
{
    static const char *dummy;
    if (!why) why = &dummy;
    vol_t *v = &W.v[V_WIN];
    vol_free(v);
    uint8_t h[HDR];
    if (!fn || size < HDR || fn(user, 0, h, HDR) || !ql_windev_is(h, HDR)) {
        *why = "not a QXL.WIN hard disk";
        return false;
    }
    v->read = fn;
    v->user = user;
    v->size = size;
    v->gsize = be16(h + 0x22) * 512u;
    v->ngroups = (uint16_t)be16(h + 0x2a);
    if (!v->gsize || !v->ngroups || 0x40 + 2u * v->ngroups > size) {
        *why = "a damaged QXL.WIN header";
        return false;
    }
    uint8_t *raw = (uint8_t *)malloc(2u * v->ngroups);
    v->map = (uint16_t *)malloc(sizeof *v->map * v->ngroups);
    if (!raw || !v->map || fn(user, 0x40, raw, 2u * v->ngroups)) {
        free(raw);
        vol_free(v);
        *why = "out of memory";
        return false;
    }
    for (unsigned i = 0; i < v->ngroups; i++) v->map[i] = (uint16_t)be16(raw + 2 * i);
    free(raw);
    memset(v->medium, ' ', sizeof v->medium);
    for (unsigned i = 0; i < be16(h + 4) && i < 10; i++) v->medium[i] = (char)h[6 + i];
    v->on = true;
    win_walk(v, be16(h + 0x34), be32(h + 0x36), 0);
    if (v->nf == 0) {
        vol_free(v);
        *why = "no files in the QXL.WIN";
        return false;
    }
    return true;
}

bool ql_windev_mount_mem(const uint8_t *data, uint32_t size, const char **why)
{
    static mem_t keep;
    keep.d = data;
    keep.n = size;
    return ql_windev_mount(mem_read, &keep, size, why);
}

// ---- FLP: QL5A (720 KB) / QL5B (1.44 MB) floppy images ----
//
// Sector 0: 'QL5A', the medium's name (10), ..., +$18 sectors, +$1A sectors
// a track, +$1C a cylinder, +$1E cylinders, +$20 sectors a block, +$22 /
// +$24 the directory's length (sectors, bytes), +$26 the skew a cylinder, +$28
// the logical -> physical table of a cylinder's sectors (side << 7 |
// sector). From +$60 the map: 3 bytes a block, the file (12 bits) and the
// block's place in it (12 bits); file 0 the directory, $F8.. the map, free,
// bad. The image: cylinder by cylinder, side 0 then side 1.

static uint32_t flp_sector(const vol_t *v, uint32_t ls)        // logical sector -> the image's
{
    const uint32_t c = ls / v->spc, s = ls % v->spc;
    unsigned side, ps;
    if (v->spc <= sizeof v->ltp && v->ltp[0] != 0xff) {
        side = v->ltp[s] >> 7;
        ps = v->ltp[s] & 0x7f;
    } else {
        side = s / v->spt;
        ps = s % v->spt;
    }
    ps = (ps + v->skew * c) % v->spt;
    return (c * 2 + side) * v->spt + ps;
}

// A file's sectors (by its blocks in order), enough for len bytes
static uint32_t *flp_sectors(const vol_t *v, unsigned file, uint32_t len, uint32_t *n)
{
    const uint32_t bsize = v->spb * 512u;
    uint32_t want = (len + bsize - 1) / bsize;
    if (want == 0) want = 1;
    uint32_t *s = (uint32_t *)malloc(sizeof *s * want * v->spb);
    if (!s) return NULL;
    uint32_t got = 0;
    for (uint32_t b = 0; b < v->nblocks; b++) {
        if (v->bfile[b] != file || v->bseq[b] >= want) continue;
        for (unsigned i = 0; i < v->spb; i++) s[v->bseq[b] * v->spb + i] = flp_sector(v, b * v->spb + i);
        got++;
    }
    if (got < want) { free(s); return NULL; }
    *n = want * v->spb;
    return s;
}

void ql_flp_unmount(int drive)
{
    if (drive >= 1 && drive <= 2) vol_free(&W.v[V_WIN + drive]);
}

bool ql_flp_mount(int drive, ql_windev_read_fn fn, void *user, uint32_t size, const char **why)
{
    static const char *dummy;
    if (!why) why = &dummy;
    if (drive < 1 || drive > 2) { *why = "no such drive"; return false; }
    vol_t *v = &W.v[V_WIN + drive];
    vol_free(v);
    uint8_t h[0x60];
    if (!fn || size < 2048 || fn(user, 0, h, sizeof h) || !ql_flp_is(h, sizeof h)) {
        *why = "not a QL floppy disk (QL5A / QL5B)";
        return false;
    }
    v->read = fn;
    v->user = user;
    v->size = size;
    v->spt = be16(h + 0x1a);
    v->spc = be16(h + 0x1c);
    v->cyls = be16(h + 0x1e);
    v->spb = be16(h + 0x20);
    v->skew = be16(h + 0x26);
    const uint32_t total = be16(h + 0x18);
    if (!v->spt || !v->spc || !v->spb || v->spb > 16 || v->spc != 2 * v->spt || total > v->spc * v->cyls
        || (uint64_t)total * 512 > size) {
        *why = "a damaged QL floppy header";
        return false;
    }
    memset(v->ltp, 0xff, sizeof v->ltp);
    if (v->spc <= 18) memcpy(v->ltp, h + 0x28, v->spc);           // (QL5B: no room, no skew table)
    v->nblocks = total / v->spb;
    // the map: in the first blocks
    const uint32_t mapbytes = 0x60 + 3 * v->nblocks, bsize = v->spb * 512u;
    const uint32_t mblocks = (mapbytes + bsize - 1) / bsize;
    uint8_t *raw = (uint8_t *)malloc(mblocks * bsize);
    v->bfile = (uint16_t *)malloc(sizeof *v->bfile * v->nblocks);
    v->bseq = (uint16_t *)malloc(sizeof *v->bseq * v->nblocks);
    if (!raw || !v->bfile || !v->bseq) {
        free(raw);
        vol_free(v);
        *why = "out of memory";
        return false;
    }
    for (uint32_t i = 0; i < mblocks * v->spb; i++)
        if (fn(user, flp_sector(v, i) * 512u, raw + i * 512, 512)) {
            free(raw);
            vol_free(v);
            *why = "cannot read the map";
            return false;
        }
    for (uint32_t b = 0; b < v->nblocks; b++) {
        const uint8_t *r = raw + 0x60 + 3 * b;
        v->bfile[b] = (uint16_t)(r[0] << 4 | r[1] >> 4);
        v->bseq[b] = (uint16_t)((r[1] & 15) << 8 | r[2]);
    }
    free(raw);
    memcpy(v->medium, h + 4, 10);
    v->on = true;
    // the directory: file 0
    uint32_t dlen = be16(h + 0x22) * 512u + be16(h + 0x24), ns = 0;    // (sectors, bytes)
    if (dlen > 0x10000) dlen = 0x10000;
    uint32_t *s = dlen ? flp_sectors(v, 0, dlen, &ns) : NULL;
    uint8_t *dir = s ? (uint8_t *)malloc(dlen) : NULL;
    if (dir && !sect_read(v, s, ns, 0, dir, dlen))
        for (uint32_t o = HDR; o + HDR <= dlen && v->nf < MAX_FILES; o += HDR)
            add_file(v, dir + o, o / HDR);
    free(s);
    free(dir);
    if (v->nf == 0) {
        vol_free(v);
        *why = "no files on the floppy disk";
        return false;
    }
    return true;
}

bool ql_flp_mount_mem(int drive, const uint8_t *data, uint32_t size, const char **why)
{
    static mem_t keep[2];
    if (drive < 1 || drive > 2) return false;
    keep[drive - 1].d = data;
    keep[drive - 1].n = size;
    return ql_flp_mount(drive, mem_read, &keep[drive - 1], size, why);
}

// ---- the QL side ----

static uint32_t reg(int r) { return m68k_get_reg(NULL, (m68k_register_t)r); }
static void set_reg(int r, uint32_t v) { m68k_set_reg((m68k_register_t)r, v); }
static void put_long(uint32_t a, uint32_t v)
{
    for (int i = 0; i < 4; i++) cpu_write_byte(a + i, (v >> (24 - 8 * i)) & 0xff);
}
static uint32_t get_long(uint32_t a)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = v << 8 | cpu_read_byte(a + i);
    return v;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

// The volume of mdv1_ names while mdv1 has no cartridge: win1_, else flp1_
static int boot_vol(void)
{
    if (ql_cart_loaded(0)) return -1;
    if (W.v[V_WIN].on) return V_WIN;
    if (W.v[V_FLP1].on) return V_FLP1;
    return -1;
}

// <dev>_<name>: the file (its volume in *vol), -2 the directory, -1 not ours, -3 not there
static int parse_name(uint32_t a0, bool *dir, int *vol)
{
    unsigned n = (cpu_read_byte(a0) << 8 | cpu_read_byte(a0 + 1)) & 0xffff;
    char s[48];
    if (n < 5 || n > 5 + NAME_MAX_QL) return -1;
    for (unsigned i = 0; i < n; i++) s[i] = (char)lower(cpu_read_byte(a0 + 2 + i));
    s[n] = 0;
    int v = -1;
    for (int i = 0; i < NVOL; i++)
        if (W.v[i].on && memcmp(s, vol_dev[i], 5) == 0) v = i;
    if (v < 0 && memcmp(s, "mdv1_", 5) == 0) v = boot_vol();
    if (v < 0) return -1;
    *vol = v;
    *dir = n == 5;
    if (*dir) return -2;
    const vol_t *vv = &W.v[v];
    for (int i = 0; i < vv->nf; i++) {
        const char *x = vv->f[i].name, *y = s + 5;
        while (*x && lower(*x) == *y) x++, y++;
        if (!*x && !*y) return i;
    }
    return -3;                                  // ours, not there
}

static int free_chan(void)
{
    for (int i = 0; i < MAX_CHANS; i++)
        if (!W.ch[i].used) return i;
    return -1;
}

static void do_open(void)
{
    set_reg(M68K_REG_D0, (uint32_t)ERR_NF);
    // (the drivers see every open first: mdv1_boot / win1_boot / flp1_boot is the boot)
    {
        const uint32_t a0 = reg(M68K_REG_A0);
        const unsigned n = (cpu_read_byte(a0) << 8 | cpu_read_byte(a0 + 1)) & 0xffff;
        if (n == 9) {
            char s[10];
            for (int i = 0; i < 9; i++) s[i] = (char)lower(cpu_read_byte(a0 + 2 + i));
            s[9] = 0;
            if (!strcmp(s, "mdv1_boot") || !strcmp(s, "win1_boot") || !strcmp(s, "flp1_boot")) ql_boot_opened();
        }
    }
    bool dir = false;
    int vol = -1;
    int f = parse_name(reg(M68K_REG_A0), &dir, &vol);
    if (f == -1 || f == -3) return;             // not ours / no such file: ERR.NF
    const unsigned key = reg(M68K_REG_D3) & 0xff;
    if (key == 2 || key == 3) { set_reg(M68K_REG_D0, (uint32_t)ERR_RO); return; }
    if (free_chan() < 0) { set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
    W.pend_vol = vol;
    W.pend_file = dir ? -1 : f;
    W.pend_dir = dir || key == 4;
    set_reg(M68K_REG_D0, 0);
}

static void do_open_block(void)
{
    const uint32_t a0 = reg(M68K_REG_A0);
    int c = free_chan();
    vol_t *v = &W.v[W.pend_vol];
    if (c < 0 || !v->on) { set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
    chan_t *ch = &W.ch[c];
    memset(ch, 0, sizeof *ch);
    ch->used = true;
    ch->vol = W.pend_vol;
    if (W.pend_dir) {
        ch->file = -1;
        ch->len = (uint32_t)v->nf * HDR;
    } else {
        const wfile_t *f = &v->f[W.pend_file];
        ch->file = W.pend_file;
        ch->len = f->len;
        ch->sect = W.pend_vol == V_WIN ? win_sectors(v, f->first, f->len + HDR, &ch->nsect)
                                       : flp_sectors(v, f->first, f->len + HDR, &ch->nsect);
        if (!ch->sect) { ch->used = false; set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
    }
    put_long(a0 + 0x18, (uint32_t)c);
    set_reg(M68K_REG_D0, 0);
}

static chan_t *chan_of(uint32_t a0)
{
    uint32_t c = get_long(a0 + 0x18);
    return c < MAX_CHANS && W.ch[c].used ? &W.ch[c] : NULL;
}

// n bytes of the channel at its position (the directory: its 64-byte entries)
static int chan_read(chan_t *ch, uint32_t pos, uint8_t *dst, uint32_t n)
{
    const vol_t *v = &W.v[ch->vol];
    if (ch->file >= 0) return sect_read(v, ch->sect, ch->nsect, pos + HDR, dst, n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = pos + i, e = p / HDR, o = p % HDR;
        dst[i] = e < (uint32_t)v->nf ? v->f[e].hdr[o] : 0;
    }
    return 0;
}

// n bytes from the channel to the QL at a1 (a1 and the position move on)
static int copy_out(chan_t *ch, uint32_t a1, uint32_t n)
{
    uint8_t buf[512];
    uint32_t done = 0;
    while (done < n) {
        uint32_t k = n - done < sizeof buf ? n - done : sizeof buf;
        if (chan_read(ch, ch->pos, buf, k)) return -1;
        for (uint32_t i = 0; i < k; i++) cpu_write_byte(a1 + done + i, buf[i]);
        ch->pos += k;
        done += k;
    }
    return 0;
}

static void do_io(void)
{
    const uint32_t a0 = reg(M68K_REG_A0), a1 = reg(M68K_REG_A1);
    const uint32_t d1 = reg(M68K_REG_D1), d2 = reg(M68K_REG_D2);
    chan_t *ch = chan_of(a0);
    int32_t err = 0;
    if (!ch) { set_reg(M68K_REG_D0, (uint32_t)ERR_BP); return; }
    const uint32_t left = ch->len - (ch->pos < ch->len ? ch->pos : ch->len);
    switch (reg(M68K_REG_D0) & 0xff) {
    case 0x00:                                  // IO.PEND
        err = left ? 0 : ERR_EF;
        break;
    case 0x01: {                                // IO.FBYTE
        uint8_t b;
        if (!left) { err = ERR_EF; break; }
        if (chan_read(ch, ch->pos, &b, 1)) { err = ERR_EF; break; }
        ch->pos++;
        set_reg(M68K_REG_D1, (d1 & ~0xffu) | b);
        break;
    }
    case 0x02: {                                // IO.FLINE: up to the LF
        const uint32_t room = d2 & 0xffff;
        uint32_t k = 0;
        uint8_t b = 0;
        while (k < room && k < left) {
            if (chan_read(ch, ch->pos, &b, 1)) break;
            cpu_write_byte(a1 + k, b);
            ch->pos++;
            k++;
            if (b == 10) break;
        }
        if (k == 0 && !left) err = ERR_EF;
        else if (b != 10 && k == room) err = ERR_BO;
        set_reg(M68K_REG_D1, k);
        set_reg(M68K_REG_A1, a1 + k);
        break;
    }
    case 0x03: {                                // IO.FSTRG
        const uint32_t want = d2 & 0xffff, k = want < left ? want : left;
        if (copy_out(ch, a1, k)) err = ERR_EF;
        else if (k < want) err = ERR_EF;
        set_reg(M68K_REG_D1, k);
        set_reg(M68K_REG_A1, a1 + k);
        break;
    }
    case 0x05: case 0x07: case 0x46: case 0x49: // writes
        err = ERR_RO;
        break;
    case 0x40: case 0x41:                       // FS.CHECK, FS.FLUSH
        break;
    case 0x42: case 0x43: {                     // FS.POSAB, FS.POSRE
        int64_t p = (reg(M68K_REG_D0) & 0xff) == 0x42 ? (int64_t)(int32_t)d1 : (int64_t)ch->pos + (int32_t)d1;
        if (p < 0) p = 0;
        if (p > ch->len) { p = ch->len; err = ERR_EF; }
        ch->pos = (uint32_t)p;
        set_reg(M68K_REG_D1, ch->pos);
        break;
    }
    case 0x45: {                                // FS.MDINF: the medium's name, its sectors
        const vol_t *v = &W.v[ch->vol];
        for (int i = 0; i < 10; i++) cpu_write_byte(a1 + i, (uint8_t)v->medium[i]);
        uint32_t sect = ch->vol == V_WIN ? (uint32_t)v->ngroups * (v->gsize / 512) : v->size / 512;
        if (sect > 0xffff) sect = 0xffff;
        set_reg(M68K_REG_D1, sect);             // (no free sectors: read only)
        set_reg(M68K_REG_A1, a1 + 10);
        break;
    }
    case 0x47: {                                // FS.HEADR: the header, its length the data's
        if (ch->file < 0) { err = ERR_BP; break; }
        uint8_t h[HDR];
        memcpy(h, W.v[ch->vol].f[ch->file].hdr, HDR);
        const uint32_t l = W.v[ch->vol].f[ch->file].len;
        h[0] = (uint8_t)(l >> 24); h[1] = (uint8_t)(l >> 16); h[2] = (uint8_t)(l >> 8); h[3] = (uint8_t)l;
        uint32_t k = d2 & 0xffff;
        if (k > HDR) k = HDR;
        for (uint32_t i = 0; i < k; i++) cpu_write_byte(a1 + i, h[i]);
        if (k < 14) err = ERR_BO;
        set_reg(M68K_REG_D1, k);
        set_reg(M68K_REG_A1, a1 + k);
        break;
    }
    case 0x48: {                                // FS.LOAD
        const uint32_t k = d2 < left ? d2 : left;
        if (copy_out(ch, a1, k)) err = ERR_EF;
        set_reg(M68K_REG_A1, a1 + k);
        break;
    }
    default:
        err = ERR_BP;
        break;
    }
    set_reg(M68K_REG_D0, (uint32_t)err);
}

static void do_close(void)
{
    chan_t *ch = chan_of(reg(M68K_REG_A0));
    if (ch) {
        free(ch->sect);
        memset(ch, 0, sizeof *ch);
    }
}

static void host_call(int fn)
{
    switch (fn) {
    case 1: do_open(); break;
    case 2: do_open_block(); break;
    case 3: do_io(); break;
    case 4: do_close(); break;
    default: break;                             // 5: the open given up
    }
}

void ql_windev_install(void)
{
    ql_set_extension(ql_windev_rom, sizeof ql_windev_rom, host_call);
}

// The same, with the procedures of the Next's QL core that do nothing here
// (FCOFF, FCON: the BOOT of its card): the header's word 4 points to them
void ql_windev_install_next(void)
{
    static uint8_t rom[sizeof ql_windev_rom];
    memcpy(rom, ql_windev_rom, sizeof rom);
    rom[4] = rom[sizeof rom - 2];
    rom[5] = rom[sizeof rom - 1];
    ql_set_extension(rom, sizeof rom, host_call);
}
