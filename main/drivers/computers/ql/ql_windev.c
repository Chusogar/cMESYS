// ql_windev.c - the QL's WIN device (ql_windev.h).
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

typedef struct {
    char name[NAME_MAX_QL + 1];
    uint8_t hdr[HDR];               // the directory entry
    uint32_t len;                   // the data's bytes (without the 64)
    uint16_t first;                 // the first group
} wfile_t;

typedef struct {
    bool used;
    int file;                       // -1: the directory
    uint32_t pos, len;
    uint16_t *groups;               // the file's chain
    int ngroups;
} chan_t;

static struct {
    ql_windev_read_fn read;
    void *user;
    uint32_t size, gsize;
    uint16_t ngroups, *map;
    wfile_t *f;
    int nf, cap;
    char medium[10];
    chan_t ch[MAX_CHANS];
    int pend_file;                  // the open in progress (call 1 to call 2)
    bool pend_dir;
} W;

bool ql_windev_is(const uint8_t *h, size_t n) { return h && n >= 4 && memcmp(h, "QLWA", 4) == 0; }
bool ql_windev_mounted(void) { return W.map != NULL; }
int ql_windev_files(void) { return W.nf; }

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }

// ---- the container ----

// A chain's groups (malloc'd), enough for len bytes
static uint16_t *chain_groups(unsigned first, uint32_t len, int *n)
{
    int want = (int)((len + W.gsize - 1) / W.gsize);
    if (want <= 0) want = 1;
    uint16_t *g = (uint16_t *)malloc(sizeof *g * want);
    if (!g) return NULL;
    unsigned at = first;
    int k = 0;
    while (k < want && at && at < W.ngroups) {
        g[k++] = (uint16_t)at;
        at = W.map[at];
    }
    if (k < want) { free(g); return NULL; }
    *n = k;
    return g;
}

// len bytes of a chain at pos
static int chain_read(const uint16_t *g, int ng, uint32_t pos, uint8_t *dst, uint32_t len)
{
    while (len) {
        uint32_t gi = pos / W.gsize, o = pos % W.gsize, take = W.gsize - o;
        if ((int)gi >= ng) return -1;
        if (take > len) take = len;
        if (W.read(W.user, (uint32_t)g[gi] * W.gsize + o, dst, take)) return -1;
        dst += take;
        pos += take;
        len -= take;
    }
    return 0;
}

static void walk(unsigned first, uint32_t len, int depth)
{
    if (depth > 8 || len < HDR || len > 1u << 20) return;
    int ng = 0;
    uint16_t *g = chain_groups(first, len, &ng);
    uint8_t *dir = g ? (uint8_t *)malloc(len) : NULL;
    if (!dir || chain_read(g, ng, 0, dir, len)) { free(g); free(dir); return; }
    free(g);
    for (uint32_t o = HDR; o + HDR <= len && W.nf < MAX_FILES; o += HDR) {
        const uint8_t *e = dir + o;
        uint32_t flen = be32(e);
        unsigned nl = be16(e + 0x0e);
        if (flen < HDR || nl == 0 || nl > NAME_MAX_QL) continue;        // empty / deleted
        if (e[5] == 0xff) {                                             // a folder
            walk(be16(e + 0x3a), flen, depth + 1);
            continue;
        }
        if (W.nf == W.cap) {                                            // (as many as there are)
            int cap = W.cap ? W.cap * 2 : 16;
            wfile_t *nfv = (wfile_t *)realloc(W.f, sizeof *nfv * cap);
            if (!nfv) break;
            W.f = nfv;
            W.cap = cap;
        }
        wfile_t *f = &W.f[W.nf++];
        memcpy(f->name, e + 0x10, nl);
        f->name[nl] = 0;
        memcpy(f->hdr, e, HDR);
        f->len = flen - HDR;
        f->first = (uint16_t)be16(e + 0x3a);
    }
    free(dir);
}

void ql_windev_unmount(void)
{
    for (int i = 0; i < MAX_CHANS; i++) {
        free(W.ch[i].groups);
        W.ch[i].groups = NULL;
        W.ch[i].used = false;
    }
    free(W.map);
    free(W.f);
    W.map = NULL;
    W.f = NULL;
    W.nf = W.cap = 0;
}

bool ql_windev_mount(ql_windev_read_fn fn, void *user, uint32_t size, const char **why)
{
    static const char *dummy;
    if (!why) why = &dummy;
    ql_windev_unmount();
    uint8_t h[HDR];
    if (!fn || size < HDR || fn(user, 0, h, HDR) || !ql_windev_is(h, HDR)) {
        *why = "not a QXL.WIN hard disk";
        return false;
    }
    W.read = fn;
    W.user = user;
    W.size = size;
    W.gsize = be16(h + 0x22) * 512u;
    W.ngroups = (uint16_t)be16(h + 0x2a);
    if (!W.gsize || !W.ngroups || 0x40 + 2u * W.ngroups > size) {
        *why = "a damaged QXL.WIN header";
        return false;
    }
    uint8_t *raw = (uint8_t *)malloc(2u * W.ngroups);
    W.map = (uint16_t *)malloc(sizeof *W.map * W.ngroups);
    if (!raw || !W.map || fn(user, 0x40, raw, 2u * W.ngroups)) {
        free(raw);
        ql_windev_unmount();
        *why = "out of memory";
        return false;
    }
    for (unsigned i = 0; i < W.ngroups; i++) W.map[i] = (uint16_t)be16(raw + 2 * i);
    free(raw);
    memset(W.medium, ' ', sizeof W.medium);
    for (unsigned i = 0; i < be16(h + 4) && i < 10; i++) W.medium[i] = (char)h[6 + i];
    walk(be16(h + 0x34), be32(h + 0x36), 0);
    if (W.nf == 0) {
        ql_windev_unmount();
        *why = "no files in the QXL.WIN";
        return false;
    }
    return true;
}

