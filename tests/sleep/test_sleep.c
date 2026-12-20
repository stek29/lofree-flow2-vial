// SPDX-License-Identifier: GPL-2.0-or-later
// Sleep. A test is named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules, W_ the ways back in.
#include <stdio.h>
#include "battery_light.h"
#include "chip.h"
#include "touch_bar.h"
#include "usb_main.h"
#include "connection.h"
#include "flow2_settings.h"
#include "sleep.h"
#include "wireless/lowpower.h"
#include "wireless/module.h"

#define STEP(step) CHECK(lpwr_get_state() == LPWR_##step)
#define NEAR(value, expected, more) do { int v = (int)(value); if (v < (expected) || v > (expected) + (more)) { printf("  FAIL %s:%d: %s is %d, not %d\n", __FILE__, __LINE__, #value, v, (int)(expected)); failures++; } } while (0)
#define A_DOWN "rA10000040000000000"
#define NO_KEYS "rA10000000000000000"
#define SELECT "rA631 rA69E"
#define AWAKE_AGAIN "t800065 " SELECT " rA780"

// ---- Starts ----

static void at_rest(void) {
    *md_getp_bat() = 80;
    go(5000); // the connection light has ended
    last_matrix_activity_trigger();
    forget();
    forget_chip();
}
static void wireless(uint8_t flags, uint8_t conn, bool connected) {
    slider(WIRELESS); cable(false);
    set_saved(flags, conn, conn > 5 ? 1 : conn, conn);
    power_on(); go(200);
    if (connected) radio_connects();
    at_rest();
}
static void bt(void) { wireless(0x0B, 1, true); }
static void usb(bool with_cable) { slider(WIRED); cable(with_cable); power_on(); at_rest(); }

static void decided(void) { sleep_request_idle(); go(1); STEP(PRESLEEP); }
static void asleep(void) { bt(); decided(); NEAR(until_stop(), 249, 3); forget(); forget_chip(); }
static void switched_off(void) { bt(); slider(SLIDER_AT_OFF); NEAR(until_stop(), 260, 4); GOT("t800A65"); forget_chip(); }
static void low(void) { bt(); battery_light_request_sleep(); go(1); NEAR(until_stop(), 649, 5); GOT("t800A65 rA611"); forget_chip(); }
static void awake_at(int level) { STEP(NORMAL); CHECK(!stopped); CHECK(!restarted); CHECK(!sleep_is_dark()); CHECK(radio_awake()); CHECK(!radio_switching_off()); CHECK(light_level == level); }
static void awake(void) { awake_at(3); }

// ---- Going to sleep ----

static void t_A1(void) { bt(); go(59999); STEP(NORMAL); go(1); STEP(PRESLEEP); }
static void t_A2(void) { t_A1(); go(49); GOT(""); go(22); GOT("t800A65"); }
static void t_A3(void) { t_A1(); NEAR(until_stop(), 250, 2); GOT("t800A65"); STEP(STOP); go(100000); CHECK(stopped); GOT(""); }
static void t_A4(void) {
    wireless(0x03, 1, true); decided(); NEAR(until_stop(), 249, 3); GOT("");
    CHECK(!(chip.exti.IMR & 1 << 10)); touch_byte(); CHECK(stopped);
    key(K_A, true); go(250); awake(); GOT(A_DOWN " " SELECT " rA780");
}
static void t_A5(void) { bt(); radio_value(0x60, 0); go(1); STEP(PRESLEEP); NEAR(until_stop(), 249, 3); }
static void in_step_2(uint32_t ms) { bt(); decided(); while (lpwr_get_state() != LPWR_STOP) go(1); go(ms); forget(); }
static void t_A6(void) { in_step_2(50); radio_value(0x60, 1); STEP(WAKEUP); go(198); STEP(WAKEUP); go(3); awake(); CHECK(stops == 0); GOT(AWAKE_AGAIN); }
static void via(void) {
    uint8_t packet[36] = {0xAF, 0x60, 32, 1}, sum = 0;
    for (int i = 0; i < 35; i++) sum += packet[i];
    packet[35] = sum;
    radio_says(packet, sizeof(packet)); radio_passes();
}
static void t_A7(void) { in_step_2(50); via(); STEP(WAKEUP); go(80); STEP(WAKEUP); go(120); awake(); CHECK(stops == 0); }
static void t_A8(void) {
    bt(); radio_loses(); go(9900); STEP(NORMAL);
    uint32_t zero = now_ms();
    while (lpwr_get_state() == LPWR_NORMAL && now_ms() - zero < 2000) go(1);
    NEAR(now_ms() - zero, 100, 510); GOT(SELECT);
    NEAR(until_stop(), 649, 5); GOT("t800A65 rA611");
}
static void t_A9(void) {
    bt(); key(K_A, true); go(70000); STEP(PRESLEEP); CHECK(!stopped); GOT(A_DOWN);
    key(K_A, false); NEAR(until_stop(), 205, 5); GOT("t800A65 " NO_KEYS);
}
static void t_A10(void) {
    in_step_2(20); key(K_A, true); NEAR(until_stop(), 160, 25); GOT(A_DOWN);
    key(K_A, false); CHECK(!stopped); go(10); GOT(NO_KEYS); go(192); awake();
}
static void t_A11(void) {
    // How long the tries take here is up to the stand-in for the radio thread. What counts: it waits for both reports.
    in_step_2(1); radio_silent = true; key(K_A, true); go(10); key(K_A, false);
    NEAR(until_stop(), 400, 900); radio_silent = false; CHECK(stops == 1);
}
static void t_A12(void) { bt(); decided(); key(K_A, true); go(25); key(K_A, false); NEAR(until_stop(), 224, 4); GOT(A_DOWN " " NO_KEYS " t800A65"); }
static void t_A13(void) {
    usb(true); go(70000); STEP(NORMAL); cable(false); go(70000); STEP(NORMAL); cable(true); go(1000); STEP(NORMAL); CHECK(stops == 0); GOT("");
}
static void t_A14(void) { usb(true); sleep_request_idle(); go(300); STEP(NORMAL); slider(WIRELESS); go(300); STEP(NORMAL); CHECK(stops == 0); }
static void t_A15(void) { wireless(0x0B, 4, false); for (int s = 0; s < 130; s++) { go(1000); forget(); all_radio[0] = 0; STEP(NORMAL); } CHECK(stops == 0); }

