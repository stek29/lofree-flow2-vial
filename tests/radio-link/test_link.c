// SPDX-License-Identifier: GPL-2.0-or-later
// Tests for the radio link: packets from the radio, VIA data, reports. A test is
// named t_<Id>; the letter groups cases that belong together. X_ tests cover general rules.
#include <stdio.h>
#include "quantum.h"
#include "uart.h"
#include "atomic_util.h"
#include "connection.h"
#include "module.h"
#include "smsg.h"
#include "host.h"
#include "raw_hid.h"
#include "radio_driver.h"
#include "ch.h"

// ---- the other parts, as small fakes ----
static conn_t cur = CONN_USB;
static bool   awake = true;
static bool   switching_off;
static int    host_calls;
static bool   host_last;
static int    wake_calls;

conn_t connection_current(void) { return cur; }
conn_t connection_last_wireless(void) { return CONN_BT1; }
void   connection_switch(conn_t from, conn_t to, bool pair) {
    (void)from; (void)pair;
    cur = to;
}
bool radio_awake(void) { return awake; }
void radio_host_state(bool host_awake) { host_calls++; host_last = host_awake; }
void radio_wake_for_data(void) { wake_calls++; }
bool radio_switching_off(void) { return switching_off; }

// A choice as the connection part makes it, without the saving in between.
static void choose_devs(uint8_t devs, bool pair) {
    md_devs_change(devs, pair);
    md_devs_chosen(devs);
}

// ---- radio_hw.c: its functions are built as real_..., see the Makefile ----
void     real_thread_start(void);
uint32_t real_ident_random(uint32_t seed);

static int     thread_starts;
static int64_t forced_random = -1; // -1: the real numbers

void md_thread_start(void) { thread_starts++; }
void md_read_serial(uint8_t *out) {
    for (uint8_t i = 0; i < MD_SERIAL_LEN; i++) out[i] = (uint8_t)(i + 1);
}
uint32_t md_ident_random(uint32_t seed) { return forced_random >= 0 ? (uint32_t)forced_random : real_ident_random(seed); }

// VIA, as the ordinary handler answers: the protocol version, and "0B" which stock answers with 01.
static int     via_count;
static uint8_t via_len;
static uint8_t via_data[64];
static uint8_t via_log[16]; // the first byte of each
static int     via_log_n;

void raw_hid_receive(uint8_t *data, uint8_t length) {
    via_count++;
    via_len = length;
    if (via_log_n < 16) via_log[via_log_n++] = data[0];
    memcpy(via_data, data, length);
    if (data[0] == 0x01) {
        data[1] = 0x00;
        data[2] = 0x0C;
    } else if (data[0] == 0x0B) {
        data[1] = 0x01;
    }
    raw_hid_send(data, length);
}

// What the USB driver would be given.
static int     usb_count;
static uint8_t usb_data[32];
static void    usb_raw(uint8_t *data, uint8_t length) {
    usb_count++;
    memcpy(usb_data, data, length);
}
static host_driver_t usb_driver = {.send_raw_hid = usb_raw};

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

// ---- passes and time ----
// One pass of the radio thread, then one of the main loop.
static void pass(uint32_t t) {
    fake_clock_set(t);
    md_thread_pass();
    md_main_task();
}

// Three passes at each ms, so a repeat comes out at the ms it is due.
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
    cur           = c;
    awake         = true;
    switching_off = false;
    host_calls    = 0;
    wake_calls    = 0;
    via_count     = 0;
    via_log_n     = 0;
    thread_starts = 0;
    forced_random = -1;
    usb_count     = 0;
    fake_clock_set(0);
    fake_uart_reset();
    md_init();
    host_set_driver(conn_is_wireless(c) ? &radio_host_driver : &usb_driver);
}

// Start-up, version known, queue empty, nothing sent. The reports start fresh as well.
static void begin(conn_t c) {
    begin_raw(c);
    drain();
    FEED(0x5D, 0x30, 0x8D);
    pass(0);
    drain();
    radio_host_driver.send_nkro(NULL);
    drain();
    fake_uart_reset();
}

// Packets that went to the radio, acknowledgements left out.
static bool is_ack(uint32_t i) { return fake_tx_len(i) == 3 && memcmp(fake_tx_data(i), ACK, 3) == 0; }
static uint32_t acks(void) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < fake_tx_count(); i++) n += is_ack(i);
    return n;
}
static uint32_t sent_n(void) { return fake_tx_count() - acks(); }
static uint32_t sent_idx(uint32_t k) {
    for (uint32_t i = 0; i < fake_tx_count(); i++) {
        if (!is_ack(i) && k-- == 0) return i;
    }
    return 0;
}
static uint32_t sent_time(uint32_t k) { return fake_tx_time(sent_idx(k)); }
static bool     sent_is(uint32_t k, const uint8_t *e, size_t n) {
    uint32_t i = sent_idx(k);
    return k < sent_n() && fake_tx_len(i) == n && memcmp(fake_tx_data(i), e, n) == 0;
}
#define SENT(k, ...) sent_is(k, BYTES(__VA_ARGS__))
// How many packets with this first byte went out.
static uint32_t sent_first(uint8_t first) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < fake_tx_count(); i++) n += !is_ack(i) && fake_tx_data(i)[0] == first;
    return n;
}

static void fill_queue(void) {
    for (int i = 0; i < 39; i++) md_send_devctrl(0x31);
}

// ---- reports ----
static void kb(uint8_t mods, const uint8_t *keys, size_t n) {
    report_keyboard_t r = {.mods = mods};
    for (size_t i = 0; i < n && i < 6; i++) r.keys[i] = keys[i];
    radio_host_driver.send_keyboard(&r);
}
#define KB(mods, ...) kb(mods, (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

static void nk(uint8_t mods, const uint8_t *keys, size_t n) {
    report_nkro_t r = {.report_id = REPORT_ID_NKRO, .mods = mods};
    for (size_t i = 0; i < n; i++) r.bits[keys[i] >> 3] |= (uint8_t)(1 << (keys[i] & 7));
    radio_host_driver.send_nkro(&r);
}
#define NK(mods, ...) nk(mods, (const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
#define NK_NONE() nk(0, NULL, 0)

static void extra(uint8_t id, uint16_t usage) {
    report_extra_t r = {.report_id = id, .usage = usage};
    radio_host_driver.send_extra(&r);
}

enum { KA = 0x04, KB, KC, KD, KE, KF, KG, KH, KI };

// A packet with its sum, for what the radio sends.
static size_t with_sum(uint8_t *out, const uint8_t *in, size_t n) {
    uint8_t s = 0;
    memcpy(out, in, n);
    for (size_t i = 0; i < n; i++) s = (uint8_t)(s + in[i]);
    out[n] = s;
    return n + 1;
}
static void feed_with_sum(const uint8_t *in, size_t n) {
    uint8_t buf[300];
    size_t  m = with_sum(buf, in, n);
    feed(buf, m);
}
#define FEEDS(...) feed_with_sum(BYTES(__VA_ARGS__))

// VIA data from the radio: AF 60 length data sum. The data is `n` bytes, the first ones from `head`.
static void feed_via(uint8_t length, const uint8_t *head, size_t head_n) {
    uint8_t buf[300] = {0xAF, 0x60, length};
    memcpy(&buf[3], head, head_n);
    feed_with_sum(buf, (size_t)length + 3);
}
#define FEED_VIA(length, ...) feed_via(length, BYTES(__VA_ARGS__))

// The reply of the protocol version question as the keyboard queues it.
static const uint8_t VIA_REPLY[36] = {0xAF, 0x61, 0x20, 0x01, 0x00, 0x0C, [35] = 0x3D};

