// SPDX-License-Identifier: GPL-2.0-or-later
// QMK's timer driver for the backlight (platforms/chibios/drivers/backlight_timer.c), with one duty for each of the three bands, so
// that the wave can run. Steady light and breathing are as there, to the step.

#include "quantum.h"
#include "backlight.h"
#include "backlight_driver_common.h"
#include "backlight_flow2.h"

#ifndef BACKLIGHT_GPT_DRIVER
#    define BACKLIGHT_GPT_DRIVER GPTD15
#endif

#define BANDS 3
#define BREATHING_STEPS 128
// How much later in the breath each band is than the one above: 24 of 128 steps, 1.1 s.
#define WAVE_GAP 24

static const pin_t band_pins[BANDS] = BACKLIGHT_PINS; // from the top

// The step of 256 at which each band goes off. 0: it doesn't come on.
static volatile uint8_t off_at[BANDS];
static uint16_t         duty; // what QMK's driver calls s_duty, for all bands

static bool     breathing;
static bool     wave;
static uint16_t breathing_counter;

// See http://jared.geek.nz/2013/feb/linear-led-pwm
static uint16_t cie_lightness(uint16_t v) {
    if (v <= 5243)    // if below 8% of max
        return v / 9; // same as dividing by 900%
    else {
        uint32_t y = (((uint32_t)v + 10486) << 8) / (10486 + 0xFFFFUL); // add 16% of max and compare
        // to get a useful result with integer division, we shift left in the expression above
        // and revert what we've done again after squaring.
        y = y * y * y >> 8;
        if (y > 0xFFFFUL) // prevent overflow
            return 0xFFFFU;
        else
            return (uint16_t)y;
    }
}

static uint8_t off_step(uint16_t d) {
    return d > 256 ? d / 256 : 0; // QMK switches on at step 0 only above 256, and off where the step is d / 256
}

static void set_band(uint8_t band, uint16_t d) {
    off_at[band] = off_step(d);
}

static void set_duty(uint16_t d) {
    duty = d;
    for (uint8_t band = 0; band < BANDS; band++) {
        set_band(band, d);
    }
}

// ---- The pins ----

void backlight_pins_init(void) {
    for (uint8_t band = 0; band < BANDS; band++) {
        gpio_set_pin_output(band_pins[band]);
        gpio_write_pin_low(band_pins[band]);
    }
}

void backlight_pins_on(void) {
    for (uint8_t band = 0; band < BANDS; band++) {
        gpio_write_pin_high(band_pins[band]);
    }
}

void backlight_pins_off(void) {
    for (uint8_t band = 0; band < BANDS; band++) {
        gpio_write_pin_low(band_pins[band]);
    }
}

// ---- The timer ----

static void timer_tick(void) {
    static uint16_t ticks;
    uint8_t         step = ++ticks & 0xFF; // QMK counts 512 ticks for each step of its breath, but a cycle is 256 of them

    if (step == 0) {
        if (breathing) {
            breathing_task();
        }
        for (uint8_t band = 0; band < BANDS; band++) {
            if (off_at[band]) {
                gpio_write_pin_high(band_pins[band]);
            }
        }
    } else {
        for (uint8_t band = 0; band < BANDS; band++) {
            if (step == off_at[band]) {
                gpio_write_pin_low(band_pins[band]);
            }
        }
    }
}

static void gpt_callback(GPTDriver *gptp) {
    (void)gptp;
    timer_tick();
}

static void timer_configure(bool enable) {
    static const GPTConfig config = {1000000, gpt_callback, 0, 0};
    static bool            started;

    if (!started) {
        gptStart(&BACKLIGHT_GPT_DRIVER, &config);
        started = true;
    }
    if (enable) {
        gptStartContinuous(&BACKLIGHT_GPT_DRIVER, config.frequency / 0xFFFF);
    } else {
        gptStopTimer(&BACKLIGHT_GPT_DRIVER);
    }
}

// ---- What QMK's backlight.c asks for ----

void backlight_init_ports(void) {
    backlight_pins_init();
    backlight_set(get_backlight_level());
    if (is_backlight_breathing()) {
        breathing_enable();
    }
}

void backlight_set(uint8_t level) {
    if (level > BACKLIGHT_LEVELS) level = BACKLIGHT_LEVELS;

    backlight_pins_off();
    set_duty(cie_lightness(0xFFFFU / BACKLIGHT_LEVELS * level));
    timer_configure(level != 0);
}

void backlight_task(void) {}

/* To generate breathing curve in python:
 * from math import sin, pi; [int(sin(x/128.0*pi)**4*255) for x in range(128)]
 */
static const uint8_t breathing_table[BREATHING_STEPS] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 17, 20, 24, 28, 32, 36, 41, 46, 51, 57, 63, 70, 76, 83, 91, 98, 106, 113, 121, 129, 138, 146, 154, 162, 170, 178, 185, 193, 200, 207, 213, 220, 225, 231, 235, 240, 244, 247, 250, 252, 253, 254, 255, 254, 253, 252, 250, 247, 244, 240, 235, 231, 225, 220, 213, 207, 200, 193, 185, 178, 170, 162, 154, 146, 138, 129, 121, 113, 106, 98, 91, 83, 76, 70, 63, 57, 51, 46, 41, 36, 32, 28, 24, 20, 17, 15, 12, 10, 8, 6, 5, 4, 3, 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

static uint16_t breath_duty(uint8_t index) {
    return cie_lightness((uint16_t)breathing_table[index] * 256 / BACKLIGHT_LEVELS * get_backlight_level());
}

void breathing_task(void) {
    uint8_t  period   = get_breathing_period();
    uint16_t interval = (uint16_t)period * 256 / BREATHING_STEPS;

    // resetting after one period to prevent ugly reset at overflow.
    breathing_counter = (breathing_counter + 1) % (period * 256);
    uint8_t index     = breathing_counter / interval % BREATHING_STEPS;

    if (!wave) {
        set_duty(breath_duty(index));
        return;
    }
    duty = breath_duty(index);
    for (uint8_t band = 0; band < BANDS; band++) {
        set_band(band, breath_duty((index + BREATHING_STEPS - band * WAVE_GAP) % BREATHING_STEPS));
    }
}

bool is_breathing(void) {
    return breathing;
}

void breathing_enable(void) {
    breathing_counter = 0;
    breathing         = true;
}

void breathing_disable(void) {
    breathing = false;
    wave      = false;
}

void breathing_pulse(void) {
    backlight_set(is_backlight_enabled() ? 0 : BACKLIGHT_LEVELS);
    wait_ms(10);
    backlight_set(is_backlight_enabled() ? get_backlight_level() : 0);
}

void backlight_wave(bool on) {
    wave = on;
}

bool backlight_is_wave(void) {
    return wave;
}
