// zxspec_cyd.c - ZX Spectrum family on the ESP32 CYD.
// Build with -DZX_MODEL=ZX_SPEC48|ZX_SPEC128|ZX_PLUS3|ZX_PENTAGON|ZX_PENTAGON1024|ZX_SCORPION
//
// Media from the SD card (hold MEDIA): .tap .tzx .cdt .csw .pzx .sna .z80
// .rzx .trd .scl .dsk .rom .if2. The menu also toggles TURBO (as dsp-cpp's
// F12: no speed limit, no sound, every 4th frame shown); on the serial
// console F12 (ESC [ 2 4 ~) or Ctrl-T toggles it too, F5 is the magic button.
//
//   Core 1 : Z80 + ULA + tape/AY -> DAC GPIO26
//   Core 0 : 320x240 RGB565 -> ST7789, XPT2046 touch, Nunchuk, BOOT, serial
//
// Without touch (CYD_NO_TOUCH: the Galagino build, ports/esp32-galagino):
//   D-pad + FIRE   the joystick: Cursor (CAPS+5-8), Kempston, Sinclair (6-0)
//                  or QAOP + SPACE, chosen in the media menu (kept in NVS)
//   START          SPACE (START + FIRE: ENTER)
//   COIN tap       the on-screen keyboard (D-pad moves, FIRE presses, CAPS
//                  and SYMBOL stay down for the next key, START = ENTER)
//   COIN hold      the media menu (UP / DOWN, FIRE chooses, COIN closes)
// The media menu takes the Nunchuk / buttons on every board.
//
// Touch zones (hold MEDIA for the SD menu; short tap = tape play/stop):
//     MEDIA | 1    | 2    | HELP
//     LEFT  | UP   | DOWN | RIGHT
//     CAPS  | SPACE| ENTER| FIRE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cyd.h"
#include "dac_audio.h"
#include "nunchuk.h"
#include "zxspec_core.h"
#include "rom_data.h"
#include "zxspec_sd.h"
#include "../../../ports/esp32-cyd/font5x7.h"

#ifndef ZX_MODEL
#define ZX_MODEL ZX_SPEC48
#endif

static const char *TAG = "zxspec";
static zxspec *cpu_m;
static char media_name[40];
static char toast[40];
static volatile int64_t toast_until;
static volatile bool media_menu_req, help_req, tape_toggle_req, full_redraw, turbo, magic_req;
static volatile uint8_t in_keys[8];
static volatile uint8_t in_joy;
// The buttons / Nunchuk and BOOT as the menus read them (input_task)
enum { NAV_UP = 1, NAV_DOWN = 2, NAV_LEFT = 4, NAV_RIGHT = 8, NAV_FIRE = 16, NAV_START = 32, NAV_COIN = 64 };
static volatile uint8_t in_nav;
// The joystick the D-pad / stick is (cyd_cfg.pad[0])
enum { JOY_CURSOR, JOY_KEMPSTON, JOY_SINCLAIR, JOY_QAOP, JOY_MODES };
static const char *const joy_name[JOY_MODES] = { "Cursor (5-8)", "Kempston", "Sinclair (6-0)", "QAOP + SPACE" };
static int joy_mode(void) { return cyd_cfg.pad[0] < JOY_MODES ? cyd_cfg.pad[0] : JOY_CURSOR; }
// The on-screen keyboard (no touch): over the picture's top 80 lines
#define OSK_H 80
static volatile bool osk_on, osk_caps, osk_sym;
static volatile int osk_sel = 10;           // (on Q)
static SemaphoreHandle_t frame_ready;
static volatile uint32_t frames_shown, video_busy_us;
static volatile uint32_t diag_emu_frames, diag_vid_frames;

static void show_toast(const char *s)
{
    strncpy(toast, s, sizeof toast - 1);
    toast[sizeof toast - 1] = 0;
    toast_until = esp_timer_get_time() + 2000000;
}

enum { Z_MEDIA = -1, Z_HELP = -2, Z_FIRE = -3 };
static const int zone_key[3][4] = {
    { Z_MEDIA, ZXK_1,     ZXK_2,      Z_HELP },
    { ZXK_5,   ZXK_7,     ZXK_6,      ZXK_8 },   /* left/up/down/right via Caps in emu */
    { ZXK_CAPS, ZXK_SPACE, ZXK_ENTER, Z_FIRE },
};
static const char *zone_label[3][4] = {
    { "MEDIA", "1", "2", "HELP" },
    { "LEFT", "UP", "DOWN", "RIGHT" },
    { "CAPS", "SPACE", "ENTER", "FIRE" },
};
/* Cursor rows use Caps+5/6/7/8; zone_key mid-row stores the digit; Caps is OR'd. */
static const bool zone_need_caps[3][4] = {
    { false, false, false, false },
    { true, true, true, true },
    { false, false, false, false },
};

