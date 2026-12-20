// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "hal.h"
#include "battery_light_hw.h"

// Prescaler register 1097 on a 72 MHz timer clock, reload register 255.
#define BL_TIMER_CLOCK 72000000UL
#define BL_PWM_FREQ (BL_TIMER_CLOCK / 1098UL)
#define BL_PWM_PERIOD 256

#ifndef BATTERY_LIGHT_PWM_CHARGE
#    define BATTERY_LIGHT_PWM_CHARGE PWMD4 // timer 4 channel 1, B6 alternate function 2
#endif
#ifndef BATTERY_LIGHT_PWM_LOW
#    define BATTERY_LIGHT_PWM_LOW PWMD1 // timer 1 channel 1, A8 alternate function 1
#endif

static const PWMConfig pwm_config = {
    .frequency = BL_PWM_FREQ,
    .period    = BL_PWM_PERIOD,
    .callback  = NULL,
    .channels  = {{.mode = PWM_OUTPUT_ACTIVE_HIGH, .callback = NULL}},
};

static void light_pins_to_pwm(void) {
    palSetLineMode(BATTERY_LIGHT_PIN_CHARGE_LIGHT, PAL_MODE_ALTERNATE(2));
    palSetLineMode(BATTERY_LIGHT_PIN_LOW_LIGHT, PAL_MODE_ALTERNATE(1));
}

void battery_light_hw_set_charge_light(uint8_t brightness) {
    pwmEnableChannel(&BATTERY_LIGHT_PWM_CHARGE, 0, brightness);
}

void battery_light_hw_set_low_light(uint8_t brightness) {
    pwmEnableChannel(&BATTERY_LIGHT_PWM_LOW, 0, brightness);
}

void battery_light_hw_init(void) {
    pwmStart(&BATTERY_LIGHT_PWM_CHARGE, &pwm_config);
    pwmStart(&BATTERY_LIGHT_PWM_LOW, &pwm_config);
    battery_light_hw_set_charge_light(0);
    battery_light_hw_set_low_light(0);
    light_pins_to_pwm();
}

void battery_light_hw_sleep(void) {
    // Stock drives this pin low in sleep, and we copy it.
    gpio_set_pin_output(BATTERY_LIGHT_PIN_CHARGING);
    gpio_write_pin_low(BATTERY_LIGHT_PIN_CHARGING);
    battery_light_hw_set_charge_light(0);
    battery_light_hw_set_low_light(0);
    gpio_set_pin_input_low(BATTERY_LIGHT_PIN_CHARGE_LIGHT);
    gpio_set_pin_input_low(BATTERY_LIGHT_PIN_LOW_LIGHT);
}

void battery_light_hw_wake(void) {
    light_pins_to_pwm();
    battery_light_hw_set_charge_light(0);
    battery_light_hw_set_low_light(0);
}