static void X_idle_waits_for_released_keys_only_when_idle(void) { bt(); key(K_A, true); go(20); slider(SLIDER_AT_OFF); NEAR(until_stop(), 260, 4); GOT(A_DOWN " " NO_KEYS " t800A65"); }
static void X_all_keys_released_before_switching_off(void) {
    bt(); register_code(KC_LSFT); register_code(KC_A); register_code(KC_VOLU); mouse.buttons = 1; go(1); forget();
    slider(SLIDER_AT_OFF); go(15); GOT(NO_KEYS " rA80000000000 rA30000"); CHECK(radio_switching_off());
}
static void X_nothing_released_when_not_connected(void) { bt(); register_code(KC_A); radio_loses(); *md_getp_state() = MD_STATE_DISCONNECTED; go(2); forget(); sleep_request_off(); go(5); GOT(""); CHECK(radio_switching_off()); }
static void X_the_last_reason_counts(void) {
    bt(); sleep_request_idle(); sleep_request_off(); go(1); CHECK(lpwr_get_mode() == LPWR_MODE_OFF);
}
static void X_low_battery_before_switched_off(void) {
    bt(); sleep_request_idle(); battery_light_request_sleep(); sleep_request_off(); go(1); CHECK(lpwr_get_mode() == LPWR_MODE_LOW_BATTERY);
}
static void X_a_change_drops_all_requests(void) {
    bt(); sleep_request_idle(); sleep_request_off(); battery_light_request_sleep();
    connection_switch(CONN_BT1, CONN_BT1, false); go(300); STEP(NORMAL); CHECK(stops == 0);
}
static void X_a_change_wakes_from_steps_1_and_2(void) {
    in_step_2(50); connection_switch(CONN_BT1, CONN_BT2, false); STEP(WAKEUP); go(198); STEP(WAKEUP); go(3); STEP(NORMAL);
}
static void X_sleep_asked_for_while_waking_is_ignored(void) { asleep(); cable(true); radio_value(0x60, 0); go(400); STEP(NORMAL); }

// ---- Waking from idle ----

static void t_B1(void) {
    asleep(); key(K_A, true); go(5); GOT(""); go(2); GOT(A_DOWN);
    go(353); GOT(AWAKE_AGAIN); key(K_A, false); go(8); GOT(NO_KEYS);
}
static void t_B2(void) { asleep(); key(K_A, true); CHECK(light_level == 0); go(198); STEP(WAKEUP); forget(); go(3); awake(); GOT(AWAKE_AGAIN); CHECK(activity() >= now_ms() - 2); }
static void t_B3(void) { asleep(); key(K_A, true); go(40); key(K_A, false); go(10); GOT(A_DOWN " " NO_KEYS); go(152); awake(); GOT(AWAKE_AGAIN); }
static void t_B4(void) { asleep(); key(K_A, true); go(197); key(K_A, false); go(300); awake(); GOT(A_DOWN " " AWAKE_AGAIN); }
static void t_B5(void) { asleep(); key(K_FN, true); go(40); key(K_FN, false); go(200); awake(); forget(); key(K_A, true); go(7); GOT(A_DOWN); }
static void t_B6(void) { asleep(); touch_byte(); CHECK(!stopped); go(202); awake(); GOT(AWAKE_AGAIN); }
static void t_B7(void) { saved_default_layer = 2; asleep(); touch_byte(); go(202); awake(); GOT("t800065 " SELECT); }
static void t_B8(void) { asleep(); slider(WIRED); CHECK(stopped); cable(true); CHECK(!stopped); go(700); awake(); CHECK(connection_current() == CONN_USB); CHECK(fake_usb.state != USB_STOP); }
static void t_B9(void) { asleep(); cable(true); CHECK(!stopped); go(202); awake(); GOT(AWAKE_AGAIN); }
static void t_B10(void) { wireless(0x0B, 6, true); decided(); until_stop(); forget(); key(K_A, true); go(202); awake(); GOT(A_DOWN " t800065 rA630 rA6FF rA780"); }
static void t_B11(void) { asleep(); slider(WIRED); key(K_A, true); CHECK(!stopped); key(K_A, false); go(700); awake(); CHECK(connection_current() == CONN_USB); go(70000); awake(); CHECK(stops == 1); }

