// rom_load.c - the Puzzle Bobble ROMs from storage when rom_data.c has none
// (a stub, or ROMS=external): the same loading and decoding as
// tools/gen_roms_pbobble.py (MAME set "pbobble").
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"

static const char *const sets[] = {"pbobble", NULL};

// The character ROMs: char c, row y has the plane bytes lo[c*16+y*2],
// lo[c*16+y*2+1], hi[...], hi[...+1]; pixel x = p0<<3 | p1<<2 | p2<<1 | p3, 4
// bytes a row (left pixel in the high nibble). Each ROM gives two of the
// four bits of every pixel: ANDed into the image (the other bits 1).
typedef struct { romimg *img; int shift; uint32_t spread[256]; } gfx_ctx;

static void gfx_sink(void *u, uint32_t at, const uint8_t *p, uint32_t n)
{
    gfx_ctx *g = (gfx_ctx *)u;
    static uint8_t out[4096 * 2];
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = at + i;                  // c * 16 + y * 2 + (o & 1)
        const int sh = g->shift - (int)(o & 1);
        const uint32_t v = (g->spread[p[i]] << sh) | ~(0x11111111u << sh);
        uint8_t *d = out + 4 * (i & 2047);
        d[0] = (uint8_t)(v >> 24); d[1] = (uint8_t)(v >> 16); d[2] = (uint8_t)(v >> 8); d[3] = (uint8_t)v;
        if ((i & 2047) == 2047 || i == n - 1) {
            const uint32_t first = o - (i & 2047);
            // (pairs of bytes share a row: consecutive o give the two shifts of one 4-byte row)
            for (uint32_t k = first; k <= o; k++) ri_and(g->img, (k >> 1) * 4, out + 4 * (k - first), 4);
        }
    }
}

bool pb_roms_get(void)
{
    if (pb_prog_rom) return true;
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("pbobble");
    romimg prog, snd, gfx, adpcm;
    bool fill = ri_begin(&prog, "prog", PB_PROG_ROM_LEN, 0);
    fill |= ri_begin(&snd, "sound", PB_SND_ROM_LEN, 0);
    fill |= ri_begin(&gfx, "gfx", PB_GFX_ROM_LEN, 0xff);
    fill |= ri_begin(&adpcm, "adpcm", PB_ADPCMA_ROM_LEN, 0);
    bool ok = true;
    if (fill) {
        ok = ri_file(&prog, sets, "pb-ic18.ic18", 0x40000, 0x5de14f49, 0, 2, 0) &&
             ri_file(&prog, sets, "pb-ic2.ic2", 0x40000, 0x2abe07d1, 1, 2, 0) &&
             ri_file(&snd, sets, "pb-ic27.ic27", 0x20000, 0x26efa4c4, 0, 1, 0) &&
             ri_file(&adpcm, sets, "pb-ic15.ic15", 0x100000, 0x0840cbc4, 0, 1, 0);
        if (ok && !ri_cached(&gfx)) {
            static gfx_ctx g;
            g.img = &gfx;
            for (int b = 0; b < 256; b++) {
                uint32_t v = 0;
                for (int x = 0; x < 8; x++)
                    if (b & (0x80 >> x)) v |= 1u << (4 * (7 - x));
                g.spread[b] = v;
            }
            g.shift = 3;
            ok = romfs_stream(sets, "pb-ic14.ic14", 0x55f90ea4, 0x80000, gfx_sink, &g);
            g.shift = 1;
            ok = ok && romfs_stream(sets, "pb-ic9.ic9", 0x3253aac9, 0x80000, gfx_sink, &g);
        }
    }
    romfs_release();
    pb_prog_rom = ri_finish(&prog, ok);
    pb_snd_rom = ri_finish(&snd, ok);
    pb_gfx_rom = ri_finish(&gfx, ok);
    pb_adpcma_rom = ri_finish(&adpcm, ok);
    if (ok && pb_prog_rom && pb_snd_rom && pb_gfx_rom && pb_adpcma_rom) return true;
    pb_prog_rom = pb_snd_rom = pb_gfx_rom = pb_adpcma_rom = NULL;
    ra_no_room(sets);
    return false;
}
