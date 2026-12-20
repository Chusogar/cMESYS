// bbc_core.c - the Acorn BBC Micro A / B / B+ 128 (bbc_core.h).
#include "bbc_core.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "../../../cpu/m6502/m65xx.h"
#include "../../../machine/via6522.h"
#include "../../../machine/fdimg.h"
#include "../../../machine/wd179x.h"
#include "../../../sound/sn76496.h"

#define LINES 312
#define LINE_CYCLES 128                 // 64 us at 2 MHz
#define FDC_BYTE 128                    // a byte under the 8271's head (FM: 64 us)
// the picture kept: 640 dots a line, or 320 on the small boards (two in one)
#if defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE) || defined(PICO_BAND)
#define FB_W (BBC_W / 2)
#else
#define FB_W BBC_W
#endif

// ---------------------------------------------------------------------------
static struct {
    int model;
    m65xx cpu;
    via6522 sysvia, uservia;
    sn76496 psg;
    uint8_t ram[0x8000];
    uint8_t *shadow;                    // the B+: $3000-$7FFF's other bank (20 KB)
    uint8_t *paged;                     // the B+: $8000-$AFFF's 12 KB
    uint8_t os[0x4000];
    uint8_t *rom[16];                   // the paged ROMs and RAMs (NULL: empty socket)
    bool rom_ram[16];
    uint8_t romsel, acccon;
    uint16_t op_pc;                     // the instruction's address (the B+'s shadow rule)
    // the system VIA's slow bus
    uint8_t ic32, sdb;
    uint8_t keys[16];                   // per column, the rows down (bit 0: row 0)
    uint8_t links;                      // the keyboard's links (row 0, columns 2-9)
    int boot_shift;                     // frames SHIFT is held for a SHIFT-BREAK
    // the 6845
    uint8_t crtc_a, r[18];
    int row, ra, adj, vs_left, line;
    uint16_t ma_row, ma_start;
    bool adjusting;
    int frame_n;
    // the video ULA
    uint8_t ula, pal[16];
    uint8_t *fb;                        // FB_W x BBC_H (malloc: the ESP32's static RAM is short; the VGA32's PSRAM)
    uint8_t saa[960];
    bool tt_dbl_row, tt_bottom;
    // the ADC (the joystick)
    uint8_t adc_status, adc_hi, adc_lo;
    int adc_left;
    uint8_t joy;
    // the 8271 (A / B)
    struct {
        uint8_t status, result, data, cmd, params[5], nparams, need;
        int drive, side, track[2];
        int delay;                      // cycles to the next event
        int phase;                      // 0 idle, 1 read bytes, 2 write bytes, 3 result
        int sector, count, size, pos, len, phys;
        fd_sector *sec;
        fd_track *trk;
        bool nmi;
    } i8271;
    // the 1770 (B+)
    wd179x wd;
    uint8_t dctl;
    bool wd_int, wd_drq;
    fd_disk *disk;
    int dev_acc;
    // sound
    int16_t audio[1024];
    int naudio;
    uint32_t audio_acc;
    bool irq_sys, irq_user;
} S;

static uint16_t (*conv565)(uint8_t r, uint8_t g, uint8_t b);

// ---------------------------------------------------------------------------
// Interrupts
static void update_irq(void) { m65xx_set_irq(&S.cpu, (S.irq_sys || S.irq_user) ? M65_ASSERT : M65_CLEAR); }
static void sys_irq(void *u, bool on) { (void)u; S.irq_sys = on; update_irq(); }
static void user_irq(void *u, bool on) { (void)u; S.irq_user = on; update_irq(); }

// ---------------------------------------------------------------------------
// The keyboard on the slow bus: with the latch's bit 3 low the bus selects a
// key (bits 0-3 the column, 4-6 the row) and PA7 says if it is down; CA2 is
// high when a key of rows 1-7 is down (in the column selected, or in any
// while the keyboard scans itself)
static bool key_down(int col, int row)
{
    if (row == 0 && col >= 2 && col <= 9) return (S.links >> (9 - col)) & 1;
    if (row == 0 && col == 0 && S.boot_shift > 0) return true;
    return col < 16 && ((S.keys[col] >> row) & 1);
}

static void kb_update(void)
{
    bool ca2 = false;
    if (S.ic32 & 8) {
        for (int c = 0; c < 10 && !ca2; c++) ca2 = (S.keys[c] & 0xfe) != 0;
    } else {
        ca2 = (S.keys[S.sdb & 0x0f] & 0xfe) != 0;
    }
    via6522_write_ca2(&S.sysvia, ca2);
}

static uint8_t sys_pa_in(void *u)
{
    (void)u;
    uint8_t v = S.sdb | 0x80;
    if (!(S.ic32 & 8) && !key_down(S.sdb & 0x0f, (S.sdb >> 4) & 7)) v &= 0x7f;
    return v;
}

static void sys_pa_out(void *u, uint8_t v)
{
    (void)u;
    S.sdb = v;
    if (!(S.ic32 & 1)) sn76496_write(&S.psg, v);
    kb_update();
}

static uint8_t sys_pb_in(void *u)
{
    (void)u;
    return (uint8_t)(0xff & ~((S.joy & BBC_JOY_FIRE) ? 0x10 : 0));
}

