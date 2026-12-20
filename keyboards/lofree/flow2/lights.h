// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "connection.h"

// The lights: backlight, connection light and Caps Lock light. The battery light is a part of its own.
// QMK switches the Caps Lock light when the computer's or radio's value changes, and its backlight driver does the dimming.
// Except for lights_first_light(), nothing here saves anything.

// The level when the backlight is switched on, or the keyboard starts, with level 0.
#define LIGHT_LEVEL_FROM_0 2

// ---- For the start and the main loop ----

// Sets up the connection light and keeps the backlight dark. Call once at start-up.
void lights_start(void);
// The step 100 ms after the start. From here on the backlight may be lit, but now only if not dark. Level 0 becomes 2 and is saved.
void lights_first_light(void);
// Call on every pass of the main loop, after connection_pass(). Not before the step.
void lights_pass(void);

// The saved layout options of Vial: when the backlight breathes and goes off without use, on USB only.
void lights_set_options(uint32_t value);

// ---- For the keys ----

// The backlight as the mode and level in use say. Breathing goes on from where it was.
void lights_show_mode(void);
// The same after another mode was chosen: breathing starts from dark.
void lights_new_mode(void);
// A key went down or up. If the connection light is waiting, its 10 or 60 s start again.
void lights_key_event(void);
// For the erasing of the settings: all backlight LEDs fully on, or off. Ends steady light and breathing.
void lights_flash(bool on);

// ---- For the connection part ----

// A connection was chosen. Call when the radio state has been set. Starts or ends the pattern of the connection light.
void lights_connection_chosen(conn_t conn, bool pair);
// Ends the pattern and leaves the light as it is at this moment, as in stock.
void lights_end_pattern(void);
// The connection light waits for the radio to connect or to pair.
bool lights_waiting(void);

// ---- For the sleep part ----

// Before stop mode, or when the computer sleeps: the connection light's pin becomes an input. The backlight and Caps Lock are
// switched off by QMK's suspend_power_down(), which calls this.
void lights_off(void);
// Wake-up work: all as they should be now. The backlight stays dark if the slider made it dark or the first light is still to come.
// Doesn't end the connection light's pattern: choosing the connection again after this does.
void lights_on(void);
// The keyboard goes dark: backlight off. The other two are kept off by lights_pass() for as long as sleep_is_dark() is true.
// When that ends, call lights_on().
void lights_dark(void);
