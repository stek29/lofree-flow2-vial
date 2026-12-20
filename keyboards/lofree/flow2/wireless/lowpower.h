// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// Westberry's public lowpower.h. Changed: two more modes, the names of the modes' requests, and no functions for a time-out that can be changed.

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LPWR_NORMAL = 0,
    LPWR_PRESLEEP,
    LPWR_STOP,
    LPWR_WAKEUP,
} lpwr_state_t;

typedef enum {
    LPWR_WAKEUP_NONE = 0,
    LPWR_WAKEUP_MATRIX, // a key or the touch bar
    LPWR_WAKEUP_UART,   // the radio
    LPWR_WAKEUP_CABLE,
    LPWR_WAKEUP_USB,
    LPWR_WAKEUP_ONEKEY,
    LPWR_WAKEUP_ENCODER,
    LPWR_WAKEUP_SWITCH, // the slider
} lpwr_wakeupcd_t;

// Why the keyboard sleeps. Kept from the decision until it is awake again.
typedef enum {
    LPWR_MODE_TIMEOUT = 0, // idle
    LPWR_MODE_OFF,         // the slider switched it off
    LPWR_MODE_LOW_BATTERY,
} lpwr_mode_t;

// Reading any of these is safe from the radio thread too.
lpwr_state_t lpwr_get_state(void);
lpwr_mode_t lpwr_get_mode(void);

void lpwr_set_sleep_wakeupcd(lpwr_wakeupcd_t wakeupcd);
lpwr_wakeupcd_t lpwr_get_sleep_wakeupcd(void);

// Asks for sleep. Looked at on the next pass, while awake.
void lpwr_request(lpwr_mode_t mode);
// Forgets all requests that wait.
void lpwr_drop_requests(void);
// If not awake: goes to the last step of waking up. With restart its delay counts from now, otherwise from the old time.
// Also called from the radio thread.
void lpwr_wake(bool restart);

// One step. Call on every pass of the main loop.
void lpwr_task(void);

// ---- Provided by sleep.c and sleep_work.c ----

// Going to sleep: true when the cable and the keys let it go on.
bool lpwr_is_allow_presleep_hook(void);
// Releases all keys on the radio, before switching off or sleep on low battery.
void lpwr_release_keys(void);
// Right before the pins are armed.
void lpwr_stop_hook_pre(void);
// After a stop that ends in waking up.
void lpwr_stop_hook_post(void);
// The end of waking up, after QMK's part.
void lpwr_wakeup_hook(void);

// ---- Provided by lpwr_wb32.c ----

void lpwr_exti_init(void);
void mcu_stop_mode(void);
void lpwr_clock_enable(void);
