// arc_util.c - the helpers of arc.h: ROMs (romfs), graphics decoding and
// resistor networks, as dsp-cpp's RomLoader, GfxSet and gfx.cpp.
#include "arc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../rom/romfs.h"
#if defined(ARC_FLASH_SIM)
#define ARC_FLASH_CACHE 1
#include "arc_flash_sim.h"
#elif defined(ESP_PLATFORM)
#include "sdkconfig.h"
#if !CONFIG_SPIRAM
#define ARC_FLASH_CACHE 1
#include "esp_partition.h"
#include "esp_log.h"
#endif
#endif

bool arc_load(const arc_rom *r, int n, uint8_t *dst, size_t dst_size)
{
    for (int i = 0; i < n; i++) {
        if (!r[i].name) continue;
        if (r[i].offset + r[i].size > dst_size) {
            romfs_missing(arc_game.sets, r[i].name);
            return false;
        }
        bool ok = false;
        const char *s = r[i].name;
        while (!ok) {                   // the '|' alternatives, then by CRC (romfs)
            const char *bar = strchr(s, '|');
            char name[64];
            const size_t len = bar ? (size_t)(bar - s) : strlen(s);
            if (len >= sizeof name) break;
            memcpy(name, s, len);
            name[len] = 0;
            ok = romfs_get_into(arc_game.sets, name, r[i].crc, dst + r[i].offset, r[i].size);
            if (!bar) break;
            s = bar + 1;
        }
        if (!ok) return false;
    }
    return true;
}

static inline unsigned get_bit(const uint8_t *rom, size_t len, int b)
{
    const size_t i = (size_t)b >> 3;
    return i < len ? (rom[i] >> (7 - (b & 7))) & 1 : 0;
}

void arc_gfx_decode_into(const arc_layout *l, const uint8_t *rom, size_t rom_len, uint8_t *set, int first)
{
    const int sz = l->width * l->height;
    uint8_t *tmp = (l->rotate_cw || l->rotate_ccw) ? (uint8_t *)malloc((size_t)sz) : NULL;
    for (int n = 0; n < l->total; n++) {
        uint8_t *px = set + (size_t)(first + n) * (size_t)sz;
        const int base = n * l->char_increment;
        int k = 0;
        for (int y = 0; y < l->height; y++)
            for (int x = 0; x < l->width; x++) {
                unsigned v = 0;
                for (int p = 0; p < l->planes; p++) {
                    const unsigned bit = get_bit(rom, rom_len, l->plane_offsets[p] + l->y_offsets[y] + l->x_offsets[x] + base);
                    v |= bit << (l->lsb_first ? p : (l->planes - 1 - p));
                }
                px[k++] = (uint8_t)v;
            }
        if (tmp && l->rotate_cw) {
            memcpy(tmp, px, (size_t)sz);
            for (int row = 0; row < l->height; row++)
                for (int col = 0; col < l->width; col++)
                    px[row * l->width + col] = tmp[(l->height - 1 - col) * l->width + row];
        }
        if (tmp && l->rotate_ccw) {
            memcpy(tmp, px, (size_t)sz);
            for (int row = 0; row < l->height; row++)
                for (int col = 0; col < l->width; col++)
                    px[row * l->width + col] = tmp[col * l->width + (l->width - 1 - row)];
        }
    }
    free(tmp);
}

uint8_t *arc_gfx_decode(const arc_layout *l, const uint8_t *rom, size_t rom_len)
{
    uint8_t *set = (uint8_t *)calloc((size_t)l->total, (size_t)(l->width * l->height));
    if (set) arc_gfx_decode_into(l, rom, rom_len, set, 0);
    return set;
}

void arc_resistor_weights(double min_v, double max_v, double scaler, const arc_resnet *nets, int nnets,
                          double out[][8])
{
    double max_out[8] = { 0 };
    for (int net = 0; net < nnets; net++) {
        const arc_resnet *c = &nets[net];
        for (int n = 0; n < c->n; n++) {
            double r0 = c->pulldown == 0 ? 1.0 / 1e12 : 1.0 / c->pulldown;
            double r1 = c->pullup == 0 ? 1.0 / 1e12 : 1.0 / c->pullup;
            for (int j = 0; j < c->n; j++) {
                const double r = c->r[j];
                if (r == 0.0) continue;
                if (j == n) r1 += 1.0 / r;
                else r0 += 1.0 / r;
            }
            r0 = 1.0 / r0;
            r1 = 1.0 / r1;
            double v = (max_v - min_v) * r0 / (r1 + r0) + min_v;
            if (v < min_v) v = min_v;
            if (v > max_v) v = max_v;
            out[net][n] = v;
            max_out[net] += v;
        }
    }
    double scale = scaler;
    if (scaler < 0.0) {
        double m = 0.0;
        for (int net = 0; net < nnets; net++) if (max_out[net] > m) m = max_out[net];
        scale = m != 0.0 ? max_v / m : 0.0;
    }
    for (int net = 0; net < nnets; net++)
        for (int n = 0; n < nets[net].n; n++) out[net][n] *= scale;
}