static void t_C1(void) {
    asleep();
    for (int i = 0; i < 3; i++) { radio_byte(); CHECK(!stopped); NEAR(until_stop(), 199, 3); }
    GOT(""); CHECK(stops == 4);
}
static void t_C2(void) { asleep(); radio_byte(); go(20); radio_value(0x60, 1); go(197); STEP(WAKEUP); go(4); awake(); CHECK(stops == 1); }
static void t_C3(void) { asleep(); radio_byte(); go(20); via(); go(170); STEP(WAKEUP); go(12); awake(); CHECK(stops == 1); }
static void t_C4(void) { asleep(); radio_byte(); go(20); radio_loses(); NEAR(until_stop(), 579, 6); GOT("rA611"); }
static void t_C5(void) { t_C4(); key(K_A, true); go(2); awake(); GOT(AWAKE_AGAIN); go(8); GOT(A_DOWN); }

static void X_a_second_key_pressed_while_waking(void) { asleep(); key(K_A, true); go(100); key(K_S, true); go(102); awake(); GOT(A_DOWN " rA10000041600000000 " AWAKE_AGAIN); key(K_S, false); go(10); key(K_A, false); go(10); GOT(A_DOWN " " NO_KEYS); }
static void X_key_held_over_the_end_works_again(void) { t_B1(); key(K_A, true); go(8); key(K_A, false); go(8); GOT(A_DOWN " " NO_KEYS); }
static void X_key_after_a_lost_release_works(void) { t_B4(); key(K_S, true); go(8); GOT("rA10000160000000000"); }
static void X_long_press_ends_at_waking(void) {
    // Held for 2 s it switches the touch bar off. The wake-up work ends that, and the key found again after it starts a new one.
    asleep(); key(K_FN, true); go(10); key(K_SPC, true); go(2150); awake(); CHECK(flow2_settings.touch_bar_on); go(150); CHECK(!flow2_settings.touch_bar_on);
}
static void X_many_nights(void) { asleep(); for (int i = 0; i < 20; i++) { key(K_A, true); go(30); key(K_A, false); go(300); awake(); sleep_request_idle(); go(1); NEAR(until_stop(), 249, 3); } CHECK(stops == 21); }
static void X_waking_is_activity(void) { asleep(); cable(true); cable(false); go(201); awake(); go(59990); STEP(NORMAL); go(20); STEP(PRESLEEP); }

// ---- Cable in, wireless ----

static void dark_with_cable(void) { bt(); cable(true); go(60001); STEP(PRESLEEP); go(500); }
static void t_D1(void) {
    dark_with_cable(); CHECK(sleep_is_dark()); CHECK(!sleep_is_slider_dark()); CHECK(light_level == 0); CHECK(touch_bar_ext_dark());
    go(100000); STEP(PRESLEEP); CHECK(stops == 0); GOT(""); CHECK(pin_modes[A9] == PIN_FUNCTION && pin_modes[A10] == PIN_FUNCTION && pin_modes[D2] == PIN_IN_UP);
}
static void t_D2(void) { dark_with_cable(); key(K_A, true); go(6); go(2); awake(); go(20); key(K_A, false); go(10); GOT("t800065 " A_DOWN " " SELECT " rA780 " NO_KEYS); }
static void t_D2_touch(void) { dark_with_cable(); touch(30); go(3); awake(); }
static void t_D3(void) { dark_with_cable(); cable(false); NEAR(until_stop(), 200, 4); CHECK(!sleep_is_dark()); }

// ---- Slider off ----

