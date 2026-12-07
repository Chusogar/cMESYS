// rom_load.c - the RoboCop ROMs from storage when rom_data.c has none (a
// stub, or ROMS=external): the same loading and decoding as
// tools/gen_roms_robocop.py (MAME set "robocop", World revision 4).
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"

static const char *const sets[] = {"robocop", NULL};

typedef struct { uint32_t off; const char *name; uint32_t size, crc; } part;

// A region of `size` bytes from its files, staged in an image.
static const uint8_t *region(const char *name, uint32_t size, const part *p, int n, bool *ok)
{
    romimg r = {0};
    if (*ok) *ok = ri_begin(&r, name, size, 0) || ri_cached(&r);
    for (int i = 0; *ok && i < n; i++) *ok = ri_file(&r, sets, p[i].name, p[i].size, p[i].crc, p[i].off, 1, 0);
    const uint8_t *b = ri_finish(&r, *ok);
    if (!b) *ok = false;
    return b;
}

// MAME's gfx_layout decoding (planes MSB first, RGN_FRAC(1,4) elements) to
// words of 8 pens (pixel x in bits 4x): w / 8 words a row, into an image.
static void decode(romimg *out, const uint8_t *rom, uint32_t len, int w, int h, const uint32_t *planes,
                   const uint32_t *xo, const uint32_t *yo, uint32_t inc)
{
    const uint32_t total = (len * 8 / 4) / inc;
    uint32_t words[32], at = 0;
    for (uint32_t code = 0; code < total; code++) {
        int k = 0;
        for (int y = 0; y < h; y++)
            for (int g = 0; g < w; g += 8) {
                uint32_t v = 0;
                for (int x = 0; x < 8; x++) {
                    unsigned pen = 0;
                    for (int p = 0; p < 4; p++) pen = (pen << 1) | ra_bit(rom, len, code * inc + planes[p] + yo[y] + xo[g + x]);
                    v |= (uint32_t)(pen & 15) << (4 * x);
                }
                words[k++] = v;
            }
        ri_write(out, at, words, (uint32_t)k * 4);
        at += (uint32_t)k * 4;
    }
}

static void tiles(romimg *out, const uint8_t *rom, uint32_t len)
{
    // tilelayout: planes {1/4, 3/4, 0, 2/4}, x {128-135, 0-7}, y step 8, 32 bytes a tile
    const uint32_t f = len * 8 / 4, planes[4] = {f, 3 * f, 0, 2 * f};
    uint32_t xo[16], yo[16];
    for (int i = 0; i < 8; i++) { xo[i] = 128 + i; xo[8 + i] = i; }
    for (int i = 0; i < 16; i++) yo[i] = i * 8;
    decode(out, rom, len, 16, 16, planes, xo, yo, 256);
}

