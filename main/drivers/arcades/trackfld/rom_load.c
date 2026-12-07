// rom_load.c - the Track & Field ROMs from storage when rom_data.c has none
// (a stub, or ROMS=external): the same loading and decoding as
// tools/gen_roms_trackfld.c (MAME set "trackfld").
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"

static const char *const sets[] = {"trackfld", NULL};

bool tf_roms_get(void)
{
    if (tf_main_rom) return true;
    static const char *const prog[5] = {"a01_e01.bin", "a02_e02.bin", "a03_k03.bin", "a04_e04.bin", "a05_e05.bin"};
    static const char *const g1[4] = {"c11_d06.bin", "c12_d07.bin", "c13_d08.bin", "c14_d09.bin"};
    static const char *const g2[3] = {"h16_e12.bin", "h15_e11.bin", "h14_e10.bin"};
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("trackfld");
    romimg mainr, audio, vlm, chr, spr, gfx1 = {0}, gfx2 = {0};
    bool fill = ri_begin(&mainr, "main", TF_MAIN_ROM_LEN, 0);
    fill |= ri_begin(&audio, "audio", TF_AUDIO_ROM_LEN, 0);
    fill |= ri_begin(&vlm, "vlm", TF_VLM_ROM_LEN, 0);
    fill |= ri_begin(&chr, "chars", TF_CHR_PIX_LEN, 0);
    fill |= ri_begin(&spr, "sprites", TF_SPR_PIX_LEN, 0);
    uint8_t *prom = (uint8_t *)malloc(TF_PROM_LEN);
    bool ok = prom && ra_into(sets, "361b16.f1", 0x20, 0, prom) && ra_into(sets, "361b17.b16", 0x100, 0, prom + 0x20) &&
              ra_into(sets, "361b18.e15", 0x100, 0, prom + 0x120);
    if (ok && fill) {
        ok = ri_file(&audio, sets, "c2_d13.bin", 0x2000, 0, 0, 1, 0) && ri_file(&vlm, sets, "c9_d15.bin", 0x2000, 0, 0, 1, 0);
        for (int i = 0; ok && i < 5; i++) ok = ri_file(&mainr, sets, prog[i], 0x2000, 0, (uint32_t)i * 0x2000, 1, 0);
        // the graphics ROMs as they are, then decoded
        const uint8_t *a = NULL, *b = NULL;
        if (ok) ok = ri_begin(&gfx1, "gfx1", 0x8000, 0) || ri_cached(&gfx1);
        for (int i = 0; ok && i < 4; i++) ok = ri_file(&gfx1, sets, g1[i], 0x2000, 0, (uint32_t)i * 0x2000, 1, 0);
        ok = (a = ri_finish(&gfx1, ok)) != NULL;
        if (ok) ok = ri_begin(&gfx2, "gfx2", 0x6000, 0) || ri_cached(&gfx2);
        for (int i = 0; ok && i < 3; i++) ok = ri_file(&gfx2, sets, g2[i], 0x2000, 0, (uint32_t)i * 0x2000, 1, 0);
        ok = (b = ri_finish(&gfx2, ok)) != NULL;
        static uint8_t px[256];
        for (int code = 0; ok && code < 768; ++code) {      // chars: 4bpp packed, 32 bytes each
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    uint8_t v = b[code * 32 + y * 4 + (x >> 1)];
                    px[y * 8 + x] = (x & 1) ? (v & 0x0f) : (v >> 4);
                }
            ri_write(&chr, (uint32_t)code * 64, px, 64);
        }
        static const int planeoffs[4] = {0, 4, 256 * 64 * 8 + 0, 256 * 64 * 8 + 4};
        static const int xoffs[16] = {0, 1, 2, 3, 8 * 8 + 0, 8 * 8 + 1, 8 * 8 + 2, 8 * 8 + 3,
                                      16 * 8 + 0, 16 * 8 + 1, 16 * 8 + 2, 16 * 8 + 3, 24 * 8 + 0, 24 * 8 + 1, 24 * 8 + 2, 24 * 8 + 3};
        static const int yoffs[16] = {0 * 8, 1 * 8, 2 * 8, 3 * 8, 4 * 8, 5 * 8, 6 * 8, 7 * 8,
                                      32 * 8, 33 * 8, 34 * 8, 35 * 8, 36 * 8, 37 * 8, 38 * 8, 39 * 8};
        for (int code = 0; ok && code < 256; ++code) {
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) {
                    uint8_t pen = 0;
                    for (int plane = 0; plane < 4; ++plane)
                        pen |= (uint8_t)(ra_bit(a, 0x8000, (uint32_t)(code * 64 * 8 + planeoffs[plane] + yoffs[y] + xoffs[x])) << plane);
                    px[y * 16 + x] = pen;
                }
            ri_write(&spr, (uint32_t)code * 256, px, 256);
        }
    }
    romfs_release();
    tf_main_rom = ri_finish(&mainr, ok);
    tf_audio_rom = ri_finish(&audio, ok);
    tf_vlm_rom = ri_finish(&vlm, ok);
    tf_chr_pix = ri_finish(&chr, ok);
    tf_spr_pix = ri_finish(&spr, ok);
    tf_prom = prom;
    if (ok && tf_main_rom && tf_audio_rom && tf_vlm_rom && tf_chr_pix && tf_spr_pix) return true;
    tf_main_rom = tf_audio_rom = tf_vlm_rom = tf_chr_pix = tf_spr_pix = tf_prom = NULL;
    free(prom);
    ra_no_room(sets);
    return false;
}