typedef struct { const uint8_t *d; uint32_t n; } mem_t;
static mem_t mem_src;
static int mem_read(void *u, uint32_t off, void *dst, uint32_t len)
{
    const mem_t *m = (const mem_t *)u;
    if (off > m->n || len > m->n - off) return -1;
    memcpy(dst, m->d + off, len);
    return 0;
}

bool ql_windev_mount_mem(const uint8_t *data, uint32_t size, const char **why)
{
    mem_src.d = data;
    mem_src.n = size;
    return ql_windev_mount(mem_read, &mem_src, size, why);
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

// win1_<name> (or mdv1_<name> with mdv1 empty): the file, -2 the directory, -1 not ours
static int parse_name(uint32_t a0, bool *dir)
{
    unsigned n = (cpu_read_byte(a0) << 8 | cpu_read_byte(a0 + 1)) & 0xffff;
    char s[48];
    if (n < 5 || n > 5 + NAME_MAX_QL) return -1;
    for (unsigned i = 0; i < n; i++) s[i] = (char)lower(cpu_read_byte(a0 + 2 + i));
    s[n] = 0;
    const bool win = memcmp(s, "win1_", 5) == 0;
    const bool mdv = memcmp(s, "mdv1_", 5) == 0 && !ql_cart_loaded(0);
    if (!win && !mdv) return -1;
    *dir = n == 5;
    if (*dir) return -2;
    for (int i = 0; i < W.nf; i++) {
        const char *a = W.f[i].name, *b = s + 5;
        while (*a && lower(*a) == *b) a++, b++;
        if (!*a && !*b) return i;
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
    // (the drivers see every open first: mdv1_boot / win1_boot is the boot)
    {
        const uint32_t a0 = reg(M68K_REG_A0);
        const unsigned n = (cpu_read_byte(a0) << 8 | cpu_read_byte(a0 + 1)) & 0xffff;
        if (n == 9) {
            char s[10];
            for (int i = 0; i < 9; i++) s[i] = (char)lower(cpu_read_byte(a0 + 2 + i));
            s[9] = 0;
            if (!strcmp(s, "mdv1_boot") || !strcmp(s, "win1_boot")) ql_boot_opened();
        }
    }
    if (!W.map) return;
    bool dir = false;
    int f = parse_name(reg(M68K_REG_A0), &dir);
    if (f == -1 || f == -3) return;             // not ours / no such file: ERR.NF
    const unsigned key = reg(M68K_REG_D3) & 0xff;
    if (key == 2 || key == 3) { set_reg(M68K_REG_D0, (uint32_t)ERR_RO); return; }
    if (free_chan() < 0) { set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
    W.pend_file = dir ? -1 : f;
    W.pend_dir = dir || key == 4;
    set_reg(M68K_REG_D0, 0);
}

static void do_open_block(void)
{
    const uint32_t a0 = reg(M68K_REG_A0);
    int c = free_chan();
    if (c < 0) { set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
    chan_t *ch = &W.ch[c];
    memset(ch, 0, sizeof *ch);
    ch->used = true;
    if (W.pend_dir) {
        ch->file = -1;
        ch->len = (uint32_t)W.nf * HDR;
    } else {
        const wfile_t *f = &W.f[W.pend_file];
        ch->file = W.pend_file;
        ch->len = f->len;
        ch->groups = chain_groups(f->first, f->len + HDR, &ch->ngroups);
        if (!ch->groups) { ch->used = false; set_reg(M68K_REG_D0, (uint32_t)ERR_OM); return; }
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
    if (ch->file >= 0) return chain_read(ch->groups, ch->ngroups, pos + HDR, dst, n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = pos + i, e = p / HDR, o = p % HDR;
        dst[i] = e < (uint32_t)W.nf ? W.f[e].hdr[o] : 0;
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
        for (int i = 0; i < 10; i++) cpu_write_byte(a1 + i, (uint8_t)W.medium[i]);
        uint32_t sect = (uint32_t)W.ngroups * (W.gsize / 512);
        if (sect > 0xffff) sect = 0xffff;
        set_reg(M68K_REG_D1, sect);             // (no free sectors: read only)
        set_reg(M68K_REG_A1, a1 + 10);
        break;
    }
    case 0x47: {                                // FS.HEADR: the header, its length the data's
        if (ch->file < 0) { err = ERR_BP; break; }
        uint8_t h[HDR];
        memcpy(h, W.f[ch->file].hdr, HDR);
        const uint32_t l = W.f[ch->file].len;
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
        free(ch->groups);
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
