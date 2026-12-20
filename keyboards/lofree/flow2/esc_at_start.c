// SPDX-License-Identifier: GPL-2.0-or-later

// Esc held while plugging in starts the bootloader (DFU).
//
// Runs in the reset handler, right after the clock and the GPIO ports are set up. Nothing else has run: no settings, USB,
// ChibiOS, or other code of ours. So it works whatever is wrong with those. RAM isn't set up yet either, so there must be no
// static variables here, and no wait_ms() or wait_us().

#include "quantum.h"
#include "bootloader.h"

#define ESC_ROW_PIN A1
#define ESC_COL_PIN C0

#define ESC_READS 10

// About 1 ms at 72 MHz, at least 3 clocks per round.
static void esc_pause(void) {
    for (uint32_t i = 0; i < 72000000 / 1000 / 3; i++) {
        __asm__ volatile("nop");
    }
}

// The row must follow the column: low with the column low, high without. A row that is stuck low doesn't count as Esc.
static bool esc_is_down(void) {
    gpio_set_pin_output(ESC_COL_PIN);
    gpio_write_pin_low(ESC_COL_PIN);
    esc_pause();
    bool low = !gpio_read_pin(ESC_ROW_PIN);

    gpio_set_pin_input_high(ESC_COL_PIN);
    esc_pause();
    return low && gpio_read_pin(ESC_ROW_PIN);
}

void early_hardware_init_post(void) {
    gpio_set_pin_input_high(ESC_COL_PIN);
    gpio_set_pin_input_high(ESC_ROW_PIN);

    // Stops at the first read without Esc, so an ordinary start takes 2 ms longer.
    for (uint8_t i = 0; i < ESC_READS; i++) {
        if (!esc_is_down()) {
            return;
        }
    }
    bootloader_jump(); // leaves the request in RAM and restarts the chip
}
