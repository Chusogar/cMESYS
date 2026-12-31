// ql_cyd.c - Sinclair QL on the ESP32 CYD. Core: ql_core.c (C port of
// dsp-cpp's ql driver).
//
//   Core 1 : 68008 (Musashi) + 8749 IPC + ZX8302 + microdrives, speaker -> DAC GPIO26
//   Core 0 : ZX8301 picture -> ST7789 (only the lines written), XPT2046 touch,
//            Nunchuk, BOOT button, serial keyboard
//
// Landscape 320x240. The 512x256 picture is shown whole (scaled with
// averaging, VIEW = FIT) or at 1:1 (VIEW = left / right 320 columns).
//
// Controls: the touch screen in 4x3 invisible zones (shown at start; hold
// VIEW for a second to see them again):
//     MDV   | F1    | F2    | VIEW
//     LEFT  | UP    | DOWN  | RIGHT
//     ESC   | SPACE | ENTER | F3
// MDV short tap (or BOOT): mount / unmount the current cartridge in mdv1.
// MDV long-press: cartridge menu (microSD .mdv / .win / .img list, firmware,
// eject); a .win is win1_ and an .img flp1_ (ql_windev.h), read from the
// card. The VGA32 (PSRAM): 896 KB.
// The red LED shows the microdrive motor. Nunchuk: stick = cursor keys,
// Z = ENTER, C = SPACE, C+Z = ESC. Serial (115200): type on the QL keyboard.
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"
#include "esp_log.h"
#include "cyd.h"
#include "m68k.h"
#include "dac_audio.h"
#include "nunchuk.h"
#include "ql_core.h"
#include "ql_cart_host.h"
#include "ql_windev.h"
#include "ql_sd.h"
#include "ql_view.h"
#include "rom_data.h"

static volatile uint32_t diag_emu_frames, diag_vid_frames;
static const char *TAG = "ql";

// ----------------------------------------------------------------------------
// Shared state
// ----------------------------------------------------------------------------
static volatile int view = QL_VIEW_FIT;
static volatile uint8_t in_keys[8];          // QL matrix from the input task
static volatile bool mount_req;               // MDV / BOOT short press
static volatile bool cart_menu_req;           // MDV long-press: SD / firmware menu
static volatile bool help_req;                // show the zones
static volatile bool full_redraw;
static char toast[40];
static volatile int64_t toast_until;
static portMUX_TYPE dirty_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t dirty_rows[8];                // source rows written (256 bits)
static SemaphoreHandle_t frame_ready;
static volatile uint32_t frames_shown, video_busy_us;

static void show_toast(const char *s)
{
    strncpy(toast, s, sizeof toast - 1);
    toast_until = esp_timer_get_time() + 2000000;
}

// ----------------------------------------------------------------------------
// Input
// ----------------------------------------------------------------------------
enum { Z_MDV = -1, Z_VIEW = -2 };
static const int zone_key[3][4] = {
    { Z_MDV,   QLK_F1,    QLK_F2,    Z_VIEW },
    { QLK_LEFT, QLK_UP,   QLK_DOWN,  QLK_RIGHT },
    { QLK_ESC, QLK_SPACE, QLK_ENTER, QLK_F3 },
};
static const char *zone_label[3][4] = {
    { "MDV", "F1", "F2", "VIEW" },
    { "LEFT", "UP", "DOWN", "RIGHT" },
    { "ESC", "SPACE", "ENTER", "F3" },
};

static void draw_help(void)
{
    fill_rect(0, 0, 320, 240, C_BLACK);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) {
            int x = c * 80, y = r * 80;
            uint16_t bg = zone_key[r][c] == Z_MDV ? rgb565(140, 30, 30) :
                          zone_key[r][c] == Z_VIEW ? rgb565(30, 110, 40) :
                          r == 1 ? C_DGREY : rgb565(20, 60, 140);
            fill_rect(x + 1, y + 1, 78, 78, bg);
            draw_text_c(x + 40, y + 36, zone_label[r][c], 1, C_WHITE, bg);
        }
    draw_text_c(160, 4, "SINCLAIR QL - TOUCH ZONES", 1, C_YELLOW, C_DGREY);
    char s[48];
    snprintf(s, sizeof s, "MDV: %s (hold=menu)", ql_cart_loaded(0) ? ql_cart_host_name() :
             (ql_mdv_image ? ql_mdv_name : "(none)"));
    draw_text_c(160, 230, s, 1, C_YELLOW, C_DGREY);
    lcd_flush();
}

