// renegade.c - Renegade (Technos Japan / Taito America, 1986) for the common
// arcade frontends (arc.h): C port of dsp-cpp's drivers/arcade/renegade (from
// dsp-emulator's renegade_hw.pas). A 6502 at 1.5 MHz, a 6809 with a YM3526
// and an MSM5205 playing the ADPCM samples (MAME's hookup), and a 68705 protection MCU. A
// 1024-wide scrolling background of 16x16 tiles, 8x8 text and 16x16 / 16x32
// sprites, all 3 bits per pixel.
#include <stdlib.h>
#include <string.h>
#include "../common/arc.h"
#include "../../../cpu/m6502/m65xx.h"
#include "../../../cpu/m6809dsp/m6809dsp.h"
#include "../../../machine/taito68705dsp.h"
#include "../../../sound/ym3812dsp.h"
#include "../../../sound/msm5205dsp.h"

#define MAIN_CLOCK 1500000
#define SOUND_CLOCK 1500000
#define MCU_CLOCK 3000000
#define YM_CLOCK 3000000
#define MSM_CLOCK (12000000 / 32)       // the MSM5205, prescaler 48
#define SCANLINES 272
#define FPS 57.444853
#define RATE 44100
#define W 256
#define H 238

static const char *const kSets[] = { "renegade", NULL };
static const arc_rom kMain[] = {{"na-5.ic52", 0x8000, 0x0000, 0xde7e7df4}, {"nb-5.ic51", 0x8000, 0x8000, 0xba683ddf}};
static const arc_rom kChars[] = {{"nc-5.bin", 0x8000, 0, 0x9adfaa5d}};
static const arc_rom kSound[] = {{"n0-5.ic13", 0x8000, 0x8000, 0x3587de3b}};
static const arc_rom kMcu[] = {{"nz-5.ic97", 0x800, 0, 0x32e47560}};
static const arc_rom kTiles[] = {
    {"n1-5.ic1", 0x8000, 0x00000, 0x4a9f47f3}, {"n6-5.ic28", 0x8000, 0x08000, 0xd62a0aa8},
    {"n7-5.ic27", 0x8000, 0x10000, 0x7ca5a532}, {"n2-5.ic14", 0x8000, 0x18000, 0x8d2e7982},
    {"n8-5.ic26", 0x8000, 0x20000, 0x0dba31d3}, {"n9-5.ic25", 0x8000, 0x28000, 0x5b621b6a}};
static const arc_rom kSprites[] = {
    {"nh-5.bin", 0x8000, 0x00000, 0xdcd7857c}, {"nd-5.bin", 0x8000, 0x08000, 0x2de1717c},
    {"nj-5.bin", 0x8000, 0x10000, 0x0f96a18e}, {"nn-5.bin", 0x8000, 0x18000, 0x1bf15787},
    {"ne-5.bin", 0x8000, 0x20000, 0x924c7388}, {"nk-5.bin", 0x8000, 0x28000, 0x69499a94},
    {"ni-5.bin", 0x8000, 0x30000, 0x6f597ed2}, {"nf-5.bin", 0x8000, 0x38000, 0x0efc8d45},
    {"nl-5.bin", 0x8000, 0x40000, 0x14778336}, {"no-5.bin", 0x8000, 0x48000, 0x147dd23b},
    {"ng-5.bin", 0x8000, 0x50000, 0xa8ee3720}, {"nm-5.bin", 0x8000, 0x58000, 0xc100258e}};
static const arc_rom kAdpcm[] = {
    {"n3-5.ic33", 0x8000, 0x0000, 0x78fd6190}, {"n4-5.ic32", 0x8000, 0x8000, 0x6557564c},
    {"n5-5.ic31", 0x8000, 0x10000, 0x7ee43a3c}};

const arc_info arc_game = { "renegade", "Renegade", "Technos Japan", 1986, W, H, FPS, RATE, kSets,
                            { "ATTACK L", "JUMP", "ATTACK R", NULL }, ARC_JOY_8WAY };

static const int kCharX[8] = {1, 0, 65, 64, 129, 128, 193, 192};
static const int kY8[8] = {0, 8, 16, 24, 32, 40, 48, 56};
static const int kX16[16] = {3, 2, 1, 0, 131, 130, 129, 128, 259, 258, 257, 256, 387, 386, 385, 384};
static const int kY16[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120};

