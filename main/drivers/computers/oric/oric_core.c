// oric_core.c - the Oric-1 and Atmos (oric_core.h): DSP emulator's
// oric_hw.pas and oric_disc.pas in C.
#include "oric_core.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "../../../cpu/m6502/m65xx.h"
#include "../../../machine/via6522.h"
#include "../../../machine/wd179x.h"
#include "../../../sound/ay8910.h"

#define LINES 312
#define LINE_CYCLES 64
#define FRAME_CYCLES (LINES * LINE_CYCLES)
#define PATTR_HIRES 4
#define LATTR_ALT 1
#define LATTR_DSIZE 2
#define LATTR_BLINK 4
#define P_ROMDIS 0x02
#define P_EPROM 0x80
#define MDSF_INTENA 0x01
#define TAPE_SAMPLE 220             // cycles a tape sample lasts ('1': 2 of them, '0': 3)
#define TYPE_FRAMES 5               // a typed key's time

static struct {
    int model;
    m65xx cpu;
    via6522 via;
    ay8910 ay;
    uint8_t ram[0x10000];
    uint8_t basic[0x4000];
    uint8_t mdrom[0x2000];
    bool has_md;
    // the board
    uint8_t via_a, via_b, psg_a;
    bool ca2, cb2, via_irq, ext_irq;
    uint8_t keys[8];                // the matrix (a bit 0: pressed)
    uint8_t typed[8];
    // the ULA
    uint8_t pattr, blink;
    uint8_t *fb;                    // ORIC_W x ORIC_H (malloc: the ESP32's static RAM is short; the VGA32's PSRAM)
    // the Microdisc
    wd179x wd;
    fd_disk *disk;
    uint8_t port_314;
    bool intrq, drq;
    int fdc_acc;
    // the cassette
    uint8_t *tap;
    size_t tap_size, tap_pos;
    bool tape_play, motor;
    int tape_state, tape_count, tape_block;
    uint8_t tape_bits[16];
    int tape_nbits, tape_bit;
    int tape_samples, tape_sample_i;
    uint8_t tape_level;
    int tape_cycles;
    // the typist
    const char *type_seq;
    int type_pos, type_frames;
    // sound
    int16_t audio[1024];
    int naudio;
    int frames;                     // since the reset
    uint32_t audio_acc;
    int line;
} S;

static uint16_t (*conv565)(uint8_t r, uint8_t g, uint8_t b);
static const uint32_t kPalette[8] = { 0x000000, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff };

// ---------------------------------------------------------------------------
// The keyboard: PB3 is high when a key of the row PB0-2 selects is down in
// the columns the AY's port A leaves low
static void update_keyboard(void)
{
    const uint8_t row = S.keys[S.via_b & 7] & S.typed[S.via_b & 7];
    via6522_set_pb_line(&S.via, 3, (uint8_t)(row | S.psg_a) != 0xff);
}

// The AY's bus: BC1 = CA2, BDIR = CB2
static void update_psg(void)
{
    if (S.ca2) {
        if (S.cb2) ay8910_address_w(&S.ay, S.via_a);
        else via6522_write_pa(&S.via, ay8910_data_r(&S.ay));
    } else if (S.cb2) {
        ay8910_data_w(&S.ay, S.via_a);
        if (S.ay.latch == 14) {
            S.psg_a = S.ay.regs[14];
            update_keyboard();
        }
    }
}

static void update_irq(void) { m65xx_set_irq(&S.cpu, (S.via_irq || S.ext_irq) ? M65_ASSERT : M65_CLEAR); }

static void via_pa_out(void *u, uint8_t v) { (void)u; S.via_a = v; update_psg(); }
static void via_pb_out(void *u, uint8_t v)
{
    (void)u;
    S.via_b = v;
    update_keyboard();
    S.motor = (v & 0x40) != 0;
}
static void via_ca2(void *u, bool l) { (void)u; S.ca2 = l; update_psg(); }
static void via_cb2(void *u, bool l) { (void)u; S.cb2 = l; update_psg(); }
static void via_irq(void *u, bool on) { (void)u; S.via_irq = on; update_irq(); }

// ---------------------------------------------------------------------------
// The Microdisc: the WD1793 at $310-$313, its control at $314 (the drive,
// the side, the IRQ enable, the ROMs), INTRQ at $314 and DRQ at $318 (read)
static void md_intrq(void *u, bool on)
{
    (void)u;
    S.intrq = on;
    S.ext_irq = on && (S.port_314 & MDSF_INTENA);
    update_irq();
}
static void md_drq(void *u, bool on) { (void)u; S.drq = on; }