static void t_E1(void) {
    bt(); slider(SLIDER_AT_OFF); go(9); STEP(NORMAL); CHECK(light_level == 3);
    go(3); STEP(PRESLEEP); CHECK(light_level == 0); NEAR(until_stop(), 248, 4); GOT("t800A65");
}
static void t_E2(void) { switched_off(); key(K_A, true); touch_byte(); CHECK(stopped); GOT(""); }
static void t_E3(void) { switched_off(); radio_byte(); CHECK(!stopped); NEAR(until_stop(), 199, 3); GOT(""); }
static void t_E4(void) { switched_off(); slider(WIRELESS); CHECK(restarted); GOT("RESTART"); }
static void off_with_cable_at_start(void) {
    slider(SLIDER_AT_OFF); cable(true); set_saved(0x0B, 1, 1, 1); power_on(); go(1000);
    STEP(NORMAL); CHECK(sleep_is_slider_dark()); CHECK(light_level == 0); CHECK(touch_bar_ext_switched_off()); CHECK(!touch_bar_ext_dark()); CHECK(stops == 0);
}
static void t_E5(void) {
    failures += in_own_process("after the restart", off_with_cable_at_start);
    switched_off(); cable(true); CHECK(restarted); GOT("RESTART");
}
static void t_E6(void) { off_with_cable_at_start(); radio_connects(); go(4000); forget(); key(K_A, true); go(20); key(K_A, false); go(20); GOT(""); CHECK(sleep_is_slider_dark()); }
static void t_E7(void) { off_with_cable_at_start(); radio_connects(); go(4000); cable(false); NEAR(until_stop(), 250, 14); CHECK(lpwr_get_mode() == LPWR_MODE_OFF); }
static void t_E8(void) {
    asleep(); slider(SLIDER_AT_OFF); CHECK(stopped); key(K_A, true); CHECK(!stopped); key(K_A, false);
    CHECK(until_stop() > 0); CHECK(lpwr_get_mode() == LPWR_MODE_OFF); slider(WIRELESS); CHECK(restarted);
}
static void t_E9(void) {
    usb(true); slider(SLIDER_AT_OFF); go(12); STEP(NORMAL); CHECK(sleep_is_slider_dark()); CHECK(light_level == 0);
    key(K_A, true); go(300); GOT(""); STEP(NORMAL);
}
static void t_E10(void) { t_E9(); cable(false); NEAR(until_stop(), 250, 14); GOT("t800A65"); CHECK(fake_usb.state == USB_STOP); CHECK(bus_low); CHECK(pin_modes[A10] == PIN_IN_UP); }
static void t_E11(void) {
    usb(true); slider(SLIDER_AT_OFF); go(5); slider(WIRED); go(300); CHECK(!sleep_is_dark()); CHECK(!restarted); CHECK(light_level == 3);
    slider(SLIDER_AT_OFF); go(100); CHECK(sleep_is_slider_dark()); slider(WIRED); go(1); CHECK(restarted);
}
static void t_E12(void) { slider(SLIDER_AT_OFF); cable(false); set_saved(0x0B, 1, 1, 1); radio_connects_to = 0x31; power_on(); NEAR(until_stop(), 545, 15); CHECK(lpwr_get_mode() == LPWR_MODE_OFF); }
static void X_start_with_the_slider_off_and_nobody_there(void) { slider(SLIDER_AT_OFF); cable(false); set_saved(0x0B, 1, 1, 1); power_on(); NEAR(until_stop(), 945, 20); slider(WIRELESS); CHECK(restarted); }

// The light comes on again after the sleep work, and must be off at the stop. Unlike stock, where the chip then never really stops.
static void stops_at_the_first_try(void) { CHECK(until_stop() > 0); CHECK(light_level == 0); CHECK(stops == 1); CHECK(straight == 0); }
static void started_with_the_slider_off(void) {
    slider(SLIDER_AT_OFF); cable(false); power_on(); go(110); CHECK(light_level == 3);
    stops_at_the_first_try(); NEAR(now_ms(), 270, 15); CHECK(lpwr_get_mode() == LPWR_MODE_OFF); CHECK(saved_writes == 0);
}
static void off_then_wired(void) { started_with_the_slider_off(); slider(WIRED); CHECK(restarted); }
static void off_then_wireless(void) { started_with_the_slider_off(); slider(WIRELESS); CHECK(restarted); }
static void off_then_cable(void) { started_with_the_slider_off(); cable(true); CHECK(restarted); }
static void off_with_cable_then_wired(void) { // the start after off_then_cable
    slider(SLIDER_AT_OFF); cable(true); power_on(); go(1000); CHECK(sleep_is_slider_dark()); CHECK(stops == 0); CHECK(!restarted);
    slider(WIRED); go(1); CHECK(restarted);
}
static void X_start_with_the_slider_off_saved_on_usb(void) {
    failures += in_own_process("to wired", off_then_wired);
    failures += in_own_process("to wireless", off_then_wireless);
    failures += in_own_process("cable in", off_then_cable);
    failures += in_own_process("cable in, then to wired", off_with_cable_then_wired);
}
static void X_backlight_key_in_step_2(void) {
    put(K_X1, BL_UP); in_step_2(20); key(K_X1, true); go(10); CHECK(light_level == 4); key(K_X1, false);
    stops_at_the_first_try(); CHECK(saved_backlight >> 3 == 4);
    key(K_A, true); CHECK(!stopped); go(202); awake_at(4);
}
static void X_slider_unknown_restarts_too(void) { usb(true); slider(SLIDER_AT_OFF); go(20); slider(UNKNOWN); go(1); CHECK(restarted); }
static void X_off_doesnt_save_the_dark_light(void) { switched_off(); CHECK(saved_backlight == 0x1F); CHECK(saved_writes == 0); }
static void X_off_with_cable_never_becomes_idle(void) { off_with_cable_at_start(); radio_connects(); go(130000); STEP(NORMAL); CHECK(sleep_is_slider_dark()); }

// ---- Low battery ----

