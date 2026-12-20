// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "backlight_driver_common.h"
#include "flow2_settings.h"
#include "lights.h"
#include "sleep.h"
#include "wireless/module.h"

#define LIGHTS_PIN_CONNECTION B7

#define WAITING_HALF_MS 250
#define PAIRING_HALF_MS 500
#define CONNECTED_MS 3000
#define WAITING_TIME_MS 10000
#define PAIRING_TIME_MS 60000

static bool first_light_done;

// ---- Backlight ----
//
// Level 0 only stops the driver's timer. Breathing goes on from where it was, unless breathing_disable() was called.

void lights_dark(void) {
    backlight_set(0);
}

static void show_steady(uint8_t level) {
    breathing_disable();
    backlight_set(level);
}

void lights_show_mode(void) {
    if (!first_light_done) {
        lights_dark();
    } else if (flow2_settings.light_mode == LIGHT_MODE_OFF) {
        show_steady(0);
    } else if (flow2_settings.light_mode == LIGHT_MODE_BREATHING && is_backlight_breathing()) {
        // QMK has a switch of its own, and both must say breathing.
        if (!is_breathing()) {
            breathing_enable(); // from the start, which is dark
        }
        backlight_set(get_backlight_level());
    } else {
        show_steady(get_backlight_level());
    }
}

void lights_new_mode(void) {
    show_steady(0);
    lights_show_mode();
}

void lights_first_light(void) {
    first_light_done = true;
    if (!sleep_is_dark()) {
        backlight_init(); // the saved level. With the slider on off the one in use may already be 0 for the coming stop
    }
    if (get_backlight_level() == 0) {
        backlight_level(LIGHT_LEVEL_FROM_0); // also switches it on and saves it
    }
    if (is_backlight_enabled() && !sleep_is_dark()) {
        lights_show_mode();
    }
}

void lights_flash(bool on) {
    show_steady(0);
    if (on) {
        backlight_pins_on();
    }
}

// ---- Connection light ----

typedef enum { PATTERN_NONE, PATTERN_WAITING, PATTERN_PAIRING, PATTERN_CONNECTED } pattern_t;

static pattern_t pattern;
static bool      lit;        // what the next pass writes to the pin
static uint32_t  half_since; // the last change of "lit"
static uint32_t  wait_since; // the 10 or 60 s count from here
static bool      fresh;      // just chosen: both times start at the pass that first writes the light

static void start_pattern(pattern_t new_pattern) {
    pattern    = new_pattern;
    lit        = true;
    half_since = timer_read32();
}

void lights_connection_chosen(conn_t conn, bool pair) {
    if (conn == CONN_USB) {
        lights_end_pattern();
        return;
    }
    // Bluetooth 4 and 5 have no light, and an old pattern goes on, as in stock.
    if (conn == CONN_BT4 || conn == CONN_BT5 || *md_getp_state() == MD_STATE_CONNECTED) {
        return;
    }
    start_pattern(pair ? PATTERN_PAIRING : PATTERN_WAITING);
    fresh = true;
}

void lights_end_pattern(void) {
    pattern = PATTERN_NONE;
}

bool lights_waiting(void) {
    return pattern == PATTERN_WAITING || pattern == PATTERN_PAIRING;
}

void lights_key_event(void) {
    if (lights_waiting()) {
        wait_since = timer_read32();
    }
}

// One "on" and "off" of waiting or pairing is over. Only here the light looks whether the radio has connected.
static void blink_over(void) {
    if (*md_getp_state() == MD_STATE_CONNECTED) {
        start_pattern(PATTERN_CONNECTED);
    } else if (timer_elapsed32(wait_since) >= (pattern == PATTERN_PAIRING ? PAIRING_TIME_MS : WAITING_TIME_MS)) {
        lights_end_pattern();
        sleep_request_idle();
    } else {
        start_pattern(pattern);
    }
}

// The light is written first and the time looked at after that, so a change is seen one pass later.
static void pattern_pass(void) {
    static const uint16_t half_ms[] = {
        [PATTERN_WAITING]   = WAITING_HALF_MS,
        [PATTERN_PAIRING]   = PAIRING_HALF_MS,
        [PATTERN_CONNECTED] = CONNECTED_MS,
    };

    if (pattern == PATTERN_NONE) {
        return;
    }
    gpio_write_pin(LIGHTS_PIN_CONNECTION, lit && !sleep_is_dark()); // while dark not even a short pulse
    if (fresh) {
        fresh      = false;
        half_since = timer_read32();
        wait_since = half_since;
    }
    if (pattern == PATTERN_CONNECTED && !lit) {
        lights_end_pattern();
        return;
    }
    if (timer_elapsed32(half_since) < half_ms[pattern]) {
        return;
    }
    if (lit) {
        lit        = false;
        half_since = timer_read32();
    } else {
        blink_over();
    }
}

// ---- All ----

void lights_start(void) {
    gpio_set_pin_output(LIGHTS_PIN_CONNECTION);
    gpio_write_pin_low(LIGHTS_PIN_CONNECTION);
    lights_end_pattern();
    first_light_done = false;
    lights_dark();
}

void lights_pass(void) {
    pattern_pass();
    if (sleep_is_dark()) {
        gpio_write_pin_low(LIGHTS_PIN_CONNECTION);
        led_suspend(); // Caps Lock off. QMK shows it again only when the value changes
    }
}

void lights_off(void) {
    gpio_set_pin_input_low(LIGHTS_PIN_CONNECTION);
}

void lights_on(void) {
    gpio_set_pin_output(LIGHTS_PIN_CONNECTION);
    gpio_write_pin_low(LIGHTS_PIN_CONNECTION);
    if (is_backlight_enabled() && !sleep_is_slider_dark()) {
        lights_show_mode();
    } else {
        lights_dark();
    }
    led_wakeup(); // Caps Lock
}