// ============================ receiving ============================
static void t_R1(void) {
    begin_raw(CONN_BT1);
    CHECK(*md_getp_state() == MD_STATE_NONE && *md_getp_indicator() == 0 && md_get_version() == 0);
    CHECK(*md_getp_bat() == 100 && *md_getp_bat2() == 100);
}
static void t_R2(void) {
    begin(CONN_BT1);
    FEED(0x5C, 0x50, 0xAC);
    pass(1);
    CHECK(fake_tx_count() == 1 && is_ack(0) && *md_getp_bat() == 80);
}
static void t_R3(void) {
    begin(CONN_BT1);
    begin_raw(CONN_BT1);
    drain();
    fake_uart_reset();
    FEED(0x5D, 0x30, 0x8D);
    pass(1);
    CHECK(fake_tx_count() >= 1 && is_ack(0) && md_get_version() == 0x30);
}
static void t_R4(void) {
    begin(CONN_BT2);
    FEED(0x5E, 0x55, 0xB3);
    pass(1);
    CHECK(fake_tx_count() == 1 && is_ack(0) && *md_getp_bat2() == 85 && *md_getp_bat() == 100);
}
static void t_R5(void) {
    begin(CONN_24G);
    FEED(0x5A, 0x02, 0x5C);
    pass(1);
    CHECK(fake_tx_count() == 1 && is_ack(0) && *md_getp_indicator() == 0x02);
}
static void t_R6(void) {
    for (int v = 0; v < 256; v++) {
        begin(CONN_USB);
        FEEDS(0x5B, (uint8_t)v);
        pass(1);
        uint8_t want = MD_STATE_NONE;
        switch (v) {
            case 0x31: want = MD_STATE_PAIRING; break;
            case 0x32: want = MD_STATE_CONNECTED; break;
            case 0x33: want = MD_STATE_DISCONNECTED; break;
            case 0x37: want = MD_STATE_UNPAIRED; break;
            case 0x36: want = MD_STATE_REJECT; break;
            default: break;
        }
        CHECK(acks() == 1 && fake_tx_count() == 1);
        CHECK(*md_getp_state() == want);
        if (failures) {
            printf("  at value %02X\n", v);
            break;
        }
    }
}
static void t_R7(void) {
    begin(CONN_BT1); // nothing was selected on the wire, so the noted connection is USB
    FEED(0x5B, 0x32, 0x8D);
    pass(1);
    CHECK(*md_getp_state() == MD_STATE_NONE && acks() == 1);
}
static void t_R8(void) {
    begin(CONN_BT1);
    FEED(0x5C, 0x50, 0xAD, 0x5C, 0x50, 0xAC);
    pass(1);
    CHECK(acks() == 1 && fake_tx_count() == 1 && *md_getp_bat() == 80);
    // the wrong sum alone
    begin(CONN_BT1);
    FEED(0x5C, 0x50, 0xAD);
    pass(1);
    CHECK(fake_tx_count() == 0 && *md_getp_bat() == 100);
}
static void t_R9(void) {
    begin(CONN_BT1);
    FEED(0x00, 0xFF, 0x5F, 0x62, 0xA6, 0x5C, 0x50, 0xAC);
    pass(1);
    CHECK(acks() == 1 && fake_tx_count() == 1 && *md_getp_bat() == 80);
}
static void t_R10(void) {
    begin(CONN_BT1);
    FEED(0x5C);
    pass(1);
    FEED(0x50);
    pass(2);
    CHECK(fake_tx_count() == 0);
    FEED(0xAC);
    pass(3);
    CHECK(acks() == 1 && fake_tx_count() == 1 && *md_getp_bat() == 80);
}
// Differs on purpose: half a packet is given up after more than 5 ms, so the next one is read whole.
static void t_R11(void) {
    begin(CONN_BT1);
    FEED(0x5C);
    pass(1);
    pass(100); // no byte waiting and more than 5 ms: given up
    FEED(0x5C, 0x50, 0xAC);
    pass(60001);
    CHECK(acks() == 1 && *md_getp_bat() == 80);
    FEED(0x5C, 0x50, 0xAC);
    pass(60002);
    CHECK(acks() == 2);
}
static void t_R12(void) {
    begin(CONN_BT1);
    FEED(0x5C, 0x50, 0xAC, 0x5D, 0x30, 0x8D);
    pass(1);
    CHECK(acks() == 2 && fake_tx_count() == 2 && *md_getp_bat() == 80 && md_get_version() == 0x30);
}
static void t_R13(void) {
    begin(CONN_BT1);
    FEED(0x61, 0x0D, 0x0A, 0x5C, 0x50, 0xAC);
    pass(1);
    CHECK(fake_tx_count() == 0 && *md_getp_bat() == 100);
    pass(2);
    CHECK(acks() == 1 && *md_getp_bat() == 80);
}
static void t_R14(void) {
    begin(CONN_BT1);
    FEED(0x61, 0x0D, 0x6E);
    pass(1);
    CHECK(acks() == 1 && fake_tx_count() == 1 && *md_getp_bat() == 100);
}
static void t_R15(void) {
    begin(CONN_USB);
    md_send_devctrl(0x31);
    pass(0);
    CHECK(SENT(0, 0xA6, 0x31, 0xD7) && sent_n() == 1);
    answer();
    pass(11); // the pass that stops waiting: the answer comes too late
    CHECK(sent_n() == 1);
    pass(12);
    pass(13);
    CHECK(sent_n() == 2 && SENT(1, 0xA6, 0x31, 0xD7) && sent_time(1) == 13);
}
static void t_R16(void) {
    static const uint8_t leds[6] = {0, 0, 2, 0, 0, 0};
    begin(CONN_BT1);
    FEED(0x5A, 0x02, 0x5C);
    pass(1);
    for (uint8_t s = 0; s <= 5; s++) {
        *md_getp_state() = s;
        CHECK(radio_host_driver.keyboard_leds() == leds[s]);
    }
}

// Connected on Bluetooth 1 with LEDs 02.
static void connected_on(conn_t c, uint8_t devs) {
    begin(c);
    choose_devs(devs, false);
    pass(0);
    drain();
    FEEDS(0x5B, 0x32);
    FEEDS(0x5A, 0x02);
    pass(1);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED && radio_host_driver.keyboard_leds() == 0x02);
    fake_uart_reset();
}
static void t_R17(void) {
    connected_on(CONN_BT1, DEVS_BT1);
    cur = CONN_BT2;
    choose_devs(DEVS_BT2, false);
    CHECK(*md_getp_state() == MD_STATE_DISCONNECTED && radio_host_driver.keyboard_leds() == 0);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA6, 0x32, 0xD8) && QPKT(1, 0xA6, 0x9E, 0x44));
}
static void t_R18(void) {
    connected_on(CONN_BT1, DEVS_BT1);
    choose_devs(DEVS_BT1, false);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED && radio_host_driver.keyboard_leds() == 0x02);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA6, 0x31, 0xD7) && QPKT(1, 0xA6, 0x9E, 0x44));
}
static void t_R19(void) {
    connected_on(CONN_BT1, DEVS_BT1);
    choose_devs(DEVS_BT1, true);
    CHECK(*md_getp_state() == MD_STATE_DISCONNECTED && radio_host_driver.keyboard_leds() == 0);
    qdump();
    CHECK(qn == 5 && QPKT(0, 0xA6, 0x31, 0xD7) && QPKT(1, 0xA6, 0x52, 0xF8) && QPKT(4, 0xA6, 0x9E, 0x44));
}

// ---- host asleep or awake: the packet is answered and the power part is told ----
static void host_packet(uint8_t value, conn_t c, bool expect_awake) {
    begin(c);
    FEEDS(0x60, value);
    pass(1);
    CHECK(acks() == 1 && host_calls == 1 && host_last == expect_awake);
}
static void t_H1(void) { host_packet(0x00, CONN_BT1, false); }
static void t_H2(void) { awake = false; host_packet(0x00, CONN_BT1, false); }
static void t_H3(void) { host_packet(0x01, CONN_BT1, true); }
static void t_H4(void) { host_packet(0x01, CONN_BT1, true); }
static void t_H5(void) { host_packet(0x01, CONN_BT2, true); }
static void t_H6(void) { host_packet(0x02, CONN_BT1, false); }
static void t_H7(void) { host_packet(0x00, CONN_BT1, false); }
static void t_H8(void) { host_packet(0x00, CONN_24G, false); }
static void t_H9(void) { host_packet(0x00, CONN_USB, false); }

// ============================ VIA data ============================
static void question_on(conn_t c) {
    begin(c);
    FEED_VIA(0x20, 0x01);
    pass(1);
}
static void t_V1(void) {
    question_on(CONN_BT1);
    CHECK(acks() == 1 && sent_n() == 0 && via_count == 1 && via_len == 32 && via_data[0] == 0x01);
    pass(2);
    CHECK(sent_n() == 1 && sent_is(0, VIA_REPLY, 36));
    CHECK(*md_getp_state() == MD_STATE_NONE);
}
static void t_V2(void) {
    question_on(CONN_24G);
    CHECK(acks() == 1 && via_count == 1);
    pass(2);
    CHECK(sent_n() == 1 && sent_is(0, VIA_REPLY, 36));
}
static void t_V3(void) {
    question_on(CONN_USB);
    CHECK(acks() == 1 && via_count == 1);
    pass(2);
    CHECK(sent_n() == 0 && usb_count == 1 && usb_data[0] == 0x01 && usb_data[2] == 0x0C);
}
// Differs on purpose: other lengths are answered and then ignored.
static void other_length(uint8_t length) {
    begin(CONN_BT1);
    FEED_VIA(length, 0x01);
    pass(1);
    pass(2);
    CHECK(acks() == 1 && via_count == 0 && sent_n() == 0 && wake_calls == 0);
}
static void t_V4(void) { other_length(0); }
static void t_V5(void) { other_length(31); }
static void t_V6(void) { other_length(33); }
static void t_V7(void) { other_length(64); }
static void t_V8(void) { other_length(65); }
static void t_V9(void) {
    begin(CONN_BT1);
    uint8_t p[36] = {0xAF, 0x60, 0x20, 0x01, [35] = 0x31};
    feed(p, sizeof p);
    pass(1);
    CHECK(fake_tx_count() == 0 && via_count == 0);
}
static void t_V10(void) {
    begin(CONN_BT1);
    fill_queue();
    FEED_VIA(0x20, 0x01);
    pass(1);
    CHECK(acks() == 1 && via_count == 1);
    qdump();
    CHECK(qn == 39);
    for (int i = 0; i < qn; i++) CHECK(qp[i][0] == 0xA6);
}
static void t_V11(void) {
    begin(CONN_BT1);
    FEED_VIA(0x20, 0x01);
    pass(1);
    qdump();
    CHECK(qn == 1 && pkt_is(0, VIA_REPLY, 36) && wake_calls == 0);
}
static void asleep_question(void) {
    begin(CONN_BT1);
    awake = false;
    FEED_VIA(0x20, 0x01);
    pass(1);
    qdump();
    CHECK(qn == 1 && pkt_is(0, VIA_REPLY, 36) && wake_calls == 1);
}
static void t_V12(void) { asleep_question(); } // going to sleep
static void t_V13(void) { asleep_question(); } // asleep
static void t_V14(void) { asleep_question(); } // waking up
static void t_V15(void) {
    begin(CONN_BT1);
    awake = false; // no battery questions in between
    FEED_VIA(0x20, 0x01);
    pass(0);
    run_ms(1, 600);
    CHECK(sent_n() == 41);
    for (uint32_t i = 0; i < sent_n(); i++) {
        CHECK(sent_is(i, VIA_REPLY, 36));
        if (i) CHECK(sent_time(i) - sent_time(i - 1) == 11);
    }
}
// Differs on purpose: "AF" is only VIA data with "60" after it, so this is no packet at all.
static void t_V16(void) {
    begin(CONN_BT1);
    FEED_VIA(0x20, 0x01);
    pass(1);
    uint8_t p[3] = {0xAF, 0x71, 0x20};
    feed(p, 3);
    pass(2);
    CHECK(acks() == 1 && via_count == 1);
}
static void t_V17(void) {
    begin(CONN_BT1);
    fake_clock_set(1234);
    FEED_VIA(0x20, 0x0B);
    pass(1234);
    CHECK(via_count == 1 && via_data[0] == 0x0B);
    pass(1235);
    uint8_t want[36] = {0xAF, 0x61, 0x20, 0x0B, 0x01, [35] = 0x3C};
    CHECK(sent_n() == 1 && sent_is(0, want, 36));
}