// The on-screen keyboard: the Spectrum's 40 keys in its 4 rows
static const int osk_key[40] = {
    ZXK_1, ZXK_2, ZXK_3, ZXK_4, ZXK_5, ZXK_6, ZXK_7, ZXK_8, ZXK_9, ZXK_0,
    ZXK_Q, ZXK_W, ZXK_E, ZXK_R, ZXK_T, ZXK_Y, ZXK_U, ZXK_I, ZXK_O, ZXK_P,
    ZXK_A, ZXK_S, ZXK_D, ZXK_F, ZXK_G, ZXK_H, ZXK_J, ZXK_K, ZXK_L, ZXK_ENTER,
    ZXK_CAPS, ZXK_Z, ZXK_X, ZXK_C, ZXK_V, ZXK_B, ZXK_N, ZXK_M, ZXK_SYMB, ZXK_SPACE,
};
static const char *const osk_label[40] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", "ENT",
    "CAPS", "Z", "X", "C", "V", "B", "N", "M", "SYM", "SPC",
};

// Lines y0 .. y0 + BAND - 1 of the keyboard into buf (320 wide): keys of
// 32 x 20, the chosen one yellow, CAPS / SYMBOL red while they are kept down
static void osk_render_band(int y0, uint16_t *buf)
{
    const uint16_t c_edge = rgb565(0, 0, 0), c_key = rgb565(50, 50, 60), c_txt = rgb565(255, 255, 255);
    const uint16_t c_sel = rgb565(255, 220, 0), c_lock = rgb565(170, 30, 30);
    for (int dy = 0; dy < BAND; dy++) {
        int y = y0 + dy, r = y / 20, ky = y % 20;
        uint16_t *o = buf + dy * 320;
        for (int c = 0; c < 10; c++) {
            int i = r * 10 + c;
            bool lock = (osk_key[i] == ZXK_CAPS && osk_caps) || (osk_key[i] == ZXK_SYMB && osk_sym);
            uint16_t bg = i == osk_sel ? c_sel : lock ? c_lock : c_key;
            uint16_t fg = i == osk_sel ? c_edge : c_txt;
            const char *t = osk_label[i];
            int n = (int)strlen(t), tx = c * 32 + 16 - (n * 6 - 1) / 2, row = ky - 6;
            for (int kx = 0; kx < 32; kx++) {
                int x = c * 32 + kx;
                uint16_t px = (kx == 0 || ky == 0) ? c_edge : bg;
                if (row >= 0 && row < 7 && x >= tx && x < tx + n * 6) {
                    int ci = (x - tx) / 6, col = (x - tx) % 6;
                    unsigned ch = (unsigned char)t[ci];
                    if (col < 5 && ch >= 32 && ch <= 90 && (font5x7[ch - 32][col] >> row) & 1) px = fg;
                }
                o[x] = px;
            }
        }
    }
}

#ifdef CYD_NO_TOUCH
// (no touch zones: what the buttons do)
static void draw_help(void)
{
    fill_rect(0, 0, 320, 240, C_BLACK);
    draw_text_c(160, 8, zxspec_title(ZX_MODEL), 2, C_YELLOW, C_BLACK);
    static const char *const lines[] = {
        "D-PAD + FIRE  JOYSTICK (MENU: TYPE)",
        "START         SPACE",
        "START + FIRE  ENTER",
        "COIN TAP      ON-SCREEN KEYBOARD",
        "              (FIRE PRESSES, START=ENTER)",
        "COIN HOLD     MENU: SD FILES, TAPE,",
        "              JOYSTICK, TURBO",
        "COIN AT POWER-ON  SETTINGS",
    };
    for (int i = 0; i < (int)(sizeof lines / sizeof lines[0]); i++)
        draw_text(16, 44 + i * 18, lines[i], 1, C_WHITE, C_BLACK);
    char s[48];
    snprintf(s, sizeof s, "JOYSTICK: %s", joy_name[joy_mode()]);
    draw_text_c(160, 200, s, 1, C_CYAN, C_BLACK);
    draw_text_c(160, 222, "PRESS A BUTTON", 1, C_YELLOW, C_BLACK);
    lcd_flush();
}

