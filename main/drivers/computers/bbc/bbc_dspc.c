// bbc_dspc.c - the BBC Micro A / B / B+ 128 (DSPC_MODEL 0 / 1 / 2) on the
// dspc interface (common/dspc.h: the desktop, web and Windows frontend
// dspc_sdl.c). The ROMs from storage: MAME's bbca / bbcb / bbcbp128 sets and
// saa5050.
//
// The PC keyboard is the BBC's, by position: the letters and digits, F1-F9
// f1-f9 and F10 f0, Esc ESCAPE, Tab TAB, Caps Lock CAPS LOCK, Backspace
// DELETE, Delete COPY, - "- =", = "^ ~", ` "_ £", [ "@", ] "[ {",
// \ "\ |", ; "; +", ' ": *", Right Alt SHIFT LOCK, the Windows key BREAK
// (with SHIFT: the disc boots). A gamepad is the joystick (the ADC).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bbc_core.h"
#include "../common/dspc.h"
#include "../common/dspc_rom.h"

#ifndef DSPC_MODEL
#define DSPC_MODEL 1
#endif

static const char *const kExts[] = BBC_MEDIA_EXTS;
static const char *const kNoExts[] = { NULL };
const dspc_info dspc_machine = {
    DSPC_MODEL == 0 ? "bbca" : DSPC_MODEL == 1 ? "bbcb" : "bbcbp128",
    DSPC_MODEL == 0 ? "BBC Micro Model A" : DSPC_MODEL == 1 ? "BBC Micro Model B" : "BBC Micro B+ 128",
    BBC_W, BBC_H, 2, BBC_FPS, BBC_AUDIO_RATE, DSPC_MODEL == 0 ? "" : BBC_MEDIA_LABEL,
    DSPC_MODEL == 0 ? kNoExts : kExts, "*.ssd *.SSD *.dsd *.DSD *.zip *.ZIP", ".ssd,.dsd,.zip" };

static uint32_t *frame;

static const struct { int dk; int key; } kKeys[] = {
    { DK_A, BK_A }, { DK_B, BK_B }, { DK_C, BK_C }, { DK_D, BK_D }, { DK_E, BK_E }, { DK_F, BK_F }, { DK_G, BK_G },
    { DK_H, BK_H }, { DK_I, BK_I }, { DK_J, BK_J }, { DK_K, BK_K }, { DK_L, BK_L }, { DK_M, BK_M }, { DK_N, BK_N },
    { DK_O, BK_O }, { DK_P, BK_P }, { DK_Q, BK_Q }, { DK_R, BK_R }, { DK_S, BK_S }, { DK_T, BK_T }, { DK_U, BK_U },
    { DK_V, BK_V }, { DK_W, BK_W }, { DK_X, BK_X }, { DK_Y, BK_Y }, { DK_Z, BK_Z },
    { DK_0, BK_0 }, { DK_1, BK_1 }, { DK_2, BK_2 }, { DK_3, BK_3 }, { DK_4, BK_4 }, { DK_5, BK_5 }, { DK_6, BK_6 },
    { DK_7, BK_7 }, { DK_8, BK_8 }, { DK_9, BK_9 },
    { DK_ENTER, BK_RETURN }, { DK_SPACE, BK_SPACE }, { DK_LSHIFT, BK_SHIFT }, { DK_RSHIFT, BK_SHIFT },
    { DK_LCTRL, BK_CTRL }, { DK_RCTRL, BK_CTRL }, { DK_BACKSPACE, BK_DELETE }, { DK_DELETE, BK_COPY },
    { DK_UP, BK_UP }, { DK_DOWN, BK_DOWN }, { DK_LEFT, BK_LEFT }, { DK_RIGHT, BK_RIGHT },
    { DK_COMMA, BK_COMMA }, { DK_PERIOD, BK_PERIOD }, { DK_SEMICOLON, BK_SEMICOLON }, { DK_QUOTE, BK_COLON },
    { DK_SLASH, BK_SLASH }, { DK_MINUS, BK_MINUS }, { DK_EQUALS, BK_CARET }, { DK_BACKQUOTE, BK_POUND },
    { DK_AT, BK_AT }, { DK_PLUS, BK_LBRACKET }, { DK_BACKSLASH, BK_BACKSLASH }, { DK_HOME, BK_RBRACKET },
    { DK_ESCAPE, BK_ESCAPE }, { DK_TAB, BK_TAB }, { DK_CAPSLOCK, BK_CAPSLOCK }, { DK_RALT, BK_SHIFTLOCK },
    { DK_F1, BK_F1 }, { DK_F2, BK_F2 }, { DK_F3, BK_F3 }, { DK_F4, BK_F4 }, { DK_F5, BK_F5 }, { DK_F6, BK_F6 },
    { DK_F7, BK_F7 }, { DK_F8, BK_F8 }, { DK_F9, BK_F9 }, { DK_F10, BK_F0 },
    { DK_LGUI, BK_BREAK }, { DK_RGUI, BK_BREAK },
};

