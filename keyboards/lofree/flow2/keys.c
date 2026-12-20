// SPDX-License-Identifier: GPL-2.0-or-later
#include "flow2.h"
#include "keys.h"
#include "computer.h"
#include "connection.h"
#include "flow2_settings.h"
#include "lights.h"
#include "long_press.h"
#include "settings_reset.h"
#include "sleep.h"
#include "slider.h"
#include "touch_bar.h"
#include "vial.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"

#define VOICE_USAGE 0x00CF
#define VOICE_WAIT_MS 20

extern backlight_config_t backlight_config; // in QMK's backlight.c, but in no header

// The knob and the tap key of the touch bar. They aren't keys of the matrix. The tap key can be
// down for long, the knob's keys for 1 ms only.
static bool is_touch_bar_key(keypos_t key) {
    return key.row == KEYLOC_ENCODER_CW || key.row == KEYLOC_ENCODER_CCW || (key.row == TOUCH_BAR_TAP_ROW && key.col == TOUCH_BAR_TAP_COL);
}

// Releases that nothing may drop: the touch bar lets go because the keyboard goes dark or off, and a tap dance on its tap key then
// releases its own key from VIAL_MATRIX_MAGIC.
static bool is_sure_release(const keyrecord_t *record) {
    return !record->event.pressed && (is_touch_bar_key(record->event.key) || record->event.key.row == VIAL_MATRIX_MAGIC);
}

// ---- Mac and Windows, by the default layer ----

static bool is_windows(void) {
    uint8_t layer = get_highest_layer(default_layer_state);

    return layer == LAYER_WIN || layer == LAYER_WIN_FN;
}

static void choose_system(bool windows) {
    if (windows == is_windows()) {
        return;
    }
    set_single_persistent_default_layer(windows ? LAYER_WIN : LAYER_MAC);
    layer_move(0); // drops the Fn layer too, although Fn is still held
    radio_send_layers(!windows);
}

// ---- What a key press sent, so that the release ends that and nothing else ----

typedef enum {
    SENT_NOTHING,
    SENT_KEYS,        // up to three keys, one after the other
    SENT_VOICE_RADIO, // the voice key over the radio
    SENT_VOICE_USB,   // the voice key over USB: the release sends the usage again
} sent_kind_t;

typedef struct {
    bool     used;
    uint8_t  kind;
    uint8_t  keys[3]; // the rest is 0
    keypos_t key;
    uint16_t keycode;
} sent_t;

// Only keys that public handling doesn't see. A press that finds no place is ignored, so nothing can stay down.
static sent_t sent_list[24];

// A place in the matrix is enough, as VIA can change its keycode while it is held. Other presses, such as combos, share theirs.
static sent_t *sent_find(uint16_t keycode, keypos_t key) {
    for (uint8_t i = 0; i < ARRAY_SIZE(sent_list); i++) {
        sent_t *s = &sent_list[i];

        if (s->used && s->key.row == key.row && s->key.col == key.col && (key.row < MATRIX_ROWS || s->keycode == keycode)) {
            return s;
        }
    }
    return NULL;
}

static void voice_over_radio(void) {
    report_extra_t report = {.report_id = REPORT_ID_CONSUMER, .usage = VOICE_USAGE};

    // Straight to the radio: QMK would leave out the same usage a second time.
    radio_host_driver.send_extra(&report);
}

static void sent_end(sent_t *s) {
    s->used = false;
    if (s->kind == SENT_KEYS) {
        for (uint8_t i = 0; i < ARRAY_SIZE(s->keys); i++) {
            unregister_code(s->keys[i]); // KC_NO does nothing
        }
    } else if (s->kind == SENT_VOICE_RADIO && conn_is_wireless(connection_current())) {
        voice_over_radio(); // as in stock, the press again
    } else if (s->kind == SENT_VOICE_USB && connection_current() == CONN_USB) {
        host_consumer_send(VOICE_USAGE); // public code leaves it out if it is the last one sent
    }
}

static sent_t *sent_add(uint16_t keycode, keypos_t key, sent_kind_t kind) {
    for (uint8_t i = 0; i < ARRAY_SIZE(sent_list); i++) {
        if (!sent_list[i].used) {
            sent_list[i] = (sent_t){.used = true, .kind = kind, .key = key, .keycode = keycode};
            return &sent_list[i];
        }
    }
    return NULL;
}

