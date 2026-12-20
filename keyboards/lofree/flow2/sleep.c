// SPDX-License-Identifier: GPL-2.0-or-later

// When the keyboard is dark, the slider's off position, and what the other parts ask of sleep. sleep.h says where the rest is.

#include "quantum.h"
#include "sleep.h"
#include "battery_light.h"
#include "computer.h"
#include "lights.h"
#include "slider.h"
#include "touch_bar.h"
#include "wireless/lowpower.h"
#include "wireless/module.h"

#define SLIDER_OFF_MS 10

typedef enum {
    NOT_DARK = 0,
    DARK_BY_SLIDER,
    DARK_WITH_CABLE,
} dark_t;

static dark_t   dark;
static uint32_t slider_since; // the last pass that didn't see the slider on off, or that acted on it

// ---- Dark ----

bool sleep_is_dark(void) {
    return dark != NOT_DARK;
}

bool sleep_is_slider_dark(void) {
    return dark == DARK_BY_SLIDER;
}

void sleep_end_dark(void) {
    dark = NOT_DARK;
}

void sleep_leave_dark(void) {
    sleep_end_dark();
    lpwr_wake(false); // the old time is usually long past, so it is awake with the next step
}

// ---- Steps ----

void sleep_start(void) {
    sleep_end_dark();
    slider_since = timer_read32();
}

void sleep_pass(void) {
    sleep_work_keys_count();
    lpwr_task();
}

static bool all_keys_up(void) {
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        if (matrix_get_row(row)) {
            return false;
        }
    }
    return true;
}

// Each pass of step 1. With the cable in, the keyboard stays there and is dark.
bool lpwr_is_allow_presleep_hook(void) {
    if (computer_cable_in()) {
        dark = slider_read_pins() == SLIDER_OFF ? DARK_BY_SLIDER : DARK_WITH_CABLE;
        lights_dark();
        return false;
    }
    sleep_end_dark();
    return lpwr_get_mode() != LPWR_MODE_TIMEOUT || all_keys_up();
}

// ---- Slider on off ----

void sleep_slider_pass(void) {
    if (slider_read_pins() != SLIDER_OFF) {
        if (sleep_is_slider_dark()) {
            mcu_reset();
        }
        slider_since = timer_read32();
        return;
    }
    if (radio_awake() && timer_elapsed32(slider_since) >= SLIDER_OFF_MS) {
        slider_since = timer_read32(); // and again after another 10 ms
        lights_dark();
        if (!computer_cable_in()) {
            sleep_request_off();
        }
        dark = DARK_BY_SLIDER;
    }
}

// ---- Requests ----

void sleep_request_idle(void) {
    lpwr_request(LPWR_MODE_TIMEOUT);
}

void sleep_request_off(void) {
    lpwr_request(LPWR_MODE_OFF);
}

bool sleep_is_switching_off(void) {
    return lpwr_get_mode() == LPWR_MODE_OFF;
}

void sleep_drop_requests(void) {
    lpwr_drop_requests();
}

void sleep_wake_again(void) {
    lpwr_wake(true);
}

// ---- For the radio. The first three are also called from its thread. ----

bool radio_awake(void) {
    return lpwr_get_state() == LPWR_NORMAL;
}

void radio_host_state(bool awake) {
    if (awake) {
        lpwr_wake(true);
    } else if (radio_awake()) {
        lpwr_request(LPWR_MODE_TIMEOUT);
    }
}

void radio_wake_for_data(void) {
    lpwr_wake(false);
}

bool radio_switching_off(void) {
    return lpwr_get_mode() != LPWR_MODE_TIMEOUT;
}

// ---- For the battery light ----

bl_power_t battery_light_power_state(void) {
    switch (lpwr_get_state()) {
        case LPWR_PRESLEEP:
            return BL_POWER_ABOUT_TO_SLEEP;
        case LPWR_STOP:
            return BL_POWER_ASLEEP;
        case LPWR_WAKEUP:
            return BL_POWER_WAKING;
        default:
            return BL_POWER_AWAKE;
    }
}

void battery_light_request_sleep(void) {
    lpwr_request(LPWR_MODE_LOW_BATTERY);
}

// ---- For the touch bar ----

bool touch_bar_ext_dark(void) {
    return sleep_is_dark() && !radio_awake();
}

void touch_bar_ext_leave_dark(void) {
    sleep_leave_dark();
}

bool touch_bar_ext_keys_allowed(void) {
    return radio_awake() && !sleep_is_dark() && slider_read_pins() != SLIDER_OFF;
}

bool touch_bar_ext_switched_off(void) {
    return sleep_is_dark() && radio_awake();
}