// the machine on the heap
static struct state {
    m65xx main;
    m6809d sound;
    t68705d mcu;
    ym3812d ym;
    msm5205d msm;
    uint32_t adpcm_pos, adpcm_end;      // in nibbles
    bool adpcm_playing;
    // blobs (the CYD: in the flash): the main's image (0000-7fff its banks,
    // 8000-ffff the program), the sound's (8000-ffff), the ADPCM, the graphics
    const uint8_t *rom, *sound_rom, *chars, *tiles, *sprites, *adpcm;
    uint8_t ram[0x3000], sound_ram[0x1000], pal_ram[0x200];
    uint16_t palette[256];
    // what the frame is drawn from, as at line 257 (dsp-cpp draws it then): the
    // picture is made from it a band of rows at a time as shown (no layers)
    struct { uint8_t vram[0x1800]; uint16_t palette[256], scroll; } shown;
    arc_lazy lazy;
    uint8_t in0, in1, dswa, dswb, bank, sound_latch;
    uint16_t scroll_x;
    int scroll_comp;
    int64_t audio_acc, msm_acc;
    int16_t audio[1024];
    int naudio;
} *R_;
#define R (*R_)

// each VCLK the next nibble of the sample, the high one first; at its end
// the MSM held in reset and an NMI to the sound CPU (MAME's renegade)
static void adpcm_vclk(void *u)
{
    (void)u;
    if (!R.adpcm_playing) return;
    if (R.adpcm_pos >= R.adpcm_end) {
        msm5205d_set_reset(&R.msm, true);
        R.adpcm_playing = false;
        m6809d_set_nmi(&R.sound, M6809D_PULSE);
    } else {
        const uint8_t d = R.adpcm[(R.adpcm_pos / 2) % 0x18000];
        msm5205d_data_w(&R.msm, (R.adpcm_pos & 1) ? d & 0x0f : d >> 4);
        R.adpcm_pos++;
    }
}

static void update_palette(int i)
{
    const uint8_t lo = R.pal_ram[i], hi = R.pal_ram[i + 0x100];
    R.palette[i] = arc_rgb565((uint32_t)((lo & 15) * 0x11) << 16 | (uint32_t)((lo >> 4) * 0x11) << 8 | (uint32_t)((hi & 15) * 0x11));
}

static uint8_t main_read(void *u, uint16_t a)
{
    (void)u;
    if (a <= 0x1fff || (a >= 0x2800 && a <= 0x2fff)) return R.ram[a];
    if (a >= 0x8000) return R.rom[a];
    if (a <= 0x27ff) return R.ram[0x2000 + (a & 0x1ff)];
    if (a >= 0x3000 && a <= 0x31ff) return R.pal_ram[a & 0x1ff];
    switch (a) {
    case 0x3800: return R.in0;
    case 0x3801: return R.in1;
    case 0x3802: return (uint8_t)(R.dswb | ((!R.mcu.main_sent) << 4) | ((!R.mcu.mcu_sent) << 5));
    case 0x3803: return R.dswa;
    case 0x3804: return t68705d_read(&R.mcu);
    case 0x3805:                        // pulses the MCU's reset
        t68705d_set_reset(&R.mcu, true);
        t68705d_set_reset(&R.mcu, false);
        return 0;
    default: break;
    }
    if (a >= 0x4000 && a <= 0x7fff) return R.rom[(R.bank & 1) * 0x4000 + (a & 0x3fff)];
    return 0xff;
}

static void main_write(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (a <= 0x1fff || (a >= 0x2800 && a <= 0x2fff)) R.ram[a] = v;
    else if (a <= 0x27ff) R.ram[0x2000 + (a & 0x1ff)] = v;
    else if (a >= 0x3000 && a <= 0x31ff) {
        R.pal_ram[a & 0x1ff] = v;
        update_palette(a & 0xff);
    } else switch (a) {
        case 0x3800: R.scroll_x = (uint16_t)((R.scroll_x & 0xff00) | v); break;
        case 0x3801: R.scroll_x = (uint16_t)((R.scroll_x & 0x00ff) | (v << 8)); break;
        case 0x3802:
            R.sound_latch = v;
            m6809d_set_irq(&R.sound, M6809D_ASSERT);
            break;
        case 0x3803: R.scroll_comp = (v & 1) ? 256 : 0; break;
        case 0x3804: t68705d_write(&R.mcu, v); break;
        case 0x3805: R.bank = v & 1; break;
        case 0x3806: m65xx_set_nmi(&R.main, M65_CLEAR); break;
        case 0x3807: m65xx_set_irq(&R.main, M65_CLEAR); break;
        default: break;
        }
}

