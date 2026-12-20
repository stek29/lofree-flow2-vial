// SPDX-License-Identifier: GPL-2.0-or-later
// Stand-in for the parts of QMK that our code uses, with QMK's names and numbers. fake_qmk.c has the code.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "atomic_util.h"
#include "bootloader.h"
#include "host_driver.h"

#define PROGMEM
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MATRIX_ROWS 5
#define MATRIX_COLS 15
#define BACKLIGHT_LEVELS 4

// ---- Pins ----
typedef uint32_t pin_t;
enum { A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, B0, B1, B2, B6 = 22, B7, B8, B9, B10, B11, B12, B13, B14, B15,
       C0, C1, C2, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, C13, C14, C15, D2 = 50, PIN_COUNT = 64 };

void gpio_set_pin_input(pin_t pin);
void gpio_set_pin_input_high(pin_t pin);
void gpio_set_pin_input_low(pin_t pin);
void gpio_set_pin_output(pin_t pin);
void gpio_write_pin_low(pin_t pin);
void gpio_write_pin_high(pin_t pin);
void gpio_write_pin(pin_t pin, bool high);
bool gpio_read_pin(pin_t pin);

// ---- Time ----
uint32_t timer_read32(void);
uint32_t timer_elapsed32(uint32_t last);
uint32_t sync_timer_read32(void);
uint32_t sync_timer_elapsed32(uint32_t last);
void     wait_ms(uint32_t ms);

// ---- Keycodes ----
enum {
    KC_NO, KC_TRNS, KC_A = 0x04, KC_B, KC_C, KC_D, KC_E, KC_F, KC_G, KC_H, KC_I, KC_J, KC_K, KC_L, KC_M, KC_N, KC_O, KC_P, KC_Q, KC_R, KC_S,
    KC_T, KC_U, KC_V, KC_W, KC_X, KC_Y, KC_Z, KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9, KC_0, KC_ENT, KC_ESC, KC_BSPC, KC_TAB,
    KC_SPC, KC_MINS, KC_EQL, KC_LBRC, KC_RBRC, KC_BSLS, KC_SCLN = 0x33, KC_QUOT, KC_GRV, KC_COMM, KC_DOT, KC_SLSH, KC_CAPS, KC_F1, KC_F12 = 0x45,
    KC_PRINT_SCREEN, KC_HOME = 0x4A, KC_PGUP, KC_DEL, KC_END, KC_PGDN, KC_RGHT, KC_LEFT, KC_DOWN, KC_UP, KC_APPLICATION = 0x65,
    KC_SYSTEM_POWER = 0xA5, KC_MUTE = 0xA8, KC_VOLU, KC_VOLD, KC_MNXT, KC_MPRV, KC_MPLY = 0xAE, KC_WSCH = 0xB4, KC_BRIU = 0xBD, KC_BRID,
    KC_LCTL = 0xE0, KC_LSFT, KC_LALT, KC_LGUI, KC_RCTL, KC_RSFT, KC_RALT, KC_RGUI,
    NK_TOGG = 0x7013, OU_USB = 0x7784, BT_PRF4 = 0x7796, BT_PRF5, BL_DOWN = 0x7803, BL_UP, QK_BOOT = 0x7C00, EE_CLR = 0x7C03,
    QK_KB_0 = 0x7E00, QK_KB_1, QK_KB_2, QK_KB_3, QK_KB_4, QK_KB_11 = 0x7E0B, QK_KB_12, QK_KB_13, QK_KB_14, QK_KB_15, QK_KB_16, QK_KB_17, QK_KB_18,
    QK_KB_20 = 0x7E14,
};
#define KC_APP KC_APPLICATION
#define KC_LEFT_CTRL KC_LCTL
#define KC_LEFT_SHIFT KC_LSFT
#define KC_LEFT_GUI KC_LGUI
#define _______ KC_TRNS
#define XXXXXXX KC_NO
#define TO(n) (0x5200 + (n))
#define MO(n) (0x5220 + (n))
#define DF(n) (0x5240 + (n))

