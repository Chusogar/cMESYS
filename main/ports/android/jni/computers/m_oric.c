// m_oric.c - the Oric-1 and Atmos (drivers/computers/oric) for the Android
// port (core.h). model: 0 Oric-1, 1 Atmos (with the Microdisc). ROMs: [0]
// BASIC (16 KB), [1] the Microdisc's (8 KB, optional). Media: slot 0 a
// cassette (.tap: CLOAD"" is typed) or a disk (.dsk, the Atmos: it boots).
// Key codes: the Oric's matrix, row * 8 + bit (OK_* of oric_core.h).
#include <stdio.h>
#include <stdlib.h>

#include "core.h"
#include "oric_core.h"
#include "../../../../rom/romfs.h"

static uint8_t *rom[2];
static uint8_t prev[MC_KEYS];

void mc_rom_fill(int model, uint8_t **roms, int *lens, int *n)
{
    if (*n < 2) *n = 2;
    static const char *const s1[] = { "oric1", NULL }, *const sa[] = { "orica", NULL },
                             *const md[] = { "oric_microdisc", "orica", NULL };
    uint32_t len = 0;
    if (!roms[0]) {
        uint8_t *p = model == ORIC_ATMOS ? romfs_get(sa, "basic11b.rom", 0, 0x4000, &len)
                                         : romfs_get(s1, "basic10.rom", 0, 0x4000, &len);
        if (p) { roms[0] = p; lens[0] = 0x4000; }
    }
    if (!roms[1] && model == ORIC_ATMOS) {
        uint8_t *p = romfs_get(md, "microdis.rom", 0, 0x2000, &len);
        if (p) { roms[1] = p; lens[1] = 0x2000; }
    }
    romfs_release();
}

bool mc_init(int model, uint8_t **roms, const int *lens, int n, int64_t unix_time)
{
    (void)unix_time;
    if (n < 1 || !roms[0] || lens[0] < 0x4000) {
        for (int i = 0; i < n; i++) free(roms[i]);
        return false;
    }
    for (int i = 0; i < 2; i++) {
        free(rom[i]);
        rom[i] = i < n ? roms[i] : NULL;
    }
    for (int i = 2; i < n; i++) free(roms[i]);
    if (rom[1] && lens[1] < 0x2000) { free(rom[1]); rom[1] = NULL; }
    if (!oric_init(model == 1 ? ORIC_ATMOS : ORIC_ORIC1, rom[0], rom[1])) return false;
    for (int i = 0; i < MC_KEYS; i++) prev[i] = 0;
    return true;
}

void mc_reset(void) { oric_reset(); }
int mc_width(void) { return ORIC_W; }
int mc_height(void) { return ORIC_H; }
double mc_fps(void) { return ORIC_FPS; }
int mc_audio_rate(void) { return ORIC_AUDIO_RATE; }

int mc_run_frame(const uint8_t keys[MC_KEYS], const int16_t **audio)
{
    for (int c = 0; c < OK_COUNT && c < MC_KEYS; c++) {
        const uint8_t k = keys[c] != 0;
        if (k == prev[c]) continue;
        prev[c] = k;
        oric_key(c, k);
    }
    return oric_run_frame(audio);
}

void mc_render(uint32_t *argb)
{
    for (int y = 0; y < ORIC_H; y++) {
        uint32_t *row = argb + y * ORIC_W;
        oric_render_row(y, row);
        for (int x = 0; x < ORIC_W; x++) row[x] |= 0xff000000u;
    }
}

// The joystick: the cursor keys and SPACE (the Oric's games' own keys)
void mc_joy(int port, unsigned bits)
{
    (void)port;
    static unsigned was;
    const struct { unsigned bit; int key; } k[] = {
        { MC_JOY_UP, OK_UP }, { MC_JOY_DOWN, OK_DOWN }, { MC_JOY_LEFT, OK_LEFT }, { MC_JOY_RIGHT, OK_RIGHT },
        { MC_JOY_FIRE | MC_JOY_FIRE2, OK_SPACE },
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if ((bits ^ was) & k[i].bit) oric_key(k[i].key, (bits & k[i].bit) != 0);
    was = bits;
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = size > 0 ? (uint8_t *)malloc((size_t)size) : NULL;
    if (b && fread(b, 1, (size_t)size, f) != (size_t)size) { free(b); b = NULL; }
    fclose(f);
    *n = b ? (size_t)size : 0;
    return b;
}

const char *mc_load(const char *path, int slot)
{
    (void)slot;
    size_t n = 0;
    uint8_t *b = read_file(path, &n);
    if (!b) return "cannot read the file";
    const char *err = oric_load(path, b, n);
    free(b);
    return err;
}

void mc_eject(int slot) { (void)slot; oric_eject(); }
void mc_turbo(bool on) { (void)on; }

int mc_status(void)
{
    return (oric_tape_inserted() ? MC_TAPE_LOADED : 0) | (oric_tape_playing() ? MC_TAPE_PLAYING : 0) |
           (oric_model() == ORIC_ATMOS ? MC_HAS_DISK : 0);
}

void mc_command(int cmd)
{
    if (cmd == MC_CMD_TAPE_TOGGLE) oric_tape_play(!oric_tape_playing());
}
