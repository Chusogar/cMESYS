// oric_pico.c - the Oric-1 / Atmos (DSPC_MODEL 0 / 1) on the RP2350-PiZero
// (HDMI); the ROMs from the flash or the microSD (roms/oric1, roms/orica,
// roms/oric_microdisc: oric_dspc.c's dspc_init). The 240 x 224 picture in
// the middle of the 320 x 240 screen.
//
// USB keyboard: as the desktop's (the Oric's keys; Ctrl CTRL, Alt or Tab
// FUNCT, Backspace DEL). Host keys:
//   F9 media menu (microSD: cassettes .tap, disks .dsk; play / stop the
//      cassette, take them out, reset)   F12 TURBO
// A USB gamepad is the cursor keys and SPACE.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico_port.h"
#include "oric_core.h"
#include "../common/dspc.h"
#include "../common/comp_pico.h"

static const struct { uint8_t usage; uint8_t key; } keymap[] = {
    { 0x04, OK_A }, { 0x05, OK_B }, { 0x06, OK_C }, { 0x07, OK_D }, { 0x08, OK_E }, { 0x09, OK_F }, { 0x0a, OK_G },
    { 0x0b, OK_H }, { 0x0c, OK_I }, { 0x0d, OK_J }, { 0x0e, OK_K }, { 0x0f, OK_L }, { 0x10, OK_M }, { 0x11, OK_N },
    { 0x12, OK_O }, { 0x13, OK_P }, { 0x14, OK_Q }, { 0x15, OK_R }, { 0x16, OK_S }, { 0x17, OK_T }, { 0x18, OK_U },
    { 0x19, OK_V }, { 0x1a, OK_W }, { 0x1b, OK_X }, { 0x1c, OK_Y }, { 0x1d, OK_Z },
    { 0x1e, OK_1 }, { 0x1f, OK_2 }, { 0x20, OK_3 }, { 0x21, OK_4 }, { 0x22, OK_5 }, { 0x23, OK_6 }, { 0x24, OK_7 },
    { 0x25, OK_8 }, { 0x26, OK_9 }, { 0x27, OK_0 },
    { 0x28, OK_RETURN }, { 0x58, OK_RETURN }, { 0x29, OK_ESC }, { 0x2a, OK_DEL }, { 0x4c, OK_DEL }, { 0x2b, OK_FUNCT },
    { 0x2c, OK_SPACE }, { 0x2d, OK_MINUS }, { 0x2e, OK_EQUALS }, { 0x2f, OK_LBRACKET }, { 0x30, OK_RBRACKET },
    { 0x31, OK_BACKSLASH }, { 0x33, OK_SEMICOLON }, { 0x34, OK_QUOTE }, { 0x36, OK_COMMA }, { 0x37, OK_PERIOD },
    { 0x38, OK_SLASH }, { 0x4f, OK_RIGHT }, { 0x50, OK_LEFT }, { 0x51, OK_DOWN }, { 0x52, OK_UP },
    { 0xe0, OK_CTRL }, { 0xe4, OK_CTRL }, { 0xe1, OK_LSHIFT }, { 0xe5, OK_RSHIFT }, { 0xe2, OK_FUNCT }, { 0xe6, OK_FUNCT },
};

static void __not_in_flash_func(render)(void *user, int y, int n, uint16_t *out)
{
    (void)user;
    for (int i = 0; i < n; i++) {
        uint16_t *o = out + i * PICO_W;
        const int r = y + i - (PICO_H - ORIC_H) / 2;
        if (r < 0 || r >= ORIC_H) { memset(o, 0, PICO_W * sizeof *o); continue; }
        memset(o, 0, (PICO_W - ORIC_W) / 2 * sizeof *o);
        oric_render_row565(r, o + (PICO_W - ORIC_W) / 2);
        memset(o + (PICO_W + ORIC_W) / 2, 0, (PICO_W - ORIC_W) / 2 * sizeof *o);
    }
}

static bool load(const char *name, const char **why)
{
    size_t size = 0;
    uint8_t *data = ql_sd_load_file(name, &size);
    if (!data) { *why = "SD read error or out of memory"; return false; }
    *why = oric_load(name, data, size);
    free(data);
    return !*why;
}

static const char *item(int i)
{
    switch (i) {
    case 0: return oric_tape_playing() ? "CASSETTE: STOP" : "CASSETTE: PLAY";
    case 1: return "TAKE CASSETTE AND DISK OUT";
    case 2: return "RESET";
    default: return NULL;
    }
}

static void item_do(int i)
{
    if (i == 0) oric_tape_play(!oric_tape_playing());
    else if (i == 1) { oric_eject(); comp_media[0] = 0; }
    else oric_reset();
}

static void frame(bool sound)
{
    const int16_t *audio;
    const int n = oric_run_frame(&audio);
    if (sound) pico_port_audio(audio, n);
}

static void release(void) { oric_keys_clear(); }

static const char *const kExts[] = ORIC_MEDIA_EXTS;
static const comp_pico_menu kMenu = { DSPC_MODEL ? "ORIC ATMOS" : "ORIC-1", kExts, load, item, item_do, frame, release };

static void game(void)
{
    for (;;) {
        pico_port_poll();
        int k;
        while ((k = pico_port_next_press()) >= 0) {
            if (k == 0x42) comp_media_menu(&kMenu);                // F9
            if (k == 0x45) comp_toggle_turbo();                    // F12
        }
        bool held[OK_COUNT] = { false };
        for (size_t i = 0; i < sizeof keymap / sizeof keymap[0]; i++)
            if (pico_port_key(keymap[i].usage)) held[keymap[i].key] = true;
        const uint32_t p = pico_port_pad();
        if (p & SP_UP) held[OK_UP] = true;
        if (p & SP_DOWN) held[OK_DOWN] = true;
        if (p & SP_LEFT) held[OK_LEFT] = true;
        if (p & SP_RIGHT) held[OK_RIGHT] = true;
        if (p & (SP_B1 | SP_B2)) held[OK_SPACE] = true;
        for (int c = 0; c < OK_COUNT; c++) oric_key(c, held[c]);
        frame(!comp_turbo);
        pico_port_frame_done();
    }
}

int main(void)
{
    pico_port_early();
    if (!dspc_init()) pico_port_rom_error();
    pico_port_cfg cfg = { DSPC_MODEL ? "ORIC ATMOS" : "ORIC-1", render, NULL, ORIC_AUDIO_RATE, ORIC_FPS, true };
    pico_port_open(&cfg);
    pico_port_run(game);
}
