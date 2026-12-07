// romimg.c - see romimg.h.
#include "romimg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool ri_rebuild;
static uint32_t game_key = 2166136261u;

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

bool ri_cached(const romimg *r) { return r->cached; }

const uint8_t *ri_finish(romimg *r, bool ok)
{
    if (!ok && !r->cached) r->err = true;      // (its slot stays not done)
    return ri_end(r);
}

// Where the images go: the flash on the boards without PSRAM (the CYD's
// "arccache" partition; the Pi Zero boards: the flash past the firmware),
// the RAM elsewhere. ROMIMG_FLASH_SIM: the flash over a file (desktop tests).
#if defined(ROMIMG_FLASH_SIM)
#define ROMIMG_FLASH 1
#elif defined(ESP_PLATFORM) && !defined(CMESYS_VGA32)
#include "sdkconfig.h"
#define ROMIMG_FLASH !CONFIG_SPIRAM
#elif defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define ROMIMG_FLASH 1
#else
#define ROMIMG_FLASH 0
#endif

// --- in the RAM ---------------------------------------------------------------
// --- RAM --------------------------------------------------------------------

static bool ram_begin(romimg *r, const char *name, uint32_t size, uint8_t fill)
{
    (void)name;
    memset(r, 0, sizeof *r);
    r->index = -1;
    r->size = size;
    r->ram = (uint8_t *)malloc(size ? size : 1);
    if (!r->ram) {
        fprintf(stderr, "romimg: no memory for %s (%u bytes)\n", name, (unsigned)size);
        r->err = true;
        return false;
    }
    memset(r->ram, fill, size);
    return true;
}

static void ram_write(romimg *r, uint32_t off, const void *src, uint32_t n)
{
    if (r->err || !r->ram) return;
    if (off > r->size || n > r->size - off) { r->err = true; return; }
    memcpy(r->ram + off, src, n);
}

static void ram_and(romimg *r, uint32_t off, const void *src, uint32_t n)
{
    if (r->err || !r->ram) return;
    if (off > r->size || n > r->size - off) { r->err = true; return; }
    for (uint32_t i = 0; i < n; i++) r->ram[off + i] &= ((const uint8_t *)src)[i];
}

static inline void ram_set(romimg *r, uint32_t off, uint8_t v)
{
    if (r->err || !r->ram) return;
    if (off >= r->size) { r->err = true; return; }
    r->ram[off] = v;
}

