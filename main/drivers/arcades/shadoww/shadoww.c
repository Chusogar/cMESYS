// shadoww.c - Shadow Warriors (Tecmo, 1988) for the common arcade frontends
// (arc.h): C port of dsp-cpp's drivers/arcade/shadow_warriors_hw (from
// dsp-emulator's shadow_warriors_hw.pas). A 68000 at 9.2 MHz (Musashi here),
// a Z80 with two YM2203 and an OKI M6295, two scrolling 1024x512 layers of
// 16x16 tiles, 8x8 text and 8x8-built sprites in four priorities, some of
// them blended half and half with what is under them. The graphics are read
// straight from their ROMs, and the picture is built in place (no layers).
#include <stdlib.h>
#include <string.h>
#include "../common/arc.h"
#include "../../../cpu/m68kdsp/m68kdsp.h"
#include "../../../cpu/z80dsp/z80dsp.h"
#include "../../../sound/ym2203dsp.h"
#include "../../../sound/okim6295dsp.h"

static m68kd cpu;

#define MAIN_CLOCK (18432000 / 2)
#define SOUND_CLOCK 4000000
#define OKI_CLOCK 1000000
#define SCANLINES 256
#define FPS 59.169998
#define RATE 44100
#define W 256
#define H 224

static const char *const kSets[] = { "shadoww", NULL };
static const arc_rom kHigh[] = {{"shadowa_1.3s", 0x20000, 0, 0x8290d567}};
static const arc_rom kLow[] = {{"shadowa_2.4s", 0x20000, 0, 0xf3f08921}};
static const arc_rom kSound[] = {{"gaiden_3.4b", 0x10000, 0, 0x75fd3e6a}};
static const arc_rom kOki[] = {{"4.4a", 0x20000, 0, 0xb0e0faf9}};
static const arc_rom kChars[] = {{"gaiden_5.7a", 0x10000, 0, 0x8d4035f7}};
static const arc_rom kBg[] = {
    {"14.3a", 0x20000, 0x00000, 0x1ecfddaa}, {"15.3b", 0x20000, 0x20000, 0x1291a696},
    {"16.1a", 0x20000, 0x40000, 0x140b47ca}, {"17.1b", 0x20000, 0x60000, 0x7638cccb}};
static const arc_rom kFg[] = {
    {"18.6a", 0x20000, 0x00000, 0x3fadafd6}, {"19.6b", 0x20000, 0x20000, 0xddae9d5b},
    {"20.4b", 0x20000, 0x40000, 0x08cf7a93}, {"21.4b", 0x20000, 0x60000, 0x1ac892f5}};
// the sprites: byte pairs of 16-bit words (the even file the high byte)
static const arc_rom kSprHigh[] = {
    {"6.3m", 0x20000, 0x00000, 0xe7ccdf9f}, {"8.3n", 0x20000, 0x20000, 0x7ef7f880},
    {"10.3r", 0x20000, 0x40000, 0xa6451dec}, {"12.3s", 0x20000, 0x60000, 0x94a836d8}};
static const arc_rom kSprLow[] = {
    {"7.1m", 0x20000, 0x00000, 0x016bec95}, {"9.1n", 0x20000, 0x20000, 0x6e9b7fd3},
    {"11.1r", 0x20000, 0x40000, 0x7fbfdf5e}, {"13.1s", 0x20000, 0x60000, 0xe9caea3b}};

const arc_info arc_game = { "shadoww", "Shadow Warriors", "Tecmo", 1988, W, H, FPS, RATE, kSets,
                            { "ATTACK", "JUMP", NULL, NULL }, ARC_JOY_8WAY };

