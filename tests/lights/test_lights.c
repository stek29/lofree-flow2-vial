// SPDX-License-Identifier: GPL-2.0-or-later
// Lights. A test is named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules.
// The real backlight driver runs here, on a timer that the tests move by hand: main loop and timer have separate clocks.
#include <math.h>
#include <stdio.h>
#include "board.h"
#include "hal.h"
#include "backlight_driver_common.h"
#include "backlight_flow2.h"
#include "connection.h"
#include "flow2_settings.h"
#include "lights.h"
#include "sleep_fake.h"
#include "wireless/module.h"

extern backlight_config_t backlight_config;

// ---- The timer and the three pins ----

GPTDriver               GPTD3;
static const GPTConfig *timer_config;
static uint32_t         timer_interval; // 0: stopped
static uint32_t         ticks;

void gptStart(GPTDriver *gptp, const GPTConfig *config) { (void)gptp; timer_config = config; }
void gptStartContinuous(GPTDriver *gptp, uint32_t interval) { (void)gptp; timer_interval = interval; }
void gptStopTimer(GPTDriver *gptp) { (void)gptp; timer_interval = 0; }

static const pin_t bands[3] = {A6, A7, C8}; // from the top

static bool lit(void) {
    CHECK(pin_level(A6) == pin_level(C8)); CHECK(pin_level(A7) == pin_level(C8));
    return pin_level(C8) == 1;
}
// Ends the cycle that runs, and gives the lit steps of the next whole one.
static int cycle(void) {
    if (!timer_interval) return lit() ? 256 : 0;
    while (ticks % 256 != 255) { ticks++; timer_config->callback(&GPTD3); }
    int count = 0;
    for (int i = 0; i < 256; i++) { ticks++; timer_config->callback(&GPTD3); count += lit(); }
    return count;
}
// The same for each band.
static void band_cycle(int steps[3]) {
    for (int b = 0; b < 3; b++) steps[b] = 0;
    if (!timer_interval) { for (int b = 0; b < 3; b++) steps[b] = pin_level(bands[b]) == 1 ? 256 : 0; return; }
    while (ticks % 256 != 255) { ticks++; timer_config->callback(&GPTD3); }
    for (int i = 0; i < 256; i++) { ticks++; timer_config->callback(&GPTD3); for (int b = 0; b < 3; b++) steps[b] += pin_level(bands[b]) == 1; }
}

// ---- The rule of the breathing curve ----

static int steady_steps(uint32_t value) { // the public formula
    uint32_t y;
    if (value <= 5243) {
        y = value / 9;
    } else {
        y = ((value + 10486) << 8) / (10486 + 0xFFFF);
        y = y * y * y >> 8;
        if (y > 0xFFFF) y = 0xFFFF;
    }
    return y > 256 ? y / 256 : 0;
}
static int curve(int n) { return (int)(pow(sin(n / 128.0 * acos(-1)), 4) * 255); } // as QMK's file says its table is made
static int breath_steps(int level, int cycle_number) { return steady_steps(curve(cycle_number % 1536 / 12) * level * 64); } // the first cycle is number 1

static const int full[] = {0, 11, 46, 122, 253};
// Each band is 24 of the 128 steps of a breath later than the one above it.
static int wave_steps(int level, int cycle_number, int band) { return steady_steps(curve((cycle_number % 1536 / 12 + 128 - 24 * band) % 128) * level * 64); }

// ---- Starts ----

static void with_light(uint8_t flags, uint8_t byte) { set_saved(flags, 0, 1, 1); saved_backlight = byte; settle(); }
static void steady(int level) { with_light(0x0B, level << 3 | 7); }
static void breathing_at(int level) { with_light(0x0D, level << 3 | 7); }
static void wave_at(int level) { with_light(0x0F, level << 3 | 5); }
static void skip(int cycles) { while (cycles--) cycle(); }

// ---- Backlight ----

