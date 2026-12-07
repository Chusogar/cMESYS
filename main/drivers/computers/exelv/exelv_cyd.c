// exelv_cyd.c - the Exelvision EXL-100 / EXELTEL (EXELV_MODEL 0 / 1) on the
// ESP32 CYD (common/comp_cyd.h). The ROMs from the microSD (roms/exl100,
// roms/exeltel; the EXELTEL's 64 KB system ROM kept in the flash). The
// 320 x 250 screen is shown 320 x 240 (every 25th line left out), as on the
// RP2350.
//
// Media from the SD card (hold MEDIA): cartridges .bin .rom .cart (the
// machine resets), cassettes .k7 .wav. The serial console is the keyboard.
//
// Touch zones (MEDIA: hold = SD menu, tap = cassette play / stop):
//     MEDIA | 1      | 2        | HELP
//     LEFT  | UP     | DOWN     | RIGHT     (the joystick)
//     SPACE | ENTER  | ESC      | FIRE
// Nunchuk: the joystick, Z fire, C space.
#include "exelv_core.h"
#include "rom_data.h"
#include "../common/comp_cyd.h"

#ifndef EXELV_MODEL
#define EXELV_MODEL 0
#endif

static char media_name[40];

static bool load(const char *name, const char **why)
{
    size_t size = 0;
    uint8_t *data = ql_sd_load_file(name, &size);
    if (!data) {
        *why = "SD read error or out of memory";
        return false;
    }
    const bool tape = exelv_is_tape(name);
    const char *err = tape ? exelv_insert_tape(data, size) : exelv_insert_cart(data, size);
    free(data);
    if (!err && !tape) exelv_reset();
    *why = err ? err : "";
    if (!err) snprintf(media_name, sizeof media_name, "%s", name);
    return !err;
}

static void tap(void)
{
    if (!exelv_tape_inserted()) {
        cyd_show_toast("No cassette");
        return;
    }
    exelv_tape_play(!exelv_tape_playing());
    cyd_show_toast(exelv_tape_playing() ? "Cassette playing" : "Cassette stopped");
}

static const char *item(int i)
{
    switch (i) {
    case 0: return exelv_tape_playing() ? "Cassette stop" : "Cassette play";
    case 1: return "Take cartridge and cassette out";
    case 2: return "Reset";
    default: return NULL;
    }
}

static void item_do(int i)
{
    if (i == 0) {
        tap();
    } else if (i == 1) {
        exelv_eject_cart();
        exelv_eject_tape();
        media_name[0] = 0;
        exelv_reset();
    } else {
        exelv_reset();
    }
}

// the typist (and the serial console): the keys of a character
static int char_keys(char c, int *k)
{
    static const int kLetters[26] = {
        EK_A, EK_B, EK_C, EK_D, EK_E, EK_F, EK_G, EK_H, EK_I, EK_J, EK_K, EK_L, EK_M,
        EK_N, EK_O, EK_P, EK_Q, EK_R, EK_S, EK_T, EK_U, EK_V, EK_W, EK_X, EK_Y, EK_Z,
    };
    static const int kDigits[10] = { EK_0, EK_1, EK_2, EK_3, EK_4, EK_5, EK_6, EK_7, EK_8, EK_9 };
    if (c >= 'a' && c <= 'z') { k[0] = kLetters[c - 'a']; return 1; }
    if (c >= 'A' && c <= 'Z') { k[0] = EK_SHIFT; k[1] = kLetters[c - 'A']; return 2; }
    if (c >= '0' && c <= '9') { k[0] = kDigits[c - '0']; return 1; }
    switch (c) {
    case ' ': k[0] = EK_SPACE; return 1;
    case '\r': case '\n': k[0] = EK_ENTER; return 1;
    case 8: case 127: k[0] = EK_BACKSPACE; return 1;
    case 27: k[0] = EK_ESC; return 1;
    case 9: k[0] = EK_TAB; return 1;
    case '_': k[0] = EK_UNDERSCORE; return 1;
    case '-': k[0] = EK_SHIFT; k[1] = EK_UNDERSCORE; return 2;
    case '/': k[0] = EK_SLASH; return 1;
    case ':': k[0] = EK_SHIFT; k[1] = EK_SLASH; return 2;
    case '?': k[0] = EK_QUESTION; return 1;
    case ',': k[0] = EK_SHIFT; k[1] = EK_QUESTION; return 2;
    case '+': k[0] = EK_PLUS; return 1;
    case '=': k[0] = EK_SHIFT; k[1] = EK_PLUS; return 2;
    case '.': k[0] = EK_PERIOD; return 1;
    case ';': k[0] = EK_SHIFT; k[1] = EK_PERIOD; return 2;
    case '#': k[0] = EK_HASH; return 1;
    case ')': k[0] = EK_SHIFT; k[1] = EK_HASH; return 2;
    case '<': k[0] = EK_LESS; return 1;
    case '[': k[0] = EK_SHIFT; k[1] = EK_LESS; return 2;
    case '>': k[0] = EK_GREATER; return 1;
    case ']': k[0] = EK_SHIFT; k[1] = EK_GREATER; return 2;
    case '~': k[0] = EK_TILDE; return 1;
    case '^': k[0] = EK_SHIFT; k[1] = EK_TILDE; return 2;
    case '*': k[0] = EK_STAR; return 1;
    case '\\': k[0] = EK_SHIFT; k[1] = EK_STAR; return 2;
    case '%': k[0] = EK_PERCENT; return 1;
    case '@': k[0] = EK_SHIFT; k[1] = EK_PERCENT; return 2;
    default: return 0;
    }
}

