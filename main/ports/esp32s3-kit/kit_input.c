// kit_input.c - the cMESYS ESP32-S3 kit's inputs (see kit_input.h): the ten
// buttons, and a USB keyboard and / or mouse (HID boot protocol) on the
// ESP32-S3's USB OTG port, through ESP-IDF's USB Host Library.
//
// USB: one device on the port (a keyboard, a mouse, or a receiver with both:
// each HID boot interface of it is used; no hubs). Its interrupt IN endpoint
// is read with a transfer always in flight; the reports are 8 bytes
// (keyboard: modifiers, a reserved byte, 6 keys) or 3+ (mouse: buttons, dx,
// dy). The keys typed repeat while held (USB keyboards leave that to the host).
#include "kit_input.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "usb/usb_host.h"
#include "cyd.h"
#include "nunchuk.h"

static const char *TAG = "kit_input";

// pico_port.h's SP_* bits
enum {
    K_COIN1 = 1 << 0, K_START1 = 1 << 2, K_UP = 1 << 4, K_DOWN = 1 << 5, K_LEFT = 1 << 6, K_RIGHT = 1 << 7,
    K_B1 = 1 << 8, K_B2 = 1 << 9, K_B3 = 1 << 10, K_B4 = 1 << 11,
};

// ----------------------------------------------------------------------------
// What is typed (the serial console of the frontends: uart_read_bytes)
// ----------------------------------------------------------------------------
#define AQ 128
static volatile char aq[AQ];
static volatile uint32_t aq_head, aq_tail;
static portMUX_TYPE aq_lock = portMUX_INITIALIZER_UNLOCKED;

static void type(const char *s)
{
    portENTER_CRITICAL(&aq_lock);
    for (; *s; s++) {
        const uint32_t h = aq_head;
        if (h - aq_tail >= AQ) break;
        aq[h % AQ] = *s;
        aq_head = h + 1;
    }
    portEXIT_CRITICAL(&aq_lock);
}

int __real_uart_read_bytes(uart_port_t uart_num, void *buf, uint32_t length, TickType_t ticks_to_wait);
int __wrap_uart_read_bytes(uart_port_t uart_num, void *buf, uint32_t length, TickType_t ticks_to_wait)
{
    if (uart_num == UART_NUM_0 && length > 0 && aq_tail != aq_head) {
        uint32_t n = 0;
        uint8_t *d = (uint8_t *)buf;
        portENTER_CRITICAL(&aq_lock);
        while (n < length && aq_tail != aq_head) {
            d[n++] = (uint8_t)aq[aq_tail % AQ];
            aq_tail++;
        }
        portEXIT_CRITICAL(&aq_lock);
        return (int)n;
    }
    return __real_uart_read_bytes(uart_num, buf, length, ticks_to_wait);
}

// ----------------------------------------------------------------------------
// The keyboard (USB HID usages)
// ----------------------------------------------------------------------------
static volatile uint8_t held[256 / 8];
#define PQ 32
static volatile uint8_t pq[PQ];
static volatile uint32_t pq_head, pq_tail;
static volatile bool kb_on, ms_on;

static inline bool is_held(int u) { return held[u >> 3] & (1u << (u & 7)); }
bool kit_key(int usage) { return usage >= 0 && usage < 256 && is_held(usage); }

int kit_next_press(void)
{
    if (pq_tail == pq_head) return -1;
    const int u = pq[pq_tail % PQ];
    pq_tail++;
    return u;
}

// US layout: usage -> character, plain and with Shift
static const char hid_plain[0x68] = {
    [0x04] = 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
    'u', 'v', 'w', 'x', 'y', 'z', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
    [0x28] = '\r', [0x2a] = 8, [0x2b] = '\t', [0x2c] = ' ', [0x2d] = '-', [0x2e] = '=', [0x2f] = '[',
    [0x30] = ']', [0x31] = '\\', [0x33] = ';', [0x34] = '\'', [0x35] = '`', [0x36] = ',', [0x37] = '.',
    [0x38] = '/', [0x54] = '/', [0x55] = '*', [0x56] = '-', [0x57] = '+', [0x58] = '\r', [0x59] = '1', '2', '3',
    '4', '5', '6', '7', '8', '9', '0', '.', [0x64] = '\\',
};
static const char hid_shifted[0x39] = {
    [0x1e] = '!', '@', '#', '$', '%', '^', '&', '*', '(', ')',
    [0x2d] = '_', '+', '{', '}', '|', [0x33] = ':', '"', '~', '<', '>', '?',
};
// F2..F12 as a terminal's ESC [ n ~ (F1 is the BOOT button)
static const uint8_t fkey_code[12] = { 0, 12, 13, 14, 15, 17, 18, 19, 20, 21, 23, 24 };