static void t_B1(void) {
    const int levels[] = {0, 1, 2, 3, 4, 5, 255};
    steady(3);
    for (int i = 0; i < 7; i++) {
        backlight_set(levels[i]);
        CHECK(cycle() == full[i < 5 ? i : 4]);
    }
}
static void t_B2(void) { steady(3); CHECK(timer_config->frequency == 1000000); CHECK(timer_interval == 15); CHECK(timer_config->cr2 == 0); CHECK(timer_config->dier == 0); }
static void t_B3(void) { for (int level = 0; level <= 4; level++) CHECK(steady_steps(16383 * level) == full[level]); }
static void b4(int level) { breathing_at(level); for (int i = 1; i <= 1560; i++) CHECK(cycle() == breath_steps(level, i)); }
static void b4_1(void) { b4(1); }
static void b4_2(void) { b4(2); }
static void b4_3(void) { b4(3); }
static void b4_4(void) { b4(4); }
static void t_B4(void) { CHECK(!in_own_process("  level 1", b4_1)); CHECK(!in_own_process("  level 2", b4_2)); CHECK(!in_own_process("  level 3", b4_3)); CHECK(!in_own_process("  level 4", b4_4)); }
static void t_B5(void) {
    const int at[][2] = {{0, 0}, {24, 2}, {32, 6}, {48, 55}, {63, 120}, {64, 122}, {95, 7}, {127, 0}};
    int       next    = 0;
    breathing_at(3);
    for (int i = 1; i < 1536; i++) {
        int steps = cycle();
        if (next < 8 && i / 12 == at[next][0]) { CHECK(steps == at[next][1]); next++; }
    }
    CHECK(next == 8);
}
static void t_B6(void) {
    put(K_X1, LF_BLNX); steady(3); CHECK(cycle() == 122);
    tap(K_X1);
    for (int i = 1; i < 252; i++) CHECK(cycle() == 0); // QMK's curve stays dark until its value 21
    CHECK(cycle() == 1);
    int before = 1;
    for (int i = 253; i < 768; i++) { int steps = cycle(); CHECK(steps >= before); before = steps; }
    CHECK(before == 120);
}
static void t_B7(void) { put(K_X1, LF_BLPV); breathing_at(3); skip(300); CHECK(cycle() < 122); tap(K_X1); CHECK(cycle() == 122); CHECK(cycle() == 122); }
static void t_B8(void) { put(K_X1, BL_DOWN); breathing_at(3); skip(760); CHECK(cycle() == 120); tap(K_X1); CHECK(cycle() == 45); CHECK(cycle() == breath_steps(2, 763)); CHECK(saved_backlight == 0x17); }
static void t_B9(void) {
    breathing_at(3); skip(300); int steps = cycle();
    backlight_config.breathing = false; // what QMK does for 7806, saved
    eeconfig_update_backlight(&backlight_config);
    breathing_disable();
    CHECK(steps > 0 && steps < 122); skip(100); CHECK(cycle() == steps);
    put(K_X1, BL_DOWN); tap(K_X1); CHECK(cycle() == 46); // until the level changes: steady, as QMK's switch is off now
}
static void b10(uint8_t flags, uint8_t byte, int expected) {
    set_saved(flags, 0, 1, 1); saved_backlight = byte;
    start(); run(99); CHECK(cycle() == 0);
    run(1); CHECK(cycle() == expected);
}
static void b10_1(void) { b10(0x0B, 0x1F, 122); }
static void b10_2(void) { b10(0x0B, 0x1D, 122); }
static void b10_3(void) { b10(0x0B, 0x17, 46); }
static void b10_4(void) { b10(0x09, 0x1E, 0); }
static void t_B10(void) { CHECK(!in_own_process("  1F", b10_1)); CHECK(!in_own_process("  1D", b10_2)); CHECK(!in_own_process("  17", b10_3)); CHECK(!in_own_process("  off", b10_4)); }

