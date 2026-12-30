// test_ps2_ulp.c - the TTGO VGA32's ULP PS/2 receiver (ports/esp32-vga32/ps2_ulp.c)
// run on the PC: the program assembled by ESP-IDF's own ulp_macro.c into a
// simulated RTC slow memory, executed instruction by instruction at the ULP's
// 8 MHz (a cost in cycles per instruction), its RTC GPIOs fed by a simulated
// PS/2 keyboard (10-16.7 kHz, random), the frames checked as the CPU does.
// Build (from the repository, ESP-IDF exported): see tools/test_ps2_ulp.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/rtc_io_reg.h"
#include "ulp.h"
#undef RTC_SLOW_MEM
uint32_t sim_mem[2048];
#define RTC_SLOW_MEM sim_mem

size_t ps2_ulp_program(ulp_insn_t *p, size_t max, int clk_rtc, int dat_rtc);
#define PS2ULP_VARS 128
#define PS2ULP_RING 16
#define W_HEAD (PS2ULP_VARS + 0)
#define W_PAUSE (PS2ULP_VARS + 1)
#define W_PAUSED (PS2ULP_VARS + 2)
#define W_BEAT (PS2ULP_VARS + 3)
#define W_BUF (PS2ULP_VARS + 4)

// ---- the keyboard: frames of bytes, a clock of period T (ns)
#define CLK_RTC 8
#define DAT_RTC 9
typedef struct { int64_t t0; int period; uint8_t byte; int badpar; } frame_t;
static frame_t fr[4096];
static int nfr;
static int64_t now_ns;

static void levels(int *clk, int *dat)
{
    *clk = 1, *dat = 1;
    static int cur;                          // (time only goes forward within a trial)
    if (cur >= nfr || (cur > 0 && now_ns < fr[cur - 1].t0)) cur = 0;
    while (cur < nfr && now_ns >= fr[cur].t0 + 11LL * fr[cur].period) cur++;
    for (int i = cur; i < nfr && i <= cur; i++) {
        const frame_t *f = &fr[i];
        if (now_ns < f->t0 || now_ns >= f->t0 + 11LL * f->period) continue;
        const int k = (int)((now_ns - f->t0) / f->period);         // bit k: data set, then CLK low the 2nd half
        const int64_t in = (now_ns - f->t0) % f->period;
        const int ones = __builtin_popcount(f->byte);
        const int bit = k == 0 ? 0 : k <= 8 ? (f->byte >> (k - 1)) & 1 : k == 9 ? ((ones & 1) ? 0 : 1) ^ f->badpar : 1;
        *dat = bit;
        *clk = in < f->period / 2 ? 1 : 0;
        return;
    }
}

// ---- the ULP
static int cost_scale = 1;                  // (x2: a slower ULP than the manual says)
static uint32_t R[4];
static int stage, pc;

static uint32_t rd_reg(uint32_t addr_words, int periph, int low, int high)
{
    uint32_t v = 0;
    const uint32_t want = (RTC_GPIO_IN_REG / 4) & 0xff;
    if (periph == RD_REG_PERIPH_RTC_IO && addr_words == want) {
        int clk, dat;
        levels(&clk, &dat);
        v = (uint32_t)clk << (RTC_GPIO_IN_NEXT_S + CLK_RTC) | (uint32_t)dat << (RTC_GPIO_IN_NEXT_S + DAT_RTC);
    } else {
        fprintf(stderr, "RD_REG of an unexpected register %x/%d\n", addr_words, periph);
        exit(2);
    }
    const int n = high - low + 1;
    return (v >> low) & (n >= 32 ? 0xffffffffu : ((1u << n) - 1));
}

