// SPDX-License-Identifier: GPL-2.0-or-later
// Lists where the firmware keeps its saved settings, and what the saved numbers mean. Never part of the firmware: the build
// turns this file into assembly with the firmware's own options and reads the lines that start with "@=". So the numbers
// are the compiler's, from Vial's own source. check.py compares them.

#include "quantum.h"
#include "wear_leveling.h"
#include "wear_leveling_flash_spi_config.h"
#include "quantum/nvm/nvm_eeconfig.h"
#include "quantum/nvm/eeprom/nvm_dynamic_keymap.c"
#include "keyboards/lofree/flow2/flow2_settings.c"
#include "flow2.h"

#define SHOW(name, value) __asm__ volatile("\n@= " name " %c0" : : "i"((long)(value)))
#define PLACE(name, address, size) SHOW(name ", start", address); SHOW(name ", bytes", size)
#define FIELD(name, type, field) SHOW(name ": " #field, offsetof(type, field))

void places(void) {
    // the settings flash
    PLACE("flash area", WEAR_LEVELING_EXTERNAL_FLASH_BLOCK_OFFSET * EXTERNAL_FLASH_BLOCK_SIZE, WEAR_LEVELING_BACKING_SIZE);
    SHOW("room for settings", WEAR_LEVELING_LOGICAL_SIZE);
    SHOW("bytes in one write", BACKING_STORE_WRITE_SIZE);

    // QMK's own part
    SHOW("magic number of the settings", EECONFIG_MAGIC_NUMBER);
    SHOW("magic number, start", EECONFIG_MAGIC);
    SHOW("default layer, start", EECONFIG_DEFAULT_LAYER);
    SHOW("key options, start", EECONFIG_KEYMAP);
    SHOW("backlight, start", EECONFIG_BACKLIGHT);
    SHOW("Flow2 settings, start", EECONFIG_KEYBOARD);
    SHOW("settings version, start", VIA_EEPROM_MAGIC_ADDR);
    PLACE("layout options", VIA_EEPROM_LAYOUT_OPTIONS_ADDR, VIA_EEPROM_LAYOUT_OPTIONS_SIZE);

    // Vial's part
    PLACE("keymap", DYNAMIC_KEYMAP_EEPROM_ADDR, DYNAMIC_KEYMAP_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2);
    SHOW("keymap, layers", DYNAMIC_KEYMAP_LAYER_COUNT);
    SHOW("keymap, rows", MATRIX_ROWS);
    SHOW("keymap, columns", MATRIX_COLS);
    PLACE("knob", VIAL_ENCODERS_EEPROM_ADDR, VIAL_ENCODERS_SIZE);
    PLACE("Vial's QMK settings", VIAL_QMK_SETTINGS_EEPROM_ADDR, VIAL_QMK_SETTINGS_SIZE);
    PLACE("tap dances", VIAL_TAP_DANCE_EEPROM_ADDR, VIAL_TAP_DANCE_SIZE);
    PLACE("combos", VIAL_COMBO_EEPROM_ADDR, VIAL_COMBO_SIZE);
    PLACE("key overrides", VIAL_KEY_OVERRIDE_EEPROM_ADDR, VIAL_KEY_OVERRIDE_SIZE);
    PLACE("alternative repeat keys", VIAL_ALT_REPEAT_KEY_EEPROM_ADDR, VIAL_ALT_REPEAT_KEY_SIZE);
    PLACE("macros", DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR, DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE);
    SHOW("macros, number", DYNAMIC_KEYMAP_MACRO_COUNT);

    // inside one entry
    FIELD("QMK setting", qmk_settings_t, auto_shift_timeout);
    FIELD("QMK setting", qmk_settings_t, osk_timeout);
    FIELD("QMK setting", qmk_settings_t, mousekey_delay);
    FIELD("QMK setting", qmk_settings_t, mousekey_interval);
    FIELD("QMK setting", qmk_settings_t, mousekey_move_delta);
    FIELD("QMK setting", qmk_settings_t, mousekey_max_speed);
    FIELD("QMK setting", qmk_settings_t, mousekey_time_to_max);
    FIELD("QMK setting", qmk_settings_t, mousekey_wheel_delay);
    FIELD("QMK setting", qmk_settings_t, mousekey_wheel_interval);
    FIELD("QMK setting", qmk_settings_t, mousekey_wheel_max_speed);
    FIELD("QMK setting", qmk_settings_t, mousekey_wheel_time_to_max);
    FIELD("QMK setting", qmk_settings_t, combo_term);
    FIELD("QMK setting", qmk_settings_t, tapping_term);
    FIELD("QMK setting", qmk_settings_t, grave_esc_override);
    FIELD("QMK setting", qmk_settings_t, auto_shift);
    FIELD("QMK setting", qmk_settings_t, osk_tap_toggle);
    FIELD("QMK setting", qmk_settings_t, tapping_v2);
    FIELD("QMK setting", qmk_settings_t, tap_code_delay);
    FIELD("QMK setting", qmk_settings_t, tap_hold_caps_delay);
    FIELD("QMK setting", qmk_settings_t, tapping_toggle);
    FIELD("QMK setting", qmk_settings_t, quick_tap_term);
    FIELD("QMK setting", qmk_settings_t, flow_tap_term);
    FIELD("tap dance", vial_tap_dance_entry_t, on_tap);
    FIELD("tap dance", vial_tap_dance_entry_t, on_hold);
    FIELD("tap dance", vial_tap_dance_entry_t, on_double_tap);
    FIELD("tap dance", vial_tap_dance_entry_t, on_tap_hold);
    FIELD("tap dance", vial_tap_dance_entry_t, custom_tapping_term);
    FIELD("combo", vial_combo_entry_t, input);
    FIELD("combo", vial_combo_entry_t, output);
    FIELD("key override", vial_key_override_entry_t, trigger);
    FIELD("key override", vial_key_override_entry_t, replacement);
    FIELD("key override", vial_key_override_entry_t, layers);
    FIELD("key override", vial_key_override_entry_t, trigger_mods);
    FIELD("key override", vial_key_override_entry_t, negative_mod_mask);
    FIELD("key override", vial_key_override_entry_t, suppressed_mods);
    FIELD("key override", vial_key_override_entry_t, options);
    FIELD("alternative repeat key", vial_alt_repeat_key_entry_t, keycode);
    FIELD("alternative repeat key", vial_alt_repeat_key_entry_t, alt_keycode);
    FIELD("alternative repeat key", vial_alt_repeat_key_entry_t, allowed_mods);
    FIELD("alternative repeat key", vial_alt_repeat_key_entry_t, options);

    // the four bytes of flow2_settings.c
    SHOW("Flow2 settings: always", FLAG_ALWAYS);
    SHOW("Flow2 settings: light mode", FLAG_LIGHT_MODE_MASK << FLAG_LIGHT_MODE_SHIFT);
    SHOW("Flow2 settings: touch bar", FLAG_TOUCH_BAR);
    SHOW("Flow2 settings: media swap", FLAG_MEDIA_SWAP);
    SHOW("Flow2 settings: number row", FLAG_NUMBER_ROW_F);
    SHOW("light mode: off", LIGHT_MODE_OFF);
    SHOW("light mode: steady", LIGHT_MODE_STEADY);
    SHOW("light mode: breathing", LIGHT_MODE_BREATHING);
    SHOW("connection: USB", CONN_USB);
    SHOW("connection: Bluetooth 1", CONN_BT1);
    SHOW("connection: Bluetooth 2", CONN_BT2);
    SHOW("connection: Bluetooth 3", CONN_BT3);
    SHOW("connection: Bluetooth 4", CONN_BT4);
    SHOW("connection: Bluetooth 5", CONN_BT5);
    SHOW("connection: 2.4 GHz", CONN_24G);

    // numbers that stand in a saved keymap
    SHOW("layer: Mac", LAYER_MAC);
    SHOW("layer: Mac Fn", LAYER_MAC_FN);
    SHOW("layer: Windows", LAYER_WIN);
    SHOW("layer: Windows Fn", LAYER_WIN_FN);
    SHOW("layer: Shift", LAYER_SHIFT);
    SHOW("layer: Backspace", LAYER_BACKSPACE);
    SHOW("key: A", KC_A);
    SHOW("key: left Control", KC_LEFT_CTRL);
    SHOW("key: volume up", KC_AUDIO_VOL_UP);
    SHOW("key: mouse button 1", MS_BTN1);
    SHOW("key: with modifiers", QK_MODS);
    SHOW("key: modifier or tap", QK_MOD_TAP);
    SHOW("key: layer or tap", QK_LAYER_TAP);
    SHOW("key: layer with modifiers", QK_LAYER_MOD);
    SHOW("key: go to layer", QK_TO);
    SHOW("key: layer while held", QK_MOMENTARY);
    SHOW("key: default layer", QK_DEF_LAYER);
    SHOW("key: layer on or off", QK_TOGGLE_LAYER);
    SHOW("key: one shot layer", QK_ONE_SHOT_LAYER);
    SHOW("key: one shot modifier", QK_ONE_SHOT_MOD);
    SHOW("key: layer, tap to toggle", QK_LAYER_TAP_TOGGLE);
    SHOW("key: saved default layer", QK_PERSISTENT_DEF_LAYER);
    SHOW("key: tap dance", QK_TAP_DANCE);
    SHOW("key: key options", QK_MAGIC);
    SHOW("key: macro", QK_MACRO);
    SHOW("key: lights", QK_LIGHTING);
    SHOW("key: QMK's own", QK_QUANTUM);
    SHOW("key: bootloader", QK_BOOT);
    SHOW("key: LF_SWAP", LF_SWAP);
    SHOW("key: LF_BT1", LF_BT1);
    SHOW("key: LF_BT2", LF_BT2);
    SHOW("key: LF_BT3", LF_BT3);
    SHOW("key: LF_2G4", LF_2G4);
    SHOW("key: LF_MCTL", LF_MCTL);
    SHOW("key: LF_LOCK", LF_LOCK);
    SHOW("key: LF_BLNX", LF_BLNX);
    SHOW("key: LF_BT2F", LF_BT2F);
    SHOW("key: LF_VOIC", LF_VOIC);
    SHOW("key: LF_TBAR", LF_TBAR);
    SHOW("key: LF_BLPV", LF_BLPV);
    SHOW("key: LF_NUMF", LF_NUMF);
}