static void X_level_0_and_back_while_breathing(void) {
    put(K_X1, BL_DOWN); put(K_X2, BL_UP); breathing_at(1); skip(400);
    tap(K_X1); CHECK(cycle() == 0); CHECK(timer_interval == 0); CHECK(!lit());
    tap(K_X2); CHECK(cycle() == breath_steps(1, 401));
}
static void X_off_at_once_and_breathing_from_the_start_again(void) {
    put(K_X1, LF_BLNX); breathing_at(3); skip(700);
    tap(K_X1); tap(K_X1); CHECK(!lit()); CHECK(timer_interval == 0); // over the wave
    tap(K_X1); CHECK(cycle() == 122);
    tap(K_X1); CHECK(cycle() == breath_steps(3, 1));
}
static void X_light_stays_dark_before_the_step(void) {
    put(K_X1, BL_UP); start(); run(50);
    tap(K_X1); CHECK(cycle() == 0); CHECK(saved_backlight == 0x27);
    computer_wakes(); CHECK(cycle() == 0);
    run(60); CHECK(cycle() == 253);
}
static void t_W2_our_part(void) {
    breathing_at(3); CHECK(cycle() == 0);
    for (int i = 2, before = 0; i < 208; i++) { int steps = cycle(); CHECK(steps >= before); before = steps; }
}

// ---- Without use, on USB ----

#define MINUTE 60000
#define MINUTE_MS MINUTE
static void choose(int n) { via_set_layout_options_kb((uint32_t)n << 5); }

static void t_I1(void) { // steady, the wave with the top band at its brightest, off, and back with a key
    steady(3); tap(K_A); run(MINUTE - 1); CHECK(cycle() == 122); CHECK(!is_breathing());
    run(1); CHECK(is_breathing()); CHECK(backlight_is_wave());
    for (int i = 769; i < 1536 + 769; i++) { int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(3, i, b)); }
    run(4 * MINUTE - 1); CHECK(is_breathing()); run(1); CHECK(cycle() == 0); CHECK(timer_interval == 0);
    run(10 * MINUTE); CHECK(cycle() == 0);
    forget(); tap(K_A); CHECK(cycle() == 122); CHECK(!is_breathing()); CHECK(!backlight_is_wave()); GOT("00:04 00:"); CHECK(saved_backlight == 0x1F);
}
static void t_I2(void) { steady(3); tap(K_A); run(2 * MINUTE); CHECK(is_breathing()); touch(25); run(5); CHECK(cycle() == 122); } // the touch bar
static void t_I3(void) { // breathing chosen by hand goes on and then goes off. It comes back bright
    breathing_at(3); tap(K_A); run(2 * MINUTE); CHECK(cycle() == breath_steps(3, 1));
    CHECK(!backlight_is_wave()); run(3 * MINUTE); CHECK(cycle() == 0); tap(K_A); CHECK(cycle() == breath_steps(3, 769));
}
static void t_I4(void) { with_light(0x09, 0x1E); tap(K_A); run(2 * MINUTE); CHECK(!is_breathing()); CHECK(cycle() == 0); run(4 * MINUTE); tap(K_A); CHECK(cycle() == 0); } // mode off
static void t_I5(void) { steady(3); down(K_A); run(6 * MINUTE); CHECK(cycle() == 122); up(K_A); run(MINUTE - 1); CHECK(!is_breathing()); run(2); CHECK(is_breathing()); } // a held key
static void t_I6(void) { steady(3); choose(3); tap(K_A); run(20 * MINUTE); CHECK(cycle() == 122); choose(0); run(1); CHECK(cycle() == 0); choose(3); run(1); CHECK(cycle() == 122); }
static void t_I7(void) {
    steady(3); choose(1); tap(K_A); run(5 * MINUTE - 1); CHECK(!is_breathing()); run(1); CHECK(is_breathing()); run(10 * MINUTE); CHECK(cycle() == 0);
    choose(2); tap(K_A); run(5 * MINUTE - 1); CHECK(cycle() == 122); run(1); CHECK(cycle() == 0);
}
static void t_I8(void) { // wireless has its sleep
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); settle(); radio_connects(); run(6 * MINUTE); CHECK(cycle() == 122); CHECK(!is_breathing());
}
static void t_I9(void) { // the computer sleeps meanwhile. Waking it up counts as use
    steady(3); tap(K_A); run(6 * MINUTE); computer_sleeps(true); run(4000); computer_wakes(); run(1); CHECK(cycle() == 122);
    run(MINUTE); CHECK(is_breathing());
}
static void t_I10(void) { // the battery lights don't care
    steady(3); run(3000); CHECK(charge_light == 255); run(6 * MINUTE); CHECK(cycle() == 0); CHECK(charge_light == 255);
    gpio_write_pin_low(D2); int low = 255, high = 0;
    for (int i = 0; i < 6000; i++) { run(1); if (i > 100) { low = MIN(low, charge_light); high = MAX(high, charge_light); } }
    CHECK(low < 5 && high > 250); CHECK(cycle() == 0);
}
static void t_I11(void) { // light keys while it is dark
    put(K_X1, BL_DOWN); put(K_X2, LF_BLNX); steady(3); tap(K_A); run(6 * MINUTE); tap(K_X1); CHECK(cycle() == 46);
    run(6 * MINUTE); tap(K_X2); CHECK(cycle() == breath_steps(2, 1));
}
static void X_idle_while_dark_by_the_sleep_part(void) { steady(3); tap(K_A); run(2 * MINUTE); dark = true; lights_dark(); run(5 * MINUTE); CHECK(cycle() == 0); dark = false; lights_on(); run(1); CHECK(cycle() == 122); }