static const int kPX[16] = {0, 4, 8, 12, 16, 20, 24, 28, 256, 260, 264, 268, 272, 276, 280, 284};
static const int kPY[16] = {0, 32, 64, 96, 128, 160, 192, 224, 512, 544, 576, 608, 640, 672, 704, 736};
static const arc_layout k8 = { 8, 8, 0x800, 4, 256, false, false, false, {0, 1, 2, 3}, kPX, kPY };
static const arc_layout kSpr8 = { 8, 8, 0x8000, 4, 256, false, false, false, {0, 1, 2, 3}, kPX, kPY };
static const arc_layout k16 = { 16, 16, 0x1000, 4, 1024, false, false, false, {0, 1, 2, 3}, kPX, kPY };

// the machine on the heap
static struct state {
    zd_z80 sound;
    ym2203d ym0, ym1;
    okim6295d oki;
    const uint8_t *rom, *oki_rom, *chars, *bg, *fg, *sprites;   // blobs, the graphics raw
    uint16_t ram[0x2000], vram1[0x800], vram2[0x1000], vram3[0x1000], sprite_ram[0x1000], pal_ram[0x1000];
    uint16_t palette[0x1000];
    uint8_t sound_ram[0x800];
    const uint8_t *sound_rom;           // (a blob: its last 4 KB hidden)
    arc_lazy lazy;
    struct {                            // what the picture reads, as of line 240
        uint16_t vram1[0x800], vram2[0x1000], vram3[0x1000], sprite_ram[0x1000], palette[0x1000];
        uint16_t sx_txt, sy_txt, sx_bg, sy_bg, sx_fg, sy_fg;
        uint8_t sy_txt_off, sy_bg_off, sy_fg_off;
        bool flip;
    } shown;
    uint16_t sx_txt, sy_txt, sx_bg, sy_bg, sx_fg, sy_fg;
    uint8_t sy_txt_off, sy_bg_off, sy_fg_off, soundlatch, in0;
    uint16_t in1, dsw;
    bool flip;
    int64_t audio_acc, oki_acc;
    int32_t last_oki;
    int16_t audio[1024];
    int naudio;
} *S_;
#define S (*S_)

// IRQ 5 held for a single acknowledge (dsp-cpp's HOLD)

static uint16_t read16(uint32_t a)
{
    a &= 0xffffff;
    if (a <= 0x3ffff) return (uint16_t)(S.rom[a & ~1u] << 8 | S.rom[a | 1]);
    if (a >= 0x60000 && a <= 0x63fff) return S.ram[(a & 0x3fff) >> 1];
    if (a >= 0x70000 && a <= 0x70fff) return S.vram1[(a & 0xfff) >> 1];
    if (a >= 0x72000 && a <= 0x73fff) return S.vram2[(a & 0x1fff) >> 1];
    if (a >= 0x74000 && a <= 0x75fff) return S.vram3[(a & 0x1fff) >> 1];
    if (a >= 0x76000 && a <= 0x77fff) return S.sprite_ram[(a & 0x1fff) >> 1];
    if (a >= 0x78000 && a <= 0x79fff) return S.pal_ram[(a & 0x1fff) >> 1];
    switch (a & ~1u) {
    case 0x7a000: return S.in0;
    case 0x7a002: return S.in1;
    case 0x7a004: return S.dsw;
    default: return 0;
    }
}

