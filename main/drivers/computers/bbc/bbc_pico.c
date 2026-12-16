// bbc_pico.c - the BBC Micro A / B / B+ 128 (DSPC_MODEL 0 / 1 / 2) on the
// RP2350-PiZero (HDMI); the ROMs from the flash or the microSD (roms/bbca,
// roms/bbcb, roms/bbcbp128, roms/saa5050: bbc_dspc.c's dspc_init). The 640 x
// 256 picture at 320 x 240 (two dots in one, one line in 16 left out).
//
// USB keyboard: as the desktop's (the BBC's keys by position; F1-F9 f1-f9,
// F10 f0, Esc ESCAPE, Backspace DELETE, Delete COPY, End BREAK). Host keys:
//   F11 media menu (microSD: discs .ssd .dsd: SHIFT-BREAK; take it out,
//       reset)   F12 TURBO
// A USB gamepad is the joystick (the ADC).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico_port.h"
#include "bbc_core.h"
#include "../common/dspc.h"
#include "../common/comp_pico.h"

static const struct { uint8_t usage; uint8_t key; } keymap[] = {
    { 0x04, BK_A }, { 0x05, BK_B }, { 0x06, BK_C }, { 0x07, BK_D }, { 0x08, BK_E }, { 0x09, BK_F }, { 0x0a, BK_G },
    { 0x0b, BK_H }, { 0x0c, BK_I }, { 0x0d, BK_J }, { 0x0e, BK_K }, { 0x0f, BK_L }, { 0x10, BK_M }, { 0x11, BK_N },
    { 0x12, BK_O }, { 0x13, BK_P }, { 0x14, BK_Q }, { 0x15, BK_R }, { 0x16, BK_S }, { 0x17, BK_T }, { 0x18, BK_U },
    { 0x19, BK_V }, { 0x1a, BK_W }, { 0x1b, BK_X }, { 0x1c, BK_Y }, { 0x1d, BK_Z },
    { 0x1e, BK_1 }, { 0x1f, BK_2 }, { 0x20, BK_3 }, { 0x21, BK_4 }, { 0x22, BK_5 }, { 0x23, BK_6 }, { 0x24, BK_7 },
    { 0x25, BK_8 }, { 0x26, BK_9 }, { 0x27, BK_0 },
    { 0x28, BK_RETURN }, { 0x58, BK_RETURN }, { 0x29, BK_ESCAPE }, { 0x2a, BK_DELETE }, { 0x4c, BK_COPY },
    { 0x2b, BK_TAB }, { 0x2c, BK_SPACE }, { 0x2d, BK_MINUS }, { 0x2e, BK_CARET }, { 0x2f, BK_AT },
    { 0x30, BK_LBRACKET }, { 0x31, BK_BACKSLASH }, { 0x33, BK_SEMICOLON }, { 0x34, BK_COLON }, { 0x35, BK_POUND },
    { 0x36, BK_COMMA }, { 0x37, BK_PERIOD }, { 0x38, BK_SLASH }, { 0x39, BK_CAPSLOCK }, { 0x4a, BK_RBRACKET },
    { 0x4d, BK_BREAK }, { 0x4f, BK_RIGHT }, { 0x50, BK_LEFT }, { 0x51, BK_DOWN }, { 0x52, BK_UP },
    { 0x3a, BK_F1 }, { 0x3b, BK_F2 }, { 0x3c, BK_F3 }, { 0x3d, BK_F4 }, { 0x3e, BK_F5 }, { 0x3f, BK_F6 },
    { 0x40, BK_F7 }, { 0x41, BK_F8 }, { 0x42, BK_F9 }, { 0x43, BK_F0 },
    { 0xe0, BK_CTRL }, { 0xe4, BK_CTRL }, { 0xe1, BK_SHIFT }, { 0xe5, BK_SHIFT }, { 0xe6, BK_SHIFTLOCK },
};

static void __not_in_flash_func(render)(void *user, int y, int n, uint16_t *out)
{
    (void)user;
    for (int i = 0; i < n; i++) bbc_render_row565((y + i) * BBC_H / PICO_H, out + i * PICO_W, PICO_W);
}

static bool load(const char *name, const char **why)
{
    size_t size = 0;
    uint8_t *data = ql_sd_load_file(name, &size);
    if (!data) { *why = "SD read error or out of memory"; return false; }
    *why = bbc_load(name, data, size);
    free(data);
    return !*why;
}

static const char *item(int i)
{
    switch (i) {
    case 0: return "SHIFT-BREAK (BOOT THE DISC)";
    case 1: return "TAKE THE DISC OUT";
    case 2: return "BREAK";
    default: return NULL;
    }
}

static void item_do(int i)
{
    if (i == 0) bbc_reset(true);
    else if (i == 1) { bbc_eject(); comp_media[0] = 0; }
    else bbc_reset(false);
}

static void frame(bool sound)
{
    const int16_t *audio;
    const int n = bbc_run_frame(&audio);
    if (sound) pico_port_audio(audio, n);
}

static void release(void) { bbc_keys_clear(); bbc_joy(0); }

static const char *const kExts[] = BBC_MEDIA_EXTS;
static const comp_pico_menu kMenu = { DSPC_MODEL == 0 ? "BBC MODEL A" : DSPC_MODEL == 1 ? "BBC MODEL B" : "BBC B+ 128",
                                      kExts, load, item, item_do, frame, release };

static void game(void)
{
    for (;;) {
        pico_port_poll();
        int k;
        while ((k = pico_port_next_press()) >= 0) {
            if (k == 0x44) comp_media_menu(&kMenu);                // F11
            if (k == 0x45) comp_toggle_turbo();                    // F12
        }
        bool held[BK_COUNT] = { false };
        for (size_t i = 0; i < sizeof keymap / sizeof keymap[0]; i++)
            if (pico_port_key(keymap[i].usage)) held[keymap[i].key] = true;
        for (int c = 0; c < BK_COUNT; c++) bbc_key(c, held[c]);
        uint8_t j = 0;
        const uint32_t p = pico_port_pad();
        if (p & SP_UP) j |= BBC_JOY_UP;
        if (p & SP_DOWN) j |= BBC_JOY_DOWN;
        if (p & SP_LEFT) j |= BBC_JOY_LEFT;
        if (p & SP_RIGHT) j |= BBC_JOY_RIGHT;
        if (p & (SP_B1 | SP_B2)) j |= BBC_JOY_FIRE;
        bbc_joy(j);
        frame(!comp_turbo);
        pico_port_frame_done();
    }
}

int main(void)
{
    pico_port_early();
    if (!dspc_init()) pico_port_rom_error();
    pico_port_cfg cfg = { DSPC_MODEL == 0 ? "BBC MODEL A" : DSPC_MODEL == 1 ? "BBC MODEL B" : "BBC B+ 128", render, NULL,
                          BBC_AUDIO_RATE, BBC_FPS, true };
    pico_port_open(&cfg);
    pico_port_run(game);
}
