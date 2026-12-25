// kit_pins.h - the cMESYS ESP32-S3 kit (docs: ports/esp32s3-kit/README.md):
//
//   ESP32-S3-DevKitC-1 N16R8 (16 MB flash, 8 MB octal PSRAM)
//   2.8" 320x240 SPI TFT, ILI9341 (or ST7789) with XPT2046 touch and a microSD slot
//   MAX98357A I2S amplifier + a 4-8 ohm speaker
//   10 buttons to GND (D-pad, A, B, X, Y, START, SELECT = BOOT)
//   a USB keyboard and/or mouse on the DevKit's USB (OTG) port
//
// The CYD frontends (<machine>_cyd.c) build for it unchanged
// (idf.py -DBOARD=s3kit): this is the pins block of ports/esp32-cyd/cyd.h.
// GPIO 19 / 20 are the USB, 26-32 the flash, 33-37 the octal PSRAM, 43 / 44
// the serial log, 38 / 48 the DevKit's RGB LED (left free). A and B are on
// the straps 46 and 45: both read 0 at reset by their own pull-downs, and a
// button to GND only ever keeps them there.
#pragma once

// LCD: SPI2 (its MISO not used: -1)
#define LCD_HOST       SPI2_HOST
#define PIN_LCD_SCLK   12
#define PIN_LCD_MOSI   11
#define PIN_LCD_MISO   -1
#define PIN_LCD_CS     10
#define PIN_LCD_DC     9
#define PIN_LCD_RST    -1    // (the module's RESET to 3V3: a software reset)
#define PIN_LCD_BL     18
#ifndef LCD_SPI_HZ
#define LCD_SPI_HZ     (40 * 1000 * 1000)
#endif
#ifndef LCD_PANEL_ST7789
#define LCD_PANEL_ILI9341 1  // (the usual 2.8" module; -DLCD_PANEL_ST7789 for an ST7789 one)
#endif

// XPT2046 touch (bit-banged: its own pins; T_IRQ not needed)
#define PIN_T_CLK      4
#define PIN_T_MOSI     5
#define PIN_T_MISO     6
#define PIN_T_CS       7
#define PIN_T_IRQ      6     // (no IRQ line: the MISO pin, read as an input again)

// microSD: SPI3 (ql_sd_esp.c; the module's SD_* pins)
#define PIN_SD_SCK     39
#define PIN_SD_MISO    40
#define PIN_SD_MOSI    41
#define PIN_SD_CS      42

// MAX98357A (i2s_audio.c)
#define PIN_I2S_BCLK   15
#define PIN_I2S_LRCK   16
#define PIN_I2S_DOUT   17

// The buttons, to GND (internal pull-ups). SELECT is the DevKit's BOOT button
// (GPIO0): the CYD's BOOT (tap: coin / the machine's tap action, hold: menu).
#define PIN_BOOT_BTN   0
#define PIN_BTN_UP     1
#define PIN_BTN_DOWN   2
#define PIN_BTN_LEFT   21
#define PIN_BTN_RIGHT  47
#define PIN_BTN_A      46
#define PIN_BTN_B      45
#define PIN_BTN_X      14
#define PIN_BTN_Y      13
#define PIN_BTN_START  8

// (no RGB LED to drive: GPIO0, which cyd_boot sets back to an input)
#define PIN_LED_R      0
#define PIN_LED_G      0
#define PIN_LED_B      0
