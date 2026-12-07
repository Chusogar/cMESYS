// rom_load.c - the Star Wars / ESB ROMs from storage when rom_data.c has
// none (a stub, or ROMS=external): MAME's sets "starwars" and "esb", laid
// out as tools/gen_roms_starwars.py does.
#include "rom_data.h"
#include "sw_core.h"
#include "../../../rom/romfs_arcade.h"

// (the set read from storage: freed when the other game's is read, so that a
// board holds only one of them)
static bool sw_owned, esb_owned;

static void release_starwars(void)
{
    if (!sw_owned) return;
    ri_free(sw_main_rom), free((void *)sw_vec_rom), ri_free(sw_snd_rom);
    free((void *)sw_avg_prom), ri_free(sw_math_prom);
    sw_main_rom = sw_vec_rom = sw_snd_rom = sw_avg_prom = sw_math_prom = NULL;
    sw_owned = false;
}

static void release_esb(void)
{
    if (!esb_owned) return;
    ri_free(esb_main_rom), ri_free(esb_slap_rom), free((void *)esb_vec_rom);
    ri_free(esb_snd_rom), free((void *)esb_avg_prom), ri_free(esb_math_prom);
    esb_main_rom = esb_slap_rom = esb_vec_rom = esb_snd_rom = esb_avg_prom = esb_math_prom = NULL;
    esb_owned = false;
}

static const char *const sw_sets[] = {"starwars", NULL};
static const char *const esb_sets[] = {"esb", "starwars", NULL};

// in images (romimg.h: the CYD's and the Pi Zeros' flash, kept between boots)
static bool get_starwars(void)
{
    if (sw_main_rom) return true;
    const char *const *s = sw_sets;
    ri_game("starwars");
    romimg m, sn, mp;
    bool fill = ri_begin(&m, "main", SW_MAIN_ROM_LEN, 0);
    fill |= ri_begin(&sn, "sound", SW_SND_ROM_LEN, 0);
    fill |= ri_begin(&mp, "math", SW_MATH_PROM_LEN, 0);
    bool ok = true;
    uint8_t *vec = ra_small(s, "136021-105.1l", 0x1000, 0x538e7d2f, &ok);
    uint8_t *avg = ra_small(s, "136021-109.4b", 0x100, 0x82fc3eb2, &ok);
    if (ok && fill)
        ok = ri_file(&m, s, "136021.214.1f", 0x4000, 0x04f1876e, 0, 1, 0) &&
             ri_file(&m, s, "136021.102.1hj", 0x2000, 0xf725e344, 0x4000, 1, 0) &&
             ri_file(&m, s, "136021.203.1jk", 0x2000, 0xf6da0a00, 0x6000, 1, 0) &&
             ri_file(&m, s, "136021.104.1kl", 0x2000, 0x7e406703, 0x8000, 1, 0) &&
             ri_file(&m, s, "136021.206.1m", 0x2000, 0xc7e51237, 0xa000, 1, 0) &&
             ri_file(&sn, s, "136021-107.1jk", 0x2000, 0xdbf3aea2, 0, 1, 0) &&
             ri_file(&sn, s, "136021-208.1h", 0x2000, 0xe38070a8, 0x2000, 1, 0) &&
             ri_file(&mp, s, "136021-110.7h", 0x400, 0x810e040e, 0, 1, 0) &&
             ri_file(&mp, s, "136021-111.7j", 0x400, 0xae69881c, 0x400, 1, 0) &&
             ri_file(&mp, s, "136021-112.7k", 0x400, 0xecf22628, 0x800, 1, 0) &&
             ri_file(&mp, s, "136021-113.7l", 0x400, 0x83febfde, 0xc00, 1, 0);
    romfs_release();
    sw_main_rom = ri_finish(&m, ok);
    sw_snd_rom = ri_finish(&sn, ok);
    sw_math_prom = ri_finish(&mp, ok);
    sw_vec_rom = vec;
    sw_avg_prom = avg;
    sw_owned = true;
    if (ok && sw_main_rom && sw_snd_rom && sw_math_prom) return true;
    release_starwars();
    if (!romfs_error()[0]) ra_no_room(s);
    return false;
}

static bool get_esb(void)
{
    if (esb_main_rom) return true;
    const char *const *s = esb_sets;
    ri_game("esb");
    romimg m, sl, sn, mp;
    bool fill = ri_begin(&m, "main", ESB_MAIN_ROM_LEN, 0);
    fill |= ri_begin(&sl, "slapstic", ESB_SLAP_ROM_LEN, 0);
    fill |= ri_begin(&sn, "sound", ESB_SND_ROM_LEN, 0);
    fill |= ri_begin(&mp, "math", ESB_MATH_PROM_LEN, 0);
    bool ok = true;
    uint8_t *vec = ra_small(s, "136031-111.1l", 0x1000, 0xb1f9bd12, &ok);
    uint8_t *avg = ra_small(s, "136021-109.4b", 0x100, 0x82fc3eb2, &ok);
    if (ok && fill)
        ok = ri_file(&m, s, "136031-101.1f", 0x4000, 0xef1e3ae5, 0, 1, 0) &&
             ri_file(&m, s, "136031-102.1jk", 0x4000, 0x62ce5c12, 0x4000, 1, 0) &&
             ri_file(&m, s, "136031-203.1kl", 0x4000, 0x27b0889b, 0x8000, 1, 0) &&
             ri_file(&m, s, "136031-104.1m", 0x4000, 0xfd5c725e, 0xc000, 1, 0) &&
             ri_file(&sl, s, "136031-105.3u", 0x4000, 0xea9e4dce, 0, 1, 0) &&
             ri_file(&sl, s, "136031-106.2u", 0x4000, 0x76d07f59, 0x4000, 1, 0) &&
             ri_file(&sn, s, "136031-113.1jk", 0x4000, 0x24ae3815, 0, 1, 0) &&
             ri_file(&sn, s, "136031-112.1h", 0x4000, 0xca72d341, 0x4000, 1, 0) &&
             ri_file(&mp, s, "136031-110.7h", 0x400, 0xb8d0f69d, 0, 1, 0) &&
             ri_file(&mp, s, "136031-109.7j", 0x400, 0x6a2a4d98, 0x400, 1, 0) &&
             ri_file(&mp, s, "136031-108.7k", 0x400, 0x6a76138f, 0x800, 1, 0) &&
             ri_file(&mp, s, "136031-107.7l", 0x400, 0xafbf6e01, 0xc00, 1, 0);
    romfs_release();
    esb_main_rom = ri_finish(&m, ok);
    esb_slap_rom = ri_finish(&sl, ok);
    esb_snd_rom = ri_finish(&sn, ok);
    esb_math_prom = ri_finish(&mp, ok);
    esb_vec_rom = vec;
    esb_avg_prom = avg;
    esb_owned = true;
    if (ok && esb_main_rom && esb_slap_rom && esb_snd_rom && esb_math_prom) return true;
    release_esb();
    if (!romfs_error()[0]) ra_no_room(s);
    return false;
}

bool sw_roms_get(int game)

{
    if (game == SW_GAME_ESB) {
        if (esb_main_rom) return true;
        release_starwars();
        return get_esb();
    }
    if (sw_main_rom) return true;
    release_esb();
    return get_starwars();
}
