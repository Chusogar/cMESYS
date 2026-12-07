// romfs_sd.c - romfs on the boards' microSD (CYD and RP2040/RP2350), through
// the card access the QL and the computers use (ql_sd_esp.c / ql_sd_pico.c).
#include <stdio.h>
#include <string.h>
#include "romfs.h"
#include "romfs_sd.h"
#include "../drivers/computers/ql/ql_sd.h"

// (the RP2350/RP2040 port: clock, UART and PSRAM before the card is read)
void romfs_board_prepare(void) __attribute__((weak));

static bool ready(void)
{
    static int tries;
    if (ql_sd_ready()) return true;
    if (tries >= 2) return false;       // (no card: no long wait on every ROM)
    if (tries++ == 0 && romfs_board_prepare) romfs_board_prepare();
    return ql_sd_mount();
}

// For the "ROMS NOT FOUND" screen: the card, and on the ESP32 the heap
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
// (the CYD: the heap at boot, the allocations that failed)
void cyd_board_status(char *buf, size_t n) __attribute__((weak));

void romfs_board_status(char *buf, size_t n)
{
    const char *e = ql_sd_error();
    int k = snprintf(buf, n, "microSD: %s%s", ql_sd_ready() ? "mounted" : "NOT MOUNTED ", ql_sd_ready() ? "" : (e && e[0] ? e : "(no card?)"));
#ifdef ESP_PLATFORM
    if (k > 0 && (size_t)k < n)
        snprintf(buf + k, n - (size_t)k, "\nheap: %u free, %u in one block", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
#else
    (void)k;
#endif
    if (cyd_board_status) {
        size_t at = strlen(buf);
        if (at + 2 < n) {
            buf[at++] = '\n';
            cyd_board_status(buf + at, n - at);
        }
    }
}

// --- the ROM pack: ROM files (MAME's .zips) put into the firmware image, in
// the flash partition "rompack" (tools/cyd_rompack.py): read before the card,
// as the folder "rompack". Format: "CMPK", count, then {name[56], offset,
// size} entries, then the files.
#define PACK_DIR "rompack"
typedef struct { char name[56]; uint32_t off, size; } pack_ent;
static const uint8_t *pack;
static const pack_ent *pack_e;
static uint32_t pack_n;

#if defined(ESP_PLATFORM)
#include "esp_partition.h"
static void pack_find(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "rompack");
    const void *m = NULL;
    esp_partition_mmap_handle_t h;
    if (!p || esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &m, &h) != ESP_OK) return;
    const uint8_t *b = (const uint8_t *)m;
    if (b[0] != 'C' || b[1] != 'M' || b[2] != 'P' || b[3] != 'K') return;
    pack = b;
    pack_n = (uint32_t)(b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24);
    pack_e = (const pack_ent *)(b + 8);
    printf("romfs: a ROM pack of %u files in the flash\n", (unsigned)pack_n);
}
#elif defined(ROMFS_PACK_SIM)
#include <stdlib.h>
static void pack_find(void)             // (desktop tests: $ROMFS_PACK_FILE)
{
    FILE *f = fopen(getenv("ROMFS_PACK_FILE"), "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    fseek(f, 0, SEEK_SET);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); return; }
    fclose(f);
    pack = b;
    pack_n = (uint32_t)(b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24);
    pack_e = (const pack_ent *)(b + 8);
}
#else
static void pack_find(void) {}
#endif

static bool same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20)) return false;
    return !*a && !*b;
}

static const pack_ent *pack_at(const char *path)
{
    const size_t k = sizeof PACK_DIR;
    if (!pack || strncmp(path, PACK_DIR "/", k) != 0) return NULL;
    for (uint32_t i = 0; i < pack_n; i++)
        if (same_ci(pack_e[i].name, path + k)) return &pack_e[i];
    return NULL;
}

static bool is_pack(const void *h) { return pack && (const pack_ent *)h >= pack_e && (const pack_ent *)h < pack_e + pack_n; }

static void *sd_open(const char *path, uint32_t *size)
{
    if (strncmp(path, PACK_DIR "/", sizeof PACK_DIR) == 0) {
        const pack_ent *e = pack_at(path);
        if (e) *size = e->size;
        return (void *)e;
    }
    if (!ready()) return NULL;
    size_t n = 0;
    ql_sd_file *f = ql_sd_file_open(path, &n);
    if (f) *size = (uint32_t)n;
    return f;
}

static bool sd_read(void *h, uint32_t off, void *dst, uint32_t n)
{
    if (is_pack(h)) {
        const pack_ent *e = (const pack_ent *)h;
        if (off > e->size || n > e->size - off) return false;
        memcpy(dst, pack + e->off + off, n);
        return true;
    }
    return n == 0 || ql_sd_file_read((ql_sd_file *)h, off, (uint8_t *)dst, n);
}

static void sd_close(void *h)
{
    if (!is_pack(h)) ql_sd_file_close((ql_sd_file *)h);
}

static bool sd_list(const char *dir, void (*fn)(void *user, const char *name), void *user)
{
    if (strncmp(dir, PACK_DIR, sizeof PACK_DIR - 1) == 0 && (!dir[sizeof PACK_DIR - 1] || dir[sizeof PACK_DIR - 1] == '/')) {
        if (dir[sizeof PACK_DIR - 1]) return false;      // (no folders in it)
        for (uint32_t i = 0; i < pack_n; i++) fn(user, pack_e[i].name);
        return pack != NULL;
    }
    return ready() && ql_sd_list_dir(dir, fn, user);
}

static const romfs_io sd_io = { sd_open, sd_read, sd_close, sd_list };

void romfs_use_sd(void)
{
    static bool done;
    if (done) return;
    done = true;
    romfs_set_io(&sd_io);
    romfs_clear_dirs();
    pack_find();
    if (pack) romfs_add_dir(PACK_DIR);  // the ROM pack in the flash first
    romfs_add_dir("roms");              // roms/ at the card's root
#if !(defined(ESP_PLATFORM) && !defined(CMESYS_VGA32))
    romfs_add_dir("");                  // (the CYD: only roms/)
#endif
}
