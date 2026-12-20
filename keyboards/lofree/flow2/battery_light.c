// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "battery_light.h"
#include "battery_light_hw.h"

#ifndef BATTERY_LIGHT_PIN_CABLE
#    define BATTERY_LIGHT_PIN_CABLE C15
#endif

#define BL_START_HALF_MS 500
#define BL_FADE_CHECK_MS 25
#define BL_STEADY_CHECK_MS 300
#define BL_BLINK_HALF_MS 250
#define BL_STEADY_WAIT_MS 2000
#define BL_SLEEP_AFTER_MS 10000

#define BL_CHARGE_STEP 5
#define BL_CHARGE_MAX 510
#define BL_LOW_STEP 2
#define BL_LOW_MAX 150
#define BL_STEADY_BRIGHTNESS 255
#define BL_BLINK_BRIGHTNESS 150

#define BL_LEVEL_FADE_MAX 20
#define BL_LEVEL_BLINK_MAX 5
#define BL_LEVEL_SLEEP_MAX 3

typedef enum { BL_PAT_DARK, BL_PAT_CHARGE_FADE, BL_PAT_LOW_FADE, BL_PAT_STEADY, BL_PAT_BLINK } bl_pattern_t;
typedef enum { BL_LIGHT_NONE, BL_LIGHT_CHARGE, BL_LIGHT_LOW } bl_light_t;
typedef enum { BL_MSG_NONE, BL_MSG_CHARGING, BL_MSG_CABLE_OUT, BL_MSG_STEADY } bl_msg_t;

static const uint8_t bl_message_bytes[][3] = {
    [BL_MSG_CHARGING]  = {0xA6, 0x64, 0x0A},
    [BL_MSG_CABLE_OUT] = {0xA6, 0x65, 0x0B},
    [BL_MSG_STEADY]    = {0xA6, 0x66, 0x0C},
};

static bool     bl_started;
static uint32_t bl_last_check_time;
static uint16_t bl_check_gap;
// The start, the blink and dark after either run in two halves of bl_half_ms, each timed from the pass where it began.
static bool     bl_halves;
static uint16_t bl_half_ms;
static bool     bl_dark_half;

// Pattern of the last check that was not part of the 2 s wait. The wait belongs to it.
static bl_pattern_t bl_pattern;
static bool      bl_waited; // a wait happened since that pattern began
static uint16_t  bl_position;
static bool      bl_falling;
static bl_light_t   bl_light_in_use;

static bool     bl_wait_running;
static uint32_t bl_wait_start;

static bl_msg_t bl_last_sent;

static bool     bl_inactivity_running;
static uint32_t bl_inactivity_start;
static uint32_t bl_fade_seen_activity;
static uint32_t bl_blink_seen_activity;

// What the last check decided. Written to the lights on the following passes.
static uint8_t  bl_target_charge;
static uint8_t  bl_target_low;
static bool     bl_target_blinks;
static uint8_t  bl_written_charge;
static uint8_t  bl_written_low;
static bool     bl_reset_seen; // a factory reset was running on the last pass

void battery_light_init(void) {
    gpio_set_pin_input(BATTERY_LIGHT_PIN_CABLE);
    gpio_set_pin_input_high(BATTERY_LIGHT_PIN_CHARGING);
    battery_light_hw_init();

    bl_started             = false;
    bl_last_check_time     = 0;
    bl_check_gap           = BL_START_HALF_MS;
    bl_halves              = true;
    bl_half_ms             = BL_START_HALF_MS;
    bl_dark_half           = false;
    bl_pattern             = BL_PAT_DARK;
    bl_waited              = false;
    bl_position            = 0;
    bl_falling             = false;
    bl_light_in_use        = BL_LIGHT_NONE;
    bl_wait_running        = false;
    bl_wait_start          = 0;
    bl_last_sent           = BL_MSG_NONE;
    bl_inactivity_running  = false;
    bl_inactivity_start    = 0;
    bl_fade_seen_activity  = 0;
    bl_blink_seen_activity = 0;
    bl_target_charge       = 0;
    bl_target_low          = 0;
    bl_target_blinks       = false;
    bl_written_charge      = 0;
    bl_written_low         = 0;
    bl_reset_seen          = false;
}