static const uint8_t *ram_end(romimg *r)
{
    if (r->err) { free(r->ram); r->ram = NULL; return NULL; }
    return r->ram;
}
#if !ROMIMG_FLASH
void ri_game(const char *id) { game_key = fnv(2166136261u, id, strlen(id)); }
bool ri_flash(void) { return false; }
bool ri_begin(romimg *r, const char *name, uint32_t size, uint8_t fill) { return ram_begin(r, name, size, fill); }
void ri_write(romimg *r, uint32_t off, const void *src, uint32_t n) { ram_write(r, off, src, n); }
void ri_set(romimg *r, uint32_t off, uint8_t v) { ram_set(r, off, v); }
void ri_and(romimg *r, uint32_t off, const void *src, uint32_t n) { ram_and(r, off, src, n); }
const uint8_t *ri_end(romimg *r) { return ram_end(r); }
void ri_free(const void *p) { free((void *)p); }
#else
// --- the flash ------------------------------------------------------------------
#define SECT 4096u
#if defined(ROMIMG_FLASH_SIM)
// a file standing for the flash (bits only go from 1 to 0 when written)
#define LOGE(...) (fprintf(stderr, "romimg: " __VA_ARGS__), fputc('\n', stderr))
#define LOGI LOGE
static uint8_t *sim;
static uint32_t fl_size;
static void sim_save(void)
{
    FILE *f = fopen(getenv("ROMIMG_FLASH_FILE"), "wb");
    if (f) { fwrite(sim, 1, fl_size, f); fclose(f); }
}
static bool fl_open(void)
{
    fl_size = 0x1000000;                // (the RP2350-PiZero's 16 MB)
    sim = (uint8_t *)malloc(fl_size);
    memset(sim, 0xff, fl_size);
    FILE *f = fopen(getenv("ROMIMG_FLASH_FILE"), "rb");
    if (f) { if (fread(sim, 1, fl_size, f)) {} fclose(f); }
    atexit(sim_save);
    return true;
}
static bool fl_read(uint32_t o, void *d, uint32_t n) { memcpy(d, sim + o, n); return true; }
static bool fl_erase(uint32_t o, uint32_t n)
{
    if (o % SECT || n % SECT || o + n > fl_size) return false;
    memset(sim + o, 0xff, n);
    return true;
}
static bool fl_write(uint32_t o, const void *src, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) sim[o + i] &= ((const uint8_t *)src)[i];
    return true;
}
static const uint8_t *fl_ptr(uint32_t o, uint32_t n) { (void)n; return sim + o; }
#elif defined(ESP_PLATFORM)
#include "esp_partition.h"
#include "esp_log.h"
#define LOGE(...) ESP_LOGE("romimg", __VA_ARGS__)
#define LOGI(...) ESP_LOGI("romimg", __VA_ARGS__)
static const esp_partition_t *part;
static uint32_t fl_size;
static bool fl_open(void)
{
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "arccache");
    if (!part) return false;
    fl_size = part->size;
    return true;
}
static bool fl_read(uint32_t o, void *d, uint32_t n) { return esp_partition_read(part, o, d, n) == ESP_OK; }
static bool fl_erase(uint32_t o, uint32_t n) { return esp_partition_erase_range(part, o, n) == ESP_OK; }
static bool fl_write(uint32_t o, const void *s, uint32_t n) { return esp_partition_write(part, o, s, n) == ESP_OK; }
static const uint8_t *fl_ptr(uint32_t o, uint32_t n)
{
    const void *p = NULL;
    esp_partition_mmap_handle_t h;
    if (esp_partition_mmap(part, o, n ? n : 1, ESP_PARTITION_MMAP_DATA, &p, &h) != ESP_OK) return NULL;
    return (const uint8_t *)p;
}
#else
// the RP2040 / RP2350: the flash past the firmware (read in place through the
// XIP cache, as the ROMs built in were). Written only while the ROMs load,
// before the second core and the HDMI start: interrupts off is enough.
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#define LOGE(...) (printf("romimg: " __VA_ARGS__), printf("\n"))
#define LOGI LOGE
extern char __flash_binary_end;
static uint32_t fl_base, fl_size;
static bool fl_open(void)
{
    const uint32_t end = (uint32_t)((uintptr_t)&__flash_binary_end - XIP_BASE);
    fl_base = (end + 0x10000u + 0xffffu) & ~0xffffu;          // (64 KB past the firmware)
    if (fl_base >= PICO_FLASH_SIZE_BYTES) return false;
    fl_size = PICO_FLASH_SIZE_BYTES - fl_base;
    return true;
}
static bool fl_read(uint32_t o, void *d, uint32_t n) { memcpy(d, (const void *)(XIP_BASE + fl_base + o), n); return true; }
static bool fl_erase(uint32_t o, uint32_t n)
{
    const uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(fl_base + o, n);
    restore_interrupts(irq);
    return true;
}
static bool fl_write(uint32_t o, const void *s, uint32_t n)
{
    // (flash_range_program: whole 256-byte pages, from RAM)
    const uint32_t irq = save_and_disable_interrupts();
    flash_range_program(fl_base + o, (const uint8_t *)s, n);
    restore_interrupts(irq);
    return true;
}
static const uint8_t *fl_ptr(uint32_t o, uint32_t n) { (void)n; return (const uint8_t *)(XIP_BASE + fl_base + o); }
#endif

