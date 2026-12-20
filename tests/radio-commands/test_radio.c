// SPDX-License-Identifier: GPL-2.0-or-later
#include <stdio.h>
#include "quantum.h"
#include "uart.h"
#include "atomic_util.h"
#include "connection.h"
#include "module.h"
#include "smsg.h"

// ---- fake other parts ----
static conn_t cur = CONN_USB;
static bool   awake = true;

conn_t connection_current(void) { return cur; }
conn_t connection_last_wireless(void) { return CONN_BT1; }
void   connection_switch(conn_t from, conn_t to, bool pair) {
    (void)from; (void)pair;
    cur = to;
}
bool radio_awake(void) { return awake; }
void radio_host_state(bool host_awake) { (void)host_awake; }
void radio_wake_for_data(void) {}
bool radio_switching_off(void) { return false; }

// ---- fake radio_hw.c ----
static int thread_starts;
void       md_thread_start(void) { thread_starts++; }
void       md_read_serial(uint8_t *out) { memset(out, 0, MD_SERIAL_LEN); }
uint32_t   md_ident_random(uint32_t seed) { return seed; }

// ---- tiny harness ----
static int failures, tests;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define RUN(t) do { tests++; printf("%s\n", #t); t(); } while (0)

#define BYTES(...) (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__})

// ---- the queue, read straight out of the smsg ----
static int     qn;
static uint8_t qp[64][50];
static int     ql[64];

static void qdump(void) {
    uint8_t  b[64];
    uint32_t n;
    qn = 0;
    while ((n = smsg_peek(b)) != 0 && qn < 64) {
        memcpy(qp[qn], b, n);
        ql[qn++] = (int)n;
        smsg_pop();
    }
}

static bool pkt_is(int i, const uint8_t *e, size_t n) { return i < qn && (size_t)ql[i] == n && memcmp(qp[i], e, n) == 0; }
#define QPKT(i, ...) pkt_is(i, BYTES(__VA_ARGS__))

static void drain(void) { qdump(); }

// ---- starting points ----
// One pass of the radio thread, then one of the main loop.
static void pass(uint32_t t) {
    fake_clock_set(t);
    md_thread_pass();
    md_main_task();
}

// Triple pass at each ms from a to b, so repeats come out at their exact time.
static void run_ms(uint32_t a, uint32_t b) {
    for (uint32_t t = a; t <= b; t++) {
        pass(t);
        pass(t);
        pass(t);
    }
}

static void feed(const uint8_t *d, size_t n) { fake_uart_feed(d, (uint32_t)n); }
#define FEED(...) feed(BYTES(__VA_ARGS__))
static const uint8_t ACK[3] = {0x61, 0x0D, 0x0A};
static void answer(void) { feed(ACK, 3); }

// Start-up, with the first version question still queued.
static void begin_raw(conn_t c) {
    cur = c;
    awake = true;
    fake_clock_set(0);
    fake_uart_reset();
    md_init();
}

// Start-up, version known, queue empty, nothing sent.
static void begin(conn_t c) {
    begin_raw(c);
    drain();
    FEED(0x5D, 0x30, 0x8D);
    pass(0);
    drain();
    fake_uart_reset();
}

// Packets that went to the radio, acknowledgements left out.
static uint32_t sent_n(void) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < fake_tx_count(); i++) {
        if (!(fake_tx_len(i) == 3 && memcmp(fake_tx_data(i), ACK, 3) == 0)) n++;
    }
    return n;
}
static uint32_t sent_idx(uint32_t k) {
    for (uint32_t i = 0; i < fake_tx_count(); i++) {
        if (!(fake_tx_len(i) == 3 && memcmp(fake_tx_data(i), ACK, 3) == 0) && k-- == 0) return i;
    }
    return 0;
}
static uint32_t sent_time(uint32_t k) { return fake_tx_time(sent_idx(k)); }
static bool     sent_is(uint32_t k, const uint8_t *e, size_t n) {
    uint32_t i = sent_idx(k);
    return k < sent_n() && fake_tx_len(i) == n && memcmp(fake_tx_data(i), e, n) == 0;
}
#define SENT(k, ...) sent_is(k, BYTES(__VA_ARGS__))

static uint8_t cmd_for(int dev) {
    static const uint8_t c[] = {0x11, 0x31, 0x32, 0x33, 0x34, 0x35, 0x30};
    return c[dev];
}
static void select_dev(int dev) {
    md_send_devctrl(cmd_for(dev));
    drain();
}

