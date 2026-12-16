// m_bbc.c - the BBC Micro (drivers/computers/bbc) for the Android port
// (core.h). model: 0 Model A, 1 Model B, 2 B+ 128. ROMs: [0] the OS (16 KB;
// the B+: bpos2, 32 KB), [1] BASIC (16 KB; not the B+), [2] the DFS (8 / 16
// KB, optional), [3] the SAA5050's characters (960 bytes). Media: slot 0 a
// disc (.ssd .dsd: drive 0, SHIFT-BREAK). Key codes: the BBC's matrix, row *
// 16 + column (BK_* of bbc_core.h; BK_BREAK the BREAK key).
#include <stdio.h>
#include <stdlib.h>

#include "core.h"
#include "bbc_core.h"
#include "../../../../rom/romfs.h"

static uint8_t *rom[4];
static uint8_t prev[MC_KEYS];

static const char *set_of(int model) { return model == 0 ? "bbca" : model == 1 ? "bbcb" : "bbcbp128"; }

static void fill(uint8_t **roms, int *lens, int i, const char *const *sets, const char *name, uint32_t size)
{
    if (roms[i]) return;
    uint32_t len = 0;
    uint8_t *p = romfs_get(sets, name, 0, size, &len);
    if (p) { roms[i] = p; lens[i] = (int)size; }
}

void mc_rom_fill(int model, uint8_t **roms, int *lens, int *n)
{
    if (*n < 4) *n = 4;
    const char *const sets[] = { set_of(model), "saa5050", NULL };
    if (model == 2) {
        fill(roms, lens, 0, sets, "bpos2.ic71", 0x8000);
        fill(roms, lens, 2, sets, "ddfs223.rom", 0x4000);
    } else {
        fill(roms, lens, 0, sets, "os12.rom", 0x4000);
        fill(roms, lens, 1, sets, "basic2.rom", 0x4000);
        if (model == 1) fill(roms, lens, 2, sets, "dfs090.rom", 0x2000);
    }
    fill(roms, lens, 3, sets, "saa5050", 960);
    romfs_release();
}

bool mc_init(int model, uint8_t **roms, const int *lens, int n, int64_t unix_time)
{
    (void)unix_time;
    const int need = model == 2 ? 0x8000 : 0x4000;
    const bool ok = n >= 2 && roms[0] && lens[0] >= need && (model == 2 || (roms[1] && lens[1] >= 0x4000));
    if (!ok) {
        for (int i = 0; i < n; i++) free(roms[i]);
        return false;
    }
    for (int i = 0; i < 4; i++) {
        free(rom[i]);
        rom[i] = i < n ? roms[i] : NULL;
    }
    for (int i = 4; i < n; i++) free(roms[i]);
    const size_t dfs_size = rom[2] ? (lens[2] >= 0x4000 ? 0x4000 : 0x2000) : 0;
    if (!bbc_init(model == 0 ? BBC_A : model == 1 ? BBC_B : BBC_BPLUS, rom[0], (size_t)lens[0], rom[1], rom[2], dfs_size,
                  rom[3] && lens[3] >= 960 ? rom[3] : NULL))
        return false;
    for (int i = 0; i < MC_KEYS; i++) prev[i] = 0;
    return true;
}

void mc_reset(void) { bbc_reset(false); }
int mc_width(void) { return BBC_W; }
int mc_height(void) { return BBC_H; }
double mc_fps(void) { return BBC_FPS; }
int mc_audio_rate(void) { return BBC_AUDIO_RATE; }

int mc_run_frame(const uint8_t keys[MC_KEYS], const int16_t **audio)
{
    for (int c = 0; c < BK_COUNT && c < MC_KEYS; c++) {
        const uint8_t k = keys[c] != 0;
        if (k == prev[c]) continue;
        prev[c] = k;
        bbc_key(c, k);
    }
    return bbc_run_frame(audio);
}

void mc_render(uint32_t *argb)
{
    for (int y = 0; y < BBC_H; y++) {
        uint32_t *row = argb + y * BBC_W;
        bbc_render_row(y, row);
        for (int x = 0; x < BBC_W; x++) row[x] |= 0xff000000u;
    }
}

void mc_joy(int port, unsigned bits)
{
    (void)port;
    uint8_t j = 0;
    if (bits & MC_JOY_UP) j |= BBC_JOY_UP;
    if (bits & MC_JOY_DOWN) j |= BBC_JOY_DOWN;
    if (bits & MC_JOY_LEFT) j |= BBC_JOY_LEFT;
    if (bits & MC_JOY_RIGHT) j |= BBC_JOY_RIGHT;
    if (bits & (MC_JOY_FIRE | MC_JOY_FIRE2)) j |= BBC_JOY_FIRE;
    bbc_joy(j);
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
    const char *err = bbc_load(path, b, n);
    free(b);
    return err;
}

void mc_eject(int slot) { (void)slot; bbc_eject(); }
void mc_turbo(bool on) { (void)on; }
int mc_status(void) { return bbc_model() != BBC_A ? MC_HAS_DISK : 0; }

void mc_command(int cmd)
{
    if (cmd == MC_CMD_AUTOBOOT) bbc_reset(true);
}
