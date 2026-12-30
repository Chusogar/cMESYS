// ps2_ulp.h - the TTGO VGA32's PS/2 keyboard port read by the ULP (ps2_ulp.c).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define PS2ULP_VARS 128     // the ring's words in the RTC slow memory (after the program)
#define PS2ULP_RING 16      // frames (a power of two)

// Starts the ULP on the port (two RTC GPIOs); false if it could not.
bool ps2_ulp_start(int clk_gpio, int dat_gpio);
bool ps2_ulp_running(void);
// The next byte received (start, parity and stop checked), or -1.
int ps2_ulp_get(void);
// Host -> device: one byte (the ULP paused meanwhile); true if acknowledged.
bool ps2_ulp_send(uint8_t b);
// The ULP's idle counter (it changes while it runs), the frames taken and refused.
uint32_t ps2_ulp_beat(void);
void ps2_ulp_counts(uint32_t *ok, uint32_t *bad);
