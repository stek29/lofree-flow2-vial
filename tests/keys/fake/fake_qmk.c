// SPDX-License-Identifier: GPL-2.0-or-later
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "board.h"
#include "atomic_util.h"
#include "battery_light_hw.h"
#include "backlight_driver_common.h"
#include "mousekey.h"
#include "bootloader.h"
#include "suspend.h"
#include "touch_bar_hw.h"
#include "uart.h"
#include "usb_device_state.h"
#include "usb_main.h"
#include "wireless/module.h"
#include "wireless/smsg.h"

int failures;

// ---- Log ----

static char got[65536];
bool        log_lights, log_usb;
char        all_radio[1 << 18];

static void add(const char *what) {
    if (strlen(got) + strlen(what) + 2 > sizeof(got)) abort();
    if (got[0]) strcat(got, " ");
    strcat(got, what);
}

bool got_is(const char *expected, const char *file, int line) {
    bool same = strcmp(got, expected) == 0;
    if (!same) printf("  FAIL %s:%d\n    expected: %s\n    got:      %s\n", file, line, expected, got);
    got[0] = 0;
    return same;
}

// ---- Time ----

static uint32_t now = 10;
bool            restarted;

uint32_t now_ms(void) { return now; }
void     set_clock(uint32_t ms) { now = ms; }
uint32_t timer_read32(void) { return now; }
uint32_t timer_elapsed32(uint32_t last) { return now - last; }
uint32_t sync_timer_read32(void) { return now; }
uint32_t sync_timer_elapsed32(uint32_t last) { return now - last; }

static bool radio_started;

void radio_passes(void) {
    if (!radio_started) return;
    for (int i = 0; i < (radio_silent ? 20 : 200); i++) {
        md_thread_pass();
        if (!radio_silent && !smsg_is_busy()) break;
    }
}

void wait_ms(uint32_t ms) {
    while (ms--) {
        now++;
        radio_passes();
    }
}

// ---- Pins ----

pin_mode_t  pin_modes[PIN_COUNT];
static bool levels[PIN_COUNT];

void gpio_set_pin_input(pin_t pin) { pin_modes[pin] = PIN_IN; }
void gpio_set_pin_input_high(pin_t pin) { pin_modes[pin] = PIN_IN_UP; }
void gpio_set_pin_input_low(pin_t pin) { pin_modes[pin] = PIN_IN_DOWN; }
void gpio_set_pin_output(pin_t pin) { pin_modes[pin] = PIN_OUT; }
void gpio_write_pin_low(pin_t pin) { levels[pin] = false; }
int high_writes[PIN_COUNT];
void gpio_write_pin(pin_t pin, bool high) {
    levels[pin] = high;
    high_writes[pin] += high;
}
void gpio_write_pin_high(pin_t pin) { gpio_write_pin(pin, true); }
bool gpio_read_pin(pin_t pin) { return levels[pin]; }
int  pin_level(pin_t pin) { return pin_modes[pin] == PIN_OUT ? levels[pin] : -1; }

void set_slider(slider_place_t place) {
    levels[B9]  = place == WIRED || place == WIRELESS;
    levels[C14] = place == WIRELESS || place == SLIDER_AT_OFF;
}
void set_cable(bool in) { levels[C15] = in; }

uint8_t low_light, charge_light;

// These set the pins as battery_light_hw.c does.
static void light_pins_to_pwm(void) { pin_modes[B6] = pin_modes[A8] = PIN_FUNCTION; }
void        battery_light_hw_init(void) { light_pins_to_pwm(); }
void battery_light_hw_set_charge_light(uint8_t brightness) { charge_light = brightness; }
void battery_light_hw_set_low_light(uint8_t brightness) {
    char text[8];
    low_light = brightness;
    snprintf(text, sizeof(text), "a%u", brightness);
    if (log_lights) add(text);
}
void battery_light_hw_sleep(void) {
    gpio_set_pin_output(D2);
    gpio_write_pin_low(D2);
    battery_light_hw_set_charge_light(0);
    battery_light_hw_set_low_light(0);
    gpio_set_pin_input_low(B6);
    gpio_set_pin_input_low(A8);
}
void battery_light_hw_wake(void) {
    light_pins_to_pwm();
    battery_light_hw_set_charge_light(0);
    battery_light_hw_set_low_light(0);
}

// ---- Settings ----

