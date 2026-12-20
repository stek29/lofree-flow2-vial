// SPDX-License-Identifier: GPL-2.0-or-later
// Esc held while plugging in: esc_at_start.c with a small matrix around it.
#include <stdio.h>
#include "quantum.h"
#include "bootloader.h"

void early_hardware_init_post(void);

static int  failures, reads, jumps, released_at;
static bool esc, stuck_low, bounces, col_out, col_low, other_pin;

// Esc joins row and column, so the row is low only while the column is driven low. Others have pull-ups.
static void look(pin_t pin) { if (pin != A1 && pin != C0) other_pin = true; }
void gpio_set_pin_output(pin_t pin) { look(pin); if (pin == A1) other_pin = true; col_out = true; }
void gpio_set_pin_input_high(pin_t pin) { look(pin); if (pin == C0) col_out = false; }
void gpio_write_pin_low(pin_t pin) { look(pin); if (pin == C0) col_low = true; }
bool gpio_read_pin(pin_t pin) {
    look(pin);
    reads++;
    if (stuck_low) return false;
    bool down = esc && !(released_at && reads >= released_at) && !(bounces && reads % 7 == 0);
    return !(down && col_out && col_low);
}
void bootloader_jump(void) { jumps++; }

#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
static void power_on(const char *name) {
    printf("%s\n", name);
    reads = jumps = 0;
    col_out = col_low = other_pin = false;
    early_hardware_init_post();
    CHECK(!other_pin);
    CHECK(!col_out); // the column is an input again
    esc = stuck_low = bounces = false;
}

int main(void) {
    esc = true;
    power_on("X_held");
    CHECK(jumps == 1); CHECK(reads == 20);

    power_on("X_not_held");
    CHECK(jumps == 0); CHECK(reads <= 2);

    stuck_low = true;
    power_on("X_row_stuck_low");
    CHECK(jumps == 0);

    esc = bounces = true;
    power_on("X_contact_not_steady");
    CHECK(jumps == 0);

    // Released after any of the reads but the last
    for (int at = 1; at < 20; at += 2) {
        esc = true; released_at = at;
        power_on("X_released_during_the_check");
        CHECK(jumps == 0);
    }
    released_at = 0;
    printf("%d failed\n", failures);
    return failures != 0;
}