int arc_combine(const double *w, int n, unsigned bits)
{
    double r = 0.5;
    for (int i = 0; i < n; i++) r += w[i] * ((bits >> i) & 1);
    return (int)(r < 255.0 ? r : 255.0);
}

// ---------------------------------------------------------------------------
// Blobs (arc.h)

volatile bool arc_drawing;
volatile uint32_t arc_draw_seq;
const uint16_t *(*arc_frame_row_hook)(int y);

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

uint32_t arc_rom_key(const arc_rom *r, int n, uint32_t seed)
{
    uint32_t h = seed ^ 2166136261u;
    for (int i = 0; i < n; i++) {
        h = fnv(h, &r[i].crc, 4);
        h = fnv(h, &r[i].size, 4);
        h = fnv(h, &r[i].offset, 4);
    }
    return h;
}

static arc_blob *stream_blob;
static uint32_t stream_at;
static void stream_sink(void *u, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)u;
    arc_blob_write(stream_blob, stream_at + off, p, n);
}

static void blob_fill(arc_blob *b, uint32_t from, uint32_t to, uint8_t fill)
{
    uint8_t t[256];
    memset(t, fill, sizeof t);
    while (from < to && !b->err) {
        const uint32_t k = to - from < sizeof t ? to - from : (uint32_t)sizeof t;
        arc_blob_write(b, from, t, k);
        from += k;
    }
}


// arc_blob_load_pair: a part of the even ROM at a time (PAIR_CHUNK bytes, the
// whole file streamed for each), then the odd one streamed beside it
#define PAIR_CHUNK 0x4000u
static struct { arc_blob *b; uint8_t *first; uint32_t at, from, n; uint8_t out[512]; } pair;
static void pair_keep(void *u, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)u;
    for (uint32_t i = 0; i < n; i++)
        if (off + i >= pair.from && off + i < pair.from + pair.n) pair.first[off + i - pair.from] = p[i];
}
static void pair_sink(void *u, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)u;
    while (n) {                         // the odd bytes of this part, beside the even ones kept
        if (off < pair.from) {
            const uint32_t skip = pair.from - off < n ? pair.from - off : n;
            off += skip, p += skip, n -= skip;
            continue;
        }
        if (off >= pair.from + pair.n) return;
        uint32_t m = n < sizeof pair.out / 2 ? n : (uint32_t)sizeof pair.out / 2;
        if (off + m > pair.from + pair.n) m = pair.from + pair.n - off;
        for (uint32_t i = 0; i < m; i++) {
            pair.out[i * 2] = pair.first[off - pair.from + i];
            pair.out[i * 2 + 1] = p[i];
        }
        arc_blob_write(pair.b, pair.at + off * 2, pair.out, m * 2);
        off += m, p += m, n -= m;
    }
}

// a ROM streamed to sink, by its name's '|' alternatives (then by CRC: romfs)
static bool stream_rom(const arc_rom *r, void (*sink)(void *u, uint32_t off, const uint8_t *p, uint32_t n))
{
    for (const char *s = r->name; s;) {
        const char *bar = strchr(s, '|');
        char name[64];
        const size_t len = bar ? (size_t)(bar - s) : strlen(s);
        if (len >= sizeof name) return false;
        memcpy(name, s, len);
        name[len] = 0;
        if (romfs_stream(arc_game.sets, name, r->crc, r->size, sink, NULL)) return true;
        s = bar ? bar + 1 : NULL;
    }
    return false;
}

bool arc_blob_load_pair(arc_blob *b, const arc_rom *even, const arc_rom *odd, uint32_t at)
{
    if (b->cached) return true;
    if (even->size != odd->size || at + even->size * 2 > b->size) return false;
    const uint32_t chunk = even->size < PAIR_CHUNK ? even->size : PAIR_CHUNK;
    uint8_t *first = (uint8_t *)malloc(chunk);
    bool ok = first != NULL;
    pair.b = b, pair.first = first, pair.at = at;
    for (uint32_t from = 0; ok && from < even->size; from += chunk) {
        pair.from = from;
        pair.n = even->size - from < chunk ? even->size - from : chunk;
        ok = stream_rom(even, pair_keep) && stream_rom(odd, pair_sink);
        if (!ok && !romfs_error()[0]) romfs_missing(arc_game.sets, even->name);
    }
    free(first);
    return ok;
}

