// SPDX-License-Identifier: GPL-2.0-or-later
// Keys. A test is named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules.
#include <stdio.h>
#include "board.h"
#include "connection.h"
#include "flow2_settings.h"
#include "long_press.h"
#include "sleep.h"
#include "usb_main.h"
#include "vial.h"
#include "wireless/module.h"
#include "keymap_table.h"

// ---- The sleep part, as these tests need it ----
static bool is_dark, is_awake = true;
static int  woken;

bool sleep_is_dark(void) { return is_dark; }
void sleep_leave_dark(void) {
    is_dark  = false;
    is_awake = true;
    woken++;
}
bool radio_awake(void) { return is_awake; }

// ---- Starts ----
static void on_bluetooth_1(void) {
    set_slider(WIRELESS);
    set_saved(0x0B, 1, 1, 1);
    settle();
}
static void on_windows(void) {
    saved_default_layer = 2;
    settle();
}
static void with_flags(uint8_t flags) {
    set_saved(flags, 0, 1, 1);
    settle();
}
#define SWAP 0x10
#define NUMBER_F 0x20

// ---- Keymap and layers ----
static void t_M1_M2(void) {
    for (int layer = 0; layer < 6; layer++) {
        for (int row = 0; row < 5; row++) {
            for (int col = 0; col < 15; col++) CHECK(keymap_at(layer, row, col) == keymap_table[layer][row][col]);
        }
    }
}
static void t_M3(void) { settle(); down(K_FN); tap(K_HOME); GOT("00:4B 00:"); }
static void t_M4(void) { settle(); down(K_FN); tap(K_M); GOT(""); }
static void t_M5(void) { settle(); down(K_LSFT); down(K_FN); tap(K_ESC); GOT("02: 02:29 02:"); }
static void t_M6(void) { on_bluetooth_1(); down(K_LSFT); down(K_FN); down(K_W); GOT("rA10200000000000000 rA632 rA69E"); }
static void t_M7(void) { settle(); down(K_FN); down(K_LSFT); up(K_FN); down(K_A); GOT("00:04"); }
static void t_M8(void) { t_M7(); up(K_A); GOT("00:"); tap(K_ESC); GOT("DFU"); }
static void t_M9(void) { settle(); down(K_FN); down(K_1); up(K_FN); up(K_1); GOT("m0070 m0000"); }
static void t_M10(void) { settle(); down(K_FN); down(K_LSFT); tap(K_A); GOT("00:04 00:"); }
static void t_M11(void) { settle(); down(K_FN); down(K_LSFT); tap(K_1); GOT("m0070 m0000"); }

// ---- Mac and Windows ----
static void t_W1(void) { settle(); down(K_FN); tap(K_N); GOT("rA781"); CHECK(saved_default_layer == 2); }
static void t_W2(void) { t_W1(); down(K_Q); GOT("00:14"); }
static void t_W3(void) { t_W1(); up(K_FN); down(K_FN); tap(K_N); GOT(""); }
static void t_W4(void) { on_windows(); tap((place_t){4, 2}); GOT("04: 00:"); }
static void t_W5(void) { on_windows(); CHECK(default_layer_state == 4); }
static void t_W6(void) { on_windows(); down(K_FN); tap(K_M); GOT("rA780"); CHECK(saved_default_layer == 0); }
static void t_W7(void) { on_bluetooth_1(); down(K_FN); tap(K_N); GOT("rA781"); }
static void t_W8(void) { put(K_X1, DF(2)); settle(); tap(K_X1); GOT(""); CHECK(saved_default_layer == 0); }
static void X_system_keys_on_layers_4_and_5(void) {
    put(K_X1, TO(0)); put(K_X2, TO(2));
    saved_default_layer = 4;
    settle();
    tap(K_X1); GOT("");
    tap(K_X2); GOT("rA781"); CHECK(saved_default_layer == 2);
}