void battery_light_enter_sleep(void) {
    battery_light_hw_sleep();
    bl_written_charge = 0;
    bl_written_low    = 0;
}

void battery_light_wake(void) {
    battery_light_hw_wake();
    bl_written_charge = 0;
    bl_written_low    = 0;
    bl_last_sent      = BL_MSG_NONE;
}

void battery_light_charger_back(void) {
    gpio_set_pin_input_high(BATTERY_LIGHT_PIN_CHARGING);
}

static void bl_send_once(bl_msg_t msg) {
    if (msg == bl_last_sent) {
        return;
    }
    // Counts as sent even if the radio queue drops it.
    bl_last_sent = msg;
    battery_light_send_radio(bl_message_bytes[msg], 3);
}

static void bl_restart_fade(void) {
    bl_position = 0;
    bl_falling  = false;
}

static uint8_t bl_charge_brightness(void) {
    return bl_position <= 255 ? bl_position - 1 : BL_CHARGE_MAX - bl_position;
}

static void bl_step_charge_fade(void) {
    bl_position += BL_CHARGE_STEP;
    if (bl_position > BL_CHARGE_MAX) {
        bl_position = BL_CHARGE_STEP;
    }
}

static uint8_t bl_step_low_fade(void) {
    if (!bl_falling) {
        bl_position += BL_LOW_STEP;
        if (bl_position >= BL_LOW_MAX) {
            bl_position = BL_LOW_MAX;
            bl_falling  = true;
        }
    } else {
        bl_position -= BL_LOW_STEP;
        if (bl_position <= BL_LOW_STEP) {
            bl_position = 0;
            bl_falling  = false;
        }
    }
    return bl_position ? bl_position - 1 : 0;
}

// Runs the inactivity timer for a low battery pattern. Returns true when it ran out and sleep should be requested.
static bool bl_low_battery_timer(uint32_t now, uint32_t *seen, bool may_expire) {
    uint32_t activity = battery_light_last_activity();
    if (activity != *seen) {
        *seen              = activity;
        bl_inactivity_running = true;
        bl_inactivity_start   = now;
    } else if (!bl_inactivity_running) {
        bl_inactivity_running = true;
        bl_inactivity_start   = now;
    }
    if (may_expire && now - bl_inactivity_start > BL_SLEEP_AFTER_MS) {
        bl_inactivity_running = false;
        return true;
    }
    return false;
}