// ---- checksum ----
static uint8_t sum_of(const uint8_t *in, uint32_t count, uint8_t *buf, size_t bufsize, uint32_t at) {
    memset(buf, 0x55, bufsize);
    memcpy(buf, in, count < bufsize ? count : bufsize);
    md_calc_check_sum(buf, count);
    return buf[at];
}

static void t_C1(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0xA6, 0x11), b, 8, 2)  == 0xB7 && b[0] == 0xA6 && b[1] == 0x11); }
static void t_C2(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0xA6, 0x70), b, 8, 2)  == 0x16); }
static void t_C3(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0xA6), b, 8, 1)  == 0xA6); }
static void t_C4(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0xFF, 0xFF, 0xFF), b, 8, 3)  == 0xFD); }
static void t_C5(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0x80, 0x80), b, 8, 2)  == 0x00); }
static void t_C6(void) { uint8_t b[8]; CHECK(sum_of(BYTES(0xA7, 0x80), b, 8, 2)  == 0x27); }
static void t_C7(void) { uint8_t b[8]; CHECK(sum_of(b, 0, b, 8, 0) == 0x00 && b[1] == 0x55); }
static void t_C8(void) {
    uint8_t b[4] = {1, 2, 3, 4};
    md_calc_check_sum(b, 2);
    CHECK(b[0] == 1 && b[1] == 2 && b[2] == 0x03 && b[3] == 0x04);
}
static void t_C9(void) {
    uint8_t b[260];
    memset(b, 0x55, sizeof b);
    for (int i = 0; i < 256; i++) b[i] = (uint8_t)i;
    b[256] = 0x05;
    md_calc_check_sum(b, 257);
    CHECK(b[257] == 0x85 && b[256] == 0x05 && b[258] == 0x55);
}

// ---- sending a command and the selected device ----
static void d_case(int before, uint8_t cmd, uint8_t sum, int after) {
    begin(CONN_USB);
    select_dev(before);
    CHECK(md_selected_device() == before);
    md_send_devctrl(cmd);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA6, cmd, sum));
    CHECK(md_selected_device() == after);
}
static void t_D1(void)  { d_case(6, 0x11, 0xB7, 0); }
static void t_D2(void)  { d_case(0, 0x30, 0xD6, 6); }
static void t_D3(void)  { d_case(0, 0x31, 0xD7, 1); }
static void t_D4(void)  { d_case(0, 0x32, 0xD8, 2); }
static void t_D5(void)  { d_case(0, 0x33, 0xD9, 3); }
static void t_D6(void)  { d_case(0, 0x34, 0xDA, 4); }
static void t_D7(void)  { d_case(0, 0x35, 0xDB, 5); }
static void t_D8(void)  { d_case(3, 0x51, 0xF7, 3); }
static void t_D9(void)  { d_case(3, 0x52, 0xF8, 3); }
static void t_D10(void) { d_case(3, 0x53, 0xF9, 3); }
static void t_D11(void) { d_case(3, 0x62, 0x08, 3); }
static void t_D12(void) { d_case(3, 0x70, 0x16, 3); }
static void t_D13(void) { d_case(1, 0x9E, 0x44, 1); }
static void t_D14(void) { d_case(6, 0xFF, 0xA5, 6); }
static void t_D15(void) { d_case(3, 0x00, 0xA6, 3); }
static void t_D16(void) { d_case(3, 0x10, 0xB6, 3); }
static void t_D17(void) { d_case(3, 0x12, 0xB8, 3); }
static void t_D18(void) { d_case(3, 0x2F, 0xD5, 3); }
static void t_D19(void) { d_case(3, 0x36, 0xDC, 3); }
static void t_D20(void) { d_case(1, 0x31, 0xD7, 1); }

static void t_D21(void) {
    int bad = 0;
    begin(CONN_USB);
    for (int dev = 0; dev < 7; dev++) {
        for (int cmd = 0; cmd < 256; cmd++) {
            int after = dev;
            for (int d = 0; d < 7; d++) {
                if (cmd == cmd_for(d)) after = d;
            }
            select_dev(dev);
            md_send_devctrl((uint8_t)cmd);
            qdump();
            if (qn != 1 || !QPKT(0, 0xA6, (uint8_t)cmd, (uint8_t)(0xA6 + cmd)) || md_selected_device() != after) bad++;
        }
    }
    CHECK(bad == 0);
}