// A button pressed (and let go) or the time is up (help screens)
static void wait_button(int64_t us)
{
    int64_t until = esp_timer_get_time() + us;
    bool seen = false;
    for (;;) {
        nunchuk_t nc;
        bool any = gpio_get_level(PIN_BOOT_BTN) == 0;
        if (nunchuk_read(&nc) && nc.ok)
            any |= nc.z || nc.c || nc_left(&nc) || nc_right(&nc) || nc_up(&nc) || nc_down(&nc);
        if (any) seen = true;
        else if (seen) return;
        if (!seen && esp_timer_get_time() > until) return;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
#else
static void draw_help(void)
{
    fill_rect(0, 0, 320, 240, C_BLACK);
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++) {
            int x = c * 80, y = r * 80;
            uint16_t bg = zone_key[r][c] == Z_MEDIA ? rgb565(140, 30, 30) :
                          zone_key[r][c] == Z_HELP ? rgb565(30, 110, 40) :
                          zone_key[r][c] == Z_FIRE ? rgb565(20, 60, 140) :
                          r == 1 ? C_DGREY : rgb565(20, 60, 140);
            fill_rect(x + 1, y + 1, 78, 78, bg);
            draw_text_c(x + 40, y + 36, zone_label[r][c], 1, C_WHITE, bg);
        }
    draw_text_c(160, 4, zxspec_title(ZX_MODEL), 1, C_YELLOW, C_DGREY);
    char s[48];
    snprintf(s, sizeof s, "MEDIA hold=SD  tap=tape  now: %.16s",
             media_name[0] ? media_name : "(none)");
    draw_text_c(160, 230, s, 1, C_YELLOW, C_DGREY);
    lcd_flush();
}
#endif

static char menu_msg[64];
static volatile bool emu_hold, emu_held;

// The emulation stops while the menu is up: a file is loaded into the
// machine (tape, disk, memory) and nothing may run it meanwhile.
static void hold_emulation(bool on)
{
    emu_hold = on;
    if (!on) return;
    for (int i = 0; i < 50 && !emu_held; i++) vTaskDelay(pdMS_TO_TICKS(5));
}

static bool load_sd_name(const char *name)
{
    const char *why = "";
    bool ok = zx_sd_load(cpu_m, name, &why);
    if (ok) {
        snprintf(media_name, sizeof media_name, "%s", name);
        show_toast(media_name);
        menu_msg[0] = 0;
    } else {
        // the reason, and the memory left (free / largest block, KB)
        snprintf(menu_msg, sizeof menu_msg, "%.40s (%uK/%uK)", why[0] ? why : "SD read error",
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024),
                 (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024));
        ESP_LOGW(TAG, "%s: %s (heap %u, largest %u)", name, menu_msg,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    }
    return ok;
}

static void run_media_menu(void)
{
    static const char *const exts[] = ZX_MEDIA_EXTS;
    static ql_sd_entry files[QL_SD_MAX_FILES];      // (2.5 KB: not on the 4 KB task stack)
    int nfiles = 0;
    bool sd_ok = ql_sd_mount();
    if (sd_ok) nfiles = ql_sd_list_ext(files, QL_SD_MAX_FILES, exts);
    int n = nfiles + 4;                     // the files, tape, TURBO, joystick, close
    int sel = 0, scroll = 0;
    uint8_t nav_was = in_nav;               // (COIN still held from opening the menu)
    const int visible = 8;
    hold_emulation(true);
    menu_msg[0] = 0;
    for (;;) {
        fill_rect(0, 0, 320, 240, C_BLACK);
        draw_text_c(160, 4, "MEDIA: TAP TZX CSW PZX SNA Z80 RZX TRD SCL DSK", 1, C_YELLOW, C_BLACK);
        char cur[96];
        snprintf(cur, sizeof cur, "Now: %.24s%s  mem %uK/%uK", media_name[0] ? media_name : "(none)",
                 zxspec_tape_playing(cpu_m) ? " [PLAY]" : "",
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_8BIT) / 1024),
                 (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024));
        draw_text_c(160, 16, cur, 1, C_CYAN, C_BLACK);
        if (!sd_ok) {
            char e[64];
            snprintf(e, sizeof e, "No SD card (FAT32): %.36s", ql_sd_error());
            draw_text_c(160, 28, e, 1, C_RED, C_BLACK);
        }
        else if (menu_msg[0]) draw_text_c(160, 28, menu_msg, 1, C_RED, C_BLACK);
        else if (!nfiles) draw_text_c(160, 28, "No files in SD root, mdv/ or tape/", 1, C_GREY, C_BLACK);
        else draw_text_c(160, 28, "SD: tap a file to load", 1, C_GREY, C_BLACK);

        if (sel < scroll) scroll = sel;
        if (sel >= scroll + visible) scroll = sel - visible + 1;
        for (int i = 0; i < visible; i++) {
            int idx = scroll + i;
            if (idx >= n) break;
            char label[40];
            if (idx < nfiles) snprintf(label, sizeof label, "%.36s", files[idx].name);
            else if (idx == nfiles) snprintf(label, sizeof label, "Tape play / pause");
            else if (idx == nfiles + 1) snprintf(label, sizeof label, "TURBO %s", turbo ? "off" : "on");
            else if (idx == nfiles + 2) snprintf(label, sizeof label, "Joystick: %s", joy_name[joy_mode()]);
            else snprintf(label, sizeof label, "Close");
            uint16_t bg = (idx == sel) ? rgb565(40, 90, 160) : C_DGREY;
            fill_rect(20, 44 + i * 22, 280, 20, bg);
            draw_text(28, 48 + i * 22, label, 1, C_WHITE, bg);
        }
#ifdef CYD_NO_TOUCH
        draw_text_c(160, 228, "UP/DOWN choose  FIRE load  COIN close", 1, C_YELLOW, C_BLACK);
#else
        draw_text_c(160, 228, "tap row to load  bottom=close  (or stick + Z)", 1, C_YELLOW, C_BLACK);
#endif
        lcd_flush();

        // a row touched, or the buttons / Nunchuk: UP / DOWN move, FIRE or
        // START (Z / C) choose, COIN (BOOT) closes
        int pick = -2;                      // -2: moved (draw again), -1: close
        for (;;) {
            int x = 0, y = 0;
            if (touch_get(&x, &y)) {
                int row = (y - 44) / 22;
                if (y >= 44 && row >= 0 && row < visible && scroll + row < n) pick = scroll + row;
                else if (y > 220) pick = -1;
                while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
                if (pick != -2) break;
                continue;
            }
            uint8_t now = in_nav, press = (uint8_t)(now & ~nav_was);
            nav_was = now;
            if (press & NAV_UP) { sel = (sel + n - 1) % n; break; }
            if (press & NAV_DOWN) { sel = (sel + 1) % n; break; }
            if (press & (NAV_FIRE | NAV_START)) { pick = sel; break; }
            if (press & NAV_COIN) { pick = -1; break; }
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (pick == -2) continue;
        if (pick >= 0 && pick == nfiles + 2) {          // the joystick: the next one, stays in the menu
            sel = pick;
            cyd_cfg.pad[0] = (uint8_t)((joy_mode() + 1) % JOY_MODES);
            cyd_settings_save();
            continue;
        }
        if (pick >= 0 && pick < n - 1) {
            sel = pick;
            if (sel < nfiles) {
                fill_rect(20, 44 + (sel - scroll) * 22, 280, 20, rgb565(140, 110, 20));
                draw_text(28, 48 + (sel - scroll) * 22, "Loading...", 1, C_WHITE, rgb565(140, 110, 20));
                lcd_flush();
                if (!load_sd_name(files[sel].name)) continue;     // (the reason on line 3)
            } else if (sel == nfiles) {
                if (!zxspec_tape_loaded(cpu_m)) {
                    snprintf(menu_msg, sizeof menu_msg, "No tape loaded");
                    continue;
                }
                tape_toggle_req = true;
            } else if (sel == nfiles + 1) {
                turbo = !turbo;
                show_toast(turbo ? "TURBO on" : "TURBO off");
            }
        }
        full_redraw = true;
        hold_emulation(false);
        return;
    }
}

