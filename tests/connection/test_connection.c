// SPDX-License-Identifier: GPL-2.0-or-later
// Changing and keeping the connection. A test is named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules.
#include <stdio.h>
#include "board.h"
#include "connection.h"
#include "flow2_settings.h"
#include "lights.h"
#include "sleep_fake.h"
#include "usb_device_state.h"
#include "usb_main.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"

extern host_driver_t chibios_driver;
extern bool          last_suspend_state;

// ---- Starts ----

// The slider in no known position: it doesn't change the connection back.
static void on(conn_t conn) {
    set_slider(UNKNOWN);
    set_saved(0x0B, conn, conn_is_bluetooth(conn) ? conn : 1, conn == CONN_USB ? 1 : conn);
    start();
    run(100);
}
// Connected, and the connection light's 3 s are over.
static void connected_on(conn_t conn) {
    on(conn);
    radio_connects();
    run(4000);
    forget();
}
static void lost(conn_t conn) {
    connected_on(conn);
    radio_loses();
}
static bool idle_asked_at(uint32_t ms, uint32_t zero) { return idle_asked == zero + ms; }

#define A1(keys) "rA10000" keys
#define NONE "000000000000"

// ---- Changes ----

static const char *const packets[2][CONN_COUNT] = {
    {"rA611", "rA631 rA69E", "rA632 rA69E", "rA633 rA69E", "rA634 rA69E", "rA635 rA69E", "rA630 rA6FF"},
    {"rA611", "rA631 rA652 rNAME rA651 rA69E", "rA632 rA652 rNAME rA651 rA69E", "rA633 rA652 rNAME rA651 rA69E",
     "rA634 rA652 rA910466C6F7732404C6F6672656520425434 rA651 rA69E", "rA635 rA652 rA910466C6F7732404C6F6672656520425435 rA651 rA69E",
     "rA630 rAB022000 rAC1846006C006F007700320040004C006F006600720065006500 rAD8D380100 rA652 rA651 rA6FF"},
};

static void change(conn_t from, conn_t to, bool pair) {
    set_slider(UNKNOWN);
    set_saved(0x0B, 0, 3, 3);
    start();
    connection_switch(CONN_USB, from, false);
    flow2_settings.last_bluetooth = flow2_settings.last_wireless = 3;
    flow2_settings_save();
    run(1);
    *md_getp_state()     = 2;
    *md_getp_indicator() = 2;
    lights_end_pattern();
    fake_usb.state       = from == CONN_USB ? USB_ACTIVE : USB_STOP;
    log_usb              = true;
    uint32_t before      = now_ms();
    forget();

    connection_switch(from, to, pair);
    radio_passes();

    char expected[256];
    snprintf(expected, sizeof(expected), "%s%s", from == CONN_USB && to != CONN_USB ? "u-up u-up u-stop " : from != CONN_USB && to == CONN_USB ? A1(NONE) " " A1(NONE) " u-start " : "", packets[pair][to]);
    GOT(expected);
    CHECK(connection_current() == to);
    CHECK(is_saved(0x0B, to, conn_is_bluetooth(to) ? to : 3, to == CONN_USB ? 3 : to));
    CHECK(*md_getp_state() == (to != from || pair ? 3 : 2));
    CHECK(*md_getp_indicator() == (to != from || pair ? 0 : 2));
    CHECK(host_get_driver() == (to == CONN_USB ? &chibios_driver : &radio_host_driver));
    CHECK(bus_low == (to != CONN_USB));
    CHECK(lights_waiting() == (to != CONN_USB && to != CONN_BT4 && to != CONN_BT5 && (to != from || pair)));
    CHECK(activity() == now_ms());
    CHECK(now_ms() - before == (from != CONN_USB && to == CONN_USB ? 50 : 0));
}
// The flash is written behind the packets of the choice and before the last one.
static void saved_before_the_last_packet(conn_t from, conn_t to, bool pair, const char *expected) {
    connected_on(from); log_saves = true;
    connection_switch(from, to, pair); radio_passes(); GOT(expected);
}
static void save_usb(void) { saved_before_the_last_packet(CONN_BT1, CONN_USB, false, A1(NONE) " " A1(NONE) " rA611 SAVE"); }
static void save_bt(void) { saved_before_the_last_packet(CONN_BT1, CONN_BT2, false, "rA632 SAVE rA69E"); }
static void save_bt_pair(void) { saved_before_the_last_packet(CONN_BT1, CONN_BT2, true, "rA632 rA652 rNAME rA651 SAVE rA69E"); }
static void save_24g(void) { saved_before_the_last_packet(CONN_BT1, CONN_24G, false, "rA630 SAVE rA6FF"); }
static void X_saved_before_the_last_packet(void) { CHECK(!in_own_process("  USB", save_usb)); CHECK(!in_own_process("  BT2", save_bt)); CHECK(!in_own_process("  pairing", save_bt_pair)); CHECK(!in_own_process("  2.4 GHz", save_24g)); }
// Each in a process of its own, as a change leaves things behind.
static conn_t c1_from, c1_to;
static bool   c1_pair;
static void   c1(void) { change(c1_from, c1_to, c1_pair); }
static void   t_C1(void) {
    int bad = 0, count = 0;
    for (c1_from = 0; c1_from < CONN_COUNT; c1_from++) {
        for (c1_to = 0; c1_to < CONN_COUNT; c1_to++) {
            for (int pair = 0; pair < 2; pair++, count++) {
                char name[40];
                snprintf(name, sizeof(name), "  from %u to %u%s", c1_from, c1_to, pair ? " with pairing" : "");
                c1_pair = pair;
                bad += in_own_process(name, c1);
            }
        }
    }
    CHECK(count == 98);
    CHECK(bad == 0);
}
// Our part: what the sleep part is told in each of its steps.
static void t_C2_our_part(void) {
    connected_on(CONN_BT1);
    for (int step = STEP_AWAKE; step <= STEP_WAKING; step++) {
        sleep_step  = step;
        requests    = 3;
        wake_agains = 0;
        set_clock(now_ms() + 5);
        connection_switch(connection_current(), connection_current() == CONN_BT1 ? CONN_BT2 : CONN_BT1, false);
        CHECK(requests == 0);
        CHECK(wake_agains == (step != STEP_AWAKE));
        CHECK(sleep_step == (step == STEP_AWAKE ? STEP_AWAKE : STEP_WAKING));
        CHECK(activity() == now_ms());
    }
}
static void a_held_then_to_bluetooth(void) {
    typing_nkro = true; // the default
    settle();
    down(K_A); GOT("00:04");
    set_slider(WIRELESS); run(102); GOT("rA631 rA69E");
}
static void t_C3(void) {
    a_held_then_to_bluetooth();
    down(K_S); GOT(A1("041600000000"));
    up(K_S); GOT(A1("040000000000"));
    up(K_A); GOT(A1(NONE));
}
static void t_C4(void) { a_held_then_to_bluetooth(); up(K_A); run(1000); GOT(""); }