// One instruction; its cost in ULP cycles (ESP32 TRM: 2-4 to execute, 4 to fetch the next)
static int step(void)
{
    ulp_insn_t in;
    in.instruction = sim_mem[pc];
    const int op = in.halt.opcode;
    int cyc = 8;
    int next = pc + 1;
    switch (op) {
    case OPCODE_ALU:
        if (in.alu_reg.sub_opcode == SUB_OPCODE_ALU_CNT) {
            const int imm = in.alu_reg_s.imm;
            if (in.alu_reg_s.sel == ALU_SEL_SINC) stage = (stage + imm) & 0xff;
            else if (in.alu_reg_s.sel == ALU_SEL_SDEC) stage = (stage - imm) & 0xff;
            else stage = 0;
        } else {
            const bool imm = in.alu_reg.sub_opcode == SUB_OPCODE_ALU_IMM;
            const uint32_t a = R[imm ? in.alu_imm.sreg : in.alu_reg.sreg];
            const uint32_t b = imm ? in.alu_imm.imm : R[in.alu_reg.treg];
            const int d = imm ? in.alu_imm.dreg : in.alu_reg.dreg;
            uint32_t r = 0;
            switch (imm ? in.alu_imm.sel : in.alu_reg.sel) {
            case ALU_SEL_ADD: r = a + b; break;
            case ALU_SEL_SUB: r = a - b; break;
            case ALU_SEL_AND: r = a & b; break;
            case ALU_SEL_OR: r = a | b; break;
            case ALU_SEL_MOV: r = imm ? b : a; break;
            case ALU_SEL_LSH: r = a << (b & 15); break;
            case ALU_SEL_RSH: r = a >> (b & 15); break;
            }
            R[d] = r & 0xffff;
        }
        cyc = 6 + 4;
        break;
    case OPCODE_LD:
        R[in.ld.dreg] = sim_mem[(R[in.ld.sreg] + in.ld.offset) & 0x7ff] & 0xffff;
        cyc = 8 + 4;
        break;
    case OPCODE_ST:
        sim_mem[(R[in.st.sreg] + in.st.offset) & 0x7ff] = ((uint32_t)pc << 21) | (R[in.st.dreg] & 0xffff);
        cyc = 8 + 4;
        break;
    case OPCODE_RD_REG:
        R[0] = rd_reg(in.rd_reg.addr, in.rd_reg.periph_sel, in.rd_reg.low, in.rd_reg.high);
        cyc = 8 + 4;
        break;
    case OPCODE_BRANCH:
        if (in.bx.sub_opcode == SUB_OPCODE_BX) {
            if (in.bx.type != BX_JUMP_TYPE_DIRECT) { fprintf(stderr, "BX type %d\n", in.bx.type); exit(2); }
            next = in.bx.reg ? (int)R[in.bx.dreg] : (int)in.bx.addr;
        } else if (in.b.sub_opcode == SUB_OPCODE_B) {
            const bool take = in.b.cmp == B_CMP_L ? R[0] < in.b.imm : R[0] >= in.b.imm;
            if (take) next = pc + (in.b.sign ? -(int)in.b.offset : (int)in.b.offset);
        } else if (in.bs.sub_opcode == SUB_OPCODE_BS) {
            const int imm = in.bs.imm;
            const bool take = in.bs.cmp == JUMPS_LT ? stage < imm : in.bs.cmp == JUMPS_GE ? stage >= imm : stage <= imm;
            if (take) next = pc + (in.bs.sign ? -(int)in.bs.offset : (int)in.bs.offset);
        }
        cyc = 4 + 4;
        break;
    case OPCODE_DELAY:
        cyc = 6 + in.delay.cycles;
        break;
    default:
        fprintf(stderr, "opcode %d at %d\n", op, pc);
        exit(2);
    }
    pc = next;
    return cyc * cost_scale;
}

static void run_until(int64_t t)
{
    while (now_ns < t) now_ns += (int64_t)step() * 125;    // 8 MHz: 125 ns a cycle
}

// ---- the CPU side, as ps2_ulp_get
static uint32_t tail;
static int got[4096], ngot, nbad;
static void cpu_take(void)
{
    for (;;) {
        const uint32_t head = sim_mem[W_HEAD] & 0xffff;
        if ((uint16_t)(head - tail) == 0) return;
        if ((uint16_t)(head - tail) > PS2ULP_RING) tail = (uint16_t)(head - PS2ULP_RING);
        const uint32_t f = sim_mem[W_BUF + (tail & (PS2ULP_RING - 1))] & 0xffff;
        tail = (uint16_t)(tail + 1);
        const int ones = __builtin_popcount((f >> 1) & 0x1ff);
        if ((f & 1) || !(f & 0x400) || !(ones & 1)) {
            nbad++;
            if (getenv("ULP_DEBUG")) {
                int k = 0;
                while (k + 1 < nfr && fr[k + 1].t0 < now_ns) k++;
                // the last frame begun before this poll whose parity was good
                while (k > 0 && fr[k].badpar) k--;
                printf("  refused %03x at %lld us (near frame %d: %02x, period %d us)\n", f, (long long)now_ns / 1000, k,
                       fr[k].byte, fr[k].period / 1000);
            }
            continue;
        }
        got[ngot++] = (int)((f >> 1) & 0xff);
    }
}