// ---- Keys and layers ----
typedef struct { uint8_t col, row; } keypos_t;
typedef enum { KEY_EVENT = 1, ENCODER_CW_EVENT, ENCODER_CCW_EVENT } keyevent_type_t;
typedef struct { keypos_t key; keyevent_type_t type; bool pressed; } keyevent_t;
typedef struct { keyevent_t event; } keyrecord_t;
typedef uint16_t layer_state_t;
typedef struct { bool no_gui, nkro; } keymap_config_t;

extern layer_state_t   layer_state, default_layer_state;
extern keymap_config_t keymap_config;

uint8_t get_highest_layer(layer_state_t state);
uint8_t layer_switch_get_layer(keypos_t key);
uint16_t keymap_key_to_keycode(uint8_t layer, keypos_t key);
void    action_exec(keyevent_t event);
void    layer_move(uint8_t layer);
void    set_single_persistent_default_layer(uint8_t layer);
void    register_code(uint8_t code);
void    unregister_code(uint8_t code);
void    clear_mods(void);
void    clear_weak_mods(void);
void    clear_keys(void);
void    clear_keyboard(void);
void    send_keyboard_report(void);

bool pre_process_record_kb(uint16_t keycode, keyrecord_t *record);
bool pre_process_record_user(uint16_t keycode, keyrecord_t *record);
bool process_record_kb(uint16_t keycode, keyrecord_t *record);
bool process_record_user(uint16_t keycode, keyrecord_t *record);

// ---- Knobs ----
#define KEYLOC_ENCODER_CW 253
#define KEYLOC_ENCODER_CCW 252
#define MAKE_EVENT(row_num, col_num, press, event_type) ((keyevent_t){.key = {.row = (row_num), .col = (col_num)}, .pressed = (press), .type = (event_type)})
#ifndef NUM_ENCODERS
#define NUM_ENCODERS 1
#endif
#define NUM_DIRECTIONS 2
#define ENCODER_CCW_CW(ccw, cw) { (cw), (ccw) }
extern const uint16_t encoder_map[][NUM_ENCODERS][NUM_DIRECTIONS];
void encoder_driver_init(void);
void encoder_driver_task(void);

// ---- VIA ----
void via_set_layout_options_kb(uint32_t value);

// ---- Main loop and start ----
uint8_t  matrix_scan(void);
typedef uint16_t matrix_row_t;
void         matrix_init(void);
matrix_row_t matrix_get_row(uint8_t row);
bool         should_process_keypress(void);
void     bootmagic_scan(void);
void     keyboard_post_init_kb(void);
void     keyboard_post_init_user(void);
void     housekeeping_task_kb(void);
uint32_t last_matrix_activity_time(void);
uint32_t last_input_activity_elapsed(void);
#ifndef MIN // QMK's util.h
#    define MIN(a, b) ((a) < (b) ? (a) : (b))
#    define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
void     last_matrix_activity_trigger(void);

// ---- Host ----
void           host_set_driver(host_driver_t *driver);
host_driver_t *host_get_driver(void);
void           host_consumer_send(uint16_t usage);
void           host_system_send(uint16_t usage);

// ---- Caps Lock light ----
void led_suspend(void);
void led_wakeup(void);

// ---- Settings ----
uint32_t eeconfig_read_kb(void);
void     eeconfig_update_kb(uint32_t value);
void     eeconfig_update_keymap(const keymap_config_t *config);
void     eeconfig_disable(void);

// ---- Backlight ----
typedef union {
    uint8_t raw;
    struct {
        uint8_t enable : 1, breathing : 1, valid : 1, level : 5;
    };
} backlight_config_t;

void    eeconfig_read_backlight(backlight_config_t *config);
void    eeconfig_update_backlight(const backlight_config_t *config);
void    backlight_set(uint8_t level);
void    backlight_level(uint8_t level);
void    backlight_level_noeeprom(uint8_t level);
uint8_t get_backlight_level(void);
bool    is_backlight_enabled(void);
void    breathing_enable(void);
void    breathing_disable(void);
bool    is_breathing(void);
bool    is_backlight_breathing(void);
uint8_t get_breathing_period(void);
void    backlight_init(void);
void    backlight_init_ports(void);
void    backlight_task(void);
void    breathing_pulse(void);