static void X_connection_that_doesnt_exist(void) {
    connected_on(CONN_BT2);
    log_usb         = true;
    uint32_t before = activity();
    int      writes = saved_writes;
    requests        = 1;
    for (int to = CONN_COUNT; to < 256; to++) {
        connection_switch(CONN_USB, to, true);
        connection_switch(CONN_BT2, to, false);
    }
    radio_passes();
    GOT("");
    CHECK(connection_current() == CONN_BT2); CHECK(activity() == before); CHECK(saved_writes == writes); CHECK(requests == 1); CHECK(*md_getp_state() == 2);
}
static void X_from_usb_to_the_stored_connection(void) {
    // "From" is not the connection now: the route switches, but radio state and LEDs stay.
    connected_on(CONN_BT2);
    radio_leds(2);
    host_set_driver(&chibios_driver);
    fake_usb.state = USB_ACTIVE;
    log_usb        = true;
    connection_switch(CONN_USB, CONN_BT2, false);
    radio_passes();
    GOT("u-up u-up u-stop rA632 rA69E");
    CHECK(host_get_driver() == &radio_host_driver); CHECK(*md_getp_state() == 2); CHECK(*md_getp_indicator() == 2);
}
static void X_protocol_becomes_report_once(void) {
    on(CONN_USB); CHECK(protocol == -1);
    connection_switch(CONN_USB, CONN_BT1, false); CHECK(protocol == USB_PROTOCOL_REPORT);
    protocol = -1;
    connection_switch(CONN_USB, CONN_BT1, false); CHECK(protocol == -1);
}
static void X_no_all_up_while_the_computer_sleeps(void) {
    settle(); computer_sleeps(true); log_usb = true;
    connection_switch(CONN_USB, CONN_BT1, false); radio_passes();
    GOT("u-stop rA631 rA69E");
}
static void X_usb_to_usb(void) {
    settle(); log_usb = true;
    connection_switch(CONN_USB, CONN_USB, false); radio_passes();
    GOT("rA611"); CHECK(usb_stops == 0); CHECK(fake_usb.state == USB_ACTIVE);
}
static void X_unsaved_route_is_usb_until_the_step(void) {
    // A wireless connection is saved. Until the step keys still go to USB.
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1);
    start(); run(98); forget();
    tap(K_A); GOT("00:04 00:");
    run(5); CHECK(host_get_driver() == &radio_host_driver);
}
static void X_only_changed_bytes_are_saved(void) {
    connected_on(CONN_BT1);
    int writes = saved_writes;
    connection_switch(CONN_BT1, CONN_BT1, false); CHECK(saved_writes == writes);
    connection_switch(CONN_BT1, CONN_BT2, false); CHECK(saved_writes == writes + 1);
}