// ---- Connection ----
static void t_C1(void) { on_bluetooth_1(); down(K_FN); down(K_E); GOT("rA633 rA69E"); CHECK(is_saved(0x0B, 3, 3, 3)); }
static void t_C2(void) { on_bluetooth_1(); down(K_FN); down(K_R); GOT("rA630 rA6FF"); CHECK(is_saved(0x0B, 6, 1, 6)); }
static void t_C3(void) { on_bluetooth_1(); down(K_FN); down(K_Q); GOT(""); }
static void t_C4(void) { t_C3(); run(2999); GOT(""); }
#define PAIR_2 "rA632 rA652 rNAME rA651 rA69E"
static void t_C5(void) { on_bluetooth_1(); down(K_FN); down(K_W); GOT("rA632 rA69E"); run(2999); GOT(""); run(1); GOT(PAIR_2); run(5000); GOT(""); }
static void t_C6(void) { settle(); down(K_FN); down(K_W); run(3100); GOT(""); CHECK(is_saved(0x0B, 0, 1, 1)); }
static void t_C7(void) { set_slider(UNKNOWN); settle(); down(K_FN); down(K_W); GOT("rA632 rA69E"); }
static void t_C8(void) {
    on_bluetooth_1(); down(K_FN);
    down(K_W); GOT("rA632 rA69E");
    run(1000); down(K_E); GOT("rA633 rA69E");
    run(2999); GOT("");
    run(1); GOT("rA633 rA652 rNAME rA651 rA69E");
}
static void t_C9(void) { on_bluetooth_1(); down(K_FN); down(K_W); GOT("rA632 rA69E"); run(1000); up(K_FN); run(1999); GOT(""); run(1); GOT(PAIR_2); }
static void t_C10(void) { on_bluetooth_1(); down(K_FN); down(K_LSFT); tap(K_W); GOT("rA662"); CHECK(is_saved(0x0B, 1, 1, 1)); }
static void t_C11(void) { on_bluetooth_1(); down(K_FN); down(K_LSFT); down(K_W); GOT("rA662"); run(3000); GOT("rA662 " PAIR_2); CHECK(is_saved(0x0B, 2, 2, 2)); }
static void t_C12(void) {
    settle(); down(K_FN); down(K_LSFT); down(K_W); GOT("rA662");
    run(3000); GOT("rA662 " PAIR_2);
    run(102); GOT("rA611"); CHECK(is_saved(0x0B, 0, 2, 2));
}
static void t_C13(void) { put(K_X1, BT_PRF4); on_bluetooth_1(); tap(K_X1); GOT("rA634 rA69E"); CHECK(is_saved(0x0B, 4, 4, 4)); }
static void t_C14(void) { put(K_X1, OU_USB); on_bluetooth_1(); tap(K_X1); GOT(""); }
static void t_C15(void) {
    put(K_X1, OU_USB); set_slider(UNKNOWN); set_saved(0x0B, 1, 1, 1); settle(); radio_connects();
    tap(K_X1); GOT("rA10000000000000000 rA10000000000000000 rA611"); CHECK(is_saved(0x0B, 0, 1, 1));
}
static void X_bluetooth_5(void) { put(K_X1, BT_PRF5); on_bluetooth_1(); down(K_X1); GOT("rA635 rA69E"); run(3000); CHECK(is_saved(0x0B, 5, 5, 5)); GOT("rA635 rA652 rA910466C6F7732404C6F6672656520425435 rA651 rA69E"); }
static void X_slider_off_ignores_connection_keys(void) { set_slider(SLIDER_AT_OFF); set_saved(0x0B, 1, 1, 1); settle(); down(K_FN); down(K_W); GOT(""); }

// ---- Long presses ----
static void t_H1(void) { settle(); down(K_FN); down(K_SPC); run(1999); up(K_SPC); run(10); GOT(""); CHECK(is_saved(0x0B, 0, 1, 1)); }
#define TOUCH_OFF "t80FF65 t80FF65"
static void t_H2(void) { settle(); down(K_FN); down(K_SPC); run(2000); GOT(TOUCH_OFF); CHECK(is_saved(0x03, 0, 1, 1)); }
static void t_H3(void) { settle(); down(K_FN); down(K_SPC); run(5000); up(K_SPC); run(10); GOT(TOUCH_OFF); }
static void letters(int count) {
    static const place_t some[] = {K_A, K_S, K_D, K_F, K_G, K_H, K_J};
    for (int i = 0; i < count; i++) down(some[i]);
    got_is("00:04 00:04.16 00:04.16.07 00:04.16.07.09 00:04.16.07.09.0A 00:04.16.07.09.0A.0B", __FILE__, __LINE__);
}
static void t_H4(void) { settle(); letters(6); down(K_FN); down(K_SPC); run(2100); GOT(TOUCH_OFF); }
static void t_H5(void) { settle(); letters(7); down(K_FN); down(K_SPC); run(2100); GOT(""); CHECK(is_saved(0x0B, 0, 1, 1)); }
static void t_H6(void) {
    put(K_X1, LF_TBAR); put(K_X2, LF_TBAR); settle();
    down(K_X1); run(1000); down(K_X2); run(500); up(K_X2); run(5000); GOT("");
}
static void X_same_keycode_counts_from_the_first(void) { put(K_X1, LF_TBAR); put(K_X2, LF_TBAR); settle(); down(K_X1); run(1000); down(K_X2); run(999); GOT(""); run(1); GOT(TOUCH_OFF); }
static void t_H7(void) {
    settle(); down(K_FN); down(K_SPC); run(1000);
    set_slider(SLIDER_AT_OFF); up(K_SPC); run(999); GOT("");
    run(1); GOT(TOUCH_OFF); CHECK(is_saved(0x03, 0, 1, 1));
}
static void X_long_press_over_the_clock_end(void) { set_clock(UINT32_MAX - 1000); settle(); down(K_FN); down(K_SPC); run(1999); CHECK(now_ms() < 2000); GOT(""); run(1); GOT(TOUCH_OFF); }