static void bl_check(uint32_t now) {
    bool    cable    = gpio_read_pin(BATTERY_LIGHT_PIN_CABLE);
    bool    charging = !gpio_read_pin(BATTERY_LIGHT_PIN_CHARGING);
    uint8_t level    = battery_light_level();

    bl_target_blinks = false;
    bl_target_charge = 0;
    bl_target_low    = 0;

    if (cable) {
        bl_inactivity_running = false;
    }

    if (cable && charging) {
        bl_wait_running = false;
        bl_halves       = false;
        // The position only carries on from a charging fade that was not interrupted by another fade.
        if (bl_pattern != BL_PAT_CHARGE_FADE) {
            bl_restart_fade();
        }
        bl_pattern = BL_PAT_CHARGE_FADE;
        bl_waited  = false;
        bl_step_charge_fade();
        bl_target_charge = bl_charge_brightness();
        bl_light_in_use  = BL_LIGHT_CHARGE;
        bl_check_gap     = BL_FADE_CHECK_MS;
        bl_send_once(BL_MSG_CHARGING);
    } else if (cable) {
        if (!bl_wait_running) {
            bl_wait_running = true;
            bl_wait_start   = now;
        }
        bl_halves = false;
        if (now - bl_wait_start >= BL_STEADY_WAIT_MS) {
            bl_pattern = BL_PAT_STEADY;
            bl_waited  = false;
            bl_restart_fade();
            bl_target_charge = BL_STEADY_BRIGHTNESS;
            bl_light_in_use  = BL_LIGHT_CHARGE;
            bl_check_gap     = BL_STEADY_CHECK_MS;
            bl_send_once(BL_MSG_STEADY);
        } else {
            // The pattern before stays; only the light and the fade steps come from here.
            bl_waited = true;
            bl_step_charge_fade();
            uint8_t b = bl_charge_brightness();
            if (bl_light_in_use == BL_LIGHT_CHARGE) {
                bl_target_charge = b;
            } else if (bl_light_in_use == BL_LIGHT_LOW) {
                bl_target_low = b;
            }
            bl_check_gap = BL_FADE_CHECK_MS;
        }
    } else {
        bl_wait_running = false;
        bl_send_once(BL_MSG_CABLE_OUT);
        if (level > BL_LEVEL_BLINK_MAX && level <= BL_LEVEL_FADE_MAX) {
            if (bl_pattern != BL_PAT_LOW_FADE || bl_waited) {
                bl_restart_fade();
            }
            bl_halves  = false;
            bl_pattern = BL_PAT_LOW_FADE;
            bl_waited  = false;
            bl_target_low   = bl_step_low_fade();
            bl_light_in_use = BL_LIGHT_LOW;
            bl_check_gap    = BL_FADE_CHECK_MS;
            bl_low_battery_timer(now, &bl_fade_seen_activity, false);
        } else if (level > BL_LEVEL_FADE_MAX) {
            bl_pattern = BL_PAT_DARK;
            bl_waited  = false;
            bl_restart_fade();
            bl_light_in_use       = BL_LIGHT_NONE;
            bl_inactivity_running = false;
            // bl_check_gap stays as it was, and so do the halves of a blink
        } else {
            bl_halves  = true;
            bl_half_ms = BL_BLINK_HALF_MS;
            bl_pattern = BL_PAT_BLINK;
            bl_waited  = false;
            bl_restart_fade();
            bl_target_blinks = true;
            bl_target_low    = BL_BLINK_BRIGHTNESS;
            bl_light_in_use  = BL_LIGHT_LOW;
            if (bl_low_battery_timer(now, &bl_blink_seen_activity, level <= BL_LEVEL_SLEEP_MAX)) {
                battery_light_request_sleep();
            }
        }
    }
    if (bl_halves) {
        bl_dark_half = false;
        bl_check_gap = bl_half_ms;
    }
    bl_last_check_time = now;
}

static void bl_write_lights(void) {
    uint8_t charge = bl_target_charge;
    uint8_t low    = bl_target_low;

    if (bl_target_blinks && bl_dark_half) {
        low = 0;
    }
    bool reset = battery_light_factory_reset_active();
    if (reset) {
        // The reset part owns the low battery light meanwhile.
        charge = 0;
    }
    bl_power_t power = battery_light_power_state();
    if (power == BL_POWER_ASLEEP || power == BL_POWER_WAKING) {
        charge = 0;
        low    = 0;
    }
    // On the first pass after a reset both lights are written, as the reset part may have changed them.
    bool force = bl_reset_seen && !reset;
    bl_reset_seen = reset;
    if (force || charge != bl_written_charge) {
        battery_light_hw_set_charge_light(charge);
        bl_written_charge = charge;
    }
    if (!reset && (force || low != bl_written_low)) {
        battery_light_hw_set_low_light(low);
        bl_written_low = low;
    }
}

void battery_light_task(void) {
    uint32_t now = timer_read32();
    if (!bl_started) {
        bl_started         = true;
        bl_last_check_time = now;
    }
    // Every pass writes what the last check left, then looks at the time.
    bl_write_lights();
    if (now - bl_last_check_time >= bl_check_gap) {
        if (bl_halves && !bl_dark_half) {
            bl_dark_half       = true;
            bl_last_check_time = now;
        } else {
            bl_check(now);
        }
    }
}