// ---- Off and on again ----

#define CAPS (pin_level(B8) == 1)

static void t_D1(void) {
    computer_leds = 2; steady(3);
    computer_sleeps(true); run(1); // the first pass that sees it
    run(2999); CHECK(cycle() == 122); CHECK(CAPS);
    run(2); CHECK(cycle() == 0); CHECK(!CAPS); CHECK(pin_level(B7) == -1);
}
static void t_D2(void) { t_D1(); computer_wakes(); run(1); CHECK(cycle() == 122); CHECK(CAPS); CHECK(pin_level(B7) == 0); CHECK(saved_backlight == 0x1F); }
// Our part: what we do when the sleep part says dark, and at the end of it.
static void t_D3_our_part(void) {
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); start(); run(100); radio_connects(); radio_leds(2); run(4000);
    CHECK(cycle() == 122); CHECK(CAPS);
    dark = true; lights_dark(); run(1); CHECK(cycle() == 0); CHECK(!CAPS);
}
static void t_D4_our_part(void) { t_D3_our_part(); run(1000); dark = false; lights_on(); CHECK(cycle() == 122); CHECK(CAPS); }
static void t_D7(void) {
    breathing_at(3); skip(400);
    computer_sleeps(true); run(3001); CHECK(cycle() == 0);
    computer_wakes(); CHECK(cycle() == 7); CHECK(breath_steps(3, 401) == 7);
}
static void X_wake_up_with_the_slider_on_off(void) { steady(3); set_slider(SLIDER_AT_OFF); computer_wakes(); CHECK(cycle() == 0); }
static void X_wake_up_with_the_light_switched_off(void) { with_light(0x09, 0x1E); computer_wakes(); CHECK(cycle() == 0); }
static void X_backlight_key_while_the_computer_sleeps(void) {
    // The computer doesn't let itself be woken. The level in use is 0, but the step starts from the saved level 3.
    put(K_X1, BL_UP); steady(3); computer_sleeps(false); run(3010); CHECK(cycle() == 0);
    tap(K_X1); CHECK(saved_backlight == 0x27);
}

