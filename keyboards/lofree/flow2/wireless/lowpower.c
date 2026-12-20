// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// The four steps of sleep: Westberry's public lowpower.c, qmk_westberry at commit a59fa7e7ff4320b875d3c69c5ef14d144ff1256d.
// Changed (what the user sees of it is in docs/behaviour.md):
//  - Two more reasons to sleep, "switched off" and "low battery", with requests of their own. All requests can be dropped.
//  - Never idle with USB selected. Public asks whether USB is running too.
//  - The time of step 2 is taken before the work of step 1.
//  - Stopping also needs an empty radio queue.
//  - What a wake-up means depends on the reason. Public wakes up for everything but the radio.
//  - "Last pin: none" is set after the work before the stop, not before it.
//  - No lock around the arming, as each pin takes its own.
//  - A barrier after the interrupts are allowed again.
// Left out: RGB, settings that nobody changes while running, and the weak functions. Without lpwr_wb32.c the build must fail,
// not give a keyboard that never stops or never wakes. What the radio thread uses is volatile, and md_receive_host_cb() is
// radio_host_state() in sleep.c.

#include "quantum.h"
#include <ch.h>
#include "suspend.h"
#include "connection.h"
#include "lowpower.h"
#include "module.h"
#include "smsg.h"

#ifndef LPWR_TIMEOUT
#    define LPWR_TIMEOUT 300000 // 5min
#endif

#ifndef LPWR_PRESLEEP_DELAY
#    define LPWR_PRESLEEP_DELAY 200
#endif

#ifndef LPWR_STOP_DELAY
#    define LPWR_STOP_DELAY 200
#endif

#ifndef LPWR_WAKEUP_DELAY
#    define LPWR_WAKEUP_DELAY 200
#endif

static volatile lpwr_state_t    lpwr_state     = LPWR_NORMAL;
static volatile lpwr_mode_t     lpwr_mode      = LPWR_MODE_TIMEOUT;
static volatile uint32_t        lpwr_timestamp = 0x00;
static volatile lpwr_wakeupcd_t lpwr_wakeupcd  = LPWR_WAKEUP_NONE;

// One for each mode.
static volatile bool lpwr_requested[LPWR_MODE_LOW_BATTERY + 1];

// In QMK, but in no header.
void last_matrix_activity_trigger(void);
void matrix_init_pins(void);

lpwr_state_t lpwr_get_state(void) {
    return lpwr_state;
}

lpwr_mode_t lpwr_get_mode(void) {
    return lpwr_mode;
}

static void lpwr_update_timestamp(void) {
    lpwr_timestamp = sync_timer_read32();
}

// Called from the pin interrupts.
void lpwr_set_sleep_wakeupcd(lpwr_wakeupcd_t wakeupcd) {
    lpwr_wakeupcd = wakeupcd;
}

lpwr_wakeupcd_t lpwr_get_sleep_wakeupcd(void) {
    return lpwr_wakeupcd;
}

void lpwr_request(lpwr_mode_t mode) {
    lpwr_requested[mode] = true;
}

void lpwr_drop_requests(void) {
    for (uint8_t i = 0; i < ARRAY_SIZE(lpwr_requested); i++) {
        lpwr_requested[i] = false;
    }
}

void lpwr_wake(bool restart) {
    ATOMIC_BLOCK_RESTORESTATE {
        if (lpwr_state != LPWR_NORMAL) {
            if (restart) {
                lpwr_update_timestamp();
            }
            lpwr_state = LPWR_WAKEUP;
        }
    }
}

static void lpwr_enter_stop(void) {
    lpwr_exti_init();

    // By PRIMASK. A lock by priority would also keep the pins from waking the chip.
    chSysDisable();
    mcu_stop_mode();
    lpwr_clock_enable();
    matrix_init_pins();
    chSysEnable();
    // The interrupt of the pin that woke the chip runs now and sets lpwr_wakeupcd. Without this line the processor may read that first.
    __ISB();
}

static bool lpwr_take_request(lpwr_mode_t mode) {
    bool requested = lpwr_requested[mode];

    lpwr_requested[mode] = false;
    return requested;
}

// If several reasons apply, the last one counts.
static bool lpwr_is_allow_timeout(void) {
    bool requested = lpwr_take_request(LPWR_MODE_TIMEOUT); // thrown away on USB
    bool allow     = false;

    if (connection_current() != CONN_USB && (requested || last_input_activity_elapsed() >= LPWR_TIMEOUT)) {
        lpwr_mode = LPWR_MODE_TIMEOUT;
        allow     = true;
    }
    for (lpwr_mode_t mode = LPWR_MODE_OFF; mode <= LPWR_MODE_LOW_BATTERY; mode++) {
        if (lpwr_take_request(mode)) {
            lpwr_release_keys();
            lpwr_mode = mode; // from here on the radio driver sends nothing but releases
            allow     = true;
        }
    }
    return allow;
}

static bool lpwr_is_over(uint32_t delay) {
    return sync_timer_elapsed32(lpwr_timestamp) >= delay;
}

// True if the chip should wake up, false if it stops again after another round of step 2.
static bool lpwr_is_wakeup(void) {
    lpwr_wakeupcd_t wakeupcd = lpwr_get_sleep_wakeupcd();

    switch (lpwr_mode) {
        case LPWR_MODE_OFF:
            if (wakeupcd == LPWR_WAKEUP_CABLE || wakeupcd == LPWR_WAKEUP_SWITCH) {
                mcu_reset();
            }
            return false;
        case LPWR_MODE_LOW_BATTERY:
            return wakeupcd == LPWR_WAKEUP_CABLE;
        default:
            // "None" isn't an error: an interrupt was waiting and the chip went straight through.
            return wakeupcd != LPWR_WAKEUP_NONE && wakeupcd != LPWR_WAKEUP_UART;
    }
}

static void lpwr_stop_cb(void) {
    lpwr_stop_hook_pre();
    lpwr_set_sleep_wakeupcd(LPWR_WAKEUP_NONE);
    lpwr_enter_stop();

    if (lpwr_is_wakeup()) {
        lpwr_state = LPWR_WAKEUP;
        lpwr_stop_hook_post();
    } else {
        lpwr_state = LPWR_STOP;
    }
}

static void lpwr_wakeup_cb(void) {
    suspend_wakeup_init();
    lpwr_wakeup_hook();
    last_matrix_activity_trigger();
}

void lpwr_task(void) {
    switch (lpwr_state) {
        case LPWR_NORMAL: {
            if (lpwr_is_allow_timeout()) {
                lpwr_update_timestamp();
                lpwr_state = LPWR_PRESLEEP;
            }
        } break;
        case LPWR_PRESLEEP: {
            if (lpwr_is_allow_presleep_hook() && lpwr_is_over(LPWR_PRESLEEP_DELAY)) {
                lpwr_update_timestamp();
                suspend_power_down();
                lpwr_state = LPWR_STOP;
            }
        } break;
        case LPWR_STOP: {
            if (lpwr_is_over(LPWR_STOP_DELAY) && !smsg_is_busy()) {
                lpwr_update_timestamp();
                lpwr_stop_cb();
            }
        } break;
        case LPWR_WAKEUP: {
            if (lpwr_is_over(LPWR_WAKEUP_DELAY)) {
                lpwr_wakeup_cb();
                lpwr_update_timestamp();
                lpwr_state = LPWR_NORMAL;
                lpwr_mode  = LPWR_MODE_TIMEOUT;
            }
        } break;
        default:
            break;
    }
}
