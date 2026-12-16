// oric_core.h - Tangerine Oric-1 (1983) and Oric Atmos (1984): a C port of
// DSP emulator's oric_hw.pas (with its oric_disc.pas: the Microdisc).
//
// A 6502 at 1 MHz, 64 KB of RAM, the 16 KB BASIC ROM; a 6522 VIA (the
// keyboard rows, the AY-3-8912's bus on port A and CA2 / CB2, the cassette
// on CB1 and PB6); the AY's port A the keyboard's columns. The ULA draws
// 240 x 224 (40 cells of 6 dots; TEXT and HIRES, the serial attributes).
// The Atmos has the Microdisc (a WD1793 and its 8 KB ROM, MFM_DISK .dsk
// images) and boots from it when a disk is in.
//
// Media: .tap cassettes (played as the tape's signal, CLOAD"" typed), .dsk
// disks (the Atmos: drive A, the machine restarts from it).
#ifndef ORIC_CORE_H
#define ORIC_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ORIC_W 240
#define ORIC_H 224
#if defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE) || defined(PICO_BAND)
#define ORIC_AUDIO_RATE 22050
#else
#define ORIC_AUDIO_RATE 44100
#endif
#define ORIC_FPS (1000000.0 / (312 * 64))
#define ORIC_MEDIA_EXTS { ".tap", ".dsk", NULL }
#define ORIC_MEDIA_LABEL "TAP DSK"

enum { ORIC_ORIC1 = 0, ORIC_ATMOS = 1 };

// The keys: the matrix, row * 8 + bit (MAME's ROW0-ROW7)
enum {
    OK_7 = 0, OK_N, OK_5, OK_V, OK_R0_4, OK_1, OK_X, OK_3,
    OK_J = 8, OK_T, OK_R, OK_F, OK_R1_4, OK_ESC, OK_Q, OK_D,
    OK_M = 16, OK_6, OK_B, OK_4, OK_CTRL, OK_Z, OK_2, OK_C,
    OK_K = 24, OK_9, OK_SEMICOLON, OK_MINUS, OK_R3_4, OK_R3_5, OK_BACKSLASH, OK_QUOTE,
    OK_SPACE = 32, OK_COMMA, OK_PERIOD, OK_UP, OK_LSHIFT, OK_LEFT, OK_DOWN, OK_RIGHT,
    OK_U = 40, OK_I, OK_O, OK_P, OK_FUNCT, OK_DEL, OK_RBRACKET, OK_LBRACKET,
    OK_Y = 48, OK_H, OK_G, OK_E, OK_R6_4, OK_A, OK_S, OK_W,
    OK_8 = 56, OK_L, OK_0, OK_SLASH, OK_RSHIFT, OK_RETURN, OK_R7_6, OK_EQUALS,
    OK_COUNT = 64
};

// The ROMs (copied): BASIC (16 KB) and the Microdisc's (8 KB, the Atmos;
// NULL: no Microdisc). false: no BASIC or no memory.
bool oric_init(int model, const uint8_t *basic, const uint8_t *microdisc);
void oric_reset(void);
int oric_run_frame(const int16_t **audio);      // mono samples at ORIC_AUDIO_RATE
int oric_model(void);
void oric_key(int code, bool down);
void oric_keys_clear(void);
// A picture row, ORIC_W dots: 0xRRGGBB, or RGB565 (in the panel's own format
// once oric_set_rgb565 is given one)
void oric_render_row(int y, uint32_t *out);
void oric_render_row565(int y, uint16_t *out);
void oric_set_rgb565(uint16_t (*conv)(uint8_t r, uint8_t g, uint8_t b));
// A .tap or a .dsk (copied); NULL: in, else why not
const char *oric_load(const char *name, const uint8_t *data, size_t size);
bool oric_is_tape(const char *name);
void oric_eject(void);
bool oric_tape_inserted(void);
void oric_tape_play(bool on);
bool oric_tape_playing(void);
bool oric_disk_inserted(void);
#endif