uint32_t saved_kb            = 0x0101000B;
bool     saved_nkro          = true;
uint8_t  saved_backlight     = 0x1F;
uint8_t  saved_default_layer = 0;
int      saved_writes;

void set_saved(uint8_t flags, uint8_t conn, uint8_t last_bluetooth, uint8_t last_wireless) {
    saved_kb = flags | (uint32_t)conn << 8 | (uint32_t)last_bluetooth << 16 | (uint32_t)last_wireless << 24;
}
bool is_saved(uint8_t flags, uint8_t conn, uint8_t last_bluetooth, uint8_t last_wireless) {
    uint32_t found = saved_kb;
    set_saved(flags, conn, last_bluetooth, last_wireless);
    bool same = found == saved_kb;
    saved_kb  = found;
    if (!same) printf("  saved are %08X\n", found);
    return same;
}

uint32_t eeconfig_read_kb(void) { return saved_kb; }
bool     log_saves;
void     eeconfig_update_kb(uint32_t value) {
    if (log_saves) {
        radio_passes(); // its thread goes on while the flash is written
        add("SAVE");
    }
    saved_writes += value != saved_kb;
    saved_kb = value;
}
void eeconfig_update_keymap(const keymap_config_t *config) {
    saved_writes += config->nkro != saved_nkro;
    saved_nkro = config->nkro;
}
void eeconfig_read_backlight(backlight_config_t *config) { config->raw = saved_backlight; }
void    eeconfig_update_backlight(const backlight_config_t *config) {
    saved_writes += config->raw != saved_backlight;
    saved_backlight = config->raw;
}
void eeconfig_disable(void) { add("ERASE"); }

// ---- Backlight, as in QMK's backlight.c ----

backlight_config_t backlight_config;
int                light_level;
bool               light_breathing;
uint32_t           light_first_on;

#ifndef REAL_BACKLIGHT_DRIVER // tests/lights has the real one
void backlight_set(uint8_t level) {
    char text[8];
    light_level = level;
    if (level && !light_first_on) light_first_on = now;
    snprintf(text, sizeof(text), "L%u", level);
    if (log_lights) add(text);
}
void backlight_pins_on(void) {
    if (log_lights) add("P1");
}
void breathing_enable(void) { light_breathing = true; }
void breathing_disable(void) { light_breathing = false; }
bool is_breathing(void) { return light_breathing; }
#endif
void backlight_level_noeeprom(uint8_t level) {
    backlight_config.level  = level;
    backlight_config.enable = level != 0;
    backlight_set(level);
}
void backlight_level(uint8_t level) {
    backlight_level_noeeprom(level);
    eeconfig_update_backlight(&backlight_config);
}
uint8_t get_backlight_level(void) { return backlight_config.level; }
bool    is_backlight_enabled(void) { return backlight_config.enable; }
bool    is_backlight_breathing(void) { return backlight_config.breathing; }
uint8_t get_breathing_period(void) { return 6; } // QMK's default

void backlight_init(void) {
    backlight_config.raw = saved_backlight;
    if (!backlight_config.valid) {
        backlight_config.raw = 0x1F;
        eeconfig_update_backlight(&backlight_config);
    }
    if (backlight_config.level > BACKLIGHT_LEVELS) backlight_config.level = BACKLIGHT_LEVELS;
    backlight_set(backlight_config.enable ? backlight_config.level : 0);
}

// ---- USB ----

USBDriver fake_usb = {.state = USB_ACTIVE};
int       wakes;
static bool woken;
bool      last_suspend_state;

void usbWakeupHost(USBDriver *usbp) {
    (void)usbp;
    wakes++;
    fake_usb.state = USB_ACTIVE; // QMK does the rest in its next pass
    woken          = true;
    add("WAKE");
}
void notify_usb_device_state_change_user(struct usb_device_state state) { (void)state; }
void computer_sleeps(bool may_wake) {
    last_suspend_state = true;
    fake_usb           = (USBDriver){.state = USB_SUSPENDED, .status = may_wake ? 2 : 0};
    notify_usb_device_state_change_kb((struct usb_device_state){.configure_state = USB_DEVICE_STATE_SUSPEND});
}

void computer_wakes(void) {
    fake_usb.state     = USB_ACTIVE;
    last_suspend_state = false;
    suspend_wakeup_init();
    notify_usb_device_state_change_kb((struct usb_device_state){.configure_state = USB_DEVICE_STATE_CONFIGURED});
}

