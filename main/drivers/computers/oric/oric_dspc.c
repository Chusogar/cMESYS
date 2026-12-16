// oric_dspc.c - the Oric-1 / Atmos (DSPC_MODEL 0 / 1) on the dspc interface
// (common/dspc.h: the desktop, web and Windows frontend dspc_sdl.c). The ROMs
// from storage: MAME's oric1 / orica sets and oric_microdisc.
//
// The PC keyboard is the Oric's (its layout: [ ] \ ' = - ; / as they are;
// Ctrl CTRL, Tab or Alt FUNCT, Backspace / Delete DEL); a gamepad is the
// cursor keys and SPACE.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "oric_core.h"
#include "../common/dspc.h"
#include "../common/dspc_rom.h"

#ifndef DSPC_MODEL
#define DSPC_MODEL 1
#endif

static const char *const kExts[] = ORIC_MEDIA_EXTS;
const dspc_info dspc_machine = {
    DSPC_MODEL ? "orica" : "oric1", DSPC_MODEL ? "Oric Atmos" : "Oric-1", ORIC_W, ORIC_H, 2, ORIC_FPS,
    ORIC_AUDIO_RATE, ORIC_MEDIA_LABEL, kExts, "*.tap *.TAP *.dsk *.DSK *.zip *.ZIP", ".tap,.dsk,.zip" };

static uint32_t *frame;

static const struct { int dk; int key; } kKeys[] = {
    { DK_A, OK_A }, { DK_B, OK_B }, { DK_C, OK_C }, { DK_D, OK_D }, { DK_E, OK_E }, { DK_F, OK_F }, { DK_G, OK_G },
    { DK_H, OK_H }, { DK_I, OK_I }, { DK_J, OK_J }, { DK_K, OK_K }, { DK_L, OK_L }, { DK_M, OK_M }, { DK_N, OK_N },
    { DK_O, OK_O }, { DK_P, OK_P }, { DK_Q, OK_Q }, { DK_R, OK_R }, { DK_S, OK_S }, { DK_T, OK_T }, { DK_U, OK_U },
    { DK_V, OK_V }, { DK_W, OK_W }, { DK_X, OK_X }, { DK_Y, OK_Y }, { DK_Z, OK_Z },
    { DK_0, OK_0 }, { DK_1, OK_1 }, { DK_2, OK_2 }, { DK_3, OK_3 }, { DK_4, OK_4 }, { DK_5, OK_5 }, { DK_6, OK_6 },
    { DK_7, OK_7 }, { DK_8, OK_8 }, { DK_9, OK_9 },
    { DK_ENTER, OK_RETURN }, { DK_SPACE, OK_SPACE }, { DK_LSHIFT, OK_LSHIFT }, { DK_RSHIFT, OK_RSHIFT },
    { DK_LCTRL, OK_CTRL }, { DK_RCTRL, OK_CTRL }, { DK_BACKSPACE, OK_DEL }, { DK_DELETE, OK_DEL },
    { DK_UP, OK_UP }, { DK_DOWN, OK_DOWN }, { DK_LEFT, OK_LEFT }, { DK_RIGHT, OK_RIGHT },
    { DK_COMMA, OK_COMMA }, { DK_PERIOD, OK_PERIOD }, { DK_SEMICOLON, OK_SEMICOLON }, { DK_QUOTE, OK_QUOTE },
    { DK_SLASH, OK_SLASH }, { DK_MINUS, OK_MINUS }, { DK_EQUALS, OK_EQUALS }, { DK_BACKSLASH, OK_BACKSLASH },
    { DK_AT, OK_LBRACKET }, { DK_PLUS, OK_RBRACKET }, { DK_ESCAPE, OK_ESC }, { DK_TAB, OK_FUNCT },
    { DK_CBM, OK_FUNCT }, { DK_RALT, OK_FUNCT },
};

bool dspc_init(void)
{
    static const char *const atmos[] = { "orica", NULL };
    static const char *const oric1[] = { "oric1", NULL };
    static const char *const md[] = { "oric_microdisc", "orica", NULL };
    static const uint32_t kAtmos[] = { 0xc3a92bef }, kOric1[] = { 0xf18710b4 }, kMd[] = { 0xa9664a9c };
    uint8_t *basic = DSPC_MODEL ? dspc_rom_find(atmos, "basic11b.rom|basic11.rom", kAtmos, 1, 0x4000)
                                : dspc_rom_find(oric1, "basic10.rom|basic10uk.rom", kOric1, 1, 0x4000);
    if (!basic) return false;
    uint8_t *mdrom = NULL;
    if (DSPC_MODEL) {
        uint32_t len = 0;
        mdrom = romfs_get(md, "microdis.rom", kMd[0], 0x2000, &len);
        if (!mdrom) mdrom = romfs_get(md, "microdis.rom", 0, 0x2000, &len);
    }
    const bool ok = oric_init(DSPC_MODEL ? ORIC_ATMOS : ORIC_ORIC1, basic, mdrom);
    free(basic);
    free(mdrom);
    romfs_release();
    return ok;
}

void dspc_reset(void) { oric_reset(); }

void dspc_set_inputs(const dspc_inputs *in)
{
    bool down[OK_COUNT] = { false };
    for (size_t i = 0; i < sizeof kKeys / sizeof kKeys[0]; i++)
        if (in->keys[kKeys[i].dk]) down[kKeys[i].key] = true;
    if (in->p1.up) down[OK_UP] = true;
    if (in->p1.down) down[OK_DOWN] = true;
    if (in->p1.left) down[OK_LEFT] = true;
    if (in->p1.right) down[OK_RIGHT] = true;
    if (in->p1.b1 || in->p1.b2) down[OK_SPACE] = true;
    if (in->p1.start) down[OK_RETURN] = true;
    for (int k = 0; k < OK_COUNT; k++) oric_key(k, down[k]);
}

int dspc_run_frame(const int16_t **audio) { return oric_run_frame(audio); }

const uint32_t *dspc_frame(void)
{
    if (!frame && !(frame = (uint32_t *)malloc(sizeof(uint32_t) * ORIC_W * ORIC_H))) return NULL;
    for (int y = 0; y < ORIC_H; y++) oric_render_row(y, frame + y * ORIC_W);
    return frame;
}

const char *dspc_load(const char *name, const uint8_t *data, size_t size) { return oric_load(name, data, size); }