// The keys typed (the serial port, the TTGO VGA32's PS/2 keyboard): a queue
#define TQ 64
static uint8_t tq[TQ];
static uint32_t tq_head, tq_tail;
static int tq_key = -1;
static int64_t tq_until;

static void input_task(void *arg)
{
    (void)arg;
    nunchuk_init(NUNCHUK_SDA, NUNCHUK_SCL);
    uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    bool boot_was = false, touch_was = false;
    int touch_zone = 0;
    int64_t touch_t0 = 0;
    for (;;) {
        uint8_t k[8];
        memset(k, 0xff, sizeof k);
        uint8_t joy = 0;
        int64_t now = esp_timer_get_time();
#define PRESS(code) do { \
            int _r = (code) >> 3, _b = (code) & 7; \
            k[_r] = (uint8_t)(k[_r] & ~(1u << _b)); \
        } while (0)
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
            if (touch_zone >= 0) {
                PRESS(touch_zone);
                if (zone_need_caps[r][c]) PRESS(ZXK_CAPS);
            }
            if (touch_zone == Z_FIRE) joy |= 16;
            if (touch_zone == Z_HELP && now - touch_t0 > 100000 && !help_req) {
                help_req = true;
                touch_zone = -9;
            }
            if (touch_zone == Z_MEDIA && now - touch_t0 > 800000 && !media_menu_req) {
                media_menu_req = true;
                touch_zone = -9;
            }
        } else if (touch_was && touch_zone == Z_MEDIA) {
            tape_toggle_req = true;
        }
        touch_was = t;

        bool boot = gpio_get_level(PIN_BOOT_BTN) == 0;