bool            computer_there, bus_low;
static uint32_t usb_started;
int             protocol = -1;
int             usb_stops;

void usbStop(USBDriver *usbp) {
    if (log_usb && usbp->state != USB_STOP) add("u-stop");
    usbp->state = USB_STOP;
    usb_stops++;
}
void usbDisconnectBus(USBDriver *usbp) {
    if (usbp->state != USB_STOP) abort(); // our code stops USB first
    bus_low = true;
}
void restart_usb_driver(USBDriver *usbp) {
    usbp->state = USB_STOP;
    bus_low     = true;
    wait_ms(50);
    bus_low     = false;
    usbp->state = USB_READY;
    usb_started = now;
    if (log_usb) add("u-start");
}
void usb_device_state_set_protocol(usb_hid_protocol_t p) { protocol = p; }

static void computer_pass(void) {
    if (woken) {
        woken = false;
        computer_wakes();
    }
    if (!computer_there || fake_usb.state != USB_READY || now - usb_started < 100) return;
    if (last_suspend_state) {
        computer_wakes();
    } else {
        fake_usb.state = USB_ACTIVE;
    }
}

uint32_t prepared_at[16];
int      prepared;

void suspend_power_down_user(void) {}
void suspend_wakeup_init_user(void) {}
void suspend_power_down(void) {
    if (prepared < 16) prepared_at[prepared] = now;
    prepared++;
    suspend_power_down_kb();
    backlight_level_noeeprom(0);
    led_suspend();
    wait_ms(17);
}

uint8_t        computer_leds;
static uint8_t usb_leds(void) { return computer_leds; }
static void    usb_keyboard(report_keyboard_t *report) {
    char text[32];
    int  n = snprintf(text, sizeof(text), "%02X:", report->mods);
    for (int i = 0; i < KEYBOARD_REPORT_KEYS; i++) {
        if (report->keys[i]) n += snprintf(text + n, sizeof(text) - n, "%s%02X", text[n - 1] == ':' ? "" : ".", report->keys[i]);
    }
    add(text);
}
static void usb_extra(report_extra_t *report) {
    char text[8];
    snprintf(text, sizeof(text), "%c%04X", report->report_id == REPORT_ID_CONSUMER ? 'm' : 's', report->usage);
    add(text);
}
static void usb_nkro(report_nkro_t *report) {
    char text[32];
    int  n = snprintf(text, sizeof(text), "%02X:", report->mods);
    for (int code = 1; code < NKRO_REPORT_BITS * 8 && n < 28; code++) {
        if (report->bits[code >> 3] >> (code & 7) & 1) n += snprintf(text + n, sizeof(text) - n, "%s%02X", text[n - 1] == ':' ? "" : ".", code);
    }
    add(text);
}
static void usb_mouse(report_mouse_t *report) {
    char text[16];
    snprintf(text, sizeof(text), "mouse%02X", report->buttons);
    add(text);
}
host_driver_t chibios_driver = {.keyboard_leds = usb_leds, .send_keyboard = usb_keyboard, .send_nkro = usb_nkro, .send_mouse = usb_mouse, .send_extra = usb_extra};

// ---- Host, as in QMK's host.c ----

static host_driver_t *driver;
static uint16_t       last_media, last_system;

void           host_set_driver(host_driver_t *d) { driver = d; }
host_driver_t *host_get_driver(void) { return driver; }

static void send_extra(uint8_t id, uint16_t usage, uint16_t *last) {
    if (usage == *last) return;
    *last                 = usage;
    report_extra_t report = {.report_id = id, .usage = usage};
    driver->send_extra(&report);
}
void host_consumer_send(uint16_t usage) { send_extra(REPORT_ID_CONSUMER, usage, &last_media); }
void host_system_send(uint16_t usage) { send_extra(REPORT_ID_SYSTEM, usage, &last_system); }

// Only the connection part calls these two, for its "all keys up". USB stops before they leave.
void host_keyboard_send(report_keyboard_t *report) {
    (void)report;
    if (log_usb) add("u-up");
}
void host_nkro_send(report_nkro_t *report) {
    (void)report;
    if (log_usb) add("u-up");
}

// ---- Caps Lock light, as in QMK's led.c ----

static uint8_t last_leds;