// A header sector (the images of the last game: key, place, done), then the
// images one after another, each from a sector boundary. Writes go through a
// two-sector RAM window; a sector already written is read back when it is
// written again (and erased again only if a bit goes from 0 to 1).
#define MAGIC 0x524f4d31u               // "ROM1"
#define SLOTS 63                        // (the header: 1 KB)
typedef struct { uint32_t key, off, size, done; } slot;
static struct { uint32_t magic, n; slot e[SLOTS]; uint32_t pad[(1024 - 8 - SLOTS * 16) / 4]; } hdr;   // (1 KB: whole pages)
static bool use_ram;                    // (no flash for them, or a board with PSRAM)
// A board with PSRAM keeps them there (romimg_board_ram, from its port).
bool romimg_board_ram(void) __attribute__((weak));
// The board shows that the first boot takes a while (the CYD's screen).
void romimg_board_busy(void) __attribute__((weak));
static bool opened;
static int nslots;
static uint32_t cursor = SECT;
static uint8_t written[(0x1000000 / SECT) / 8];  // sectors programmed on this boot
static struct { uint8_t *buf; int sector; bool dirty; } win[2] = {{NULL, -1, false}, {NULL, -1, false}};
static int win_next;

static bool hdr_write(void)
{
    return fl_erase(0, SECT) && fl_write(0, &hdr, sizeof hdr);
}

bool ri_flash(void) { return opened && !use_ram; }

void ri_game(const char *id)
{
    const uint32_t k = fnv(2166136261u, id, strlen(id));
    if (opened && k == game_key && nslots) return;     // (the same game again: its images go on)
    game_key = k;
    nslots = 0;
    cursor = SECT;
    use_ram = romimg_board_ram && romimg_board_ram();
    if (!opened && !use_ram) {
        if (!fl_open()) { LOGE("no flash for the ROM images: in the RAM"); use_ram = true; return; }
        opened = true;
        if (!fl_read(0, &hdr, sizeof hdr) || hdr.magic != MAGIC || hdr.n > SLOTS || ri_rebuild) {
            memset(&hdr, 0, sizeof hdr);
            hdr.magic = MAGIC;
        }
    }
}

static bool win_flush(int w)
{
    if (win[w].sector < 0 || !win[w].dirty) return true;
    const uint32_t at = (uint32_t)win[w].sector * SECT;
    const int s = win[w].sector;
    if (written[s / 8] & (1 << (s % 8))) {
        // programmed before: only clearing bits is a plain write
        static uint8_t old[256];
        bool need_erase = false;
        for (uint32_t o = 0; o < SECT && !need_erase; o += sizeof old) {
            if (!fl_read(at + o, old, sizeof old)) return false;
            for (uint32_t i = 0; i < sizeof old; i++)
                if (win[w].buf[o + i] & ~old[i]) { need_erase = true; break; }
        }
        if (need_erase && !fl_erase(at, SECT)) return false;
    }
    if (!fl_write(at, win[w].buf, SECT)) return false;
    written[s / 8] |= (uint8_t)(1 << (s % 8));
    win[w].dirty = false;
    return true;
}

// The window holding the partition's sector `s` (of image r, initial byte fill).
static uint8_t *win_get(romimg *r, int s, uint8_t fill)
{
    for (int w = 0; w < 2; w++)
        if (win[w].buf && win[w].sector == s) return win[w].buf;
    const int w = win_next;
    win_next ^= 1;
    if (!win[w].buf && !(win[w].buf = (uint8_t *)malloc(SECT))) return NULL;
    if (!win_flush(w)) return NULL;
    win[w].sector = s;
    if (written[s / 8] & (1 << (s % 8))) {
        if (!fl_read((uint32_t)s * SECT, win[w].buf, SECT)) return NULL;
    } else {
        memset(win[w].buf, fill, SECT);
        win[w].dirty = true;           // (the fill is part of the image)
    }
    (void)r;
    return win[w].buf;
}

static uint8_t fills[SLOTS];