bool dspc_init(void)
{
    static const char *const sa[] = { "bbca", "saa5050", NULL };
    static const char *const sb[] = { "bbcb", "saa5050", NULL };
    static const char *const sp[] = { "bbcbp128", "bbcbp", "saa5050", NULL };
    static const uint32_t kOs12[] = { 0x3c14fc70 }, kBasic2[] = { 0x79434781 }, kDfs[] = { 0x3ce609cf },
                          kBpos[] = { 0x9f356396 }, kDdfs[] = { 0x7891f9b7 }, kSaa[] = { 0x201490f3 };
    const char *const *sets = DSPC_MODEL == 0 ? sa : DSPC_MODEL == 1 ? sb : sp;
    uint8_t *os = NULL, *basic = NULL, *dfs = NULL, *saa = NULL;
    size_t os_size = 0x4000, dfs_size = 0;
    if (DSPC_MODEL == 2) {
        os = dspc_rom_find(sets, "bpos2.ic71|bpos2.rom", kBpos, 1, 0x8000);
        os_size = 0x8000;
        if (os) {
            uint32_t len = 0;
            dfs = romfs_get(sets, "ddfs223.rom", kDdfs[0], 0x4000, &len);
            if (!dfs) dfs = romfs_get(sets, "ddfs223.rom", 0, 0x4000, &len);
            dfs_size = 0x4000;
        }
    } else {
        os = dspc_rom_find(sets, "os12.rom|os1.2.rom", kOs12, 1, 0x4000);
        basic = os ? dspc_rom_find(sets, "basic2.rom|basic.rom", kBasic2, 1, 0x4000) : NULL;
        if (os && basic && DSPC_MODEL == 1) {
            uint32_t len = 0;
            dfs = romfs_get(sets, "dfs090.rom", kDfs[0], 0x2000, &len);
            if (!dfs) dfs = romfs_get(sets, "dfs090.rom", 0, 0x2000, &len);
            dfs_size = 0x2000;
        }
    }
    if (os) {
        uint32_t len = 0;
        saa = romfs_get(sets, "saa5050", kSaa[0], 960, &len);
        if (!saa) saa = romfs_get(sets, "saa5050", 0, 960, &len);
    }
    const bool ok = os && (DSPC_MODEL == 2 || basic) &&
                    bbc_init(DSPC_MODEL == 0 ? BBC_A : DSPC_MODEL == 1 ? BBC_B : BBC_BPLUS, os, os_size, basic, dfs,
                             dfs_size, saa);
    free(os);
    free(basic);
    free(dfs);
    free(saa);
    romfs_release();
    return ok;
}

void dspc_reset(void) { bbc_reset(false); }

void dspc_set_inputs(const dspc_inputs *in)
{
    bool down[BK_COUNT] = { false };
    for (size_t i = 0; i < sizeof kKeys / sizeof kKeys[0]; i++)
        if (in->keys[kKeys[i].dk]) down[kKeys[i].key] = true;
    for (int k = 0; k < BK_COUNT; k++) bbc_key(k, down[k]);
    uint8_t j = 0;
    if (in->p1.up) j |= BBC_JOY_UP;
    if (in->p1.down) j |= BBC_JOY_DOWN;
    if (in->p1.left) j |= BBC_JOY_LEFT;
    if (in->p1.right) j |= BBC_JOY_RIGHT;
    if (in->p1.b1 || in->p1.b2) j |= BBC_JOY_FIRE;
    bbc_joy(j);
}

int dspc_run_frame(const int16_t **audio) { return bbc_run_frame(audio); }

const uint32_t *dspc_frame(void)
{
    if (!frame && !(frame = (uint32_t *)malloc(sizeof(uint32_t) * BBC_W * BBC_H))) return NULL;
    for (int y = 0; y < BBC_H; y++) bbc_render_row(y, frame + y * BBC_W);
    return frame;
}

const char *dspc_load(const char *name, const uint8_t *data, size_t size) { return bbc_load(name, data, size); }