// ============================ reports ============================
static void t_K1(void) {
    begin(CONN_BT1);
    KB(0x02, KA, KB);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x02, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00, 0xAC));
}
static void t_K2(void) {
    begin(CONN_BT1);
    radio_host_driver.send_keyboard(NULL);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}
static void k3(bool a) {
    begin(CONN_BT1);
    awake = a;
    KB(0x02, KA);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA7));
}
static void t_K3(void) { k3(false); k3(true); }
static void t_K4(void) {
    begin(CONN_BT1);
    switching_off = true;
    KB(0x02, KA);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}
static void t_K5(void) { t_K4(); } // low battery sets the same flag
static void t_K6(void) {
    for (uint8_t s = 0; s <= 5; s++) {
        begin(CONN_BT1);
        *md_getp_state() = s;
        KB(0, KA);
        qdump();
        CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA5));
    }
}
// Differs on purpose: lost for now, but sent as soon as there is room.
static void t_K7(void) {
    begin(CONN_BT1);
    fill_queue();
    KB(0, KA);
    qdump();
    CHECK(qn == 39);
    for (int i = 0; i < qn; i++) CHECK(qp[i][0] == 0xA6);
    pass(1);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA5));
    pass(2);
    qdump();
    CHECK(qn == 0);
}
static void sent_41_times(const uint8_t *pkt, size_t n, uint32_t gap) {
    run_ms(0, 400);
    CHECK(sent_n() == 41);
    for (uint32_t i = 0; i < sent_n(); i++) {
        CHECK(sent_is(i, pkt, n));
        CHECK(sent_time(i) == gap * i);
    }
}
static void t_K8(void) {
    begin(CONN_BT1);
    awake = false;
    KB(0, KA);
    sent_41_times(BYTES(0xA1, 0x00, 0x00, 0x04, 0, 0, 0, 0, 0, 0xA5), 6);
}
static void t_K9(void) {
    begin(CONN_BT1);
    awake = false;
    report_mouse_t m = {.buttons = 1};
    radio_host_driver.send_mouse(&m);
    sent_41_times(BYTES(0xA8, 0x01, 0, 0, 0, 0, 0xA9), 6);
}
static void t_K10(void) {
    begin(CONN_BT1);
    awake = false;
    extra(REPORT_ID_CONSUMER, 0xE9);
    sent_41_times(BYTES(0xA3, 0xE9, 0x00, 0x8C), 6);
}

// NKRO. Each line follows the one above, from the last fresh start.
static void fresh(void) {
    begin(CONN_BT1);
}
static void k11_to_k14(int stage) {
    fresh();
    NK(0, KA);
    qdump();
    if (stage == 11) CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA5));
    NK(0, KA);
    qdump();
    if (stage == 12) CHECK(qn == 0);
    NK(0x02, KA);
    qdump();
    if (stage == 13) CHECK(qn == 1 && QPKT(0, 0xA1, 0x02, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA7));
    NK_NONE();
    qdump();
    if (stage == 14) CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}
static void t_K11(void) { k11_to_k14(11); }
static void t_K12(void) { k11_to_k14(12); }
static void t_K13(void) { k11_to_k14(13); }
static void t_K14(void) { k11_to_k14(14); }

static void k15_to_k20(int stage) {
    fresh();
    NK(0, KA);
    NK(0, KA, KB);
    NK(0, KA, KB, KC);
    NK(0, KA, KB, KC, KD);
    NK(0, KA, KB, KC, KD, KE);
    NK(0, KA, KB, KC, KD, KE, KF);
    qdump();
    if (stage == 15) CHECK(qn == 6 && QPKT(5, 0xA1, 0x00, 0x00, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0xC8));
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    qdump();
    if (stage == 16) CHECK(qn == 1 && QPKT(0, 0xA2, 0x00, 0x04, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA6));
    NK(0, KB, KC, KD, KE, KF, KG);
    qdump();
    if (stage == 17) CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x00, 0x05, 0x06, 0x07, 0x08, 0x09, 0xC4));
    NK(0, KB, KC, KD, KE, KF, KG, KH);
    qdump();
    if (stage == 18) CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x0B, 0x05, 0x06, 0x07, 0x08, 0x09, 0xCF));
    NK(0, KC, KD, KE, KF, KG, KH, KI);
    qdump();
    if (stage == 19) CHECK(qn == 2 && QPKT(0, 0xA1, 0x00, 0x00, 0x0B, 0x00, 0x06, 0x07, 0x08, 0x09, 0xCA)
          && QPKT(1, 0xA2, 0x00, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xB6));
    NK_NONE();
    qdump();
    if (stage == 20) CHECK(qn == 2 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1) && QPKT(1, 0xA2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA2));
}
static void t_K15(void) { k15_to_k20(15); }
static void t_K16(void) { k15_to_k20(16); }
static void t_K17(void) { k15_to_k20(17); }
static void t_K18(void) { k15_to_k20(18); }
static void t_K19(void) { k15_to_k20(19); }
static void t_K20(void) { k15_to_k20(20); }

// Differs on purpose (K22): nothing changed, so nothing is queued.
static void t_K21(void) {
    fresh();
    NK(0, KA);
    NK(0, KA, KB);
    qdump();
    NK(0, KB);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0xA6));
}
static void t_K22(void) {
    fresh();
    NK(0, KA);
    NK(0, KA, KB);
    NK(0, KB);
    qdump();
    NK(0, KB);
    qdump();
    CHECK(qn == 0);
}
static void t_K23(void) {
    fresh();
    NK(0, KA, KB, KC, KD, KE, KF);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x07, 0x06, 0x05, 0x04, 0x09, 0x08, 0xC8));
}
static void k24_to_k29(int stage) {
    fresh();
    NK(0, KA, KB, KC, KD, KE, KF);
    qdump();
    NK(0, KA, KB, KC, KD, KE, KF, 0x6F);
    qdump();
    if (stage == 24) CHECK(qn == 1 && QPKT(0, 0xA2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x22));
    NK(0, KA, KB, KC, KD, KE, KF, 0x70);
    qdump();
    if (stage == 25) CHECK(qn == 1 && QPKT(0, 0xA2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA2));
    NK(0, KB, KC, KD, KE, KF, 0x70);
    qdump();
    if (stage == 26) CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x07, 0x06, 0x05, 0x00, 0x09, 0x08, 0xC4));
    NK(0x01, KB, KC, KD, KE, KF, 0x70);
    qdump();
    if (stage == 27) CHECK(qn == 1 && QPKT(0, 0xA1, 0x01, 0x00, 0x07, 0x06, 0x05, 0x70, 0x09, 0x08, 0x35));
    radio_host_driver.send_nkro(NULL);
    qdump();
    if (stage == 28) CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
    radio_host_driver.send_nkro(NULL);
    qdump();
    if (stage == 29) CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}
static void t_K24(void) { k24_to_k29(24); }
static void t_K25(void) { k24_to_k29(25); }
static void t_K26(void) { k24_to_k29(26); }
static void t_K27(void) { k24_to_k29(27); }
static void t_K28(void) { k24_to_k29(28); }
static void t_K29(void) { k24_to_k29(29); }