static uint8_t sound_read(void *u, uint16_t a)
{
    (void)u;
    if (a <= 0x0fff) return R.sound_ram[a];
    if (a >= 0x8000) return R.sound_rom[a];
    if (a == 0x1000) {
        m6809d_set_irq(&R.sound, M6809D_CLEAR);
        return R.sound_latch;
    }
    if (a == 0x2800) return ym3812d_status(&R.ym);
    return 0xff;
}

static void sound_write(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (a <= 0x0fff) R.sound_ram[a] = v;
    else if (a == 0x1800) {                                // start
        msm5205d_set_reset(&R.msm, false);
        R.adpcm_playing = true;
    } else if (a == 0x2000) {
        uint32_t pos;
        switch (v & 0x1c) {
        case 0x0c: pos = 2 * 0x8000; break;              // ic31
        case 0x14: pos = 1 * 0x8000; break;              // ic32
        case 0x18: pos = 0; break;                       // ic33
        default: R.adpcm_pos = R.adpcm_end = 0; return;
        }
        pos |= (uint32_t)(v & 3) * 0x2000;
        R.adpcm_pos = pos * 2;
        R.adpcm_end = (pos + 0x2000) * 2;
    } else if (a == 0x2800) ym3812d_control(&R.ym, v);
    else if (a == 0x2801) ym3812d_write(&R.ym, v);
    else if (a == 0x3000) {                              // stop
        msm5205d_set_reset(&R.msm, true);
        R.adpcm_playing = false;
    }
}

static void ym_irq(void *u, bool on) { (void)u; m6809d_set_firq(&R.sound, on ? M6809D_ASSERT : M6809D_CLEAR); }

static void sound_cycles(int c)
{
    R.msm_acc += (int64_t)c * msm5205d_sample_frequency(&R.msm);
    while (R.msm_acc >= SOUND_CLOCK) {
        R.msm_acc -= SOUND_CLOCK;
        msm5205d_vclk(&R.msm);
    }
    R.audio_acc += (int64_t)c * RATE;
    while (R.audio_acc >= SOUND_CLOCK) {
        R.audio_acc -= SOUND_CLOCK;
        const int32_t s = ym3812d_update(&R.ym) + msm5205d_output(&R.msm);
        if (R.naudio < 1024) R.audio[R.naudio++] = arc_clamp16(s);
    }
}

// the layers' pixels: 0x100 | the colour index, 0 transparent (dsp-cpp's 1024x256 and 256x256 layers)
#define VR(a) R.shown.vram[(a) - 0x1800]
static inline uint16_t bg_px(int bx, int by)
{
    const int f = (by >> 4) * 64 + (bx >> 4);
    const uint8_t attr = VR(0x2c00 + f);
    const uint8_t p = R.tiles[(size_t)(VR(0x2800 + f) + ((attr & 7) << 8)) * 256 + (by & 15) * 16 + (bx & 15)];
    return p ? (uint16_t)(0x100 | ((((attr >> 5) << 3) + 192 + p) & 0xff)) : 0;
}

static inline uint16_t fg_px(int x, int y)
{
    const int f = (y >> 3) * 32 + (x >> 3);
    const uint8_t attr = VR(0x1c00 + f);
    const uint8_t p = R.chars[(size_t)(VR(0x1800 + f) + ((attr & 3) << 8)) * 64 + (y & 7) * 8 + (x & 7)];
    return p ? (uint16_t)(0x100 | ((((attr >> 6) << 3) + p) & 0xff)) : 0;
}

// the sprite layer's rows [s0, s1) of 256x256, into spr
static int s0, s1;
static uint16_t *spr;

static void blit(int dx, int dy, const uint8_t *src, int size, int base, bool fx)
{
    for (int y = 0; y < size; y++) {
        const int py = dy + y;
        if (py < 0 || py >= 256 || py < s0 || py >= s1) continue;
        for (int x = 0; x < size; x++) {
            const uint8_t p = src[y * size + (fx ? size - 1 - x : x)];
            const int px = dx + x;
            if (p && px >= 0 && px < 256) spr[(py - s0) * 256 + px] = (uint16_t)(0x100 | ((base + p) & 0xff));
        }
    }
}