static void key(int code, bool down) { exelv_key(code, down); }
static void keys_clear(void) { exelv_keys_clear(); }

static void input(const comp_cyd_in *in)
{
    exelv_keys_clear();
    if (in->zones & (1 << 1)) exelv_key(EK_1, true);
    if (in->zones & (1 << 2)) exelv_key(EK_2, true);
    if (in->zones & (1 << 8) || in->fire2) exelv_key(EK_SPACE, true);
    if (in->zones & (1 << 9)) exelv_key(EK_ENTER, true);
    if (in->zones & (1 << 10)) exelv_key(EK_ESC, true);
    uint8_t joy = 0;
    if (in->zones & (1 << 4) || in->left) joy |= EXELV_JOY_LEFT;
    if (in->zones & (1 << 5) || in->up) joy |= EXELV_JOY_UP;
    if (in->zones & (1 << 6) || in->down) joy |= EXELV_JOY_DOWN;
    if (in->zones & (1 << 7) || in->right) joy |= EXELV_JOY_RIGHT;
    if (in->zones & (1 << 11) || in->fire) joy |= EXELV_JOY_FIRE;
    exelv_joy(joy);
}

static int frame(const int16_t **audio)
{
    const int n = exelv_run_frame(audio);
    size_t saved = 0;
    free(exelv_take_tape_save(&saved));         // (no SAVE to the microSD)
    return n;
}

static void render(int y, uint16_t *row)
{
    static uint16_t line[EXELV_W];
    exelv_render_row565(1 + y * 250 / 240, line);
    memcpy(row, line + (EXELV_W - 320) / 2, 320 * sizeof *row);
}

static void colours(void) { exelv_set_rgb565(rgb565); }

#define TITLE (EXELV_MODEL ? "EXELTEL" : "EXL-100")
static const char *const kExts[] = EXELV_MEDIA_EXTS;
static const comp_cyd_machine kMachine = {
    "exelv", EXELV_MODEL ? "exeltel" : "exl100", TITLE, "MEDIA: CASSETTE / HOLD=SD", { 120, 200, 255 },
    kExts, EXELV_MEDIA_LABEL, EXELV_AUDIO_RATE, load, item, item_do, tap, input, frame, render,
    { NULL, "1", "2", NULL, "LEFT", "UP", "DOWN", "RIGHT", "SPACE", "ENTER", "ESC", "FIRE" },
    char_keys, key, keys_clear, media_name, colours,
};

void app_main(void)
{
    static const cyd_game_t info = { EXELV_MODEL ? "exeltel" : "exl100", TITLE, "MEDIA: CASSETTE / HOLD=SD",
                                     { 120, 200, 255 } };
    cyd_boot(&info);
    if (!exelv_rom_load()) cyd_rom_error();
    if (!exelv_init(EXELV_MODEL, exelv_rom_main, exelv_rom_sub, exelv_rom_sys)) {
        ESP_LOGE("exelv", "out of memory for the %s", TITLE);
        abort();
    }
    comp_cyd_start(&kMachine);
}
