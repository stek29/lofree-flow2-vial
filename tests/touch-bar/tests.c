// SPDX-License-Identifier: GPL-2.0-or-later
#include <stdio.h>
#include <string.h>

#include "fake.h"
#include "touch_bar.h"

static int checks, failures, tests_run;
static const char *current;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s line %d: %s\n", current, __LINE__, #c); } } while (0)
#define CHECK_STR(got, want) do { checks++; if (strcmp((got), (want))) { failures++; \
    printf("FAIL %s line %d:\n--- got\n%s\n--- want\n%s\n---\n", current, __LINE__, (got), (want)); } } while (0)
#define CHECK_INT(got, want) do { checks++; long g_ = (long)(got), w_ = (long)(want); if (g_ != w_) { failures++; \
    printf("FAIL %s line %d: %s = %ld, want %ld\n", current, __LINE__, #got, g_, w_); } } while (0)

#define RX(...) do { const uint8_t b_[] = {__VA_ARGS__}; fake_rx_at(fake_now, b_, (int)sizeof b_); } while (0)
#define RX_AT(t, ...) do { const uint8_t b_[] = {__VA_ARGS__}; fake_rx_at((t), b_, (int)sizeof b_); } while (0)
#define ANSWER 0x61, 0x0D, 0x0A

#define ACK "TX 61 0D 0A"

// Start-up with the answer already received, log empty.
static void ready(void) {
    fake_reset();
    via_set_layout_options_kb(0);
    touch_bar_init();
    RX(ANSWER);
    touch_bar_task();
    fake_log_clear();
    fake_tx_count = 0;
}

static void tick(int n) {
    for (int i = 0; i < n; i++) {
        touch_bar_task();
        fake_advance(1);
    }
}

// One report. Returns what it caused: '-' '+' volume, 'd' 'u' brightness down/up,
// 'o' "off" command, 'w' USB resume signal, '.' nothing.
static char rep(int pos) {
    size_t before = strlen(fake_log);
    RX(0x66, (uint8_t)pos, 0x65);
    touch_bar_task();
    const char *n = fake_log + before;
    if (strstr(n, "KEY ea")) return '-';
    if (strstr(n, "KEY e9")) return '+';
    if (strstr(n, "KEY 70")) return 'd';
    if (strstr(n, "KEY 6f")) return 'u';
    if (strstr(n, "TX 80 FF 65")) return 'o';
    if (strstr(n, "RESUME")) return 'w';
    return '.';
}

// Reports 'gap' ms apart; no wait after the last one.
static const char *slide(int gap, int n, const int *p) {
    static char out[1024];
    for (int i = 0; i < n; i++) {
        out[i] = rep(p[i]);
        if (i < n - 1) fake_advance((uint32_t)gap);
    }
    out[n] = 0;
    return out;
}
#define SL(gap, ...) slide((gap), (int)(sizeof((int[]){__VA_ARGS__}) / sizeof(int)), (int[]){__VA_ARGS__})

static void repeat_dots(char *dst, int n) {
    memset(dst, '.', (size_t)n);
    dst[n] = 0;
}

/* ---- Frames ---------------------------------------------------------- */

static int act_count(void) {
    int n = 0;
    for (const char *p = fake_log; (p = strstr(p, "ACT")); p++) n++;
    return n;
}

static void test_F1(void) { ready(); RX(0x66, 0x14, 0x65); touch_bar_task(); CHECK_STR(fake_log, "ACT\n" ACK); }
static void test_F2(void) { ready(); RX(0x66, 0x14, 0x0A); touch_bar_task(); CHECK_STR(fake_log, "ACT\n" ACK); }
static void test_F3(void) { ready(); RX(0x80, 0x05, 0x65); touch_bar_task(); CHECK_STR(fake_log, ACK); }
static void test_F4(void) { ready(); RX(0x66, 0x14, 0x00); touch_bar_task(); CHECK_STR(fake_log, ""); }
static void test_F5(void) {
    ready(); RX(0x66, 0x14); RX(0x66, 0x16, 0x65);
    tick(3); CHECK_STR(fake_log, "");
}
static void test_F6(void) {
    ready(); RX(0x66, 0x14); RX(0x66, 0x16, 0x65); RX(0x66, 0x18, 0x65);
    tick(5); CHECK_STR(fake_log, "ACT\n" ACK);
}
static void test_F7(void) { ready(); RX(0x66, 0x65); RX(0x66, 0x16, 0x65); tick(3); CHECK_STR(fake_log, ""); }
static void test_F8(void) { ready(); RX(0x14, 0x65); RX(0x66, 0x16, 0x65); tick(3); CHECK_STR(fake_log, "ACT\n" ACK); }
static void test_F9(void) { ready(); RX(0x00, 0xFF, 0x7A); RX(0x66, 0x16, 0x65); tick(3); CHECK_STR(fake_log, "ACT\n" ACK); }
static void test_F10(void) { ready(); RX(0x61, 0x00, 0x65); tick(3); CHECK_STR(fake_log, ""); }
static void test_F11(void) {
    ready(); RX(0x66, 0x14); tick(2);
    fake_advance(60000); RX(0x65); touch_bar_task();
    CHECK_STR(fake_log, "ACT\n" ACK);
}
static void test_F12(void) {
    ready(); RX(0x66, 0x14, 0x65, 0x66, 0x18, 0x65);
    touch_bar_task(); CHECK_STR(fake_log, "ACT\n" ACK);
    touch_bar_task(); CHECK_INT(act_count(), 2);
}
static void test_F14(void) {
    ready();
    rep(10); fake_advance(20); rep(12); fake_advance(20); rep(14); fake_advance(20);
    fake_log_clear();
    rep(16);
    CHECK_STR(fake_log, "KEY ea\nKEY 0\nACT\n" ACK);
}
// the second byte can be anything, also a frame start
static void test_F_second_byte_any(void) { ready(); RX(0x66, 0x66, 0x65); touch_bar_task(); CHECK_STR(fake_log, "ACT\n" ACK); }
// one frame per round also across types
static void test_F_one_frame_per_round_any_type(void) {
    ready(); RX(0x80, 0x01, 0x65, 0x80, 0x02, 0x65);
    touch_bar_task(); CHECK_STR(fake_log, ACK);
    touch_bar_task(); CHECK_STR(fake_log, ACK "\n" ACK);
}
static void test_F_dropped_bytes_dont_count(void) {
    ready(); RX(0x01, 0x02, 0x03, 0x04, 0x80, 0x01, 0x0A);
    touch_bar_task(); CHECK_STR(fake_log, ACK);
}
static void test_F_ack_end_must_be_0A_and_value_0D(void) {
    ready(); touch_bar_send_on(); fake_log_clear();
    RX(0x61, 0x0D, 0x65, 0x61, 0x0E, 0x0A); // neither accepts
    touch_bar_task(); touch_bar_task(); tick(60);
    CHECK(strstr(fake_log, "TX 80 00 65") != NULL);
}

/* ---- Commands -------------------------------------------------------- */

static void test_C1(void) {
    ready();
    touch_bar_send_value(10); touch_bar_send_value(239); touch_bar_send_value(240); touch_bar_send_value(255);
    CHECK_STR(fake_log, "TX 80 0A 65\nTX 80 EF 65\nTX 80 F0 65\nTX 80 F0 65");
}
static void test_C2(void) {
    ready(); tick(10); touch_bar_task(); touch_bar_wakeup(); uint32_t t0 = fake_now;
    fake_tx_count = 0; tick(160);
    CHECK_INT(fake_tx_count, 3);
    CHECK_INT(fake_tx_time[0] - t0, 50); CHECK_INT(fake_tx_time[1] - t0, 100); CHECK_INT(fake_tx_time[2] - t0, 150);
}
static void test_C3(void) {
    ready(); tick(10); touch_bar_task(); touch_bar_wakeup(); uint32_t t0 = fake_now;
    RX_AT(t0 + 70, ANSWER);
    fake_tx_count = 0; tick(300);
    CHECK_INT(fake_tx_count, 1);
    CHECK_INT(fake_tx_time[0] - t0, 50);
}
static void test_C4(void) {
    fake_reset(); uint32_t t0 = fake_now; touch_bar_init();
    tick(120);
    CHECK_INT(fake_tx_count, 4); // the command, again in the first round, 50, 100
    CHECK_INT(fake_tx_time[1] - t0, 0); CHECK_INT(fake_tx_time[2] - t0, 50); CHECK_INT(fake_tx_time[3] - t0, 100);
}
static void test_C5_C6(void) {
    ready(); tick(5); touch_bar_task();
    uint32_t t0 = fake_now;
    touch_bar_send_on(); tick(10); touch_bar_send_off();
    fake_log_clear(); fake_tx_count = 0;
    tick(100);
    CHECK_STR(fake_log, "TX 80 FF 65\nTX 80 FF 65");
    CHECK_INT(fake_tx_time[0] - t0, 50); CHECK_INT(fake_tx_time[1] - t0, 100);
    // C6: one answer settles everything
    RX(ANSWER); touch_bar_task(); fake_log_clear();
    tick(300); CHECK_STR(fake_log, "");
}
// a command while a frame is half received doesn't disturb it
static void test_C_half_frame_undisturbed(void) {
    ready(); RX(0x66, 0x14); tick(2);
    touch_bar_wakeup(); tick(60);
    fake_log_clear();
    RX(0x65); touch_bar_task();
    CHECK_STR(fake_log, "ACT\n" ACK);
}

/* ---- Waiting for the answer ------------------------------------------ */

static void test_U16_off(void) {
    ready(); fake_enabled = true;
    RX_AT(fake_now + 5, ANSWER);
    touch_bar_toggle();
    CHECK_STR(fake_log, "SET_ENABLED 0\nTX 80 FF 65\nTX 80 FF 65");
}
static void test_U16_on(void) {
    ready(); fake_enabled = false;
    RX_AT(fake_now + 5, ANSWER);
    touch_bar_toggle();
    CHECK_STR(fake_log, "SET_ENABLED 1\nTX 80 00 65\nTX 80 00 65");
}
static void test_W_timeout_limit(void) {
    ready(); uint32_t t0 = fake_now;
    RX_AT(t0 + 1000, ANSWER);
    touch_bar_toggle();
    CHECK_INT(fake_now - t0, 1000);

    ready(); t0 = fake_now;
    RX_AT(t0 + 1001, ANSWER);
    touch_bar_toggle();
    CHECK_INT(fake_now - t0, 1001);
}
static void test_W_repeats_while_waiting(void) {
    ready(); touch_bar_toggle();
    // sent, repeated every 50 ms for 1000 ms, then once more without waiting
    CHECK(fake_tx_count >= 20);
}
static void test_W_handles_frames_while_waiting(void) {
    ready();
    RX_AT(fake_now + 10, 0x66, 0x14, 0x65);
    RX_AT(fake_now + 20, ANSWER);
    touch_bar_toggle();
    CHECK_STR(fake_log, "SET_ENABLED 0\nTX 80 FF 65\nACT\n" ACK "\nTX 80 FF 65");
}

/* ---- Steps ----------------------------------------------------------- */

#define SLIDE_TEST(name, gap, want, ...) \
    static void test_##name(void) { ready(); CHECK_STR(SL(gap, __VA_ARGS__), want); }

static void test_S1(void) { ready(); CHECK_STR(SL(20, 25), "."); }
static void test_S2(void) {
    ready(); int p[30]; for (int i = 0; i < 30; i++) p[i] = 25;
    char want[31]; repeat_dots(want, 30);
    CHECK_STR(slide(20, 30, p), want);
}
SLIDE_TEST(S3, 20, "...---", 10, 12, 14, 16, 18, 20)
SLIDE_TEST(S4, 20, "....+++", 40, 38, 36, 34, 32, 30, 28)
SLIDE_TEST(S5, 20, "....-.-.-", 10, 11, 12, 13, 14, 15, 16, 17, 18)
SLIDE_TEST(S6, 20, "....+.+.+", 40, 39, 38, 37, 36, 35, 34, 33, 32)
SLIDE_TEST(S7, 20, "...--", 5, 15, 25, 35, 45)
SLIDE_TEST(S8, 20, "...--...++", 10, 12, 14, 16, 18, 16, 14, 12, 10, 8)
SLIDE_TEST(S9, 20, "...-..-", 10, 12, 14, 16, 14, 12, 14)
SLIDE_TEST(S10, 20, "...-.-.", 1, 2, 3, 4, 5, 6, 7)
SLIDE_TEST(S11, 20, "....-.", 2, 3, 4, 5, 6, 7)
SLIDE_TEST(S12, 20, ".....-", 0, 0, 2, 4, 6, 8)
SLIDE_TEST(S13, 20, "..", 5, 45)
SLIDE_TEST(S14, 20, "....+.......--", 40, 38, 36, 34, 32, 34, 36, 38, 40, 42, 44, 46, 48, 50)
SLIDE_TEST(S14b, 20, "....++...-", 40, 38, 36, 34, 32, 30, 32, 34, 36, 38)
SLIDE_TEST(S14c, 20, ".......-", 20, 21, 20, 21, 20, 21, 20, 23)
SLIDE_TEST(S15, 49, "...-", 10, 12, 14, 16)
SLIDE_TEST(S16, 50, "......", 10, 12, 14, 16, 18, 20)
static void test_S28_S29(void) {
    ready(); CHECK_STR(SL(20, 20, 21, 21, 21), "....");
    fake_advance(20); CHECK(rep(22) == '-');
}
static void test_S30_S31(void) {
    ready(); int p[128]; p[0] = 20; for (int i = 1; i < 128; i++) p[i] = 21;
    char want[129]; repeat_dots(want, 128);
    CHECK_STR(slide(20, 128, p), want);
    fake_advance(20);
    CHECK_STR(SL(20, 21, 23, 25, 27, 29), "....-");
}
static void test_S32(void) {
    ready(); int p[130]; p[0] = 20; for (int i = 1; i < 129; i++) p[i] = 21;
    p[129] = 18;
    char want[131]; repeat_dots(want, 130);
    CHECK_STR(slide(20, 130, p), want);
}
static void test_S33(void) {
    ready(); int p[134]; p[0] = 40; p[1] = 38; for (int i = 2; i < 129; i++) p[i] = 37;
    p[129] = 35; p[130] = 33; p[131] = 31; p[132] = 29; p[133] = 27;
    char want[135]; repeat_dots(want, 134);
    want[132] = '+'; want[133] = '+';
    CHECK_STR(slide(20, 134, p), want);
}

static void test_S17(void) { ready(); layer_state = 1u << 1; CHECK_STR(SL(20, 10, 12, 14, 16), "...d"); }
static void test_S18(void) { ready(); layer_state = 1u << 3; CHECK_STR(SL(20, 40, 38, 36, 34, 32), "....u"); }
static void test_S19(void) { ready(); layer_state = 1u << 2; CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); }
static void test_S20(void) { ready(); layer_state = (1u << 1) | (1u << 4); CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); }
static void test_S22(void) { ready(); fake_usb_selected = false; fake_suspended = true; CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); }
static void test_S23(void) { ready(); fake_usb_selected = false; fake_suspended = false; CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); }
static void test_S24(void) { ready(); fake_usb_selected = true; fake_suspended = false; CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); }
static void test_S25(void) {
    ready(); CHECK_STR(SL(20, 10, 12, 14), "...");
    fake_advance(20); layer_state = 1u << 1; CHECK(rep(16) == 'd');
}
static void test_S21(void) {
    ready(); fake_enabled = false;
    CHECK_STR(SL(20, 10, 12, 14, 16, 18), "...oo");
    CHECK(strstr(fake_log, "KEY") == NULL);
    CHECK_INT(act_count(), 5); // use of the keyboard also with the setting off
}