// ---- Number row ----
static const char *const row_f[]      = {"00:3A", "00:3B", "00:3C", "00:3D", "00:3E", "00:3F", "00:40", "00:41", "00:42", "00:43", "00:44", "00:45"};
static const char *const row_digits[] = {"00:1E", "00:1F", "00:20", "00:21", "00:22", "00:23", "00:24", "00:25", "00:26", "00:27", "00:2D", "00:2E"};
static const char *const row_media[]  = {"m0070", "m006F", "", "m0221", "L2", "L3", "m00B6", "m00CD", "m00B5", "m00E2", "m00EA", "m00E9"};

static void number_row_gives(const char *const *presses) {
    log_lights = true;
    for (uint8_t i = 0; i < 12; i++) {
        const char *press = presses[i];
        char        all[64];
        if (presses == row_media && i == 2) {
            strcpy(all, default_layer_state == 1 ? "01: 01:52 00:52 00:" : "08: 08:2B 00:2B 00:");
        } else {
            snprintf(all, sizeof(all), "%s%s", press, press[0] == 'm' ? " m0000" : press[0] == 'L' ? "" : " 00:");
        }
        tap((place_t){0, i + 1});
        GOT(all);
    }
    log_lights = false;
}
static void both_systems(uint8_t flags, bool fn, const char *const *presses) {
    set_saved(0x0B | flags, 0, 1, 1);
    settle();
    if (fn) down(K_FN);
    number_row_gives(presses);
    if (fn) up(K_FN);
    default_layer_state = 4;
    if (fn) down(K_FN);
    number_row_gives(presses);
}
static void t_F1(void) { both_systems(0, false, row_digits); }
static void t_F2(void) { both_systems(0, true, row_media); }
static void t_F3(void) { both_systems(SWAP, true, row_f); }
static void t_F4(void) { both_systems(NUMBER_F, false, row_f); }
static void t_F5(void) { both_systems(SWAP | NUMBER_F, false, row_media); }
static void t_F6(void) { both_systems(SWAP | NUMBER_F, true, row_f); }
static void X_fn_row_stays_media_with_number_row_f(void) { both_systems(NUMBER_F, true, row_media); }
static void X_digits_stay_with_media_swap(void) { both_systems(SWAP, false, row_digits); }
static void t_F7(void) {
    put(K_X1, KC_F1); settle();
    tap(K_X1); GOT("00:3A 00:");
    flow2_settings.number_row_f = true;
    tap(K_X1); GOT("00:3A 00:");
    for (int layer = 2; layer < 6; layer++) {
        default_layer_state = 1 << layer;
        tap(K_X1); GOT("m0070 m0000");
    }
}
static void t_F8(void) { settle(); down(K_FN); tap(K_TAB); GOT(""); CHECK(is_saved(0x0B | NUMBER_F, 0, 1, 1)); up(K_FN); }
static void t_F9(void) { t_F8(); down(K_LSFT); down(K_1); up(K_1); up(K_LSFT); GOT("02: 02:3A 02: 00:"); }
static void t_F10(void) { settle(); down(K_FN); down(K_LSFT); tap(K_TAB); GOT(""); CHECK(is_saved(0x0B | SWAP, 0, 1, 1)); }
static void t_F11(void) { settle(); down(K_FN); down(K_7); up(K_7); up(K_FN); GOT("m00B6 m0000"); }
static void t_F12(void) { settle(); down(K_FN); down(K_7); up(K_FN); up(K_7); GOT("m00B6 m0000"); }
static void t_F13(void) { on_bluetooth_1(); down(K_FN); down(K_7); up(K_7); GOT("rA3B600 rA30000"); }
// Stock leaves keys down in the next two. Ours releases what the press sent.
static void t_F14_ours(void) { put(K_X1, LF_NUMF); settle(); down(K_1); tap(K_X1); up(K_1); tap(K_A); GOT("00:1E 00: 00:04 00:"); }
static void t_F15_ours(void) { settle(); down(K_FN); down(K_3); tap(K_N); up(K_3); up(K_FN); tap(K_A); GOT("01: 01:52 rA781 00:52 00: 00:04 00:"); }
static void t_F16(void) { settle(); down(K_FN); down(K_7); down(K_8); up(K_7); up(K_8); GOT("m00B6 m00CD m0000"); }
static void X_release_after_switching_back(void) {
    // Pressed as F1, released when it would be a digit, with another 1 held as a digit meanwhile.
    put(K_X1, LF_NUMF); put(K_X2, KC_1); with_flags(0x0B | NUMBER_F);
    down(K_1); tap(K_X1); down(K_X2); up(K_1); up(K_X2);
    GOT("00:3A 00:3A.1E 00:1E 00:");
}
static void X_keycode_changed_while_held(void) { put(K_X1, LF_MCTL); settle(); down(K_X1); put(K_X1, KC_A); up(K_X1); GOT("01: 01:52 00:52 00:"); }
static void X_backlight_press_then_digit_release(void) {
    // 5 as "backlight down", released when it is a digit again: nothing reaches the computer.
    put(K_X1, LF_NUMF); with_flags(0x0B | NUMBER_F | SWAP);
    down((place_t){0, 5}); tap(K_X1); up((place_t){0, 5}); GOT("");
    CHECK(get_backlight_level() == 2);
}
static void X_combos_are_told_apart_by_keycode(void) { settle(); combo(LF_MCTL, true); combo(LF_LOCK, true); combo(LF_MCTL, false); combo(LF_LOCK, false); GOT("01: 01:52 09:52 09:52.14 08:52.14 08:14 00:14 00:"); }