static void t_F1(void) { low(); }
static void t_F2(void) { low(); key(K_A, true); touch_byte(); CHECK(stopped); GOT(""); }
static void t_F3(void) { low(); slider(SLIDER_AT_OFF); slider(WIRELESS); CHECK(!stopped); CHECK(!restarted); NEAR(until_stop(), 400, 6); GOT("rA611"); CHECK(!restarted); }
static void t_F4(void) { low(); cable(true); go(2); awake(); CHECK(!restarted); GOT(AWAKE_AGAIN); }
static void t_F5(void) { bt(); cable(true); battery_light_request_sleep(); go(2); STEP(PRESLEEP); CHECK(sleep_is_dark()); CHECK(!sleep_is_slider_dark()); go(10000); CHECK(stops == 0); key(K_A, true); go(8); awake(); }
static void t_F6(void) {
    usb(false); fake_usb.state = USB_SUSPENDED; log_usb = true; battery_light_request_sleep(); go(1); CHECK(until_stop() > 0); CHECK(bus_low); CHECK(fake_usb.state == USB_STOP); GOT("t800A65 u-stop rA611");
    uint32_t zero = now_ms();
    cable(true); go(2); NEAR(now_ms() - zero, 50, 3); awake(); CHECK(!bus_low); GOT("t800065 u-start rA611 rA780"); CHECK(stops == 1);
}

// ---- Computer asleep ----

static void computer_asleep(uint32_t ms) { usb(true); computer_sleeps(true); go(1 + ms); }
static void t_K1(void) { computer_asleep(2990); GOT(""); CHECK(prepared == 0); CHECK(light_level == 3); }
static void t_K2(void) {
    computer_asleep(3001); GOT("t800A65"); CHECK(light_level == 0); STEP(NORMAL);
    CHECK(pin_modes[B6] == PIN_IN_DOWN); CHECK(pin_modes[A8] == PIN_IN_DOWN); CHECK(pin_modes[B7] == PIN_IN_DOWN); CHECK(pin_level(D2) == 0);
    CHECK(pin_modes[A9] == PIN_FUNCTION); CHECK(pin_modes[A10] == PIN_FUNCTION); CHECK(fake_usb.state == USB_SUSPENDED);
}
static void t_K3(void) { t_K2(); go(3020); GOT("t800A65"); CHECK(prepared == 2); }
static void t_K4(void) { t_K2(); uint32_t zero = now_ms(); key(K_A, true); go(7); CHECK(wakes == 1); NEAR(now_ms() - zero, 1005, 5); go(1); GOT("WAKE 00:04 t800065 rA611"); }
static void t_K5(void) {
    t_K2(); computer_wakes(); go(1); GOT("t800065 rA611"); CHECK(light_level == 3); STEP(NORMAL);
    CHECK(pin_modes[B6] == PIN_FUNCTION); CHECK(pin_modes[A8] == PIN_FUNCTION); CHECK(pin_level(B7) == 0); CHECK(pin_modes[D2] == PIN_IN_UP);
}
static void t_K6(void) { usb(true); computer_sleeps(false); go(3001); forget(); key(K_A, true); go(7); CHECK(wakes == 0); GOT("00:04"); }

// ---- Dangers ----

static void t_H1(void) {
    bt(); slider(SLIDER_AT_OFF); go(60); slider(WIRELESS); CHECK(until_stop() > 0); key(K_A, true); CHECK(stopped);
    slider(SLIDER_AT_OFF); CHECK(stopped); slider(WIRELESS); CHECK(restarted);
}
static void t_H2(void) {
    bt(); slider(SLIDER_AT_OFF); go(150); cable(true); CHECK(until_stop() > 0); key(K_A, true); CHECK(stopped);
    cable(false); CHECK(stopped); cable(true); CHECK(restarted);
}
static void t_H3(void) { switched_off(); radio_byte(); go(20); cable(true); CHECK(!restarted); CHECK(until_stop() > 0); cable(false); CHECK(stopped); cable(true); CHECK(restarted); }
static void t_H5(void) { bt(); decided(); interrupt_waits = true; NEAR(until_stop(), 449, 6); CHECK(straight == 1); key(K_A, true); CHECK(!stopped); go(202); awake(); }
static void t_H6(void) {
    computer_asleep(3001); slider(WIRELESS); go(300); CHECK(connection_current() == CONN_BT1); CHECK(light_level == 0);
    CHECK(pin_modes[B6] == PIN_IN_DOWN); CHECK(pin_modes[A8] == PIN_IN_DOWN); CHECK(pin_level(D2) == 0);
}
static void press_a(void) { key(K_A, true); }
static void plug_in(void) { cable(true); }
// The edge waits, the chip goes straight through and the pin counts.
static void t_H8(void) { bt(); decided(); before_wfi = press_a; go(260); CHECK(straight == 1); CHECK(stops == 0); go(250); awake(); }
static void t_H8_cable_when_off(void) { bt(); slider(SLIDER_AT_OFF); before_wfi = plug_in; go(300); CHECK(restarted); }
// The edge comes before the lock: its interrupt has run, and the chip stops all the same. The next edge counts.
static void t_H9(void) { bt(); decided(); before_lock = plug_in; CHECK(until_stop() > 0); cable(false); CHECK(stopped); cable(true); CHECK(!stopped); go(202); awake(); }

// ---- Registers and pins ----