static int typed_usage = -1;            // the key repeating while held
static int64_t repeat_at;

static void type_usage(int u, bool shift)
{
    if (u >= 0x3b && u <= 0x45) {       // F2..F12
        const int f = fkey_code[u - 0x3a];
        const char s[6] = { 0x1b, '[', (char)('0' + f / 10), (char)('0' + f % 10), '~', 0 };
        type(s);
        return;
    }
    if (u >= (int)sizeof hid_plain) return;
    char c = shift && u < (int)sizeof hid_shifted && hid_shifted[u] ? hid_shifted[u] : hid_plain[u];
    if (!c) return;
    if (shift && c >= 'a' && c <= 'z') c = (char)(c - 32);
    const char s[2] = { c, 0 };
    type(s);
}

static void key_event(int u, bool down)
{
    if (down) {
        if (!is_held(u) && pq_head - pq_tail < PQ) {
            pq[pq_head % PQ] = (uint8_t)u;
            pq_head++;
        }
        held[u >> 3] |= (uint8_t)(1u << (u & 7));
        if (u < 0xe0 && u != 0x3a) {    // (not F1, not the modifiers)
            type_usage(u, is_held(0xe1) || is_held(0xe5));
            typed_usage = u;
            repeat_at = esp_timer_get_time() + 500000;
        }
    } else {
        held[u >> 3] &= (uint8_t)~(1u << (u & 7));
        if (u == typed_usage) typed_usage = -1;
    }
}

static void kb_report(const uint8_t *r, int n)
{
    static uint8_t last[8];
    if (n < 8) return;
    if (r[2] == 0x01) return;           // (too many keys: "phantom" state)
    for (int b = 0; b < 8; b++) {       // the modifiers: usages E0-E7
        const bool was = last[0] >> b & 1, now = r[0] >> b & 1;
        if (was != now) key_event(0xe0 + b, now);
    }
    for (int i = 2; i < 8; i++) {       // released
        const uint8_t u = last[i];
        if (u < 4) continue;
        bool still = false;
        for (int j = 2; j < 8; j++) still |= r[j] == u;
        if (!still) key_event(u, false);
    }
    for (int i = 2; i < 8; i++) {       // pressed
        const uint8_t u = r[i];
        if (u < 4) continue;
        bool was = false;
        for (int j = 2; j < 8; j++) was |= last[j] == u;
        if (!was) key_event(u, true);
    }
    memcpy(last, r, 8);
}

static void kb_release_all(void)
{
    for (int u = 0; u < 256; u++)
        if (is_held(u)) key_event(u, false);
    typed_usage = -1;
}

// ----------------------------------------------------------------------------
// The mouse
// ----------------------------------------------------------------------------
static volatile int ms_dx, ms_dy, ms_x = 160, ms_y = 120;
static volatile unsigned ms_buttons;
static volatile bool ms_raw;

static void ms_report(const uint8_t *r, int n)
{
    if (n < 3) return;
    const int dx = (int8_t)r[1], dy = (int8_t)r[2];
    ms_dx += dx;
    ms_dy += dy;
    int x = ms_x + dx, y = ms_y + dy;
    ms_x = x < 0 ? 0 : x > 319 ? 319 : x;
    ms_y = y < 0 ? 0 : y > 239 ? 239 : y;
    ms_buttons = r[0] & 7u;
}

uint32_t kit_mouse_motion(int *dx, int *dy)
{
    *dx = ms_dx, *dy = ms_dy;
    ms_dx = ms_dy = 0;
    return ms_on ? ms_buttons : 0;
}

void cyd_mouse_raw(bool on) { ms_raw = on; }