static void led_set(uint8_t leds) { gpio_write_pin(B8, leds & 2); }
void        led_suspend(void) { led_set(0); }
void        led_wakeup(void) { led_set(driver->keyboard_leds()); }
static void led_task(void) {
    uint8_t leds = driver->keyboard_leds();
    if (leds == last_leds) return;
    last_leds = leds;
    led_set(leds);
}

void raw_hid_receive(uint8_t *data, uint8_t length) {
    (void)data;
    (void)length;
}

// ---- Keys and layers, as QMK handles the kinds of keys that the keymap has ----

extern const uint16_t keymaps[6][MATRIX_ROWS][MATRIX_COLS];

static uint16_t          changed_keymap[6][MATRIX_ROWS][MATRIX_COLS]; // 0: as in the keymap
static uint8_t           pressed_on[MATRIX_ROWS][MATRIX_COLS];
static report_keyboard_t keys, keys_sent;
bool                     typing_nkro;
static uint32_t          last_activity;

layer_state_t   layer_state, default_layer_state = 1;
keymap_config_t keymap_config;

uint32_t last_matrix_activity_time(void) { return last_activity; }
void     last_matrix_activity_trigger(void) { last_activity = now; }
uint32_t last_input_activity_elapsed(void) { return now - last_activity; }
uint32_t activity(void) { return last_activity; }

uint8_t get_highest_layer(layer_state_t state) {
    uint8_t layer = 0;
    while (state >>= 1) layer++;
    return layer;
}
void layer_move(uint8_t layer) { layer_state = 1 << layer; }
void set_single_persistent_default_layer(uint8_t layer) {
    saved_writes += saved_default_layer != layer;
    saved_default_layer = layer;
    default_layer_state = 1 << layer;
}

static void send_keys(void) {
    if (memcmp(&keys, &keys_sent, sizeof(keys)) == 0) return;
    keys_sent = keys;
    if (!typing_nkro) {
        driver->send_keyboard(&keys);
        return;
    }
    report_nkro_t report = {.mods = keys.mods};
    for (int i = 0; i < KEYBOARD_REPORT_KEYS; i++) {
        if (keys.keys[i]) report.bits[keys.keys[i] >> 3] |= 1 << (keys.keys[i] & 7);
    }
    driver->send_nkro(&report);
}

void clear_mods(void) { keys.mods = 0; }
void clear_weak_mods(void) {}
void clear_keys(void) { memset(keys.keys, 0, sizeof(keys.keys)); }
void send_keyboard_report(void) { send_keys(); }

report_mouse_t mouse;

report_mouse_t mousekey_get_report(void) { return mouse; }
void           mousekey_clear(void) { memset(&mouse, 0, sizeof(mouse)); }
void           mousekey_send(void) { driver->send_mouse(&mouse); } // compares nothing, as in QMK

void clear_keyboard(void) {
    memset(&keys, 0, sizeof(keys));
    host_system_send(0);
    host_consumer_send(0);
    send_keys();
    mousekey_clear();
    mousekey_send();
}

// As in QMK: every key is forgotten, without a report.
void suspend_wakeup_init(void) {
    memset(&keys, 0, sizeof(keys));
    mousekey_clear();
    host_system_send(0);
    host_consumer_send(0);
    backlight_init();
    led_wakeup();
    suspend_wakeup_init_kb();
}

static uint16_t media_usage(uint8_t code) {
    switch (code) {
        case KC_MUTE: return 0xE2;
        case KC_VOLU: return 0xE9;
        case KC_VOLD: return 0xEA;
        case KC_MNXT: return 0xB5;
        case KC_MPRV: return 0xB6;
        case KC_MPLY: return 0xCD;
        case KC_WSCH: return 0x221;
        case KC_BRIU: return 0x6F;
        case KC_BRID: return 0x70;
        default: abort();
    }
}

static void change_code(uint8_t code, bool add_it) {
    if (code >= KC_LCTL) {
        uint8_t bit = 1 << (code - KC_LCTL);
        keys.mods   = add_it ? keys.mods | bit : keys.mods & ~bit;
        send_keys();
    } else if (code >= KC_MUTE) {
        host_consumer_send(add_it ? media_usage(code) : 0);
    } else if (code >= KC_SYSTEM_POWER) {
        send_extra(REPORT_ID_SYSTEM, add_it ? 0x81 + code - KC_SYSTEM_POWER : 0, &last_system);
    } else if (code >= KC_A) {
        int place = -1;
        for (int i = KEYBOARD_REPORT_KEYS - 1; i >= 0; i--) {
            if (keys.keys[i] == code) keys.keys[i] = 0;
            if (!keys.keys[i]) place = i;
        }
        if (add_it && place >= 0) keys.keys[place] = code;
        send_keys();
    }
}
void register_code(uint8_t code) { change_code(code, true); }
void unregister_code(uint8_t code) { change_code(code, false); }