static void t_G1_arming(void) {
    bt(); decided(); until_stop();
    CHECK(!strncmp(chip_log, "exti-reset A1* A2* A3* A4* C13* C11- C15+ B9+ C14+ A10- lock irqInit block1 WFI", 80));
    if (failures) printf("    %s\n", chip_log);
}
static void t_G2(void) {
    bt(); decided(); until_stop();
    CHECK(chip.exti.RTSR == 0xE21E); CHECK(chip.exti.FTSR == 0x2C1E); CHECK(chip.exti.IMR == 0xEE1E);
    CHECK(chip.afio.EXTICR[0] == 0); CHECK(chip.afio.EXTICR[1] == 0); CHECK(chip.afio.EXTICR[2] == 0x2010); CHECK(chip.afio.EXTICR[3] == 0x2220);
}
static void t_G1_stopping(void) {
    bt(); chip.nvic.ISPR[1] = 1; decided(); until_stop();
    CHECK(!(at_irq_init.systick.CTRL & 1)); CHECK(at_irq_init.rcc.MAINCLKSRC == 0); CHECK(at_irq_init.rcc.MAINCLKUEN == 1);
    CHECK(at_irq_init.cache.CR == 0x03000010); CHECK(at_irq_init.anctl.PLLENR == 0); CHECK(at_irq_init.pwr.ANAKEY1 == 0); CHECK(at_irq_init.pwr.ANAKEY2 == 0);
    CHECK(at_irq_init.scb.ICSR & 1 << 25); CHECK(at_irq_init.pwr.CR0 == 0x109); CHECK(!(at_irq_init.scb.SCR & 4)); CHECK(at_irq_init.nvic.ICPR[1]);
    CHECK(at_block1.pwr.CR0 == 0x3B00D); CHECK(at_block1.pwr.CFGR == 0x3B3); CHECK(!(at_block1.scb.SCR & 4)); CHECK(at_wfi.scb.SCR & 4);
}
static void t_G3(void) {
    asleep(); key(K_A, true);
    CHECK(!strcmp(chip_log, "block2 clocks UART1 UART3 QSPI TIM1 TIM3 TIM4 C11-serial matrix-pins unlock"));
    if (failures) printf("    %s\n", chip_log);
    CHECK(at_block2.scb.SCR & 4); CHECK(!(at_clocks.scb.SCR & 4)); CHECK(at_clocks.systick.CTRL & 1);
    CHECK(at_unlock.rcc.APB1ENR == 0xD7FA); CHECK(at_unlock.rcc.APB2ENR == 0x808); CHECK(at_unlock.cache.CR == 0x03000012);
}
static void armed_without_matrix(void) {
    CHECK(chip.exti.IMR == 0xCA00); CHECK(chip.exti.RTSR == 0xC200); CHECK(chip.exti.FTSR == 0x0800);
    CHECK(pin_modes[A1] == PIN_IN_UP); CHECK(pin_modes[C13] == PIN_IN_UP); CHECK(pin_modes[C0] == PIN_IN_UP); CHECK(pin_modes[B15] == PIN_IN_UP);
}
static void t_P1(void) { t_G2(); CHECK(pin_modes[A1] == PIN_IN_UP); CHECK(pin_modes[C0] == PIN_OPEN_DRAIN); CHECK(pin_modes[B15] == PIN_OPEN_DRAIN); CHECK(pin_modes[C11] == PIN_IN_UP); }
static void other_pins_stopped(void) {
    CHECK(pin_modes[A9] == PIN_IN_UP); CHECK(pin_modes[A10] == PIN_IN_UP); CHECK(pin_modes[C11] == PIN_IN_UP); CHECK(pin_modes[C15] == PIN_IN);
    CHECK(pin_modes[B6] == PIN_IN_DOWN); CHECK(pin_modes[A8] == PIN_IN_DOWN); CHECK(pin_modes[B7] == PIN_IN_DOWN);
    CHECK(pin_level(D2) == 0); CHECK(pin_level(B8) == 0); CHECK(light_level == 0); CHECK(pin_level(C7) == 1);
}
static void t_P2(void) { asleep(); other_pins_stopped(); }
static void t_P3(void) {
    asleep(); cable(true); go(202); awake();
    CHECK(pin_modes[A9] == PIN_FUNCTION); CHECK(pin_modes[A10] == PIN_FUNCTION); CHECK(pin_modes[C11] == PIN_FUNCTION);
    CHECK(pin_modes[B6] == PIN_FUNCTION); CHECK(pin_modes[A8] == PIN_FUNCTION); CHECK(pin_level(B7) == 0); CHECK(pin_modes[D2] == PIN_IN_UP);
    CHECK(pin_modes[A1] == PIN_IN_UP); CHECK(pin_modes[C0] == PIN_IN_UP); CHECK(pin_level(C7) == 1); CHECK(charge_light == 0 && low_light == 0);
}
static void t_P4(void) { bt(); CHECK(chip.exti.IMR == 0); cable(true); radio_byte(); CHECK(pin_interrupts == 0); cable(false); last_matrix_activity_trigger(); decided(); until_stop(); cable(true); go(300); awake(); int before = pin_interrupts; radio_byte(); CHECK(pin_interrupts == before + 1); awake(); }
static void t_P5_off(void) { switched_off(); armed_without_matrix(); }
static void t_P5_low(void) { low(); armed_without_matrix(); }
static void t_P6(void) { switched_off(); other_pins_stopped(); }
static void t_P8(void) { low(); other_pins_stopped(); cable(true); go(3); awake(); CHECK(pin_modes[A9] == PIN_FUNCTION); CHECK(pin_modes[A10] == PIN_FUNCTION); CHECK(pin_modes[D2] == PIN_IN_UP); }