/* ---- The knob -------------------------------------------------------- */

static void test_knob_defaults(void) {
    static const char *const up[]   = {"...-", "...d", "...-", "...d", "...-", "...-"};
    static const char *const down[] = {"....+", "....u", "....+", "....u", "....+", "....+"};
    for (int layer = 0; layer < FAKE_LAYERS; layer++) {
        ready(); layer_state = (layer_state_t)(1u << layer); CHECK_STR(SL(20, 10, 12, 14, 16), up[layer]);
        ready(); layer_state = (layer_state_t)(1u << layer); CHECK_STR(SL(20, 40, 38, 36, 34, 32), down[layer]);
        CHECK_INT(fake_tap[layer], KC_NO);
    }
    ready(); default_layer_state = 1u << 2; CHECK_STR(SL(20, 10, 12, 14, 16), "...-"); // Windows
}
static void step_up(void) { SL(20, 10, 12, 14); fake_advance(20); fake_log_clear(); rep(16); }
static void test_knob_other_key(void) {
    ready(); fake_knob[0][1] = KC_A; step_up();
    CHECK_STR(fake_log, "DOWN 4\nUP 4\nACT\n" ACK);
    ready(); fake_knob[0][0] = KC_B; SL(20, 40, 38, 36, 34, 32);
    CHECK(strstr(fake_log, "DOWN 5\nUP 5") != NULL);
}
static void test_knob_transparent(void) {
    ready(); layer_state = 1u << 1 | 1u << 4; fake_knob[4][1] = KC_TRNS; step_up();
    CHECK_STR(fake_log, "KEY 70\nKEY 0\nACT\n" ACK);
    ready(); layer_state = 1u << 4; fake_knob[4][1] = KC_TRNS; fake_knob[0][1] = KC_NO; step_up();
    CHECK_STR(fake_log, "ACT\n" ACK);
}
static void test_knob_none(void) {
    ready(); fake_knob[0][1] = KC_NO; step_up();
    CHECK_STR(fake_log, "ACT\n" ACK);
    ready(); fake_knob[0][1] = KC_NO; fake_enabled = false; step_up();
    CHECK_STR(fake_log, "TX 80 FF 65\nACT\n" ACK);
    ready(); fake_knob[0][1] = KC_NO; fake_dark = true;
    CHECK_STR(SL(20, 10, 12, 14, 16), "....");
    CHECK(!fake_dark); CHECK_INT(act_count(), 4);
}
static void test_knob_none_computer_asleep(void) {
    ready(); fake_knob[0][1] = KC_NO;
    fake_suspended = fake_suspend_noted = true; fake_suspend_since = fake_now - 5000;
    uint32_t t = fake_now;
    step_up();
    CHECK_STR(fake_log, "ACT\n" ACK);
    CHECK_INT(fake_now - t, 60);
}
// the key is pressed, held 1 ms, released
static void test_key_hold(void) {
    ready(); SL(20, 10, 12, 14);
    fake_advance(20); uint32_t t = fake_now; rep(16);
    CHECK_INT(fake_now - t, 1);
}

