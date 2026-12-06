// rom_load.c - the Gauntlet ROMs from storage when rom_data.c has none (a
// stub, or ROMS=external): the same loading and decoding as
// tools/gen_roms_gauntlet.py (MAME set "gauntlet", rev 14).
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"

static const char *const sets[] = {"gauntlet", NULL};

// 136037-xxxx: the 68010's two lanes, the halves swapped (ROM_LOAD at +$8000, ROM_CONTINUE at +0)
static uint32_t pair_map(uint32_t at, uint32_t arg)       // arg: base | odd
{
    const uint32_t base = arg & ~1u, odd = arg & 1;
    return at < 0x4000 ? base + 0x8000 + 2 * at + odd : base + 2 * (at - 0x4000) + odd;
}

static bool prog_pair(romimg *prog, uint32_t base, const char *name, uint32_t crc, int odd)
{
    return ri_file_map(prog, sets, name, 0x8000, crc, pair_map, base | (uint32_t)odd);
}

bool gt_roms_get(gt_roms *r)
{
    if (gt_rom_data(r)) return true;
    static const struct { const char *name; uint32_t crc; } tiles[8] = {
        {"136037-111.1a", 0x91700f33}, {"136037-112.1b", 0x869330be}, {"136037-113.1l", 0xd497d0a8},
        {"136037-114.1mn", 0x29ef9882}, {"136037-115.2a", 0x9510b898}, {"136037-116.2b", 0x11e0ac5b},
        {"136037-117.2l", 0x29a5db41}, {"136037-118.2mn", 0x8bf3b263}};
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("gauntlet");
    romimg prog, snd, tile, spr;
    bool fill = ri_begin(&prog, "prog", 0x80000, 0);
    fill |= ri_begin(&snd, "sound", 0xc000, 0);
    fill |= ri_begin(&tile, "tiles", 0x2000 * 8 * 4, 0);
    bool ok = true;
    const uint8_t *chars = ri_rom("chars", sets, "136037-104.6p", 0x4000, 0x6c276a1d, &ok);
    if (ok && fill) {
        ok = prog_pair(&prog, 0x00000, "136037-1307.9a", 0x46fe8743, 0) &&
             prog_pair(&prog, 0x00000, "136037-1308.9b", 0x276e15c4, 1) &&
             prog_pair(&prog, 0x40000, "136037-1409.7a", 0x6fb8419c, 0) &&
             prog_pair(&prog, 0x40000, "136037-1410.7b", 0x931bd2a0, 1) &&
             ri_file(&prog, sets, "136037-205.10a", 0x4000, 0x6d99ed51, 0x38000, 2, 0) &&
             ri_file(&prog, sets, "136037-206.10b", 0x4000, 0x545ead91, 0x38001, 2, 0) &&
             ri_file(&snd, sets, "136037-120.16r", 0x4000, 0x6ee7f3cc, 0, 1, 0) &&
             ri_file(&snd, sets, "136037-119.16s", 0x8000, 0xfa19861f, 0x4000, 1, 0);
        // the sprite ROMs inverted (ROMREGION_INVERT), then packed
        const uint8_t *sp = NULL;
        if (ok && !ri_cached(&tile)) {
            ok = ri_begin(&spr, "sprites", 0x40000, 0) || ri_cached(&spr);
            for (int i = 0; ok && i < 8; i++) ok = ri_file(&spr, sets, tiles[i].name, 0x8000, tiles[i].crc, i * 0x8000, 1, 0xff);
            ok = (sp = ri_finish(&spr, ok)) != NULL;
        }
        static uint32_t rows[256];
        for (uint32_t at = 0; ok && sp && at < 0x2000 * 8; at++) {
            uint32_t row = 0;
            for (int k = 0; k < 4; k++) {                             // plane (3 - k) -> pen bit 3 - k
                uint8_t b = sp[(3 - k) * 0x10000 + at];
                for (int x = 0; x < 8; x++) row |= (uint32_t)((b >> (7 - x)) & 1) << (4 * x + 3 - k);
            }
            rows[at & 255] = row;
            if ((at & 255) == 255) ri_write(&tile, (at - 255) * 4, rows, sizeof rows);
        }
    }
    romfs_release();
    r->main = ri_finish(&prog, ok);
    r->sound = ri_finish(&snd, ok);
    r->tiles = (const uint32_t *)ri_finish(&tile, ok);
    r->chars = chars;
    if (ok && r->main && r->sound && r->tiles) return true;
    ra_no_room(sets);
    ri_free(chars);
    return false;
}