// ---- The ways back in ----
//
// For every reason, every position of the slider and cable in or out: what wakes the chip. Each pin change is tried in a process
// of its own. The expectation is the table of what wakes the keyboard, in docs/behaviour.md.

typedef enum { NOTHING, RUNS_AND_STOPS, WAKES, RESTARTS } result_t;

static lpwr_mode_t    way_mode;
static slider_place_t way_slider;
static bool           way_cable;
static void (*way_action)(void);
static result_t way_expected;

static void one_way(void) {
    bt();
    if (way_mode == LPWR_MODE_TIMEOUT) decided();
    if (way_mode == LPWR_MODE_OFF) { slider(SLIDER_AT_OFF); go(100); }
    if (way_mode == LPWR_MODE_LOW_BATTERY) { battery_light_request_sleep(); go(1); }
    while (lpwr_get_state() != LPWR_STOP) go(1);
    if (until_stop() < 0) { printf("  didn't stop\n"); failures++; return; }
    // The slider and the cable move while it's stopped. If that wakes it, it isn't the state to look at.
    set_slider(way_slider); set_cable(way_cable);
    int before = stops;
    way_action();
    result_t result = NOTHING;
    if (restarted) {
        result = RESTARTS;
    } else if (!stopped || stops != before) {
        uint32_t zero = now_ms();
        while (!stopped && !restarted && lpwr_get_state() != LPWR_NORMAL && now_ms() - zero < 2000) go(1);
        result = restarted ? RESTARTS : stopped ? RUNS_AND_STOPS : lpwr_get_state() == LPWR_NORMAL ? WAKES : NOTHING;
    }
    if (result != way_expected) { printf("  reason %d, slider %d, cable %d: %d, not %d\n", way_mode, way_slider, way_cable, result, way_expected); failures++; }
}
static void way(void (*action)(void), result_t idle, result_t off, result_t low_battery) {
    const result_t expected[] = {idle, off, low_battery};
    way_action                = action;
    for (way_mode = LPWR_MODE_TIMEOUT; way_mode <= LPWR_MODE_LOW_BATTERY; way_mode++) {
        for (way_slider = WIRED; way_slider <= UNKNOWN; way_slider++) {
            for (int in = 0; in < 2; in++) {
                way_cable    = in;
                way_expected = expected[way_mode];
                // While it runs the slider check sees "wired", and a new connection always wakes.
                if (action == radio_byte && way_slider == WIRED && way_mode != LPWR_MODE_LOW_BATTERY) way_expected = WAKES;
                failures += in_own_process(NULL, one_way);
            }
        }
    }
}
static void plug(void) { cable(false); CHECK(stopped); cable(true); }
static void off_and_on(void) { slider(SLIDER_AT_OFF); if (stopped) slider(WIRELESS); }
static void off_and_wired(void) { slider(SLIDER_AT_OFF); if (stopped) slider(WIRED); }
static void any_key(void) { key(K_HOME, true); }
static void W_cable(void) { way(plug, WAKES, RESTARTS, WAKES); }
static void W_slider_off_and_wireless(void) { way(off_and_on, WAKES, RESTARTS, RUNS_AND_STOPS); }
static void W_slider_off_and_wired(void) { way(off_and_wired, WAKES, RESTARTS, RUNS_AND_STOPS); }
static void W_key(void) { way(any_key, WAKES, NOTHING, NOTHING); }
static void W_touch_bar(void) { way(touch_byte, WAKES, NOTHING, NOTHING); }
static void W_radio(void) { way(radio_byte, RUNS_AND_STOPS, RUNS_AND_STOPS, RUNS_AND_STOPS); }
static void W_every_key_wakes(void) {
    asleep();
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        key((place_t){row, col}, true); CHECK(!stopped); go(20); key((place_t){row, col}, false); go(20);
        while (!stopped && now_ms() < 10000000) { if (lpwr_get_state() == LPWR_NORMAL) sleep_request_idle(); go(1); }
        if (restarted) { printf("  restarted by %d, %d\n", row, col); failures++; return; }
    }
}
// After any number of stops for another reason, the cable and the slider are still heard.
static void W_after_many_radio_bytes(void) { switched_off(); for (int i = 0; i < 50; i++) { radio_byte(); CHECK(until_stop() > 0); } slider(WIRED); CHECK(restarted); }
static void W_low_battery_after_many_radio_bytes(void) { low(); for (int i = 0; i < 20; i++) { radio_byte(); CHECK(until_stop() > 0); } cable(true); go(3); awake(); }
static void W_radio_silent(void) { bt(); radio_silent = true; slider(SLIDER_AT_OFF); CHECK(until_stop() > 0); slider(WIRELESS); CHECK(restarted); }
static void W_touch_bar_silent(void) { bt(); touch_bar_silent = true; slider(SLIDER_AT_OFF); NEAR(until_stop(), 1060, 30); cable(true); CHECK(restarted); }