// ---- Connecting again ----

static void t_R1(void) {
    connected_on(CONN_BT1);
    for (conn_t conn = 0; conn < CONN_COUNT; conn++) {
        for (int step = 0; step < 4; step++) {
            for (int light = 0; light < 3; light++) { // none, waiting, pairing
                for (int is_dark = 0; is_dark < 2; is_dark++) {
                    for (int state = 0; state < 6; state++) {
                        sleep_step = STEP_AWAKE;
                        dark       = false;
                        connection_switch(CONN_USB, conn, false);
                        *md_getp_state() = 3;
                        lights_end_pattern();
                        if (light) lights_connection_chosen(CONN_BT1, light == 2);
                        sleep_step       = step;
                        dark             = is_dark;
                        *md_getp_state() = state;
                        radio_passes();
                        forget();
                        connection_pass();
                        radio_passes();
                        GOT(conn != CONN_USB && state != 2 && !light && step == STEP_AWAKE && !is_dark ? packets[0][conn] : "");
                        CHECK(conn != CONN_USB || !lights_waiting());
                    }
                }
            }
        }
    }
}
static void never_found(conn_t conn) {
    lost(conn);
    run(1);
    uint32_t zero = now_ms();
    GOT(packets[0][conn]);
    run(12000);
    GOT(""); CHECK(idle_asked_at(10000, zero));
}
static void t_R2(void) { never_found(CONN_BT1); }
static void t_R3(void) { never_found(CONN_24G); }
static void t_R4(void) { lost(CONN_BT1); run(4000); radio_connects(); run(20000); GOT("rA631 rA69E"); CHECK(idle_asked == 0); }
static void t_R5(void) {
    lost(CONN_BT1);
    run(1); GOT("rA631 rA69E");
    uint32_t zero = now_ms();
    run(2999); set_clock(now_ms() + 1); down(K_A); CHECK(now_ms() == zero + 3000); GOT(A1("040000000000"));
    run(9); set_clock(now_ms() + 1); up(K_A); CHECK(now_ms() == zero + 3010); GOT(A1(NONE));
    run(12000); GOT(""); CHECK(idle_asked_at(13500, zero));
}
static void t_R6(void) {
    lost(CONN_BT4);
    for (int i = 0; i < 20; i++) {
        run(1); GOT("rA634 rA69E"); CHECK(activity() == now_ms());
    }
    CHECK(idle_asked == 0);
}
static void t_R7(void) {
    lost(CONN_BT1);
    run(1); GOT("rA631 rA69E");
    uint32_t zero = now_ms();
    run(9);
    connection_switch(CONN_BT1, CONN_BT4, false);
    run(12000); GOT("rA634 rA69E"); CHECK(idle_asked_at(10000, zero));
}
static void X_connecting_again_makes_the_radio_the_route(void) { lost(CONN_BT1); host_set_driver(&chibios_driver); run(1); CHECK(host_get_driver() == &radio_host_driver); }
static void t_R11(void) { settle(); run(200); GOT(""); }
static void X_waiting_counts_as_activity(void) { lost(CONN_BT1); for (int i = 0; i < 9000; i++) { run(1); CHECK(activity() == now_ms()); } }
static void X_other_radio_states_dont_shorten_the_wait(void) {
    for (int state = 3; state < 6; state++) {
        lost(CONN_BT1); run(1); uint32_t zero = now_ms();
        *md_getp_state() = state;
        run(12000); CHECK(idle_asked_at(10000, zero));
        sleep_step = STEP_AWAKE;
    }
}
static void X_awake_again_and_still_nobody(void) {
    // Woken after it gave up: the same connection is chosen again after each 10 s.
    lost(CONN_BT1);
    run(1); GOT("rA631 rA69E");
    run(10000); sleep_step = STEP_AWAKE; requests = 0; run(1); GOT("rA631 rA69E");
}

// ---- Pairing ----

