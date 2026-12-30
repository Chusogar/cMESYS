// ps2_ulp.c - the TTGO VGA32's PS/2 keyboard port read by the ULP coprocessor,
// as ESPectrum does through FabGL (its own program here): the ULP watches the
// port's two RTC GPIOs, whatever the CPUs are doing (their interrupts, the
// flash cache off, ...), and leaves each 11-bit frame in a ring in the RTC
// slow memory; the CPU takes them (ps2_ulp_get) and checks start, parity and
// stop. To send (reset, scanning on) the CPU pauses the ULP and drives the
// lines itself (ps2_ulp_send).
#include "ps2_ulp.h"
#include <string.h>
#ifdef PS2ULP_HOST_TEST                     // (tools/test_ps2_ulp.c: the program only)
#include "soc/rtc_io_reg.h"
#include "ulp.h"
#else
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "soc/rtc.h"
#include "soc/rtc_io_reg.h"
#include "soc/soc.h"
#include "driver/rtc_io.h"
#include "ulp.h"
#endif

static const char *TAG = "ps2ulp";

// RTC slow memory, in 32-bit words (the ULP's ST writes the low 16 bits)
#define W_HEAD   (PS2ULP_VARS + 0)          // frames written (the ULP's counter)
#define W_PAUSE  (PS2ULP_VARS + 1)          // CPU: 1 = keep off the lines
#define W_PAUSED (PS2ULP_VARS + 2)          // ULP: 1 = it is (it acknowledged)
#define W_BEAT   (PS2ULP_VARS + 3)          // ULP: counts while idle (it runs)
#define W_BUF    (PS2ULP_VARS + 4)          // PS2ULP_RING frames
#define RING_MASK (PS2ULP_RING - 1)

#define MEM(w) (RTC_SLOW_MEM[(w)] & 0xffff)

static int clk_gpio, dat_gpio;
static uint32_t tail;
static bool running;
static uint32_t n_ok, n_bad;

enum { L_IDLE, L_POLL, L_PAUSED, L_PWAIT, L_START, L_BIT, L_WAIT_HIGH, L_HIGH, L_WAIT_LOW, L_DONE, L_STOP_HIGH };

// The program, R3 = 0 (absolute word addresses). The idle loop is 4
// instructions (~5 us at the manual's cycles): CLK read and the stage counter,
// the heartbeat and the CPU's pause request every 200 turns (~1 ms). Timeouts:
// the stage counter up to 250 turns of a 4-instruction loop (~1.2 ms) between
// edges (a PS/2 device clocks at 10-16.7 kHz: 30-50 us high, 30-50 us low).
static size_t build(ulp_insn_t *p, int clk_bit, int dat_bit)
{
    const ulp_insn_t prog[] = {
        I_MOVI(R3, 0),
        M_LABEL(L_IDLE),
            I_STAGE_RST(),
        M_LABEL(L_POLL),
            I_RD_REG(RTC_GPIO_IN_REG, clk_bit, clk_bit),
            M_BL(L_START, 1),               // CLK low: a start bit
            I_STAGE_INC(1),
            M_BSLT(L_POLL, 200),
            // every 200 turns: the heartbeat, the CPU's pause request
            I_LD(R0, R3, W_BEAT),
            I_ADDI(R0, R0, 1),
            I_ST(R0, R3, W_BEAT),
            I_LD(R0, R3, W_PAUSE),
            M_BGE(L_PAUSED, 1),
            M_BX(L_IDLE),
        M_LABEL(L_PAUSED),                  // the CPU has the lines: keep off them
            I_MOVI(R0, 1),
            I_ST(R0, R3, W_PAUSED),
        M_LABEL(L_PWAIT),
            I_LD(R0, R3, W_PAUSE),
            M_BGE(L_PWAIT, 1),
            I_MOVI(R0, 0),
            I_ST(R0, R3, W_PAUSED),
            M_BX(L_IDLE),
        M_LABEL(L_START),
            I_MOVI(R1, 0),                  // the frame
            I_MOVI(R2, 0),                  // its bit count
        M_LABEL(L_BIT),                     // (CLK low)
            I_RD_REG(RTC_GPIO_IN_REG, dat_bit, dat_bit),
            I_LSHR(R0, R0, R2),
            I_ORR(R1, R1, R0),
            I_ADDI(R2, R2, 1),
            I_MOVR(R0, R2),
            M_BGE(L_DONE, 11),
            I_STAGE_RST(),
        M_LABEL(L_WAIT_HIGH),
            I_RD_REG(RTC_GPIO_IN_REG, clk_bit, clk_bit),
            M_BGE(L_HIGH, 1),
            I_STAGE_INC(1),
            M_BSLT(L_WAIT_HIGH, 250),
            M_BX(L_IDLE),                   // lost: start again
        M_LABEL(L_HIGH),
            I_STAGE_RST(),
        M_LABEL(L_WAIT_LOW),
            I_RD_REG(RTC_GPIO_IN_REG, clk_bit, clk_bit),
            M_BL(L_BIT, 1),
            I_STAGE_INC(1),
            M_BSLT(L_WAIT_LOW, 250),
            M_BX(L_IDLE),                   // lost: start again
        M_LABEL(L_DONE),                    // 11 bits: into the ring
            I_LD(R2, R3, W_HEAD),
            I_ANDI(R0, R2, RING_MASK),
            I_ST(R1, R0, W_BUF),
            I_ADDI(R2, R2, 1),
            I_ST(R2, R3, W_HEAD),
            I_STAGE_RST(),
        M_LABEL(L_STOP_HIGH),               // the end of the stop bit
            I_RD_REG(RTC_GPIO_IN_REG, clk_bit, clk_bit),
            M_BGE(L_IDLE, 1),
            I_STAGE_INC(1),
            M_BSLT(L_STOP_HIGH, 250),
            M_BX(L_IDLE),
    };
    memcpy(p, prog, sizeof prog);
    return sizeof prog / sizeof prog[0];
}