/* ---- Computer asleep, cable ------------------------------------------ */

static void suspend_for(uint32_t ms_at_step) {
    // the step of a 4-report slide with 20 ms gaps is due 60 ms from now
    fake_suspended = true; fake_suspend_noted = true;
    fake_suspend_since = fake_now + 60 - ms_at_step;
}

static void test_U1_U2_U3(void) {
    ready(); suspend_for(5000);
    uint32_t t = fake_now;
    CHECK_STR(SL(20, 10, 12, 14, 16), "...w");
    CHECK(strstr(fake_log, "KEY") == NULL);
    CHECK_INT(fake_now - t, 60 + 1000);
    fake_advance(20); CHECK(rep(18) == '-');
    fake_advance(20); fake_suspended = false; CHECK(rep(20) == '-');
}
static void test_U4(void) {
    ready(); suspend_for(5000); fake_wakeup_allowed = false;
    CHECK_STR(SL(20, 10, 12, 14, 16), "....");
    CHECK(strstr(fake_log, "RESUME") == NULL && strstr(fake_log, "KEY") == NULL);
    // the wake-up time is noted all the same
    fake_advance(20); CHECK(rep(18) == '-');
}
static void test_U5(void) { ready(); suspend_for(2960); CHECK_STR(SL(20, 10, 12, 14, 16), "...."); CHECK(strstr(fake_log, "RESUME") == NULL); }
static void test_U6(void) { ready(); suspend_for(3000); CHECK_STR(SL(20, 10, 12, 14, 16), "...w"); }
static void test_U7(void) {
    ready(); suspend_for(5000); SL(20, 10, 12, 14, 16);
    fake_advance(139); fake_suspend_since = fake_now - 5000;
    CHECK_STR(SL(20, 10, 12, 14, 16), "...-");
}
static void test_U8(void) {
    ready(); suspend_for(5000); SL(20, 10, 12, 14, 16);
    fake_advance(140); fake_suspend_since = fake_now - 5000;
    CHECK_STR(SL(20, 10, 12, 14, 16), "...w");
}
static void test_U9(void) {
    ready(); fake_suspended = true; fake_suspend_noted = false;
    CHECK_STR(SL(20, 10, 12, 14, 16), "....");
    CHECK(strstr(fake_log, "RESUME") == NULL);
}
// an under-3-s step forgets the earlier wake-up time
static void test_U_short_suspend_forgets_wake_time(void) {
    ready(); suspend_for(5000); SL(20, 10, 12, 14, 16);
    fake_advance(20); fake_suspend_since = fake_now - 100; CHECK(rep(18) == '.');
    fake_advance(20); fake_suspend_since = fake_now - 5000; CHECK(rep(20) == 'w');
}
// positions arriving during the 1000 ms wait are handled right after, in the same touch
static void test_U_P1(void) {
    ready(); suspend_for(5000);
    SL(20, 10, 12, 14);
    fake_advance(20);
    RX(0x66, 16, 0x65);
    RX_AT(fake_now + 500, 0x66, 18, 0x65);
    touch_bar_task();
    CHECK(strstr(fake_log, "RESUME") != NULL);
    fake_log_clear();
    touch_bar_task();
    CHECK_STR(fake_log, "KEY ea\nKEY 0\nACT\n" ACK);
}

