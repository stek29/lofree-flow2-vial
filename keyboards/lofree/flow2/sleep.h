// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>

// Provided by the sleep part, besides what module.h, battery_light.h and touch_bar.h ask of it.
//
// The four steps are in wireless/lowpower.c, stopping the chip in wireless/lpwr_wb32.c, the work before and after in sleep_work.c.
// sleep.c has the rest: when the keyboard is dark, the slider's off position, and the answers to the other parts.

// The lights are off and keys ignored, but the chip runs: the slider is on off, or the keyboard wants to sleep with the cable in.
// radio_awake() tells whether it still counts as awake.
bool sleep_is_dark(void);
// The same, but only because of the slider.
bool sleep_is_slider_dark(void);
// Ends the dark state. Called at the end of waking up.
void sleep_end_dark(void);
// Ends the dark state and starts the normal wake-up. Only while radio_awake() is false.
void sleep_leave_dark(void);

// Call once at start-up.
void sleep_start(void);
// One step of going to sleep, sleeping or waking up. Call on every pass of the main loop, before everything but the long presses.
void sleep_pass(void);
// The slider's off position. Call on every pass of the main loop, after the touch bar.
void sleep_slider_pass(void);

// Asks for idle sleep, as if the idle time were over. From the connection light, when nobody was found in time.
void sleep_request_idle(void);
// Asks for switching off.
void sleep_request_off(void);
// Switching off has begun. radio_switching_off() is also true for sleep on low battery.
bool sleep_is_switching_off(void);
// Forgets all requests that wait: idle sleep, switching off, low battery sleep. Called at every change of the connection.
void sleep_drop_requests(void);
// The connection was changed while radio_awake() was false: go to the last step of waking up and start its 200 ms again.
void sleep_wake_again(void);

// For sleep_pass(): from here on the keys of the matrix count again, see sleep_work.c.
void sleep_work_keys_count(void);
