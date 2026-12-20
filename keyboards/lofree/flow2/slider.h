// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include "connection.h"

#ifndef SLIDER_PIN_B9
#    define SLIDER_PIN_B9 B9
#endif
#ifndef SLIDER_PIN_C14
#    define SLIDER_PIN_C14 C14
#endif

typedef enum {
    SLIDER_UNKNOWN = 0,
    SLIDER_WIRED,
    SLIDER_WIRELESS,
    SLIDER_OFF,
} slider_pos_t;

// Sets up the pins and clears the state. Call once at keyboard start-up, before the radio is started.
void slider_init(void);
// Call when the slider and radio set-up has ended; the start-up check runs 100 ms later.
void slider_start(void);
// Call on every pass of the main loop.
void slider_task(void);

// Position at the last check. Does not read the pins.
slider_pos_t slider_position(void);
// Reads the pins now, once each, without debounce. For the sleep part and for ignoring keys in off.
slider_pos_t slider_read_pins(void);

// Rules for short presses of connection keys, using the reported position.
bool slider_allows_switch_to(conn_t target);