bool arc_blob_load(arc_blob *b, const arc_rom *r, int n) { return arc_blob_load_fill(b, r, n, 0); }

bool arc_blob_load_fill(arc_blob *b, const arc_rom *r, int n, uint8_t fill)
{
    uint32_t pos = 0;                   // (fill: up to here written)
    // in order of offset, as the flash is written forward
    int order[64];
    if (n > 64) return false;
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && r[order[j]].offset < r[order[j - 1]].offset; j--) {
            const int t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
    for (int k = 0; k < n; k++) {
        const arc_rom *e = &r[order[k]];
        if (!e->name) continue;
        if (k && r[order[k - 1]].name && r[order[k - 1]].offset == e->offset && r[order[k - 1]].size == e->size &&
            r[order[k - 1]].crc == e->crc)
            continue;                   // the same ROM twice (MAME lists some so): once
        if (e->offset + e->size > b->size) {
            romfs_missing(arc_game.sets, e->name);
            return false;
        }
        // streamed in, a few KB at a time: no buffer of the ROM's size (the
        // flash cache's writes go forward: so do these, a file in order)
        if (b->cached) continue;
        if (fill && e->offset > pos) blob_fill(b, pos, e->offset, fill);
        if (e->offset + e->size > pos) pos = e->offset + e->size;
        bool got = false;
        for (const char *s = e->name; s && !got;) {     // the '|' alternatives, then by CRC (romfs)
            const char *bar = strchr(s, '|');
            char name[64];
            const size_t len = bar ? (size_t)(bar - s) : strlen(s);
            if (len >= sizeof name) break;
            memcpy(name, s, len);
            name[len] = 0;
            stream_at = e->offset;
            stream_blob = b;
            got = romfs_stream(arc_game.sets, name, e->crc, e->size, stream_sink, NULL);
            s = bar ? bar + 1 : NULL;
        }
        if (!got) return false;
    }
    if (fill && !b->cached) blob_fill(b, pos, b->size, fill);
    return true;
}

void arc_blob_gfx(arc_blob *b, const arc_layout *l, const uint8_t *rom, size_t rom_len, int first)
{
    const int sz = l->width * l->height;
    if (b->cached || b->err) return;
    if (b->ram && !b->err && b->cur < 0 && b->index < 0) {   // RAM: in place
        arc_gfx_decode_into(l, rom, rom_len, b->ram, first);
        return;
    }
    uint8_t *px = (uint8_t *)malloc((size_t)sz);
    if (!px) { b->err = true; return; }
    arc_layout one = *l;
    one.total = 1;
    for (int n = 0; n < l->total; n++) {
        for (int p = 0; p < l->planes; p++) one.plane_offsets[p] = l->plane_offsets[p] + n * l->char_increment;
        arc_gfx_decode_into(&one, rom, rom_len, px, 0);
        arc_blob_write(b, (uint32_t)(first + n) * (uint32_t)sz, px, (uint32_t)sz);
    }
    free(px);
}

const uint8_t *arc_blob_done(arc_blob *b, const char *name)
{
    const uint8_t *p = arc_blob_end(b);
    if (!p && !romfs_error()[0]) {      // (not a missing ROM: say which blob)
        char what[48];
        snprintf(what, sizeof what, "(%s: no room, or the flash)", name);
        romfs_missing(arc_game.sets, what);
    }
    return p;
}

const uint8_t *arc_gfx_blob(const char *name, const uint8_t *raw, size_t rom_len, const arc_layout *l, uint32_t key)
{
    if (!raw) return NULL;
    arc_blob b;
    if (arc_blob_begin(&b, name, (uint32_t)(l->total * l->width * l->height), key)) arc_blob_gfx(&b, l, raw, rom_len, 0);
    return arc_blob_done(&b, name);
}

const uint8_t *arc_gfx_roms(const char *name, const arc_rom *roms, int n, uint32_t rom_len, const arc_layout *l, uint32_t seed)
{
    char rn[48];
    snprintf(rn, sizeof rn, "%.40s.raw", name);
    const uint8_t *raw = arc_rom_blob(rn, roms, n, rom_len);
    const uint8_t *p = arc_gfx_blob(name, raw, rom_len, l, arc_rom_key(roms, n, seed ^ 0x47465831u));
    if (raw) arc_blob_free(raw);
    return p;
}

