// SPDX-License-Identifier: GPL-2.0-or-later
// The order of the main loop: flow2.c alone, with stand-ins that write down who was called. Cases M1 and M7.
#include <stdio.h>
#include "flow2.h"
#include "battery_light.h"
#include "flow2_settings.h"
#include "lights.h"
#include "long_press.h"
#include "settings_reset.h"
#include "sleep.h"
#include "slider.h"
#include "touch_bar.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"

static char     calls[1024];
static uint32_t now = 50;
static int      failures, tests;

static void call(const char *name) { strcat(strcat(calls, calls[0] ? " " : ""), name); }

flow2_settings_t flow2_settings;
layer_state_t    default_layer_state = 1;

uint32_t timer_read32(void) { return now; }
uint32_t timer_elapsed32(uint32_t last) { return now - last; }
void     wait_ms(uint32_t ms) { now += ms; }
void     gpio_set_pin_output(pin_t pin) { (void)pin; }
void     gpio_write_pin_high(pin_t pin) { (void)pin; }
uint8_t  matrix_scan(void) { return 0; }
void     keyboard_post_init_user(void) {}
uint8_t  get_highest_layer(layer_state_t state) { (void)state; return 0; }
uint32_t last_matrix_activity_time(void) { return 0; }
void     last_matrix_activity_trigger(void) {}
void     flow2_settings_load(void) {}
void     flow2_settings_save(void) {}

void lights_start(void) {}
void battery_light_init(void) {}
void slider_init(void) {}
void slider_start(void) {}
void connection_start(void) {}
void touch_bar_init(void) {}
void md_init(void) {}
bool settings_reset_running(void) { return false; }
bool md_queue_packet(const uint8_t *data, uint32_t length) { (void)data; (void)length; return true; }
uint8_t *md_getp_bat(void) { static uint8_t bat; return &bat; }

void md_send_devctrl(uint8_t cmd) { call(cmd == 0x55 ? "55" : "57"); }
void radio_send_layers(bool mac) { (void)mac; call("layers"); }
void lights_first_light(void) { call("first-light"); }

void long_press_pass(void) { call("long-press"); }
void sleep_pass(void) { call("sleep"); }
void slider_task(void) { call("slider"); }
void connection_pass(void) { call("connect-again"); }
void battery_light_task(void) { call("battery-light"); }
void lights_pass(void) { call("lights"); }
void settings_reset_pass(void) { call("erase"); }
void md_main_task(void) { call("question"); }
void connection_computer_pass(void) { call("computer"); }
void touch_bar_task(void) { call("touch-bar"); }
void touch_bar_set_options(uint32_t value) { (void)value; }
void lights_set_options(uint32_t value) { (void)value; }
void sleep_start(void) {}
void sleep_slider_pass(void) { call("slider-off"); }

static void pass_gives(const char *expected) {
    calls[0] = 0;
    housekeeping_task_kb();
    if (strcmp(calls, expected)) {
        printf("  FAIL at %u\n    expected: %s\n    got:      %s\n", now, expected, calls);
        failures++;
    }
}

#define REST "slider connect-again battery-light lights erase question computer touch-bar slider-off"

static void t_M7(void) {
    printf("t_M7\n");
    tests++;
    keyboard_post_init_kb();
    for (int i = 0; i < 100; i++, now++) pass_gives("long-press sleep question computer touch-bar slider-off");
    pass_gives("long-press sleep 55 57 slider first-light layers " REST);
}
static void t_M1(void) {
    printf("t_M1\n");
    tests++;
    for (int i = 0; i < 1000; i++, now++) pass_gives("long-press sleep " REST);
}

int main(void) {
    t_M7();
    t_M1();
    printf("%d tests, %d failed\n", tests, failures);
    return failures != 0;
}