#ifdef CYD_HEADLESS_TEST
        boot = false;                       // (QEMU: no buttons; its GPIOs read 0)
#endif
        static int64_t boot_t0;
        static bool boot_long;
        if (boot && !boot_was) { boot_t0 = now; boot_long = false; }
        if (boot && boot_was && !boot_long && now - boot_t0 > 800000 && !media_menu_req) {
            media_menu_req = true;
            boot_long = true;               // (its release is not a tap)
        }
        if (!boot && boot_was && !boot_long && !media_menu_req) {
#ifdef CYD_NO_TOUCH
            osk_on = !osk_on;               // tap: the on-screen keyboard
            osk_caps = osk_sym = false;
#else
            tape_toggle_req = true;         // tap: tape play / pause
#endif
        }
        boot_was = boot;

        // the Nunchuk (the Galagino build: its buttons)
        uint8_t nav = boot ? NAV_COIN : 0;
        nunchuk_t nc;
        if (nunchuk_read(&nc) && nc.ok)
            nav |= (uint8_t)((nc_up(&nc) ? NAV_UP : 0) | (nc_down(&nc) ? NAV_DOWN : 0) |
                             (nc_left(&nc) ? NAV_LEFT : 0) | (nc_right(&nc) ? NAV_RIGHT : 0) |
                             (nc.z ? NAV_FIRE : 0) | (nc.c ? NAV_START : 0));
#ifdef CYD_HEADLESS_TEST
        nav = 0;