bool cyd_mouse(int *x, int *y, unsigned *buttons)
{
    if (!ms_on) return false;
    // (the landscape screen's coordinates; in portrait, turned as the panel is)
    int lx = ms_x, ly = ms_y;
    if (scr_w < scr_h) lx = 239 - ms_y, ly = ms_x;
    *x = lx < 0 ? 0 : lx >= scr_w ? scr_w - 1 : lx;
    *y = ly < 0 ? 0 : ly >= scr_h ? scr_h - 1 : ly;
    *buttons = ms_buttons;
    return true;
}

// ----------------------------------------------------------------------------
// The buttons
// ----------------------------------------------------------------------------
static const int btn_pin[] = { PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_LEFT, PIN_BTN_RIGHT, PIN_BTN_A, PIN_BTN_B,
                               PIN_BTN_X, PIN_BTN_Y, PIN_BTN_START };
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_START, B_N };
static volatile uint16_t btn;           // bit i: button i held (debounced)

int __real_gpio_get_level(gpio_num_t gpio_num);

static void buttons_init(void)
{
    uint64_t mask = 0;
    for (int i = 0; i < B_N; i++) mask |= 1ULL << btn_pin[i];
    gpio_config_t c = { .pin_bit_mask = mask, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    gpio_config(&c);
}

static void buttons_scan(void)
{
    static uint16_t raw_last, stable_count;
    uint16_t raw = 0;
    for (int i = 0; i < B_N; i++)
        if (__real_gpio_get_level(btn_pin[i]) == 0) raw |= (uint16_t)(1u << i);
    if (raw != raw_last) { raw_last = raw; stable_count = 0; return; }
    if (++stable_count < 2) return;     // (the same for 10 ms: no bounce)
    const uint16_t pressed = raw & ~btn;
    btn = raw;
    if (pressed & (1u << B_START)) type("\r");
    if (pressed & (1u << B_X)) type(" ");
    if (pressed & (1u << B_Y)) type("\x1b[24~");     // F12: TURBO
}

static inline bool b_held(int i) { return btn & (1u << i); }

uint32_t kit_pad(void)
{
    uint32_t k = 0;
    if (b_held(B_UP)) k |= K_UP;
    if (b_held(B_DOWN)) k |= K_DOWN;
    if (b_held(B_LEFT)) k |= K_LEFT;
    if (b_held(B_RIGHT)) k |= K_RIGHT;
    if (b_held(B_A)) k |= K_B1;
    if (b_held(B_B)) k |= K_B2;
    if (b_held(B_X)) k |= K_B3;
    if (b_held(B_Y)) k |= K_B4;
    if (b_held(B_START)) k |= K_START1;
    if (__real_gpio_get_level(PIN_BOOT_BTN) == 0) k |= K_COIN1;
    return k;
}

// The BOOT button (SELECT) reads as pressed with F1 held too
int __wrap_gpio_get_level(gpio_num_t gpio_num)
{
    if (gpio_num == PIN_BOOT_BTN && is_held(0x3a)) return 0;
    return __real_gpio_get_level(gpio_num);
}

// The "Nunchuk": the D-pad or the cursor keys, A or Ctrl (Z), B or Alt (C)
bool nunchuk_init(int sda, int scl)
{
    (void)sda, (void)scl;
    return true;
}

bool nunchuk_read(nunchuk_t *n)
{
    const bool l = b_held(B_LEFT) || is_held(0x50), r = b_held(B_RIGHT) || is_held(0x4f);
    const bool u = b_held(B_UP) || is_held(0x52), d = b_held(B_DOWN) || is_held(0x51);
    n->ok = true;
    n->jx = l ? 0 : r ? 255 : 128;
    n->jy = u ? 255 : d ? 0 : 128;
    n->z = b_held(B_A) || is_held(0xe0) || is_held(0xe4);
    n->c = b_held(B_B) || is_held(0xe2) || is_held(0xe6);
    return true;
}

bool nunchuk_connected(void) { return true; }

// ----------------------------------------------------------------------------
// USB host
// ----------------------------------------------------------------------------
#define MAX_IF 4
typedef struct {
    bool used, keyboard;
    uint8_t num, ep;
    usb_transfer_t *xfer;
} hid_if;

static usb_host_client_handle_t client;
static usb_device_handle_t dev;
static hid_if ifs[MAX_IF];
static volatile uint8_t pending_addr;   // a new device to open (0: none)
static volatile bool gone;
static SemaphoreHandle_t ctrl_done;
static char usb_desc[48] = "NO USB DEVICE";

static void in_done(usb_transfer_t *t)
{
    hid_if *h = (hid_if *)t->context;
    if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
        if (h->keyboard) kb_report(t->data_buffer, t->actual_num_bytes);
        else ms_report(t->data_buffer, t->actual_num_bytes);
    } else if (t->status == USB_TRANSFER_STATUS_NO_DEVICE || t->status == USB_TRANSFER_STATUS_CANCELED) {
        return;                         // (gone: not submitted again)
    }
    if (dev && !gone) usb_host_transfer_submit(t);
}

