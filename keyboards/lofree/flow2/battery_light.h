// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BL_POWER_AWAKE = 0,
    BL_POWER_ABOUT_TO_SLEEP,
    BL_POWER_ASLEEP,
    BL_POWER_WAKING,
} bl_power_t;

// ---- Provided by battery_light.c ----

// Sets up the pins and the PWM outputs and clears the state. Call once at keyboard start-up.
void battery_light_init(void);
// Call on every pass of the main loop.
void battery_light_task(void);
// For the sleep part: both lights off, B6 and A8 become inputs, D2 is driven low.
// May be called again while the keyboard keeps running (wired, computer asleep).
void battery_light_enter_sleep(void);
// For the sleep part: PWM outputs back, and the next situation is sent to the radio again.
// Waking counts as activity, which the sleep part has to record itself.
void battery_light_wake(void);
// For the sleep part, last in the wake-up work: D2 is an input again.
void battery_light_charger_back(void);

// ---- To be supplied by the keyboard code ----

// Battery level in percent. 100 until the first radio packet. Not checked for range.
uint8_t battery_light_level(void);
// Puts a message on the outgoing radio queue. A full queue is not reported back, the message is lost.
void battery_light_send_radio(const uint8_t *data, uint8_t len);
// timer_read32() value of the last activity. 0 if there was none. Pairing and reconnecting count as active all the time.
uint32_t battery_light_last_activity(void);
bl_power_t battery_light_power_state(void);
// Asks the sleep part for low battery sleep.
void battery_light_request_sleep(void);
// True while a hold-to-reset runs.
bool battery_light_factory_reset_active(void);