/* ---- Sleep, dark, off ------------------------------------------------ */

static void test_U10(void) {
    ready(); fake_switched_off = true;
    CHECK_STR(SL(20, 10, 12, 14, 16, 18), ".....");
    CHECK_STR(fake_log, ACK "\n" ACK "\n" ACK "\n" ACK "\n" ACK);
    // no new time, no state: after leaving the state a slide starts fresh
    fake_switched_off = false; fake_advance(20);
    CHECK_STR(SL(20, 10, 12, 14, 16), "...-");
}
static void test_U11(void) {
    ready(); fake_dark = true;
    CHECK(rep(25) == '.');
    CHECK_STR(fake_log, "LEAVE_DARK\nACT\n" ACK);
    fake_advance(20);
    CHECK_STR(SL(20, 27, 29, 31), "..-"); // 25 was the first report of the slide
}
static void test_U11_dark_and_off(void) {
    ready(); fake_dark = true; fake_switched_off = true;
    CHECK(rep(25) == '.');
    // the wake-up clears both states and the position goes on as usual
    CHECK_STR(fake_log, "LEAVE_DARK\nACT\n" ACK);
    fake_advance(20);
    CHECK_STR(SL(20, 27, 29, 31), "..-");
}
// same position as the last: dark and off are not looked at, activity is noted
static void test_dark_same_position(void) {
    ready(); rep(25); fake_advance(20);
    fake_dark = true; fake_log_clear();
    rep(25);
    CHECK_STR(fake_log, "ACT\n" ACK);
    CHECK(fake_dark);
}
static void test_off_same_position(void) {
    ready(); rep(25); fake_advance(20);
    fake_switched_off = true; fake_log_clear();
    rep(25);
    CHECK_STR(fake_log, "ACT\n" ACK);
}
// a new touch starts at 0 first, so a first position of 0 is the same as the last
static void test_dark_new_touch_zero(void) {
    ready(); fake_dark = true; rep(0);
    CHECK_STR(fake_log, "ACT\n" ACK);
}
// activity and time come after the step, also after the 1000 ms wait
static void test_order_activity_after_wait(void) {
    ready(); suspend_for(5000);
    SL(20, 10, 12, 14);
    fake_advance(20); uint32_t t = fake_now;
    fake_log_clear(); rep(16);
    CHECK_STR(fake_log, "RESUME\nACT\n" ACK);
    CHECK_INT(fake_act_time - t, 1000);
    // the touch time also runs from after the wait: 40 ms later is the same touch
    fake_advance(40); CHECK(rep(18) == '-');
}
static void test_order_activity_after_key(void) {
    ready(); SL(20, 10, 12, 14);
    fake_advance(20); uint32_t t = fake_now; rep(16);
    CHECK_INT(fake_act_time - t, 1);
}
static void test_U12_on(void) {
    ready(); fake_usb_selected = false; RX_AT(fake_now + 5, ANSWER);
    touch_bar_sleep_prepare();
    CHECK_STR(fake_log, "TX 80 0A 65\nPIN rx_sleep");
}
static void test_U12_off(void) {
    ready(); fake_usb_selected = false; fake_enabled = false;
    touch_bar_sleep_prepare();
    CHECK_STR(fake_log, "PIN rx_sleep");
}
static void test_U12_cable_out(void) {
    ready(); fake_usb_selected = true; fake_cable_in = false; RX_AT(fake_now + 5, ANSWER);
    touch_bar_sleep_prepare();
    CHECK_STR(fake_log, "TX 80 0A 65\nPIN rx_sleep");
}
static void test_U12_final(void) { ready(); touch_bar_sleep_final(); CHECK_STR(fake_log, "PIN tx_sleep"); }
static void test_U13(void) {
    ready(); fake_usb_selected = true; fake_cable_in = true; fake_suspended = true; RX_AT(fake_now + 5, ANSWER);
    touch_bar_sleep_prepare();
    CHECK_STR(fake_log, "TX 80 0A 65");
}
static void test_U14_on(void) { ready(); touch_bar_wakeup(); CHECK_STR(fake_log, "PIN serial\nTX 80 00 65"); }
static void test_U14_off(void) { ready(); fake_enabled = false; touch_bar_wakeup(); CHECK_STR(fake_log, "PIN serial"); }
static void test_U15(void) {
    ready();
    CHECK(touch_bar_may_wake_by_touch(true));
    CHECK(!touch_bar_may_wake_by_touch(false));
    fake_enabled = false;
    CHECK(!touch_bar_may_wake_by_touch(true));
    CHECK(!touch_bar_may_wake_by_touch(false));
}