// the picture's rows [y0, y1) (the layers' 9..)
static void band_render(int y0, int y1, uint16_t *rows)
{
    static uint16_t *buf;
    if (!buf && !(buf = (uint16_t *)malloc((size_t)R.lazy.rows * 256 * 2))) return;
    spr = buf, s0 = y0 + 9, s1 = y1 + 9;
    memset(spr, 0, (size_t)(y1 - y0) * 256 * 2);
    for (int f = 0; f < 0x80; f++) {
        const int y = 224 - VR(0x2000 + f * 4);
        if (y < 16) continue;
        const uint8_t attr = VR(0x2001 + f * 4);
        const int x = VR(0x2003 + f * 4);
        int code = VR(0x2002 + f * 4) + ((attr & 0x0f) << 8);
        const int color = ((attr & 0x30) >> 1) + 128;
        const bool fx = (attr & 0x40) != 0;
        if (attr & 0x80) {
            code &= ~1;
            blit(x, y + 16, R.sprites + (size_t)(code | 1) * 256, 16, color, fx);
            blit(x, y, R.sprites + (size_t)code * 256, 16, color, fx);
        } else blit(x, y + 16, R.sprites + (size_t)code * 256, 16, color, fx);
    }
    const int scroll = R.shown.scroll;
    for (int y = y0; y < y1; y++) {
        const int sy = y + 9;
        uint16_t *d = rows + (y - y0) * W;
        for (int x = 0; x < W; x++) {
            uint16_t p = bg_px((x + scroll) & 0x3ff, sy);
            const uint16_t f = fg_px(x, sy), sp = spr[(sy - s0) * 256 + x];
            if (f) p = f;
            if (sp) p = sp;
            d[x] = p ? R.shown.palette[p & 0xff] : 0;
        }
    }
}

static const uint16_t *frame_row(int y) { return arc_lazy_row(&R.lazy, y); }

static void update_video(void)
{
    memcpy(R.shown.vram, R.ram + 0x1800, sizeof R.shown.vram);
    memcpy(R.shown.palette, R.palette, sizeof R.shown.palette);
    R.shown.scroll = (uint16_t)((R.scroll_x - R.scroll_comp) & 0x3ff);
    arc_lazy_frame(&R.lazy);
}

// the tiles and sprites: per 0x18000 bytes, four batches of 0x100 with
// different plane layouts (renegade_hw.pas)
static const uint8_t *decode16(const char *name, const uint8_t *rom, int halves, uint32_t key)
{
    static const int planes[4][3] = {{4, 0x8000 * 8, 0x8000 * 8 + 4}, {0, 0xc000 * 8, 0xc000 * 8 + 4},
                                     {0x4000 * 8 + 4, 0x10000 * 8, 0x10000 * 8 + 4}, {0x4000 * 8, 0x14000 * 8, 0x14000 * 8 + 4}};
    if (!rom) return NULL;
    arc_blob b;
    if (arc_blob_begin(&b, name, (uint32_t)halves * 0x400 * 256, key))
        for (int f = 0; f < halves; f++)
            for (int k = 0; k < 4; k++) {
                arc_layout l = { 16, 16, 0x100, 3, 512, false, false, false, {planes[k][0], planes[k][1], planes[k][2]}, kX16, kY16 };
                arc_blob_gfx(&b, &l, rom + f * 0x18000, 0x18000, f * 0x400 + k * 0x100);
            }
    return arc_blob_done(&b, name);
}

bool arc_init(void)
{
    if (!(R_ = (struct state *)calloc(1, sizeof(struct state)))) return false;
    if (!(R.rom = ARC_ROM_BLOB("main", kMain, 0x10000)) || !(R.sound_rom = ARC_ROM_BLOB("sound", kSound, 0x10000)) ||
        !(R.adpcm = ARC_ROM_BLOB("adpcm", kAdpcm, 0x18000)))
        return false;
    t68705d_init(&R.mcu, T68705_STANDARD);
    if (!ARC_LOAD(kMcu, R.mcu.mem, 0x800)) return false;
    arc_layout cl = { 8, 8, 0x400, 3, 256, false, false, false, {2, 4, 6}, kCharX, kY8 };
    if (!(R.chars = ARC_GFX_ROMS("chars", kChars, 0x8000, &cl, 1))) return false;
    const uint8_t *raw = ARC_ROM_BLOB("tiles.raw", kTiles, 0x30000);
    R.tiles = decode16("tiles", raw, 2, ARC_ROM_KEY(kTiles, 2));
    if (raw) arc_blob_free(raw);
    raw = R.tiles ? ARC_ROM_BLOB("sprites.raw", kSprites, 0x60000) : NULL;
    R.sprites = decode16("sprites", raw, 4, ARC_ROM_KEY(kSprites, 3));
    if (raw) arc_blob_free(raw);
    if (!R.sprites || !arc_lazy_init(&R.lazy, W, H, ARC_SMALL ? 16 : H, band_render)) return false;
    arc_frame_row_hook = frame_row;
    msm5205d_init(&R.msm, MSM_CLOCK, 48, 4);
    R.msm.vclk_handler = adpcm_vclk;
    R.main.read = main_read;
    R.main.write = main_write;
    R.sound.read = sound_read;
    R.sound.write = sound_write;
    ym3812d_init(&R.ym, YM_CLOCK, true, 1.0f);
    R.ym.irq = ym_irq;
    R.dswa = 0xbf;
    R.dswb = 0x8f;
    arc_reset();
    return true;
}