static void seven_keys(void) {
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    qdump();
}
static void t_K30(void) {
    begin(CONN_BT1);
    seven_keys();
    switching_off = true;
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1)
          && QPKT(1, 0xA2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA2));
}
// Differs on purpose: a report that didn't fit goes out again as soon as there is room.
static void t_K31(void) {
    begin(CONN_BT1);
    fill_queue();
    NK(0, KA);
    qdump();
    CHECK(qn == 39);
    pass(1);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA5));
    NK(0, KA);
    qdump();
    CHECK(qn == 0);
}
static void t_K32(void) {
    begin(CONN_BT1);
    seven_keys();
    *md_getp_state() = MD_STATE_CONNECTED;
    radio_release_all();
    qdump();
    CHECK(qn == 3 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1) && QPKT(1, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1)
          && QPKT(2, 0xA2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA2));
}
static void t_K33(void) {
    begin(CONN_BT1);
    seven_keys();
    *md_getp_state() = MD_STATE_DISCONNECTED;
    radio_release_all();
    qdump();
    CHECK(qn == 0);
    seven_keys(); // the places were kept, so the same keys change nothing
    CHECK(qn == 0);
}
static void t_K34(void) {
    // 3000 random reports of up to 12 keys, each a few keys away from the one before.
    // What the host would hold afterwards is what the last A1 and A2 say.
    static uint8_t down[256];
    uint8_t        last_a1[6] = {0};
    uint8_t        last_a2[14] = {0};
    uint32_t       seed = 12345;
#define RND() (seed = seed * 1103515245u + 12345u, (seed >> 16) & 0x7FFF)

    begin(CONN_BT1);
    int count = 0;
    for (int step = 0; step < 3000; step++) {
        int changes = 1 + (int)(RND() % 3);
        for (int c = 0; c < changes; c++) {
            uint8_t code = (uint8_t)(0x04 + RND() % 0x70); // 04 to 73: some are above 6F
            if (down[code]) {
                down[code] = 0;
                count--;
            } else if (count < 12) {
                down[code] = 1;
                count++;
            }
        }
        report_nkro_t r = {.report_id = REPORT_ID_NKRO};
        for (int code = 0; code < 256; code++) {
            if (down[code]) r.bits[code >> 3] |= (uint8_t)(1 << (code & 7));
        }
        radio_host_driver.send_nkro(&r);
        qdump();
        for (int i = 0; i < qn; i++) {
            if (qp[i][0] == 0xA1) memcpy(last_a1, &qp[i][3], 6);
            if (qp[i][0] == 0xA2) memcpy(last_a2, &qp[i][1], 14);
        }

        int listed[256] = {0};
        for (int i = 0; i < 6; i++) {
            if (last_a1[i]) listed[last_a1[i]]++;
        }
        for (int code = 0; code < 112; code++) {
            if ((last_a2[code >> 3] >> (code & 7)) & 1) listed[code]++;
        }
        for (int code = 0; code < 256; code++) {
            // no key stays down after its release, and no key is listed twice
            if (listed[code] > 1 || (listed[code] && !down[code])) {
                CHECK(listed[code] <= 1 && (!listed[code] || down[code]));
                printf("  step %d code %02X listed %d down %d\n", step, code, listed[code], down[code]);
                return;
            }
            // and every key that has a place in A1 or A2 to go to is listed
            if (down[code] && code <= 0x6F && !listed[code]) {
                CHECK(listed[code] == 1);
                printf("  step %d code %02X is down but not listed\n", step, code);
                return;
            }
        }
    }
}
static void t_K35(void) {
    connected_on(CONN_BT1, DEVS_BT1);
    NK(0, KA);
    qdump();
    cur = CONN_BT2;
    choose_devs(DEVS_BT2, false);
    NK(0, KA, KB);
    qdump();
    CHECK(qn == 3 && QPKT(0, 0xA6, 0x32, 0xD8) && QPKT(1, 0xA6, 0x9E, 0x44)
          && QPKT(2, 0xA1, 0x00, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00, 0xAA));
}
static void t_K36(void) {
    begin(CONN_BT1);
    NK(0, KC);
    NK(0, KC, KB);
    NK(0, KC, KB, KA);
    qdump();
    NK(0, KB, KA);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x00, 0x05, 0x04, 0x00, 0x00, 0x00, 0xAA));
    NK(0, KA);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0xA5));
    NK_NONE();
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}

// ---- media, system, mouse, layers ----
static void t_M1(void) {
    begin(CONN_BT1);
    extra(REPORT_ID_CONSUMER, 0xE9);
    extra(REPORT_ID_CONSUMER, 0x00);
    qdump();
    // QMK itself leaves out the same usage twice in a row
    CHECK(qn == 2 && QPKT(0, 0xA3, 0xE9, 0x00, 0x8C) && QPKT(1, 0xA3, 0x00, 0x00, 0xA3));
}
static void t_M2(void) {
    begin(CONN_BT1);
    extra(REPORT_ID_CONSUMER, 0x0192);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA3, 0x92, 0x01, 0x36));
}
static void t_M3(void) {
    begin(CONN_BT1);
    for (uint16_t u = 0x81; u <= 0x83; u++) {
        extra(REPORT_ID_SYSTEM, u);
        extra(REPORT_ID_SYSTEM, 0);
    }
    qdump();
    CHECK(qn == 6 && QPKT(0, 0xA4, 0x01, 0xA5) && QPKT(1, 0xA3, 0x00, 0x00, 0xA3) && QPKT(2, 0xA4, 0x02, 0xA6)
          && QPKT(3, 0xA3, 0x00, 0x00, 0xA3) && QPKT(4, 0xA4, 0x04, 0xA8) && QPKT(5, 0xA3, 0x00, 0x00, 0xA3));
}
// Differs on purpose for 81 and 83: a media usage stays a media packet.
static void t_M4(void) {
    begin(CONN_BT1);
    extra(REPORT_ID_CONSUMER, 0x80);
    extra(REPORT_ID_CONSUMER, 0x81);
    extra(REPORT_ID_CONSUMER, 0x83);
    extra(REPORT_ID_CONSUMER, 0x84);
    qdump();
    CHECK(qn == 4 && QPKT(0, 0xA3, 0x80, 0x00, 0x23) && QPKT(1, 0xA3, 0x81, 0x00, 0x24)
          && QPKT(2, 0xA3, 0x83, 0x00, 0x26) && QPKT(3, 0xA3, 0x84, 0x00, 0x27));
}
static void t_M5(void) {
    begin(CONN_BT1);
    radio_host_driver.send_extra(NULL);
    switching_off = true;
    extra(REPORT_ID_CONSUMER, 0xE9);
    extra(REPORT_ID_SYSTEM, 0x81);
    qdump();
    CHECK(qn == 0);
}
static report_mouse_t mouse_m6(void) {
    report_mouse_t m = {.buttons = 1, .x = 5, .y = -3, .v = 1, .h = -1};
    return m;
}
static void t_M6(void) {
    begin(CONN_BT1);
    report_mouse_t m = mouse_m6();
    radio_host_driver.send_mouse(&m);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA8, 0x01, 0x05, 0xFD, 0xFF, 0x01, 0xAB));
}
static void t_M7(void) {
    begin(CONN_BT1);
    report_mouse_t m = mouse_m6();
    radio_host_driver.send_mouse(&m);
    radio_host_driver.send_mouse(&m);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA8, 0x01, 0x05, 0xFD, 0xFF, 0x01, 0xAB) && QPKT(1, 0xA8, 0x01, 0x05, 0xFD, 0xFF, 0x01, 0xAB));
}
static void t_M8(void) {
    begin(CONN_BT1);
    radio_host_driver.send_mouse(NULL);
    switching_off = true;
    report_mouse_t m = mouse_m6();
    radio_host_driver.send_mouse(&m);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA8, 0, 0, 0, 0, 0, 0xA8) && QPKT(1, 0xA8, 0, 0, 0, 0, 0, 0xA8));
}
static void t_M9(void) {
    for (uint8_t s = 0; s <= 3; s += 3) {
        begin(CONN_BT1);
        *md_getp_state() = s;
        report_mouse_t m = mouse_m6();
        radio_host_driver.send_mouse(&m);
        extra(REPORT_ID_CONSUMER, 0xE9);
        extra(REPORT_ID_SYSTEM, 0x81);
        qdump();
        CHECK(qn == 3);
    }
}
// The packet only. When it is sent belongs to the sleep and layer parts.
static void t_M10(void) {
    begin(CONN_BT1);
    radio_send_layers(true);
    radio_send_layers(false);
    qdump();
    CHECK(qn == 2 && QPKT(0, 0xA7, 0x80, 0x27) && QPKT(1, 0xA7, 0x81, 0x28));
}

// ============================ identity check ============================
// The radio's side of these tests answers every packet, unless a test says otherwise.
static void tick(uint32_t t) {
    if (smsg_get_state() == smsg_state_busy) answer();
    pass(t);
}
static void ticks(uint32_t a, uint32_t b) {
    for (uint32_t t = a; t <= b; t++) tick(t);
}