// ---- A finger that holds the tap key of the touch bar ----

static void finger_holds(uint16_t keycode) {
    put(K_TAP, keycode);
    for (int i = 0; i < 101; i++) { if (i % 10 == 0) touch(25); go(1); }
}
static void hold_ends(void (*at)(void), void (*change)(void), int passes) {
    at(); finger_holds(MO(1)); CHECK(layer_state == 2); change(); go(passes); CHECK(layer_state == 0); CHECK(!stopped);
    for (int i = 0; i < 300 && !stopped; i++) { if (i % 10 == 0) touch(25); go(1); }
    CHECK(layer_state == 0);
}
static void usb_with_cable(void) { usb(true); }
static void bt_with_cable(void) { bt(); cable(true); }
static void slider_to_off(void) { slider(SLIDER_AT_OFF); }
static void computer_to_sleep(void) { computer_sleeps(true); }
static void H_slider_off(void) { hold_ends(bt, slider_to_off, 1); }
static void H_slider_off_with_cable(void) { hold_ends(usb_with_cable, slider_to_off, 1); }
static void H_idle(void) { hold_ends(bt, sleep_request_idle, 1); }
static void H_dark_with_cable(void) { hold_ends(bt_with_cable, sleep_request_idle, 1); }
static void H_low_battery(void) { hold_ends(bt, battery_light_request_sleep, 1); }
static void H_computer_asleep(void) { hold_ends(usb_with_cable, computer_to_sleep, 1); }
static void H_key_goes_up_and_the_chip_stops(void) {
    bt(); finger_holds(KC_A); CHECK(strstr(all_radio, A_DOWN)); forget(); sleep_request_idle();
    CHECK(until_stop() > 0); CHECK(strstr(strstr(all_radio, A_DOWN), NO_KEYS)); STEP(STOP);
}

#define T(name) {#name, name}

int main(void) {
    static const test_t tests[] = {
        T(t_A1), T(t_A2), T(t_A3), T(t_A4), T(t_A5), T(t_A6), T(t_A7), T(t_A8), T(t_A9), T(t_A10), T(t_A11), T(t_A12), T(t_A13), T(t_A14), T(t_A15),
        T(X_idle_waits_for_released_keys_only_when_idle), T(X_all_keys_released_before_switching_off), T(X_nothing_released_when_not_connected),
        T(X_the_last_reason_counts), T(X_low_battery_before_switched_off), T(X_a_change_drops_all_requests), T(X_a_change_wakes_from_steps_1_and_2),
        T(X_sleep_asked_for_while_waking_is_ignored),
        T(t_B1), T(t_B2), T(t_B3), T(t_B4), T(t_B5), T(t_B6), T(t_B7), T(t_B8), T(t_B9), T(t_B10), T(t_B11), T(t_C1), T(t_C2), T(t_C3), T(t_C4), T(t_C5),
        T(X_a_second_key_pressed_while_waking), T(X_key_held_over_the_end_works_again), T(X_key_after_a_lost_release_works), T(X_long_press_ends_at_waking),
        T(X_many_nights), T(X_waking_is_activity), T(t_D1), T(t_D2), T(t_D2_touch), T(t_D3),
        T(t_E1), T(t_E2), T(t_E3), T(t_E4), T(t_E5), T(t_E6), T(t_E7), T(t_E8), T(t_E9), T(t_E10), T(t_E11), T(t_E12), T(X_start_with_the_slider_off_and_nobody_there),
        T(X_start_with_the_slider_off_saved_on_usb), T(X_backlight_key_in_step_2), T(X_slider_unknown_restarts_too), T(X_off_doesnt_save_the_dark_light), T(X_off_with_cable_never_becomes_idle),
        T(t_F1), T(t_F2), T(t_F3), T(t_F4), T(t_F5), T(t_F6), T(t_K1), T(t_K2), T(t_K3), T(t_K4), T(t_K5), T(t_K6),
        T(t_H1), T(t_H2), T(t_H3), T(t_H5), T(t_H6), T(t_H8), T(t_H8_cable_when_off), T(t_H9), T(t_G1_arming), T(t_G1_stopping), T(t_G2), T(t_G3),
        T(t_P1), T(t_P2), T(t_P3), T(t_P4), T(t_P5_off), T(t_P5_low), T(t_P6), T(t_P8),
        T(W_cable), T(W_slider_off_and_wireless), T(W_slider_off_and_wired), T(W_key), T(W_touch_bar), T(W_radio), T(W_every_key_wakes),
        T(W_after_many_radio_bytes), T(W_low_battery_after_many_radio_bytes), T(W_radio_silent), T(W_touch_bar_silent),
        T(H_slider_off), T(H_slider_off_with_cable), T(H_idle), T(H_dark_with_cable), T(H_low_battery), T(H_computer_asleep), T(H_key_goes_up_and_the_chip_stops),
    };
    return run_tests(tests, sizeof(tests) / sizeof(tests[0]));
}
