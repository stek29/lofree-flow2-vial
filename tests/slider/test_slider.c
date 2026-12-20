// SPDX-License-Identifier: GPL-2.0-or-later
#include <stdio.h>
#include "quantum.h"
#include "fake_state.h"
#include "slider.h"

// ---- fake connection part ----
static conn_t cur = CONN_USB, last_wl = CONN_BT1;
static struct { conn_t from, to; bool pair; } sw[32];
static int nsw;

conn_t connection_current(void) { return cur; }
conn_t connection_last_wireless(void) { return last_wl; }
void connection_switch(conn_t from, conn_t to, bool pair) {
    if (nsw < 32) { sw[nsw].from = from; sw[nsw].to = to; sw[nsw].pair = pair; }
    nsw++;
    cur = to;
    if (conn_is_wireless(to)) last_wl = to;
}

// ---- tiny harness ----
static int failures, tests;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define RUN(t) do { tests++; printf("%s\n", #t); t(); } while (0)

enum { P_WIRED, P_WIRELESS, P_OFF, P_UNKNOWN };
static void pins(int p) {
    switch (p) {
        case P_WIRED:    fake_pins_set(true, false); break;
        case P_WIRELESS: fake_pins_set(true, true); break;
        case P_OFF:      fake_pins_set(false, true); break;
        default:         fake_pins_set(false, false); break;
    }
}
static void at(uint32_t t) { fake_clock_set(t); }
static void pass(uint32_t t, int p) { pins(p); at(t); slider_task(); }
static void clear_log(void) { nsw = 0; fake_activity_count = 0; }

static void begin(int p, conn_t saved, conn_t last) {
    cur = saved; last_wl = last; nsw = 0; fake_activity_count = 0;
    pins(p); at(0);
    slider_init();
}
// Set-up ends at 1000 ms, start-up check runs at 1100.
static void startup(int p, conn_t saved, conn_t last) {
    begin(p, saved, last);
    at(1000); slider_start();
    pass(1100, p);
}
// Both checks done in position p, the last at 1000 ms.
static void settled(int p, conn_t saved, conn_t last) {
    begin(p, saved, last);
    at(849); slider_start();
    pass(949, p);
    pass(1000, p);
    clear_log();
}
static bool one_switch(conn_t from, conn_t to) {
    return nsw == 1 && sw[0].from == from && sw[0].to == to && !sw[0].pair;
}

// ---- start-up check ----
static void t_F1(void) { startup(P_WIRED, CONN_USB, CONN_BT1); CHECK(nsw == 0); CHECK(slider_position() == SLIDER_WIRED); }
static void t_F2(void) { startup(P_WIRED, CONN_BT2, CONN_BT2); CHECK(one_switch(CONN_BT2, CONN_USB)); CHECK(slider_position() == SLIDER_WIRED); }
static void t_F3(void) { startup(P_WIRELESS, CONN_USB, CONN_BT1); CHECK(one_switch(CONN_USB, CONN_BT1)); CHECK(slider_position() == SLIDER_WIRELESS); }
static void t_F4(void) { startup(P_WIRELESS, CONN_BT2, CONN_BT2); CHECK(one_switch(CONN_USB, CONN_BT2)); CHECK(slider_position() == SLIDER_WIRELESS); }
static void t_F5(void) { startup(P_OFF, CONN_BT2, CONN_BT2); CHECK(one_switch(CONN_USB, CONN_BT2)); CHECK(slider_position() == SLIDER_OFF); }
static void t_F6(void) { startup(P_OFF, CONN_USB, CONN_BT2); CHECK(nsw == 0); CHECK(slider_position() == SLIDER_OFF); }
static void t_F7(void) { startup(P_UNKNOWN, CONN_24G, CONN_24G); CHECK(one_switch(CONN_USB, CONN_24G)); CHECK(slider_position() == SLIDER_UNKNOWN); }

static void t_F_timing(void) {
    begin(P_WIRELESS, CONN_USB, CONN_BT1);
    at(1000); slider_start();
    pass(1099, P_WIRELESS);
    CHECK(slider_position() == SLIDER_UNKNOWN); CHECK(nsw == 0);
    pass(1100, P_WIRELESS);
    CHECK(slider_position() == SLIDER_WIRELESS);
}
static void t_F8(void) {
    startup(P_WIRED, CONN_USB, CONN_BT2);
    pass(1150, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRED);
    pass(1151, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0);
}
static void no_check_before_start(void) {
    begin(P_WIRED, CONN_BT2, CONN_BT2);
    pass(5000, P_WIRED);
    CHECK(slider_position() == SLIDER_UNKNOWN); CHECK(nsw == 0);
}
static void pins_setup(void) {
    begin(P_WIRED, CONN_USB, CONN_BT1);
    CHECK(fake_pin_is_input_high(B9)); CHECK(fake_pin_is_input_high(C14));
    CHECK(slider_position() == SLIDER_UNKNOWN);
}

// ---- repeated checks ----
static void t_C1(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1050, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C2(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1050, P_WIRELESS); pass(1051, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C3(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1101, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C4(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1101, P_WIRELESS); pass(1102, P_WIRELESS);
                        CHECK(slider_position() == SLIDER_WIRELESS); CHECK(one_switch(CONN_USB, CONN_BT2)); CHECK(fake_activity_count == 1); }
static void t_C6(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1102, P_WIRELESS); clear_log(); pass(1153, P_WIRELESS);
                        CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C7(void)  { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1102, P_WIRELESS); pass(1153, P_WIRELESS); clear_log();
                        pass(1204, P_WIRED); CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0);
                        pass(1255, P_WIRED); CHECK(one_switch(CONN_BT2, CONN_USB)); CHECK(fake_activity_count == 1); }
static void t_C10(void) { settled(P_WIRED, CONN_USB, CONN_24G); pass(1051, P_WIRELESS); CHECK(nsw == 0);
                        pass(1102, P_WIRELESS); CHECK(one_switch(CONN_USB, CONN_24G)); CHECK(fake_activity_count == 1); CHECK(slider_position() == SLIDER_WIRELESS); }
static void t_C12(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1102, P_WIRED);
                        CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C14(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1020, P_WIRELESS); pass(1051, P_WIRED);
                        CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C15(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1051, P_WIRELESS); pass(1070, P_WIRED); pass(1102, P_WIRELESS);
                        CHECK(slider_position() == SLIDER_WIRELESS); CHECK(one_switch(CONN_USB, CONN_BT2)); CHECK(fake_activity_count == 1); }
static void t_C16(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1400, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C17(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1400, P_WIRELESS); pass(1450, P_WIRELESS); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_C18(void) { settled(P_WIRED, CONN_USB, CONN_BT2); pass(1400, P_WIRELESS); pass(1450, P_WIRELESS); pass(1451, P_WIRELESS);
                        CHECK(one_switch(CONN_USB, CONN_BT2)); CHECK(fake_activity_count == 1); }

static void settled_at_wrap(void) {
    begin(P_WIRED, CONN_USB, CONN_BT2);
    at(0xFFFFFF4Cu); slider_start();
    pass(0xFFFFFFACu, P_WIRED);
    pass(0xFFFFFFF0u, P_WIRED);
    clear_log();
}
static void t_C19(void) { settled_at_wrap(); pass(0x22, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0); }
static void t_C20(void) { settled_at_wrap(); pass(0x22, P_WIRELESS); pass(0x23, P_WIRELESS); CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); }

static void t_D1(void) { settled(P_WIRED, CONN_USB, CONN_BT2); cur = CONN_BT2; pass(1050, P_WIRED); CHECK(slider_position() == SLIDER_WIRED); CHECK(nsw == 0); CHECK(fake_activity_count == 0); }
static void t_D2(void) { settled(P_WIRED, CONN_USB, CONN_BT2); cur = CONN_BT2; pass(1050, P_WIRED); pass(1051, P_WIRED);
                       CHECK(one_switch(CONN_BT2, CONN_USB)); CHECK(fake_activity_count == 1); }
static void t_D3(void) { settled(P_WIRELESS, CONN_BT2, CONN_BT2); cur = CONN_24G; last_wl = CONN_24G; pass(1051, P_WIRELESS);
                       CHECK(slider_position() == SLIDER_WIRELESS); CHECK(nsw == 0); }
static void t_D4(void) { settled(P_WIRELESS, CONN_BT2, CONN_BT2); cur = CONN_24G; last_wl = CONN_24G; pass(1051, P_WIRELESS);
                       cur = CONN_USB; pass(1102, P_WIRELESS); CHECK(one_switch(CONN_USB, CONN_24G)); CHECK(fake_activity_count == 1); }

static void off_like(int p, conn_t saved, slider_pos_t expect) {
    settled(P_WIRED, CONN_USB, CONN_BT2);
    if (saved != CONN_USB) { settled(P_WIRELESS, CONN_BT2, CONN_BT2); }
    pass(1051, p); CHECK(slider_position() == expect); CHECK(fake_activity_count == 0);
    pass(1102, p); CHECK(fake_activity_count == 1);
    pass(1153, p); CHECK(fake_activity_count == 2);
    CHECK(nsw == 0); CHECK(cur == saved);
}
static void t_E1(void) { off_like(P_OFF, CONN_USB, SLIDER_OFF); }
static void t_E2(void) { off_like(P_OFF, CONN_BT2, SLIDER_OFF); }
static void t_E3(void) { off_like(P_UNKNOWN, CONN_USB, SLIDER_UNKNOWN); }
static void t_E4(void) { off_like(P_UNKNOWN, CONN_BT2, SLIDER_UNKNOWN); }

// ---- connection keys ----
static void keys(int p, const bool expect[CONN_COUNT]) {
    settled(p, p == P_WIRED ? CONN_USB : CONN_BT2, CONN_BT2);
    for (conn_t t = 0; t < CONN_COUNT; t++) {
        // Pick a current connection that differs from the target.
        cur = (t == CONN_USB) ? CONN_BT2 : CONN_USB;
        if (slider_allows_switch_to(t) != expect[t]) {
            printf("  FAIL target %d\n", (int)t);
            failures++;
        }
    }
}
static void t_H1(void) { const bool e[CONN_COUNT] = {1,0,0,0,0,0,0}; keys(P_WIRED, e); }
static void t_H2(void) { const bool e[CONN_COUNT] = {0,1,1,1,1,1,1}; keys(P_WIRELESS, e); }
static void t_H3(void) { const bool e[CONN_COUNT] = {0,0,0,0,0,0,0}; keys(P_OFF, e); }
static void t_H4(void) { const bool e[CONN_COUNT] = {1,1,1,1,1,1,1}; keys(P_UNKNOWN, e); }

// ---- general rules ----
static void X_key_not_already_active(void) {
    settled(P_WIRELESS, CONN_BT2, CONN_BT2);
    CHECK(!slider_allows_switch_to(CONN_BT2));
    CHECK(slider_allows_switch_to(CONN_BT3));
}
static void X_read_pins_direct(void) {
    settled(P_WIRED, CONN_USB, CONN_BT2);
    pins(P_OFF);
    CHECK(slider_read_pins() == SLIDER_OFF);
    CHECK(slider_position() == SLIDER_WIRED);
}
static void X_pins_read_once_per_check(void) {
    settled(P_WIRED, CONN_USB, CONN_BT2);
    uint32_t before = fake_pin_reads();
    pass(1051, P_WIRELESS);
    CHECK(fake_pin_reads() - before == 2);
    pass(1060, P_WIRELESS); // skipped
    CHECK(fake_pin_reads() - before == 2);
}
static void X_damaged_connection_wired(void) {
    settled(P_WIRED, CONN_USB, CONN_BT2);
    cur = 42; pass(1051, P_WIRED); pass(1102, P_WIRED);
    CHECK(one_switch(42, CONN_USB));
}
static void X_damaged_connection_wireless(void) {
    settled(P_WIRELESS, CONN_BT2, CONN_BT3);
    cur = 42; last_wl = CONN_BT3; pass(1051, P_WIRELESS);
    CHECK(one_switch(42, CONN_BT3));
}
static void X_last_wireless_usb_falls_back(void) {
    settled(P_WIRED, CONN_USB, CONN_BT2);
    last_wl = CONN_USB;
    pass(1051, P_WIRELESS); pass(1102, P_WIRELESS);
    CHECK(one_switch(CONN_USB, CONN_BT1));
}
static void X_startup_damaged_saved_no_request(void) {
    startup(P_OFF, 42, CONN_BT2);
    CHECK(nsw == 0);
}
static void X_never_pairs(void) {
    startup(P_WIRELESS, CONN_USB, CONN_BT1);
    CHECK(nsw == 1 && !sw[0].pair);
}

int main(void) {
    RUN(t_F1); RUN(t_F2); RUN(t_F3); RUN(t_F4); RUN(t_F5); RUN(t_F6); RUN(t_F7);
    RUN(t_F_timing); RUN(t_F8); RUN(no_check_before_start); RUN(pins_setup);
    RUN(t_C1); RUN(t_C2); RUN(t_C3); RUN(t_C4); RUN(t_C6); RUN(t_C7); RUN(t_C10); RUN(t_C12);
    RUN(t_C14); RUN(t_C15); RUN(t_C16); RUN(t_C17); RUN(t_C18); RUN(t_C19); RUN(t_C20);
    RUN(t_D1); RUN(t_D2); RUN(t_D3); RUN(t_D4);
    RUN(t_E1); RUN(t_E2); RUN(t_E3); RUN(t_E4);
    RUN(t_H1); RUN(t_H2); RUN(t_H3); RUN(t_H4);
    RUN(X_key_not_already_active); RUN(X_read_pins_direct); RUN(X_pins_read_once_per_check);
    RUN(X_damaged_connection_wired); RUN(X_damaged_connection_wireless);
    RUN(X_last_wireless_usb_falls_back); RUN(X_startup_damaged_saved_no_request); RUN(X_never_pairs);
    printf("%d tests, %d failures\n", tests, failures);
    return failures ? 1 : 0;
}