// The addressable latch: PB0-2 the bit, PB3 its value
static void sys_pb_out(void *u, uint8_t v)
{
    (void)u;
    const uint8_t bit = (uint8_t)(1 << (v & 7)), old = S.ic32;
    if (v & 8) S.ic32 |= bit;
    else S.ic32 &= (uint8_t)~bit;
    if ((old & 1) && !(S.ic32 & 1)) sn76496_write(&S.psg, S.sdb);      // the sound chip's write
    kb_update();
}

// ---------------------------------------------------------------------------
// The ADC (uPD7002): the joystick's axes, the end of a conversion on CB1
static void adc_start(uint8_t v)
{
    S.adc_status = (uint8_t)((v & 0x0f) | 0x80);
    S.adc_left = (v & 8) ? 20000 : 8000;                // 10 / 4 ms
    via6522_write_cb1(&S.sysvia, true);
}

static void adc_done(void)
{
    const int ch = S.adc_status & 3;
    uint16_t v = 0x8000;
    if (ch == 0) v = (S.joy & BBC_JOY_LEFT) ? 0xfff0 : (S.joy & BBC_JOY_RIGHT) ? 0x0000 : 0x8000;
    if (ch == 1) v = (S.joy & BBC_JOY_UP) ? 0xfff0 : (S.joy & BBC_JOY_DOWN) ? 0x0000 : 0x8000;
    S.adc_hi = (uint8_t)(v >> 8);
    S.adc_lo = (uint8_t)(v & 0xf0);
    S.adc_status = (uint8_t)((S.adc_status & 0x0f) | 0x40 | ((v >> 10) & 0x30));
    via6522_write_cb1(&S.sysvia, false);
}

// ---------------------------------------------------------------------------
// The 8271 (the Model B's DFS): commands at the sector level; in its
// non-DMA mode each byte raises INT (the BBC's NMI) with the data request
enum { I_BUSY = 0x80, I_CMDFULL = 0x40, I_PARFULL = 0x20, I_RESFULL = 0x10, I_INT = 0x08, I_DRQ = 0x04 };

static void i8271_nmi(bool on)
{
    if (on == S.i8271.nmi) return;
    S.i8271.nmi = on;
    m65xx_set_nmi(&S.cpu, on ? M65_ASSERT : M65_CLEAR);
}

static void i8271_result(uint8_t res, bool interrupt)
{
    S.i8271.result = res;
    S.i8271.phase = 0;
    S.i8271.status = (uint8_t)(I_RESFULL | (interrupt ? I_INT : 0));
    i8271_nmi(interrupt);
}

static fd_disk *i8271_disk(void) { return S.i8271.drive == 0 ? S.disk : NULL; }

static bool i8271_find(void)
{
    S.i8271.trk = fd_track_at(i8271_disk(), S.i8271.side, S.i8271.phys);
    S.i8271.sec = NULL;
    for (int i = 0; S.i8271.trk && i < S.i8271.trk->n; i++) {
        fd_sector *s = &S.i8271.trk->s[i];
        if (s->sector == S.i8271.sector && s->track == S.i8271.params[0] && s->data) { S.i8271.sec = s; break; }
    }
    if (!S.i8271.sec) return false;
    S.i8271.pos = 0;
    S.i8271.len = 128 << S.i8271.size;
    if (S.i8271.len > S.i8271.sec->len) S.i8271.len = S.i8271.sec->len;
    return true;
}

static void i8271_execute(void)
{
    const uint8_t c = S.i8271.cmd & 0x3f;
    if (S.i8271.cmd & 0x40) S.i8271.drive = 0;
    else if (S.i8271.cmd & 0x80) S.i8271.drive = 1;
    uint8_t *p = S.i8271.params;
    S.i8271.status = I_BUSY;
    switch (c) {
    case 0x0a: case 0x0b: case 0x0e: case 0x0f:            // write data
    case 0x12: case 0x13: case 0x16: case 0x17:            // read data
    case 0x1e: case 0x1f: {                                 // verify
        const bool multi = c & 1;
        S.i8271.phys = p[0];
        S.i8271.track[S.i8271.drive & 1] = p[0];
        S.i8271.sector = p[1];
        S.i8271.count = multi ? (p[2] & 0x1f) : 1;
        S.i8271.size = multi ? (p[2] >> 5) : 0;
        if (S.i8271.count == 0) S.i8271.count = 1;
        if (!i8271_disk()) { i8271_result(0x10, true); return; }          // not ready
        if (fd_track_at(i8271_disk(), S.i8271.side, p[0]) == NULL || !i8271_find()) {
            S.i8271.delay = 4000;
            S.i8271.phase = 3;
            S.i8271.result = 0x18;                                       // sector not found
            return;
        }
        if (c <= 0x0f && i8271_disk()->wp) { i8271_result(0x12, true); return; }
        S.i8271.phase = c <= 0x0f ? 2 : c >= 0x1e ? 4 : 1;
        S.i8271.delay = 2000;
        return;
    }
    case 0x1b:                                              // read ID
        S.i8271.phys = p[0];
        S.i8271.trk = fd_track_at(i8271_disk(), S.i8271.side, p[0]);
        if (!S.i8271.trk) { i8271_result(0x10, true); return; }
        S.i8271.count = p[2] ? p[2] : 1;
        S.i8271.pos = 0;
        S.i8271.sector = 0;
        S.i8271.phase = 5;
        S.i8271.delay = 2000;
        return;
    case 0x23:                                              // format: done as it is
        S.i8271.delay = 20000;
        S.i8271.phase = 3;
        S.i8271.result = 0;
        return;
    case 0x29:                                              // seek
        S.i8271.track[S.i8271.drive & 1] = p[0];
        S.i8271.delay = 2000 + 200 * abs(p[0] - S.i8271.phys);
        S.i8271.phys = p[0];
        S.i8271.phase = 3;
        S.i8271.result = 0;
        return;
    case 0x2c: {                                            // read drive status
        uint8_t st = 0x80 | 0x40 | 0x04;                    // (ready 0 and 1, the index)
        if (S.i8271.phys == 0) st |= 0x02;
        if (i8271_disk() && i8271_disk()->wp) st |= 0x08;
        i8271_result(st, false);
        return;
    }
    case 0x35: case 0x3a:                                   // specify, write special register
        if (c == 0x3a && p[0] == 0x23) S.i8271.side = (p[1] >> 5) & 1;
        S.i8271.status = 0;
        return;
    case 0x3d:                                              // read special register
        i8271_result(p[0] == 0x23 ? (uint8_t)(S.i8271.side << 5) : p[0] == 0x12 ? (uint8_t)S.i8271.track[0] : 0, false);
        return;
    default:
        S.i8271.status = 0;
        return;
    }
}

