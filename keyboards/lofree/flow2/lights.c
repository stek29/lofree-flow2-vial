// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "backlight_driver_common.h"
#include "backlight_flow2.h"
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

// Bits 5 and 6 of the saved layout options, in the order of vial.json. 0: never.
#define IDLE_CHOICE_SHIFT 5
#define IDLE_CHOICE_MASK 3
static const struct {
    uint32_t wave_ms;
    uint32_t dark_ms;
} idle_choices[] = {
    {1 * 60000, 5 * 60000},
    {5 * 60000, 15 * 60000},
    {0, 5 * 60000},
    {0, 0},
};

// Half a breath of QMK's driver: from dark to the brightest.
#define HALF_BREATH_STEPS (get_breathing_period() * 256 / 2)

static bool first_light_done;

// On USB the keyboard never sleeps, so without use a steady backlight first becomes the wave, and then all goes off. Nothing of this is saved.
typedef enum { IDLE_NOT, IDLE_WAVE, IDLE_DARK } idle_t;

static idle_t   idle;
static uint8_t  idle_choice;
static uint32_t idle_since;  // not idle before this, whatever QMK's time of the last use says
static bool     from_bright; // the next breathing starts at the brightest, not from dark

// ---- Backlight ----
//
// Level 0 only stops the driver's timer. Breathing and the wave go on from where they were, unless breathing_disable() was called.

void lights_dark(void) {
    backlight_set(0);
}

static void show_steady(uint8_t level) {
    breathing_disable();
    backlight_set(level);
}

static void start_breathing(bool as_wave) {
    backlight_wave(as_wave);
    breathing_enable(); // from the start, which is dark
    if (from_bright) {
        for (uint16_t i = 0; i < HALF_BREATH_STEPS; i++) {
            breathing_task();
        }
    }
}

void lights_show_mode(void) {
    // QMK has a switch of its own, and both must say breathing.
    bool breathing_chosen = flow2_settings.light_mode == LIGHT_MODE_BREATHING && is_backlight_breathing();

    if (!first_light_done) {
        lights_dark();
    } else if (flow2_settings.light_mode == LIGHT_MODE_OFF) {
        show_steady(0);
    } else if (idle == IDLE_DARK) {
        show_steady(0);
    } else if (flow2_settings.light_mode == LIGHT_MODE_WAVE || (idle == IDLE_WAVE && !breathing_chosen)) {
        if (!is_breathing() || !backlight_is_wave()) {
            start_breathing(true);
        }
        backlight_set(get_backlight_level());
    } else if (breathing_chosen) {
        if (!is_breathing() || backlight_is_wave()) {
            start_breathing(false);
        }
        backlight_set(get_backlight_level());
    } else {
        show_steady(get_backlight_level());
    }
}

static void idle_start_again(void) {
    idle       = IDLE_NOT;
    idle_since = timer_read32();
}

void lights_new_mode(void) {
    idle_start_again();
    show_steady(0);
    lights_show_mode();
}

void lights_set_options(uint32_t value) {
    idle_choice = value >> IDLE_CHOICE_SHIFT & IDLE_CHOICE_MASK;
}

static bool key_held(void) {
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        if (matrix_get_row(row)) {
            return true;
        }
    }
    return false;
}

static void idle_pass(void) {
    if (sleep_is_dark()) {
        idle_start_again(); // shown by lights_on()
        return;
    }
    if (connection_current() != CONN_USB || key_held()) {
        idle_since = timer_read32();
    }

    uint32_t elapsed    = MIN(timer_elapsed32(idle_since), last_input_activity_elapsed()); // the second is also what sleep counts
    uint32_t wave_ms    = idle_choices[idle_choice].wave_ms;
    uint32_t dark_ms    = idle_choices[idle_choice].dark_ms;
    idle_t   now        = IDLE_NOT;

    if (dark_ms && elapsed >= dark_ms) {
        now = IDLE_DARK;
    } else if (wave_ms && elapsed >= wave_ms) {
        now = IDLE_WAVE;
    }
    if (now != idle) {
        idle        = now;
        from_bright = true;
        lights_show_mode();
        from_bright = false;
    }
}

void lights_first_light(void) {
    idle_start_again();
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
    idle_pass();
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
    idle_start_again();
    if (is_backlight_enabled() && !sleep_is_slider_dark()) {
        lights_show_mode();
    } else {
        lights_dark();
    }
    led_wakeup(); // Caps Lock
}