static void write16(uint32_t a, uint16_t v)
{
    a &= 0xffffff;
    if (a <= 0x3ffff) return;
    if (a >= 0x60000 && a <= 0x63fff) { S.ram[(a & 0x3fff) >> 1] = v; return; }
    if (a >= 0x70000 && a <= 0x70fff) { S.vram1[(a & 0xfff) >> 1] = v; return; }
    if (a >= 0x72000 && a <= 0x73fff) { S.vram2[(a & 0x1fff) >> 1] = v; return; }
    if (a >= 0x74000 && a <= 0x75fff) { S.vram3[(a & 0x1fff) >> 1] = v; return; }
    if (a >= 0x76000 && a <= 0x77fff) { S.sprite_ram[(a & 0x1fff) >> 1] = v; return; }
    if (a >= 0x78000 && a <= 0x79fff) {
        const int i = (a & 0x1fff) >> 1;
        S.pal_ram[i] = v;               // xBGR 444
        S.palette[i] = arc_rgb565((uint32_t)((v & 15) * 0x11) << 16 | (uint32_t)((v >> 4 & 15) * 0x11) << 8 |
                                  (uint32_t)((v >> 8 & 15) * 0x11));
        return;
    }
    switch (a & ~1u) {
    case 0x7a104: S.sy_txt = v; break;
    case 0x7a108: S.sy_txt_off = (uint8_t)v; break;
    case 0x7a10c: S.sx_txt = v; break;
    case 0x7a204: S.sy_fg = v; break;
    case 0x7a208: S.sy_fg_off = (uint8_t)v; break;
    case 0x7a20c: S.sx_fg = v; break;
    case 0x7a304: S.sy_bg = v; break;
    case 0x7a308: S.sy_bg_off = (uint8_t)v; break;
    case 0x7a30c: S.sx_bg = v; break;
    case 0x7a802:
        S.soundlatch = (uint8_t)v;
        zd_set_nmi(&S.sound, ZD_ASSERT);
        break;
    case 0x7a806: m68kd_set_irq(&cpu, 5, M68_CLEAR); break;
    case 0x7a808: S.flip = v & 1; break;
    default: break;
    }
}

static uint16_t cpu_rd(void *u_, uint32_t a) { (void)u_; return read16(a); }
static void cpu_wr(void *u_, uint32_t a, uint16_t v) { (void)u_; write16(a, (uint16_t)v); }

static uint8_t sound_read(void *u, uint16_t a)
{
    (void)u;
    if (a < 0xf000) return S.sound_rom[a];
    if (a < 0xf800) return S.sound_ram[a & 0x7ff];
    if (a == 0xf800) return okid_read(&S.oki);
    if (a == 0xfc20) {
        zd_set_nmi(&S.sound, ZD_CLEAR);
        return S.soundlatch;
    }
    return 0xff;
}

static void sound_write(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (a >= 0xf000 && a < 0xf800) S.sound_ram[a & 0x7ff] = v;
    else if (a == 0xf800) okid_write(&S.oki, v);
    else if (a == 0xf810) ym2203d_control(&S.ym0, v);
    else if (a == 0xf811) ym2203d_write(&S.ym0, v);
    else if (a == 0xf820) ym2203d_control(&S.ym1, v);
    else if (a == 0xf821) ym2203d_write(&S.ym1, v);
}

static uint8_t in_ff(void *u, uint16_t p) { (void)u, (void)p; return 0xff; }
static void out_nop(void *u, uint16_t p, uint8_t v) { (void)u, (void)p, (void)v; }
static void ym_irq(void *u, bool on) { (void)u; zd_set_irq(&S.sound, on ? ZD_ASSERT : ZD_CLEAR, 0xff); }

static void sound_cycles(void *u, int c)
{
    (void)u;
    S.oki_acc += (int64_t)c * okid_sample_frequency(&S.oki);
    while (S.oki_acc >= SOUND_CLOCK) {
        S.oki_acc -= SOUND_CLOCK;
        S.last_oki = okid_update(&S.oki);
    }
    S.audio_acc += (int64_t)c * RATE;
    while (S.audio_acc >= SOUND_CLOCK) {
        S.audio_acc -= SOUND_CLOCK;
        const int32_t s = ym2203d_update(&S.ym0) + ym2203d_update(&S.ym1) + S.last_oki;
        if (S.naudio < 1024) S.audio[S.naudio++] = arc_clamp16(s);
    }
}

// A layer's pixel (0: transparent): bg / fg 64x32 tiles of 16x16, the text
// 32x32 of 8x8
static inline int tile16_px(const uint16_t *vram, const uint8_t *gfx, int base, int x, int y)
{
    const int f = (y >> 4) * 64 + (x >> 4);
    const unsigned pen = arc_gfx_px(&k16, gfx, 0x80000, vram[f + 0x800] & 0x0fff, x & 15, y & 15);
    return pen ? base + ((vram[f] >> 4) & 0x0f) * 16 + (int)pen : -1;
}