static void ctrl_cb(usb_transfer_t *t)
{
    (void)t;
    xSemaphoreGive(ctrl_done);
}

// A class request to an interface (SET_PROTOCOL, SET_IDLE): no data stage
static void hid_request(uint8_t req, uint16_t value, uint8_t intf)
{
    usb_transfer_t *t;
    if (usb_host_transfer_alloc(sizeof(usb_setup_packet_t), 0, &t) != ESP_OK) return;
    usb_setup_packet_t *s = (usb_setup_packet_t *)t->data_buffer;
    s->bmRequestType = 0x21;            // host to device, class, interface
    s->bRequest = req;
    s->wValue = value;
    s->wIndex = intf;
    s->wLength = 0;
    t->num_bytes = sizeof(usb_setup_packet_t);
    t->device_handle = dev;
    t->bEndpointAddress = 0;
    t->callback = ctrl_cb;
    t->timeout_ms = 500;
    if (usb_host_transfer_submit_control(client, t) == ESP_OK) {
        // (the client task handles the events that complete it)
        for (int i = 0; i < 50 && xSemaphoreTake(ctrl_done, 0) != pdTRUE; i++)
            usb_host_client_handle_events(client, pdMS_TO_TICKS(10));
    }
    usb_host_transfer_free(t);
}

static void device_open(uint8_t addr)
{
    if (dev) return;                    // (one device at a time)
    if (usb_host_device_open(client, addr, &dev) != ESP_OK) { dev = NULL; return; }
    gone = false;
    const usb_config_desc_t *cfg;
    if (usb_host_get_active_config_descriptor(dev, &cfg) != ESP_OK) return;
    int off = 0, nk = 0, nm = 0;
    const usb_standard_desc_t *d = (const usb_standard_desc_t *)cfg;
    while ((d = usb_parse_next_descriptor_of_type(d, cfg->wTotalLength, USB_B_DESCRIPTOR_TYPE_INTERFACE, &off))) {
        const usb_intf_desc_t *in = (const usb_intf_desc_t *)d;
        if (in->bInterfaceClass != 0x03 || in->bInterfaceSubClass != 0x01 || in->bAlternateSetting != 0) continue;
        if (in->bInterfaceProtocol != 1 && in->bInterfaceProtocol != 2) continue;
        int eo = off;
        const usb_ep_desc_t *ep = NULL;
        for (int i = 0; i < in->bNumEndpoints; i++) {
            const usb_ep_desc_t *e = usb_parse_endpoint_descriptor_by_index(in, i, cfg->wTotalLength, &eo);
            if (e && (e->bEndpointAddress & 0x80) && (e->bmAttributes & 3) == 3) { ep = e; break; }
            eo = off;
        }
        if (!ep) continue;
        hid_if *h = NULL;
        for (int i = 0; i < MAX_IF && !h; i++) if (!ifs[i].used) h = &ifs[i];
        if (!h) break;
        if (usb_host_interface_claim(client, dev, in->bInterfaceNumber, 0) != ESP_OK) continue;
        h->used = true;
        h->keyboard = in->bInterfaceProtocol == 1;
        h->num = in->bInterfaceNumber;
        h->ep = ep->bEndpointAddress;
        hid_request(0x0b, 0, h->num);   // SET_PROTOCOL: boot
        hid_request(0x0a, 0, h->num);   // SET_IDLE: only on changes
        const int mps = ep->wMaxPacketSize & 0x7ff;
        if (usb_host_transfer_alloc(mps < 8 ? 8 : mps, 0, &h->xfer) != ESP_OK) { h->used = false; continue; }
        h->xfer->num_bytes = mps;
        h->xfer->device_handle = dev;
        h->xfer->bEndpointAddress = h->ep;
        h->xfer->callback = in_done;
        h->xfer->context = h;
        usb_host_transfer_submit(h->xfer);
        if (h->keyboard) nk++; else nm++;
    }
    kb_on = nk > 0;
    ms_on = nm > 0;
    snprintf(usb_desc, sizeof usb_desc, "USB:%s%s%s", nk ? " KEYBOARD" : "", nm ? " MOUSE" : "",
             nk || nm ? "" : " (NOT A KEYBOARD / MOUSE)");
    ESP_LOGI(TAG, "%s", usb_desc);
}

