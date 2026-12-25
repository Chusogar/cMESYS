// pico_kit.c - the RP2350-PiZero frontends' port (ports/rp2040-pizero/
// pico_port.h) on the cMESYS ESP32-S3 kit: the computers that need megabytes
// of RAM (Amiga, Atari ST, Apple IIGS, Macintosh Plus and II, Spectrum Next,
// SAM Coupé) run their *_pico.c frontends unchanged, their RAM and disks in
// the kit's 8 MB PSRAM. (ports/esp32-vga32/pico_vga32.c, on the kit's LCD,
// USB keyboard / mouse and buttons.)
//
//   the frontend's main() : a task on core 1 (the emulation)
//   the picture           : a task on core 0 asks the frontend's render
//                           callback for bands of rows after each frame (or
//                           draws the on-screen text, the media menu)
//   the keyboard          : the USB keyboard as HID usages (kit_key), the
//                           USB mouse's motion; the buttons as a gamepad
//   the sound             : the I2S amplifier (dac_audio API, the
//                           settings' volume), which paces the emulation
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cyd.h"
#include "kit_input.h"
#include "dac_audio.h"
#include "pico_port.h"

static const char *TAG = "pico_kit";

static pico_port_cfg cfg;
static bool early_done, opened;
static SemaphoreHandle_t frame_ready;

// ----------------------------------------------------------------------------
// The on-screen text (5x7 font in 6x8 cells: 52 x 30 over 312 x 240)
// ----------------------------------------------------------------------------
static char osd[PICO_OSD_ROWS][PICO_OSD_COLS + 1];
static bool osd_hi[PICO_OSD_ROWS];
static volatile bool osd_on, osd_dirty;
static char toast[PICO_OSD_COLS + 1];
static volatile int64_t toast_until;

void pico_osd_show(bool on)
{
    osd_on = on;
    osd_dirty = true;
    if (frame_ready) xSemaphoreGive(frame_ready);
}

void pico_osd_clear(void)
{
    memset(osd, 0, sizeof osd);
    memset(osd_hi, 0, sizeof osd_hi);
    osd_dirty = true;
}

void pico_osd_text(int row, const char *text, bool highlight)
{
    if (row < 0 || row >= PICO_OSD_ROWS) return;
    snprintf(osd[row], sizeof osd[row], "%s", text);
    osd_hi[row] = highlight;
    osd_dirty = true;
}

void pico_osd_list(const char *title, const char *const *items, int n, int sel, const char *help)
{
    pico_osd_clear();
    pico_osd_text(0, title, true);
    const int rows = PICO_OSD_ROWS - 4;     // (title, a blank line; a blank line, help)
    int top = sel - rows / 2;
    if (top > n - rows) top = n - rows;
    if (top < 0) top = 0;
    for (int i = 0; i < rows && top + i < n; i++) {
        char line[PICO_OSD_COLS + 1];
        snprintf(line, sizeof line, "%s%s", top + i == sel ? "> " : "  ", items[top + i]);
        for (char *c = line; *c; c++)
            if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
        pico_osd_text(2 + i, line, top + i == sel);
    }
    pico_osd_text(PICO_OSD_ROWS - 1, help, false);
    if (frame_ready) xSemaphoreGive(frame_ready);
}

void pico_osd_toast(const char *text, int ms)
{
    snprintf(toast, sizeof toast, "%s", text);
    toast_until = esp_timer_get_time() + (int64_t)ms * 1000;
}

static void draw_osd(void)
{
    fill_rect(0, 0, 320, 240, C_BLACK);
    for (int r = 0; r < PICO_OSD_ROWS; r++) {
        if (!osd[r][0] && !osd_hi[r]) continue;
        const uint16_t bg = osd_hi[r] ? rgb565(0, 70, 140) : C_BLACK;
        if (osd_hi[r]) fill_rect(0, r * 8, 320, 8, bg);
        draw_text(4, r * 8, osd[r], 1, C_WHITE, bg);
    }
}

// ----------------------------------------------------------------------------
// The picture
// ----------------------------------------------------------------------------
static void video_task(void *arg)
{
    (void)arg;
    bool osd_was = false, toast_was = false;
    for (;;) {
        xSemaphoreTake(frame_ready, pdMS_TO_TICKS(50));
        if (osd_on) {
            if (osd_dirty || !osd_was) {
                osd_dirty = false;
                draw_osd();
            }
            osd_was = true;
            continue;
        }
        osd_was = false;
        for (int y0 = 0; y0 < PICO_H; y0 += BAND) {
            uint16_t *buf = lcd_get_buf();
            const int n = PICO_H - y0 < BAND ? PICO_H - y0 : BAND;
            if (cfg.render) cfg.render(cfg.user, y0, n, buf);
            else memset(buf, 0, (size_t)n * PICO_W * 2);
            for (int i = 0; i < n * PICO_W; i++) buf[i] = (uint16_t)(buf[i] >> 8 | buf[i] << 8);   // (the panel's order)
            lcd_blit(0, y0, PICO_W, n, buf);
        }
        const bool toast_on = esp_timer_get_time() < toast_until;
        if (toast_on) {
            const int w = (int)strlen(toast) * 6 + 12;
            fill_rect(160 - w / 2, 4, w, 16, rgb565(140, 30, 30));
            draw_text_c(160, 8, toast, 1, C_WHITE, rgb565(140, 30, 30));
        }
        toast_was = toast_on;
        (void)toast_was;
    }
}