// ---- Caps Lock ----

static void t_K1(void) { steady(3); for (int leds = 0; leds < 256; leds++) { computer_leds = leds; run(1); CHECK(CAPS == !!(leds & 2)); } }
static void t_K2(void) {
    set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); settle(); radio_leds(2);
    for (int state = 0; state < 6; state++) { *md_getp_state() = state; *md_getp_indicator() = 2; run(1); CHECK(CAPS == (state == 2)); }
}
static void on_bluetooth_with_caps(void) { set_slider(WIRELESS); set_saved(0x0B, 1, 1, 1); settle(); radio_connects(); radio_leds(2); run(1); CHECK(CAPS); }
static void t_K3(void) { on_bluetooth_with_caps(); dark = true; run(1); CHECK(!CAPS); radio_leds(3); run(1); CHECK(!CAPS); }
static void t_K4(void) { on_bluetooth_with_caps(); dark = true; run(1); dark = false; run(100); CHECK(!CAPS); }
static void X_caps_out_with_another_connection(void) { on_bluetooth_with_caps(); connection_switch(CONN_BT1, CONN_BT2, false); run(1); CHECK(!CAPS); radio_connects(); run(1); CHECK(!CAPS); radio_leds(2); run(1); CHECK(CAPS); }
static void X_caps_shows_the_old_value_after_going_to_usb(void) {
    computer_leds = 2; on_bluetooth_with_caps(); radio_leds(0); run(1); CHECK(!CAPS);
    set_slider(WIRED); run(110); CHECK(CAPS);
}

// ---- Connection light ----

static char     seen[2048];
static bool     was_on;
static uint32_t zero;