static void device_close(void)
{
    if (!dev) return;
    gone = true;
    for (int i = 0; i < MAX_IF; i++) {
        hid_if *h = &ifs[i];
        if (!h->used) continue;
        usb_host_endpoint_halt(dev, h->ep);
        usb_host_endpoint_flush(dev, h->ep);
        // (the transfer in flight comes back cancelled: only then is it ours to free)
        for (int k = 0; k < 10; k++) usb_host_client_handle_events(client, pdMS_TO_TICKS(2));
        usb_host_interface_release(client, dev, h->num);
        usb_host_transfer_free(h->xfer);
        memset(h, 0, sizeof *h);
    }
    usb_host_device_close(client, dev);
    dev = NULL;
    kb_on = ms_on = false;
    kb_release_all();
    ms_buttons = 0;
    snprintf(usb_desc, sizeof usb_desc, "NO USB DEVICE");
    ESP_LOGI(TAG, "USB device gone");
}

static void client_event(const usb_host_client_event_msg_t *m, void *arg)
{
    (void)arg;
    if (m->event == USB_HOST_CLIENT_EVENT_NEW_DEV) pending_addr = m->new_dev.address;
    else if (m->event == USB_HOST_CLIENT_EVENT_DEV_GONE) gone = true;
}

static void usb_lib_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

static void input_task(void *arg)
{
    (void)arg;
    bool usb_ok = false;
    const usb_host_config_t hc = { .skip_phy_setup = false, .intr_flags = ESP_INTR_FLAG_LEVEL1 };
#ifdef CYD_HEADLESS_TEST
    if (0) {                            // (QEMU has no USB controller: it asserts)
#else
    if (usb_host_install(&hc) == ESP_OK) {
#endif
        xTaskCreatePinnedToCore(usb_lib_task, "usb_lib", 4096, NULL, 11, NULL, 0);
        const usb_host_client_config_t cc = {
            .is_synchronous = false, .max_num_event_msg = 5,
            .async = { .client_event_callback = client_event, .callback_arg = NULL },
        };
        usb_ok = usb_host_client_register(&cc, &client) == ESP_OK;
    }
    if (!usb_ok) ESP_LOGE(TAG, "no USB host");
    for (;;) {
        if (usb_ok) {
            usb_host_client_handle_events(client, pdMS_TO_TICKS(5));
            if (gone) device_close();
            if (pending_addr) {
                const uint8_t a = pending_addr;
                pending_addr = 0;
                device_open(a);
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        buttons_scan();
        // the typed key repeating
        const int64_t now = esp_timer_get_time();
        if (typed_usage >= 0 && is_held(typed_usage) && now >= repeat_at) {
            type_usage(typed_usage, is_held(0xe1) || is_held(0xe5));
            repeat_at = now + 60000;
        }
    }
}

void kit_usb_info(char *buf, int n) { snprintf(buf, (size_t)n, "%s", usb_desc); }

void kit_input_start(void)
{
    static bool started;
    if (started) return;
    started = true;
    ctrl_done = xSemaphoreCreateBinary();
    buttons_init();
    xTaskCreatePinnedToCore(input_task, "kit_input", 4096, NULL, 11, NULL, 0);
}