uint16_t keymap_at(uint8_t layer, uint8_t row, uint8_t col) { return keymaps[layer][row][col]; }
void     put(place_t key, uint16_t keycode) {
    for (int layer = 0; layer < 6; layer++) changed_keymap[layer][key.row][key.col] = keycode;
}

static uint16_t keycode_at(uint8_t layer, place_t key) {
    uint16_t changed = changed_keymap[layer][key.row][key.col];
    return changed ? changed : keymaps[layer][key.row][key.col];
}

static uint8_t layer_of(place_t key) {
    layer_state_t on = layer_state | default_layer_state;
    for (int layer = 5; layer > 0; layer--) {
        if ((on >> layer & 1) && keycode_at(layer, key) != KC_TRNS) return layer;
    }
    return 0;
}

bool pre_process_record_user(uint16_t keycode, keyrecord_t *record) { (void)keycode; (void)record; return true; }
bool process_record_user(uint16_t keycode, keyrecord_t *record) { (void)keycode; (void)record; return true; }

static void public_handling(uint16_t keycode, bool pressed) {
    if (keycode < 0x100) {
        if (keymap_config.no_gui && (keycode == KC_LGUI || keycode == KC_RGUI)) return;
        change_code(keycode, pressed);
    } else if (keycode >= MO(0) && keycode < MO(6)) {
        uint16_t bit = 1 << (keycode - MO(0));
        layer_state  = pressed ? layer_state | bit : layer_state & ~bit;
    } else if (keycode >= DF(0) && keycode < DF(6)) {
        if (pressed) default_layer_state = 1 << (keycode - DF(0));
    } else if (keycode == QK_BOOT) {
        if (pressed) add("DFU");
    } else if (keycode >= QK_KB_0 && keycode <= 0x7E1F) {
        // nothing
    } else if (keycode != NK_TOGG) {
        add("PUBLIC"); // nothing else should get here
    }
}

static void event(uint16_t keycode, keypos_t key, bool pressed) {
    keyrecord_t record = {.event = {.key = key, .pressed = pressed}};
    if (restarted) return;
    if (pre_process_record_kb(keycode, &record) && process_record_kb(keycode, &record)) public_handling(keycode, pressed);
}

static void loop_rest(void) {
    if (restarted) return;
    led_task();
    housekeeping_task_kb();
    radio_passes();
}

static void key_event(place_t key, bool pressed) {
    if (pressed) pressed_on[key.row][key.col] = layer_of(key);
    event(keycode_at(pressed_on[key.row][key.col], key), (keypos_t){.row = key.row, .col = key.col}, pressed);
}

// ---- The knob, and keys that our code presses ----
static uint16_t changed_knob;
void            put_on_knob(uint16_t keycode) { changed_knob = keycode; }

uint16_t keymap_key_to_keycode(uint8_t layer, keypos_t key) {
    if (key.row < MATRIX_ROWS) return keycode_at(layer, (place_t){key.row, key.col});
    return changed_knob ? changed_knob : encoder_map[layer][key.col][key.row == KEYLOC_ENCODER_CW ? 0 : 1];
}
uint8_t layer_switch_get_layer(keypos_t key) {
    layer_state_t on = layer_state | default_layer_state;
    for (int layer = 5; layer > 0; layer--) {
        if ((on >> layer & 1) && keymap_key_to_keycode(layer, key) != KC_TRNS) return layer;
    }
    return 0;
}
void action_exec(keyevent_t e) {
    static uint8_t knob_layer;
    if (e.key.row < MATRIX_ROWS) {
        key_event((place_t){e.key.row, e.key.col}, e.pressed);
        return;
    }
    if (e.pressed) knob_layer = layer_switch_get_layer(e.key);
    event(keymap_key_to_keycode(knob_layer, e.key), e.key, e.pressed);
}