static int i8271_params(uint8_t c)
{
    switch (c & 0x3f) {
    case 0x0a: case 0x0e: case 0x12: case 0x16: case 0x1e: return 2;
    case 0x0b: case 0x0f: case 0x13: case 0x17: case 0x1b: case 0x1f: return 3;
    case 0x23: return 5;
    case 0x29: case 0x3d: return 1;
    case 0x2c: return 0;
    case 0x35: return 4;
    case 0x3a: return 2;
    default: return 0;
    }
}

static void i8271_next_sector(void)
{
    if (--S.i8271.count <= 0) {
        S.i8271.phase = 3;
        S.i8271.result = 0;
        S.i8271.delay = 200;
        return;
    }
    S.i8271.sector++;
    if (!i8271_find()) {
        S.i8271.phase = 3;
        S.i8271.result = 0x18;
        S.i8271.delay = 200;
        return;
    }
    S.i8271.delay = 600;
}

static void i8271_tick(int cycles)
{
    if (S.i8271.phase == 0 || S.i8271.delay <= 0) return;
    S.i8271.delay -= cycles;
    if (S.i8271.delay > 0) return;
    switch (S.i8271.phase) {
    case 1:                             // a byte read: waiting for the CPU
        if (S.i8271.status & I_DRQ) { S.i8271.delay = FDC_BYTE; return; }
        S.i8271.data = S.i8271.sec->data[S.i8271.pos++];
        S.i8271.status = I_BUSY | I_INT | I_DRQ;
        i8271_nmi(true);
        S.i8271.delay = FDC_BYTE;
        if (S.i8271.pos >= S.i8271.len) S.i8271.delay = -1;     // (the next on its read)
        return;
    case 2:                             // a byte to write: asked for
        S.i8271.status = I_BUSY | I_INT | I_DRQ;
        i8271_nmi(true);
        S.i8271.delay = -1;
        return;
    case 4:                             // verify: the sectors' time
        S.i8271.pos = S.i8271.len;
        i8271_next_sector();
        return;
    case 5:                             // read ID: 4 bytes a sector
        if (S.i8271.status & I_DRQ) { S.i8271.delay = FDC_BYTE; return; }
        if (S.i8271.trk->n == 0) { i8271_result(0x18, true); return; }
        {
            const fd_sector *s = &S.i8271.trk->s[S.i8271.sector % S.i8271.trk->n];
            const uint8_t id[4] = { s->track, s->side, s->sector, s->size };
            S.i8271.data = id[S.i8271.pos & 3];
        }
        S.i8271.status = I_BUSY | I_INT | I_DRQ;
        i8271_nmi(true);
        S.i8271.delay = FDC_BYTE;
        if ((++S.i8271.pos & 3) == 0) {
            S.i8271.sector++;
            if (--S.i8271.count <= 0) { S.i8271.phase = 3; S.i8271.result = 0; S.i8271.delay = -1; }
        }
        return;
    case 3:
        i8271_result(S.i8271.result, true);
        return;
    }
}

// The CPU took a byte (read) or gave one (write)
static void i8271_data(bool write, uint8_t v)
{
    if (!(S.i8271.status & I_DRQ)) return;
    S.i8271.status &= (uint8_t)~(I_DRQ | I_INT);
    i8271_nmi(false);
    if (S.i8271.phase == 1) {
        if (S.i8271.pos >= S.i8271.len) i8271_next_sector();
        else S.i8271.delay = FDC_BYTE / 2;
    } else if (S.i8271.phase == 2 && write) {
        S.i8271.sec->data[S.i8271.pos++] = v;
        if (S.i8271.pos >= S.i8271.len) {
            fd_sector_written(i8271_disk(), S.i8271.trk, S.i8271.sec);
            i8271_next_sector();
        } else {
            S.i8271.delay = FDC_BYTE;
        }
    } else if (S.i8271.phase == 3) {
        S.i8271.delay = 1;
    } else if (S.i8271.phase == 5) {
        S.i8271.delay = FDC_BYTE / 2;
    }
}

static uint8_t i8271_read(int reg)
{
    switch (reg & 7) {
    case 0: return S.i8271.status;
    case 1:
        S.i8271.status &= (uint8_t)~(I_RESFULL | I_INT);
        i8271_nmi(false);
        return S.i8271.result;
    case 4: {
        const uint8_t d = S.i8271.data;
        i8271_data(false, 0);
        return d;
    }
    default: return 0xff;
    }
}