bool rc_roms_get(rc_roms *r)
{
    if (rc_rom_data(r)) return true;
    static const part ch_p[] = {{0, "ep23", 0x10000, 0xa77e4ab1}, {0x10000, "ep22", 0x10000, 0x9fbd6903}};
    static const part t1_p[] = {{0, "ep20", 0x10000, 0x1d8d38b8}, {0x10000, "ep21", 0x10000, 0x187929b2},
                                {0x20000, "ep18", 0x10000, 0xb6580b5e}, {0x30000, "ep19", 0x10000, 0x9bad01c7}};
    static const part t2_p[] = {{0, "ep14", 0x8000, 0xca56ceda}, {0x8000, "ep15", 0x8000, 0xa945269c},
                                {0x10000, "ep16", 0x8000, 0xe7fa4d58}, {0x18000, "ep17", 0x8000, 0x84aae89d}};
    static const part sp_p[] = {{0, "ep07", 0x10000, 0x495d75cf}, {0x10000, "ep06", 0x8000, 0xa2ae32e2},
                                {0x20000, "ep11", 0x10000, 0x62fa425a}, {0x30000, "ep10", 0x8000, 0xcce3bd95},
                                {0x40000, "ep09", 0x10000, 0x11bed656}, {0x50000, "ep08", 0x8000, 0xc45c7b4c},
                                {0x60000, "ep13", 0x10000, 0x8fca9f28}, {0x70000, "ep12", 0x8000, 0x3cd1d0c3}};
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("robocop");
    romimg prog, snd, oki, chw, t1w, t2w, spw;
    bool fill = ri_begin(&prog, "prog", 0x40000, 0);
    fill |= ri_begin(&snd, "sound", 0x8000, 0);
    fill |= ri_begin(&oki, "oki", 0x10000, 0);
    fill |= ri_begin(&chw, "chars", 0x20000, 0);
    fill |= ri_begin(&t1w, "tiles1", 0x40000, 0);
    fill |= ri_begin(&t2w, "tiles2", 0x20000, 0);
    fill |= ri_begin(&spw, "sprites", 0x80000, 0);
    bool ok = true;
    uint8_t *mcu = ra_small(sets, "en_24_mb7124e.a2", 0x200, 0xb8e2ca98, &ok);
    if (ok && fill) {
        ok = ri_file(&prog, sets, "ep05-4.11c", 0x10000, 0x29c35379, 0, 2, 0) &&
             ri_file(&prog, sets, "ep01-4.11b", 0x10000, 0x77507c69, 1, 2, 0) &&
             ri_file(&prog, sets, "ep04-3", 0x10000, 0x39181778, 0x20000, 2, 0) &&
             ri_file(&prog, sets, "ep00-3", 0x10000, 0xe128541f, 0x20001, 2, 0) &&
             ri_file(&snd, sets, "ep03-3", 0x8000, 0x5b164b24, 0, 1, 0) &&
             ri_file(&oki, sets, "ep02", 0x10000, 0x711ce46f, 0, 1, 0);
        // the graphics ROMs as they are, then decoded
        const uint8_t *chars = NULL, *t1 = NULL, *t2 = NULL, *sp = NULL;
        if (!ri_cached(&chw)) chars = region("chars_src", 0x20000, ch_p, 2, &ok);
        if (!ri_cached(&t1w)) t1 = region("tiles1_src", 0x40000, t1_p, 4, &ok);
        if (!ri_cached(&t2w)) t2 = region("tiles2_src", 0x20000, t2_p, 4, &ok);
        if (!ri_cached(&spw)) sp = region("sprites_src", 0x80000, sp_p, 8, &ok);
        if (ok && chars) {
            // charlayout: planes {0, 2/4, 1/4, 3/4}, x 0-7, y step 8, 8 bytes a char
            const uint32_t f = 0x20000 * 8 / 4, planes[4] = {0, 2 * f, f, 3 * f};
            uint32_t xo[8], yo[8];
            for (int i = 0; i < 8; i++) { xo[i] = i; yo[i] = i * 8; }
            decode(&chw, chars, 0x20000, 8, 8, planes, xo, yo, 64);
        }
        if (ok && t1) tiles(&t1w, t1, 0x40000);
        if (ok && t2) tiles(&t2w, t2, 0x20000);
        if (ok && sp) tiles(&spw, sp, 0x80000);
    }
    romfs_release();
    r->main = ri_finish(&prog, ok);
    r->sound = ri_finish(&snd, ok);
    r->oki = ri_finish(&oki, ok);
    r->chars = (const uint32_t *)ri_finish(&chw, ok);
    r->tiles1 = (const uint32_t *)ri_finish(&t1w, ok);
    r->tiles2 = (const uint32_t *)ri_finish(&t2w, ok);
    r->sprites = (const uint32_t *)ri_finish(&spw, ok);
    r->mcu = mcu;
    if (ok && r->main && r->sound && r->oki && r->chars && r->tiles1 && r->tiles2 && r->sprites) return true;
    free(mcu);
    ra_no_room(sets);
    return false;
}