// (also the PC test's: tools/test_ps2_ulp.c)
size_t ps2_ulp_program(ulp_insn_t *p, size_t max, int clk_rtc, int dat_rtc);
size_t ps2_ulp_program(ulp_insn_t *p, size_t max, int clk_rtc, int dat_rtc)
{
    ulp_insn_t tmp[96];
    size_t n = build(tmp, RTC_GPIO_IN_NEXT_S + clk_rtc, RTC_GPIO_IN_NEXT_S + dat_rtc);
    if (n > max) return 0;
    memcpy(p, tmp, n * sizeof tmp[0]);
    return n;
}

#ifndef PS2ULP_HOST_TEST
static void line_input(int g)
{
    rtc_gpio_set_direction(g, RTC_GPIO_MODE_INPUT_ONLY);
}

static void line_od(int g, int level)
{
    rtc_gpio_set_level(g, level);
    rtc_gpio_set_direction(g, RTC_GPIO_MODE_INPUT_OUTPUT_OD);
}

bool ps2_ulp_start(int clk, int dat)
{
    clk_gpio = clk;
    dat_gpio = dat;
    const int clk_rtc = rtc_io_number_get(clk), dat_rtc = rtc_io_number_get(dat);
    if (clk_rtc < 0 || dat_rtc < 0) return false;
    for (int i = 0; i < 2; i++) {
        const int g = i ? dat : clk;
        rtc_gpio_init(g);
        rtc_gpio_pullup_en(g);
        rtc_gpio_pulldown_dis(g);
        line_input(g);
    }
    for (int w = PS2ULP_VARS; w < W_BUF + PS2ULP_RING; w++) RTC_SLOW_MEM[w] = 0;
    tail = 0;
    ulp_insn_t prog[96];
    size_t n = ps2_ulp_program(prog, 96, clk_rtc, dat_rtc);
    if (!n) return false;
    esp_err_t e = ulp_process_macros_and_load(0, prog, &n);
    if (e == ESP_OK) e = ulp_run(0);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "ULP: %s", esp_err_to_name(e));
        return false;
    }
    running = true;
    ESP_LOGI(TAG, "keyboard on the ULP (%u instructions, CLK RTC%d, DATA RTC%d)", (unsigned)n, clk_rtc, dat_rtc);
    return true;
}

bool ps2_ulp_running(void) { return running; }
uint32_t ps2_ulp_beat(void) { return running ? MEM(W_BEAT) : 0; }
void ps2_ulp_counts(uint32_t *ok, uint32_t *bad) { *ok = n_ok, *bad = n_bad; }

int ps2_ulp_get(void)
{
    if (!running) return -1;
    for (;;) {
        const uint32_t head = MEM(W_HEAD);
        if ((uint16_t)(head - tail) == 0) return -1;
        if ((uint16_t)(head - tail) > PS2ULP_RING) tail = (uint16_t)(head - PS2ULP_RING);   // (overrun)
        const uint32_t f = MEM(W_BUF + (tail & RING_MASK));
        tail = (uint16_t)(tail + 1);
        // bit 0 start (0), 1-8 data, 9 odd parity, 10 stop (1)
        const uint32_t ones = (uint32_t)__builtin_popcount((f >> 1) & 0x1ff);
        if ((f & 1) || !(f & 0x400) || !(ones & 1)) {
            n_bad++;
            continue;
        }
        n_ok++;
        return (int)((f >> 1) & 0xff);
    }
}

// Waits (busy) for CLK to read `level`; false after `us`
static bool clk_wait(int level, int us)
{
    const int64_t until = esp_timer_get_time() + us;
    while (rtc_gpio_get_level(clk_gpio) != level)
        if (esp_timer_get_time() > until) return false;
    return true;
}

bool ps2_ulp_send(uint8_t b)
{
    if (!running) return false;
    // the ULP off the lines (it finishes a frame first)
    RTC_SLOW_MEM[W_PAUSED] = 0;
    RTC_SLOW_MEM[W_PAUSE] = 1;
    const int64_t until = esp_timer_get_time() + 20000;
    while (!MEM(W_PAUSED) && esp_timer_get_time() < until) vTaskDelay(1);
    bool ok = false;
    if (MEM(W_PAUSED)) {
        int ones = 0;
        for (int i = 0; i < 8; i++) ones += (b >> i) & 1;
        const int parity = (ones & 1) ? 0 : 1;
        line_od(clk_gpio, 0);               // inhibit
        esp_rom_delay_us(150);
        line_od(dat_gpio, 0);               // request to send: the start bit
        esp_rom_delay_us(10);
        line_input(clk_gpio);               // the device clocks now (within 15 ms)
        static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
        bool clocked = clk_wait(0, 15000);
        if (clocked) {
            // the data change while CLK is low, the device reads them as it rises
            portENTER_CRITICAL(&mux);
            for (int i = 0; i < 10 && clocked; i++) {
                const int bit = i < 8 ? (b >> i) & 1 : i == 8 ? parity : 1;
                if (bit) line_input(dat_gpio);
                else line_od(dat_gpio, 0);
                clocked = clk_wait(1, 2000) && clk_wait(0, 2000);
            }
            // the 11th clock: the device's acknowledgement (DATA low)
            if (clocked) ok = rtc_gpio_get_level(dat_gpio) == 0;
            portEXIT_CRITICAL(&mux);
            clk_wait(1, 2000);
        }
        line_input(dat_gpio);
        line_input(clk_gpio);
    }
    RTC_SLOW_MEM[W_PAUSE] = 0;
    return ok;
}
#endif