#define V (S.shown)
// the band being drawn: the unturned picture's rows u0 to u1 - 1, into rows
static struct { int u0, u1; uint16_t *rows; } band;

static inline int text_px(int x, int y)
{
    const int f = (y >> 3) * 32 + (x >> 3);
    const unsigned pen = arc_gfx_px(&k8, S.chars, 0x10000, V.vram1[f + 0x400] & 0x07ff, x & 7, y & 7);
    return pen ? 0x100 + ((V.vram1[f] >> 4) & 0x0f) * 16 + (int)pen : -1;
}

// the picture is rows 16-239 of what is scrolled
static void draw_layer(int which)
{
    for (int y = band.u0; y < band.u1; y++) {
        uint16_t *out = band.rows + (size_t)(y - band.u0) * W;
        for (int x = 0; x < W; x++) {
            int c;
            if (which == 0)
                c = tile16_px(V.vram3, S.bg, 0x300, (V.sx_bg + x) & 0x3ff,
                              ((uint16_t)(V.sy_bg - V.sy_bg_off + 16) + 16 + y) & 0x1ff);
            else if (which == 1)
                c = tile16_px(V.vram2, S.fg, 0x200, (V.sx_fg + x) & 0x3ff,
                              ((uint16_t)(V.sy_fg - V.sy_fg_off + 16) + 16 + y) & 0x1ff);
            else c = text_px((V.sx_txt + x) & 0xff, ((uint16_t)(V.sy_txt - V.sy_txt_off + 16) + 16 + y) & 0xff);
            if (c >= 0) out[x] = V.palette[c];
        }
    }
}

static inline uint16_t blend565(uint16_t a, uint16_t b)
{
    return (uint16_t)(((((a & 0xf800) + (b & 0xf800)) >> 1) & 0xf800) | ((((a & 0x7e0) + (b & 0x7e0)) >> 1) & 0x7e0) |
                      ((((a & 0x1f) + (b & 0x1f)) >> 1) & 0x1f));
}

static void draw_sprites(int priority)
{
    static const uint8_t kLayout[8][8] = {
        {0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29},
        {10, 11, 14, 15, 26, 27, 30, 31}, {32, 33, 36, 37, 48, 49, 52, 53}, {34, 35, 38, 39, 50, 51, 54, 55},
        {40, 41, 44, 45, 56, 57, 60, 61}, {42, 43, 46, 47, 58, 59, 62, 63}};
    for (int i = 0; i < 0x100; i++) {
        const uint16_t *s = &V.sprite_ram[i * 8];
        const uint16_t attr = s[0];
        if (((attr >> 6) & 3) != priority || !(attr & 4)) continue;
        const bool fx = attr & 1, fy = attr & 2, blend = attr & 0x20;
        const uint16_t color = s[2];
        const int size = 1 << (color & 3);
        int code = s[1];
        if (size >= 2) code &= 0x7ffc;
        if (size >= 4) code &= 0x7ff3;
        if (size >= 8) code &= 0x7fcf;
        const int base = (color & 0xf0) + (blend ? 0x400 : 0);
        const int pos_x = s[4] & 0x1ff, pos_y = s[3] & 0x1ff;
        for (int row = 0; row < size; row++) {
            const int sy = fy ? 8 * (size - 1 - row) : 8 * row;
            for (int col = 0; col < size; col++) {
                const int sx = fx ? 8 * (size - 1 - col) : 8 * col;
                const int c = code + kLayout[row][col];
                for (int py = 0; py < 8; py++) {
                    // (on the 512-wide work area at +64: the picture from 64, 80)
                    const int y = 64 + ((pos_y + sy + py) & 0x1ff) - 80;
                    if (y < band.u0 || y >= band.u1) continue;
                    uint16_t *out = band.rows + (size_t)(y - band.u0) * W;
                    for (int px = 0; px < 8; px++) {
                        const int x = 64 + ((pos_x + sx + px) & 0x1ff) - 64;
                        if (x >= W) continue;
                        const unsigned pen = arc_gfx_px(&kSpr8, S.sprites, 0x100000, c, fx ? 7 - px : px, fy ? 7 - py : py);
                        if (!pen) continue;
                        const uint16_t p = V.palette[base + pen];
                        out[x] = blend ? blend565(out[x], p) : p;
                    }
                }
            }
        }
    }
}

