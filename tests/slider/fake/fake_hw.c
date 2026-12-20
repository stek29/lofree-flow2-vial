// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "fake_state.h"

static bool     level_b9  = true;
static bool     level_c14 = true;
static bool     input_high_b9, input_high_c14;
static uint32_t now;
static uint32_t reads;

int fake_activity_count;

void gpio_set_pin_input_high(pin_t pin) {
    if (pin == B9) input_high_b9 = true;
    if (pin == C14) input_high_c14 = true;
}

bool gpio_read_pin(pin_t pin) {
    reads++;
    return pin == B9 ? level_b9 : level_c14;
}

uint32_t timer_read32(void) { return now; }

uint32_t timer_elapsed32(uint32_t last) { return now - last; }

void last_matrix_activity_trigger(void) { fake_activity_count++; }

void fake_pins_set(bool b9, bool c14) { level_b9 = b9; level_c14 = c14; }
void fake_clock_set(uint32_t ms) { now = ms; }
uint32_t fake_pin_reads(void) { return reads; }
bool fake_pin_is_input_high(pin_t pin) { return pin == B9 ? input_high_b9 : input_high_c14; }
