// ps2.h - the TTGO VGA32's PS/2 keyboard and mouse (ps2.c) as the CYD
// frontends' inputs.
//
// Keyboard: the cursor keys, Ctrl and Alt are the Nunchuk (stick, Z, C); F1
// is the BOOT button; letters, digits, symbols, Enter, Backspace, Tab and
// F2-F12 (as a terminal's ESC [ n ~) are typed on the serial port the
// frontends read (uart_read_bytes on UART0 is wrapped). Mouse: the pointer
// on the screen; the left button held is a touch there.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

void ps2_start(void);
bool ps2_mouse_touch(int *x, int *y);   // framebuffer coordinates
// the pointer (framebuffer coordinates) and the buttons (bit 0 left, 1 right,
// 2 middle); false: no mouse
bool ps2_mouse_state(int *x, int *y, unsigned *buttons);
bool ps2_boot_held(void);
// The keyboard as USB HID usages (0x04 = A ..., modifiers 0xE0-0xE7): held,
// and the next pressed (-1: none). The mouse's motion since the last call
// (down: positive) and its buttons.
bool ps2_key(int usage);
int ps2_next_press(void);
uint32_t ps2_mouse_motion(int *dx, int *dy);
int ps2_menu_char(void);                // a typed character, or -1
void ps2_flush_keys(void);
// The keyboard's state for the menu ("PS/2 KEYBOARD: OK", or what reaches its
// CLK pin); true once it has answered
bool ps2_kb_status(char *buf, size_t n);
void vga32_pointer(bool show, int x, int y);     // (vga32.c)
