// romimg.h - big ROM images built at run time (interleaved programs, decoded
// graphics) without a buffer of their size. On the CYD (no PSRAM, ~250 KB of
// heap) they are written to the flash partition "arccache" through a
// two-sector window, kept between boots (rebuilt when the game, the image or
// its size change, or with BOOT held at power-on) and read in place through
// the flash cache, as the ROMs built into the firmware are. Elsewhere they
// are plain malloc'd buffers.
//
//   ri_game("outrun");
//   romimg a, b;
//   bool fill = ri_begin(&a, "main", 0x40000, 0xff) | ri_begin(&b, ...);
//   if (fill) { ri_file(&a, ...); ri_write(&b, ...); ... }
//   const uint8_t *pa = ri_end(&a);      // NULL: no room, or an error
//
// Images begun in the same order on every boot are found again. Writes go
// anywhere in the image, in any order (a byte written twice keeps the last).
#ifndef ROMIMG_H
#define ROMIMG_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t *ram;               // (RAM images)
    int index;                  // (flash images: the slot; -1 RAM)
    uint32_t off, size;
    bool cached, err;
} romimg;

// The game whose images follow (a new game: the slots of this boot start over).
void ri_game(const char *id);
// true: to be filled (fill: the initial byte); false: already there (cached),
// or no room (ri_end says).
bool ri_begin(romimg *r, const char *name, uint32_t size, uint8_t fill);
void ri_write(romimg *r, uint32_t off, const void *src, uint32_t n);
void ri_set(romimg *r, uint32_t off, uint8_t v);
// ANDs src into the image (an image filled with 0xff built from parts that
// each give some of the bits: the others 1)
void ri_and(romimg *r, uint32_t off, const void *src, uint32_t n);
// The finished image, read-only; NULL on an error.
const uint8_t *ri_end(romimg *r);
// ri_end when ok, else drop it (not kept: built again next time); NULL then.
const uint8_t *ri_finish(romimg *r, bool ok);
// Done with an image from ri_end (the RAM ones are freed; the flash stays).
void ri_free(const void *p);
// Whether the images go to the flash (after ri_game).
bool ri_flash(void);
// For a loader: every image of this boot so far was already there.
bool ri_cached(const romimg *r);
// Start over on this boot (the CYD: BOOT held at power-on).
extern bool ri_rebuild;
#endif