static void i8271_write(int reg, uint8_t v)
{
    switch (reg & 7) {
    case 0:
        S.i8271.cmd = v;
        S.i8271.nparams = 0;
        S.i8271.need = (uint8_t)i8271_params(v);
        S.i8271.status = I_BUSY | I_CMDFULL;
        if (S.i8271.need == 0) i8271_execute();
        else S.i8271.status = I_BUSY;
        break;
    case 1:
        if (S.i8271.nparams < 5) S.i8271.params[S.i8271.nparams++] = v;
        if (S.i8271.nparams >= S.i8271.need && S.i8271.need) {
            S.i8271.need = 0;
            i8271_execute();
        }
        break;
    case 2:
        if (v & 1) {
            S.i8271.status = 0;
            S.i8271.phase = 0;
            i8271_nmi(false);
        }
        break;
    case 4: S.i8271.data = v; i8271_data(true, v); break;
    }
}

// ---------------------------------------------------------------------------
// The 1770 (the B+): NMI on INTRQ or DRQ
static void wd_nmi(void) { m65xx_set_nmi(&S.cpu, (S.wd_int || S.wd_drq) ? M65_ASSERT : M65_CLEAR); }
static void wd_intrq(void *u, bool on) { (void)u; S.wd_int = on; wd_nmi(); }
static void wd_drq_cb(void *u, bool on) { (void)u; S.wd_drq = on; wd_nmi(); }

// ---------------------------------------------------------------------------
// The 6845 and the video ULA
static void crtc_write(uint8_t v)
{
    if (S.crtc_a < 18) S.r[S.crtc_a] = v;
}

static uint8_t crtc_read(void)
{
    switch (S.crtc_a) {
    case 14: case 15: case 16: case 17: return S.r[S.crtc_a];
    case 12: case 13: return 0;
    default: return 0;
    }
}

static void palette_write(uint8_t v) { S.pal[v >> 4] = (uint8_t)((v & 0x0f) ^ 7); }

static bool interlace_video(void) { return (S.r[8] & 3) == 3; }
static int max_ra(void) { return interlace_video() ? (S.r[9] & 31) >> 1 : (S.r[9] & 31); }

// The screen's memory: what the display reads (the B+: its shadow bank)
static uint8_t vram(uint16_t a)
{
    a &= 0x7fff;
    if (S.model == BBC_A) return S.ram[a & 0x3fff];
    if (S.model == BBC_BPLUS && (S.acccon & 0x80) && a >= 0x3000) return S.shadow[a - 0x3000];
    return S.ram[a];
}

static uint16_t gfx_addr(uint16_t ma, int ra)
{
    static const uint16_t kWrap[4] = { 0x4000, 0x2000, 0x5000, 0x2800 };
    uint16_t a = (uint16_t)(((ma & 0x3fff) << 3) | (ra & 7));
    if (a & 0x8000) a = (uint16_t)(a - kWrap[(S.ic32 >> 4) & 3]);
    return a & 0x7fff;
}

static uint8_t phys_colour(uint8_t logical)
{
    uint8_t c = S.pal[logical & 15];
    if ((c & 8) && (S.ula & 1)) c ^= 7;     // flashing
    return c & 7;
}

static bool cursor_on(void)
{
    const uint8_t mode = S.r[10] & 0x60;
    if (mode == 0x20) return false;
    if (mode == 0x40) return (S.frame_n & 16) != 0;
    if (mode == 0x60) return (S.frame_n & 32) != 0;
    return true;
}

static void draw_gfx_line(uint8_t *o, uint16_t ma, int ra)
{
    const bool fast = (S.ula & 0x10) != 0;
    const int rate = 2 << ((S.ula >> 2) & 3);           // the pixel clock, MHz
    const int crtc = fast ? 2 : 1;
    int ppb = rate / crtc;                              // pixels a byte
    if (ppb < 1) ppb = 1;
    const int dots = 16 / crtc;                         // dots a byte (640 in 40 us)
    const int pw = dots / ppb;
    const uint16_t cursor = (uint16_t)(((S.r[14] & 0x3f) << 8) | S.r[15]);
    const bool cur = cursor_on() && (S.ula & 0xe0) && ra >= (S.r[10] & 31) && ra <= (S.r[11] & 31);
    int x = 0;
    for (int c = 0; c < S.r[1] && x < BBC_W; c++, ma++) {
        uint8_t b = (ra & 8) ? 0 : vram(gfx_addr(ma, ra));
        const bool inv = cur && (uint16_t)(ma & 0x3fff) == cursor;
        for (int p = 0; p < ppb; p++) {
            const uint8_t idx = (uint8_t)(((b >> 4) & 8) | ((b >> 3) & 4) | ((b >> 2) & 2) | ((b >> 1) & 1));
            b = (uint8_t)((b << 1) | 1);
            uint8_t col = (ra & 8) ? 0 : phys_colour(idx);
            if (inv) col ^= 7;
            for (int d = 0; d < pw && x < BBC_W; d++) o[x++] = col;
        }
    }
    while (x < BBC_W) o[x++] = 0;
}