static void watch_from_here(void) { seen[0] = 0; zero = now_ms() + 1; } // the next pass is 0
static void look(int pin_now) {
    if ((pin_now == 1) == was_on) return;
    was_on = !was_on;
    snprintf(seen + strlen(seen), 16, "%s%u", seen[0] ? (was_on ? " on" : " off") : (was_on ? "on" : "off"), now_ms() - zero);
}
static void watch(uint32_t ms) { while (ms--) { run(1); look(pin_level(B7)); } }
static void light_did(const char *expected, int line) {
    if (strcmp(seen, expected)) { printf("  FAIL line %d\n    expected: %s\n    got:      %s\n", line, expected, seen); failures++; }
}
#define SEEN(expected) light_did(expected, __LINE__)
// "on0 off251 on501 ..." for this many blinks, then what follows.
static const char *blinks(int count, int half, const char *rest) {
    static char text[2048];
    text[0] = 0;
    for (int i = 0; i < count; i++) snprintf(text + strlen(text), 32, "%son%d off%d", i ? " " : "", i ? 2 * half * i + 1 : 0, 2 * half * i + half + 1);
    return strcat(text, rest);
}
static void connected_on(conn_t conn) {
    set_slider(UNKNOWN); // which leaves the connection alone
    set_saved(0x0B, conn, conn_is_bluetooth(conn) ? conn : 1, conn);
    start(); run(100); radio_connects(); run(4000);
    CHECK(pin_level(B7) == 0);
    watch_from_here();
}
static void lost(conn_t conn) { connected_on(conn); radio_loses(); }
static void never_found(conn_t conn) { lost(conn); watch(30000); SEEN(blinks(20, 250, "")); CHECK(idle_asked == zero + 10000); CHECK(!lights_waiting()); }
static void t_N1(void) { never_found(CONN_BT1); }
static void t_N2(void) { never_found(CONN_BT2); }
static void t_N3(void) { never_found(CONN_BT3); }
static void t_N4(void) { never_found(CONN_24G); }
static void n5(conn_t conn) { lost(conn); watch(2000); SEEN(""); }
static void n5_bt4(void) { n5(CONN_BT4); }
static void n5_bt5(void) { n5(CONN_BT5); }
static void t_N5(void) { CHECK(!in_own_process("  BT4", n5_bt4)); CHECK(!in_own_process("  BT5", n5_bt5)); }
// The change comes in the same ms as the pass after it, as from a key.
static void change(conn_t from, conn_t to, bool pair) { set_clock(now_ms() + 1); connection_switch(from, to, pair); set_clock(now_ms() - 1); }
static void pairing(conn_t conn) { connected_on(conn); change(conn, conn, true); watch(70000); SEEN(blinks(60, 500, "")); CHECK(idle_asked == zero + 60000); }
static void t_N6(void) { pairing(CONN_BT2); }
static void t_N7(void) { pairing(CONN_24G); }
static void t_N8(void) { lost(CONN_BT1); watch(100); radio_connects(); watch(10000); SEEN("on0 off251 on501 off3501"); CHECK(idle_asked == 0); }
static void t_N9(void) { lost(CONN_BT1); watch(4100); radio_connects(); watch(10000); SEEN(blinks(9, 250, " on4501 off7501")); }
static void t_N10(void) { connected_on(CONN_BT2); change(CONN_BT2, CONN_BT2, true); watch(2300); radio_connects(); watch(10000); SEEN(blinks(3, 500, " on3001 off6001")); }
static void t_N11(void) { lost(CONN_BT1); watch(100); radio_connects(); watch(1400); CHECK(was_on); CHECK(!lights_waiting()); watch_from_here(); radio_loses(); watch(800); SEEN("off251 on501 off751"); }
static void waiting_until_400(void) { lost(CONN_BT1); watch(400); CHECK(!was_on); watch_from_here(); }
static void t_N12(void) { waiting_until_400(); change(CONN_BT1, CONN_BT2, false); watch(1100); SEEN("on0 off251 on501 off751 on1001"); }
static void t_N13(void) { waiting_until_400(); change(CONN_BT1, CONN_BT4, false); watch(1000); SEEN("on101 off351 on601 off851"); }
static void t_N14(void) { waiting_until_400(); radio_connects_to = 0x34; change(CONN_BT1, CONN_BT4, false); watch(9000); SEEN("on101 off3101"); }
static void n15(uint32_t ms, bool on) { lost(CONN_BT1); watch(ms); CHECK(was_on == on); watch_from_here(); connection_switch(CONN_BT1, CONN_USB, false); watch(5000); SEEN(""); }
static void n15_on(void) { n15(100, true); }
static void n15_off(void) { n15(400, false); }
static void t_N15(void) { CHECK(!in_own_process("  on", n15_on)); CHECK(!in_own_process("  off", n15_off)); }
static void t_N16(void) { connected_on(CONN_BT1); change(CONN_BT1, CONN_BT1, false); watch(5000); SEEN(""); }
static void t_N17(void) {
    lost(CONN_BT1); watch(100); CHECK(was_on); watch_from_here();
    int writes = high_writes[B7];
    dark = true; watch(1000); SEEN("off0"); CHECK(high_writes[B7] == writes); // not even for a moment
    dark = false; watch(500); SEEN("off0 on1000 off1151 on1401"); // the time ran on unseen
}
static void t_N18(void) {
    lost(CONN_BT1);
    for (int i = 0; i < 40; i++) { watch(1); set_clock(now_ms() + 29); }
    SEEN("on0 off300 on570 off840 on1110");
}
// The choice comes 20 ms before the first pass that writes the light. All times count from that pass.
static void late_first_pass(bool pair) {
    connected_on(CONN_BT1); connection_switch(CONN_BT1, CONN_BT2, pair); set_clock(now_ms() + 20); watch_from_here(); watch(70000);
    SEEN(pair ? blinks(60, 500, "") : blinks(20, 250, "")); CHECK(idle_asked == zero + (pair ? 60000 : 10000));
}
static void X_waiting_counts_from_the_first_pass(void) { late_first_pass(false); }
static void X_pairing_counts_from_the_first_pass(void) { late_first_pass(true); }
static void X_key_starts_the_time_again_but_not_the_blinking(void) {
    lost(CONN_BT1); watch(5100);
    lights_key_event();
    watch(20000); SEEN(blinks(31, 250, "")); CHECK(idle_asked == zero + 15500); // 15099, at the next check
}
static void X_key_while_connected_light_is_on(void) { lost(CONN_BT1); watch(100); radio_connects(); watch(900); lights_key_event(); CHECK(!lights_waiting()); watch(5000); SEEN("on0 off251 on501 off3501"); }
static void X_clock_over_the_end(void) {
    set_clock(UINT32_MAX - 4600); lost(CONN_BT1); CHECK(now_ms() > UINT32_MAX - 600);
    watch(12000); SEEN(blinks(20, 250, ""));
}

