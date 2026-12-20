// SPDX-License-Identifier: GPL-2.0-or-later
// Small stand-in for the QMK calls that slider.c uses.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t pin_t;
#define B9 9u
#define C14 14u

void     gpio_set_pin_input_high(pin_t pin);
bool     gpio_read_pin(pin_t pin);
uint32_t timer_read32(void);
uint32_t timer_elapsed32(uint32_t last);

// Test controls
void     fake_pins_set(bool b9, bool c14);
void     fake_clock_set(uint32_t ms);
uint32_t fake_pin_reads(void);
bool     fake_pin_is_input_high(pin_t pin);