// MODE 7: the SAA5050, 40 cells of 16 dots (its 6 dots stretched), 10 lines
// a row (each shown twice)
static uint8_t glyph_row(uint8_t ch, int line, bool graphics, bool separated)
{
    // a 6-dot row of the cell, bit 5 the left dot
    if (graphics && (ch & 0x20)) {
        const int part = line < 3 ? 0 : line < 7 ? 1 : 2;
        const bool l = part == 0 ? (ch & 0x01) : part == 1 ? (ch & 0x04) : (ch & 0x10);
        const bool r = part == 0 ? (ch & 0x02) : part == 1 ? (ch & 0x08) : (ch & 0x40);
        uint8_t v = (uint8_t)((l ? 0x38 : 0) | (r ? 0x07 : 0));
        if (separated) {
            v &= 0x36;                                  // the gaps between the blocks
            if (line == 2 || line == 6 || line == 9) v = 0;
        }
        return v;
    }
    if (ch < 0x20 || ch > 0x7f) return 0;
    return (uint8_t)(S.saa[(ch - 0x20) * 10 + line] & 0x1f);
}

static void draw_tt_line(uint8_t *o, uint16_t ma, int ra)
{
    const bool flash_phase = (S.frame_n % 48) < 16;
    uint8_t fg = 7, bg = 0, held = 0x20;
    bool gfx = false, sep = false, hold = false, flash = false, dbl = false, conceal = false, held_sep = false;
    bool any_dbl = false;
    const uint16_t cursor = (uint16_t)(((S.r[14] & 0x3f) << 8) | S.r[15]);
    const bool cur = cursor_on() && ra >= ((S.r[10] & 31) >> 1) && ra <= ((S.r[11] & 31) >> 1);
    for (int c = 0; c < 40; c++, ma++) {
        const uint16_t a = (uint16_t)(0x3c00 | (ma & 0x3ff)) | (S.model == BBC_A ? 0 : 0x4000);
        const uint8_t ch = vram(a) & 0x7f;
        uint8_t shown = ch;
        bool shown_gfx = gfx, shown_sep = sep;
        // the "set at" codes act on this cell
        if (ch < 0x20) {
            switch (ch) {
            case 0x09: flash = false; break;
            case 0x0c: dbl = false; break;
            case 0x18: conceal = true; break;
            case 0x19: sep = false; break;
            case 0x1a: sep = true; break;
            case 0x1c: bg = 0; break;
            case 0x1d: bg = fg; break;
            case 0x1e: hold = true; break;
            }
            shown = hold && gfx ? held : 0x20;
            shown_gfx = gfx;
            shown_sep = hold ? held_sep : sep;
        } else if (gfx && (ch & 0x20)) {
            held = ch;
            held_sep = sep;
        }
        // the cell
        int line = ra;
        bool blank = false;
        if (S.tt_bottom) {
            if (dbl) line = 5 + ra / 2;
            else blank = true;
        } else if (dbl) {
            line = ra / 2;
        }
        uint8_t bits = blank || (conceal) || (flash && !flash_phase) ? 0 : glyph_row(shown, line, shown_gfx, shown_sep);
        if (cur && (uint16_t)(ma & 0x3fff) == cursor) bits ^= 0x3f;
        const uint8_t f = fg, b = bg;
        for (int d = 0; d < 16; d++) o[c * 16 + d] = (bits >> (5 - d * 6 / 16)) & 1 ? f : b;
        // the "set after" codes act on the next cells
        if (ch < 0x20) {
            if (ch >= 0x01 && ch <= 0x07) { fg = ch; gfx = false; conceal = false; held = 0x20; }
            else if (ch >= 0x11 && ch <= 0x17) { fg = ch & 7; gfx = true; conceal = false; }
            else if (ch == 0x08) flash = true;
            else if (ch == 0x0d) { dbl = true; any_dbl = true; held = 0x20; }
            else if (ch == 0x1f) hold = false;
        }
    }
    if (ra == 0) S.tt_dbl_row = any_dbl;
}

// One line of the CRTC's frame: drawn, then its counters move on
static void crtc_line(void)
{
    const int line = S.line;
    const bool display = S.row < S.r[6] && !S.adjusting;
    if (line < BBC_H) {
        static uint8_t buf[BBC_W];
        uint8_t *o = FB_W == BBC_W ? S.fb + line * FB_W : buf;
        if (!display) memset(o, 0, BBC_W);
        else if (S.ula & 2) draw_tt_line(o, S.ma_row, S.ra);
        else draw_gfx_line(o, S.ma_row, S.ra);
        if (FB_W != BBC_W) {
            // two dots in one: the lit one (MODE 0's thin lines stay)
            uint8_t *f = S.fb + line * FB_W;
            for (int x = 0; x < FB_W; x++) f[x] = buf[2 * x] ? buf[2 * x] : buf[2 * x + 1];
        }
    }
    // the vsync
    if (S.vs_left > 0 && --S.vs_left == 0) via6522_write_ca1(&S.sysvia, false);
    S.line++;
    if (S.adjusting) {
        if (++S.adj >= (S.r[5] & 31)) goto new_frame;
        return;
    }
    if (++S.ra > max_ra()) {
        S.ra = 0;
        // the teletext's double height: the row after one is its bottom half
        S.tt_bottom = !S.tt_bottom && S.tt_dbl_row;
        S.tt_dbl_row = false;
        S.row++;
        S.ma_row = (uint16_t)(S.ma_row + S.r[1]);
        if (S.row == (S.r[7] & 127)) {
            S.vs_left = (S.r[3] >> 4) ? (S.r[3] >> 4) : 16;
            via6522_write_ca1(&S.sysvia, true);
        }
        if (S.row > (S.r[4] & 127)) {
            if (S.r[5] & 31) { S.adjusting = true; S.adj = 0; return; }
            goto new_frame;
        }
    }
    return;
new_frame:
    S.adjusting = false;
    S.row = S.ra = 0;
    S.line = 0;
    S.tt_bottom = S.tt_dbl_row = false;
    S.ma_row = S.ma_start = (uint16_t)(((S.r[12] & 0x3f) << 8) | S.r[13]);
    if (S.r[7] == 0) {
        S.vs_left = (S.r[3] >> 4) ? (S.r[3] >> 4) : 16;
        via6522_write_ca1(&S.sysvia, true);
    }
    S.frame_n++;
}