const uint8_t *arc_rom_blob_fill(const char *name, const arc_rom *roms, int n, uint32_t size, uint8_t fill)
{
    arc_blob b;
    if (arc_blob_begin(&b, name, size, arc_rom_key(roms, n, size ^ ((uint32_t)fill << 24))) &&
        !arc_blob_load_fill(&b, roms, n, fill))
        b.err = true;
    return arc_blob_done(&b, name);
}

const uint8_t *arc_rom_blob(const char *name, const arc_rom *roms, int n, uint32_t size)
{
    return arc_rom_blob_fill(name, roms, n, size, 0);
}

bool arc_lazy_init(arc_lazy *l, int w, int h, int rows, void (*render)(int y0, int y1, uint16_t *rows))
{
    l->w = w, l->h = h, l->rows = rows, l->render = render, l->band = -1;
    l->buf = (uint16_t *)calloc((size_t)w * (size_t)rows, 2);
    return l->buf != NULL;
}

bool arc_fb_init(arc_fb *f, int w, int h)
{
    f->w = w;
    f->h = h;
    for (int parts = 1; parts <= ARC_FB_PARTS && parts <= h; parts *= 2) {
        memset(f->part, 0, sizeof f->part);
        f->split = (h + parts - 1) / parts;
        bool ok = true;
        for (int i = 0; i < parts && ok && i * f->split < h; i++) {
            const int rows = (i + 1) * f->split <= h ? f->split : h - i * f->split;
            ok = (f->part[i] = (uint16_t *)calloc((size_t)w * rows, 2)) != NULL;
        }
        if (ok) return true;
        for (int i = 0; i < parts; i++) free(f->part[i]);
    }
    memset(f->part, 0, sizeof f->part);
    return false;
}

#if !ARC_FLASH_CACHE
// romimg.h: on the Pi Zero boards in the flash past the firmware (kept between
// boots), elsewhere in the RAM
bool arc_blob_begin(arc_blob *b, const char *name, uint32_t size, uint32_t key)
{
    static bool started;
    if (!started) {
        ri_game(arc_game.id);
        started = true;
    }
    memset(b, 0, sizeof *b);
    b->index = 0;                       // (not arc_blob_gfx's in-place RAM path)
    b->cur = -1;
    b->size = size;
    char nm[48];
    snprintf(nm, sizeof nm, "%.38s-%08x", name, (unsigned)key);
    const bool fill = ri_begin(&b->ri, nm, size, 0);
    b->cached = ri_cached(&b->ri);
    b->err = !fill && !b->cached;
    return fill;
}
void arc_blob_write(arc_blob *b, uint32_t off, const void *src, uint32_t n)
{
    ri_write(&b->ri, off, src, n);
}
const uint8_t *arc_blob_end(arc_blob *b) { return ri_finish(&b->ri, !b->err); }
void arc_blob_free(const uint8_t *p) { ri_free(p); }
#else
// in the RAM (b->index < 0): everywhere but the CYD, or with no arccache partition
static bool ram_begin(arc_blob *b, uint32_t size)
{
    memset(b, 0, sizeof *b);
    b->size = size;
    b->index = b->cur = -1;
    b->ram = (uint8_t *)calloc(1, size ? size : 1);
    if (!b->ram) { b->err = true; return false; }
    return true;
}

static void ram_write(arc_blob *b, uint32_t off, const void *src, uint32_t n)
{
    if (b->err || !b->ram || off + n > b->size) { b->err = true; return; }
    memcpy(b->ram + off, src, n);
}

static const uint8_t *ram_end(arc_blob *b)
{
    if (b->err) {
        free(b->ram);
        return NULL;
    }
    return b->ram;
}

// The flash: a header sector (the blobs of the last game built: key, place,
// done), then the blobs one after another, each from a sector boundary.
#define SECT 4096u
#define MAGIC 0x41524331u               // "ARC1"
typedef struct { uint32_t key, off, size, done; } blob_entry;
static struct { uint32_t magic, n; blob_entry e[64]; } hdr;
static const esp_partition_t *part;
static int blob_count;
static uint32_t cursor = SECT;
static struct { const void *p; esp_partition_mmap_handle_t h; } maps[64];

