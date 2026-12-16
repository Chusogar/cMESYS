// bbc_cyd.c - the BBC Micro A / B (DSPC_MODEL 0 / 1; the B+ 128 on the TTGO
// VGA32: its RAM in the PSRAM) on the ESP32 CYD (common/comp_cyd.h). The ROMs
// from the microSD (roms/bbca, roms/bbcb, roms/bbcbp128, roms/saa5050:
// bbc_dspc.c's dspc_init). The 640 x 256 picture at 320 x 240 (two dots in
// one, one line in 16 left out).
//
// Media from the SD card (hold MEDIA): discs .ssd .dsd (drive 0, SHIFT-BREAK).
// The serial console is the keyboard.
//
// Touch zones (MEDIA: hold = SD menu, tap = SHIFT-BREAK):
//     MEDIA | 1      | 2        | HELP
//     Z     | :      | /        | X         (the BBC's games' keys)
//     SPACE | RETURN | ESCAPE   | FIRE      (the joystick's button)
// Nunchuk: the joystick (the ADC), Z fire, C SPACE.
#include "bbc_core.h"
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
    const char *err = bbc_load(name, data, size);
    free(data);
    *why = err ? err : "";
    if (!err) snprintf(media_name, sizeof media_name, "%s", name);
    return !err;
}

static void tap(void)
{
    bbc_reset(true);
    cyd_show_toast("SHIFT-BREAK");
}

static const char *item(int i)
{
    switch (i) {
    case 0: return "SHIFT-BREAK (boot the disc)";
    case 1: return "Take the disc out";
    case 2: return "BREAK";
    default: return NULL;
    }
}

static void item_do(int i)
{
    if (i == 0) {
        bbc_reset(true);
    } else if (i == 1) {
        bbc_eject();
        media_name[0] = 0;
    } else {
        bbc_reset(false);
    }
}

// the typist (and the serial console): the keys of a character
static int char_keys(char c, int *k)
{
    static const int kLetters[26] = {
        BK_A, BK_B, BK_C, BK_D, BK_E, BK_F, BK_G, BK_H, BK_I, BK_J, BK_K, BK_L, BK_M,
        BK_N, BK_O, BK_P, BK_Q, BK_R, BK_S, BK_T, BK_U, BK_V, BK_W, BK_X, BK_Y, BK_Z,
    };
    static const int kDigits[10] = { BK_0, BK_1, BK_2, BK_3, BK_4, BK_5, BK_6, BK_7, BK_8, BK_9 };
    if (c >= 'a' && c <= 'z') { k[0] = kLetters[c - 'a']; return 1; }        // (CAPS LOCK is on)
    if (c >= 'A' && c <= 'Z') { k[0] = kLetters[c - 'A']; return 1; }
    if (c >= '0' && c <= '9') { k[0] = kDigits[c - '0']; return 1; }
    switch (c) {
    case ' ': k[0] = BK_SPACE; return 1;
    case '\r': case '\n': k[0] = BK_RETURN; return 1;
    case 8: case 127: k[0] = BK_DELETE; return 1;
    case 27: k[0] = BK_ESCAPE; return 1;
    case '"': k[0] = BK_SHIFT; k[1] = BK_2; return 2;
    case ':': k[0] = BK_COLON; return 1;
    case '*': k[0] = BK_SHIFT; k[1] = BK_COLON; return 2;
    case ';': k[0] = BK_SEMICOLON; return 1;
    case '+': k[0] = BK_SHIFT; k[1] = BK_SEMICOLON; return 2;
    case ',': k[0] = BK_COMMA; return 1;
    case '.': k[0] = BK_PERIOD; return 1;
    case '/': k[0] = BK_SLASH; return 1;
    case '?': k[0] = BK_SHIFT; k[1] = BK_SLASH; return 2;
    case '-': k[0] = BK_MINUS; return 1;
    case '=': k[0] = BK_SHIFT; k[1] = BK_MINUS; return 2;
    case '(': k[0] = BK_SHIFT; k[1] = BK_8; return 2;
    case ')': k[0] = BK_SHIFT; k[1] = BK_9; return 2;
    case '@': k[0] = BK_AT; return 1;
    default: return 0;
    }
}

static void key(int code, bool down) { bbc_key(code, down); }
static void keys_clear(void) { bbc_keys_clear(); }

static void input(const comp_cyd_in *in)
{
    bbc_keys_clear();
    if (in->zones & (1 << 1)) bbc_key(BK_1, true);
    if (in->zones & (1 << 2)) bbc_key(BK_2, true);
    if (in->zones & (1 << 4)) bbc_key(BK_Z, true);
    if (in->zones & (1 << 5)) bbc_key(BK_COLON, true);
    if (in->zones & (1 << 6)) bbc_key(BK_SLASH, true);
    if (in->zones & (1 << 7)) bbc_key(BK_X, true);
    if (in->zones & (1 << 8) || in->fire2) bbc_key(BK_SPACE, true);
    if (in->zones & (1 << 9)) bbc_key(BK_RETURN, true);
    if (in->zones & (1 << 10)) bbc_key(BK_ESCAPE, true);
    uint8_t j = 0;
    if (in->left) j |= BBC_JOY_LEFT;
    if (in->right) j |= BBC_JOY_RIGHT;
    if (in->up) j |= BBC_JOY_UP;
    if (in->down) j |= BBC_JOY_DOWN;
    if (in->zones & (1 << 11) || in->fire) j |= BBC_JOY_FIRE;
    bbc_joy(j);
}

static int frame(const int16_t **audio) { return bbc_run_frame(audio); }

static void render(int y, uint16_t *row) { bbc_render_row565(y * BBC_H / 240, row, 320); }

static void colours(void) { bbc_set_rgb565(rgb565); }

#define TITLE (DSPC_MODEL == 0 ? "BBC Micro A" : DSPC_MODEL == 1 ? "BBC Micro B" : "BBC Micro B+")
static const char *const kExts[] = BBC_MEDIA_EXTS;
static const comp_cyd_machine kMachine = {
    "bbc", DSPC_MODEL == 0 ? "bbca" : DSPC_MODEL == 1 ? "bbcb" : "bbcbp128", TITLE, "MEDIA: SHIFT-BREAK / HOLD=SD",
    { 230, 210, 160 }, kExts, BBC_MEDIA_LABEL, BBC_AUDIO_RATE, load, item, item_do, tap, input, frame, render,
    { NULL, "1", "2", NULL, "Z", ":", "/", "X", "SPACE", "RETURN", "ESCAPE", "FIRE" },
    char_keys, key, keys_clear, media_name, colours,
};

void app_main(void)
{
    static const cyd_game_t info = { DSPC_MODEL == 0 ? "bbca" : DSPC_MODEL == 1 ? "bbcb" : "bbcbp128", TITLE,
                                     "MEDIA: SHIFT-BREAK / HOLD=SD", { 230, 210, 160 } };
    cyd_boot(&info);
    if (!dspc_init()) cyd_rom_error();
    comp_cyd_start(&kMachine);
}