// On Bluetooth 1, which is also the noted connection. Queue empty, no battery questions, no keys down.
static void ident_begin(uint8_t version, uint32_t now) {
    forced_random = -1;
    begin_raw(CONN_BT1);
    awake = false;
    radio_host_driver.send_nkro(NULL);
    drain();
    if (version) FEEDS(0x5D, version);
    md_send_devctrl(0x31);
    for (int i = 0; i < 60; i++) tick(now); // also all 11 version questions
    CHECK(!smsg_is_busy() && md_get_version() == version);
    fake_uart_reset();
}
// The radio says "connected", and the check comes `delay` ms later.
static void connect_at(uint32_t t, uint32_t delay) {
    forced_random = delay - 1000;
    FEEDS(0x5B, 0x32);
    tick(t);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED);
}
// The queue's packets, with the queue left as it is.
static int queued_first(uint8_t first) {
    int n = 0;
    qdump();
    for (int i = 0; i < qn; i++) {
        n += qp[i][0] == first;
        smsg_push(qp[i], (uint32_t)ql[i]);
    }
    return n;
}
static uint32_t clock_of(const uint8_t *pkt) {
    return pkt[13] | (uint32_t)pkt[14] << 8 | (uint32_t)pkt[15] << 16 | (uint32_t)pkt[16] << 24;
}

static void packet_at(uint32_t clock, const uint8_t *want) {
    ident_begin(0x40, clock - 1000);
    connect_at(clock - 1000, 1000);
    pass(clock - 1);
    CHECK(queued_first(0xAA) == 0);
    pass(clock);
    qdump();
    CHECK(qn == 1 && pkt_is(0, want, 18));
}
static void t_I1(void) {
    packet_at(0, (const uint8_t[]){0xAA, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x00, 0x00, 0x00, 0x00, 0x24});
}
static void t_I2(void) {
    packet_at(1, (const uint8_t[]){0xAA, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0x01, 0x00, 0x00, 0x00, 0xE5});
}
static void t_I3(void) {
    packet_at(5000, (const uint8_t[]){0xAA, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x88, 0x13, 0x00, 0x00, 0x53});
}
static void t_I4(void) {
    packet_at(305419896, (const uint8_t[]){0xAA, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x78, 0x56, 0x34, 0x12, 0xD8});
}

static void due_exactly_at(uint32_t connected, uint32_t due) {
    pass(connected + 1);
    pass(due - 1);
    CHECK(queued_first(0xAA) == 0);
    pass(due);
    CHECK(queued_first(0xAA) == 1 && clock_of(qp[0]) == due);
}
static void random_case(uint32_t random, uint32_t due) {
    ident_begin(0x40, 0);
    forced_random = random;
    FEEDS(0x5B, 0x32);
    pass(0);
    due_exactly_at(0, due);
}
static void t_I5(void) { random_case(0, 1000); }
static void t_I6(void) { random_case(19999, 20999); }
static void t_I7(void) { random_case(20000, 1000); }
static void t_I8(void) {
    static const uint32_t at[]    = {0, 1, 2, 3, 250, 5000};
    static const uint32_t delay[] = {1000, 6933, 9218, 11503, 16868, 1895};
    for (int i = 0; i < 6; i++) {
        ident_begin(0x40, 0);
        FEEDS(0x5B, 0x32);
        pass(at[i]); // the real random numbers
        due_exactly_at(at[i], at[i] + delay[i]);
    }
}
static void t_I9(void) {
    ident_begin(0x40, 0);
    connect_at(0, 1000);
    fill_queue();
    pass(999); // the first one goes out, and keeps its place until it is answered
    for (uint32_t t = 1000; t < 1500; t++) pass(t);
    CHECK(sent_first(0xAA) == 0);
    answer();
    pass(1500);
    pass(1501);
    CHECK(queued_first(0xAA) == 1);
    CHECK(qn == 39 && qp[38][0] == 0xAA && clock_of(qp[38]) == 1501);
}
static void t_I10(void) {
    ident_begin(0x40, 0);
    connect_at(0, 6000);
    ticks(1, 1499);
    connect_at(1500, 3000);
    ticks(1501, 2999);
    CHECK(sent_first(0xAA) == 0 && queued_first(0xAA) == 0);
    pass(3000);
    CHECK(queued_first(0xAA) == 1 && clock_of(qp[0]) == 3000);
    ticks(3001, 30000);
    CHECK(sent_first(0xAA) == 1);
}
static void t_I11(void) {
    ident_begin(0x40, 0);
    connect_at(0, 1000);
    FEEDS(0x5B, 0x33);
    tick(500);
    CHECK(*md_getp_state() == MD_STATE_DISCONNECTED);
    pass(1000);
    CHECK(queued_first(0xAA) == 1);
}
static void t_I12(void) {
    ident_begin(0x40, 0);
    connect_at(0, 1000);
    ticks(1, 61100);
    CHECK(sent_first(0xAA) == 1);
}

// The check is queued at 1000, and the radio has taken it at 1003.
static void asked_at_1000(uint8_t version) {
    ident_begin(version, 0);
    connect_at(0, 1000);
    ticks(1, 1003);
    CHECK(sent_first(0xAA) == 1 && !smsg_is_busy());
}
// A key report at t. If it is held back it has to go out on the next pass, once and with the same bytes.
static void report_at(uint32_t t, uint8_t key, bool held) {
    uint8_t want[10] = {0xA1, 0, 0, key, 0, 0, 0, 0, 0, (uint8_t)(0xA1 + key)};

    fake_clock_set(t);
    fake_uart_reset();
    KB(0, key);
    CHECK(queued_first(0xA1) == (held ? 0 : 1));
    for (int i = 0; i < 6; i++) tick(t);
    CHECK(sent_first(0xA1) == 1);
    for (uint32_t k = 0; k < sent_n(); k++) {
        if (fake_tx_data(sent_idx(k))[0] == 0xA1) CHECK(sent_is(k, want, sizeof want));
    }
}
static void two_reports(uint8_t version, uint32_t t1, bool held1, uint32_t t2, bool held2) {
    asked_at_1000(version);
    ticks(1004, t1 - 1);
    report_at(t1, KA, held1);
    ticks(t1 + 1, t2 - 1);
    report_at(t2, KB, held2);
}
static void t_I13(void) { two_reports(0x40, 2000, false, 2001, true); }
static void t_I14(void) { two_reports(0x40, 2001, true, 2002, false); }
static void t_I15(void) { two_reports(0x37, 2001, true, 2002, false); }
static void t_I16(void) { two_reports(0x36, 2001, false, 2002, false); }
static void t_I17(void) { two_reports(0x00, 2001, false, 2002, false); }

// An identity reply with these 12 bytes (first, first + 1, ...) hidden the way both sides do it.
static void feed_reply(uint8_t first, uint32_t clock, bool good_sum) {
    uint8_t p[18] = {0xAA};
    uint8_t crc   = 0;
    for (int i = 0; i < 4; i++) {
        p[13 + i] = (uint8_t)(clock >> (8 * i));
        crc ^= p[13 + i];
        for (int b = 0; b < 8; b++) crc = (uint8_t)((crc << 1) ^ ((crc >> 7) * 0x19));
    }
    for (int i = 0; i < 12; i++) p[1 + i] = (uint8_t)(first + i + crc + 0x19);
    for (int i = 0; i < 17; i++) p[17] = (uint8_t)(p[17] + p[i]);
    if (!good_sum) p[17]++;
    feed(p, sizeof p);
}
static void reply_at(uint32_t t, uint8_t first, uint32_t clock) {
    uint32_t before = acks();
    feed_reply(first, clock, true);
    pass(t);
    CHECK(acks() == before + 1);
}
static void t_I18(void) {
    asked_at_1000(0x40);
    uint8_t own[18];
    for (uint32_t k = 0; k < sent_n(); k++) {
        if (fake_tx_data(sent_idx(k))[0] == 0xAA) memcpy(own, fake_tx_data(sent_idx(k)), 18);
    }
    fake_uart_reset();
    feed(own, 18);
    pass(1010);
    CHECK(acks() == 1);
    report_at(5000, KA, false);
}
static void t_I19(void) {
    asked_at_1000(0x40);
    reply_at(1010, 0x90, 0xDEADBEEF);
    report_at(5000, KA, false);
}
static void t_I20(void) {
    asked_at_1000(0x40);
    reply_at(4000, 0x90, 0xDEADBEEF);
    report_at(5000, KA, false);
}
static void t_I21(void) {
    asked_at_1000(0x40);
    fake_uart_reset();
    feed_reply(0x90, 0xDEADBEEF, false);
    pass(1010);
    CHECK(fake_tx_count() == 0);
    report_at(5000, KA, true);
}

