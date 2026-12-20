// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "slider.h"

// Defined in QMK's keyboard.c but not declared in any public header.
void last_matrix_activity_trigger(void);

#define SLIDER_STARTUP_DELAY_MS 100
#define SLIDER_CHECK_GAP_MS 50

static bool         started;
static bool         startup_done;
static uint32_t     start_time;
static uint32_t     last_check_time;
static slider_pos_t last_pos     = SLIDER_UNKNOWN;
static slider_pos_t reported_pos = SLIDER_UNKNOWN;

slider_pos_t slider_read_pins(void) {
    bool b9  = gpio_read_pin(SLIDER_PIN_B9);
    bool c14 = gpio_read_pin(SLIDER_PIN_C14);
    if (b9) {
        return c14 ? SLIDER_WIRELESS : SLIDER_WIRED;
    }
    return c14 ? SLIDER_OFF : SLIDER_UNKNOWN;
}

void slider_init(void) {
    gpio_set_pin_input_high(SLIDER_PIN_B9);
    gpio_set_pin_input_high(SLIDER_PIN_C14);
    started         = false;
    startup_done    = false;
    start_time      = 0;
    last_check_time = 0;
    last_pos        = SLIDER_UNKNOWN;
    reported_pos    = SLIDER_UNKNOWN;
}

void slider_start(void) {
    start_time = timer_read32();
    started    = true;
}

slider_pos_t slider_position(void) {
    return reported_pos;
}

// Returns true if a switch was requested.
static bool decide(slider_pos_t pos) {
    conn_t cur = connection_current();

    switch (pos) {
        case SLIDER_WIRED:
            if (cur != CONN_USB) {
                last_matrix_activity_trigger();
                connection_switch(cur, CONN_USB, false);
                return true;
            }
            return false;
        case SLIDER_WIRELESS:
            // Anything that isn't a valid wireless connection, damaged values included, goes to the last wireless.
            if (!conn_is_wireless(cur)) {
                conn_t to = connection_last_wireless();
                if (!conn_is_wireless(to)) {
                    to = CONN_BT1;
                }
                last_matrix_activity_trigger();
                connection_switch(cur, to, false);
                return true;
            }
            return false;
        default:
            // Off and unknown keep the connection but keep the keyboard awake.
            last_matrix_activity_trigger();
            return false;
    }
}

static void startup_check(void) {
    conn_t       saved = connection_current();
    slider_pos_t pos   = slider_read_pins();

    last_pos        = pos;
    reported_pos    = pos;
    last_check_time = timer_read32();

    // The radio needs the selection once after power-on, even when it is already right.
    if (!decide(pos) && conn_is_wireless(saved)) {
        connection_switch(CONN_USB, saved, false);
    }
}

static void repeated_check(void) {
    slider_pos_t pos      = slider_read_pins();
    slider_pos_t previous = last_pos;

    last_pos        = pos;
    reported_pos    = pos;
    last_check_time = timer_read32();

    if (pos == previous) {
        decide(pos);
    }
}

void slider_task(void) {
    if (!started) {
        return;
    }
    if (!startup_done) {
        if (timer_elapsed32(start_time) >= SLIDER_STARTUP_DELAY_MS) {
            startup_done = true;
            startup_check();
        }
        return;
    }
    if (timer_elapsed32(last_check_time) > SLIDER_CHECK_GAP_MS) {
        repeated_check();
    }
}

bool slider_allows_switch_to(conn_t target) {
    if (target == connection_current()) {
        return false;
    }
    if (target == CONN_USB) {
        return reported_pos == SLIDER_WIRED || reported_pos == SLIDER_UNKNOWN;
    }
    return reported_pos == SLIDER_WIRELESS || reported_pos == SLIDER_UNKNOWN;
}