// ---- Erasing ----

static char low[256]; // A8 from 3000 on. Before that the battery light does what it always does.
static void erase_held_at(uint32_t ms_per_pass) {
    put(K_X1, EE_CLR); run(0);
    set_clock(now_ms() - 1); // pressed at 0
    down(K_X1);
    seen[0] = 0; zero = now_ms();
    int shown = -1;
    uint32_t skipped = ms_per_pass > 1 ? ms_per_pass - 2 : 0; // with 30: passes at 29, 59, ... 3029
    while (now_ms() - zero < 6000 && !restarted) {
        set_clock(now_ms() + skipped);
        skipped = ms_per_pass - 1;
        run(1);
        look(pin_level(C8));
        if (now_ms() - zero < 3000) continue;
        CHECK(timer_interval == 0); // nothing but the flashing moves the pins
        CHECK(charge_light == 0);
        if (low_light != shown) { shown = low_light; snprintf(low + strlen(low), sizeof(low) - strlen(low), " %u:%d", now_ms() - zero, shown); }
    }
}
static void erase_held(void) { erase_held_at(1); }
static void t_E1(void) { steady(3); erase_held(); SEEN("on3000 off3501 on4001 off4501 on5001"); }
static void at_10_percent(void) { steady(3); radio_passes(); *md_getp_bat() = 10; set_cable(false); run(3000); }
static void t_E2(void) { at_10_percent(); erase_held(); CHECK(!strcmp(low, " 3000:95 3501:0 4001:95 4501:0 5001:95")); }
static void t_E3(void) { at_10_percent(); erase_held(); CHECK(charge_light == 0); }
static void X_charging_light_off_while_charging(void) { steady(3); gpio_write_pin_low(D2); run(3000); CHECK(charge_light > 0); erase_held(); }
static void t_E4(void) { steady(3); erase_held(); CHECK(restarted); CHECK(now_ms() - zero == 5500); }
static void X_erasing_with_a_slow_loop(void) { steady(3); erase_held_at(30); SEEN("on3029 off3569 on4079 off4589 on5099"); CHECK(restarted); CHECK(now_ms() - zero == 5579); }
static void X_erasing_ends_breathing(void) { breathing_at(3); skip(700); erase_held(); SEEN("on3000 off3501 on4001 off4501 on5001"); CHECK(!is_breathing()); }

// ---- Wave ----

static void band_skip(int cycles) { int s[3]; while (cycles--) band_cycle(s); }