static void press_keys(uint16_t keycode, keypos_t key, uint8_t first, uint8_t second, uint8_t third) {
    sent_t *s = sent_add(keycode, key, SENT_KEYS);

    if (!s) {
        return;
    }
    s->keys[0] = first;
    s->keys[1] = second;
    s->keys[2] = third;
    for (uint8_t i = 0; i < ARRAY_SIZE(s->keys); i++) {
        register_code(s->keys[i]); // a report for each
    }
}

static void press_voice(uint16_t keycode, keypos_t key) {
    if (is_windows()) {
        press_keys(keycode, key, KC_LEFT_GUI, KC_C, KC_NO);
        wait_ms(VOICE_WAIT_MS);
    } else if (connection_current() == CONN_USB) {
        sent_add(keycode, key, SENT_VOICE_USB);
        host_consumer_send(VOICE_USAGE);
    } else if (sent_add(keycode, key, SENT_VOICE_RADIO)) {
        voice_over_radio();
    }
}

// ---- Number row, F keys and media list ----

#define ROW_KEYS 12

static const uint16_t number_row[ROW_KEYS] = {KC_1, KC_2, KC_3, KC_4, KC_5, KC_6, KC_7, KC_8, KC_9, KC_0, KC_MINS, KC_EQL};
static const uint16_t media_list[ROW_KEYS] = {KC_BRID, KC_BRIU, LF_MCTL, KC_WSCH, BL_DOWN, BL_UP, KC_MPRV, KC_MPLY, KC_MNXT, KC_MUTE, KC_VOLD, KC_VOLU};

// The keycode that the two switches make of this one.
static uint16_t after_switches(uint16_t keycode) {
    for (uint8_t i = 0; i < ROW_KEYS; i++) {
        if (keycode == number_row[i] && flow2_settings.number_row_f) {
            return flow2_settings.media_swap ? media_list[i] : KC_F1 + i;
        }
        if (keycode == media_list[i] && flow2_settings.media_swap) {
            return KC_F1 + i;
        }
    }
    // F keys placed by VIA. Here everything that isn't layer 0 or 1 counts as Windows.
    if (keycode >= KC_F1 && keycode <= KC_F12 && flow2_settings.number_row_f && get_highest_layer(default_layer_state) > LAYER_MAC_FN) {
        return media_list[keycode - KC_F1];
    }
    return keycode;
}

// ---- Backlight keys ----

static void set_light_mode(light_mode_t mode) {
    flow2_settings.light_mode = mode;
    flow2_settings_save();

    // In "off" the breathing switch keeps the value it had.
    backlight_config.enable = mode != LIGHT_MODE_OFF;
    if (mode != LIGHT_MODE_OFF) {
        backlight_config.breathing = mode == LIGHT_MODE_BREATHING;
        if (backlight_config.level == 0) {
            backlight_config.level = LIGHT_LEVEL_FROM_0;
        }
    }
    eeconfig_update_backlight(&backlight_config);
    lights_new_mode();
}

static void next_light_mode(bool forward) {
    static const light_mode_t next[]     = {LIGHT_MODE_STEADY, LIGHT_MODE_BREATHING, LIGHT_MODE_OFF};
    static const light_mode_t previous[] = {LIGHT_MODE_BREATHING, LIGHT_MODE_OFF, LIGHT_MODE_STEADY};

    set_light_mode((forward ? next : previous)[flow2_settings.light_mode]);
}

static void step_light_level(bool up) {
    eeconfig_read_backlight(&backlight_config); // the saved level and switch, not what is in use
    if (flow2_settings.light_mode == LIGHT_MODE_OFF || backlight_config.level == (up ? BACKLIGHT_LEVELS : 0)) {
        return;
    }
    backlight_config.level += up ? 1 : -1;
    eeconfig_update_backlight(&backlight_config);
    lights_show_mode();
}

// ---- Connection keys ----

// CONN_COUNT if it isn't one.
static conn_t connection_of(uint16_t keycode) {
    switch (keycode) {
        case LF_BT1 ... LF_BT3:
            return CONN_BT1 + (keycode - LF_BT1);
        case BT_PRF4:
            return CONN_BT4;
        case BT_PRF5:
            return CONN_BT5;
        case LF_2G4:
            return CONN_24G;
        case OU_USB:
            return CONN_USB;
        default:
            return CONN_COUNT;
    }
}

// ---- Presses, releases and long presses ----

// Keys that public handling never sees, whatever the switches say.
static bool is_always_ours(uint16_t keycode) {
    switch (keycode) {
        case LF_SWAP ... LF_2G4:
        case LF_MCTL ... LF_TEST:
        case LF_BLNX ... LF_BLPV:
        case BL_DOWN:
        case BL_UP:
        case TO(LAYER_MAC):
        case TO(LAYER_WIN):
        case EE_CLR:
        case OU_USB:
        case BT_PRF4:
        case BT_PRF5:
            return true;
        default:
            return false;
    }
}

