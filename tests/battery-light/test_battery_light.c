// SPDX-License-Identifier: GPL-2.0-or-later
#include <stdio.h>
#include <string.h>
#include "fake.h"
#include "battery_light.h"
#include "battery_light_hw.h"

bool fake_pins_configured(void);

static int failures, tests;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define RUN(t) do { tests++; printf("%s\n", #t); t(); } while (0)

// ---- scenario helpers ----
// The main loop takes 1 ms; the first pass is at time 0.
static void run_to(uint32_t t) {
    while (now_ms < t) {
        now_ms++;
        battery_light_task();
    }
}
static void begin(bool cable, bool charging, uint8_t lvl) {
    fake_reset();
    pin_cable         = cable;
    pin_charging_high = !charging;
    level             = lvl;
    battery_light_init();
    battery_light_task();
}
static void cable_in(bool charging) { pin_cable = true; pin_charging_high = !charging; }
static void cable_out(void) { pin_cable = false; pin_charging_high = true; }

// Value on a light at time t (0 before any write).
static int val(int ch, uint32_t t) {
    int v = 0;
    for (int i = 0; i < nwrites && i < MAX_LOG; i++) {
        if (writes[i].ch == ch && writes[i].t <= t) v = writes[i].v;
    }
    return v;
}
static int writes_on(int ch) {
    int n = 0;
    for (int i = 0; i < nwrites && i < MAX_LOG; i++) n += writes[i].ch == ch;
    return n;
}
// Runs until a write of v on ch happens after the current time. Returns its time, 0 if none within 60 s.
static uint32_t run_until_write(int ch, int v) {
    int      seen = nwrites;
    uint32_t end  = now_ms + 60000;
    while (now_ms < end) {
        run_to(now_ms + 1);
        for (int i = seen; i < nwrites; i++) {
            if (writes[i].ch == ch && writes[i].v == v) return writes[i].t;
        }
        seen = nwrites;
    }
    return 0;
}
static int msg_count(uint8_t kind) {
    int n = 0;
    for (int i = 0; i < nmsgs; i++) n += msgs[i].b[1] == kind;
    return n;
}
static bool msg_ok(int i, uint32_t t, uint8_t kind) {
    return i < nmsgs && msgs[i].t == t && msgs[i].b[0] == 0xA6 && msgs[i].b[1] == kind &&
           msgs[i].b[2] == (uint8_t)(0xA6 + kind);
}

// Reference values written independently of the code under test.
static int charge_value(int k) { // k-th check of a charging fade, from 0
    int p = 5 * (k % 102 + 1);
    return p <= 255 ? p - 1 : 510 - p;
}
static int low_value(int k) { // k-th check of a low battery fade, from 0
    int m = k % 149;
    if (m < 75) return 2 * m + 1;
    if (m < 148) return 147 - 2 * (m - 75);
    return 0;
}
// The light shows value(k) from check time first + 25k, written 1 ms later.
static bool fade_matches(int ch, uint32_t first_check, int from, int to, int (*f)(int)) {
    for (int k = from; k < to; k++) {
        if (val(ch, first_check + 25 * k + 1) != f(k)) return false;
        if (val(ch, first_check + 25 * k + 25) != f(k)) return false;
    }
    return true;
}

// ---- 1 to 5: cable in ----
static void t_1(void) {
    begin(true, true, 100);
    run_to(1000);
    CHECK(nwrites == 0);
    run_to(1001);
    CHECK(val(CH_CHARGE, 1001) == 4);
    run_to(1026);
    CHECK(val(CH_CHARGE, 1026) == 9);
    run_to(1000 + 25 * 205 + 2);
    CHECK(fade_matches(CH_CHARGE, 1000, 0, 205, charge_value));
    CHECK(charge_value(50) == 254 && charge_value(51) == 250 && charge_value(100) == 5 &&
          charge_value(101) == 0 && charge_value(102) == 4);
    CHECK(writes_on(CH_LOW) == 0);
    CHECK(nmsgs == 1 && msg_ok(0, 1000, 0x64));
}
static void t_2(void) {
    begin(true, true, 100);
    run_to(3010);
    pin_charging_high = true; // seen at the check at 3025
    run_to(5024);
    CHECK(val(CH_CHARGE, 5024) != 255);
    CHECK(val(CH_CHARGE, 5024) == charge_value((5000 - 1000) / 25));
    CHECK(msg_count(0x66) == 0);
    run_to(5026);
    CHECK(val(CH_CHARGE, 5026) == 255);
    CHECK(nmsgs == 2 && msg_ok(1, 5025, 0x66));
    // Checks 300 ms apart: a cable pulled right after one shows at the next.
    cable_out();
    run_to(5030);
    CHECK(val(CH_CHARGE, 5030) == 255);
    run_to(5325);
    CHECK(val(CH_CHARGE, 5325) == 255);
    run_to(5326);
    CHECK(val(CH_CHARGE, 5326) == 0); // check at 5025 + 300, the write follows
}
static void t_3(void) {
    begin(true, false, 100);
    run_to(3001);
    CHECK(val(CH_CHARGE, 3001) == 255);
    cable_out();
    uint32_t c = 3000; // steady checks every 300 ms
    run_to(c + 301);
    CHECK(val(CH_CHARGE, c + 301) == 0);
    CHECK(msg_count(0x65) == 1 && msg_ok(1, c + 300, 0x65));
    // still 300 ms between checks while dark
    level = 20;
    run_to(c + 305);
    CHECK(val(CH_LOW, c + 305) == 0);
    run_to(c + 601);
    CHECK(val(CH_LOW, c + 601) == 1);
    CHECK(val(CH_LOW, c + 600) == 0);
    run_to(c + 700);
    CHECK(msg_count(0x65) == 1);
}
static void t_4(void) {
    begin(true, false, 100);
    run_to(3000);
    CHECK(val(CH_CHARGE, 3000) == 0 && writes_on(CH_CHARGE) == 0);
    CHECK(nmsgs == 1 && msg_ok(0, 3000, 0x66));
    run_to(3001);
    CHECK(val(CH_CHARGE, 3001) == 255);
    CHECK(writes_on(CH_LOW) == 0);
}
static void t_5(void) {
    begin(true, true, 100);
    run_to(6010);
    pin_charging_high = true; // seen at 6025
    run_to(7510);
    pin_charging_high = false; // seen at 7525
    run_to(7610);
    pin_charging_high = true; // seen at 7625
    run_to(8100);
    CHECK(val(CH_CHARGE, 8100) != 255);
    run_to(9600);
    CHECK(val(CH_CHARGE, 9600) != 255);
    run_to(9626);
    CHECK(val(CH_CHARGE, 9626) == 255);
    CHECK(msg_count(0x66) == 1 && msgs[nmsgs - 1].t == 9625);
}

// ---- 6 to 13: cable out ----
static void six(uint8_t lvl) {
    begin(false, false, lvl);
    run_to(2000);
    CHECK(nwrites == 0);
    CHECK(nmsgs == 1 && msg_ok(0, 1000, 0x65));
    level = 20; // checks are 1000 ms apart: seen at 3000
    run_to(3000);
    CHECK(nwrites == 0);
    run_to(3001);
    CHECK(val(CH_LOW, 3001) == 1);
}
static void t_6(void) { six(100); six(21); six(255); }

static void seven(uint8_t lvl) {
    begin(false, false, lvl);
    run_to(1000 + 25 * 300 + 2);
    CHECK(fade_matches(CH_LOW, 1000, 0, 300, low_value));
    CHECK(low_value(74) == 149 && low_value(75) == 147 && low_value(147) == 3 && low_value(148) == 0 &&
          low_value(149) == 1);
    CHECK(writes_on(CH_CHARGE) == 0);
    run_to(21000);
    CHECK(nsleep == 0);
}
static void t_7(void) { seven(20); seven(6); }

static void eight(uint8_t lvl) {
    begin(false, false, lvl);
    run_to(21000);
    for (uint32_t c = 1000; c < 20000; c += 500) {
        CHECK(val(CH_LOW, c) == 0 || c > 1000);
        CHECK(val(CH_LOW, c + 1) == 150);
        CHECK(val(CH_LOW, c + 250) == 150);
        CHECK(val(CH_LOW, c + 251) == 0);
        CHECK(val(CH_LOW, c + 499) == 0);
    }
    CHECK(nsleep == 0);
}
static void t_8(void) { eight(5); eight(4); }

static void nine(uint8_t lvl) {
    begin(false, false, lvl);
    run_to(30000);
    CHECK(nsleep == 2 && sleep_requests[0] == 11500 && sleep_requests[1] == 22500);
}
static void t_9(void) { nine(3); nine(0); }

static void t_10(void) {
    begin(false, false, 3);
    run_to(8100);
    last_activity = 8100;
    run_to(19500);
    CHECK(nsleep == 1 && sleep_requests[0] == 19000);
}
static void t_11(void) {
    begin(true, true, 2);
    run_to(20000);
    CHECK(nsleep == 0 && writes_on(CH_LOW) == 0 && writes_on(CH_CHARGE) > 0);
}
static void t_12(void) {
    begin(false, false, 5);
    run_to(5010);
    cable_in(false); // first check after that: 5500
    run_to(5501);
    CHECK(val(CH_LOW, 5501) == 4);
    run_to(5526);
    CHECK(val(CH_LOW, 5526) == 9);
    CHECK(val(CH_CHARGE, 5526) == 0);
    run_to(7500);
    CHECK(val(CH_LOW, 7500) != 0 && val(CH_CHARGE, 7500) == 0);
    CHECK(val(CH_LOW, 7500) == charge_value((7475 - 5500) / 25));
    run_to(7501);
    CHECK(val(CH_CHARGE, 7501) == 255 && val(CH_LOW, 7501) == 0);
    CHECK(msg_count(0x66) == 1 && msg_count(0x64) == 0);
}

// Cable out, level 50, after a given pattern. Checks the gap by flipping the level right after a check.
static void gap_test(const char *what, uint32_t last_check, uint32_t gap) {
    (void)what;
    // Dark from now on. A level change just after a check shows one gap later.
    level = 20;
    uint32_t w = run_until_write(CH_LOW, 1);
    CHECK(w == last_check + gap + 1);
}
static void t_13(void) {
    // after full light: checks 300 ms apart
    begin(true, false, 100);
    run_to(3305);
    cable_out();   // seen at 3600
    run_to(3605);  // dark written at 3601
    CHECK(val(CH_CHARGE, 3605) == 0);
    gap_test("full", 3600, 300);

    // after a fade: 25 ms
    begin(true, true, 100);
    run_to(2000);
    cable_out();
    level = 50;
    uint32_t w = run_until_write(CH_CHARGE, 0);
    CHECK(w != 0);
    gap_test("fade", w - 1, 25);

    // after a blink: 500 ms
    begin(false, false, 4);
    run_to(1505);
    level = 50;
    run_to(2005); // dark written at 2001
    CHECK(val(CH_LOW, 2005) == 0);
    gap_test("blink", 2000, 500);

    // dark since start: 1000 ms
    begin(false, false, 50);
    run_to(1500);
    gap_test("start", 1000, 1000);
}

// ---- 14 (ours) ----
static void t_14(void) {
    begin(false, false, 20);
    uint32_t w;
    run_until_write(CH_LOW, 149);
    w = run_until_write(CH_LOW, 147); // falling
    CHECK(w != 0);
    level = 21; // dark at the next check
    run_to(w + 25);
    CHECK(val(CH_LOW, w + 25) == 0);
    level = 20;
    uint32_t c = w - 1 + 50; // the check that starts the new fade
    run_to(c + 25 * 300 + 2);
    CHECK(fade_matches(CH_LOW, c, 0, 300, low_value));
    CHECK(val(CH_LOW, c + 1) == 1);
}

// ---- 15, 16, 17 ----
static void t_15(void) {
    for (int p = BL_POWER_AWAKE; p <= BL_POWER_WAKING; p++) {
        bool lit = p == BL_POWER_AWAKE || p == BL_POWER_ABOUT_TO_SLEEP;
        // charging
        begin(true, true, 100);
        run_to(1500);
        power_state = (bl_power_t)p;
        run_to(1510);
        CHECK((val(CH_CHARGE, 1510) != 0) == lit);
        CHECK(val(CH_LOW, 1510) == 0);
        // level 5, while lit
        begin(false, false, 5);
        run_to(1600);
        power_state = (bl_power_t)p;
        run_to(1610);
        CHECK((val(CH_LOW, 1610) != 0) == lit);
        CHECK(val(CH_CHARGE, 1610) == 0);
    }
}
static void t_16(void) {
    begin(true, true, 100);
    run_to(2000);
    CHECK(nmsgs == 1);
    battery_light_enter_sleep();
    power_state = BL_POWER_ASLEEP;
    run_to(3000);
    CHECK(hw_sleep_calls == 1 && nmsgs == 1);
    power_state = BL_POWER_WAKING;
    battery_light_wake();
    CHECK(hw_wake_calls == 1);
    power_state = BL_POWER_AWAKE;
    run_to(3100);
    CHECK(nmsgs == 2 && msg_ok(1, msgs[1].t, 0x64));
    CHECK(val(CH_CHARGE, 3100) != 0);
}
static void t_17(void) {
    begin(true, false, 100);
    run_to(3100);
    CHECK(val(CH_CHARGE, 3100) == 255);
    factory_reset = true;
    run_to(3102);
    CHECK(val(CH_CHARGE, 3102) == 0);
}

// ---- 18 ----
static void t_18a(void) {
    begin(false, false, 3);
    run_to(3005);
    level = 6;
    run_to(4490);
    level = 3;
    run_to(12000);
    CHECK(nsleep == 1 && sleep_requests[0] == 11500);
}
static void t_18b(void) {
    begin(false, false, 20);
    run_to(2000);
    last_activity = 2000;
    run_to(14990);
    level = 3;
    run_to(26000);
    CHECK(nsleep == 1 && sleep_requests[0] == 25500);
}
static void t_18c(void) {
    begin(false, false, 20);
    run_to(14990);
    level = 3;
    run_to(16000);
    CHECK(nsleep == 1 && sleep_requests[0] == 15000);
}

// ---- 19, 20 (ours), 21 ----
static void t_19(void) {
    begin(true, false, 100);
    run_to(3001);
    CHECK(val(CH_CHARGE, 3001) == 255 && nmsgs == 1 && msg_ok(0, 3000, 0x66));
    run_to(5005);
    pin_charging_high = false; // computer asleep: D2 reads low; seen at 5100
    run_to(8005);
    CHECK(nmsgs == 2 && msg_ok(1, 5100, 0x64));
    pin_charging_high = true; // seen at 8025
    run_to(10025);
    CHECK(val(CH_CHARGE, 10025) != 255);
    run_to(10026);
    CHECK(val(CH_CHARGE, 10026) == 255);
    CHECK(nmsgs == 3 && msg_ok(2, 10025, 0x66));
}
static void t_20(void) {
    begin(true, true, 20);
    uint32_t w = run_until_write(CH_CHARGE, 249);
    CHECK(w != 0);
    cable_out();
    run_to(w + 25 * 4 + 1);
    CHECK(val(CH_LOW, w + 25) == 1);
    CHECK(val(CH_LOW, w + 26) == 1);
    CHECK(val(CH_LOW, w + 51) == 3);
    CHECK(val(CH_LOW, w + 76) == 5);
    CHECK(val(CH_CHARGE, w + 26) == 0);
    CHECK(msg_count(0x65) == 1);
}
// Starts the wait after a pattern is on, then returns the time of the first check in the wait.
static void wait_values(uint32_t c, int a, int b, int d) {
    CHECK(val(CH_LOW, c + 1) == a);
    CHECK(val(CH_LOW, c + 26) == b);
    CHECK(val(CH_LOW, c + 51) == d);
    CHECK(val(CH_CHARGE, c + 51) == 0);
}
static void t_21(void) {
    // low battery fade at 39 rising
    begin(false, false, 20);
    uint32_t w = run_until_write(CH_LOW, 39);
    cable_in(false);
    run_to(w + 80);
    wait_values(w + 24, 44, 49, 54);
    CHECK(val(CH_LOW, w + 24) == 39);
    // at 99 falling
    begin(false, false, 20);
    run_until_write(CH_LOW, 99);
    w = run_until_write(CH_LOW, 99);
    cable_in(false);
    run_to(w + 80);
    wait_values(w + 24, 104, 109, 114);
    // after a blink
    begin(false, false, 5);
    run_to(1505);
    cable_in(false); // seen at 1500 + 500
    run_to(2060);
    wait_values(2000, 4, 9, 14);
    // after dark
    begin(false, false, 100);
    run_to(1505);
    cable_in(false); // seen at 2000
    run_to(3990);
    CHECK(nwrites == 0);
    run_to(4000);
    CHECK(val(CH_CHARGE, 4000) == 0);
    run_to(4001);
    CHECK(val(CH_CHARGE, 4001) == 255);
}


// ---- 22 to 24, and clock value 0 and the 32-bit wrap ----
// Runs passes of `step` ms until the clock is `rel` ms past `t0`.
static void run_rel(uint32_t t0, uint32_t rel, uint32_t step) {
    while (now_ms - t0 < rel) {
        now_ms += step;
        battery_light_task();
    }
}
// Like begin(), with the first pass at clock value t0.
static void begin_at(uint32_t t0, bool cable, bool charging, uint8_t lvl) {
    fake_reset();
    now_ms            = t0;
    pin_cable         = cable;
    pin_charging_high = !charging;
    level             = lvl;
    battery_light_init();
    battery_light_task();
}
// Value on a light `rel` ms after t0, with the clock allowed to wrap.
static int rval(int ch, uint32_t t0, uint32_t rel) {
    int v = 0;
    for (int i = 0; i < nwrites && i < MAX_LOG; i++) {
        if (writes[i].ch == ch && writes[i].t - t0 <= rel) v = writes[i].v;
    }
    return v;
}
static void t_22(void) {
    begin(true, true, 100);
    run_rel(0, 1075, 25);
    CHECK(rval(CH_CHARGE, 0, 1000) == 0 && rval(CH_CHARGE, 0, 1024) == 0);
    CHECK(rval(CH_CHARGE, 0, 1025) == 4);
    CHECK(rval(CH_CHARGE, 0, 1049) == 4 && rval(CH_CHARGE, 0, 1050) == 9);
    CHECK(rval(CH_CHARGE, 0, 1075) == 14);
    CHECK(nmsgs == 1 && msg_ok(0, 1000, 0x64));
}
static void t_23(void) {
    begin(false, false, 3);
    run_rel(0, 1757, 251);
    CHECK(msg_ok(0, 1004, 0x65));
    CHECK(rval(CH_LOW, 0, 1254) == 0 && rval(CH_LOW, 0, 1255) == 150);
    CHECK(rval(CH_LOW, 0, 1505) == 150 && rval(CH_LOW, 0, 1506) == 0);
    CHECK(rval(CH_LOW, 0, 1756) == 0 && rval(CH_LOW, 0, 1757) == 150);
    // Checks 502 ms apart: the sleep request comes at the first one more than 10 s after the first.
    run_rel(0, 12000, 251);
    CHECK(nsleep == 1 && sleep_requests[0] == 1004 + 502 * 20);
    // The check at 1506 sees a new level.
    begin(false, false, 3);
    run_rel(0, 1004, 251);
    level = 20;
    run_rel(0, 1757, 251);
    CHECK(rval(CH_LOW, 0, 1506) == 0 && rval(CH_LOW, 0, 1757) == 1);
}
static void t_24(void) {
    begin(true, true, 100);
    run_to(1505);
    battery_light_enter_sleep(); // the lights go to 0 through the hardware calls
    power_state = BL_POWER_ASLEEP;
    run_to(1599);
    int before = nwrites;
    battery_light_wake();
    power_state = BL_POWER_AWAKE;
    run_to(1600); // a check is due on this pass
    CHECK(nwrites == before + 1 && writes[before].t == 1600 && writes[before].v == charge_value(23));
    run_to(1601);
    CHECK(nwrites == before + 2 && writes[before + 1].t == 1601 && writes[before + 1].v == charge_value(24));
}
// Value on a light just before the pass at time t, and whether a write happened exactly at t.
static bool wrote_at(int ch, uint32_t t) {
    for (int i = 0; i < nwrites && i < MAX_LOG; i++) {
        if (writes[i].ch == ch && writes[i].t == t) return true;
    }
    return false;
}
static void t_25(void) {
    begin(false, false, 100);
    run_rel(0, 1000, 200);
    CHECK(nmsgs == 0);
    run_rel(0, 1200, 200);
    CHECK(nmsgs == 1 && msg_ok(0, 1200, 0x65));
    // Dark since start keeps the two halves: the next check is at 2400, the write follows.
    level = 20;
    run_rel(0, 2400, 200);
    CHECK(rval(CH_LOW, 0, 2400) == 0);
    run_rel(0, 2600, 200);
    CHECK(rval(CH_LOW, 0, 2600) == 1);
}
static void t_26(void) {
    begin(false, false, 20);
    run_to(1026);
    CHECK(val(CH_LOW, 1026) == 3);
    run_to(1049);
    factory_reset = true;
    run_to(1199);
    factory_reset = false;
    CHECK(val(CH_LOW, 1199) == 3 && val(CH_CHARGE, 1199) == 0);
    run_to(1200);
    CHECK(val(CH_LOW, 1200) == 15);
    CHECK(wrote_at(CH_CHARGE, 1200)); // both lights are written, also the one that did not change
    run_to(1201);
    CHECK(val(CH_LOW, 1201) == 17);
}
// The reset part leaves another value on A8 while our remembered value stays the same.
static void X_reset_leaves_other_low_value(void) {
    begin(false, false, 100);
    run_to(2000);
    CHECK(nwrites == 0);
    factory_reset = true;
    run_to(2010);
    battery_light_hw_set_low_light(77); // what the reset part does
    int before = nwrites;
    run_to(2100);
    CHECK(nwrites == before); // nothing written by us while it runs
    factory_reset = false;
    run_to(2101);
    CHECK(wrote_at(CH_LOW, 2101) && val(CH_LOW, 2101) == 0);
    CHECK(wrote_at(CH_CHARGE, 2101));
    int after = nwrites;
    run_to(2200);
    CHECK(nwrites == after); // only that one pass
}
// Each interval starts at clock value 0, and the same run crosses the wrap. Times are relative to the first pass.
static void blink_from(uint32_t t0) {
    begin_at(t0, false, false, 5);
    run_rel(t0, 2100, 1);
    for (uint32_t c = 1000; c < 2000; c += 500) {
        CHECK(rval(CH_LOW, t0, c) == 0 || c > 1000);
        CHECK(rval(CH_LOW, t0, c + 1) == 150 && rval(CH_LOW, t0, c + 250) == 150);
        CHECK(rval(CH_LOW, t0, c + 251) == 0 && rval(CH_LOW, t0, c + 500) == 0);
    }
}
static void X_blink_clock_0_and_wrap(void) {
    blink_from(0);
    blink_from(0u - 1000);  // check at 0, lit half also starts at 0
    blink_from(0u - 1250);  // dark half starts at 0
    blink_from(0u - 1100);  // wraps in the lit half
    blink_from(0u - 1400);  // wraps in the dark half
    blink_from(0u - 1500);  // check at wrap at 0 - 1500 + 1500
}
static void X_wait_clock_0_and_wrap(void) {
    uint32_t starts[] = {0u - 1000, 0u - 1500, 0u - 2500};
    for (int i = 0; i < 3; i++) {
        uint32_t t0 = starts[i];
        begin_at(t0, true, false, 100);
        run_rel(t0, 3000, 1);
        CHECK(nmsgs == 1 && msg_ok(0, t0 + 3000, 0x66));
        run_rel(t0, 3001, 1);
        CHECK(rval(CH_CHARGE, t0, 3001) == 255 && rval(CH_CHARGE, t0, 3000) == 0);
    }
}
static void X_inactivity_clock_0_and_wrap(void) {
    uint32_t starts[] = {0u - 1000, 0u - 6000, 0u - 11000};
    for (int i = 0; i < 3; i++) {
        uint32_t t0 = starts[i];
        begin_at(t0, false, false, 3);
        run_rel(t0, 30000, 1);
        CHECK(nsleep == 2 && sleep_requests[0] - t0 == 11500 && sleep_requests[1] - t0 == 22500);
    }
}
static void X_fade_clock_0_and_wrap(void) {
    uint32_t starts[] = {0u - 1000, 0u - 1012, 0u - 5000};
    for (int i = 0; i < 3; i++) {
        uint32_t t0 = starts[i];
        begin_at(t0, true, true, 100);
        run_rel(t0, 1000 + 25 * 205 + 2, 1);
        bool ok = true;
        for (int k = 0; k < 205; k++) ok = ok && rval(CH_CHARGE, t0, 1000 + 25 * k + 1) == charge_value(k);
        CHECK(ok);
    }
}

// ---- general rules ----
static void X_pins_and_start(void) {
    begin(false, false, 100);
    CHECK(fake_pins_configured() && hw_init_calls == 1);
    run_to(999);
    CHECK(nwrites == 0 && nmsgs == 0);
}
static void X_pass_after_check(void) {
    begin(true, true, 100);
    run_to(999);
    CHECK(nwrites == 0);
    run_to(1000); // the check pass itself writes nothing
    CHECK(nwrites == 0 && nmsgs == 1);
    run_to(1001);
    CHECK(nwrites == 1);
}
static void X_wait_after_low_fade_then_low(void) {
    // our choice: a low fade after a wait starts again at 0
    begin(false, false, 20);
    uint32_t w = run_until_write(CH_LOW, 99);
    cable_in(false);
    run_to(w + 30);
    cable_out();
    run_to(w + 80);
    CHECK(val(CH_LOW, w + 80) == 1 || val(CH_LOW, w + 80) == 3 || val(CH_LOW, w + 80) == 5);
}
static void X_message_once_and_lost_when_full(void) {
    begin(false, false, 5);
    run_to(5000);
    CHECK(msg_count(0x65) == 1);
    level = 100;
    run_to(8000);
    CHECK(msg_count(0x65) == 1);
}
static void X_low_levels_flap_switch_each_time(void) {
    begin(false, false, 20);
    run_to(1100);
    level = 21;
    run_to(1200);
    CHECK(val(CH_LOW, 1200) == 0);
    level = 20;
    run_to(1300);
    CHECK(val(CH_LOW, 1300) != 0);
}
static void X_timer_stops_with_cable(void) {
    begin(false, false, 3);
    run_to(9000);
    cable_in(true);
    run_to(9600);
    cable_out();
    run_to(25000);
    CHECK(nsleep == 1 && sleep_requests[0] >= 20000);
}
static void X_levels_4_5_no_request(void) {
    begin(false, false, 5);
    run_to(30000);
    CHECK(nsleep == 0);
    level = 3; // the timer has been running since 1000, so the first blink check asks
    run_to(30600);
    CHECK(nsleep == 1 && sleep_requests[0] == 30500);
}
static void X_reset_ends(void) {
    begin(true, false, 100);
    run_to(3100);
    factory_reset = true;
    run_to(3200);
    factory_reset = false;
    run_to(3202);
    CHECK(val(CH_CHARGE, 3202) == 255);
}

int main(void) {
    RUN(t_1); RUN(t_2); RUN(t_3); RUN(t_4); RUN(t_5); RUN(t_6); RUN(t_7); RUN(t_8); RUN(t_9); RUN(t_10);
    RUN(t_11); RUN(t_12); RUN(t_13); RUN(t_14); RUN(t_15); RUN(t_16); RUN(t_17);
    RUN(t_18a); RUN(t_18b); RUN(t_18c); RUN(t_19); RUN(t_20); RUN(t_21);
    RUN(t_22); RUN(t_23); RUN(t_24); RUN(t_25); RUN(t_26);
    RUN(X_pins_and_start); RUN(X_pass_after_check);
    RUN(X_wait_after_low_fade_then_low); RUN(X_message_once_and_lost_when_full);
    RUN(X_low_levels_flap_switch_each_time); RUN(X_timer_stops_with_cable); RUN(X_levels_4_5_no_request);
    RUN(X_reset_ends); RUN(X_reset_leaves_other_low_value);
    RUN(X_blink_clock_0_and_wrap); RUN(X_wait_clock_0_and_wrap); RUN(X_inactivity_clock_0_and_wrap);
    RUN(X_fade_clock_0_and_wrap);
    printf("%d tests, %d failures\n", tests, failures);
    return failures ? 1 : 0;
}