static void pairing_never_answered(conn_t conn) {
    connected_on(conn);
    connection_switch(conn, conn, true);
    run(1);
    uint32_t zero = now_ms(); // the first pass that writes the light
    GOT(packets[1][conn]);
    run(70000);
    GOT(""); CHECK(idle_asked_at(60000, zero));
}
static void t_P1(void) { pairing_never_answered(CONN_BT2); }
static void t_P2(void) { pairing_never_answered(CONN_24G); }
static void t_P3(void) { connected_on(CONN_BT2); connection_switch(CONN_BT2, CONN_BT2, true); run(7000); radio_connects(); run(70000); GOT(packets[1][CONN_BT2]); CHECK(idle_asked == 0); }
static void t_P4(void) {
    connected_on(CONN_BT4);
    connection_switch(CONN_BT4, CONN_BT4, true); radio_passes(); GOT(packets[1][CONN_BT4]);
    for (int i = 0; i < 20; i++) { run(1); GOT("rA634 rA69E"); }
}

// ---- Main loop ----

static int questions(void) {
    int count = 0;
    for (const char *p = all_radio; (p = strstr(p, "rA653")); p++) count++;
    return count;
}
static void t_M2(void) {
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start();
    while (now_ms() < 3100) { run(1); CHECK(questions() == (int)now_ms() / 1000); } // from 0 on the clock, not from the start
}
static void t_M3(void) {
    radio_hides_version = true;
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start();
    run(2000); CHECK(questions() == 0);
    radio_version(0x30); CHECK(questions() == 0);
    run(1); CHECK(questions() == 1);
    run(999); CHECK(questions() == 1);
    run(1); CHECK(questions() == 2);
}
static void t_M4(void) {
    settle(); run(3000); CHECK(questions() == 0);
    all_radio[0] = 0;
    set_slider(WIRELESS); run(103);
    CHECK(!strcmp(all_radio, " rA631 rA69E rA653"));
}
static void computer_sleeps_for(uint32_t ms, bool cable) { settle(); set_cable(cable); computer_sleeps(true); run(ms); }
static void t_M5(void) {
    settle(); computer_sleeps(true);
    uint32_t zero = now_ms() + 1; // the first pass that sees it
    run(10000);
    CHECK(prepared == 3); CHECK(prepared_at[0] == zero + 3000); CHECK(prepared_at[1] == zero + 6019); CHECK(prepared_at[2] == zero + 9038); // 1 later each time: the touch bar here needs 1 to answer
}
static void t_M6(void) { computer_sleeps_for(10000, false); CHECK(prepared == 0); }
static void X_awake_in_between_starts_again(void) {
    computer_sleeps_for(2900, true); computer_wakes(); run(1); computer_sleeps(true); run(2990); CHECK(prepared == 0); run(20); CHECK(prepared == 1);
}
static void X_sleeping_computer_is_nothing_on_wireless(void) { connected_on(CONN_BT1); fake_usb.state = USB_SUSPENDED; run(10000); CHECK(prepared == 0); }

// ---- Cable ----

static void X_cable_changes_nothing(void) {
    connected_on(CONN_BT1);
    set_cable(false); run(500); set_cable(true); run(500); GOT(""); CHECK(connection_current() == CONN_BT1);
    set_slider(WIRED); run(200); forget();
    set_cable(false); run(500); set_cable(true); run(500); GOT(""); CHECK(connection_current() == CONN_USB);
}

// ---- Complete keyboard, with a computer ----