static void t_S1(void) { begin_raw(CONN_USB); CHECK(md_selected_device() == 0); }
static void X_thread_started_once_by_init(void) {
    thread_starts = 0;
    begin_raw(CONN_USB);
    CHECK(thread_starts == 1);
}
static void t_S2(void) { begin_raw(CONN_USB); qdump(); CHECK(qn == 1 && QPKT(0, 0xA6, 0x70, 0x16)); }

static void t_Q1(void) {
    begin(CONN_USB);
    for (int i = 0; i < 39; i++) md_send_devctrl(0x31);
    md_send_devctrl(0x30);
    qdump();
    CHECK(qn == 39);
    for (int i = 0; i < qn; i++) CHECK(QPKT(i, 0xA6, 0x31, 0xD7));
    CHECK(md_selected_device() == 6);
}
static void t_Q2(void) {
    begin(CONN_USB);
    md_send_devctrl(0x31); md_send_devctrl(0x52); md_send_devctrl(0x51);
    qdump();
    CHECK(qn == 3 && QPKT(0, 0xA6, 0x31, 0xD7) && QPKT(1, 0xA6, 0x52, 0xF8) && QPKT(2, 0xA6, 0x51, 0xF7));
}
static void t_Q3(void) {
    begin(CONN_USB);
    md_send_devctrl(0x11); md_send_devctrl(0x11);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA6, 0x11, 0xB7) && QPKT(1, 0xA6, 0x11, 0xB7));
}
static void t_Q4(void) {
    uint8_t b[80];
    int     ok[5];
    const int lens[5] = {49, 50, 67, 68, 0};
    begin(CONN_USB);
    for (int i = 0; i < 80; i++) b[i] = (uint8_t)i;
    for (int i = 0; i < 5; i++) ok[i] = md_queue_packet(b, (uint32_t)lens[i]);
    qdump();
    CHECK(ok[0] && !ok[1] && !ok[2] && !ok[3] && !ok[4]);
    CHECK(qn == 1 && ql[0] == 50);
}

// ---- on the wire ----
static void t_W1(void) {
    begin(CONN_USB);
    md_send_devctrl(0x31); md_send_devctrl(0x52);
    pass(0);
    CHECK(sent_n() == 1 && SENT(0, 0xA6, 0x31, 0xD7));
    answer();
    pass(1);
    CHECK(sent_n() == 1);
    pass(2);
    CHECK(sent_n() == 2 && SENT(1, 0xA6, 0x52, 0xF8));
}
static void silent_case(uint8_t cmd, uint8_t sum, uint32_t times) {
    begin(CONN_USB);
    md_send_devctrl(cmd);
    run_ms(0, 2000);
    CHECK(sent_n() == times);
    for (uint32_t i = 0; i < sent_n(); i++) {
        CHECK(SENT(i, 0xA6, cmd, sum));
        CHECK(sent_time(i) == 11 * i);
    }
}
static void t_W2(void) { silent_case(0x31, 0xD7, 41); }
static void t_W3(void) { silent_case(0x70, 0x16, 41); }
static void t_W4(void) { silent_case(0x53, 0xF9, 2); }
static void t_W5(void) {
    begin(CONN_USB);
    md_send_devctrl(0x31);
    pass(0); pass(10); pass(11); pass(11); pass(11);
    CHECK(sent_n() == 2 && sent_time(0) == 0 && sent_time(1) == 11);
}
static void t_W6(void) {
    begin_raw(CONN_USB);
    run_ms(0, 8000);
    CHECK(sent_n() == 451);
    for (uint32_t i = 0; i < sent_n(); i++) {
        CHECK(SENT(i, 0xA6, 0x70, 0x16));
        CHECK(sent_time(i) == 11 * i);
    }
    CHECK(sent_time(450) / 1000 == 4);
}

// ---- questions to the radio ----
static void t_N1(void) {
    begin_raw(CONN_USB);
    drain();
    CHECK(!md_inquire_bat());
    qdump();
    CHECK(qn == 0);
}
static void t_N2(void) {
    begin(CONN_USB);
    md_send_devctrl(0x11);
    CHECK(md_inquire_bat());
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA6, 0x11, 0xB7) && QPKT(1, 0xA6, 0x53, 0xF9));
}
static void t_N3(void) {
    begin(CONN_USB);
    for (int i = 0; i < 39; i++) md_send_devctrl(0x11);
    CHECK(!md_inquire_bat());
    qdump();
    CHECK(qn == 39);
    for (int i = 0; i < qn; i++) CHECK(QPKT(i, 0xA6, 0x11, 0xB7));
}

