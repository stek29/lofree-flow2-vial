// SPDX-License-Identifier: GPL-2.0-or-later
#include "fake.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "touch_bar.h"
#include "touch_bar_hw.h"

uint32_t      fake_now;
layer_state_t layer_state, default_layer_state;
uint16_t      fake_knob[FAKE_LAYERS][2], fake_tap[FAKE_LAYERS];
char          fake_log[16384];

bool     fake_enabled, fake_usb_selected, fake_cable_in, fake_suspended, fake_suspend_noted, fake_wakeup_allowed,
         fake_dark, fake_switched_off, fake_keys_allowed;
uint32_t fake_suspend_since, fake_key_time, fake_press_ms;

static struct {
    uint32_t t;
    uint8_t  b;
} rxq[4096];
static int rx_head, rx_tail;

void fake_log_clear(void) {
    fake_log[0] = 0;
}

void fake_log_add(const char *fmt, ...) {
    size_t  n = strlen(fake_log);
    va_list ap;
    va_start(ap, fmt);
    if (n) fake_log[n++] = '\n';
    vsnprintf(fake_log + n, sizeof fake_log - n, fmt, ap);
    va_end(ap);
}

void fake_reset(void) {
    fake_now = 1000;
    layer_state = 0;
    default_layer_state = 1;
    for (int layer = 0; layer < FAKE_LAYERS; layer++) {
        fake_knob[layer][0] = encoder_map[layer][0][0];
        fake_knob[layer][1] = encoder_map[layer][0][1];
        fake_tap[layer]     = keymaps[layer][TOUCH_BAR_TAP_ROW][TOUCH_BAR_TAP_COL];
    }
    fake_log_clear();
    rx_head = rx_tail = 0;
    fake_tx_count = 0;
    fake_enabled = true;
    fake_usb_selected = true;
    fake_cable_in = true;
    fake_suspended = fake_suspend_noted = fake_dark = fake_switched_off = false;
    fake_wakeup_allowed = fake_keys_allowed = true;
    fake_press_ms = 0;
    fake_suspend_since = 0;
}

void fake_rx_at(uint32_t t, const uint8_t *bytes, int n) {
    for (int i = 0; i < n; i++) {
        rxq[rx_tail].t = t;
        rxq[rx_tail].b = bytes[i];
        rx_tail++;
    }
}

void fake_advance(uint32_t ms) {
    fake_now += ms;
}

uint32_t timer_read32(void) {
    return fake_now;
}

void wait_ms(uint32_t ms) {
    fake_now += ms;
}

// ---- QMK's keys and layers, in short ----

uint16_t keymap_key_to_keycode(uint8_t layer, keypos_t key) {
    if (key.row == KEYLOC_ENCODER_CW) return fake_knob[layer][0];
    if (key.row == KEYLOC_ENCODER_CCW) return fake_knob[layer][1];
    if (key.row == TOUCH_BAR_TAP_ROW && key.col == TOUCH_BAR_TAP_COL) return fake_tap[layer];
    abort();
}

uint8_t layer_switch_get_layer(keypos_t key) {
    for (int layer = FAKE_LAYERS - 1; layer > 0; layer--) {
        if (((layer_state | default_layer_state) >> layer & 1) && keymap_key_to_keycode((uint8_t)layer, key) != KC_TRNS) return (uint8_t)layer;
    }
    return 0;
}

// The four keys of the defaults are logged as the usages that QMK sends for them, all others by their keycode.
void action_exec(keyevent_t event) {
    static uint16_t down_on[2]; // the tap key, the knob
    uint16_t        down;
    keyevent_type_t type = event.key.row == KEYLOC_ENCODER_CW ? ENCODER_CW_EVENT : event.key.row == KEYLOC_ENCODER_CCW ? ENCODER_CCW_EVENT : KEY_EVENT;

    if (event.type != type) abort();
    uint16_t *place = &down_on[type != KEY_EVENT];
    if (event.pressed) *place = keymap_key_to_keycode(layer_switch_get_layer(event.key), event.key);
    down = *place;
    fake_key_time = fake_now;
    if (event.pressed) fake_now += fake_press_ms;
    switch (down) {
        case KC_VOLU: fake_log_add("KEY %x", event.pressed ? 0xE9 : 0); break;
        case KC_VOLD: fake_log_add("KEY %x", event.pressed ? 0xEA : 0); break;
        case KC_BRIU: fake_log_add("KEY %x", event.pressed ? 0x6F : 0); break;
        case KC_BRID: fake_log_add("KEY %x", event.pressed ? 0x70 : 0); break;
        default: fake_log_add("%s %x", event.pressed ? "DOWN" : "UP", down); break;
    }
}

bool touch_bar_hw_read(uint8_t *b) {
    if (rx_head < rx_tail && rxq[rx_head].t <= fake_now) {
        *b = rxq[rx_head++].b;
        return true;
    }
    return false;
}

void touch_bar_hw_init(void) {}

int      fake_tx_count;
uint32_t fake_tx_time[1024];

void touch_bar_hw_write(const uint8_t *d, uint8_t len) {
    if (fake_tx_count < 1024) fake_tx_time[fake_tx_count++] = fake_now;
    char buf[32] = "TX";
    for (int i = 0; i < len; i++) snprintf(buf + strlen(buf), 4, " %02X", d[i]);
    fake_log_add("%s", buf);
}

void touch_bar_hw_pins_rx_sleep(void) { fake_log_add("PIN rx_sleep"); }
void touch_bar_hw_pins_tx_sleep(void) { fake_log_add("PIN tx_sleep"); }
void touch_bar_hw_pin_tx_serial(void) { fake_log_add("PIN tx_serial"); }
void touch_bar_hw_pins_serial(void)   { fake_log_add("PIN serial"); }

bool touch_bar_ext_enabled(void) { return fake_enabled; }
void touch_bar_ext_set_enabled(bool e) { fake_enabled = e; fake_log_add("SET_ENABLED %d", e); }
bool touch_bar_ext_usb_selected(void) { return fake_usb_selected; }
bool touch_bar_ext_cable_in(void) { return fake_cable_in; }
bool touch_bar_ext_usb_suspended(void) { return fake_suspended; }
bool touch_bar_ext_usb_suspend_time(uint32_t *s) { *s = fake_suspend_since; return fake_suspend_noted; }
bool touch_bar_ext_usb_wakeup_allowed(void) { return fake_wakeup_allowed; }
void touch_bar_ext_usb_send_wakeup(void) { fake_log_add("RESUME"); }
uint32_t fake_act_time;
void touch_bar_ext_note_activity(void) { fake_act_time = fake_now; fake_log_add("ACT"); }
bool touch_bar_ext_dark(void) { return fake_dark; }
void touch_bar_ext_leave_dark(void) { fake_log_add("LEAVE_DARK"); fake_dark = false; fake_switched_off = false; }
bool touch_bar_ext_switched_off(void) { return fake_switched_off; }
bool touch_bar_ext_keys_allowed(void) { return fake_keys_allowed; }