// A first check answered with 12 bytes X and clock 77, other replies, then a second check queued at 3000.
#define X_BYTES 0x10
static void second_check(int between) {
    asked_at_1000(0x40);
    reply_at(1010, X_BYTES, 77);
    for (int i = 0; i < between; i++) reply_at(1011 + (uint32_t)i, 0x60, 100 + (uint32_t)i);
    connect_at(2000, 1000);
    ticks(2001, 3003);
    CHECK(sent_first(0xAA) == 2);
}
static void second_reply(uint8_t first, uint32_t clock, int between, bool good) {
    second_check(between);
    reply_at(3010, first, clock);
    report_at(4001, KA, !good);
}
static void t_I22(void) { second_reply(X_BYTES, 78, 0, true); }
static void t_I23(void) { second_reply(0x20, 78, 0, false); }
static void t_I24(void) { second_reply(X_BYTES, 77, 0, false); }
static void t_I25(void) { second_reply(X_BYTES, 77, 19, false); }
static void t_I26(void) { second_reply(X_BYTES, 77, 20, true); }
static void t_I27(void) {
    asked_at_1000(0x40);
    fake_uart_reset();
    fake_clock_set(3000);
    report_mouse_t m = mouse_m6();
    radio_host_driver.send_mouse(&m);
    extra(REPORT_ID_CONSUMER, 0xE9);
    CHECK(queued_first(0xA8) == 1 && queued_first(0xA3) == 1);
    for (int i = 0; i < 6; i++) tick(3000);
    CHECK(sent_first(0xA8) == 1 && sent_first(0xA3) == 1);
    report_at(3000, KA, true);
}
// Differs on purpose: the release of A isn't lost.
static void t_I28(void) {
    static const uint8_t up[10] = {0xA1, [9] = 0xA1};
    static const uint8_t b[10]  = {0xA1, 0, 0, KB, [9] = 0xA6};

    ident_begin(0x40, 0);
    connect_at(0, 1000);
    NK(0, KA);
    ticks(1, 2999);
    fake_uart_reset();
    fake_clock_set(3000);
    NK_NONE();
    CHECK(queued_first(0xA1) == 0);
    tick(3000); // the next pass
    CHECK(queued_first(0xA1) == 1);
    NK(0, KB);
    for (int i = 0; i < 6; i++) tick(3000);
    CHECK(sent_n() == 2 && sent_is(0, up, 10) && sent_is(1, b, 10));
}
static void t_I29(void) {
    asked_at_1000(0x40);
    ticks(1004, 1499);
    FEEDS(0x5B, 0x33);
    tick(1500);
    ticks(1501, 1599);
    connect_at(1600, 20000);
    ticks(1601, 2000);
    report_at(2001, KA, true);
}

// ---- the identity check, rules in words ----
static void X_ident_silent_radio_gets_41(void) {
    ident_begin(0x40, 0);
    connect_at(0, 1000);
    pass(1);
    run_ms(1000, 2000);
    CHECK(sent_n() == 41 && sent_first(0xAA) == 41);
    for (uint32_t i = 1; i < sent_n(); i++) CHECK(sent_time(i) - sent_time(i - 1) == 11);
}
static void X_ident_on_every_connection(void) {
    static const uint8_t cmd[] = {0x11, 0x31, 0x32, 0x33, 0x34, 0x35, 0x30};
    for (conn_t c = CONN_USB; c < CONN_COUNT; c++) {
        ident_begin(0x40, 0);
        cur = c;
        // USB is never noted, so there a "connected" counts only from start-up on
        if (c == CONN_USB) begin(c);
        md_send_devctrl(cmd[c]);
        for (int i = 0; i < 4; i++) tick(0);
        connect_at(0, 1000);
        ticks(1, 1010);
        CHECK(sent_first(0xAA) == 1);
    }
}
static void X_ident_not_for_another_connection(void) {
    ident_begin(0x40, 0);
    cur = CONN_BT2; // its command hasn't gone out
    FEEDS(0x5B, 0x32);
    ticks(0, 22000);
    CHECK(sent_first(0xAA) == 0);
}
static void X_ident_clock_0_is_never_seen_before(void) {
    asked_at_1000(0x40);
    reply_at(1010, X_BYTES, 0);
    connect_at(2000, 1000);
    ticks(2001, 3003);
    reply_at(3010, X_BYTES, 0);
    report_at(4001, KA, false);
}
// Clock 77, 10 others, 77, 10 others, 77: the repeat in the middle doesn't take a place.
static void X_ident_ignored_repeat_takes_no_place(void) {
    second_check(10);
    reply_at(3010, X_BYTES, 77);
    for (uint32_t i = 0; i < 10; i++) reply_at(3011 + i, 0x60, 200 + i);
    reply_at(3030, X_BYTES, 77);
    report_at(4001, KA, false);
}
static void X_ident_clock_0_takes_a_place(void) {
    second_check(19);
    reply_at(3010, 0x60, 0);
    reply_at(3011, X_BYTES, 77);
    report_at(4001, KA, false);
}
static void X_ident_first_bytes_are_kept(void) {
    second_check(0);
    // other 12 bytes don't replace the remembered ones
    reply_at(3010, 0x20, 500);
    reply_at(3011, 0x20, 501);
    report_at(4001, KA, true);
    connect_at(5000, 1000);
    ticks(5001, 6003);
    reply_at(6010, X_BYTES, 502);
    report_at(7001, KB, false);
}
static void X_ident_reply_nobody_asked_for_is_remembered(void) {
    ident_begin(0x40, 0);
    reply_at(1, X_BYTES, 9);
    connect_at(2, 1000);
    ticks(3, 1010);
    reply_at(1011, 0x20, 10);
    report_at(2003, KA, true);
}
static void X_ident_held_a1_still_goes_before_a2(void) {
    asked_at_1000(0x40);
    fake_clock_set(3000);
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    CHECK(queued_first(0xA1) == 0 && queued_first(0xA2) == 0);
    pass(3000);
    qdump();
    CHECK(qn == 2 && qp[0][0] == 0xA1 && qp[1][0] == 0xA2);
}
static void X_ident_held_release_before_usb_still_goes_out(void) {
    asked_at_1000(0x40);
    fake_clock_set(3000);
    radio_release_all();
    cur = CONN_USB;
    qdump();
    CHECK(qn >= 1 && QPKT(0, 0xA1, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1));
}
// The order of a pass: send, receive, identity check, version question.
static void X_order_of_a_pass(void) {
    ident_begin(0, 0);
    begin_raw(CONN_USB); // asks for the version again
    drain();
    forced_random = 0;
    md_thread_pass(); // asks again: one question waits
    FEEDS(0x5B, 0x32);
    md_thread_pass();
    CHECK(SENT(0, 0xA6, 0x70, 0x16) && is_ack(1)); // sent before it received
    answer();
    md_thread_pass(); // answered
    fake_clock_set(1000);
    CHECK(smsg_get_state() == smsg_state_replied);
    drain();
    md_thread_pass(); // both are due and the queue is empty
    qdump();
    CHECK(qn == 1 && qp[0][0] == 0xAA);

    // "Connected" again in the very pass in which the check is due: it is read first and draws a new delay.
    ident_begin(0x40, 0);
    connect_at(0, 1000);
    connect_at(1000, 5000);
    CHECK(queued_first(0xAA) == 0);
    pass(5000);
    CHECK(queued_first(0xAA) == 1);
}

// ============================ the thread ============================
static void t_thread_settings_and_loop(void) {
    real_thread_start();
    CHECK(fake_thread_priority == 255 && fake_thread_area == 4304 && fake_thread_function != NULL);
    begin_raw(CONN_USB);
    CHECK(thread_starts == 1);
    // Three rounds of the loop: one pass and 50 us of sleep each.
    fake_thread_run(3);
    CHECK(fake_sleeps == 3 && fake_sleep_us == 50);
    CHECK(sent_n() == 1 && SENT(0, 0xA6, 0x70, 0x16));
}
static void X_only_the_thread_sends_and_receives(void) {
    begin_raw(CONN_BT1);
    FEED(0x5C, 0x50, 0xAC);
    for (uint32_t t = 0; t < 3000; t++) {
        fake_clock_set(t);
        md_main_task();
    }
    CHECK(fake_tx_count() == 0 && *md_getp_bat() == 100);
    md_thread_pass();
    CHECK(sent_n() == 1 && acks() == 1 && *md_getp_bat() == 80);
}

// ============================ VIA data, from the thread to the main loop ============================
static void via_numbered(uint8_t n) {
    uint8_t d[32];
    for (int i = 0; i < 32; i++) d[i] = (uint8_t)(0x40 + n * 7 + i);
    feed_via(32, d, 32);
}
static bool via_is(uint8_t n) {
    for (int i = 0; i < 32; i++) {
        if (via_data[i] != (uint8_t)(0x40 + n * 7 + i)) return false;
    }
    return via_len == 32;
}
static void X_via_runs_in_the_main_loop(void) {
    begin(CONN_BT1);
    awake = false;
    via_numbered(0);
    md_thread_pass();
    CHECK(acks() == 1 && via_count == 0 && wake_calls == 1); // waking up doesn't wait for the main loop
    md_main_task();
    CHECK(via_count == 1 && via_is(0) && wake_calls == 1);
}
static void X_via_too_many_are_dropped_whole(void) {
    for (uint8_t shift = 0; shift < 4; shift++) {
        begin(CONN_BT1);
        for (uint8_t i = 0; i < shift; i++) {
            via_numbered(i);
            pass(1);
        }
        via_count = 0;
        via_log_n = 0;
        fake_uart_reset();
        for (uint8_t i = 0; i < 6; i++) via_numbered((uint8_t)(10 + i));
        md_thread_pass();
        CHECK(acks() == 6 && via_count == 0);
        md_main_task();
        CHECK(via_count == 4);
        for (uint8_t i = 0; i < 4; i++) CHECK(via_log[i] == (uint8_t)(0x40 + (10 + i) * 7));
        CHECK(via_is(13)); // the last one kept is whole
        via_numbered(20);
        pass(2);
        CHECK(via_count == 5 && via_is(20));
    }
}