// ---- Several keys at once, media ----
static void t_S1(void) {
    put(K_X1, LF_MCTL); settle();
    down(K_X1); GOT("01: 01:52"); up(K_X1); GOT("00:52 00:");
    default_layer_state = 4;
    down(K_X1); GOT("08: 08:2B"); up(K_X1); GOT("00:2B 00:");
}
static void t_S2(void) {
    put(K_X1, LF_LOCK); settle();
    down(K_X1); GOT("01: 09: 09:14"); up(K_X1); GOT("08:14 00:14 00:");
    default_layer_state = 4;
    down(K_X1); GOT("08: 08:0F"); up(K_X1); GOT("00:0F 00:");
}
static void t_S3(void) {
    put(K_X1, KC_PRINT_SCREEN); settle();
    down(K_X1); GOT("08: 0A: 0A:20"); up(K_X1); GOT("02:20 00:20 00:");
    default_layer_state = 4;
    down(K_X1); GOT("00:46"); up(K_X1); GOT("00:");
}
static void t_S4(void) {
    put(K_X1, LF_VOIC); settle();
    tap(K_X1); GOT("m00CF");
    default_layer_state = 4;
    uint32_t before     = now_ms();
    down(K_X1); GOT("08: 08:06"); CHECK(now_ms() - before == 20);
    up(K_X1); GOT("00:06 00:"); CHECK(now_ms() - before == 20);
}
static void t_S5(void) { put(K_X1, LF_VOIC); settle(); tap(K_X1); tap(K_X1); GOT("m00CF"); }
// Held while another media key is used: the release sends it again.
static void S_voice_release_after_other_media(void) {
    put(K_X1, LF_VOIC); put(K_X2, KC_VOLU); settle();
    down(K_X1); tap(K_X2); GOT("m00CF m00E9 m0000"); up(K_X1); GOT("m00CF");
}
static void t_S6(void) { t_S5(); put(K_X2, KC_VOLU); tap(K_X2); tap(K_X1); GOT("m00E9 m0000 m00CF"); }
static void t_S7(void) { put(K_X1, LF_VOIC); on_bluetooth_1(); down(K_X1); GOT("rA3CF00"); up(K_X1); GOT("rA3CF00"); }
static void t_S8(void) { put(K_X1, KC_SYSTEM_POWER); settle(); tap(K_X1); GOT("s0081 s0000"); }
static void t_S9(void) { put(K_X1, KC_APP); settle(); tap(K_X1); GOT("00:65 00:"); default_layer_state = 4; tap(K_X1); GOT("00:65 00:"); }
static void t_S10(void) { put(K_X1, KC_APP); settle(); keymap_config.no_gui = true; tap(K_X1); GOT(""); default_layer_state = 4; tap(K_X1); GOT("00:65 00:"); }
static void t_S12(void) { put(K_X1, LF_LOCK); on_windows(); keymap_config.no_gui = true; tap(K_X1); GOT("08: 08:0F 00:0F 00:"); }
static void t_S13(void) { settle(); down(K_A); down(K_FN); down(K_3); GOT("00:04 01:04 01:04.52"); }
static void t_S14(void) {
    static const uint8_t nothing[] = {0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x13, 0x15, 0x1F};
    settle();
    for (size_t i = 0; i < sizeof(nothing); i++) { put(K_X1, 0x7E00 + nothing[i]); tap(K_X1); GOT(""); }
}