static void t_W1(void) {
    typing_nkro = log_usb = computer_there = true;
    settle();
    computer_leds = 2; run(1); CHECK(pin_level(B8) == 1);
    down(K_A); GOT("00:04");
    set_slider(WIRELESS);
    uint32_t zero = now_ms();
    while (connection_current() == CONN_USB && now_ms() - zero < 200) run(1);
    CHECK(now_ms() - zero >= 51); CHECK(now_ms() - zero <= 103);
    CHECK(is_saved(0x0B, 1, 1, 1)); CHECK(bus_low); CHECK(fake_usb.state == USB_STOP); CHECK(host_get_driver() == &radio_host_driver);
    GOT("u-up u-up u-stop rA631 rA69E");
    run(1); CHECK(pin_level(B8) == 0);
    tap(K_S); up(K_A);
    GOT(A1("041600000000") " " A1("040000000000") " " A1(NONE));
}
static void on_bluetooth_with_a_held(void) {
    typing_nkro = log_usb = true;
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start(); run(100);
}
static void t_W2(void) {
    computer_there = true;
    on_bluetooth_with_a_held(); radio_connects(); run(4000); forget();
    down(K_A); GOT(A1("040000000000"));
    set_slider(WIRED); run(400);
    GOT(A1(NONE) " " A1(NONE) " u-start rA611 t800065 rA611"); CHECK(is_saved(0x0B, 0, 1, 1));
    tap(K_S); up(K_A); GOT("00:16 00:");
}
static void light_on_then_wired(void) {
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start(); run(150); CHECK(pin_level(B7) == 1);
    forget(); set_slider(WIRED);
    while (connection_current() == CONN_BT1) run(1);
    CHECK(pin_level(B7) == 1); GOT("rA611");
}
static void t_W3(void) { computer_there = true; light_on_then_wired(); run(98); CHECK(pin_level(B7) == 1); run(5); CHECK(pin_level(B7) == 0); GOT("t800065 rA611"); }
static void t_W4(void) { light_on_then_wired(); run(60000); CHECK(pin_level(B7) == 1); GOT(""); }
static void t_W5(void) {
    computer_there = true;
    on_bluetooth_with_a_held(); forget();
    down(K_A); GOT(A1("040000000000"));
    set_slider(WIRED); run(400); GOT("u-start rA611 t800065 rA611");
    up(K_A); forget(); // at most an empty report
    set_slider(WIRELESS); run(110); GOT("u-up u-up u-stop rA631 rA69E");
    tap(K_S); GOT(A1("001600000000") " " A1(NONE));
}
static void t_W6(void) {
    computer_there = last_suspend_state = true;
    fake_usb.state = USB_READY;
    start(); run(300);
    int usb = 0;
    for (const char *p = all_radio; (p = strstr(p, "rA611")); p++) usb++;
    CHECK(usb == 1); CHECK(strstr(all_radio, "rA655 rA657")); CHECK(strstr(all_radio, "rA780"));
}
static void X_wake_up_work_forgets_long_presses(void) {
    settle(); down(K_FN); down(K_SPC); run(1000); computer_sleeps(true); run(10); computer_wakes(); run(3000); GOT("t800065 rA611");
}

// ---- A finger that holds the tap key of the touch bar ----
static void X_hold_ends_before_the_change(void) {
    put(K_TAP, MO(1)); set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start(); radio_connects(); run(4000); forget();
    rest_finger(101); CHECK(layer_state == 2);
    connection_switch(CONN_BT1, CONN_BT2, false); rest_finger(1); CHECK(layer_state == 0);
    rest_finger(500); CHECK(layer_state == 0);
}
// The computer used so far gets the release, the next one nothing.
static void X_hold_is_released_on_the_old_computer(void) {
    put(K_TAP, KC_A); set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start(); radio_connects(); run(4000); forget();
    rest_finger(101); GOT(A1("040000000000"));
    connection_switch(CONN_BT1, CONN_BT2, false); rest_finger(500); GOT(A1(NONE) " rA8" "0000000000 rA632 rA69E");
}
static void X_hold_on_usb_then_bluetooth(void) {
    put(K_TAP, KC_A); settle(); run(400); rest_finger(101); GOT("00:04");
    set_slider(WIRELESS); rest_finger(110); GOT("00: mouse00 rA631 rA69E");
}

#define T(name) {#name, name}
static const test_t tests[] = {
    T(t_C1), T(t_C2_our_part), T(t_C3), T(t_C4), T(X_connection_that_doesnt_exist), T(X_from_usb_to_the_stored_connection), T(X_protocol_becomes_report_once),
    T(X_no_all_up_while_the_computer_sleeps), T(X_usb_to_usb), T(X_unsaved_route_is_usb_until_the_step), T(X_only_changed_bytes_are_saved),
    T(t_R1), T(t_R2), T(t_R3), T(t_R4), T(t_R5), T(t_R6), T(t_R7), T(t_R11), T(X_connecting_again_makes_the_radio_the_route),
    T(X_waiting_counts_as_activity), T(X_other_radio_states_dont_shorten_the_wait), T(X_awake_again_and_still_nobody),
    T(X_saved_before_the_last_packet), T(t_P1), T(t_P2), T(t_P3), T(t_P4), T(t_M2), T(t_M3), T(t_M4), T(t_M5), T(t_M6), T(X_awake_in_between_starts_again),
    T(X_sleeping_computer_is_nothing_on_wireless), T(X_cable_changes_nothing), T(t_W1), T(t_W2), T(t_W3), T(t_W4), T(t_W5), T(t_W6), T(X_wake_up_work_forgets_long_presses),
    T(X_hold_ends_before_the_change), T(X_hold_is_released_on_the_old_computer), T(X_hold_on_usb_then_bluetooth),
};

int main(void) { return run_tests(tests, ARRAY_SIZE(tests)); }