static void matrix_follow(place_t key, bool pressed); // the matrix has the event already
static void matrix_key(place_t key, bool pressed) {
    computer_pass();
    matrix_follow(key, pressed);
    key_event(key, pressed);
    last_matrix_activity_trigger();
    loop_rest();
}
void down(place_t key) { matrix_key(key, true); }
void up(place_t key) { matrix_key(key, false); }
void tap(place_t key) {
    down(key);
    up(key);
}
void combo(uint16_t keycode, bool pressed) {
    event(keycode, (keypos_t){.row = 254, .col = 254}, pressed);
    loop_rest();
}

// ---- Radio: answers every packet at once ----

bool           radio_silent, radio_hides_version;
int            radio_connects_to;
static uint8_t rx[256];
static int     rx_first, rx_count;

void radio_says(const uint8_t *data, int length) {
    for (int i = 0; i < length; i++) rx[(rx_first + rx_count++) % sizeof(rx)] = data[i];
}

int  fake_lock(void) { return 0; }
void fake_unlock(const int *saved) { (void)saved; }
void uart_init(uint32_t baud) { (void)baud; }
bool uart_available(void) { return rx_count; }
uint8_t uart_read(void) {
    uint8_t data = rx[rx_first];
    rx_first     = (rx_first + 1) % sizeof(rx);
    rx_count--;
    return data;
}

void uart_transmit(const uint8_t *data, uint16_t length) {
    char text[128] = "r";
    if (length < 4 && data[0] == 0x61) return; // an answer

    for (int i = 0; i < length - 1; i++) snprintf(text + 1 + 2 * i, 3, "%02X", data[i]);
    strcat(strcat(all_radio, " "), text);

    bool question = data[0] == 0xA6 && (data[1] == 0x53 || data[1] == 0x70);
    bool battery  = data[0] == 0xA6 && data[1] >= 0x64 && data[1] <= 0x66;
    if (!radio_silent && !question && !battery && data[0] != 0xAA) add(data[0] == 0xA9 && length == 18 && !memcmp(data + 2, "Flow2-68@Lofree", 15) ? "rNAME" : text);
    if (radio_silent) return;
    radio_says((const uint8_t[]){0x61, 0x0D, 0x0A}, 3);
    if (data[0] == 0xA6 && data[1] == 0x70 && !radio_hides_version) radio_says((const uint8_t[]){0x5D, 0x30, 0x8D}, 3);
    if (data[0] == 0xA6 && radio_connects_to && data[1] == radio_connects_to) radio_says((const uint8_t[]){0x5B, 0x32, 0x8D}, 3);
}

void     md_thread_start(void) { radio_started = true; }
void     md_read_serial(uint8_t *out) { memset(out, 0, MD_SERIAL_LEN); }
uint32_t md_ident_random(uint32_t seed) { return seed; }

// ---- Touch bar: answers every command 1 ms later ----

bool       touch_bar_silent;
static int      tb_waiting, tb_position_left;
static uint8_t  tb_position[3] = {0x66, 0, 0x65};
static uint32_t tb_asked;

void touch_bar_hw_init(void) { touch_bar_hw_pins_serial(); }
bool touch_bar_hw_read(uint8_t *byte) {
    static const uint8_t answer[] = {0x61, 0x0D, 0x0A};
    if (tb_position_left) {
        *byte = tb_position[sizeof(tb_position) - tb_position_left--];
        return true;
    }
    if (!tb_waiting || now == tb_asked) return false;
    *byte = answer[3 - tb_waiting--];
    return true;
}
static bool finger_rests;
void touch_bar_hw_write(const uint8_t *data, uint8_t len) {
    if (finger_rests && data[0] == 0x61) return;
    char text[16];
    snprintf(text, sizeof(text), "t%02X%02X%02X", data[0], data[1], data[len - 1]);
    if (!touch_bar_silent) {
        add(text);
        tb_waiting = 3;
        tb_asked   = now;
    }
}
void touch_bar_hw_pins_rx_sleep(void) { pin_modes[A10] = PIN_IN_UP; }
void touch_bar_hw_pins_tx_sleep(void) { pin_modes[A9] = PIN_IN_UP; }
void touch_bar_hw_pin_tx_serial(void) { pin_modes[A9] = PIN_FUNCTION; }
void touch_bar_hw_pins_serial(void) { pin_modes[A9] = pin_modes[A10] = PIN_FUNCTION; }

// ---- Start and main loop ----

static int scan_count;

int scans(void) { return scan_count; }

// The matrix as in QMK's matrix.c, with debounce/sym_defer_g.c.
static matrix_row_t contacts[MATRIX_ROWS], raw_rows[MATRIX_ROWS], rows[MATRIX_ROWS];
static bool         debouncing;
static uint32_t     debounce_since;