// ---- Backlight ----
static void light_is(int level, bool breathing, uint8_t saved) {
    CHECK(light_level == level); CHECK(light_breathing == breathing); CHECK(saved_backlight == saved);
}
static void t_B1(void) {
    put(K_X1, LF_BLNX); settle(); light_is(3, false, 0x1F);
    tap(K_X1); light_is(3, true, 0x1F); CHECK(is_saved(0x0D, 0, 1, 1));
    tap(K_X1); light_is(0, false, 0x1E); CHECK(is_saved(0x09, 0, 1, 1));
    tap(K_X1); light_is(3, false, 0x1D); CHECK(is_saved(0x0B, 0, 1, 1));
    tap(K_X1); light_is(3, true, 0x1F); GOT("");
}
static void t_B2(void) {
    put(K_X1, LF_BLPV); settle();
    tap(K_X1); light_is(0, false, 0x1E);
    tap(K_X1); light_is(3, true, 0x1F);
    tap(K_X1); light_is(3, false, 0x1D);
    tap(K_X1); light_is(0, false, 0x1C); GOT("");
}
static void t_B3(void) {
    put(K_X1, BL_DOWN); settle();
    for (int i = 0; i < 5; i++) { tap(K_X1); CHECK(light_level == (i < 2 ? 2 - i : 0)); CHECK(saved_backlight >> 3 == light_level); }
    CHECK(is_saved(0x0B, 0, 1, 1)); // the mode stays
    put(K_X1, BL_UP); tap(K_X1); CHECK(light_level == 1); GOT("");
}
static void t_B4(void) { put(K_X1, BL_UP); settle(); for (int i = 0; i < 3; i++) { tap(K_X1); CHECK(light_level == 4); } GOT(""); }
static void t_B5(void) {
    put(K_X1, BL_UP); put(K_X2, BL_DOWN); saved_backlight = 0x1E; with_flags(0x09);
    tap(K_X1); light_is(0, false, 0x1E); tap(K_X2); light_is(0, false, 0x1E);
}
static void t_B6(void) {
    put(K_X1, LF_BLNX); saved_backlight = 0x1E; with_flags(0x09);
    backlight_config_t level_0 = {.valid = 1, .breathing = 1};
    backlight_level_noeeprom(0); eeconfig_update_backlight(&level_0);
    tap(K_X1); light_is(2, false, 0x15); CHECK(is_saved(0x0B, 0, 1, 1));
}

// A step starts from the saved level, not from the one in use (VIA, or 0 while the computer sleeps).
static void B_step_from_saved_down(void) {
    put(K_X1, BL_DOWN); settle(); light_is(3, false, 0x1F);
    backlight_level_noeeprom(0); // in use: off
    tap(K_X1); light_is(2, false, 0x17);
}
static void B_step_from_saved_up(void) {
    put(K_X1, BL_UP); settle(); backlight_level(1); // saved level 1, on
    backlight_level_noeeprom(0);
    tap(K_X1); light_is(2, false, 0x17);
    backlight_level_noeeprom(4);
    tap(K_X1); light_is(3, false, 0x1F);
}