// ---------------------------------------------------------------------------
// SHEILA ($FE00-$FEFF)
static uint8_t sheila_read(uint16_t a)
{
    const uint8_t r = a & 0xff;
    if (r < 0x08) return (r & 1) ? crtc_read() : 0;
    if (r < 0x10) return (r & 1) ? 0 : 0x02;                        // the ACIA: nothing in, ready to send
    if (r < 0x20) return 0xfe;
    if (r < 0x30) return 0xfe;
    if (r < 0x40) {
        if (S.model == BBC_BPLUS && (r & 0x0c) == 0x04) return S.acccon;
        return 0xfe;
    }
    if (r < 0x60) return via6522_read(&S.sysvia, r & 0x0f);
    if (r < 0x80) return via6522_read(&S.uservia, r & 0x0f);
    if (r < 0xa0) {
        if (S.model == BBC_BPLUS) return (r & 4) ? wd179x_read(&S.wd, r & 3) : 0xff;
        return S.model == BBC_B ? i8271_read(r & 7) : 0xfe;
    }
    if (r < 0xc0) return 0xfe;
    if (r < 0xe0) {
        switch (r & 3) {
        case 0: return S.adc_status;
        case 1: return S.adc_hi;
        case 2: return S.adc_lo;
        default: return 0xff;
        }
    }
    return 0xfe;
}

static void map_paged(void);
static void map_shadow(void);

static void sheila_write(uint16_t a, uint8_t v)
{
    const uint8_t r = a & 0xff;
    if (r < 0x08) {
        if (r & 1) crtc_write(v);
        else S.crtc_a = v & 0x1f;
    } else if (r < 0x20) {
        // the ACIA and the serial ULA: (no cassette, no RS423)
    } else if (r < 0x30) {
        if (r & 1) palette_write(v);
        else S.ula = v;
    } else if (r < 0x40) {
        if (S.model == BBC_BPLUS && (r & 0x0c) == 0x04) {
            S.acccon = v;
            map_shadow();
        } else {
            S.romsel = v;
            map_paged();
        }
    } else if (r < 0x60) {
        via6522_write(&S.sysvia, r & 0x0f, v);
    } else if (r < 0x80) {
        via6522_write(&S.uservia, r & 0x0f, v);
    } else if (r < 0xa0) {
        if (S.model == BBC_BPLUS) {
            if (r & 4) wd179x_write(&S.wd, r & 3, v);
            else {
                S.dctl = v;
                S.wd.drive = (v & 2) ? 1 : 0;
                S.wd.side = (v >> 2) & 1;
            }
        } else if (S.model == BBC_B) {
            i8271_write(r & 7, v);
        }
    } else if (r >= 0xc0 && r < 0xe0) {
        if ((r & 3) == 0) adc_start(v);
    }
}

// ---------------------------------------------------------------------------
// Memory
static bool shadow_access(uint16_t a)
{
    // the B+: the CPU sees the shadow bank from the VDU driver's code ($C000-$DFFF)
    return S.model == BBC_BPLUS && (S.acccon & 0x80) && a >= 0x3000 && a < 0x8000 && S.op_pc >= 0xc000 && S.op_pc < 0xe000;
}

static uint8_t rd(void *u, uint16_t a)
{
    (void)u;
    if (a < 0x8000) {
        if (S.model == BBC_A) return S.ram[a & 0x3fff];
        return shadow_access(a) ? S.shadow[a - 0x3000] : S.ram[a];
    }
    if (a < 0xc000) {
        if (S.model == BBC_BPLUS && (S.romsel & 0x80) && a < 0xb000) return S.paged[a - 0x8000];
        const uint8_t *r = S.rom[S.romsel & 15];
        return r ? r[a - 0x8000] : 0xff;
    }
    if (a >= 0xfc00 && a < 0xff00) {
        if (a >= 0xfe00) return sheila_read(a);
        return 0xff;
    }
    return S.os[a - 0xc000];
}

static void wr(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (a < 0x8000) {
        if (S.model == BBC_A) S.ram[a & 0x3fff] = v;
        else if (shadow_access(a)) S.shadow[a - 0x3000] = v;
        else S.ram[a] = v;
        return;
    }
    if (a < 0xc000) {
        if (S.model == BBC_BPLUS && (S.romsel & 0x80) && a < 0xb000) { S.paged[a - 0x8000] = v; return; }
        if (S.rom_ram[S.romsel & 15] && S.rom[S.romsel & 15]) S.rom[S.romsel & 15][a - 0x8000] = v;
        return;
    }
    if (a >= 0xfe00 && a < 0xff00) sheila_write(a, v);
}

