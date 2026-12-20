// SPDX-License-Identifier: GPL-2.0-or-later
#include <string.h>
#include "quantum.h"
#include "fake.h"
#include "battery_light_hw.h"

write_t   writes[MAX_LOG];
int       nwrites;
msg_log_t msgs[MAX_LOG];
int       nmsgs;
uint32_t  sleep_requests[64];
int       nsleep;
int       hw_sleep_calls, hw_wake_calls, hw_init_calls;

uint32_t    now_ms;
bool        pin_cable, pin_charging_high = true;
uint8_t     level = 100;
uint32_t    last_activity;
bl_power_t  power_state;
bool        factory_reset;
static bool input_cable, input_high_charging;

void fake_reset(void) {
    nwrites = nmsgs = nsleep = 0;
    hw_sleep_calls = hw_wake_calls = hw_init_calls = 0;
    now_ms = 0;
    pin_cable = false;
    pin_charging_high = true;
    level = 100;
    last_activity = 0;
    power_state = BL_POWER_AWAKE;
    factory_reset = false;
}

void gpio_set_pin_input(pin_t pin) { if (pin == C15) input_cable = true; }
void gpio_set_pin_input_high(pin_t pin) { if (pin == D2) input_high_charging = true; }
bool gpio_read_pin(pin_t pin) { return pin == C15 ? pin_cable : pin_charging_high; }
uint32_t timer_read32(void) { return now_ms; }

bool fake_pins_configured(void) { return input_cable && input_high_charging; }

void battery_light_hw_init(void) { hw_init_calls++; }
static void log_write(int ch, uint8_t v) {
    if (nwrites < MAX_LOG) { writes[nwrites].t = now_ms; writes[nwrites].ch = ch; writes[nwrites].v = v; }
    nwrites++;
}
void battery_light_hw_set_charge_light(uint8_t b) { log_write(CH_CHARGE, b); }
void battery_light_hw_set_low_light(uint8_t b) { log_write(CH_LOW, b); }
void battery_light_hw_sleep(void) { hw_sleep_calls++; }
void battery_light_hw_wake(void) { hw_wake_calls++; }

uint8_t battery_light_level(void) { return level; }
void battery_light_send_radio(const uint8_t *d, uint8_t len) {
    if (nmsgs < MAX_LOG && len == 3) { msgs[nmsgs].t = now_ms; memcpy(msgs[nmsgs].b, d, 3); }
    nmsgs++;
}
uint32_t battery_light_last_activity(void) { return last_activity; }
bl_power_t battery_light_power_state(void) { return power_state; }
void battery_light_request_sleep(void) { if (nsleep < 64) sleep_requests[nsleep] = now_ms; nsleep++; }
bool battery_light_factory_reset_active(void) { return factory_reset; }