void arc_reset(void)
{
    m65xx_reset(&R.main);
    m6809d_reset(&R.sound);
    t68705d_reset(&R.mcu);
    ym3812d_reset(&R.ym);
    msm5205d_reset(&R.msm);
    R.adpcm_pos = R.adpcm_end = 0;
    R.adpcm_playing = false;
    R.msm_acc = 0;
    R.in0 = R.in1 = 0xff;
    R.bank = R.sound_latch = 0;
    R.scroll_x = 0;
    R.scroll_comp = 256;
    R.audio_acc = 0;
    memset(R.pal_ram, 0, sizeof R.pal_ram);
    for (int i = 0; i < 256; i++) R.palette[i] = 0;
}

int arc_run_frame(const int16_t **audio)
{
    int slice = (int)(MAIN_CLOCK / FPS) / SCANLINES, sslice = (int)(SOUND_CLOCK / FPS) / SCANLINES;
    int mslice = (int)(MCU_CLOCK / FPS) / SCANLINES;
    if (slice < 1) slice = 1;
    if (sslice < 1) sslice = 1;
    if (mslice < 1) mslice = 1;
    R.naudio = 0;
    for (int line = 0; line < SCANLINES; line++) {
        switch (line) {
        case 16: case 40: case 56: case 72: case 88: case 104: case 120: case 136:
        case 152: case 168: case 184: case 200: case 216: case 232: case 248: case 264:
            m65xx_set_irq(&R.main, M65_ASSERT);
            break;
        case 19: R.dswb &= (uint8_t)~0x40; break;
        case 257:
            update_video();
            R.dswb |= 0x40;
            break;
        case 265: m65xx_set_nmi(&R.main, M65_ASSERT); break;
        default: break;
        }
        m65xx_run(&R.main, slice);
        m6809d_run(&R.sound, sslice);
        sound_cycles(sslice);
        t68705d_run(&R.mcu, mslice);
    }
    if (audio) *audio = R.audio;
    return R.naudio;
}

const uint16_t *arc_frame(void) { return NULL; }       // (frame_row)

void arc_input(const arc_in *in)
{
    const unsigned p1 = in->p[0], p2 = in->p[1];
    uint8_t a = 0xff, b = 0xff;
    if (p1 & AP_RIGHT) a &= ~0x01;
    if (p1 & AP_LEFT) a &= ~0x02;
    if (p1 & AP_UP) a &= ~0x04;
    if (p1 & AP_DOWN) a &= ~0x08;
    if (p1 & AP_B1) a &= ~0x10;
    if (p1 & AP_B2) a &= ~0x20;
    if (p1 & AP_START) a &= ~0x40;
    if (p2 & AP_START) a &= ~0x80;
    if (p2 & AP_RIGHT) b &= ~0x01;
    if (p2 & AP_LEFT) b &= ~0x02;
    if (p2 & AP_UP) b &= ~0x04;
    if (p2 & AP_DOWN) b &= ~0x08;
    if (p2 & AP_B1) b &= ~0x10;
    if (p2 & AP_B2) b &= ~0x20;
    if (in->coin1) b &= ~0x40;
    if (in->coin2) b &= ~0x80;
    R.in0 = a;
    R.in1 = b;
    // the third buttons on DSW B bits 2 / 3 (active low)
    if (p1 & AP_B3) R.dswb &= ~0x04; else R.dswb |= 0x04;
    if (p2 & AP_B3) R.dswb &= ~0x08; else R.dswb |= 0x08;
}

void arc_dip(int bank, uint8_t v)
{
    if (bank == 0) R.dswa = v;
    if (bank == 1) R.dswb = (uint8_t)((R.dswb & 0x40) | (v & ~0x40));   // keeps the vblank bit
}
