// bbc_core.h - Acorn BBC Micro: Model A (16 KB), Model B (32 KB, the 8271
// disc interface and DFS) and B+ 128 (64 KB with the shadow screen, 64 KB of
// sideways RAM, the 1770 disc interface and DFS 2.23).
//
// A 6502 at 2 MHz; the 6845 CRTC and the video ULA (MODEs 0-6: 640 x 256
// at most, the 16 logical colours, flashing); the SAA5050 teletext of MODE 7
// (its font ROM); the system VIA (the keyboard's matrix through the slow
// bus, the addressable latch: the SN76489's write, the screen's wrap size;
// the vsync on CA1, the keyboard on CA2) and the user VIA; the paged ROMs at
// $8000 (ROMSEL), the OS at $C000, SHEILA's I/O at $FE00.
//
// The picture is 640 x 256 (each line twice: 640 x 512 on screen), 50 Hz.
// Media: .ssd / .dsd disc images (drive 0; the machine restarts with SHIFT
// held: the disc's !BOOT runs).
#ifndef BBC_CORE_H
#define BBC_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BBC_W 640
#define BBC_H 256
#if defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE) || defined(PICO_BAND)
#define BBC_AUDIO_RATE 22050
#else
#define BBC_AUDIO_RATE 44100
#endif
#define BBC_FPS (2000000.0 / (312 * 128))
#define BBC_MEDIA_EXTS { ".ssd", ".dsd", NULL }
#define BBC_MEDIA_LABEL "SSD DSD"

enum { BBC_A = 0, BBC_B = 1, BBC_BPLUS = 2 };

// The keys: the matrix, row * 16 + column (the OS's internal key numbers:
// INKEY -(code + 1))
enum {
    BK_SHIFT = 0x00, BK_CTRL = 0x01,
    BK_Q = 0x10, BK_3, BK_4, BK_5, BK_F4, BK_8, BK_F7, BK_MINUS, BK_CARET, BK_LEFT,
    BK_F0 = 0x20, BK_W, BK_E, BK_T, BK_7, BK_I, BK_9, BK_0, BK_POUND, BK_DOWN,
    BK_1 = 0x30, BK_2, BK_D, BK_R, BK_6, BK_U, BK_O, BK_P, BK_LBRACKET, BK_UP,
    BK_CAPSLOCK = 0x40, BK_A, BK_X, BK_F, BK_Y, BK_J, BK_K, BK_AT, BK_COLON, BK_RETURN,
    BK_SHIFTLOCK = 0x50, BK_S, BK_C, BK_G, BK_H, BK_N, BK_L, BK_SEMICOLON, BK_RBRACKET, BK_DELETE,
    BK_TAB = 0x60, BK_Z, BK_SPACE, BK_V, BK_B, BK_M, BK_COMMA, BK_PERIOD, BK_SLASH, BK_COPY,
    BK_ESCAPE = 0x70, BK_F1, BK_F2, BK_F3, BK_F5, BK_F6, BK_F8, BK_F9, BK_BACKSLASH, BK_RIGHT,
    BK_BREAK = 0x7f,                    // (not in the matrix: the reset)
    BK_COUNT = 0x80
};
// The joystick (the ADC's channels 0-1 and the fire button: PB4 of the system VIA)
enum { BBC_JOY_UP = 1, BBC_JOY_DOWN = 2, BBC_JOY_LEFT = 4, BBC_JOY_RIGHT = 8, BBC_JOY_FIRE = 16 };

// The ROMs (copied): the OS (16 KB; the B+'s 32 KB bpos2: BASIC then the OS),
// BASIC (16 KB; NULL on the B+), the DFS (8 or 16 KB, NULL: none) and the
// SAA5050's characters (960 bytes, NULL: a built-in-less blank teletext).
bool bbc_init(int model, const uint8_t *os, size_t os_size, const uint8_t *basic, const uint8_t *dfs, size_t dfs_size,
              const uint8_t *saa5050);
void bbc_reset(bool shift_boot);        // the power on (or BREAK); shift_boot: SHIFT held (the disc boots)
int bbc_run_frame(const int16_t **audio);
int bbc_model(void);
void bbc_key(int code, bool down);
void bbc_keys_clear(void);
void bbc_joy(uint8_t bits);
void bbc_render_row(int y, uint32_t *out);          // BBC_W dots, 0xRRGGBB
void bbc_render_row565(int y, uint16_t *out, int w); // w dots (640, or 320: two in one)
void bbc_set_rgb565(uint16_t (*conv)(uint8_t r, uint8_t g, uint8_t b));
// A disc (.ssd .dsd, copied) in drive 0 and a SHIFT-BREAK; NULL: in
const char *bbc_load(const char *name, const uint8_t *data, size_t size);
void bbc_eject(void);
bool bbc_disk_inserted(void);
#endif
