// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"

#define FAKE_LAYERS 6
extern const uint16_t keymaps[][MATRIX_ROWS][MATRIX_COLS];

// What Vial would change: the knob as {clockwise, counter-clockwise}, and the tap key. fake_reset() loads the real defaults.
extern uint16_t fake_knob[FAKE_LAYERS][2], fake_tap[FAKE_LAYERS];

extern uint32_t fake_now;

// Everything the code does to the outside goes into one text log.
// Entries: "KEY ea", "KEY 0" for the four default keys, "DOWN 4", "UP 4" for others, "TX 61 0D 0A", "ACT", "RESUME", "LEAVE_DARK",
// "SET_ENABLED 0|1", "PIN rx_sleep|tx_sleep|serial".
extern char fake_log[16384];
void fake_log_clear(void);
void fake_log_add(const char *fmt, ...);

void fake_reset(void);
// Bytes become readable at the given time (absolute, in ms).
void fake_rx_at(uint32_t t, const uint8_t *bytes, int n);
void fake_advance(uint32_t ms);

// state of the functions the keyboard code supplies
extern bool     fake_enabled, fake_usb_selected, fake_cable_in, fake_suspended, fake_suspend_noted,
                fake_wakeup_allowed, fake_dark, fake_switched_off, fake_keys_allowed;
extern uint32_t fake_suspend_since;
extern int      fake_tx_count;
extern uint32_t fake_tx_time[1024];
extern uint32_t fake_act_time;
extern uint32_t fake_key_time; // of the last press or release
extern uint32_t fake_press_ms; // how long QMK takes for a press, like a macro