// The WIN device's reads (ql_windev.h) from a file on the card
static int win_read(void *user, uint32_t off, void *dst, uint32_t len)
{
    return ql_sd_file_read((ql_sd_file *)user, off, (uint8_t *)dst, len) ? 0 : -1;
}

// Cartridge picker (microSD + firmware). Runs on the video task.
static void run_cart_menu(void)
{
    static ql_sd_entry files[QL_SD_MAX_FILES];      // (2.5 KB: not on the 4 KB task stack)
    int nfiles = 0;
    bool sd_ok = ql_sd_mount();
    static const char *const kExts[] = { ".mdv", ".win", ".img", NULL };
    if (sd_ok) nfiles = ql_sd_list_ext(files, QL_SD_MAX_FILES, kExts);
    // items: [0..nfiles) SD files, then firmware, eject, close
    int n = nfiles + 3;
    int sel = 0, scroll = 0;
    const int visible = 8;
    for (;;) {
        fill_rect(0, 0, 320, 240, C_BLACK);
        draw_text_c(160, 4, "CARTRIDGE (mdv1)", 1, C_YELLOW, C_BLACK);
        char cur[48];
        snprintf(cur, sizeof cur, "Now: %s", ql_cart_loaded(0) ? ql_cart_host_name() : "(empty)");
        draw_text_c(160, 16, cur, 1, C_CYAN, C_BLACK);
        if (!sd_ok) {
            char e[64];
            snprintf(e, sizeof e, "No SD card (FAT32): %.36s", ql_sd_error());
            draw_text_c(160, 28, e, 1, C_RED, C_BLACK);
        }
        else if (!nfiles) draw_text_c(160, 28, "No .mdv / .win / .img in SD /mdv", 1, C_GREY, C_BLACK);
        else draw_text_c(160, 28, "SD: tap a .mdv / .win / .img", 1, C_GREY, C_BLACK);

        if (sel < scroll) scroll = sel;
        if (sel >= scroll + visible) scroll = sel - visible + 1;
        for (int i = 0; i < visible; i++) {
            int idx = scroll + i;
            if (idx >= n) break;
            char label[40];
            if (idx < nfiles) snprintf(label, sizeof label, "%.36s", files[idx].name);
            else if (idx == nfiles) snprintf(label, sizeof label, "Firmware: %.24s",
                                            ql_mdv_image ? ql_mdv_name : "(none)");
            else if (idx == nfiles + 1) snprintf(label, sizeof label, "Eject mdv1");
            else snprintf(label, sizeof label, "Close");
            uint16_t bg = (idx == sel) ? rgb565(40, 90, 160) : C_DGREY;
            fill_rect(20, 44 + i * 22, 280, 20, bg);
            draw_text(28, 48 + i * 22, label, 1, C_WHITE, bg);
        }
        draw_text_c(160, 228, "UP/DOWN select  ENTER load  ESC close", 1, C_YELLOW, C_BLACK);
        lcd_flush();

        // Wait for a tap (or nunchuk / serial is not wired here — touch only)
        int x = 0, y = 0;
        while (!touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
        int row = (y - 44) / 22;
        if (y >= 44 && row >= 0 && row < visible) {
            int idx = scroll + row;
            if (idx >= n) {
                while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            sel = idx;
            while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
            const char *nm = files[sel < nfiles ? sel : 0].name;
            const size_t nl = strlen(nm);
            if (sel < nfiles && nl > 4 && strcasecmp(nm + nl - 4, ".win") == 0) {
                // a QXL.WIN: win1_, read from the card as it is used
                static ql_sd_file *winf;
                size_t size = 0;
                ql_sd_file *f = ql_sd_file_open(nm, &size);
                if (f && ql_cart_host_load_win(win_read, f, (uint32_t)size, nm)) {
                    if (winf) ql_sd_file_close(winf);
                    winf = f;
                    show_toast(nm);
                } else {
                    if (f) ql_sd_file_close(f);
                    show_toast("Not a QXL.WIN");
                    continue;
                }
            } else if (sel < nfiles && nl > 4 && strcasecmp(nm + nl - 4, ".img") == 0) {
                // a floppy disk: flp1_ (booted, or a disk change), read from the card
                static ql_sd_file *flpf;
                size_t size = 0;
                ql_sd_file *f = ql_sd_file_open(nm, &size);
                if (f && ql_cart_host_load_flp(win_read, f, (uint32_t)size, nm)) {
                    if (flpf) ql_sd_file_close(flpf);
                    flpf = f;
                    show_toast(nm);
                } else {
                    if (f) ql_sd_file_close(f);
                    show_toast("Not a QL floppy disk");
                    continue;
                }
            } else if (sel < nfiles) {
                if (ql_sd_open(files[sel].name) &&
                    ql_cart_host_load_reader(ql_sd_read_sector, NULL, files[sel].name)) {
                    show_toast(files[sel].name);
                } else {
                    show_toast("SD load failed");
                    ql_sd_close();
                    continue;
                }
            } else if (sel == nfiles) {
                ql_sd_close();
                if (!ql_cart_host_firmware()) { show_toast("No firmware cart"); continue; }
                show_toast(ql_mdv_name);
            } else if (sel == nfiles + 1) {
                ql_sd_close();
                ql_cart_host_eject();
                show_toast("MDV1: EJECTED");
            }
            full_redraw = true;
            return;
        } else if (y > 220) {
            while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
            full_redraw = true;
            return;
        } else {
            while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

// Serial typing: a queue of keys, each held ~100 ms (modifiers first)
typedef struct { uint8_t key, shift, ctrl; } typed_t;
static typed_t tq[64];
static int tq_head, tq_tail;

static void type_key(int key, bool shift, bool ctrl)
{
    int n = (tq_tail + 1) & 63;
    if (n == tq_head) return;
    tq[tq_tail] = (typed_t){ (uint8_t)key, shift, ctrl };
    tq_tail = n;
}

static void type_char(uint8_t ch)
{
    static const char *const unshifted = "1234567890-=[];'\\,./`";
    static const char *const shifted   = "!@#$%^&*()_+{}:\"|<>?~";
    static const uint8_t sym_key[] = {
        QLK_1, QLK_2, QLK_3, QLK_4, QLK_5, QLK_6, QLK_7, QLK_8, QLK_9, QLK_0, QLK_MINUS, QLK_EQUALS,
        QLK_LBRACKET, QLK_RBRACKET, QLK_SEMICOLON, QLK_QUOTE, QLK_BACKSLASH, QLK_COMMA, QLK_PERIOD,
        QLK_SLASH, QLK_POUND,
    };
    static const uint8_t letter_key[26] = {
        QLK_A, QLK_B, QLK_C, QLK_D, QLK_E, QLK_F, QLK_G, QLK_H, QLK_I, QLK_J, QLK_K, QLK_L, QLK_M,
        QLK_N, QLK_O, QLK_P, QLK_Q, QLK_R, QLK_S, QLK_T, QLK_U, QLK_V, QLK_W, QLK_X, QLK_Y, QLK_Z,
    };
    if (ch >= 'a' && ch <= 'z') { type_key(letter_key[ch - 'a'], false, false); return; }
    if (ch >= 'A' && ch <= 'Z') { type_key(letter_key[ch - 'A'], true, false); return; }
    if (ch == '\r' || ch == '\n') { type_key(QLK_ENTER, false, false); return; }
    if (ch == ' ') { type_key(QLK_SPACE, false, false); return; }
    if (ch == '\t') { type_key(QLK_TAB, false, false); return; }
    if (ch == 8 || ch == 127) { type_key(QLK_LEFT, false, true); return; }
    const char *p = strchr(unshifted, ch);
    if (p && ch) { type_key(sym_key[p - unshifted], false, false); return; }
    p = strchr(shifted, ch);
    if (p && ch) type_key(sym_key[p - shifted], true, false);
}

static void input_task(void *arg)
{
    nunchuk_init(NUNCHUK_SDA, NUNCHUK_SCL);
    uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    bool boot_was = false, touch_was = false;
    int touch_zone = 0;
    int64_t touch_t0 = 0, esc_t = 0;
    int esc = 0;                                  // 0, 1 after ESC, 2 after ESC [, 3 after ESC O
    int typing = 0;                               // ticks into the current typed key
    for (;;) {
        uint8_t k[8] = {0};
        int64_t now = esp_timer_get_time();
#define PRESS(code) (k[(code) >> 3] |= (uint8_t)(1u << ((code) & 7)))
        // touch
        int x, y;
        bool t = touch_get(&x, &y);
        if (t) {
            int c = x / 80, r = y / 80;
            if (c > 3) c = 3;
            if (r > 2) r = 2;
            if (c < 0) c = 0;
            if (r < 0) r = 0;
            int z = zone_key[r][c];
            if (!touch_was) {
                touch_zone = z;
                touch_t0 = now;
            }
            if (touch_zone >= 0) PRESS(touch_zone);
            if (touch_zone == Z_VIEW && now - touch_t0 > 800000 && !help_req) {
                help_req = true;
                touch_zone = -3;                  // used up
            }
            if (touch_zone == Z_MDV && now - touch_t0 > 800000 && !cart_menu_req) {
                cart_menu_req = true;
                touch_zone = -3;
            }
        } else if (touch_was && touch_zone == Z_VIEW) {
            view = (view + 1) % QL_VIEW_N;
            full_redraw = true;
            show_toast(view == QL_VIEW_FIT ? "VIEW: FIT" : view == QL_VIEW_LEFT ? "VIEW: 1:1 LEFT" : "VIEW: 1:1 RIGHT");
        } else if (touch_was && touch_zone == Z_MDV) {
            mount_req = true;                     // short tap
        }
        touch_was = t;
        // BOOT button: short = toggle, long = menu
        bool boot = gpio_get_level(PIN_BOOT_BTN) == 0;
        static int64_t boot_t0;
        if (boot && !boot_was) boot_t0 = now;
        if (boot && boot_was && now - boot_t0 > 800000 && !cart_menu_req) {
            cart_menu_req = true;
            boot_t0 = now + 10000000;             // don't re-trigger
        }
        if (!boot && boot_was && now - boot_t0 < 800000) mount_req = true;
        boot_was = boot;
        // Nunchuk
        nunchuk_t nc;
        if (nunchuk_read(&nc) && nc.ok) {
            if (nc_left(&nc)) PRESS(QLK_LEFT);
            if (nc_right(&nc)) PRESS(QLK_RIGHT);
            if (nc_up(&nc)) PRESS(QLK_UP);
            if (nc_down(&nc)) PRESS(QLK_DOWN);
            if (nc.c && nc.z) PRESS(QLK_ESC);
            else if (nc.z) PRESS(QLK_ENTER);
            else if (nc.c) PRESS(QLK_SPACE);
        }
        // serial
        uint8_t ch;
        while (uart_read_bytes(UART_NUM_0, &ch, 1, 0) == 1) {
            if (esc == 1) {
                if (ch == '[') { esc = 2; continue; }
                if (ch == 'O') { esc = 3; continue; }
                type_key(QLK_ESC, false, false);
                esc = 0;
            } else if (esc == 2 || esc == 3) {
                static const uint8_t arrows[4] = { QLK_UP, QLK_DOWN, QLK_RIGHT, QLK_LEFT };
                static const uint8_t fkeys[4] = { QLK_F1, QLK_F2, QLK_F3, QLK_F4 };
                if (esc == 2 && ch >= 'A' && ch <= 'D') type_key(arrows[ch - 'A'], false, false);
                if (esc == 3 && ch >= 'P' && ch <= 'S') type_key(fkeys[ch - 'P'], false, false);
                if (ch >= 0x40 && ch <= 0x7e) esc = 0;   // end of the sequence
                continue;
            }
            if (ch == 0x1b) { esc = 1; esc_t = now; continue; }
            type_char(ch);
        }
        if (esc == 1 && now - esc_t > 60000) { type_key(QLK_ESC, false, false); esc = 0; }
        if (tq_head != tq_tail) {
            const typed_t *e = &tq[tq_head];
            if (e->shift) PRESS(QLK_SHIFT);
            if (e->ctrl) PRESS(QLK_CTRL);
            if (typing >= 4 && typing < 14) PRESS(e->key);
            if (++typing >= 20) { typing = 0; tq_head = (tq_head + 1) & 63; }
        }
#undef PRESS
#ifdef CYD_HEADLESS_TEST
        memset(k, 0, sizeof k);                   // QEMU reads all GPIOs as 0 ("pressed")
#endif
        for (int i = 0; i < 8; i++) in_keys[i] = k[i];
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// ----------------------------------------------------------------------------
// Video (core 0)
// ----------------------------------------------------------------------------
static void render_band(int y0, int v)
{
    uint16_t *buf = lcd_get_buf();
    for (int dy = 0; dy < BAND; dy++) ql_view_row(v, y0 + dy, buf + dy * 320);
    lcd_blit(0, y0, 320, BAND, buf);
}

static void video_task(void *arg)
{
    bool toast_shown = false;
    uint8_t last_ctrl = 0xff;
    for (;;) {
        xSemaphoreTake(frame_ready, portMAX_DELAY);
        int64_t tv = esp_timer_get_time();
        if (help_req) {
            draw_help();
            int x, y;
            while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
            int64_t until = esp_timer_get_time() + 8000000;
            while (!touch_get(&x, &y) && esp_timer_get_time() < until) vTaskDelay(pdMS_TO_TICKS(20));
            while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
            help_req = false;
            full_redraw = true;
        }
        if (cart_menu_req) {
            run_cart_menu();
            cart_menu_req = false;
            full_redraw = true;
        }
        uint32_t rows[8];
        portENTER_CRITICAL(&dirty_mux);
        memcpy(rows, dirty_rows, sizeof rows);
        memset(dirty_rows, 0, sizeof dirty_rows);
        portEXIT_CRITICAL(&dirty_mux);
        const uint8_t *scr = ql_screen();
        uint8_t ctrl = ql_video_control();
        bool flash = ql_flash();
        bool all = full_redraw || ctrl != last_ctrl;
        full_redraw = false;
        last_ctrl = ctrl;
        int64_t now = esp_timer_get_time();
        bool toast_on = now < toast_until;
        if (toast_shown && !toast_on) all = true;      // take the toast off
        int v = view;
        ql_view_begin(scr, ctrl, flash);
        for (int y0 = 0; y0 < 240; y0 += BAND) {
            int lo, hi;
            ql_view_src_rows(v, y0, y0 + BAND - 1, &lo, &hi);
            bool d = all;
            for (int s = lo; s <= hi && !d; s++) d = (rows[s >> 5] >> (s & 31)) & 1;
            if (d) render_band(y0, v);
        }
        if (toast_on) {
            int w = (int)strlen(toast) * 6 + 12;
            fill_rect(160 - w / 2, 4, w, 16, rgb565(140, 30, 30));
            draw_text_c(160, 8, toast, 1, C_WHITE, rgb565(140, 30, 30));
            lcd_flush();
        }
        toast_shown = toast_on;
        frames_shown++;
        diag_vid_frames++;
        video_busy_us += (uint32_t)(esp_timer_get_time() - tv);
    }
}

// ----------------------------------------------------------------------------
// Emulation + audio (core 1)
// ----------------------------------------------------------------------------
#ifdef CYD_HEADLESS_TEST
static uint32_t screen_hash(void)
{
    const uint8_t *s = ql_screen();
    uint32_t h = 2166136261u;
    for (int i = 0; i < 0x8000; i++) h = (h ^ s[i]) * 16777619u;
    return h;
}
#endif

static void emu_task(void *arg)
{
    static uint8_t a8[QL_AUDIO_MAX];
    static const int gain_shift[5] = { 0, 7, 6, 5, 4 };
    int64_t stat_t = esp_timer_get_time();
    uint32_t stat_frames = 0, stat_busy = 0, fno = 0;
    bool motor_led = false;

    for (;;) {
        fno++;
        bool req = mount_req;
        mount_req = false;
#ifdef CYD_HEADLESS_TEST
        req = fno == 5;                  // (the BOOT button reads as pressed in QEMU)
#endif
        if (req) {
            bool was = ql_cart_loaded(0);
            ql_cart_host_toggle();
            char s[40];
            if (ql_cart_loaded(0)) snprintf(s, sizeof s, "MDV1: %.24s", ql_cart_host_name());
            else if (was) snprintf(s, sizeof s, "MDV1: EJECTED");
            else snprintf(s, sizeof s, "NO CARTRIDGE");
            show_toast(s);
            ESP_LOGI(TAG, "%s", s);
        }
        ql_keys_clear();
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 8; b++)
                if (in_keys[r] & (1 << b)) ql_key(QL_KEY(r, b), true);

        int64_t t0 = esp_timer_get_time();
        const int16_t *pcm;
        int n = ql_run_frame(&pcm);
        int sh = gain_shift[cyd_cfg.volume % 5];
        for (int i = 0; i < n; i++) {
            int v = sh ? 128 + (pcm[i] >> sh) : 128;
            a8[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        stat_busy += (uint32_t)(esp_timer_get_time() - t0);
        stat_frames++;
        diag_emu_frames++;

        uint32_t rows[8];
        ql_take_dirty_rows(rows);
        portENTER_CRITICAL(&dirty_mux);
        for (int i = 0; i < 8; i++) dirty_rows[i] |= rows[i];
        portEXIT_CRITICAL(&dirty_mux);
        xSemaphoreGive(frame_ready);

        bool m = ql_cart_motor(0) || ql_cart_motor(1);
        if (m != motor_led) {
            motor_led = m;
            gpio_set_level(PIN_LED_R, m ? 0 : 1);
        }
#ifdef CYD_HEADLESS_TEST
        if (fno % 300 == 0) ESP_LOGI(TAG, "HASH frame %u %08x", (unsigned)fno, (unsigned)screen_hash());
#endif
        dac_audio_push(a8, n);           // blocks while the ring is full: paces at the audio rate

        int64_t now = esp_timer_get_time();
        if (now - stat_t >= 5000000) {
            ESP_LOGI(TAG, "emu %.1f fps (cpu1 %.0f%%), video %.0f%%, shown %.1f fps, %s q=%u, mdv %s, heap %u",
                     stat_frames * 1e6 / (double)(now - stat_t), 100.0 * stat_busy / (double)(now - stat_t),
                     100.0 * video_busy_us / (double)(now - stat_t), frames_shown * 1e6 / (double)(now - stat_t),
                     dac_audio_ok() ? "dac ok" : "dac OFF", (unsigned)dac_audio_queued(),
                     ql_cart_loaded(0) ? (motor_led ? "run" : "in") : "out",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            stat_t = now; stat_frames = 0; stat_busy = 0; frames_shown = 0; video_busy_us = 0;
        }
    }
}

static void *must_alloc(size_t n, const char *what)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) {
        ESP_LOGE(TAG, "no memory for %s (%u bytes, largest block %u)", what, (unsigned)n,
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        abort();
    }
    return p;
}

void app_main(void)
{
    static const cyd_game_t info = { "ql", "SINCLAIR QL", "MDV: CART / HOLD=SD", {255, 60, 60} };
    cyd_boot(&info);

    uint8_t *ram[QL_RAM_BLOCKS];
#if CONFIG_SPIRAM
    // the TTGO VGA32: its framebuffer leaves no room for the 4 blocks in the
    // internal RAM; those that do not fit go to the PSRAM, the busiest first
    // inside (1: QDOS's system variables at $28000; 0: the screen)
    static const int order[QL_RAM_BLOCKS] = {1, 0, 2, 3};
    for (int k = 0; k < QL_RAM_BLOCKS; k++) {
        const int i = order[k];
        ram[i] = heap_caps_malloc(0x8000, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!ram[i]) ram[i] = heap_caps_malloc(0x8000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!ram[i]) ram[i] = must_alloc(0x8000, "RAM");
        memset(ram[i], 0, 0x8000);
        ESP_LOGI(TAG, "RAM $%05X: %s", 0x20000 + i * 0x8000, esp_ptr_external_ram(ram[i]) ? "PSRAM" : "internal");
    }
#else
    for (int i = 0; i < QL_RAM_BLOCKS; i++) {
        ram[i] = must_alloc(0x8000, "RAM");
        memset(ram[i], 0, 0x8000);
    }
#endif
    if (!ql_rom_load()) cyd_rom_error();
    ql_init(ql_rom, ql_ipc_rom, ram, 0);
#if CONFIG_SPIRAM
    // the TTGO VGA32's PSRAM: a 768 KB expansion (an 896 KB QL)
    uint8_t *xram = (uint8_t *)heap_caps_calloc(1, QL_XRAM_896K, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (xram) ql_set_ram_expansion(xram, QL_XRAM_896K);
#endif
    ql_windev_install();                          // win1_ / flp1_: from the card
    ql_view_init(rgb565);

#if !defined(CYD_HEADLESS_TEST) || defined(CYD_QEMU_FULL)
    cyd_display_start(true);
#else
    cyd_display_start(false);
#endif
#ifndef CYD_HEADLESS_TEST
    cyd_setup_ui();
#endif
    set_landscape(true);
#ifndef CYD_HEADLESS_TEST
    draw_help();
    {
        int x, y;
        int64_t until = esp_timer_get_time() + 5000000;
        while (!touch_get(&x, &y) && esp_timer_get_time() < until) vTaskDelay(pdMS_TO_TICKS(20));
        while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
    }
#endif
    fill_rect(0, 0, 320, 240, C_BLACK);
    lcd_flush();
    full_redraw = true;

    dac_audio_set_rate(QL_AUDIO_RATE);
#if !defined(CYD_HEADLESS_TEST) || defined(CYD_QEMU_DAC)
    dac_audio_start(QL_AUDIO_RATE);
#endif
    frame_ready = xSemaphoreCreateBinary();
    ESP_LOGI(TAG, "cartridge: %s, free internal heap: %u (largest %u)", ql_mdv_image ? ql_mdv_name : "none",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));

    if (xTaskCreatePinnedToCore(input_task, "input", 4096, NULL, 4, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "task input not created (heap %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    if (xTaskCreatePinnedToCore(video_task, "video", 6144, NULL, 6, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "task video not created (heap %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    if (xTaskCreatePinnedToCore(emu_task, "emu", 8192, NULL, 10, NULL, 1) != pdPASS)
        ESP_LOGE(TAG, "task emu not created (heap %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
#ifdef CYD_DIAG
    // Diagnostics on the screen for the first 60 s: frames emulated / shown, 68000 PC
    for (int i = 0; i < 120; i++) {
        char l[64], l2[64];
        snprintf(l, sizeof l, "T%d E%u V%u PC%06X H%u", i, (unsigned)diag_emu_frames, (unsigned)diag_vid_frames,
                 (unsigned)m68k_get_reg(NULL, M68K_REG_PC), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        snprintf(l2, sizeof l2, "S%u I%03X", (unsigned)ql_diag_slices, (unsigned)ql_ipc_pc());
        draw_text(0, 0, l, 1, C_YELLOW, C_BLACK);
        draw_text(0, 10, l2, 1, C_YELLOW, C_BLACK);
        ESP_LOGI(TAG, "diag %s %s", l, l2);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
#endif
}