static uint8_t opcode_rd(void *u, uint16_t a)
{
    S.op_pc = a;
    return rd(u, a);
}

static void map_paged(void)
{
    const int slot = S.romsel & 15;
    const bool priv = S.model == BBC_BPLUS && (S.romsel & 0x80);
    for (int p = 0x80; p < 0xc0; p++) {
        if (priv && p < 0xb0) {
            S.cpu.page_r[p] = S.cpu.page_w[p] = S.paged + (p - 0x80) * 256;
        } else {
            S.cpu.page_r[p] = S.rom[slot] ? S.rom[slot] + (p - 0x80) * 256 : NULL;
            S.cpu.page_w[p] = S.rom_ram[slot] && S.rom[slot] ? S.rom[slot] + (p - 0x80) * 256 : NULL;
        }
    }
}

// The B+'s shadow: $3000-$7FFF through the handlers while it is on
static void map_shadow(void)
{
    if (S.model != BBC_BPLUS) return;
    const bool on = (S.acccon & 0x80) != 0;
    for (int p = 0x30; p < 0x80; p++) {
        S.cpu.page_r[p] = on ? NULL : S.ram + p * 256;
        S.cpu.page_w[p] = on ? NULL : S.ram + p * 256;
    }
}

static void map_all(void)
{
    for (int p = 0; p < 256; p++) S.cpu.page_r[p] = S.cpu.page_w[p] = NULL;
    for (int p = 0; p < 0x80; p++) {
        uint8_t *m = S.model == BBC_A ? S.ram + (p & 0x3f) * 256 : S.ram + p * 256;
        S.cpu.page_r[p] = S.cpu.page_w[p] = m;
    }
    for (int p = 0xc0; p < 0xfc; p++) S.cpu.page_r[p] = S.os + (p - 0xc0) * 256;
    S.cpu.page_r[0xff] = S.os + 0x3f00;
    map_paged();
    map_shadow();
}

// ---------------------------------------------------------------------------
static void cycles_cb(void *u, int cycles)
{
    (void)u;
    S.dev_acc += cycles;
    const int us = S.dev_acc >> 1;                      // the 1 MHz devices
    if (us) {
        S.dev_acc &= 1;
        via6522_tick(&S.sysvia, us);
        via6522_tick(&S.uservia, us);
        if (S.model == BBC_BPLUS) wd179x_run(&S.wd, us);
    }
    if (S.model == BBC_B) i8271_tick(cycles);
    if (S.adc_left > 0 && (S.adc_left -= cycles) <= 0) adc_done();
}

static uint8_t *dup(const uint8_t *src, size_t n, size_t size)
{
    uint8_t *p = (uint8_t *)malloc(size);
    if (!p) return NULL;
    memset(p, 0xff, size);
    if (src) {
        // an 8 KB ROM is seen twice in its 16 KB socket
        for (size_t o = 0; o < size; o += n) memcpy(p + o, src, n < size - o ? n : size - o);
    }
    return p;
}

bool bbc_init(int model, const uint8_t *os, size_t os_size, const uint8_t *basic, const uint8_t *dfs, size_t dfs_size,
              const uint8_t *saa5050)
{
    if (!os) return false;
    for (int i = 0; i < 16; i++) free(S.rom[i]);
    fd_free(S.disk);
    free(S.shadow);
    free(S.paged);
    uint8_t *fb = S.fb ? S.fb : (uint8_t *)malloc(FB_W * BBC_H);
    memset(&S, 0, sizeof S);
    if (!(S.fb = fb)) return false;
    memset(S.fb, 0, FB_W * BBC_H);
    S.model = model;
    if (model == BBC_BPLUS) {
        if (os_size < 0x8000) return false;
        if (!(S.shadow = (uint8_t *)calloc(1, 0x5000)) || !(S.paged = (uint8_t *)calloc(1, 0x3000))) return false;
        memcpy(S.os, os + 0x4000, 0x4000);
        S.rom[15] = dup(os, 0x4000, 0x4000);
        // the B+ 128's sideways RAM
        static const int kRam[4] = { 0, 1, 12, 13 };
        for (int i = 0; i < 4; i++) {
            S.rom[kRam[i]] = dup(NULL, 0x4000, 0x4000);
            S.rom_ram[kRam[i]] = true;
        }
    } else {
        memcpy(S.os, os, 0x4000);
        if (basic) S.rom[15] = dup(basic, 0x4000, 0x4000);
    }
    if (dfs && model != BBC_A) S.rom[14] = dup(dfs, dfs_size, 0x4000);
    if (saa5050) memcpy(S.saa, saa5050, sizeof S.saa);
    S.cpu.read = rd;
    S.cpu.write = wr;
    S.cpu.cycles = cycles_cb;
    if (model == BBC_BPLUS) S.cpu.opcode_read = opcode_rd;
    S.sysvia.pa_in = sys_pa_in;
    S.sysvia.pa_out = sys_pa_out;
    S.sysvia.pb_in = sys_pb_in;
    S.sysvia.pb_out = sys_pb_out;
    S.sysvia.irq = sys_irq;
    S.uservia.irq = user_irq;
    S.wd.intrq = wd_intrq;
    S.wd.drq = wd_drq_cb;
    S.wd.byte_us = 32;
    sn76496_init(&S.psg, 4000000, BBC_AUDIO_RATE, 1.0f);
    S.links = 0x00;
    bbc_reset(false);
    return true;
}