// the picture's rows y0 to y1 - 1 (the shown state's): turned round, the
// rows H - y1 to H - y0 drawn and the band turned
static void band_render(int y0, int y1, uint16_t *rows)
{
    band.u0 = V.flip ? H - y1 : y0, band.u1 = V.flip ? H - y0 : y1, band.rows = rows;
    const int n = y1 - y0;
    for (int i = 0; i < n * W; i++) rows[i] = V.palette[0x200];
    draw_sprites(3);
    draw_layer(0);
    draw_sprites(2);
    draw_layer(1);
    draw_sprites(1);
    draw_layer(2);
    draw_sprites(0);
    if (V.flip)                         // turned round
        for (int i = 0, j = n * W - 1; i < j; i++, j--) {
            const uint16_t t = rows[i];
            rows[i] = rows[j];
            rows[j] = t;
        }
}

static void update_video(void)
{
    memcpy(V.vram1, S.vram1, sizeof V.vram1);
    memcpy(V.vram2, S.vram2, sizeof V.vram2);
    memcpy(V.vram3, S.vram3, sizeof V.vram3);
    memcpy(V.sprite_ram, S.sprite_ram, sizeof V.sprite_ram);
    memcpy(V.palette, S.palette, sizeof V.palette);
    V.sx_txt = S.sx_txt, V.sy_txt = S.sy_txt, V.sx_bg = S.sx_bg, V.sy_bg = S.sy_bg, V.sx_fg = S.sx_fg, V.sy_fg = S.sy_fg;
    V.sy_txt_off = S.sy_txt_off, V.sy_bg_off = S.sy_bg_off, V.sy_fg_off = S.sy_fg_off;
    V.flip = S.flip;
    arc_lazy_frame(&S.lazy);
}

static const uint16_t *frame_row(int y) { return arc_lazy_row(&S.lazy, y); }

// a ROM pair as the bytes of 16-bit words (`high` the even ones)
static const uint8_t *word_blob(const char *name, const arc_rom *high, const arc_rom *low, int n, uint32_t size)
{
    arc_blob b;
    uint32_t key = arc_rom_key(high, n, arc_rom_key(low, n, size));
    if (arc_blob_begin(&b, name, size, key))
        for (int k = 0; k < n && !b.err; k++)
            if (!arc_blob_load_pair(&b, &high[k], &low[k], high[k].offset * 2)) b.err = true;
    return arc_blob_end(&b);
}