/* ---- Tap ------------------------------------------------------------- */

#define TAP "DOWN 4\nUP 4"

#define HOLD(n) ((n) << 2) // the choices in Vial
#define NEVER HOLD(7)

// The tests of this part are without a hold, as before there was one.
static void ready_for_tap(void) { ready(); fake_tap[0] = KC_A; via_set_layout_options_kb(NEVER); }
// A touch from position a to b in the given time, then 60 ms without one. True if it was a tap and nothing else came out.
static bool touch_is_tap(int a, int b, int ms) {
    for (int left = ms; ; left -= 40) {
        rep(left == ms ? a : b);
        if (left <= 0) break;
        if (left < 40) { fake_advance((uint32_t)left); rep(b); break; }
        fake_advance(40);
    }
    fake_log_clear();
    tick(60);
    if (strcmp(fake_log, TAP) == 0) return true;
    CHECK_STR(fake_log, "");
    return false;
}
// noticed by the main loop alone, at 50 ms. Pressed for 1 ms
static void test_tap_end_of_touch(void) {
    ready_for_tap(); rep(25); fake_advance(30); rep(25); fake_log_clear();
    fake_advance(49); touch_bar_task(); CHECK_STR(fake_log, "");
    fake_advance(1); uint32_t t = fake_now; touch_bar_task(); CHECK_STR(fake_log, TAP); CHECK_INT(fake_now - t, 1);
    tick(500); CHECK_STR(fake_log, TAP);
}
// or by the next position, if that comes first
static void test_tap_before_next_touch(void) {
    ready_for_tap(); rep(25); fake_advance(30); rep(25); fake_log_clear();
    fake_advance(50); rep(40);
    CHECK_STR(fake_log, TAP "\nACT\n" ACK);
}
static void test_tap_length(void) {
    static const struct { int ms; bool tap; } some[] = {{0, false}, {19, false}, {20, true}, {650, true}, {651, false}};
    for (unsigned i = 0; i < ARRAY_SIZE(some); i++) { ready_for_tap(); CHECK_INT(touch_is_tap(25, 25, some[i].ms), some[i].tap); }
}
static void test_tap_range(void) {
    ready_for_tap(); CHECK(touch_is_tap(20, 27, 100));
    ready_for_tap(); CHECK(touch_is_tap(27, 20, 100));
    ready_for_tap(); CHECK(!touch_is_tap(20, 28, 30));
    // there and back
    ready_for_tap(); SL(20, 20, 28, 20); fake_log_clear(); tick(60); CHECK_STR(fake_log, "");
}
// the tap key is empty at the step and not at the end of the touch
static void test_tap_not_after_step(void) {
    ready(); fake_tap[1] = KC_A;
    CHECK_STR(SL(20, 10, 12, 14, 16), "...-");
    layer_state = 1u << 1; fake_log_clear(); tick(60); CHECK_STR(fake_log, "");
}
static void test_tap_start_up(void) {
    for (int first = 499; first <= 500; first++) {
        fake_reset(); via_set_layout_options_kb(NEVER); fake_now = 100; touch_bar_init(); fake_tap[0] = KC_A;
        RX(ANSWER); touch_bar_task(); tick(first - 100);
        CHECK_INT(touch_is_tap(25, 25, 100), first == 500);
        CHECK(touch_is_tap(25, 25, 100)); // the next one
    }
}
static void test_tap_positions(void) {
    static const struct { int pos; bool tap; } some[] = {{0, false}, {1, true}, {50, true}, {51, false}};
    for (unsigned i = 0; i < ARRAY_SIZE(some); i++) { ready_for_tap(); CHECK_INT(touch_is_tap(some[i].pos, some[i].pos, 100), some[i].tap); }
    ready_for_tap(); SL(20, 49, 51, 49); fake_log_clear(); tick(60); CHECK_STR(fake_log, "");
}
static void test_tap_layer_at_the_end(void) {
    ready_for_tap(); fake_tap[1] = KC_B;
    rep(25); fake_advance(30); rep(25); layer_state = 1u << 1; fake_log_clear(); tick(60);
    CHECK_STR(fake_log, "DOWN 5\nUP 5");
    ready_for_tap(); fake_tap[1] = KC_TRNS; layer_state = 1u << 1; CHECK(touch_is_tap(25, 25, 100));
    ready_for_tap(); layer_state = 1u << 1; CHECK(!touch_is_tap(25, 25, 100)); // none on layer 1
}
static void test_tap_twice(void) { ready_for_tap(); CHECK(touch_is_tap(25, 25, 30)); CHECK(touch_is_tap(25, 25, 30)); }
static void test_tap_holds_back_steps(void) {
    ready_for_tap(); CHECK_STR(SL(20, 10, 12, 14, 16), "....");      // a wobbly tap
    fake_log_clear(); tick(60); CHECK_STR(fake_log, TAP);
    ready_for_tap(); CHECK_STR(SL(20, 10, 12, 14, 17, 19), "....-"); // range 7, then 9
    ready_for_tap(); CHECK_STR(SL(20, 10, 12, 14, 18), "...-");      // range 8 at the first step
    fake_log_clear(); tick(60); CHECK_STR(fake_log, "");
    ready_for_tap(); fake_tap[1] = KC_TRNS; layer_state = 1u << 1; CHECK_STR(SL(20, 10, 12, 14, 16, 18, 20), "...." "dd");
    ready_for_tap(); layer_state = 1u << 1; CHECK_STR(SL(20, 10, 12, 14, 16), "...d"); // none on layer 1: as in stock
}
static void test_tap_off(void) {
    ready_for_tap(); fake_enabled = false; CHECK(!touch_is_tap(25, 25, 100));
    ready_for_tap(); fake_enabled = false; CHECK_STR(SL(20, 10, 12, 14, 16), "...o"); // "off" isn't held back
}
static void test_tap_computer_asleep(void) {
    ready_for_tap(); suspend_for(5000); CHECK(!touch_is_tap(25, 25, 100));
    ready_for_tap(); suspend_for(5000); CHECK_STR(SL(20, 10, 12, 14, 16), "...."); CHECK(strstr(fake_log, "RESUME") == NULL);
    ready_for_tap(); suspend_for(5000); CHECK_STR(SL(20, 10, 12, 14, 18), "...w"); // a swipe does wake it
    ready_for_tap(); suspend_for(5000); fake_usb_selected = false; CHECK(touch_is_tap(25, 25, 100));
}

