// SPDX-License-Identifier: GPL-2.0-or-later
// Small stand-in for the QMK calls that battery_light.c uses.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint32_t pin_t;
#define A8 8u
#define B6 22u
#define C15 47u
#define D2 50u

void     gpio_set_pin_input(pin_t pin);
void     gpio_set_pin_input_high(pin_t pin);
bool     gpio_read_pin(pin_t pin);
uint32_t timer_read32(void);