void contact(place_t key, bool closed) {
    contacts[key.row] = closed ? contacts[key.row] | 1 << key.col : contacts[key.row] & ~(1 << key.col);
}
matrix_row_t matrix_get_row(uint8_t row) { return rows[row]; }
void         matrix_init(void) {
    memset(raw_rows, 0, sizeof(raw_rows));
    memset(rows, 0, sizeof(rows));
}
uint8_t matrix_scan(void) {
    scan_count++;
    if (memcmp(raw_rows, contacts, sizeof(raw_rows))) {
        memcpy(raw_rows, contacts, sizeof(raw_rows));
        debouncing     = true;
        debounce_since = now;
    } else if (debouncing && now - debounce_since >= 5) {
        memcpy(rows, raw_rows, sizeof(rows));
        debouncing = false;
    }
    return 0;
}

static matrix_row_t previous[MATRIX_ROWS];

// A key that the tests press directly: debounced at once, and scan_keys doesn't see it as new.
static void matrix_follow(place_t key, bool pressed) {
    matrix_row_t bit = (matrix_row_t)1 << key.col;
    contact(key, pressed);
    raw_rows[key.row] = pressed ? raw_rows[key.row] | bit : raw_rows[key.row] & ~bit;
    rows[key.row]     = pressed ? rows[key.row] | bit : rows[key.row] & ~bit;
    previous[key.row] = rows[key.row];
}

// As matrix_task() in QMK's keyboard.c, with its own copy of the keys.
static void scan_keys(void) {
    matrix_scan();
    if (!memcmp(previous, rows, sizeof(rows))) return;
    bool counts = should_process_keypress();
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        matrix_row_t current = rows[row], changes = current ^ previous[row];
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            if (counts && changes >> col & 1) key_event((place_t){row, col}, current >> col & 1);
        }
        previous[row] = current;
    }
    last_matrix_activity_trigger();
}
void    keyboard_post_init_user(void) {}
void    mcu_reset(void) {
    add("RESTART");
    restarted = true;
}

void start(void) {
    gpio_set_pin_output(B8);
#ifdef REAL_BACKLIGHT_DRIVER
    backlight_init_ports();
#endif
    keymap_config.nkro  = saved_nkro;
    default_layer_state = 1 << saved_default_layer;
    backlight_init();
    light_first_on = 0; // seen only if it lasts
    keyboard_post_init_kb();
    host_set_driver(&chibios_driver);
    computer_pass();
    loop_rest();
}

void run(uint32_t ms) {
    while (ms-- && !restarted) {
        now++;
        computer_pass();
        scan_keys();
        loop_rest();
    }
}

void forget(void) { got[0] = 0; }
void settle(void) {
    start();
    run(200);
    forget();
}

bool in_own_process(const char *name, void (*run)(void)) {
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        set_slider(WIRED);
        set_cable(true);
        levels[D2] = true;
        run();
        fflush(stdout);
        _exit(failures ? 1 : 0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    if (status && name) printf("%s\n", name);
    if (status && !WIFEXITED(status)) printf("  FAIL: crashed\n");
    return status != 0;
}

int run_tests(const test_t *tests, size_t count) {
    int failed = 0;
    for (size_t i = 0; i < count; i++) {
        printf("%s\n", tests[i].name);
        failed += in_own_process(NULL, tests[i].run);
    }
    printf("%zu tests, %d failed\n", count, failed);
    return failed ? 1 : 0;
}

void touch(uint8_t position) {
    tb_position[1]   = position;
    tb_position_left = sizeof(tb_position);
}

static bool finger_rests;
void rest_finger(uint32_t ms) {
    finger_rests = true;
    for (uint32_t i = 0; i < ms && !restarted; i++) {
        if (i % 10 == 0) touch(25);
        run(1);
    }
    finger_rests = false;
}

void radio_value(uint8_t packet, uint8_t value) {
    radio_says((const uint8_t[]){packet, value, (uint8_t)(packet + value)}, 3);
    radio_passes();
}
void radio_connects(void) { radio_value(0x5B, 0x32); }
void radio_loses(void) { radio_value(0x5B, 0x33); }
void radio_leds(uint8_t leds) { radio_value(0x5A, leds); }
void radio_version(uint8_t version) { radio_value(0x5D, version); }