#endif
        in_nav = nav;
        const bool fire = nav & NAV_FIRE, start = nav & NAV_START;
        if (media_menu_req || help_req) {
            // (the menu reads in_nav: nothing goes to the machine)
        } else if (osk_on) {
            // the on-screen keyboard: the D-pad moves (repeating while held),
            // FIRE presses the key (CAPS / SYMBOL: kept for the next one),
            // START is ENTER
            static uint8_t dir_was;
            static int64_t rep_t;
            static bool fire_was, fire_key;
            static int fire_sel;
            uint8_t dirs = nav & (NAV_UP | NAV_DOWN | NAV_LEFT | NAV_RIGHT);
            uint8_t move = (uint8_t)(dirs & ~dir_was);
            if (move) rep_t = now + 350000;
            else if (dirs && now >= rep_t) { move = dirs; rep_t = now + 120000; }
            dir_was = dirs;
            if (move) {
                int r = osk_sel / 10, c = osk_sel % 10;
                if (move & NAV_LEFT) c = (c + 9) % 10;
                if (move & NAV_RIGHT) c = (c + 1) % 10;
                if (move & NAV_UP) r = (r + 3) % 4;
                if (move & NAV_DOWN) r = (r + 1) % 4;
                osk_sel = r * 10 + c;
            }
            if (fire && !fire_was) {
                fire_sel = osk_sel;
                if (osk_key[fire_sel] == ZXK_CAPS) osk_caps = !osk_caps;
                else if (osk_key[fire_sel] == ZXK_SYMB) osk_sym = !osk_sym;
                else fire_key = true;
            }
            if (fire && fire_key) {
                PRESS(osk_key[fire_sel]);
                if (osk_caps) PRESS(ZXK_CAPS);
                if (osk_sym) PRESS(ZXK_SYMB);
            }
            if (!fire && fire_key) {        // (the key let go: CAPS / SYMBOL too)
                fire_key = false;
                osk_caps = osk_sym = false;
            }
            fire_was = fire;
            if (start) PRESS(ZXK_ENTER);
        } else if (start && fire) {
            PRESS(ZXK_ENTER);               // START + FIRE (C + Z)
        } else {
            // the joystick chosen in the menu; START (C) is SPACE
            const bool l = nav & NAV_LEFT, r = nav & NAV_RIGHT, u = nav & NAV_UP, d = nav & NAV_DOWN;
            switch (joy_mode()) {
            case JOY_KEMPSTON:
                joy |= (uint8_t)((r ? 1 : 0) | (l ? 2 : 0) | (d ? 4 : 0) | (u ? 8 : 0) | (fire ? 16 : 0));
                break;
            case JOY_SINCLAIR:              // Interface 2, port 1: 6 7 8 9 0
                if (l) PRESS(ZXK_6);
                if (r) PRESS(ZXK_7);
                if (d) PRESS(ZXK_8);
                if (u) PRESS(ZXK_9);
                if (fire) PRESS(ZXK_0);
                break;
            case JOY_QAOP:
                if (u) PRESS(ZXK_Q);
                if (d) PRESS(ZXK_A);
                if (l) PRESS(ZXK_O);
                if (r) PRESS(ZXK_P);
                if (fire) PRESS(ZXK_SPACE);
                break;
            default:                        // Cursor: CAPS + 5 6 7 8 (fire: 0, and Kempston's)
                if (l) { PRESS(ZXK_CAPS); PRESS(ZXK_5); }
                if (r) { PRESS(ZXK_CAPS); PRESS(ZXK_8); }
                if (u) { PRESS(ZXK_CAPS); PRESS(ZXK_7); }
                if (d) { PRESS(ZXK_CAPS); PRESS(ZXK_6); }
                if (fire) { PRESS(ZXK_0); joy |= 16; }
                break;
            }
            if (start) PRESS(ZXK_SPACE);
        }

        uint8_t ch;
        static char esc[8];
        static int nesc;
        while (uart_read_bytes(UART_NUM_0, &ch, 1, 0) == 1) {
            // F12 = ESC [ 2 4 ~ (TURBO), F5 = ESC [ 1 5 ~ (magic button)
            if (ch == 0x1b) { nesc = 1; esc[0] = 0x1b; continue; }
            if (nesc) {
                if (nesc < (int)sizeof esc - 1) esc[nesc++] = (char)ch;
                esc[nesc] = 0;
                if (ch == '~' || nesc >= (int)sizeof esc - 1) {
                    if (!strcmp(esc, "\x1b[24~")) { turbo = !turbo; show_toast(turbo ? "TURBO on" : "TURBO off"); }
                    if (!strcmp(esc, "\x1b[15~")) magic_req = true;
                    nesc = 0;
                }
                continue;
            }
            if (ch == 0x14) { turbo = !turbo; show_toast(turbo ? "TURBO on" : "TURBO off"); continue; }
            if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 'a' + 'A');
            static const struct { char c; int k; } map[] = {
                { 'Z', ZXK_Z }, { 'X', ZXK_X }, { 'C', ZXK_C }, { 'V', ZXK_V },
                { 'A', ZXK_A }, { 'S', ZXK_S }, { 'D', ZXK_D }, { 'F', ZXK_F }, { 'G', ZXK_G },
                { 'Q', ZXK_Q }, { 'W', ZXK_W }, { 'E', ZXK_E }, { 'R', ZXK_R }, { 'T', ZXK_T },
                { '1', ZXK_1 }, { '2', ZXK_2 }, { '3', ZXK_3 }, { '4', ZXK_4 }, { '5', ZXK_5 },
                { '0', ZXK_0 }, { '9', ZXK_9 }, { '8', ZXK_8 }, { '7', ZXK_7 }, { '6', ZXK_6 },
                { 'P', ZXK_P }, { 'O', ZXK_O }, { 'I', ZXK_I }, { 'U', ZXK_U }, { 'Y', ZXK_Y },
                { 'L', ZXK_L }, { 'K', ZXK_K }, { 'J', ZXK_J }, { 'H', ZXK_H },
                { 'M', ZXK_M }, { 'N', ZXK_N }, { 'B', ZXK_B },
                { ' ', ZXK_SPACE }, { '\r', ZXK_ENTER }, { '\n', ZXK_ENTER },
            };
            for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
                if (map[i].c == (char)ch) {
                    if (tq_head - tq_tail < TQ) tq[tq_head++ % TQ] = (uint8_t)map[i].k;
                    break;
                }
        }
        // the typed keys one at a time: each held 60 ms (the ROM scans the
        // keyboard 50 times a second, the emulation copies it once a frame),
        // then 40 ms up, so that the same key twice is seen twice
        if (tq_key >= 0 && now >= tq_until) {
            tq_key = -1;
            tq_until = now + 40000;
        }
        if (tq_key < 0 && now >= tq_until && tq_tail != tq_head) {
            tq_key = tq[tq_tail++ % TQ];
            tq_until = now + 60000;
        }
        if (tq_key >= 0) PRESS(tq_key);
