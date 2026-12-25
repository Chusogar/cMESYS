// kit_input.h - the cMESYS ESP32-S3 kit's inputs (kit_input.c): its ten
// buttons and a USB keyboard / mouse on the DevKit's USB (OTG) port.
//
// For the CYD frontends (<machine>_cyd.c) they are what the CYD has:
//   the "Nunchuk" (nunchuk.h)   D-pad or the cursor keys = the stick,
//                               A or Ctrl = Z, B or Alt = C
//   the BOOT button             SELECT (GPIO0) or F1
//   the serial console          the keyboard's characters (F2-F12 as a
//                               terminal's ESC [ n ~); START = Enter,
//                               X = Space, Y = F12 (TURBO)
//   the mouse                   cyd_mouse() (CYD_MOUSE: light guns, Star Wars)
// For the megabyte machines' frontends (<machine>_pico.c, pico_kit.c): the
// keyboard as USB HID usages, the mouse's motion and the buttons as a gamepad.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void kit_input_start(void);             // (cyd_boot)
// The keyboard as USB HID usages (0x04 = A ..., modifiers 0xE0-0xE7): held,
// and the next pressed (-1: none)
bool kit_key(int usage);
int kit_next_press(void);
// The mouse's motion since the last call (down: positive) and its buttons
// (bit 0 left, 1 right, 2 middle; 0 with no mouse)
uint32_t kit_mouse_motion(int *dx, int *dy);
// The buttons as pico_port.h's SP_* bits (D-pad, A B1, B B2, X B3, Y B4,
// SELECT coin 1, START start 1)
uint32_t kit_pad(void);
// What is on the USB port, in one line
void kit_usb_info(char *buf, int n);