static void w1(int level) {
    wave_at(level);
    for (int i = 1; i <= 1560; i++) { int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(level, i, b)); }
}
static void w1_1(void) { w1(1); }
static void w1_4(void) { w1(4); }
static void t_V1(void) { CHECK(!in_own_process("  level 1", w1_1)); CHECK(!in_own_process("  level 4", w1_4)); }
static void t_V2(void) { // the top band is brightest first, then the middle one, then the bottom one
    wave_at(3); int peak[3] = {0}, when[3] = {0};
    for (int i = 1; i <= 1536; i++) { int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) if (s[b] > peak[b]) { peak[b] = s[b]; when[b] = i; } }
    CHECK(peak[0] == 122 && peak[1] == 122 && peak[2] == 122); CHECK(when[0] == 768 && when[1] == 768 + 288 && when[2] == 768 + 576);
}
static void t_V3(void) { // keys: breathing, wave from the start, off, steady
    put(K_X1, LF_BLNX); breathing_at(3); band_skip(400);
    tap(K_X1); int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(3, 1, b));
    band_skip(300); tap(K_X1); CHECK(cycle() == 0); CHECK(timer_interval == 0);
    tap(K_X1); CHECK(cycle() == 122);
}
static void t_V4(void) { put(K_X1, LF_BLPV); wave_at(3); band_skip(500); tap(K_X1); CHECK(cycle() == breath_steps(3, 1)); } // back to breathing: all bands together
static void t_V5(void) { put(K_X1, BL_DOWN); wave_at(3); band_skip(500); tap(K_X1); int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(2, 502, b)); }
static void t_V6(void) { // without use the wave goes on, then off. It comes back with the top band at its brightest
    wave_at(3); tap(K_A); run(2 * MINUTE_MS); int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(3, 1, b));
    run(3 * MINUTE_MS); CHECK(cycle() == 0); tap(K_A); band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(3, 769, b));
}
static void t_V7(void) { wave_at(3); band_skip(300); computer_sleeps(true); run(3001); CHECK(cycle() == 0); computer_wakes(); int s[3]; band_cycle(s); for (int b = 0; b < 3; b++) CHECK(s[b] == wave_steps(3, 301, b)); }
static void t_V8(void) { wave_at(3); put(K_X1, EE_CLR); erase_held(); CHECK(!is_breathing()); CHECK(!backlight_is_wave()); }

#define T(name) {#name, name}
static const test_t tests[] = {
    T(t_B1), T(t_B2), T(t_B3), T(t_B4), T(t_B5), T(t_B6), T(t_B7), T(t_B8), T(t_B9), T(t_B10),
    T(X_level_0_and_back_while_breathing), T(X_off_at_once_and_breathing_from_the_start_again), T(X_light_stays_dark_before_the_step), T(t_W2_our_part),
    T(t_V1), T(t_V2), T(t_V3), T(t_V4), T(t_V5), T(t_V6), T(t_V7), T(t_V8),
    T(t_I1), T(t_I2), T(t_I3), T(t_I4), T(t_I5), T(t_I6), T(t_I7), T(t_I8), T(t_I9), T(t_I10), T(t_I11), T(X_idle_while_dark_by_the_sleep_part),
    T(t_D1), T(t_D2), T(t_D3_our_part), T(t_D4_our_part), T(t_D7),
    T(X_wake_up_with_the_slider_on_off), T(X_wake_up_with_the_light_switched_off), T(X_backlight_key_while_the_computer_sleeps),
    T(t_K1), T(t_K2), T(t_K3), T(t_K4), T(X_caps_out_with_another_connection), T(X_caps_shows_the_old_value_after_going_to_usb),
    T(t_N1), T(t_N2), T(t_N3), T(t_N4), T(t_N5), T(t_N6), T(t_N7), T(t_N8), T(t_N9), T(t_N10), T(t_N11), T(t_N12), T(t_N13), T(t_N14), T(t_N15),
    T(t_N16), T(t_N17), T(t_N18), T(X_waiting_counts_from_the_first_pass), T(X_pairing_counts_from_the_first_pass), T(X_key_starts_the_time_again_but_not_the_blinking), T(X_key_while_connected_light_is_on), T(X_clock_over_the_end),
    T(t_E1), T(t_E2), T(t_E3), T(X_charging_light_off_while_charging), T(t_E4), T(X_erasing_with_a_slow_loop), T(X_erasing_ends_breathing),
};

int main(void) { return run_tests(tests, ARRAY_SIZE(tests)); }
