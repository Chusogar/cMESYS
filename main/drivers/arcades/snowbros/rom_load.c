// rom_load.c - the Snow Bros ROMs from storage when rom_data.c has none (a
// stub, or ROMS=external): the same loading as tools/gen_roms_snowbros.py
// (MAME set "snowbros").
#include "rom_data.h"
#include "../../../rom/romfs_arcade.h"
#include <stdio.h>

static const char *const sets[] = {"snowbros", NULL};

bool sb_roms_get(void)
{
    if (sb_prog_rom) return true;
    static const romfs_cand c_even[] = {{"sn6.bin", 0}, {NULL, 0}}, c_odd[] = {{"sn5.bin", 0}, {NULL, 0}};
    static const romfs_cand c_snd[] = {{"snowbros.4", 0}, {"sbros-4.29", 0}, {NULL, 0}};
    static const romfs_cand c_gfx[] = {{"sbros-1.41", 0}, {NULL, 0}};
    // in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
    ri_game("snowbros");
    romimg prog, snd, gfx;
    bool fill = ri_begin(&prog, "prog", SB_PROG_ROM_LEN, 0xff);
    fill |= ri_begin(&snd, "sound", SB_SND_ROM_LEN, 0);
    fill |= ri_begin(&gfx, "gfx", SB_GFX_ROM_LEN, 0);
    bool ok = true;
    if (fill) {
        ok = ri_file_any(&prog, sets, c_even, 0, 2, 0x20000) && ri_file_any(&prog, sets, c_odd, 1, 2, 0x20000) &&
             ri_file_any(&snd, sets, c_snd, 0, 1, SB_SND_ROM_LEN);
        if (ok && !ri_file_any(&gfx, sets, c_gfx, 0, 1, SB_GFX_ROM_LEN))
            for (int i = 0; ok && i < 4; i++) {           // or ch0..ch3 (4 x 128 KB)
                char a[8], b[12];
                snprintf(a, sizeof a, "ch%d", i);
                snprintf(b, sizeof b, "ch%d.bin", i);
                const romfs_cand c_ch[] = {{a, 0}, {b, 0}, {NULL, 0}};
                ok = ri_file_any(&gfx, sets, c_ch, (uint32_t)i * 0x20000, 1, 0x20000);
            }
    }
    romfs_release();
    sb_prog_rom = ri_finish(&prog, ok);
    sb_snd_rom = ri_finish(&snd, ok);
    sb_gfx_rom = ri_finish(&gfx, ok);
    if (ok && sb_prog_rom && sb_snd_rom && sb_gfx_rom) return true;
    sb_prog_rom = sb_snd_rom = sb_gfx_rom = NULL;
    ra_no_room(sets);
    return false;
}