// $C000-$FFFF as the Microdisc's control has it: BASIC, or the RAM and the
// Microdisc's ROM (at once: the ROM is switched in the middle of code)
static void map_top(void)
{
    const bool rom = !S.has_md || (S.port_314 & P_ROMDIS);
    for (int p = 0xc0; p < 0x100; p++) {
        const bool ram = !rom && (p < 0xe0 || (S.port_314 & P_EPROM));
        S.cpu.page_r[p] = rom ? S.basic + (p - 0xc0) * 256 : ram ? S.ram + p * 256 : S.mdrom + (p - 0xe0) * 256;
        S.cpu.page_w[p] = ram ? S.ram + p * 256 : NULL;
    }
}

static uint8_t md_read(uint16_t a)
{
    switch (a & 0x0f) {
    case 0: case 1: case 2: case 3: return wd179x_read(&S.wd, a & 3);
    case 4: return ((S.port_314 & MDSF_INTENA) && S.intrq) ? 0x7f : 0xff;
    case 8: return S.drq ? 0x7f : 0xff;
    default: return 0xff;
    }
}

static void md_write(uint16_t a, uint8_t v)
{
    switch (a & 0x0f) {
    case 0: case 1: case 2: case 3: wd179x_write(&S.wd, a & 3, v); break;
    case 4:
        S.port_314 = v;
        map_top();
        S.wd.drive = (v >> 5) & 3;
        S.wd.side = (v >> 4) & 1;
        S.ext_irq = (v & MDSF_INTENA) && S.intrq;
        update_irq();
        break;
    }
}

// ---------------------------------------------------------------------------
// Memory
static uint8_t rd(void *u, uint16_t a)
{
    (void)u;
    if (a < 0x300 || (a >= 0x400 && a < 0xc000)) return S.ram[a];
    if (a < 0x400) {
        if (S.has_md && ((a >= 0x310 && a <= 0x314) || a == 0x318)) return md_read(a);
        return via6522_read(&S.via, a & 0x0f);
    }
    if (!S.has_md) return S.basic[a & 0x3fff];
    if (S.port_314 & P_ROMDIS) return S.basic[a & 0x3fff];
    if (a < 0xe000 || (S.port_314 & P_EPROM)) return S.ram[a];
    return S.mdrom[a & 0x1fff];
}

static void wr(void *u, uint16_t a, uint8_t v)
{
    (void)u;
    if (a < 0x300 || (a >= 0x400 && a < 0xc000)) { S.ram[a] = v; return; }
    if (a < 0x400) {
        if (S.has_md && a >= 0x310 && a <= 0x314) md_write(a, v);
        else via6522_write(&S.via, a & 0x0f, v);
        return;
    }
    if (S.has_md && !(S.port_314 & P_ROMDIS) && (a < 0xe000 || (S.port_314 & P_EPROM))) S.ram[a] = v;
}

// ---------------------------------------------------------------------------
// The cassette (.tap): the bytes as the ROM writes them (a start bit, 8 data
// bits from bit 0, odd parity, 4 stop bits), each bit a short pulse and a
// gap ('1': 2 samples, '0': 3), a block's 256 sync bytes $16 and $24 first,
// 100 '1's between its header and its data
enum { T_SYNC, T_LEAD, T_HEADER, T_NAME, T_GAP, T_DATA, T_END };

static void tape_rewind(void)
{
    S.tap_pos = 0;
    S.tape_state = T_SYNC;
    S.tape_nbits = S.tape_bit = 0;
    S.tape_samples = S.tape_sample_i = 0;
    S.tape_cycles = 0;
    S.tape_level = 0;
}

static void tape_byte(uint8_t v)
{
    int n = 0, parity = 1;
    S.tape_bits[n++] = 0;
    for (int i = 0; i < 8; i++) {
        const int b = (v >> i) & 1;
        parity += b;
        S.tape_bits[n++] = (uint8_t)b;
    }
    S.tape_bits[n++] = (uint8_t)(parity & 1);
    for (int i = 0; i < 4; i++) S.tape_bits[n++] = 1;
    S.tape_nbits = n;
    S.tape_bit = 0;
}