// ---- Erasing ----
static void t_E1(void) { settle(); down(K_FN); down(K_LSFT); down(K_BSPC); run(2999); up(K_BSPC); run(6000); GOT(""); CHECK(!restarted); }
static void erase_table(uint32_t release_after) {
    down(K_FN); down(K_LSFT); down(K_BSPC);
    log_lights = true;
    run(2999); GOT("");
    run(1); GOT("a95 L0 P1"); CHECK(saved_backlight == 0x1F); CHECK(!light_breathing);
    if (release_after) { run(release_after); up(K_BSPC); }
    run(500 - release_after); GOT("");
    run(1); GOT("a0 L0");
    run(499); GOT(""); run(1); GOT("a95 L0 P1");
    run(499); GOT(""); run(1); GOT("a0 L0");
    run(498); GOT(""); run(1);
    GOT("ERASE rA631 rA652 rNAME rA651 rA632 rA652 rNAME rA651 rA633 rA652 rNAME rA651");
    run(1); GOT("a95 L0 P1");
    run(498); GOT(""); run(1); GOT("RESTART");
}
static void t_E2(void) { settle(); erase_table(1); }
static void t_E3(void) { on_bluetooth_1(); erase_table(0); }
static void t_E4(void) { settle(); down(K_FN); down(K_BSPC); down(K_LSFT); run(5499); CHECK(!restarted); run(1); CHECK(restarted); }
static void t_E6(void) { settle(); down(K_FN); down(K_LSFT); down(K_BSPC); run(3001); up(K_BSPC); up(K_LSFT); up(K_FN); run(129); tap(K_A); GOT("00:04 00:"); run(2370); CHECK(restarted); }
static void X_second_long_press_changes_nothing(void) {
    put(K_X1, EE_CLR); put(K_X2, EE_CLR); settle();
    down(K_X1); run(3001); up(K_X1); down(K_X2); run(2498); CHECK(!restarted); run(1); CHECK(restarted);
}
static void X_charging_light_off_while_erasing(void) { settle(); run(4000); CHECK(charge_light == 255); down(K_FN); down(K_LSFT); down(K_BSPC); run(3001); CHECK(charge_light == 0); CHECK(low_light == 95); }
static void t_D4(void) { settle(); down(K_FN); down(K_LSFT); up(K_FN); down(K_ESC); GOT("DFU"); }

// ---- Dropped events and waking ----
static void t_X1(void) { settle(); down(K_A); set_slider(SLIDER_AT_OFF); up(K_A); GOT("00:04"); }
static void t_X2(void) { settle(); set_slider(SLIDER_AT_OFF); tap(K_T); GOT(""); }
static void t_X3(void) { on_bluetooth_1(); is_dark = true; tap(K_A); GOT(""); CHECK(woken == 0); }
static void t_X4(void) { on_bluetooth_1(); is_dark = true; is_awake = false; down(K_A); GOT("rA10000040000000000"); CHECK(woken == 1); }
static void t_X5(void) {
    settle(); computer_sleeps(true); run(3000);
    uint32_t before = now_ms();
    down(K_A); GOT("WAKE 00:04"); CHECK(now_ms() - before == 1000);
}
static void t_X6(void) { settle(); computer_sleeps(true); run(2990); down(K_A); GOT("00:04"); CHECK(wakes == 0); }
static void t_X7(void) { settle(); computer_sleeps(false); run(3000); down(K_A); GOT("00:04"); CHECK(wakes == 0); }
// Letting go of the last key doesn't wake the computer. A key still down does, for the release of another.
static void X_no_waking_at_last_release(void) {
    settle(); down(K_A); computer_sleeps(true); run(3000);
    up(K_A); GOT("00:04 00:"); CHECK(wakes == 0);
}
static void X_waking_for_release_with_key_down(void) {
    settle(); down(K_A); down(K_T); computer_sleeps(true); run(3000);
    up(K_A); CHECK(wakes == 1);
}
static void X_no_waking_without_cable_or_on_bluetooth(void) {
    settle(); computer_sleeps(true); run(3000); set_cable(false); tap(K_A); GOT("00:04 00:");
    set_cable(true); connection_switch(CONN_USB, CONN_BT1, false); tap(K_A);
    GOT("rA631 rA69E rA10000040000000000 rA10000000000000000"); CHECK(wakes == 0);
}
// Stock flips the setting here. Ours counts the whole time again after waking up.
static void t_X8_ours(void) {
    settle(); down(K_FN); down(K_SPC); run(1500);
    long_press_forget(); // what the sleep part does at every wake-up
    down(K_FN); down(K_SPC); run(700); GOT("");
    run(1299); GOT(""); run(1); GOT(TOUCH_OFF);
}
static void X_press_again_without_release(void) { settle(); down(K_FN); down(K_SPC); run(1500); down(K_SPC); run(1999); GOT(""); run(1); GOT(TOUCH_OFF); }
static void X_many_keys_held(void) {
    // More changed keys than there are places to remember them: the rest is ignored and nothing stays down.
    for (uint8_t col = 0; col < 15; col++) { put((place_t){0, col}, KC_F1); put((place_t){1, col}, KC_F1); }
    set_saved(0x0B | NUMBER_F, 0, 1, 1); saved_default_layer = 2; settle();
    for (uint8_t col = 0; col < 15; col++) { down((place_t){0, col}); down((place_t){1, col}); }
    for (uint8_t col = 0; col < 15; col++) { up((place_t){0, col}); up((place_t){1, col}); }
    GOT("m0070 m0000");
}

