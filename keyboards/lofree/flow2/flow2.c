// SPDX-License-Identifier: GPL-2.0-or-later

// Start-up, the main loop, and the small things that the other parts ask of the keyboard.

#include "flow2.h"
#include "battery_light.h"
#include "connection.h"
#include "flow2_settings.h"
#include "lights.h"
#include "long_press.h"
#include "settings_reset.h"
#include "sleep.h"
#include "slider.h"
#include "touch_bar.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"

// Output, high for ever, as in stock. What is connected to it isn't known; it looks like an enable line.
#define PIN_ALWAYS_HIGH C7

#define LATE_STEP_MS 100

// In QMK's keyboard.c, but in no header.
void last_matrix_activity_trigger(void);

static uint32_t start_time;
static bool     late_step_done;

// QMK would erase the settings and start DFU when Esc is held here. As in stock, only the two scans are left, so that a
// key held at power-on is known when the main loop starts. Esc at power-on is handled in esc_at_start.c.
void bootmagic_scan(void) {
    matrix_scan();
    wait_ms(5);
    matrix_scan();
}

// The last step of QMK's start-up. Settings flash, USB, matrix and backlight are ready.
void keyboard_post_init_kb(void) {
    flow2_settings_load();

    gpio_set_pin_output(PIN_ALWAYS_HIGH);
    gpio_write_pin_high(PIN_ALWAYS_HIGH);
    lights_start(); // dark until the step 100 ms later
    battery_light_init(); // with the pins for cable and charger
    slider_init();

    connection_start(); // the radio thread asks for the connection
    md_init();

    slider_start(); // its start-up check comes 100 ms from here
    start_time     = timer_read32();
    late_step_done = false;

    sleep_start();
    touch_bar_init();

    keyboard_post_init_user();
}

// Once, 100 ms after the start. The slider's start-up check is due at the same time and belongs in the middle.
static void late_step(void) {
    md_send_devctrl(MD_SND_CMD_DEVCTRL_SLEEP_BT_EN);
    md_send_devctrl(MD_SND_CMD_DEVCTRL_SLEEP_2G4_EN);

    slider_task();
    lights_first_light();

    radio_send_layers(get_highest_layer(default_layer_state) <= LAYER_MAC_FN);
}

// Each pass of the main loop, after the keys. The order is stock's.
void housekeeping_task_kb(void) {
    long_press_pass();
    sleep_pass();

    if (!late_step_done && timer_elapsed32(start_time) >= LATE_STEP_MS) {
        late_step_done = true;
        late_step();
    }
    if (late_step_done) {
        slider_task();
        connection_pass();

        battery_light_task();
        lights_pass();
        settings_reset_pass();
    }

    md_main_task(); // the battery question, but also VIA data from the radio and reports that wait
    connection_computer_pass();

    touch_bar_task();
    sleep_slider_pass();
}

// QMK calls this at start-up and at each change in Vial's Layout tab, with the saved byte.
void via_set_layout_options_kb(uint32_t value) {
    touch_bar_set_options(value);
    lights_set_options(value);
}

// ---- For the battery light ----

uint8_t battery_light_level(void) {
    return *md_getp_bat();
}

void battery_light_send_radio(const uint8_t *data, uint8_t len) {
    md_queue_packet(data, len - 1); // which adds the sum again
}

uint32_t battery_light_last_activity(void) {
    return last_matrix_activity_time();
}

bool battery_light_factory_reset_active(void) {
    return settings_reset_running();
}

// ---- For the touch bar. The rest is in computer.c and sleep.c. ----

bool touch_bar_ext_enabled(void) {
    return flow2_settings.touch_bar_on;
}

void touch_bar_ext_set_enabled(bool enabled) {
    flow2_settings.touch_bar_on = enabled;
    flow2_settings_save();
}

void touch_bar_ext_note_activity(void) {
    last_matrix_activity_trigger();
}