// A choice as the connection part makes it, without the saving in between.
static void choose_devs(uint8_t devs, bool pair) {
    md_devs_change(devs, pair);
    md_devs_chosen(devs);
}

// ---- name packets and the last packet ----
static void choose(uint8_t dev, bool pair) {
    choose_devs(dev, pair);
    qdump();
}
static const uint8_t NAME1[] = {0xA9, 0x0F, 0x46, 0x6C, 0x6F, 0x77, 0x32, 0x2D, 0x36, 0x38, 0x40, 0x4C, 0x6F, 0x66, 0x72, 0x65, 0x65, 0xBA};
static const uint8_t NAME4[] = {0xA9, 0x10, 0x46, 0x6C, 0x6F, 0x77, 0x32, 0x40, 0x4C, 0x6F, 0x66, 0x72, 0x65, 0x65, 0x20, 0x42, 0x54, 0x34, 0x0A};

static void t_N4(void) {
    begin(CONN_USB);
    choose(DEVS_BT1, false);
    CHECK(qn == 2 && QPKT(0, 0xA6, 0x31, 0xD7));
}
static void t_N5(void) {
    begin(CONN_USB);
    choose(DEVS_BT1, true);
    CHECK(qn == 5 && QPKT(0, 0xA6, 0x31, 0xD7) && QPKT(1, 0xA6, 0x52, 0xF8) && pkt_is(2, NAME1, sizeof NAME1) && QPKT(3, 0xA6, 0x51, 0xF7));
}
static void t_N5_name_does_not_depend_on_previous(void) {
    begin(CONN_BT3);
    choose(DEVS_BT1, true);
    CHECK(qn == 5 && pkt_is(2, NAME1, sizeof NAME1));
    begin(CONN_24G);
    choose(DEVS_BT2, true);
    CHECK(qn == 5 && QPKT(0, 0xA6, 0x32, 0xD8) && pkt_is(2, NAME1, sizeof NAME1));
    choose(DEVS_BT3, true);
    CHECK(qn == 5 && pkt_is(2, NAME1, sizeof NAME1));
}
static void t_N6(void) {
    begin(CONN_BT1);
    choose(DEVS_USB, false);
    CHECK(qn == 1 && QPKT(0, 0xA6, 0x11, 0xB7));
    choose(DEVS_USB, true);
    CHECK(qn == 1 && QPKT(0, 0xA6, 0x11, 0xB7));
}
static void t_N7(void) { begin(CONN_USB); choose(DEVS_BT1, false); CHECK(QPKT(qn - 1, 0xA6, 0x9E, 0x44)); choose(DEVS_BT1, true); CHECK(QPKT(qn - 1, 0xA6, 0x9E, 0x44)); }
static void t_N8(void) { begin(CONN_USB); choose(DEVS_BT5, false); CHECK(QPKT(qn - 1, 0xA6, 0x9E, 0x44)); choose(DEVS_BT5, true); CHECK(QPKT(qn - 1, 0xA6, 0x9E, 0x44)); }
static void t_N9(void) { begin(CONN_USB); choose(DEVS_2G4, false); CHECK(qn == 2 && QPKT(0, 0xA6, 0x30, 0xD6) && QPKT(1, 0xA6, 0xFF, 0xA5)); }

static const uint8_t TXT_MAN[]  = {0xAB, 0x02, 0x20, 0x00, 0xCD};
static const uint8_t TXT_PROD[] = {0xAC, 0x18, 0x46, 0x00, 0x6C, 0x00, 0x6F, 0x00, 0x77, 0x00, 0x32, 0x00, 0x40, 0x00, 0x4C, 0x00,
                                   0x6F, 0x00, 0x66, 0x00, 0x72, 0x00, 0x65, 0x00, 0x65, 0x00, 0x2B};