// ----------------------------------------------------------------------------
// The port
// ----------------------------------------------------------------------------
void pico_port_early(void)
{
    if (early_done) return;
    early_done = true;
    static cyd_game_t info;
    info.nvs_ns = "pico_kit";
    info.title = cfg.title ? cfg.title : "cMESYS";
    info.title_rgb[0] = 140, info.title_rgb[1] = 200, info.title_rgb[2] = 255;
    cyd_boot(&info);
}

void pico_port_open(const pico_port_cfg *c)
{
    cfg = *c;
    pico_port_early();
    if (opened) return;
    opened = true;
    cyd_display_start(true);
    cyd_setup_ui();                         // (held SELECT: the settings)
    set_landscape(true);
    cyd_mouse_raw(true);                    // (the mouse is the machine's)
    fill_rect(0, 0, 320, 240, C_BLACK);
    lcd_flush();
    const uint32_t rate = cfg.audio_rate > 0 ? (uint32_t)cfg.audio_rate : 22050;
    dac_audio_set_rate(rate);
    if (cfg.audio_rate > 0) dac_audio_start(rate);
    frame_ready = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(video_task, "video", 6144, NULL, 6, NULL, 0);
    ESP_LOGI(TAG, "%s: internal %u, PSRAM %u free", cfg.title, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void pico_port_rom_error(void)
{
    if (!opened) {
        pico_port_early();
        cyd_display_start(true);
    }
    cyd_rom_error();
}

void pico_port_run(void (*fn)(void))
{
    fn();
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}

bool pico_port_poll(void) { return false; }

uint32_t pico_port_keys(void)
{
    uint32_t k = kit_pad();
    if (kit_key(0x52)) k |= SP_UP;
    if (kit_key(0x51)) k |= SP_DOWN;
    if (kit_key(0x50)) k |= SP_LEFT;
    if (kit_key(0x4f)) k |= SP_RIGHT;
    if (!cfg.computer) {
        if (kit_key(0x22)) k |= SP_COIN1;
        if (kit_key(0x23)) k |= SP_COIN2;
        if (kit_key(0x1e)) k |= SP_START1;
        if (kit_key(0x1f)) k |= SP_START2;
        if (kit_key(0x1d) || kit_key(0xe0)) k |= SP_B1;
        if (kit_key(0x1b) || kit_key(0xe2)) k |= SP_B2;
        if (kit_key(0x06) || kit_key(0x2c)) k |= SP_B3;
        if (kit_key(0x19) || kit_key(0xe1)) k |= SP_B4;
    }
    return k;
}

uint32_t pico_port_pad(void) { return kit_pad(); }      // (the kit's buttons)

uint32_t pico_port_mouse(int *dx, int *dy) { return kit_mouse_motion(dx, dy); }

bool pico_port_key(int usage) { return kit_key(usage); }
int pico_port_next_press(void) { return kit_next_press(); }

void pico_port_audio(const int16_t *samples, int n)
{
    static uint8_t a8[2048];
    static const int gain_shift[5] = { 0, 7, 6, 5, 4 };
    const int sh = gain_shift[cyd_cfg.volume % 5];
    while (n > 0) {
        const int k = n < (int)sizeof a8 ? n : (int)sizeof a8;
        for (int i = 0; i < k; i++) {
            const int v = sh ? 128 + (samples[i] >> sh) : 128;
            a8[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        dac_audio_push(a8, k);              // (waits while the queue is full: the pace)
        samples += k, n -= k;
    }
}

void pico_port_usb_info(char *buf, int n) { kit_usb_info(buf, n); }

void pico_port_mem_info(char *buf, int n)
{
    snprintf(buf, (size_t)n, "FREE: INTERNAL %u KB, PSRAM %u KB", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >> 10),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10));
}

void pico_port_frame_done(void)
{
    static int64_t stat_t, last;
    static uint32_t frames;
    const int64_t now = esp_timer_get_time();
    if (!stat_t) stat_t = now;
    if (cfg.audio_rate <= 0 && cfg.fps > 0) {   // no sound: paced by the clock
        const int64_t period = (int64_t)(1e6 / cfg.fps);
        if (last && now - last < period) vTaskDelay(pdMS_TO_TICKS((period - (now - last)) / 1000 + 1));
        last = esp_timer_get_time();
    }
    if (frame_ready) xSemaphoreGive(frame_ready);
    if ((++frames & 255) == 0) vTaskDelay(1);   // (the idle task: the watchdog)
    if (now - stat_t >= 5000000) {
        ESP_LOGI(TAG, "%s: %.1f fps", cfg.title, frames * 1e6 / (double)(now - stat_t));
        stat_t = now;
        frames = 0;
    }
}

uint64_t pico_port_us(void) { return (uint64_t)esp_timer_get_time(); }

// The frontend's main() (built with -Dmain=pico_main), on core 1
int pico_main(void);
static void main_task(void *arg)
{
    (void)arg;
    pico_main();
    for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}

void app_main(void)
{
    xTaskCreatePinnedToCore(main_task, "emu", 16384, NULL, 10, NULL, 1);
}