// ============================ rules in words ============================
static void X_half_packet_limit_is_5ms(void) {
    begin(CONN_BT1);
    FEED(0x5C);
    pass(1000);
    FEED(0x50, 0xAC);
    pass(1005); // 5 ms after the last byte: still the same packet
    CHECK(acks() == 1 && *md_getp_bat() == 80);

    begin(CONN_BT1);
    FEED(0x5C);
    pass(1000);
    pass(1006); // nothing waiting and more than 5 ms: given up
    FEED(0x50, 0xAC); // the bytes can't start a packet
    CHECK(acks() == 0 && *md_getp_bat() == 100);
}
static void X_timeout_counts_from_last_byte(void) {
    begin(CONN_BT1);
    FEED(0x5C);
    pass(1000);
    FEED(0x50);
    pass(1004);
    FEED(0xAC);
    pass(1008); // 4 ms after the second byte
    CHECK(acks() == 1 && *md_getp_bat() == 80);
}
// Bytes already waiting continue the packet, however late the pass is.
static void X_waiting_bytes_continue_slow_pass(void) {
    begin(CONN_BT1);
    FEED(0x5C);
    pass(1000);
    FEED(0x50, 0xAC);
    pass(1050);
    CHECK(acks() == 1 && *md_getp_bat() == 80);
}
static void X_waiting_bytes_continue_slow_pass_via(void) {
    begin(CONN_BT1);
    uint8_t buf[40] = {0xAF, 0x60, 0x20, 0x01};
    uint8_t s = 0;
    for (int i = 0; i < 35; i++) s = (uint8_t)(s + buf[i]);
    buf[35] = s;
    feed(buf, 10);
    pass(1000);
    feed(buf + 10, 26);
    pass(1050);
    CHECK(acks() == 1 && via_count == 1 && via_data[0] == 0x01);
}
static void X_idle_pass_gives_up_half_via(void) {
    begin(CONN_BT1);
    uint8_t buf[36] = {0xAF, 0x60, 0x20, 0x01, [35] = 0x30};
    feed(buf, 10);
    pass(1000);
    pass(1006);
    feed(buf + 10, 26);
    pass(1007);
    CHECK(acks() == 0 && via_count == 0);
}
static void X_lost_media_release_is_resent(void) {
    begin(CONN_BT1);
    extra(REPORT_ID_CONSUMER, 0xE9);
    qdump();
    fill_queue();
    extra(REPORT_ID_CONSUMER, 0x00); // the release doesn't fit
    qdump();
    CHECK(qn == 39);
    pass(1);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA3, 0x00, 0x00, 0xA3));
    pass(2);
    qdump();
    CHECK(qn == 0);
}
static void X_lost_media_press_is_replaced_by_release(void) {
    begin(CONN_BT1);
    fill_queue();
    extra(REPORT_ID_CONSUMER, 0xE9);
    extra(REPORT_ID_CONSUMER, 0x00);
    qdump();
    pass(1);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA3, 0x00, 0x00, 0xA3));
    pass(2);
    qdump();
    CHECK(qn == 0);
}
static void waiting_dropped_on_usb(bool connected) {
    begin(CONN_BT1);
    *md_getp_state() = connected ? MD_STATE_CONNECTED : MD_STATE_DISCONNECTED;
    fill_queue();
    NK(0, KA);
    extra(REPORT_ID_CONSUMER, 0xE9);
    qdump();
    cur = CONN_USB;
    pass(1);
    qdump();
    CHECK(qn == 0);
    pass(2);
    qdump();
    CHECK(qn == 0);
}
static void X_waiting_reports_dropped_on_usb(void) { waiting_dropped_on_usb(true); }
static void X_waiting_reports_dropped_on_usb_not_connected(void) { waiting_dropped_on_usb(false); }

static void X_via_long_length_is_not_stored(void) {
    begin(CONN_BT1);
    FEED_VIA(0xFF, 0x01);
    pass(1);
    CHECK(acks() == 1 && via_count == 0);
    FEED(0x5C, 0x50, 0xAC); // and the next packet is read as usual
    pass(2);
    CHECK(acks() == 2 && *md_getp_bat() == 80);
}
static void X_via_data_passed_whole(void) {
    begin(CONN_BT1);
    uint8_t head[32];
    for (int i = 0; i < 32; i++) head[i] = (uint8_t)(0x80 + i);
    feed_via(32, head, 32);
    pass(1);
    CHECK(via_count == 1 && via_len == 32 && memcmp(via_data, head, 32) == 0);
}
static void X_via_needs_60_after_af(void) {
    begin(CONN_BT1);
    FEED(0xAF, 0x5C, 0x50, 0xAC); // not VIA data; the byte after AF may start a packet
    pass(1);
    CHECK(acks() == 1 && *md_getp_bat() == 80 && via_count == 0);
}
static void X_ident_packet_is_one_packet(void) {
    begin(CONN_BT1);
    uint8_t p[18] = {0xAA, 0x5C, 0x50, 0xAC}; // bytes inside that look like a packet
    uint8_t s = 0;
    for (int i = 0; i < 17; i++) s = (uint8_t)(s + p[i]);
    p[17] = s;
    feed(p, sizeof p);
    FEED(0x5D, 0x30, 0x8D);
    pass(1);
    CHECK(acks() == 2 && *md_getp_bat() == 100 && md_get_version() == 0x30);
}
static void X_state_numbers_other_values_do_not_change(void) {
    begin(CONN_USB);
    FEEDS(0x5B, 0x32);
    pass(1);
    FEEDS(0x5B, 0x34);
    FEEDS(0x5B, 0x35);
    FEEDS(0x5B, 0x21);
    pass(2);
    CHECK(*md_getp_state() == MD_STATE_CONNECTED && acks() == 4);
}
static void X_switching_choice_in_usb_clears_state(void) {
    connected_on(CONN_BT1, DEVS_BT1);
    cur = CONN_USB;
    choose_devs(DEVS_USB, false);
    CHECK(*md_getp_state() == MD_STATE_DISCONNECTED);
}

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

static void X_report_resent_is_current_keys(void) {
    begin(CONN_BT1);
    fill_queue();
    NK(0, KA);
    NK(0, KA, KB); // the first one was lost; this is what the radio gets when there is room
    qdump();
    CHECK(qn == 39);
    pass(1);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x05, 0x00, 0x00, 0x00, 0x00, 0xAA));
}
static void X_a1_goes_before_a2_when_resent(void) {
    begin(CONN_BT1);
    fill_queue();
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    qdump();
    pass(1);
    qdump();
    CHECK(qn == 2 && qp[0][0] == 0xA1 && qp[1][0] == 0xA2);
}
static void X_nkro_places_not_touched_by_six_key_reports(void) {
    begin(CONN_BT1);
    NK(0, KA);
    qdump();
    KB(0, KB);
    qdump();
    NK(0, KA);
    qdump();
    CHECK(qn == 0);
}
static void X_mouse_clamps_to_a_signed_byte(void) {
    begin(CONN_BT1);
    report_mouse_t m = {.buttons = 0, .x = -128, .y = 127};
    radio_host_driver.send_mouse(&m);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA8, 0x00, 0x80, 0x7F, 0x00, 0x00, 0xA7));
}

// ---- reports that wait, more exactly ----
static const uint8_t A1_ZERO[10] = {0xA1, [9] = 0xA1};
static const uint8_t A2_ZERO[16] = {0xA2, [15] = 0xA2};

