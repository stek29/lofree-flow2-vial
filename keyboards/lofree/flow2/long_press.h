// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"

// Long presses. Every key is timed, up to eight at once. A ninth has no long press.

// Call for every press and release of a key.
void long_press_key(uint16_t keycode, keypos_t key, bool pressed);
// Call on every pass of the main loop, after the keys.
void long_press_pass(void);
// Forgets all keys. For the sleep part: call it at every wake-up, so that an old press can't count for a new one.
void long_press_forget(void);

// Supplied by keys.c: this key has been held for its whole time. Called once for each press.
void long_press_reached(uint16_t keycode);