// The next bits to send; false at the end of the tape
static bool tape_refill(void)
{
    for (;;) {
        switch (S.tape_state) {
        case T_SYNC:
            while (S.tap_pos < S.tap_size && S.tap[S.tap_pos] != 0x24) S.tap_pos++;
            if (S.tap_pos >= S.tap_size) { S.tape_state = T_END; continue; }
            S.tap_pos++;
            S.tape_state = T_LEAD;
            S.tape_count = 0;
            continue;
        case T_LEAD:
            if (S.tape_count < 256) { S.tape_count++; tape_byte(0x16); return true; }
            tape_byte(0x24);
            S.tape_state = T_HEADER;
            S.tape_count = 0;
            if (S.tap_pos + 9 <= S.tap_size) {
                const uint8_t *h = S.tap + S.tap_pos;
                S.tape_block = ((h[4] << 8) | h[5]) - ((h[6] << 8) | h[7]) + 1;
                if (S.tape_block < 0) S.tape_block = 0;
            } else {
                S.tape_block = 0;
            }
            return true;
        case T_HEADER:
            if (S.tape_count < 9 && S.tap_pos < S.tap_size) { S.tape_count++; tape_byte(S.tap[S.tap_pos++]); return true; }
            S.tape_state = T_NAME;
            continue;
        case T_NAME:
            if (S.tap_pos >= S.tap_size) { S.tape_state = T_END; continue; }
            {
                const uint8_t c = S.tap[S.tap_pos++];
                tape_byte(c);
                if (c == 0) { S.tape_state = T_GAP; S.tape_count = 0; }
            }
            return true;
        case T_GAP:
            S.tape_nbits = 0;
            while (S.tape_nbits < 16 && S.tape_count < 100) { S.tape_bits[S.tape_nbits++] = 1; S.tape_count++; }
            S.tape_bit = 0;
            if (S.tape_count >= 100) { S.tape_state = T_DATA; S.tape_count = 0; }
            if (S.tape_nbits) return true;
            continue;
        case T_DATA:
            if (S.tape_count < S.tape_block && S.tap_pos < S.tap_size) {
                S.tape_count++;
                tape_byte(S.tap[S.tap_pos++]);
                return true;
            }
            S.tape_state = T_SYNC;
            continue;
        default:
            return false;
        }
    }
}

static void tape_tick(int cycles)
{
    if (!S.tap || !S.tape_play || !S.motor) return;
    S.tape_cycles += cycles;
    while (S.tape_cycles >= TAPE_SAMPLE) {
        S.tape_cycles -= TAPE_SAMPLE;
        if (S.tape_sample_i >= S.tape_samples) {
            if (S.tape_bit >= S.tape_nbits && !tape_refill()) {
                S.tape_play = false;
                S.tape_level = 0;
                return;
            }
            S.tape_samples = S.tape_bits[S.tape_bit++] ? 2 : 3;
            S.tape_sample_i = 0;
        }
        S.tape_level = S.tape_sample_i == 0;
        S.tape_sample_i++;
        via6522_write_cb1(&S.via, S.tape_level != 0);
    }
}

// ---------------------------------------------------------------------------
// The typist: CLOAD"" and RETURN after a cassette goes in ("S" holds shift)
static const char kCload[] = { OK_C, OK_L, OK_O, OK_A, OK_D, (char)0x80 | OK_QUOTE, (char)0x80 | OK_QUOTE, OK_RETURN, 0 };

static void type_step(void)
{
    memset(S.typed, 0xff, sizeof S.typed);
    if (!S.type_seq) return;
    const int step = S.type_pos / 2;
    if (!S.type_seq[step]) { S.type_seq = NULL; return; }
    if (S.type_pos & 1) return;             // (the key up between two)
    const uint8_t k = (uint8_t)S.type_seq[step];
    const int code = k & 0x7f;
    S.typed[code >> 3] &= (uint8_t)~(1 << (code & 7));
    if (k & 0x80) S.typed[OK_LSHIFT >> 3] &= (uint8_t)~(1 << (OK_LSHIFT & 7));
}