// True if public handling should see the press.
static bool key_down(uint16_t pressed, keypos_t key) {
    uint16_t keycode = is_touch_bar_key(key) ? pressed : after_switches(pressed); // the switches are for the number row
    conn_t   conn    = connection_of(keycode);

    if (conn != CONN_COUNT) {
        if (slider_allows_switch_to(conn)) {
            connection_switch(connection_current(), conn, false);
        }
        return false;
    }

    switch (keycode) {
        case LF_SWAP:
            flow2_settings.media_swap = !flow2_settings.media_swap;
            flow2_settings_save();
            return false;
        case LF_NUMF:
            flow2_settings.number_row_f = !flow2_settings.number_row_f;
            flow2_settings_save();
            return true;
        case LF_MCTL:
            if (is_windows()) {
                press_keys(pressed, key, KC_LEFT_GUI, KC_TAB, KC_NO);
            } else {
                press_keys(pressed, key, KC_LEFT_CTRL, KC_UP, KC_NO);
            }
            return false;
        case LF_LOCK:
            if (is_windows()) {
                press_keys(pressed, key, KC_LEFT_GUI, KC_L, KC_NO);
            } else {
                press_keys(pressed, key, KC_LEFT_CTRL, KC_LEFT_GUI, KC_Q);
            }
            return false;
        case LF_VOIC:
            press_voice(pressed, key);
            return false;
        case LF_BT2F:
            md_send_devctrl(MD_SND_CMD_DEVCTRL_FORCED_PAIRING_BT);
            return false;
        case LF_BLNX:
        case LF_BLPV:
            next_light_mode(keycode == LF_BLNX);
            return false;
        case BL_DOWN:
        case BL_UP:
            step_light_level(keycode == BL_UP);
            if (keycode != pressed) {
                sent_add(pressed, key, SENT_NOTHING);
            }
            return false;
        case TO(LAYER_MAC):
        case TO(LAYER_WIN):
            choose_system(keycode == TO(LAYER_WIN));
            return false;
        case KC_PRINT_SCREEN:
            if (is_windows()) {
                return true;
            }
            press_keys(pressed, key, KC_LEFT_GUI, KC_LEFT_SHIFT, KC_3);
            return false;
        case KC_APPLICATION:
            // Win lock. As in stock it blocks Menu on Mac, not on Windows.
            if (is_windows() || !keymap_config.no_gui) {
                return true;
            }
            sent_add(pressed, key, SENT_NOTHING);
            return false;
        default:
            if (keycode != pressed) {
                press_keys(pressed, key, keycode, KC_NO, KC_NO);
                return false;
            }
            return !is_always_ours(keycode);
    }
}

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    keypos_t key     = record->event.key;
    bool     pressed = record->event.pressed;

    if (!is_touch_bar_key(key)) {
        lights_key_event();
    }
    if (!is_sure_release(record)) {
        if (sleep_is_dark()) {
            if (radio_awake()) {
                return false;
            }
            sleep_leave_dark();
        }
        if (slider_read_pins() == SLIDER_OFF) {
            return false;
        }
    }
    if (!is_touch_bar_key(key)) {
        long_press_key(keycode, key, pressed); // its release would end a long press of the same keycode on a real key
    }

    // At a press, this is one whose release was dropped with the slider on off.
    sent_t *before = sent_find(keycode, key);
    if (before) {
        sent_end(before);
    }
    if (pressed ? !key_down(keycode, key) : before || is_always_ours(keycode)) {
        return false;
    }
    return process_record_user(keycode, record);
}

bool pre_process_record_kb(uint16_t keycode, keyrecord_t *record) {
    if (!is_touch_bar_key(record->event.key)) {
        computer_wake_for_key(); // the touch bar has its own rules for this
    }
    return pre_process_record_user(keycode, record);
}

void long_press_reached(uint16_t keycode) {
    conn_t conn = connection_of(keycode);

    if (conn_is_wireless(conn)) {
        if (conn == connection_current()) {
            connection_switch(conn, conn, true);
        }
        return;
    }
    switch (keycode) {
        case LF_BT2F:
            md_send_devctrl(MD_SND_CMD_DEVCTRL_FORCED_PAIRING_BT);
            connection_switch(connection_current(), CONN_BT2, true);
            break;
        case LF_TBAR:
            touch_bar_toggle();
            break;
        case EE_CLR:
            settings_reset_start();
            break;
        default:
            break;
    }
}
