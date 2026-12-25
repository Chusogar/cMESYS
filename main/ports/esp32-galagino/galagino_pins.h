// galagino_pins.h - Till Harbaum's Galagino breadboard build
// (github.com/harbaum/galagino, galagino/config.h without CHEAP_YELLOW_DISPLAY_CONF),
// for the CYD frontends (<machine>_cyd.c) built with idf.py -DBOARD=galagino.
// Docs: ports/esp32-galagino/README.md.
//
//   ESP32 DevKit (classic ESP32, 4 MB of flash, no PSRAM)
//   2.8" 320x240 SPI TFT, ILI9341 (or ST7789: LCD=st7789), no touch
//   audio amplifier + speaker on the DAC, GPIO25
//   7 buttons to GND: UP, DOWN, LEFT, RIGHT, FIRE, START, COIN
//   (optional) a microSD module on the display's SPI bus, CS = GPIO17
//
// This is the pins block of ports/esp32-cyd/cyd.h. The display is on VSPI's
// own pins (SCLK 18, MOSI 23, CS 5: the IO_MUX ones); the microSD module
// shares that bus (MISO 19, CS 17). GPIO 12 and 15 are straps: the buttons
// on them only pull them low, which is what the boot wants anyway (12 low =
// 3.3 V flash) - but do not hold FIRE while powering on.
#pragma once

// LCD: VSPI (SPI3), shared with the microSD module
#define LCD_HOST       SPI3_HOST
#define PIN_LCD_SCLK   18
#define PIN_LCD_MOSI   23
#define PIN_LCD_MISO   19    // (the microSD's: the display does not read)
#define PIN_LCD_CS     5
#define PIN_LCD_DC     32
#define PIN_LCD_RST    27
#define PIN_LCD_BL     13
#ifndef LCD_SPI_HZ
#define LCD_SPI_HZ     (40 * 1000 * 1000)
#endif
#ifndef LCD_PANEL_ST7789
#define LCD_PANEL_ILI9341 1  // (Galagino's default; -DLCD_PANEL_ST7789 / LCD=st7789 for an ST7789)
#endif

// No touch panel (CYD_NO_TOUCH): the menus are driven by the buttons. The
// XPT2046 pins are not used; these only keep cyd.c's declarations happy.
#define CYD_NO_TOUCH   1
#define PIN_T_CLK      -1
#define PIN_T_MOSI     -1
#define PIN_T_MISO     -1
#define PIN_T_CS       -1
#define PIN_T_IRQ      -1

// microSD module (optional): on the display's bus (ql_sd_esp.c)
#define PIN_SD_SCK     18
#define PIN_SD_MOSI    23
#define PIN_SD_MISO    19
#define PIN_SD_CS      17

// Audio: the DAC on GPIO25 (dac_audio.c, DAC_AUDIO_CHAN_MASK = CH0), as Galagino

// The buttons, to GND (internal pull-ups; galagino_input.c). COIN is the
// CYD's BOOT button for the frontends (tap: coin / the machine's tap action,
// hold: its menu; held at power-on: the settings menu); the D-pad is the
// Nunchuk's stick, FIRE its Z button and START its C button.
#define PIN_BOOT_BTN   21    // COIN
#define PIN_BTN_START  22
#define PIN_BTN_LEFT   33
#define PIN_BTN_RIGHT  14
#define PIN_BTN_DOWN   15
#define PIN_BTN_UP     4
#define PIN_BTN_FIRE   12

// (no RGB LED: GPIO16 is Galagino's optional WS2812 strip, left alone)
#define PIN_LED_R      -1
#define PIN_LED_G      -1
#define PIN_LED_B      -1
