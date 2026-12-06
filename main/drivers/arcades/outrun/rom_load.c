// rom_load.c - the OutRun ROMs from storage when rom_data.c has none (a stub,
// or ROMS=external): the same loading and decoding as
// tools/gen_roms_outrun.py (MAME set "outrun", rev B).
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"

static const char *const sets[] = {"outrun", NULL};

typedef struct { const char *name; uint32_t crc; } rom;

// A 68000 program: two (even, odd) pairs of 64 KB, at 0 and 0x20000.
static bool prog(romimg *out, const rom *r4)
{
    for (int p = 0; p < 2; p++)
        if (!ri_file(out, sets, r4[2 * p].name, 0x10000, r4[2 * p].crc, p * 0x20000, 2, 0) ||
            !ri_file(out, sets, r4[2 * p + 1].name, 0x10000, r4[2 * p + 1].crc, p * 0x20000 + 1, 2, 0))
            return false;
    return true;
}

static bool cat(romimg *out, uint32_t at, uint32_t stride, const rom *r, int n, uint32_t size, uint32_t step)
{
    for (int i = 0; i < n; i++)
        if (!ri_file(out, sets, r[i].name, size, r[i].crc, at + (uint32_t)i * step, stride, 0)) return false;
    return true;
}

bool or_roms_get(or_roms *r)
{
    if (or_rom_data(r)) return true;
    static const rom main_r[4] = {{"epr-10380b.133", 0x1f6cadad}, {"epr-10382b.118", 0xc4c3fa1a},
                                  {"epr-10381b.132", 0xbe8c412b}, {"epr-10383b.117", 0x10a2014a}};
    static const rom sub_r[4] = {{"epr-10327a.76", 0xe28a5baf}, {"epr-10329a.58", 0xda131c81},
                                 {"epr-10328a.75", 0xd5ec5e5d}, {"epr-10330a.57", 0xba9ec82a}};
    static const rom gfx_r[6] = {{"opr-10268.99", 0x95344b04}, {"opr-10232.102", 0x776ba1eb},
                                 {"opr-10267.100", 0xa85bb823}, {"opr-10231.103", 0x8908bcbf},
                                 {"opr-10266.101", 0x9f6f1a74}, {"opr-10230.104", 0x686f5e50}};
    static const rom spr_r[8] = {{"mpr-10371.9", 0x7cc86208}, {"mpr-10373.10", 0xb0d26ac9},
                                 {"mpr-10375.11", 0x59b60bd7}, {"mpr-10377.12", 0x17a1b04a},
                                 {"mpr-10372.13", 0xb557078c}, {"mpr-10374.14", 0x8051e517},
                                 {"mpr-10376.15", 0xf3b8f318}, {"mpr-10378.16", 0xa1062984}};
    static const rom road_r[2] = {{"opr-10186.47", 0x22794426}, {"opr-10185.11", 0x22794426}};
    static const rom pcm_r[6] = {{"opr-10193.66", 0xbcd10dde}, {"opr-10192.67", 0x770f1270},
                                 {"opr-10191.68", 0x20a284ab}, {"opr-10190.69", 0x7cab70e2},
                                 {"opr-10189.70", 0x01366b54}, {"opr-10188.71", 0xbad30ad9}};
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("outrun");
    romimg mainp, subp, snd, tiles, sprites, road, pcm, gfx = {0}, rr = {0};
    bool fill = ri_begin(&mainp, "main", 0x40000, 0);
    fill |= ri_begin(&subp, "sub", 0x40000, 0);
    fill |= ri_begin(&snd, "sound", 0x8000, 0);
    fill |= ri_begin(&tiles, "tiles", 0x10000 * 4, 0);
    fill |= ri_begin(&sprites, "sprites", 0x40000 * 4, 0);
    fill |= ri_begin(&road, "road", (256 * 2 + 1) * 512, 0);
    fill |= ri_begin(&pcm, "pcm", 0x30000, 0);
    bool ok = true;
    if (fill) {
        // sprites: ROM_LOAD32_BYTE into a little-endian 32-bit region (byte k of each word from ROM k)
        ok = prog(&mainp, main_r) && prog(&subp, sub_r) &&
             ri_file(&snd, sets, "epr-10187.88", 0x8000, 0xa10abaa9, 0, 1, 0) &&
             cat(&sprites, 0, 4, spr_r, 4, 0x20000, 1) && cat(&sprites, 0x20000 * 4, 4, spr_r + 4, 4, 0x20000, 1) &&
             cat(&pcm, 0, 1, pcm_r, 6, 0x8000, 0x8000);
        // tiles, from the graphics ROMs as they are
        const uint8_t *g = NULL;
        if (ok && !ri_cached(&tiles)) {
            ok = ri_begin(&gfx, "gfx", 0x30000, 0) || ri_cached(&gfx);
            ok = ok && cat(&gfx, 0, 1, gfx_r, 6, 0x8000, 0x8000);
            ok = (g = ri_finish(&gfx, ok)) != NULL;
        }
        if (ok && g) {
            // gfx_8x8x3_planar: planes at 2/3 (bit 2), 1/3 (bit 1), 0 (bit 0)
            uint32_t spread[256];
            for (int b = 0; b < 256; b++) {
                uint32_t v = 0;
                for (int x = 0; x < 8; x++)
                    if (b & (0x80 >> x)) v |= 1u << (4 * x);
                spread[b] = v;
            }
            static uint32_t w[256];
            for (uint32_t i = 0; i < 0x10000; i++) {
                w[i & 255] = (spread[g[0x20000 + i]] << 2) | (spread[g[0x10000 + i]] << 1) | spread[g[i]];
                if ((i & 255) == 255) ri_write(&tiles, (i - 255) * 4, w, sizeof w);
            }
        }
        // road: as segaic16_road_outrun_decode, from its ROMs as they are
        const uint8_t *rs = NULL;
        if (ok && !ri_cached(&road)) {
            ok = ri_begin(&rr, "road_src", 0x10000, 0) || ri_cached(&rr);
            ok = ok && cat(&rr, 0, 1, road_r, 2, 0x8000, 0x8000);
            ok = (rs = ri_finish(&rr, ok)) != NULL;
        }
        if (ok && rs) {
            static uint8_t line[512];
            for (uint32_t y = 0; y < 512; y++) {
                uint32_t src = ((y & 0xff) * 0x40 + (y >> 8) * 0x8000) % 0x10000;
                for (uint32_t x = 0; x < 512; x++) {
                    unsigned sh = ~x & 7;
                    uint8_t v = (uint8_t)(((rs[src + (x >> 3)] >> sh) & 1) | (((rs[src + (x >> 3) + 0x4000] >> sh) & 1) << 1));
                    if (x >= 256 - 8 && x < 256 && v == 3) v |= 4;
                    line[x] = v;
                }
                ri_write(&road, y * 512, line, 512);
            }
            memset(line, 3, 512);
            ri_write(&road, 512 * 512, line, 512);
        }
    }
    romfs_release();
    r->main = ri_finish(&mainp, ok);
    r->sub = ri_finish(&subp, ok);
    r->sound = ri_finish(&snd, ok);
    r->tiles = (const uint32_t *)ri_finish(&tiles, ok);
    r->sprites = (const uint32_t *)ri_finish(&sprites, ok);
    r->road = ri_finish(&road, ok);
    r->pcm = ri_finish(&pcm, ok);
    if (ok && r->main && r->sub && r->sound && r->tiles && r->sprites && r->road && r->pcm) return true;
    ra_no_room(sets);
    return false;
}