// ---- The touch bar's knob and tap key ----
static void swipe(void) {
    static const uint8_t some[] = {10, 12, 14, 18};
    for (int i = 0; i < 4; i++) { touch(some[i]); run(20); }
}
static void tap_bar(void) { run(300); touch(25); run(30); touch(25); run(60); }
#define ANSWER "t610D0A"
#define THREE ANSWER " " ANSWER " " ANSWER " "
static void X_knob_ignores_the_row_switches(void) {
    with_flags(0x0B | SWAP | NUMBER_F); swipe(); GOT(THREE "m00EA m0000 " ANSWER);
    down(K_FN); run(60); swipe(); GOT(THREE "m0070 m0000 " ANSWER);
}
static void X_tap_ignores_the_row_switches(void) { put(K_TAP, KC_1); with_flags(0x0B | NUMBER_F); tap_bar(); GOT(ANSWER " " ANSWER " 00:1E 00:"); }
static void X_knob_and_tap_over_the_radio(void) {
    put_on_knob(KC_B); put(K_TAP, KC_A); on_bluetooth_1();
    swipe(); GOT(THREE "rA10000050000000000 " ANSWER " rA10000000000000000");
    run(60); tap_bar(); GOT(ANSWER " " ANSWER " rA10000040000000000 rA10000000000000000");
}
static void X_tap_sends_our_own_keys(void) { put(K_TAP, LF_LOCK); settle(); tap_bar(); GOT(ANSWER " " ANSWER " 01: 09: 09:14 08:14 00:14 00:"); }
static void X_touch_bar_leaves_long_presses_alone(void) {
    put(K_X1, LF_TBAR); put(K_TAP, LF_TBAR); put_on_knob(LF_TBAR); settle();
    down(K_X1); run(1000); swipe(); run(60); tap_bar(); GOT(THREE ANSWER " " ANSWER " " ANSWER);
    run(1000); GOT(TOUCH_OFF);
}
// The touch bar's own rules: one wake-up, then steps go out at once, also with a key down.
static void X_knob_with_a_key_down_wakes_once(void) {
    settle(); down(K_A); computer_sleeps(true); run(3000);
    for (int i = 10; i < 16; i += 2) { touch(i); run(20); }
    touch(18); housekeeping_task_kb(); CHECK(wakes == 1);
    USB_DRIVER.state = USB_SUSPENDED; // the computer takes longer to wake up
    forget(); touch(22); housekeeping_task_kb(); GOT("m00EA m0000 " ANSWER); CHECK(wakes == 1);
}

static void hold_bar(uint16_t keycode) { put(K_TAP, keycode); settle(); run(400); rest_finger(101); }
static void X_hold(void) { hold_bar(KC_A); GOT("00:04"); rest_finger(3000); GOT(""); run(60); GOT("00:"); }
static void X_hold_layer(void) { hold_bar(MO(1)); CHECK(layer_state == 2); rest_finger(1000); down(K_1); GOT("m0070"); up(K_1); GOT("m0000"); run(60); CHECK(layer_state == 0); GOT(""); }
static void X_hold_our_own_key(void) { hold_bar(LF_LOCK); GOT("01: 09: 09:14"); rest_finger(1000); GOT(""); run(60); GOT("08:14 00:14 00:"); }
static void X_hold_ends_with_the_slider_off(void) {
    hold_bar(KC_A); GOT("00:04"); set_slider(SLIDER_AT_OFF); rest_finger(1); GOT("00:"); rest_finger(1000); run(60); GOT("");
}
static void X_hold_ends_in_the_dark(void) {
    for (is_awake = false; ; is_awake = true) {
        is_dark = false; bool awake = is_awake; is_awake = true;
        put(K_TAP, MO(1)); settle(); run(400); rest_finger(101); CHECK(layer_state == 2);
        is_dark = true; is_awake = awake; run(1); CHECK(layer_state == 0); CHECK(is_dark); CHECK(woken == 0);
        if (awake) break;
    }
}
// What a tap dance on the tap key sends then
static void X_release_of_a_tap_dance_in_the_dark(void) {
    put_on_knob(MO(1)); settle(); // the stand-in for QMK gives every other place this key
    action_exec(MAKE_EVENT(VIAL_MATRIX_MAGIC, VIAL_MATRIX_MAGIC, true, KEY_EVENT)); CHECK(layer_state == 2);
    is_dark = true; set_slider(SLIDER_AT_OFF);
    action_exec(MAKE_EVENT(VIAL_MATRIX_MAGIC, VIAL_MATRIX_MAGIC, false, KEY_EVENT)); CHECK(layer_state == 0);
}
static void X_hold_ends_when_the_bar_is_switched_off(void) {
    put(K_X1, LF_TBAR); hold_bar(KC_A); GOT("00:04"); down(K_X1); rest_finger(1998); GOT(""); rest_finger(3); GOT("t80FF65 00: t80FF65");
}
static void X_hold_starts_no_long_press(void) {
    put(K_X1, LF_TBAR); hold_bar(LF_TBAR); rest_finger(5000); GOT("");
    down(K_X1); run(60); rest_finger(1000); run(938); GOT(""); run(2); GOT(TOUCH_OFF);
}