// ---------------------------------------------------------------------------
// The ULA: one line (DSP's update_video_oric)
static void draw_line(int line)
{
    if (line < 44 || line > 267) return;
    const int y = line - 44;
    const bool blink = (S.blink & 0x20) != 0;
    uint8_t tpattr = S.pattr, lattr = 0, fg = 7, bg = 0;
    uint8_t *o = S.fb + y * ORIC_W;
    for (int x = 0; x < 40; x++) {
        uint8_t ch, pat;
        if ((tpattr & PATTR_HIRES) && y < 200) {
            ch = pat = S.ram[0xa000 + y * 40 + x];
        } else {
            ch = S.ram[0xbb80 + (y >> 3) * 40 + x];
            const int off = (lattr & LATTR_DSIZE) ? (y >> 1) & 7 : y & 7;
            const uint16_t base = (tpattr & PATTR_HIRES) ? ((lattr & LATTR_ALT) ? 0x9c00 : 0x9800)
                                                         : ((lattr & LATTR_ALT) ? 0xb800 : 0xb400);
            pat = S.ram[(uint16_t)(base + (((ch & 0x7f) << 3) | off))];
        }
        if ((ch & 0x60) == 0) {
            pat = 0;
            switch (ch & 0x18) {
            case 0x00: fg = ch & 7; break;
            case 0x08: lattr = ch & 7; break;
            case 0x10: bg = ch & 7; break;
            case 0x18: tpattr = ch & 7; break;
            }
        }
        uint8_t cf = fg, cb = bg;
        if (ch & 0x80) { cf ^= 7; cb ^= 7; }
        if ((lattr & LATTR_BLINK) && blink) cf = cb;
        for (int b = 5; b >= 0; b--) *o++ = (pat >> b) & 1 ? cf : cb;
    }
    S.pattr = tpattr;
}

// ---------------------------------------------------------------------------
static void cycles_cb(void *u, int cycles)
{
    (void)u;
    via6522_tick(&S.via, cycles);
    tape_tick(cycles);
    if (S.has_md) {
        S.fdc_acc += cycles;
        if (S.fdc_acc >= 8) {
            wd179x_run(&S.wd, S.fdc_acc);
            S.fdc_acc = 0;
        }
    }
}

static void map_pages(void)
{
    for (int p = 0; p < 256; p++) {
        S.cpu.page_r[p] = NULL;
        S.cpu.page_w[p] = NULL;
    }
    // the RAM below the I/O page and from $0400 to $BFFF: direct
    for (int p = 0; p < 0xc0; p++) {
        if (p == 3) continue;
        S.cpu.page_r[p] = S.ram + p * 256;
        S.cpu.page_w[p] = S.ram + p * 256;
    }
    map_top();
}

bool oric_init(int model, const uint8_t *basic, const uint8_t *microdisc)
{
    if (!basic) return false;
    uint8_t *fb = S.fb ? S.fb : (uint8_t *)malloc(ORIC_W * ORIC_H);
    if (!fb) return false;
    memset(&S, 0, sizeof S);
    S.fb = fb;
    memset(S.fb, 0, ORIC_W * ORIC_H);
    S.model = model;
    memcpy(S.basic, basic, sizeof S.basic);
    S.has_md = model == ORIC_ATMOS && microdisc;
    if (S.has_md) memcpy(S.mdrom, microdisc, sizeof S.mdrom);
    S.cpu.read = rd;
    S.cpu.write = wr;
    S.cpu.cycles = cycles_cb;
    S.via.pa_out = via_pa_out;
    S.via.pb_out = via_pb_out;
    S.via.ca2_out = via_ca2;
    S.via.cb2_out = via_cb2;
    S.via.irq = via_irq;
    S.wd.intrq = md_intrq;
    S.wd.drq = md_drq;
    S.wd.byte_us = 32;
    ay8910_init(&S.ay, 1000000, ORIC_AUDIO_RATE);
    oric_reset();
    return true;
}

void oric_reset(void)
{
    memset(S.keys, 0xff, sizeof S.keys);
    memset(S.typed, 0xff, sizeof S.typed);
    S.via_a = S.via_b = S.psg_a = 0xff;
    S.ca2 = S.cb2 = S.via_irq = S.ext_irq = false;
    S.motor = false;
    S.pattr = 0;
    S.blink = 0;
    S.frames = 0;
    S.port_314 = 0;
    S.intrq = S.drq = false;
    if (S.has_md) {
        S.wd.disk[0] = S.disk;
        wd179x_reset(&S.wd);
        // no disk: BASIC straight away (the ROM on)
        if (!S.disk) S.port_314 = P_ROMDIS;
    }
    map_pages();
    ay8910_reset(&S.ay);
    via6522_reset(&S.via);
    update_keyboard();
    m65xx_reset(&S.cpu);
    update_irq();
}

int oric_model(void) { return S.model; }