static bool cache_open(void)
{
    if (part) return true;
    static bool looked;
    if (looked) return false;
    looked = true;
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "arccache");
    if (!part) {
        ESP_LOGI("arc", "no arccache partition: the ROMs in the RAM");
        return false;
    }
    if (esp_partition_read(part, 0, &hdr, sizeof hdr) != ESP_OK || hdr.magic != MAGIC || hdr.n > 64) {
        memset(&hdr, 0, sizeof hdr);
        hdr.magic = MAGIC;
    }
    return true;
}

static bool hdr_write(void)
{
    return esp_partition_erase_range(part, 0, SECT) == ESP_OK && esp_partition_write(part, 0, &hdr, sizeof hdr) == ESP_OK;
}

static void flush(arc_blob *b, int sector)
{
    if (b->err) return;
    const uint32_t at = b->off + (uint32_t)sector * SECT;
    if (esp_partition_erase_range(part, at, SECT) != ESP_OK || esp_partition_write(part, at, b->ram, SECT) != ESP_OK)
        b->err = true;
}

bool arc_blob_begin(arc_blob *b, const char *name, uint32_t size, uint32_t key)
{
    if (!cache_open()) return ram_begin(b, size);
    memset(b, 0, sizeof *b);
    b->cur = -1;
    b->size = size;
    b->index = blob_count++;
    if (b->index >= 64) { b->err = true; return false; }
    uint32_t k = fnv(key ^ 2166136261u, arc_game.id, strlen(arc_game.id));
    k = fnv(k, name, strlen(name));
    k = fnv(k, &size, 4);
    b->off = cursor;
    cursor += (size + SECT - 1) / SECT * SECT;
    if (cursor > part->size) {
        ESP_LOGE("arc", "arccache: %s does not fit", name);
        b->err = true;
        return false;
    }
    const blob_entry *e = &hdr.e[b->index];
    if ((uint32_t)b->index < hdr.n && e->key == k && e->off == b->off && e->size == size && e->done) {
        b->cached = true;
        return false;
    }
    ESP_LOGI("arc", "arccache: writing %s (%u bytes)", name, (unsigned)size);
    hdr.n = (uint32_t)b->index;          // what follows has to be redone
    hdr.e[b->index] = (blob_entry){k, b->off, size, 0};
    b->ram = (uint8_t *)calloc(1, SECT);
    if (!b->ram || !hdr_write()) { b->err = true; return false; }
    return true;
}

void arc_blob_write(arc_blob *b, uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = (const uint8_t *)src;
    if (b->index < 0) { ram_write(b, off, src, n); return; }
    if (b->cached || b->err) return;
    if (off + n > b->size) { b->err = true; return; }
    while (n) {
        const int sec = (int)(off / SECT);
        if (sec != b->cur) {
            if (sec < b->cur) {         // backwards: not possible in the flash
                ESP_LOGE("arc", "arccache: a write goes back");
                b->err = true;
                return;
            }
            if (b->cur >= 0) flush(b, b->cur);
            memset(b->ram, 0, SECT);
            for (int g = b->cur + 1; g < sec; g++) flush(b, g);   // the gaps: zeros
            b->cur = sec;
        }
        const uint32_t in = off % SECT, k = SECT - in < n ? SECT - in : n;
        memcpy(b->ram + in, s, k);
        s += k;
        off += k;
        n -= k;
    }
}

const uint8_t *arc_blob_end(arc_blob *b)
{
    if (b->index < 0) return ram_end(b);
    if (!b->err && !b->cached) {
        const int last = (int)((b->size + SECT - 1) / SECT) - 1;
        if (b->cur >= 0) flush(b, b->cur);
        memset(b->ram, 0, SECT);
        for (int g = b->cur + 1; g <= last; g++) flush(b, g);
        if (!b->err) {
            hdr.e[b->index].done = 1;
            hdr.n = (uint32_t)b->index + 1;
            if (!hdr_write()) b->err = true;
        }
    }
    free(b->ram);
    b->ram = NULL;
    if (b->err) return NULL;
    const void *p = NULL;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(part, b->off, b->size ? b->size : 1, ESP_PARTITION_MMAP_DATA, &p, &h) != ESP_OK) {
        ESP_LOGE("arc", "arccache: mmap failed");
        return NULL;
    }
    for (int i = 0; i < 64; i++)
        if (!maps[i].p) {
            maps[i].p = p;
            maps[i].h = h;
            break;
        }
    return (const uint8_t *)p;
}

void arc_blob_free(const uint8_t *p)
{
    for (int i = 0; i < 64; i++)
        if (p && maps[i].p == p) {
            esp_partition_munmap(maps[i].h);
            maps[i].p = NULL;
            return;
        }
    free((void *)p);                    // (in the RAM)
}
#endif