/* ---- Hold ------------------------------------------------------------ */

static void ready_for_hold(void) { ready(); fake_tap[0] = KC_A; }
// A finger at this place, reported every 10 ms, with a round of the main loop each ms.
static void rest(int pos, int ms) {
    for (int i = 0; i < ms; i++) {
        if (i % 10 == 0) RX(0x66, (uint8_t)pos, 0x65);
        touch_bar_task();
        fake_advance(1);
    }
}
// The keys in the log since the last call.
static const char *keys(void) {
    static char out[4096];
    out[0] = 0;
    for (char *line = strtok(fake_log, "\n"); line; line = strtok(NULL, "\n")) {
        if (line[0] == 'D' || line[0] == 'U' || line[0] == 'K') strcat(strcat(out, out[0] ? " " : ""), line);
    }
    fake_log_clear();
    return out;
}
#define KEYS(want) CHECK_STR(keys(), want)
static void held(void) { ready_for_hold(); rest(25, 200); KEYS("DOWN 4"); }

static void test_hold_each_time(void) {
    static const int times[] = {100, 50, 75, 150, 200, 300, 500};
    for (int n = 0; n < 7; n++) {
        ready_for_hold(); via_set_layout_options_kb(HOLD(n) | 0xE0); // bits that mean nothing
        uint32_t first = fake_now;
        rest(25, times[n]); KEYS("");                    // the last round is one ms before
        rest(25, 1); KEYS("DOWN 4"); CHECK_INT(fake_key_time - first, times[n]);
        rest(25, 3000); KEYS("");
    }
}
// The last position of each rest() comes 10 ms before its end.
static void test_hold_end(void) {
    held(); uint32_t last = fake_now - 10;
    tick(40); KEYS(""); tick(1); KEYS("UP 4"); CHECK_INT(fake_key_time - last, 50);
    tick(1000); KEYS("");
    rest(25, 60); tick(60); KEYS("DOWN 4 UP 4"); // the next touch is a tap again
}
static void test_hold_never(void) {
    ready_for_hold(); via_set_layout_options_kb(NEVER);
    rest(25, 640); KEYS(""); tick(60); KEYS("DOWN 4 UP 4");
    rest(25, 5000); KEYS(""); tick(60); KEYS("");
}
static void test_hold_quick_taps(void) {
    for (int ms = 20; ms <= 50; ms += 10) {
        ready_for_hold(); CHECK(touch_is_tap(25, 25, ms)); CHECK(touch_is_tap(25, 25, ms)); // double tap
        CHECK(!touch_is_tap(25, 25, 10));
    }
}
// too short for a tap, but still going at the hold time
static void test_hold_not_under_20_ms(void) {
    ready_for_hold(); via_set_layout_options_kb(HOLD(1));
    rep(25); fake_advance(19); rep(25); tick(100); KEYS("");
    rep(25); fake_advance(20); rep(25); tick(100); KEYS("DOWN 4 UP 4");
}
static void test_hold_range(void) {
    static const int ranges[] = {7, 3, 5, 10};
    for (int n = 0; n < 4; n++) {
        ready_for_hold(); via_set_layout_options_kb((uint32_t)n);
        rest(20, 50); rest(20 + ranges[n], 100); KEYS("DOWN 4");
        ready_for_hold(); via_set_layout_options_kb((uint32_t)n);
        rest(20, 50); rest(21 + ranges[n], 500); rest(20, 500); tick(60); KEYS("");
        ready_for_hold(); via_set_layout_options_kb(NEVER | (uint32_t)n); CHECK(touch_is_tap(20, 20 + ranges[n], 100));
        ready_for_hold(); via_set_layout_options_kb(NEVER | (uint32_t)n); CHECK(!touch_is_tap(20, 21 + ranges[n], 100));
    }
}
static void test_hold_then_steps_on_its_layer(void) {
    ready_for_hold(); fake_tap[0] = MO(1); fake_tap[1] = KC_NO;
    rest(10, 101); KEYS("DOWN 5221"); layer_state = 1u << 1; // as QMK does
    rest(12, 20); rest(14, 20); rest(16, 20); rest(17, 20); KEYS(""); // at most 7: no steps, although the key is empty on this layer
    rest(19, 20); KEYS("KEY 70 KEY 0"); rest(21, 20); KEYS("KEY 70 KEY 0");
    tick(60); KEYS("UP 5221"); layer_state = 0;
    rest(10, 20); rest(12, 20); rest(14, 20); rest(18, 20); KEYS("KEY ea KEY 0"); tick(60); KEYS("");
}
static void test_hold_not_after_swipe(void) {
    ready_for_hold(); rest(10, 20); rest(12, 20); rest(14, 20); rest(18, 20); KEYS("KEY ea KEY 0");
    rest(18, 1000); tick(60); KEYS("");
    // the tap key is empty at the step and not later
    ready(); fake_tap[1] = KC_A; rest(10, 20); rest(12, 20); rest(14, 20); rest(16, 20); KEYS("KEY ea KEY 0");
    layer_state = 1u << 1; rest(16, 1000); tick(60); KEYS("");
}
static void test_hold_layer_at_its_start(void) {
    ready_for_hold(); fake_tap[1] = KC_B; rest(25, 50); layer_state = 1u << 1; rest(25, 100); KEYS("DOWN 5");
    layer_state = 0; tick(60); KEYS("UP 5");
    // empty at that moment: nothing later either
    ready_for_hold(); fake_tap[1] = KC_NO; layer_state = 1u << 1; rest(25, 150); layer_state = 0; rest(25, 500); tick(60); KEYS("");
}
static void test_hold_no_start(void) {
    ready_for_hold(); fake_enabled = false; rest(25, 300); fake_enabled = true; rest(25, 300); tick(60); KEYS("");
    ready_for_hold(); fake_suspended = true; rest(25, 300); tick(60); KEYS(""); CHECK(strstr(fake_log, "RESUME") == NULL);
    ready_for_hold(); fake_suspended = true; fake_usb_selected = false; rest(25, 300); KEYS("DOWN 4");
    ready_for_hold(); fake_keys_allowed = false; rest(25, 300); tick(60); KEYS("");
    ready_for_hold(); rest(0, 10); rest(5, 300); tick(60); KEYS("");
    fake_reset(); fake_now = 490; touch_bar_init(); fake_tap[0] = KC_A; rest(25, 500); tick(60); KEYS("");
}
// released in the next round, and the rest of the touch does nothing with the key
static void ends_at_once(void) {
    touch_bar_task(); KEYS("UP 4");
    fake_enabled = fake_keys_allowed = true; fake_suspended = false;
    rest(25, 500); tick(60); KEYS("");
    rest(25, 200); KEYS("DOWN 4");
}
static void test_hold_forced_end(void) {
    held(); fake_enabled = false; ends_at_once();
    held(); fake_suspended = true; ends_at_once();
    held(); fake_keys_allowed = false; ends_at_once();
    held(); CHECK(touch_bar_let_go()); ends_at_once();
    ready_for_hold(); CHECK(!touch_bar_let_go()); rest(25, 300); KEYS("DOWN 4"); // only a hold that is there
}
static void test_hold_bar_switched_off(void) {
    held(); touch_bar_toggle(); CHECK(strncmp(fake_log, "SET_ENABLED 0\nTX 80 FF 65\nUP 4\n", 31) == 0); KEYS("UP 4");
}
static void test_hold_sleep(void) {
    held(); touch_bar_sleep_prepare(); CHECK(strncmp(fake_log, "UP 4\nTX 80 0A 65", 16) == 0); KEYS("UP 4");
    tick(1000); KEYS("");
}
// a hold that would start while the bar's answer is waited for before sleep
static void test_hold_not_while_waiting_for_sleep(void) {
    ready_for_hold(); rest(25, 90); fake_keys_allowed = false;
    for (int i = 0; i < 1000; i += 10) RX_AT(fake_now + (uint32_t)i, 0x66, 25, 0x65);
    touch_bar_sleep_prepare(); KEYS("");
}
static void test_hold_settings_changed_meanwhile(void) {
    held(); via_set_layout_options_kb(NEVER); rest(25, 500); KEYS(""); tick(60); KEYS("UP 4");
}
// The same touch goes on after a press that takes long, so a macro doesn't start again and again.
static void test_hold_slow_press(void) {
    ready_for_hold(); fake_press_ms = 400; rest(25, 101); fake_press_ms = 0; KEYS("DOWN 4");
    rest(25, 1000); KEYS(""); tick(60); KEYS("UP 4");
}
// QMK reads the setting before touch_bar_init().
static void test_hold_setting_from_before_start(void) {
    fake_reset(); via_set_layout_options_kb(HOLD(5)); touch_bar_init(); fake_tap[0] = KC_A;
    rest(25, 300); KEYS(""); rest(25, 1); KEYS("DOWN 4");
}