bool ri_begin(romimg *r, const char *name, uint32_t size, uint8_t fill)
{
    if (use_ram) return ram_begin(r, name, size, fill);
    memset(r, 0, sizeof *r);
    r->size = size;
    if (!opened) { r->err = true; return false; }
    r->index = nslots++;
    if (r->index >= SLOTS) { r->err = true; return false; }
    uint32_t k = fnv(game_key, name, strlen(name));
    k = fnv(k, &size, 4);
    r->off = cursor;
    cursor += (size + SECT - 1) / SECT * SECT;
    if (cursor > fl_size) {
        LOGE("%s does not fit in the flash (%u bytes)", name, (unsigned)size);
        r->err = true;
        return false;
    }
    const slot *e = &hdr.e[r->index];
    if ((uint32_t)r->index < hdr.n && e->key == k && e->off == r->off && e->size == size && e->done) {
        r->cached = true;
        return false;
    }
    LOGI("building %s (%u bytes)", name, (unsigned)size);
    static bool said;
    if (!said && romimg_board_busy) romimg_board_busy();
    said = true;
    hdr.n = (uint32_t)r->index;          // what follows has to be redone
    hdr.e[r->index] = (slot){k, r->off, size, 0};
    fills[r->index] = fill;
    for (uint32_t s = r->off / SECT; s < (r->off + size + SECT - 1) / SECT; s++)
        written[s / 8] &= (uint8_t)~(1 << (s % 8));
    if (!hdr_write() || !fl_erase(r->off, (size + SECT - 1) / SECT * SECT)) {
        r->err = true;
        return false;
    }
    return true;
}

static void put(romimg *r, uint32_t off, const void *src, uint32_t n, bool and)
{
    if (r->index < 0) { if (and) ram_and(r, off, src, n); else ram_write(r, off, src, n); return; }
    if (r->cached || r->err) return;
    if (off > r->size || n > r->size - off) { r->err = true; return; }
    const uint8_t *p = (const uint8_t *)src;
    uint32_t at = r->off + off;
    while (n) {
        uint8_t *b = win_get(r, (int)(at / SECT), fills[r->index]);
        if (!b) { r->err = true; return; }
        const uint32_t in = at % SECT, k = SECT - in < n ? SECT - in : n;
        if (and) for (uint32_t i = 0; i < k; i++) b[in + i] &= p[i];
        else memcpy(b + in, p, k);
        for (int w = 0; w < 2; w++)
            if (win[w].buf == b) win[w].dirty = true;
        p += k;
        at += k;
        n -= k;
    }
}

void ri_write(romimg *r, uint32_t off, const void *src, uint32_t n) { put(r, off, src, n, false); }
void ri_and(romimg *r, uint32_t off, const void *src, uint32_t n) { put(r, off, src, n, true); }
void ri_set(romimg *r, uint32_t off, uint8_t v) { ri_write(r, off, &v, 1); }

void ri_free(const void *p)
{
    if (use_ram) free((void *)p);       // (in the flash: nothing to do)
}

const uint8_t *ri_end(romimg *r)
{
    if (r->index < 0) return ram_end(r);
    if (r->err) return NULL;
    if (!r->cached) {
        // the sectors never written hold the fill too
        const uint32_t first = r->off / SECT, last = (r->off + r->size + SECT - 1) / SECT;
        for (uint32_t s = first; s < last && !r->err; s++)
            if (!(written[s / 8] & (1 << (s % 8)))) {
                bool in_win = false;
                for (int w = 0; w < 2; w++) in_win |= win[w].buf && win[w].sector == (int)s;
                if (!in_win && fills[r->index] != 0xff && !win_get(r, (int)s, fills[r->index])) r->err = true;
            }
        for (int w = 0; w < 2; w++)
            if (!win_flush(w)) r->err = true;
        for (int w = 0; w < 2; w++) {
            free(win[w].buf);
            win[w].buf = NULL;
            win[w].sector = -1;
        }
        if (!r->err) {
            hdr.e[r->index].done = 1;
            if (hdr.n < (uint32_t)r->index + 1) hdr.n = (uint32_t)r->index + 1;
            if (!hdr_write()) r->err = true;
        }
        if (r->err) return NULL;
    }
    const uint8_t *p = fl_ptr(r->off, r->size);
    if (!p) LOGE("mmap failed");
    return p;
}
#endif