static void pair_24g(uint8_t version) {
    begin(CONN_USB);
    if (version) {
        FEED(0x5D, version, (uint8_t)(0x5D + version));
        pass(0);
    }
    choose(DEVS_2G4, true);
    CHECK(qn == 7);
    CHECK(QPKT(0, 0xA6, 0x30, 0xD6) && pkt_is(1, TXT_MAN, sizeof TXT_MAN) && pkt_is(2, TXT_PROD, sizeof TXT_PROD));
    CHECK(QPKT(3, 0xAD, 0x8D, 0x38, 0x01, 0x00, 0x73) && QPKT(4, 0xA6, 0x52, 0xF8) && QPKT(5, 0xA6, 0x51, 0xF7));
    CHECK(QPKT(6, 0xA6, 0xFF, 0xA5));
}
static void t_N14(void) { pair_24g(0x00); }
static void t_N15(void) { pair_24g(0x30); }
static void t_N16(void) {
    begin(CONN_USB);
    choose(DEVS_BT4, true);
    CHECK(qn == 5 && QPKT(0, 0xA6, 0x34, 0xDA) && QPKT(1, 0xA6, 0x52, 0xF8) && pkt_is(2, NAME4, sizeof NAME4) && QPKT(3, 0xA6, 0x51, 0xF7));
}

// ---- whose state is it ----
static void t_N10(void) {
    begin(CONN_BT1);
    md_send_devctrl(0x31);
    pass(0);
    answer();
    pass(1);
    pass(2);
    FEED(0x5B, 0x32, 0x8D);
    pass(3);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED);
}
static void t_N11(void) {
    begin(CONN_BT1);
    md_send_devctrl(0x31);
    pass(0);
    cur = CONN_BT2;
    md_send_devctrl(0x32);  // waits behind the first one
    FEED(0x5B, 0x32, 0x8D);
    pass(1);
    CHECK(sent_n() == 1);
    CHECK(*md_getp_state() != MD_STATE_CONNECTED);
}
static void t_N12(void) {
    begin(CONN_BT1);
    md_send_devctrl(0x62);
    pass(0);
    answer();
    pass(1);
    pass(2);
    FEED(0x5B, 0x32, 0x8D);
    pass(3);
    CHECK(*md_getp_state() != MD_STATE_CONNECTED);
}
static void t_N13(void) {
    begin(CONN_USB);
    md_send_devctrl(0x11);
    pass(0);
    answer();
    pass(1);
    pass(2);
    FEED(0x5B, 0x32, 0x8D);
    pass(3);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED);
}

// ---- rules given in words ----

// Send one command, answered, with time moving on from t. Returns the next free ms.
static uint32_t send_answered(uint8_t cmd, uint32_t t) {
    md_send_devctrl(cmd);
    for (uint32_t end = t + 100; t < end; t++) {
        answer();
        pass(t);
    }
    return t;
}
static void usb_command_case(bool back) {
    begin(CONN_BT1);
    uint32_t t = send_answered(0x31, 0);
    cur        = CONN_USB;
    t          = send_answered(0x32, t);
    FEED(0x5B, 0x32, 0x8D);
    pass(t++);
    CHECK(*md_getp_state() == MD_STATE_NONE);
    if (back) {
        cur = CONN_BT1;
        FEED(0x5B, 0x32, 0x8D);
        pass(t++);
        CHECK(*md_getp_state() == MD_STATE_CONNECTED);
    }
}
static void X_usb_is_never_noted(void) { usb_command_case(false); }
static void X_report_counts_again_back_on_noted(void) { usb_command_case(true); }