bool arc_init(void)
{
    if (!(S_ = (struct state *)calloc(1, sizeof(struct state)))) return false;
    arc_frame_row_hook = frame_row;
    if (!(S.rom = word_blob("program", kHigh, kLow, 1, 0x40000)) || !(S.sound_rom = ARC_ROM_BLOB("sound", kSound, 0x10000)) ||
        !(S.oki_rom = ARC_ROM_BLOB("oki", kOki, 0x20000)) || !(S.chars = ARC_ROM_BLOB("chars", kChars, 0x10000)) ||
        !(S.bg = ARC_ROM_BLOB("bg", kBg, 0x80000)) || !(S.fg = ARC_ROM_BLOB("fg", kFg, 0x80000)) ||
        !(S.sprites = word_blob("sprites", kSprHigh, kSprLow, 4, 0x100000)))
        return false;
    S.sound.read = sound_read;
    S.sound.write = sound_write;
    S.sound.in = in_ff;
    S.sound.out = out_nop;
    S.sound.cycles = sound_cycles;
    zd_init(&S.sound);
    ym2203d_init(&S.ym0, SOUND_CLOCK, 1.0f, 1.0f);
    ym2203d_init(&S.ym1, SOUND_CLOCK, 1.0f, 1.0f);
    S.ym0.irq = ym_irq;
    okid_init(&S.oki, OKI_CLOCK, true, S.oki_rom, 0x20000);
    m68kd_init(&cpu, MAIN_CLOCK, M68K_T_68000);
    cpu.read_word = cpu_rd;
    cpu.write_word = cpu_wr;
    if (!arc_lazy_init(&S.lazy, W, H, ARC_SMALL ? 16 : H, band_render)) return false;   // (the picture last)
    arc_reset();
    return true;
}

void arc_reset(void)
{
    memset(S.ram, 0, sizeof S.ram);
    memset(S.vram1, 0, sizeof S.vram1);
    memset(S.vram2, 0, sizeof S.vram2);
    memset(S.vram3, 0, sizeof S.vram3);
    memset(S.sprite_ram, 0, sizeof S.sprite_ram);
    memset(S.pal_ram, 0, sizeof S.pal_ram);
    memset(S.palette, 0, sizeof S.palette);
    memset(S.sound_ram, 0, sizeof S.sound_ram);
    S.sx_txt = S.sy_txt = S.sx_bg = S.sy_bg = S.sx_fg = S.sy_fg = 0;
    S.sy_txt_off = S.sy_bg_off = S.sy_fg_off = 0;
    S.flip = false;
    S.soundlatch = 0;
    S.in0 = 0xff;
    S.in1 = 0xffff;
    S.dsw = 0xffff;
    S.audio_acc = S.oki_acc = 0;
    S.last_oki = 0;
    m68kd_reset(&cpu);
    zd_reset(&S.sound);
    ym2203d_reset(&S.ym0);
    ym2203d_reset(&S.ym1);
    okid_reset(&S.oki);
}

int arc_run_frame(const int16_t **audio)
{
    const int mc = (int)((double)MAIN_CLOCK / FPS / SCANLINES + 0.5), sc = (int)((double)SOUND_CLOCK / FPS / SCANLINES + 0.5);
    S.naudio = 0;
    for (int line = 0; line < SCANLINES; line++) {
        if (line == 240) {
            arc_draw_begin(), update_video(), arc_draw_end();
            m68kd_set_irq(&cpu, 5, M68_HOLD);
        }
        m68kd_run(&cpu, mc);
        zd_run(&S.sound, sc);
    }
    if (audio) *audio = S.audio;
    return S.naudio;
}

const uint16_t *arc_frame(void) { return NULL; }       // (frame_row)

static uint8_t pad(unsigned p)
{
    uint8_t v = 0xff;
    if (p & AP_LEFT) v &= ~0x01;
    if (p & AP_RIGHT) v &= ~0x02;
    if (p & AP_DOWN) v &= ~0x04;
    if (p & AP_UP) v &= ~0x08;
    if (p & AP_B1) v &= ~0x10;
    if (p & AP_B2) v &= ~0x20;
    if (p & AP_B3) v &= ~0x40;
    return v;
}

void arc_input(const arc_in *in)
{
    uint8_t s = 0xff;
    if (in->p[0] & AP_START) s &= ~0x01;
    if (in->p[1] & AP_START) s &= ~0x02;
    if (in->coin1) s &= ~0x40;
    if (in->coin2) s &= ~0x80;
    S.in0 = s;
    S.in1 = (uint16_t)(pad(in->p[0]) | pad(in->p[1]) << 8);
}

void arc_dip(int bank, uint8_t v)
{
    if (bank == 0) S.dsw = v;
}
