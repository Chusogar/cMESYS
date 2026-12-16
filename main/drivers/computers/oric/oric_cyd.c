// oric_cyd.c - the Oric-1 / Atmos (DSPC_MODEL 0 / 1) on the ESP32 CYD
// (common/comp_cyd.h). The ROMs from the microSD (roms/oric1, roms/orica,
// roms/oric_microdisc: oric_dspc.c's dspc_init). The 240 x 224 picture in the
// middle of the 320 x 240 screen.
//
// Media from the SD card (hold MEDIA): cassettes .tap (CLOAD"" is typed),
// disks .dsk (the Atmos: it boots). The serial console is the keyboard.
//
// Touch zones (MEDIA: hold = SD menu, tap = cassette play / stop):
//     MEDIA | 1      | 2        | HELP
//     LEFT  | UP     | DOWN     | RIGHT     (the cursor keys)
//     SPACE | RETURN | ESC      | FIRE      (SPACE)
// Nunchuk: the cursor keys, Z and C SPACE.
#include "oric_core.h"
#include "../common/dspc.h"
#include "../common/comp_cyd.h"

#ifndef DSPC_MODEL
#define DSPC_MODEL 1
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
    const char *err = oric_load(name, data, size);
    free(data);
    *why = err ? err : "";
    if (!err) snprintf(media_name, sizeof media_name, "%s", name);
    return !err;
}

static void tap(void)
{
    if (!oric_tape_inserted()) {
        cyd_show_toast("No cassette");
        return;
    }
    oric_tape_play(!oric_tape_playing());
    cyd_show_toast(oric_tape_playing() ? "Cassette playing" : "Cassette stopped");
}

static const char *item(int i)
{
    switch (i) {
    case 0: return oric_tape_playing() ? "Cassette stop" : "Cassette play";
    case 1: return "Take cassette and disk out";
    case 2: return "Reset";
    default: return NULL;
    }
}

static void item_do(int i)
{
    if (i == 0) {
        tap();
    } else if (i == 1) {
        oric_eject();
        media_name[0] = 0;
    } else {
        oric_reset();
    }
}

// the typist (and the serial console): the keys of a character
static int char_keys(char c, int *k)
{
    static const int kLetters[26] = {
        OK_A, OK_B, OK_C, OK_D, OK_E, OK_F, OK_G, OK_H, OK_I, OK_J, OK_K, OK_L, OK_M,
        OK_N, OK_O, OK_P, OK_Q, OK_R, OK_S, OK_T, OK_U, OK_V, OK_W, OK_X, OK_Y, OK_Z,
    };
    static const int kDigits[10] = { OK_0, OK_1, OK_2, OK_3, OK_4, OK_5, OK_6, OK_7, OK_8, OK_9 };
    if (c >= 'a' && c <= 'z') { k[0] = kLetters[c - 'a']; return 1; }
    if (c >= 'A' && c <= 'Z') { k[0] = kLetters[c - 'A']; return 1; }     // (the Oric types capitals)
    if (c >= '0' && c <= '9') { k[0] = kDigits[c - '0']; return 1; }
    switch (c) {
    case ' ': k[0] = OK_SPACE; return 1;
    case '\r': case '\n': k[0] = OK_RETURN; return 1;
    case 8: case 127: k[0] = OK_DEL; return 1;
    case 27: k[0] = OK_ESC; return 1;
    case '"': k[0] = OK_LSHIFT; k[1] = OK_QUOTE; return 2;
    case '\'': k[0] = OK_QUOTE; return 1;
    case ',': k[0] = OK_COMMA; return 1;
    case '.': k[0] = OK_PERIOD; return 1;
    case ';': k[0] = OK_SEMICOLON; return 1;
    case ':': k[0] = OK_LSHIFT; k[1] = OK_SEMICOLON; return 2;
    case '/': k[0] = OK_SLASH; return 1;
    case '?': k[0] = OK_LSHIFT; k[1] = OK_SLASH; return 2;
    case '-': k[0] = OK_MINUS; return 1;
    case '=': k[0] = OK_EQUALS; return 1;
    case '+': k[0] = OK_LSHIFT; k[1] = OK_EQUALS; return 2;
    case '(': k[0] = OK_LSHIFT; k[1] = OK_9; return 2;
    case ')': k[0] = OK_LSHIFT; k[1] = OK_0; return 2;
    case '*': k[0] = OK_LSHIFT; k[1] = OK_8; return 2;
    case '$': k[0] = OK_LSHIFT; k[1] = OK_4; return 2;
    default: return 0;
    }
}

static void key(int code, bool down) { oric_key(code, down); }
static void keys_clear(void) { oric_keys_clear(); }

static void input(const comp_cyd_in *in)
{
    oric_keys_clear();
    if (in->zones & (1 << 1)) oric_key(OK_1, true);
    if (in->zones & (1 << 2)) oric_key(OK_2, true);
    if (in->zones & (1 << 4) || in->left) oric_key(OK_LEFT, true);
    if (in->zones & (1 << 5) || in->up) oric_key(OK_UP, true);
    if (in->zones & (1 << 6) || in->down) oric_key(OK_DOWN, true);
    if (in->zones & (1 << 7) || in->right) oric_key(OK_RIGHT, true);
    if (in->zones & ((1 << 8) | (1 << 11)) || in->fire || in->fire2) oric_key(OK_SPACE, true);
    if (in->zones & (1 << 9)) oric_key(OK_RETURN, true);
    if (in->zones & (1 << 10)) oric_key(OK_ESC, true);
}

static int frame(const int16_t **audio) { return oric_run_frame(audio); }

static void render(int y, uint16_t *row)
{
    const int r = y - (240 - ORIC_H) / 2;
    if (r < 0 || r >= ORIC_H) { memset(row, 0, 320 * sizeof *row); return; }
    memset(row, 0, (320 - ORIC_W) / 2 * sizeof *row);
    oric_render_row565(r, row + (320 - ORIC_W) / 2);
    memset(row + (320 + ORIC_W) / 2, 0, (320 - ORIC_W) / 2 * sizeof *row);
}

static void colours(void) { oric_set_rgb565(rgb565); }

#define TITLE (DSPC_MODEL ? "Oric Atmos" : "Oric-1")
static const char *const kExts[] = ORIC_MEDIA_EXTS;
static const comp_cyd_machine kMachine = {
    "oric", DSPC_MODEL ? "orica" : "oric1", TITLE, "MEDIA: CASSETTE / HOLD=SD", { 230, 60, 60 },
    kExts, ORIC_MEDIA_LABEL, ORIC_AUDIO_RATE, load, item, item_do, tap, input, frame, render,
    { NULL, "1", "2", NULL, "LEFT", "UP", "DOWN", "RIGHT", "SPACE", "RETURN", "ESC", "FIRE" },
    char_keys, key, keys_clear, media_name, colours,
};

void app_main(void)
{
    static const cyd_game_t info = { DSPC_MODEL ? "orica" : "oric1", TITLE, "MEDIA: CASSETTE / HOLD=SD", { 230, 60, 60 } };
    cyd_boot(&info);
    if (!dspc_init()) cyd_rom_error();
    comp_cyd_start(&kMachine);
}