static int trial(unsigned seed, int scale, int nbytes, bool with_bad)
{
    srand(seed);
    memset(sim_mem, 0, sizeof sim_mem);
    ulp_insn_t prog[96];
    size_t n = ps2_ulp_program(prog, 96, CLK_RTC, DAT_RTC);
    if (ulp_process_macros_and_load(0, prog, &n) != 0) { puts("load failed"); return 1; }
    memset(R, 0, sizeof R);
    stage = 0, pc = 0, now_ns = 0, nfr = 0, tail = 0, ngot = 0, nbad = 0, cost_scale = scale;
    int64_t t = 300000;
    int expect[4096], nexp = 0, nbadexp = 0;
    for (int i = 0; i < nbytes; i++) {
        frame_t *f = &fr[nfr++];
        f->period = 60000 + rand() % 40001;                 // 10-16.7 kHz
        f->byte = (uint8_t)rand();
        f->badpar = with_bad && rand() % 10 == 0;
        f->t0 = t;
        if (f->badpar) nbadexp++;
        else expect[nexp++] = f->byte;
        t += 11LL * f->period + (rand() % 4 ? 30000 + rand() % 200000 : 2000000);   // a typematic burst, or a pause
    }
    for (int64_t tt = 0; tt < t + 1000000; tt += 5000000) {  // the CPU's 5 ms poll
        run_until(tt);
        cpu_take();
    }
    run_until(t + 1000000);
    cpu_take();
    bool ok = ngot == nexp && nbad == nbadexp;
    for (int i = 0; ok && i < ngot; i++) ok = got[i] == expect[i];
    if (!ok && getenv("ULP_DEBUG")) {
        int j = 0;
        for (int i = 0; i < nfr; i++) {
            if (fr[i].badpar) continue;
            if (j < ngot && got[j] == fr[i].byte) { j++; continue; }
            printf("  lost frame %d: byte %02x period %d us, gap before %lld us\n", i, fr[i].byte, fr[i].period / 1000,
                   i ? (long long)(fr[i].t0 - fr[i - 1].t0 - 11LL * fr[i - 1].period) / 1000 : -1LL);
        }
    }
    printf("seed %u, ULP x%d: %d bytes sent (%d with a bad parity): %d taken, %d refused, beat %u -> %s\n", seed, scale,
           nbytes, nbadexp, ngot, nbad, (unsigned)(sim_mem[W_BEAT] & 0xffff), ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

// The pause: the CPU asks, the ULP says so, and takes nothing meanwhile
static int pause_test(void)
{
    memset(sim_mem, 0, sizeof sim_mem);
    ulp_insn_t prog[96];
    size_t n = ps2_ulp_program(prog, 96, CLK_RTC, DAT_RTC);
    ulp_process_macros_and_load(0, prog, &n);
    memset(R, 0, sizeof R);
    stage = 0, pc = 0, now_ns = 0, nfr = 0, cost_scale = 1;
    run_until(100000);
    sim_mem[W_PAUSE] = 1;
    run_until(100000 + 3000000);            // (the request is seen every ~1 ms)
    const bool paused = (sim_mem[W_PAUSED] & 0xffff) == 1;
    fr[0] = (frame_t){.t0 = 3500000, .period = 80000, .byte = 0x5a};
    nfr = 1;
    run_until(3500000 + 11 * 80000 + 100000);
    const bool none = (sim_mem[W_HEAD] & 0xffff) == 0;
    sim_mem[W_PAUSE] = 0;
    run_until(6000000);
    const bool resumed = (sim_mem[W_PAUSED] & 0xffff) == 0;
    printf("pause: paused %d, nothing taken while paused %d, resumed %d -> %s\n", paused, none, resumed,
           paused && none && resumed ? "OK" : "FAIL");
    return paused && none && resumed ? 0 : 1;
}

int main(void)
{
    int bad = 0;
    for (unsigned s = 1; s <= 5; s++) bad += trial(s, 1, 400, s > 2);
    bad += trial(7, 2, 400, true);              // a ULP twice as slow as the manual's cycles
    if (getenv("ULP_X3")) trial(8, 3, 400, true);   // (the margin: three times)
    bad += pause_test();
    puts(bad ? "FAIL" : "PASS");
    return bad != 0;
}
