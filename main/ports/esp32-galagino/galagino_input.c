// galagino_input.c - the Galagino build's buttons (galagino_pins.h) as the
// CYD's controls: the D-pad, FIRE and START are the Wii Nunchuk's stick, Z
// and C (nunchuk.h); COIN is read by the frontends as their BOOT button
// (PIN_BOOT_BTN, set up by cyd_boot).
#include "nunchuk.h"
#include "cyd.h"
#include "driver/gpio.h"

static bool started;

static void buttons_start(void)
{
    if (started) return;
    gpio_config_t b = {
        .pin_bit_mask = (1ULL << PIN_BTN_UP) | (1ULL << PIN_BTN_DOWN) | (1ULL << PIN_BTN_LEFT) |
                        (1ULL << PIN_BTN_RIGHT) | (1ULL << PIN_BTN_FIRE) | (1ULL << PIN_BTN_START) |
                        (1ULL << PIN_BOOT_BTN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&b);
    started = true;
}

static inline bool held(int pin) { return gpio_get_level(pin) == 0; }

bool nunchuk_init(int sda, int scl)
{
    (void)sda, (void)scl;
    buttons_start();
    return true;
}

bool nunchuk_read(nunchuk_t *n)
{
    buttons_start();
    // the stick at its ends when a direction is held (the dead zone is 30)
    n->jx = held(PIN_BTN_LEFT) ? 0 : held(PIN_BTN_RIGHT) ? 255 : 128;
    n->jy = held(PIN_BTN_DOWN) ? 0 : held(PIN_BTN_UP) ? 255 : 128;
    n->z = held(PIN_BTN_FIRE);
    n->c = held(PIN_BTN_START);
    n->ok = true;
    return true;
}

bool nunchuk_connected(void) { return true; }