static void X_report_waits_5ms(void) {
    uint8_t kb[8] = {0};
    begin(CONN_USB);
    md_send_kb(kb);
    run_ms(0, 30);
    CHECK(sent_n() >= 2 && sent_time(0) == 0 && sent_time(1) == 6);
}
static void X_command_waits_10ms(void) {
    begin(CONN_USB);
    md_send_devctrl(0x31);
    pass(0); pass(10);
    CHECK(sent_n() == 1);
    pass(11); pass(11); pass(11);
    CHECK(sent_n() == 2);
}
static void X_version_asked_again_up_to_ten_times(void) {
    begin_raw(CONN_USB);
    run_ms(0, 8000);
    CHECK(sent_n() == 451);  // 11 questions of 41
}
static void X_version_stops_when_known(void) {
    begin_raw(CONN_USB);
    pass(0);
    answer();
    FEED(0x5D, 0x30, 0x8D);
    pass(1);
    pass(2);
    pass(3);
    run_ms(4, 100);
    CHECK(sent_n() == 1 && md_get_version() == 0x30);
}
static void X_battery_every_second_when_wireless_and_awake(void) {
    begin(CONN_BT1);
    for (uint32_t t = 0; t < 1000; t += 10) pass(t);
    CHECK(sent_n() == 0);
    pass(1000);  // queued in this pass, sent in the next
    pass(1001);
    CHECK(sent_n() == 1 && SENT(0, 0xA6, 0x53, 0xF9));
    answer();
    pass(1002);
    pass(1003);
    for (uint32_t t = 1004; t < 2000; t += 10) pass(t);
    CHECK(sent_n() == 1);
    pass(2001);
    pass(2002);
    CHECK(sent_n() == 2);
}
static void X_battery_first_at_1000_on_the_clock(void) {
    begin_raw(CONN_BT1);
    fake_clock_set(150);
    md_init(); // the start-up work took a while
    drain();
    FEED(0x5D, 0x30, 0x8D);
    pass(150);
    drain();
    fake_uart_reset();
    pass(999);
    pass(999);
    CHECK(sent_n() == 0);
    pass(1000); // queued in this pass, sent in the next
    pass(1001);
    CHECK(sent_n() == 1 && SENT(0, 0xA6, 0x53, 0xF9));
}
static void X_battery_not_when_asleep_or_usb(void) {
    begin(CONN_BT1);
    awake = false;
    pass(1500);
    pass(1501);
    CHECK(sent_n() == 0);
    awake = true;
    cur   = CONN_USB;
    pass(1502);
    CHECK(sent_n() == 0);
}
static void X_battery_refused_is_tried_again_at_once(void) {
    begin_raw(CONN_BT1);
    drain();
    pass(1000);  // version unknown: the task asks for it, the battery question is refused
    pass(1001);
    CHECK(sent_n() == 1 && SENT(0, 0xA6, 0x70, 0x16));
    FEED(0x5D, 0x30, 0x8D);
    answer();
    pass(1002);
    pass(1003);
    pass(1004);
    pass(1005);
    CHECK(sent_n() >= 2 && SENT(1, 0xA6, 0x53, 0xF9));
}
static void X_name_packet_sizes(void) {
    begin(CONN_USB);
    md_send_devinfo("abc");
    md_send_devinfo("0123456789012345678");  // 19 characters: refused
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA9, 0x03, 'a', 'b', 'c', (uint8_t)(0xA9 + 3 + 'a' + 'b' + 'c')));
}

int main(void) {
    RUN(t_C1); RUN(t_C2); RUN(t_C3); RUN(t_C4); RUN(t_C5); RUN(t_C6); RUN(t_C7); RUN(t_C8); RUN(t_C9);
    RUN(t_D1); RUN(t_D2); RUN(t_D3); RUN(t_D4); RUN(t_D5); RUN(t_D6); RUN(t_D7); RUN(t_D8); RUN(t_D9); RUN(t_D10);
    RUN(t_D11); RUN(t_D12); RUN(t_D13); RUN(t_D14); RUN(t_D15); RUN(t_D16); RUN(t_D17); RUN(t_D18); RUN(t_D19);
    RUN(t_D20); RUN(t_D21);
    RUN(t_S1); RUN(t_S2);
    RUN(t_Q1); RUN(t_Q2); RUN(t_Q3); RUN(t_Q4);
    RUN(t_W1); RUN(t_W2); RUN(t_W3); RUN(t_W4); RUN(t_W5); RUN(t_W6);
    RUN(t_N1); RUN(t_N2); RUN(t_N3); RUN(t_N4); RUN(t_N5); RUN(t_N6); RUN(t_N7); RUN(t_N8); RUN(t_N9);
    RUN(t_N10); RUN(t_N11); RUN(t_N12); RUN(t_N13); RUN(t_N14); RUN(t_N15); RUN(t_N16);
    RUN(t_N5_name_does_not_depend_on_previous);
    RUN(X_usb_is_never_noted); RUN(X_report_counts_again_back_on_noted);
    RUN(X_report_waits_5ms); RUN(X_command_waits_10ms);
    RUN(X_version_asked_again_up_to_ten_times); RUN(X_version_stops_when_known);
    RUN(X_battery_every_second_when_wireless_and_awake); RUN(X_battery_not_when_asleep_or_usb); RUN(X_battery_first_at_1000_on_the_clock);
    RUN(X_battery_refused_is_tried_again_at_once); RUN(X_name_packet_sizes); RUN(X_thread_started_once_by_init);
    CHECK(fake_lock_depth == 0 && fake_lock_errors == 0); // nothing was sent with the queue locked
    printf("%d tests, %d failures\n", tests, failures);
    return failures ? 1 : 0;
}