int oric_run_frame(const int16_t **audio)
{
    S.naudio = 0;
    S.frames++;
    if (S.type_seq && S.frames > 150) {         // (BASIC ready first)
        if (++S.type_frames >= TYPE_FRAMES) {
            S.type_frames = 0;
            S.type_pos++;
        }
        type_step();
        update_keyboard();
    }
    const uint32_t per_frame = (uint32_t)(ORIC_AUDIO_RATE / ORIC_FPS * 65536.0);
    int debt = 0;
    for (int line = 0; line < LINES; line++) {
        debt += LINE_CYCLES;
        debt -= m65xx_run(&S.cpu, debt);
        draw_line(line);
        S.audio_acc += per_frame / LINES;
        while (S.audio_acc >= 65536 && S.naudio < (int)(sizeof S.audio / sizeof S.audio[0])) {
            S.audio_acc -= 65536;
            int32_t v = ay8910_render(&S.ay);
            if (S.tap && S.tape_play && S.motor) v += S.tape_level ? 1500 : -1500;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            S.audio[S.naudio++] = (int16_t)v;
        }
    }
    S.blink = (S.blink + 1) & 0x3f;
    if (audio) *audio = S.audio;
    return S.naudio;
}

// ---------------------------------------------------------------------------
void oric_key(int code, bool down)
{
    if (code < 0 || code >= OK_COUNT) return;
    if (down) S.keys[code >> 3] &= (uint8_t)~(1 << (code & 7));
    else S.keys[code >> 3] |= (uint8_t)(1 << (code & 7));
    update_keyboard();
}

void oric_keys_clear(void)
{
    memset(S.keys, 0xff, sizeof S.keys);
    update_keyboard();
}

void oric_set_rgb565(uint16_t (*conv)(uint8_t r, uint8_t g, uint8_t b)) { conv565 = conv; }

void oric_render_row(int y, uint32_t *out)
{
    const uint8_t *p = S.fb + y * ORIC_W;
    for (int x = 0; x < ORIC_W; x++) out[x] = kPalette[p[x]];
}

void oric_render_row565(int y, uint16_t *out)
{
    static uint16_t pal[8];
    static uint16_t (*made)(uint8_t, uint8_t, uint8_t) = (uint16_t (*)(uint8_t, uint8_t, uint8_t))1;
    if (made != conv565) {
        for (int i = 0; i < 8; i++) {
            const uint8_t r = (uint8_t)(kPalette[i] >> 16), g = (uint8_t)(kPalette[i] >> 8), b = (uint8_t)kPalette[i];
            pal[i] = conv565 ? conv565(r, g, b) : (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        }
        made = conv565;
    }
    const uint8_t *p = S.fb + y * ORIC_W;
    for (int x = 0; x < ORIC_W; x++) out[x] = pal[p[x]];
}

// ---------------------------------------------------------------------------
static bool ends_with(const char *name, const char *ext)
{
    const size_t n = name ? strlen(name) : 0, e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++)
        if (tolower((unsigned char)name[n - e + i]) != ext[i]) return false;
    return true;
}

bool oric_is_tape(const char *name) { return ends_with(name, ".tap"); }

const char *oric_load(const char *name, const uint8_t *data, size_t size)
{
    if (!data || !size) return "empty file";
    if (fd_is_disk(name, data, size) || ends_with(name, ".dsk")) {
        if (!S.has_md) return "a disk needs the Atmos with its Microdisc ROM";
        const char *why = NULL;
        fd_disk *d = fd_open(name, data, size, &why);
        if (!d) return why ? why : "not an Oric disk";
        fd_free(S.disk);
        S.disk = d;
        oric_reset();
        return NULL;
    }
    if (oric_is_tape(name) || (size > 0 && data[0] == 0x16)) {
        uint8_t *t = (uint8_t *)malloc(size);
        if (!t) return "out of memory";
        memcpy(t, data, size);
        free(S.tap);
        S.tap = t;
        S.tap_size = size;
        tape_rewind();
        S.tape_play = true;
        S.type_seq = kCload;
        S.type_pos = S.type_frames = 0;
        return NULL;
    }
    return "not an Oric file (.tap .dsk)";
}

void oric_eject(void)
{
    free(S.tap);
    S.tap = NULL;
    S.tap_size = 0;
    S.tape_play = false;
    fd_free(S.disk);
    S.disk = NULL;
    S.wd.disk[0] = NULL;
}

bool oric_tape_inserted(void) { return S.tap != NULL; }
void oric_tape_play(bool on) { if (S.tap) S.tape_play = on; }
bool oric_tape_playing(void) { return S.tap && S.tape_play; }
bool oric_disk_inserted(void) { return S.disk != NULL; }