/* ---- Start-up -------------------------------------------------------- */

static void test_start_on(void) { fake_reset(); touch_bar_init(); CHECK_STR(fake_log, "TX 80 00 65"); }
static void test_start_off(void) { fake_reset(); fake_enabled = false; touch_bar_init(); CHECK_STR(fake_log, "TX 80 FF 65"); }

/* ---- Parser, directly ------------------------------------------------ */

static void test_parser_direct(void) {
    tb_parser_t p = {0}; tb_frame_t f;
    CHECK(!tb_parser_feed(&p, 0x66, &f));
    CHECK(!tb_parser_feed(&p, 0x14, &f));
    CHECK(tb_parser_feed(&p, 0x0A, &f));
    CHECK(f.type == 0x66 && f.value == 0x14 && f.end == 0x0A);
}

#define RUN(fn) do { current = #fn; tests_run++; fn(); } while (0)

int main(void) {
    RUN(test_F1); RUN(test_F2); RUN(test_F3); RUN(test_F4); RUN(test_F5); RUN(test_F6); RUN(test_F7);
    RUN(test_F8); RUN(test_F9); RUN(test_F10); RUN(test_F11); RUN(test_F12); RUN(test_F14);
    RUN(test_F_second_byte_any); RUN(test_F_one_frame_per_round_any_type); RUN(test_F_dropped_bytes_dont_count);
    RUN(test_F_ack_end_must_be_0A_and_value_0D); RUN(test_parser_direct);
    RUN(test_C1); RUN(test_C2); RUN(test_C3); RUN(test_C4); RUN(test_C5_C6); RUN(test_C_half_frame_undisturbed);
    RUN(test_U16_off); RUN(test_U16_on); RUN(test_W_timeout_limit); RUN(test_W_repeats_while_waiting);
    RUN(test_W_handles_frames_while_waiting);
    RUN(test_S1); RUN(test_S2); RUN(test_S3); RUN(test_S4); RUN(test_S5); RUN(test_S6); RUN(test_S7); RUN(test_S8);
    RUN(test_S9); RUN(test_S10); RUN(test_S11); RUN(test_S12); RUN(test_S13); RUN(test_S14); RUN(test_S14b);
    RUN(test_S14c); RUN(test_S15); RUN(test_S16); RUN(test_S28_S29); RUN(test_S30_S31); RUN(test_S32); RUN(test_S33);
    RUN(test_S17); RUN(test_S18); RUN(test_S19); RUN(test_S20); RUN(test_S21); RUN(test_S22); RUN(test_S23);
    RUN(test_S24); RUN(test_S25); RUN(test_key_hold);
    RUN(test_knob_defaults); RUN(test_knob_other_key); RUN(test_knob_transparent); RUN(test_knob_none); RUN(test_knob_none_computer_asleep);
    RUN(test_tap_end_of_touch); RUN(test_tap_before_next_touch); RUN(test_tap_length); RUN(test_tap_range); RUN(test_tap_not_after_step);
    RUN(test_tap_start_up); RUN(test_tap_positions); RUN(test_tap_layer_at_the_end); RUN(test_tap_twice); RUN(test_tap_holds_back_steps);
    RUN(test_tap_off); RUN(test_tap_computer_asleep);
    RUN(test_hold_each_time); RUN(test_hold_end); RUN(test_hold_never); RUN(test_hold_quick_taps); RUN(test_hold_not_under_20_ms);
    RUN(test_hold_range); RUN(test_hold_then_steps_on_its_layer); RUN(test_hold_not_after_swipe); RUN(test_hold_layer_at_its_start);
    RUN(test_hold_no_start); RUN(test_hold_forced_end); RUN(test_hold_bar_switched_off); RUN(test_hold_sleep);
    RUN(test_hold_not_while_waiting_for_sleep); RUN(test_hold_settings_changed_meanwhile); RUN(test_hold_slow_press);
    RUN(test_hold_setting_from_before_start);
    RUN(test_U1_U2_U3); RUN(test_U4); RUN(test_U5); RUN(test_U6); RUN(test_U7); RUN(test_U8); RUN(test_U9);
    RUN(test_U_short_suspend_forgets_wake_time); RUN(test_U_P1);
    RUN(test_U10); RUN(test_U11); RUN(test_U11_dark_and_off); RUN(test_dark_same_position); RUN(test_off_same_position);
    RUN(test_dark_new_touch_zero); RUN(test_order_activity_after_wait); RUN(test_order_activity_after_key); RUN(test_U12_on); RUN(test_U12_off);
    RUN(test_U12_cable_out); RUN(test_U12_final); RUN(test_U13); RUN(test_U14_on); RUN(test_U14_off); RUN(test_U15);
    RUN(test_start_on); RUN(test_start_off);

    printf("%d tests, %d checks, %d failures\n", tests_run, checks, failures);
    return failures ? 1 : 0;
}