// Seven keys and this media or system usage wait, because the queue was full. It is empty now.
static void all_wait(uint8_t id, uint16_t usage) {
    begin(CONN_BT1);
    fill_queue();
    NK(0x02, KA, KB, KC, KD, KE, KF, KG);
    extra(id, usage);
    drain();
}
static void nothing_more_waits(void) {
    pass(2);
    qdump();
    CHECK(qn == 0);
}
static void X_waiting_keys_are_zeros_when_switching_off(void) {
    all_wait(REPORT_ID_CONSUMER, 0);
    switching_off = true;
    pass(1);
    qdump();
    CHECK(qn == 3 && pkt_is(0, A1_ZERO, 10) && pkt_is(1, A2_ZERO, 16) && QPKT(2, 0xA3, 0x00, 0x00, 0xA3));
    nothing_more_waits();
}
// Not only on the next pass: a new report sends what waits as well.
static void X_waiting_a2_is_zeros_behind_a_new_report(void) {
    all_wait(REPORT_ID_CONSUMER, 0);
    switching_off = true;
    KB(0x02, KA);
    qdump();
    CHECK(qn == 2 && pkt_is(0, A1_ZERO, 10) && pkt_is(1, A2_ZERO, 16));
}
// Only the A2 waits: it is zeros, and the A1 that went out before isn't repeated.
static void X_waiting_a2_alone_is_zeros_when_switching_off(void) {
    begin(CONN_BT1);
    for (int i = 0; i < 38; i++) md_send_devctrl(0x31);
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    qdump();
    CHECK(qn == 39 && qp[38][0] == 0xA1);
    switching_off = true;
    pass(1);
    qdump();
    CHECK(qn == 1 && pkt_is(0, A2_ZERO, 16));
}
// If the keyboard stays on after all, keys still down are new again, because the host was told that they are up.
static void X_keys_sent_as_zeros_are_reported_again(void) {
    begin(CONN_BT1);
    fill_queue();
    NK(0, KA);
    drain();
    switching_off = true;
    pass(1);
    qdump();
    CHECK(qn == 1 && pkt_is(0, A1_ZERO, 10));
    switching_off = false;
    NK(0, KA);
    qdump();
    CHECK(qn == 1 && QPKT(0, 0xA1, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0xA5));
}
static void press_dropped(uint8_t id, uint16_t usage) {
    all_wait(id, usage);
    switching_off = true;
    pass(1);
    qdump();
    CHECK(qn == 2 && pkt_is(0, A1_ZERO, 10) && pkt_is(1, A2_ZERO, 16));
    switching_off = false; // dropped for good
    nothing_more_waits();
}
static void X_waiting_media_press_dropped_when_switching_off(void) {
    press_dropped(REPORT_ID_CONSUMER, 0x00E9);
    press_dropped(REPORT_ID_CONSUMER, 0x0100); // only its low byte is 0
}
static void X_waiting_system_press_dropped_when_switching_off(void) { press_dropped(REPORT_ID_SYSTEM, 0x82); }
static void X_waiting_release_is_sent_when_switching_off(void) {
    static const uint8_t ids[2] = {REPORT_ID_CONSUMER, REPORT_ID_SYSTEM};
    for (int i = 0; i < 2; i++) {
        begin(CONN_BT1);
        fill_queue();
        extra(ids[i], 0);
        switching_off = true;
        pass(1); // the queue is still full
        drain();
        pass(2);
        qdump();
        CHECK(qn == 1 && QPKT(0, 0xA3, 0x00, 0x00, 0xA3));
    }
}
// Leaving for USB and changing back before the next pass, so md_report_task() never sees USB.
static void usb_and_back(uint8_t state) {
    all_wait(REPORT_ID_CONSUMER, 0xE9);
    *md_getp_state() = state;
    radio_release_all();
    cur = CONN_USB;
    choose_devs(DEVS_USB, false);
    cur = CONN_BT1;
    choose_devs(DEVS_BT1, false);
}
static void X_usb_and_back_in_one_pass_connected(void) {
    usb_and_back(MD_STATE_CONNECTED);
    pass(1);
    qdump();
    // the release of all keys, the three commands, and nothing old
    CHECK(qn == 6 && pkt_is(0, A1_ZERO, 10) && pkt_is(1, A1_ZERO, 10) && pkt_is(2, A2_ZERO, 16));
    CHECK(QPKT(3, 0xA6, 0x11, 0xB7) && QPKT(4, 0xA6, 0x31, 0xD7) && QPKT(5, 0xA6, 0x9E, 0x44));
    nothing_more_waits();
}
static void X_usb_and_back_in_one_pass_not_connected(void) {
    usb_and_back(MD_STATE_DISCONNECTED);
    pass(1);
    qdump();
    CHECK(qn == 3 && QPKT(0, 0xA6, 0x11, 0xB7) && QPKT(1, 0xA6, 0x31, 0xD7) && QPKT(2, 0xA6, 0x9E, 0x44));
    nothing_more_waits();
}
// With the queue still full the release itself has to wait. After changing back it is what goes out, not the old keys.
static void X_usb_and_back_with_a_full_queue(void) {
    begin(CONN_BT1);
    *md_getp_state() = MD_STATE_CONNECTED;
    fill_queue();
    NK(0, KA, KB, KC, KD, KE, KF, KG);
    extra(REPORT_ID_CONSUMER, 0xE9);
    radio_release_all();
    cur = CONN_USB;
    cur = CONN_BT1;
    drain();
    pass(1);
    qdump();
    CHECK(qn == 2 && pkt_is(0, A1_ZERO, 10) && pkt_is(1, A2_ZERO, 16));
    nothing_more_waits();
}

int main(void) {
    RUN(t_R1); RUN(t_R2); RUN(t_R3); RUN(t_R4); RUN(t_R5); RUN(t_R6); RUN(t_R7); RUN(t_R8); RUN(t_R9);
    RUN(t_R10); RUN(t_R11); RUN(t_R12); RUN(t_R13); RUN(t_R14); RUN(t_R15); RUN(t_R16);
    RUN(t_R17); RUN(t_R18); RUN(t_R19);
    RUN(t_H1); RUN(t_H2); RUN(t_H3); RUN(t_H4); RUN(t_H5); RUN(t_H6); RUN(t_H7); RUN(t_H8); RUN(t_H9);
    RUN(t_V1); RUN(t_V2); RUN(t_V3); RUN(t_V4); RUN(t_V5); RUN(t_V6); RUN(t_V7); RUN(t_V8); RUN(t_V9);
    RUN(t_V10); RUN(t_V11); RUN(t_V12); RUN(t_V13); RUN(t_V14); RUN(t_V15); RUN(t_V16); RUN(t_V17);
    RUN(t_K1); RUN(t_K2); RUN(t_K3); RUN(t_K4); RUN(t_K5); RUN(t_K6); RUN(t_K7); RUN(t_K8); RUN(t_K9); RUN(t_K10);
    RUN(t_K11); RUN(t_K12); RUN(t_K13); RUN(t_K14); RUN(t_K15); RUN(t_K16); RUN(t_K17); RUN(t_K18);
    RUN(t_K19); RUN(t_K20); RUN(t_K21); RUN(t_K22); RUN(t_K23); RUN(t_K24); RUN(t_K25); RUN(t_K26);
    RUN(t_K27); RUN(t_K28); RUN(t_K29); RUN(t_K30); RUN(t_K31); RUN(t_K32); RUN(t_K33); RUN(t_K34);
    RUN(t_K35); RUN(t_K36);
    RUN(t_M1); RUN(t_M2); RUN(t_M3); RUN(t_M4); RUN(t_M5); RUN(t_M6); RUN(t_M7); RUN(t_M8); RUN(t_M9); RUN(t_M10);
    RUN(t_I1); RUN(t_I2); RUN(t_I3); RUN(t_I4); RUN(t_I5); RUN(t_I6); RUN(t_I7); RUN(t_I8); RUN(t_I9);
    RUN(t_I10); RUN(t_I11); RUN(t_I12); RUN(t_I13); RUN(t_I14); RUN(t_I15); RUN(t_I16); RUN(t_I17);
    RUN(t_I18); RUN(t_I19); RUN(t_I20); RUN(t_I21); RUN(t_I22); RUN(t_I23); RUN(t_I24); RUN(t_I25);
    RUN(t_I26); RUN(t_I27); RUN(t_I28); RUN(t_I29);
    RUN(X_ident_silent_radio_gets_41); RUN(X_ident_on_every_connection); RUN(X_ident_not_for_another_connection);
    RUN(X_ident_clock_0_is_never_seen_before); RUN(X_ident_ignored_repeat_takes_no_place);
    RUN(X_ident_clock_0_takes_a_place); RUN(X_ident_first_bytes_are_kept);
    RUN(X_ident_reply_nobody_asked_for_is_remembered); RUN(X_ident_held_a1_still_goes_before_a2);
    RUN(X_ident_held_release_before_usb_still_goes_out); RUN(X_order_of_a_pass);
    RUN(t_thread_settings_and_loop); RUN(X_only_the_thread_sends_and_receives);
    RUN(X_via_runs_in_the_main_loop); RUN(X_via_too_many_are_dropped_whole);
    RUN(X_half_packet_limit_is_5ms); RUN(X_timeout_counts_from_last_byte);
    RUN(X_waiting_bytes_continue_slow_pass); RUN(X_waiting_bytes_continue_slow_pass_via);
    RUN(X_idle_pass_gives_up_half_via); RUN(X_lost_media_release_is_resent);
    RUN(X_lost_media_press_is_replaced_by_release); RUN(X_waiting_reports_dropped_on_usb);
    RUN(X_waiting_reports_dropped_on_usb_not_connected);
    RUN(X_via_long_length_is_not_stored); RUN(X_via_data_passed_whole); RUN(X_via_needs_60_after_af);
    RUN(X_ident_packet_is_one_packet); RUN(X_state_numbers_other_values_do_not_change);
    RUN(X_switching_choice_in_usb_clears_state);
    RUN(X_usb_is_never_noted); RUN(X_report_counts_again_back_on_noted);
    RUN(X_report_resent_is_current_keys); RUN(X_a1_goes_before_a2_when_resent);
    RUN(X_nkro_places_not_touched_by_six_key_reports); RUN(X_mouse_clamps_to_a_signed_byte);
    RUN(X_waiting_keys_are_zeros_when_switching_off);
    RUN(X_waiting_a2_is_zeros_behind_a_new_report);
    RUN(X_waiting_a2_alone_is_zeros_when_switching_off);
    RUN(X_keys_sent_as_zeros_are_reported_again);
    RUN(X_waiting_media_press_dropped_when_switching_off);
    RUN(X_waiting_system_press_dropped_when_switching_off);
    RUN(X_waiting_release_is_sent_when_switching_off);
    RUN(X_usb_and_back_in_one_pass_connected);
    RUN(X_usb_and_back_in_one_pass_not_connected);
    RUN(X_usb_and_back_with_a_full_queue);
    CHECK(fake_lock_depth == 0 && fake_lock_errors == 0); // nothing was sent with the queue locked
    printf("%d tests, %d failures\n", tests, failures);
    return failures ? 1 : 0;
}
