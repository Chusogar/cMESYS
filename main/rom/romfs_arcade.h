// romfs_arcade.h - helpers for the arcades' rom_load.c: their ROMs from
// storage (romfs.h), each file of its exact size, the same decoding as
// their tools/gen_roms_*.
#ifndef ROMFS_ARCADE_H
#define ROMFS_ARCADE_H
#include "romfs.h"
#include "romimg.h"
#include <stdlib.h>
#include <string.h>

// A ROM of exactly `size` bytes (malloc'd) or NULL (romfs_error() says which).
static inline uint8_t *ra_get(const char *const *sets, const char *name, uint32_t size, uint32_t crc)
{
    return romfs_get(sets, name, crc, size, NULL);
}

// One file into dst; false if it is missing.
static inline bool ra_into(const char *const *sets, const char *name, uint32_t size, uint32_t crc, uint8_t *dst)
{
    return romfs_get_into(sets, name, crc, dst, size);
}

// A file's bytes into the even (odd = 0) or odd (odd = 1) bytes of dst.
static inline bool ra_lane(const char *const *sets, const char *name, uint32_t size, uint32_t crc, uint8_t *dst, int odd)
{
    uint8_t *b = ra_get(sets, name, size, crc);
    if (!b) return false;
    for (uint32_t i = 0; i < size; i++) dst[2 * i + odd] = b[i];
    free(b);
    return true;
}

// MSB-first bit of a ROM (0 past its end), as MAME's gfx decoding reads it.
static inline unsigned ra_bit(const uint8_t *rom, uint32_t len, uint32_t b)
{
    uint32_t i = b >> 3;
    return i < len ? (rom[i] >> (7 - (b & 7))) & 1 : 0;
}

// --- into images (romimg.h: the CYD's flash) ----------------------------------
typedef struct { romimg *img; uint32_t off, stride; uint8_t x; uint32_t limit; } ra_sink_ctx;

static inline void ra_sink(void *u, uint32_t at, const uint8_t *p, uint32_t n)
{
    ra_sink_ctx *c = (ra_sink_ctx *)u;
    if (c->limit) {                     // (only the first `limit` bytes of the file)
        if (at >= c->limit) return;
        if (n > c->limit - at) n = c->limit - at;
    }
    if (c->stride == 1 && !c->x) {
        ri_write(c->img, c->off + at, p, n);
        return;
    }
    for (uint32_t i = 0; i < n; i++) ri_set(c->img, c->off + (at + i) * c->stride, (uint8_t)(p[i] ^ c->x));
}

// A file (streamed: any size) into an image: its byte i at off + i * stride,
// XORed with x. Nothing to do when the image is already there.
static inline bool ri_file(romimg *img, const char *const *sets, const char *name, uint32_t size, uint32_t crc,
                           uint32_t off, uint32_t stride, uint8_t x)
{
    if (ri_cached(img)) return true;
    ra_sink_ctx c = {img, off, stride, x, 0};
    return romfs_stream(sets, name, crc, size, ra_sink, &c);
}

// The first of `cands` found (any size; its first `limit` bytes) into an image.
static inline bool ri_file_any(romimg *img, const char *const *sets, const romfs_cand *cands, uint32_t off,
                               uint32_t stride, uint32_t limit)
{
    if (ri_cached(img)) return true;
    ra_sink_ctx c = {img, off, stride, 0, limit};
    for (const romfs_cand *k = cands; k->name; k++)
        if (romfs_stream(sets, k->name, k->crc, 0, ra_sink, &c)) return true;
    romfs_missing(sets, cands->name);
    return false;
}

// A ROM as an image of its own (no RAM on the boards: read in place, as the
// ROMs built in were); *ok goes false when it is missing.
static inline const uint8_t *ri_rom(const char *img, const char *const *sets, const char *name, uint32_t size,
                                    uint32_t crc, bool *ok)
{
    romimg r;
    ri_begin(&r, img, size, 0);
    *ok = *ok && ri_file(&r, sets, name, size, crc, 0, 1, 0);
    const uint8_t *p = ri_finish(&r, *ok);
    if (!p) *ok = false;
    return p;
}

// A file streamed through a mapping of its byte offsets into an image.
typedef struct { romimg *img; uint32_t (*map)(uint32_t at, uint32_t arg); uint32_t arg; } ra_map_ctx;
static inline void ra_map_sink(void *u, uint32_t at, const uint8_t *p, uint32_t n)
{
    ra_map_ctx *c = (ra_map_ctx *)u;
    for (uint32_t i = 0; i < n; i++) ri_set(c->img, c->map(at + i, c->arg), p[i]);
}
static inline bool ri_file_map(romimg *img, const char *const *sets, const char *name, uint32_t size, uint32_t crc,
                               uint32_t (*map)(uint32_t at, uint32_t arg), uint32_t arg)
{
    if (ri_cached(img)) return true;
    ra_map_ctx c = {img, map, arg};
    return romfs_stream(sets, name, crc, size, ra_map_sink, &c);
}

// A small ROM kept in the RAM, or NULL; *ok goes false when it is missing.
static inline uint8_t *ra_small(const char *const *sets, const char *name, uint32_t size, uint32_t crc, bool *ok)
{
    uint8_t *b = *ok ? ra_get(sets, name, size, crc) : NULL;
    if (!b) *ok = false;
    return b;
}

// After the images: the error to show when one did not fit (or the flash failed).
static inline void ra_no_room(const char *const *sets)
{
    if (!romfs_error()[0]) romfs_missing(sets, "(no room for the ROM images)");
}
#endif