#undef PRESS
#ifdef CYD_HEADLESS_TEST
        memset(k, 0xff, sizeof k);
        joy = 0;
#endif
        for (int i = 0; i < 8; i++) in_keys[i] = k[i];
        in_joy = joy;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void render_band(int y0)
{
    uint16_t *buf = lcd_get_buf();
    if (osk_on && y0 < OSK_H)                // the on-screen keyboard over the top
        osk_render_band(y0, buf);
    else
        for (int dy = 0; dy < BAND; dy++)
            zxspec_render_row565(cpu_m, y0 + dy, buf + dy * 320);
    lcd_blit(0, y0, 320, BAND, buf);
}

static void video_task(void *arg)
{
    (void)arg;
    bool toast_shown = false;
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
        if (media_menu_req) {
            run_media_menu();
            media_menu_req = false;
            full_redraw = true;
        }
        bool all = full_redraw;
        full_redraw = false;
        int64_t now = esp_timer_get_time();
        bool toast_on = now < toast_until;
        if (toast_shown && !toast_on) all = true;
        if (all) {
            for (int y0 = 0; y0 < 240; y0 += BAND) render_band(y0);
        } else {
            /* Spectrum ULA redraws the whole frame each tick; always refresh. */
            for (int y0 = 0; y0 < 240; y0 += BAND) render_band(y0);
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

static void emu_task(void *arg)
{
    (void)arg;
    static uint8_t a8[ZX_AUDIO_MAX];
    static const int gain_shift[5] = { 0, 7, 6, 5, 4 };
    int64_t stat_t = esp_timer_get_time();
    uint32_t stat_frames = 0, stat_busy = 0;

    for (;;) {
        if (emu_hold) {                     // the media menu is up
            emu_held = true;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        emu_held = false;
        if (tape_toggle_req) {
            tape_toggle_req = false;
            if (zxspec_tape_loaded(cpu_m)) {
                zxspec_tape_toggle(cpu_m);
                show_toast(zxspec_tape_playing(cpu_m) ? "Tape playing" : "Tape paused");
            } else {
                show_toast("No tape");
            }
        }
        if (magic_req) {
            magic_req = false;
            zxspec_magic(cpu_m);
        }
        /* Copy host matrix (active-low bits) into core. */
        zxspec_keys_clear(cpu_m);
        for (int r = 0; r < 8; r++) {
            uint8_t bits = in_keys[r];
            for (int b = 0; b < 5; b++)
                if (!(bits & (1u << b))) zxspec_key(cpu_m, ZX_KEY(r, b), true);
        }
        zxspec_joy(cpu_m, in_joy);
#ifdef CYD_HEADLESS_TEST
        // (QEMU: BEEP 1,0 typed after the boot: Caps+Symbol = extended mode,
        // Symbol+Z = BEEP, 1, Symbol+N = ",", 0, ENTER, a key every 10 frames)
        static uint32_t hl_frame;
        static const uint8_t hl_keys[][2][2] = {
            {{0, 0}, {7, 1}}, {{7, 1}, {0, 1}}, {{3, 0}, {9, 9}}, {{7, 1}, {7, 3}}, {{4, 0}, {9, 9}}, {{6, 0}, {9, 9}},
        };
        if (hl_frame >= 250 && hl_frame < 250 + 10 * 6 && (hl_frame - 250) % 10 < 5)
            for (int k = 0; k < 2; k++) {
                const uint8_t *q = hl_keys[(hl_frame - 250) / 10][k];
                if (q[0] < 8) zxspec_key(cpu_m, ZX_KEY(q[0], q[1]), true);
            }
#endif

        int64_t t0 = esp_timer_get_time();
        const int16_t *pcm;
        int n = zxspec_run_frame(cpu_m, &pcm);
#ifdef CYD_HEADLESS_TEST
        // the picture's and the sound's fingerprints every 100 frames (compared with the CYD's / the PC's)
        {
            static uint32_t snd = 2166136261u;
            for (int i = 0; i < n; i++) snd = (snd ^ (uint16_t)pcm[i]) * 16777619u;
            if (++hl_frame % 100 == 0) {
                static uint16_t row[320];
                uint32_t h = 2166136261u;
                for (int y = 0; y < 240; y++) {
                    zxspec_render_row565(cpu_m, y, row);
                    for (int x = 0; x < 320; x++) h = (h ^ row[x]) * 16777619u;
                }
                ESP_LOGI(TAG, "HASH frame %u picture %08x sound %08x", (unsigned)hl_frame, (unsigned)h, (unsigned)snd);
            }
        }
#endif
        int sh = gain_shift[cyd_cfg.volume % 5];
        for (int i = 0; i < n; i++) {
            int v = sh ? 128 + (pcm[i] >> sh) : 128;
            a8[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        stat_busy += (uint32_t)(esp_timer_get_time() - t0);
        stat_frames++;
        diag_emu_frames++;
        if (turbo) {
            // dsp-cpp TURBO: no sound (nothing paces us), every 4th frame shown
            static unsigned tc;
            if ((++tc & 3) == 0) xSemaphoreGive(frame_ready);
            if ((tc & 15) == 0) vTaskDelay(1);          // (the idle task / watchdog)
        } else {
            xSemaphoreGive(frame_ready);
            dac_audio_push(a8, n);
        }

        int64_t now = esp_timer_get_time();
        if (now - stat_t >= 5000000) {
            ESP_LOGI(TAG, "emu %.1f fps (cpu1 %.0f%%), video %.0f%%, shown %.1f fps, media %s, heap %u",
                     stat_frames * 1e6 / (double)(now - stat_t),
                     100.0 * stat_busy / (double)(now - stat_t),
                     100.0 * video_busy_us / (double)(now - stat_t),
                     frames_shown * 1e6 / (double)(now - stat_t),
                     media_name[0] ? media_name : "(none)",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            stat_t = now; stat_frames = 0; stat_busy = 0; frames_shown = 0; video_busy_us = 0;
        }
    }
}

void app_main(void)
{
    static cyd_game_t info = {
        "zxspec", NULL, "MEDIA: TAPE / HOLD=SD", {255, 180, 40}
    };
    info.title = zxspec_title(ZX_MODEL);
    cyd_boot(&info);

    cpu_m = zxspec_create(ZX_MODEL);
    if (!cpu_m) {
        ESP_LOGE(TAG, "out of memory for Spectrum");
        abort();
    }
    if (!zx_rom_load()) cyd_rom_error();
    zxspec_set_rom(cpu_m, zx_rom48, zx_rom128, zx_rom128_bytes);
    zxspec_reset(cpu_m);

#if !defined(CYD_HEADLESS_TEST) || defined(CYD_QEMU_FULL)
    cyd_display_start(true);
#else
    cyd_display_start(false);
#endif
#ifndef CYD_HEADLESS_TEST
    cyd_setup_ui();
#endif
    set_landscape(true);
    zxspec_set_rgb565(cpu_m, rgb565);       // the panel's byte order and BGR / invert settings
#ifndef CYD_HEADLESS_TEST
    draw_help();
#ifdef CYD_NO_TOUCH
    nunchuk_init(NUNCHUK_SDA, NUNCHUK_SCL);     // (the buttons)
    wait_button(5000000);
#else
    {
        int x, y;
        int64_t until = esp_timer_get_time() + 5000000;
        while (!touch_get(&x, &y) && esp_timer_get_time() < until) vTaskDelay(pdMS_TO_TICKS(20));
        while (touch_get(&x, &y)) vTaskDelay(pdMS_TO_TICKS(20));
    }
#endif
#endif
    fill_rect(0, 0, 320, 240, C_BLACK);
    lcd_flush();
    full_redraw = true;

    dac_audio_set_rate(ZX_AUDIO_RATE);
#if !defined(CYD_HEADLESS_TEST) || defined(CYD_QEMU_DAC)
    dac_audio_start(ZX_AUDIO_RATE);
#endif
    frame_ready = xSemaphoreCreateBinary();
    ESP_LOGI(TAG, "%s rom=%s RAM %d KB, free heap=%u, largest block %u", zxspec_title(ZX_MODEL), zx_rom_name,
             zxspec_ram_kb(cpu_m), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    if (xTaskCreatePinnedToCore(input_task, "input", 4096, NULL, 4, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "input task failed");
    if (xTaskCreatePinnedToCore(video_task, "video", 6144, NULL, 6, NULL, 0) != pdPASS)
        ESP_LOGE(TAG, "video task failed");
    if (xTaskCreatePinnedToCore(emu_task, "emu", 8192, NULL, 10, NULL, 1) != pdPASS)
        ESP_LOGE(TAG, "emu task failed");
}