void bbc_reset(bool shift_boot)
{
    memset(S.keys, 0, sizeof S.keys);
    S.boot_shift = shift_boot ? 50 : 0;                 // SHIFT, a second
    S.ic32 = 0xff;
    S.sdb = 0xff;
    S.romsel = 0;
    S.acccon = 0;
    S.ula = 0;
    memset(S.r, 0, sizeof S.r);
    S.r[1] = 80;
    S.r[4] = 38;
    S.r[6] = 32;
    S.r[7] = 34;
    S.r[9] = 7;
    S.row = S.ra = S.line = 0;
    S.adjusting = false;
    S.vs_left = 0;
    S.adc_status = 0x40;
    S.adc_left = 0;
    S.i8271.status = 0;
    S.i8271.phase = 0;
    S.i8271.nmi = false;
    S.wd_int = S.wd_drq = false;
    S.wd.disk[0] = S.disk;
    S.wd.disk[1] = NULL;
    wd179x_reset(&S.wd);
    sn76496_reset(&S.psg);
    // the chip's channels quiet (the OS sets them, but only after a while)
    for (int c = 0; c < 4; c++) sn76496_write(&S.psg, (uint8_t)(0x9f | (c << 5)));
    via6522_reset(&S.sysvia);
    via6522_reset(&S.uservia);
    S.irq_sys = S.irq_user = false;
    map_all();
    m65xx_reset(&S.cpu);
    m65xx_set_nmi(&S.cpu, M65_CLEAR);
    update_irq();
    S.frame_n = 0;
}

int bbc_model(void) { return S.model; }

int bbc_run_frame(const int16_t **audio)
{
    S.naudio = 0;
    if (S.boot_shift > 0) S.boot_shift--;
    const uint32_t step = (uint32_t)(BBC_AUDIO_RATE / BBC_FPS / LINES * 65536.0);
    int debt = 0;
    for (int l = 0; l < LINES; l++) {
        debt += LINE_CYCLES;
        debt -= m65xx_run(&S.cpu, debt);
        crtc_line();
        S.audio_acc += step;
        while (S.audio_acc >= 65536 && S.naudio < (int)(sizeof S.audio / sizeof S.audio[0])) {
            S.audio_acc -= 65536;
            int32_t v = sn76496_update(&S.psg);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            S.audio[S.naudio++] = (int16_t)v;
        }
    }
    if (audio) *audio = S.audio;
    return S.naudio;
}

// ---------------------------------------------------------------------------
void bbc_key(int code, bool down)
{
    if (code == BK_BREAK) {
        static bool was;
        if (down && !was) bbc_reset((S.keys[0] & 1) != 0);
        was = down;
        return;
    }
    if (code < 0 || code >= BK_COUNT) return;
    const int col = code & 0x0f, row = code >> 4;
    if (down) S.keys[col] |= (uint8_t)(1 << row);
    else S.keys[col] &= (uint8_t)~(1 << row);
    kb_update();
}

void bbc_keys_clear(void)
{
    memset(S.keys, 0, sizeof S.keys);
    kb_update();
}

void bbc_joy(uint8_t bits) { S.joy = bits; }

static const uint32_t kRgb[8] = { 0x000000, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff };

void bbc_render_row(int y, uint32_t *out)
{
    const uint8_t *p = S.fb + y * FB_W;
    for (int x = 0; x < BBC_W; x++) out[x] = kRgb[p[x * FB_W / BBC_W] & 7];
}

void bbc_set_rgb565(uint16_t (*conv)(uint8_t r, uint8_t g, uint8_t b)) { conv565 = conv; }

void bbc_render_row565(int y, uint16_t *out, int w)
{
    static uint16_t pal[8];
    static bool made;
    static uint16_t (*made_for)(uint8_t, uint8_t, uint8_t);
    if (!made || made_for != conv565) {
        for (int i = 0; i < 8; i++) {
            const uint8_t r = (uint8_t)(kRgb[i] >> 16), g = (uint8_t)(kRgb[i] >> 8), b = (uint8_t)kRgb[i];
            pal[i] = conv565 ? conv565(r, g, b) : (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        }
        made = true;
        made_for = conv565;
    }
    const uint8_t *p = S.fb + y * FB_W;
    if (w == FB_W) {
        for (int x = 0; x < w; x++) out[x] = pal[p[x] & 7];
    } else if (w >= BBC_W) {
        for (int x = 0; x < BBC_W; x++) out[x] = pal[p[x * FB_W / BBC_W] & 7];
    } else {
        // two dots in one: the brighter (MODE 0's thin lines stay)
        for (int x = 0; x < w; x++) {
            const uint8_t a = p[2 * x], b = p[2 * x + 1];
            out[x] = pal[(a ? a : b) & 7];
        }
    }
}

// ---------------------------------------------------------------------------
const char *bbc_load(const char *name, const uint8_t *data, size_t size)
{
    if (!data || !size) return "empty file";
    if (S.model == BBC_A) return "the Model A has no disc interface";
    const char *why = NULL;
    fd_disk *d = fd_open(name, data, size, &why);
    if (!d) return why ? why : "not a disc image (.ssd .dsd)";
    fd_free(S.disk);
    S.disk = d;
    bbc_reset(true);
    return NULL;
}

void bbc_eject(void)
{
    fd_free(S.disk);
    S.disk = NULL;
    S.wd.disk[0] = NULL;
}

bool bbc_disk_inserted(void) { return S.disk != NULL; }
