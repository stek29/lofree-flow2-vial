// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>

#ifndef BATTERY_LIGHT_PIN_CHARGE_LIGHT
#    define BATTERY_LIGHT_PIN_CHARGE_LIGHT B6
#endif
#ifndef BATTERY_LIGHT_PIN_LOW_LIGHT
#    define BATTERY_LIGHT_PIN_LOW_LIGHT A8
#endif
#ifndef BATTERY_LIGHT_PIN_CHARGING
#    define BATTERY_LIGHT_PIN_CHARGING D2
#endif

// Starts both PWM outputs at 0. 256 steps, brightness 0..255 is the compare value.
void battery_light_hw_init(void);
void battery_light_hw_set_charge_light(uint8_t brightness);
void battery_light_hw_set_low_light(uint8_t brightness);
// Charging pin to an output driven low, both lights to 0, light pins to inputs with pull-down.
void battery_light_hw_sleep(void);
// Light pins back to PWM at 0. battery_light_charger_back() does the charging pin.
void battery_light_hw_wake(void);
