// SPDX-License-Identifier: GPL-2.0-or-later
#include QMK_KEYBOARD_H

// clang-format off
const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [LAYER_MAC] = LAYOUT_65_ansi(
        KC_ESC,  KC_1,    KC_2,    KC_3,    KC_4,    KC_5,    KC_6,    KC_7,    KC_8,    KC_9,    KC_0,    KC_MINS, KC_EQL,  KC_BSPC, KC_DEL,
        KC_TAB,  KC_Q,    KC_W,    KC_E,    KC_R,    KC_T,    KC_Y,    KC_U,    KC_I,    KC_O,    KC_P,    KC_LBRC, KC_RBRC, KC_BSLS, KC_GRV,
        KC_CAPS, KC_A,    KC_S,    KC_D,    KC_F,    KC_G,    KC_H,    KC_J,    KC_K,    KC_L,    KC_SCLN, KC_QUOT,          KC_ENT,  KC_HOME,
        KC_LSFT,          KC_Z,    KC_X,    KC_C,    KC_V,    KC_B,    KC_N,    KC_M,    KC_COMM, KC_DOT,  KC_SLSH, KC_RSFT, KC_UP,   KC_END,
        KC_LCTL, KC_LALT, KC_LGUI,                            KC_SPC,                    KC_RGUI, MO(LAYER_MAC_FN), KC_RALT, KC_LEFT, KC_DOWN, KC_RGHT
    ),
    [LAYER_MAC_FN] = LAYOUT_65_ansi(
        _______, KC_BRID, KC_BRIU, LF_MCTL, KC_WSCH, BL_DOWN, BL_UP,   KC_MPRV, KC_MPLY, KC_MNXT, KC_MUTE, KC_VOLD, KC_VOLU, MO(LAYER_BACKSPACE), LF_LOCK,
        LF_NUMF, LF_BT1,  LF_BT2,  LF_BT3,  LF_2G4,  _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______, KC_PGUP,
        MO(LAYER_SHIFT),  _______, _______, _______, _______, NK_TOGG, TO(LAYER_WIN), XXXXXXX, _______, _______, _______, _______, _______, KC_PGDN,
        _______, _______, _______,                            LF_TBAR,                   _______, _______, _______, LF_BLNX, _______, LF_BLPV
    ),
    [LAYER_WIN] = LAYOUT_65_ansi(
        KC_ESC,  KC_1,    KC_2,    KC_3,    KC_4,    KC_5,    KC_6,    KC_7,    KC_8,    KC_9,    KC_0,    KC_MINS, KC_EQL,  KC_BSPC, KC_DEL,
        KC_TAB,  KC_Q,    KC_W,    KC_E,    KC_R,    KC_T,    KC_Y,    KC_U,    KC_I,    KC_O,    KC_P,    KC_LBRC, KC_RBRC, KC_BSLS, KC_GRV,
        KC_CAPS, KC_A,    KC_S,    KC_D,    KC_F,    KC_G,    KC_H,    KC_J,    KC_K,    KC_L,    KC_SCLN, KC_QUOT,          KC_ENT,  KC_HOME,
        KC_LSFT,          KC_Z,    KC_X,    KC_C,    KC_V,    KC_B,    KC_N,    KC_M,    KC_COMM, KC_DOT,  KC_SLSH, KC_RSFT, KC_UP,   KC_END,
        KC_LCTL, KC_LGUI, KC_LALT,                            KC_SPC,                    KC_RALT, MO(LAYER_WIN_FN), KC_RCTL, KC_LEFT, KC_DOWN, KC_RGHT
    ),
    [LAYER_WIN_FN] = LAYOUT_65_ansi(
        _______, KC_BRID, KC_BRIU, LF_MCTL, KC_WSCH, BL_DOWN, BL_UP,   KC_MPRV, KC_MPLY, KC_MNXT, KC_MUTE, KC_VOLD, KC_VOLU, MO(LAYER_BACKSPACE), LF_LOCK,
        LF_NUMF, LF_BT1,  LF_BT2,  LF_BT3,  LF_2G4,  _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______, KC_PGUP,
        MO(LAYER_SHIFT),  _______, _______, _______, _______, NK_TOGG, XXXXXXX, TO(LAYER_MAC), _______, _______, _______, _______, _______, KC_PGDN,
        _______, _______, _______,                            LF_TBAR,                   _______, _______, KC_APP,  LF_BLNX, _______, LF_BLPV
    ),
    [LAYER_SHIFT] = LAYOUT_65_ansi(
        QK_BOOT, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, EE_CLR,  _______,
        LF_SWAP, _______, LF_BT2F, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______, _______,
        _______,          _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______,                            _______,                   _______, _______, _______, _______, _______, _______
    ),
    [LAYER_BACKSPACE] = LAYOUT_65_ansi(
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______, _______,
        EE_CLR,           _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,
        _______, _______, _______,                            _______,                   _______, _______, _______, _______, _______, _______
    ),
};

// The touch bar: counter-clockwise is a rising position. The key for a tap has no switch in the matrix and is empty (KC_NO) above.
const uint16_t PROGMEM encoder_map[][NUM_ENCODERS][NUM_DIRECTIONS] = {
    [LAYER_MAC]       = {ENCODER_CCW_CW(KC_VOLD, KC_VOLU)},
    [LAYER_MAC_FN]    = {ENCODER_CCW_CW(KC_BRID, KC_BRIU)},
    [LAYER_WIN]       = {ENCODER_CCW_CW(KC_VOLD, KC_VOLU)},
    [LAYER_WIN_FN]    = {ENCODER_CCW_CW(KC_BRID, KC_BRIU)},
    [LAYER_SHIFT]     = {ENCODER_CCW_CW(KC_VOLD, KC_VOLU)},
    [LAYER_BACKSPACE] = {ENCODER_CCW_CW(KC_VOLD, KC_VOLU)},
};