#define T(name) {#name, name}
static const test_t tests[] = {
    T(t_M1_M2), T(t_M3), T(t_M4), T(t_M5), T(t_M6), T(t_M7), T(t_M8), T(t_M9), T(t_M10), T(t_M11),
    T(t_W1), T(t_W2), T(t_W3), T(t_W4), T(t_W5), T(t_W6), T(t_W7), T(t_W8), T(X_system_keys_on_layers_4_and_5),
    T(t_C1), T(t_C2), T(t_C3), T(t_C4), T(t_C5), T(t_C6), T(t_C7), T(t_C8), T(t_C9), T(t_C10), T(t_C11), T(t_C12), T(t_C13), T(t_C14), T(t_C15),
    T(X_bluetooth_5), T(X_slider_off_ignores_connection_keys),
    T(t_H1), T(t_H2), T(t_H3), T(t_H4), T(t_H5), T(t_H6), T(t_H7), T(X_same_keycode_counts_from_the_first), T(X_long_press_over_the_clock_end),
    T(t_F1), T(t_F2), T(t_F3), T(t_F4), T(t_F5), T(t_F6), T(t_F7), T(t_F8), T(t_F9), T(t_F10), T(t_F11), T(t_F12), T(t_F13), T(t_F14_ours),
    T(t_F15_ours), T(t_F16), T(X_fn_row_stays_media_with_number_row_f), T(X_digits_stay_with_media_swap), T(X_release_after_switching_back),
    T(X_keycode_changed_while_held), T(X_backlight_press_then_digit_release), T(X_combos_are_told_apart_by_keycode),
    T(t_S1), T(t_S2), T(t_S3), T(t_S4), T(t_S5), T(t_S6), T(S_voice_release_after_other_media), T(t_S7), T(t_S8), T(t_S9), T(t_S10), T(t_S12), T(t_S13), T(t_S14),
    T(t_B1), T(t_B2), T(t_B3), T(t_B4), T(t_B5), T(t_B6), T(B_step_from_saved_down), T(B_step_from_saved_up),
    T(t_E1), T(t_E2), T(t_E3), T(t_E4), T(t_E6), T(X_second_long_press_changes_nothing), T(X_charging_light_off_while_erasing), T(t_D4),
    T(t_X1), T(t_X2), T(t_X3), T(t_X4), T(t_X5), T(t_X6), T(t_X7), T(t_X8_ours), T(X_no_waking_at_last_release), T(X_waking_for_release_with_key_down), T(X_no_waking_without_cable_or_on_bluetooth),
    T(X_press_again_without_release), T(X_many_keys_held),
    T(X_knob_ignores_the_row_switches), T(X_tap_ignores_the_row_switches), T(X_knob_and_tap_over_the_radio), T(X_tap_sends_our_own_keys),
    T(X_touch_bar_leaves_long_presses_alone), T(X_knob_with_a_key_down_wakes_once),
    T(X_hold), T(X_hold_layer), T(X_hold_our_own_key), T(X_hold_ends_with_the_slider_off), T(X_hold_ends_in_the_dark), T(X_release_of_a_tap_dance_in_the_dark),
    T(X_hold_ends_when_the_bar_is_switched_off), T(X_hold_starts_no_long_press),
};

int main(void) { return run_tests(tests, ARRAY_SIZE(tests)); }
