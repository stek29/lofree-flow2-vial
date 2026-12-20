// SPDX-License-Identifier: GPL-2.0-or-later
// The radio thread and the main loop at the same time. A step of one side is stopped at a point, the other side runs there, and
// the step goes on. This is done again for every point of the step, so nothing here depends on luck.
//
// With clang a point is every read and write of memory in the code under test (EVERY_ACCESS), and around the lock and while
// sending. Only the stack is left out: the other side can't see it, so stopping there is the same as stopping at the next
// point. While the lock is taken there are no points: the other side can't run there.
#include <stdio.h>
#include "quantum.h"
#include "uart.h"
#include "atomic_util.h"
#include "connection.h"
#include "module.h"
#include "host.h"
#include "raw_hid.h"
#include "radio_driver.h"
#include "../../keyboards/lofree/flow2/wireless/smsg.c"

#if defined(__clang__)
#    define NO_POINTS __attribute__((no_sanitize("coverage")))
#else
#    define NO_POINTS
#endif

static int  failures, tests;
static char where[160]; // the case that runs
#define CHECK(c) do { if (!(c)) { if (failures++ < 20) printf("  FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #c, where); } } while (0)
#define RUN(t) do { tests++; printf("%s\n", #t); t(); } while (0)

// ---- the other parts ----
static conn_t cur;
static bool   awake;
conn_t connection_current(void) { return cur; }
bool   radio_awake(void) { return awake; }
void   radio_host_state(bool host_awake) { (void)host_awake; }
void   radio_wake_for_data(void) {}
bool   radio_switching_off(void) { return false; }
void   md_thread_start(void) {}
void   md_read_serial(uint8_t *out) { memset(out, 1, MD_SERIAL_LEN); }
uint32_t md_ident_random(uint32_t seed) { (void)seed; return 0; } // always 1000 ms

static int     via_n;
static uint8_t via_log[16][32];
void raw_hid_receive(uint8_t *data, uint8_t length) {
    if (via_n < 16 && length == 32) memcpy(via_log[via_n++], data, 32);
    raw_hid_send(data, length);
}

// ---- stopping at a point ----
static bool armed, inside, fired;
static long target, points;
static int  queue_errors; // the queue was touched without the lock
static void (*other_side)(void);

NO_POINTS static void point(void) {
    if (!armed || inside || fake_lock_depth) return;
    if (points++ == target) {
        inside = true;
        fired  = true;
        other_side();
        inside = false;
    }
}

#ifdef EVERY_ACCESS
NO_POINTS static bool in(const void *p, const void *object, size_t size) {
    return (const uint8_t *)p >= (const uint8_t *)object && (const uint8_t *)p < (const uint8_t *)object + size;
}
static const uint8_t *stack_start;
static long           accesses; // to make sure that the compiler does stop at each
NO_POINTS static void access_to(const void *p) {
    uint8_t here;
    accesses++;
    if ((const uint8_t *)p >= &here && (const uint8_t *)p < stack_start) return;
    if (!fake_lock_depth && (in(p, smsg_ptr, sizeof(smsg_ptr)) || in(p, smsg_buffer, sizeof(smsg_buffer)) || in(p, &smsg_instance, sizeof(smsg_instance)))) {
        queue_errors++;
    }
    point();
}
#    define ACCESS(n) \
        NO_POINTS void __sanitizer_cov_load##n(void *p); \
        NO_POINTS void __sanitizer_cov_load##n(void *p) { access_to(p); } \
        NO_POINTS void __sanitizer_cov_store##n(void *p); \
        NO_POINTS void __sanitizer_cov_store##n(void *p) { access_to(p); }
ACCESS(1) ACCESS(2) ACCESS(4) ACCESS(8) ACCESS(16)
#endif

// Runs `step` and lets `other` in at point n. False when the step has no such point.
static bool run_stopped(void (*step)(void), void (*other)(void), long n) {
    other_side = other;
    target     = n;
    points     = 0;
    fired      = false;
    armed      = true;
    step();
    armed = false;
    return fired;
}

// ---- packets ----
typedef struct {
    uint8_t len;
    uint8_t data[50];
} packet_t;

static packet_t want[64]; // what the main loop queued, in this order
static int      want_n;
static void     expect(const uint8_t *data, size_t n) {
    memcpy(want[want_n].data, data, n);
    want[want_n++].len = (uint8_t)n;
}
static void expect_sum(const uint8_t *data, size_t n) {
    uint8_t b[51];
    memcpy(b, data, n);
    md_calc_check_sum(b, (uint32_t)n);
    expect(b, n + 1);
}
#define EXPECT(...) expect_sum((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

static int number; // makes every packet different
static void queue_numbered(size_t len) {
    uint8_t b[49] = {MD_SND_CMD_SEND_LAYERS, (uint8_t)++number};
    for (size_t i = 2; i < len; i++) b[i] = (uint8_t)(number * 5 + (int)i);
    if (md_queue_packet(b, (uint32_t)len)) expect_sum(b, len);
}

static const uint8_t ACK[3] = {0x61, 0x0D, 0x0A};
static void answer(void) { fake_uart_feed(ACK, 3); }
static void feed_with_sum(const uint8_t *data, size_t n) {
    uint8_t b[64];
    memcpy(b, data, n);
    md_calc_check_sum(b, (uint32_t)n);
    fake_uart_feed(b, (uint32_t)n + 1);
}
#define FEEDS(...) feed_with_sum((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

static void key(uint8_t code) {
    report_keyboard_t r = {.keys = {code}};
    radio_host_driver.send_keyboard(&r);
}

// Everything is answered until nothing waits on either side.
static void settle(void) {
    if (md_get_version() == 0) FEEDS(0x5D, 0x40);
    for (int i = 0; i < 400; i++) {
        if (smsg_get_state() == smsg_state_busy) answer();
        md_thread_pass();
        md_main_task();
        if (i > 5 && !smsg_is_busy() && smsg_get_state() == smsg_state_free) return;
    }
    CHECK(!"the queue never got empty");
}

// Packet i that went out, when there are no packets of the thread's own.
static bool wire_is(int i, const packet_t *p) {
    for (uint32_t k = 0; k < fake_tx_count(); k++) {
        if (fake_tx_len(k) == 3 && memcmp(fake_tx_data(k), ACK, 3) == 0) continue;
        if (i-- == 0) return fake_tx_len(k) == p->len && memcmp(fake_tx_data(k), p->data, p->len) == 0;
    }
    return false;
}

static int n70, n53, naa; // questions and checks that went out
// All that went out is what the main loop queued, in order, each once and undamaged, and the thread's own packets.
static void check_wire(void) {
    int k = 0;
    n70 = n53 = naa = 0;
    for (uint32_t i = 0; i < fake_tx_count(); i++) {
        const uint8_t *d = fake_tx_data(i);
        uint32_t       n = fake_tx_len(i);
        if (n == 3 && memcmp(d, ACK, 3) == 0) continue;
        if (n == 3 && memcmp(d, (const uint8_t[]){0xA6, 0x70, 0x16}, 3) == 0) { n70++; continue; }
        if (n == 3 && memcmp(d, (const uint8_t[]){0xA6, 0x53, 0xF9}, 3) == 0) { n53++; continue; }
        if (n == 18 && d[0] == 0xAA) {
            uint8_t sum = 0;
            for (int b = 0; b < 17; b++) sum = (uint8_t)(sum + d[b]);
            CHECK(sum == d[17]);
            naa++;
            continue;
        }
        CHECK(k < want_n && want[k].len == n && memcmp(want[k].data, d, n) == 0);
        k++;
    }
    CHECK(k == want_n);
    CHECK(fake_lock_depth == 0 && fake_lock_errors == 0 && queue_errors == 0);
}

// ---- starting points: what the radio thread is about to do ----
static void start(uint8_t version, int shift) {
    fake_point = point;
    number     = 0;
    want_n     = 0;
    via_n      = 0;
    cur        = CONN_BT1;
    awake      = false;
    fake_clock_set(0);
    fake_uart_reset();
    md_init();
    host_set_driver(&radio_host_driver);
    smsg_pop(); // the first version question
    if (version) {
        FEEDS(0x5D, version);
        md_thread_pass();
    }
    // Another place in the queue, so that its end and its beginning are used as well.
    for (int i = 0; i < shift; i++) {
        uint8_t b[50] = {0};
        smsg_push(b, sizeof b);
        smsg_pop();
    }
    fake_uart_reset();
}
static void fill(int n) {
    for (int i = 0; i < n; i++) queue_numbered(i % 2 ? 2 : 49);
}
static void th_sends(int shift) { start(0x40, shift); fill(2); }
static void th_reads_answer(int shift) { start(0x40, shift); fill(3); md_thread_pass(); answer(); }
static void th_pops(int shift) { th_reads_answer(shift); md_thread_pass(); }
static void th_pops_last(int shift) { start(0x40, shift); fill(1); md_thread_pass(); answer(); md_thread_pass(); }
static void th_gives_up(int shift) {
    start(0x40, shift);
    fill(2);
    for (uint32_t t = 0; fake_tx_count() < 41; t += 11) {
        fake_clock_set(t);
        md_thread_pass();
        fake_clock_set(t + 11);
        md_thread_pass();
        if (fake_tx_count() < 41) md_thread_pass();
    }
    fake_uart_reset(); // the first one is dropped now; only the second is still to go out
    want[0] = want[1];
    want_n  = 1;
}
static void th_asks_version(int shift) { start(0, shift); }
static void th_queues_check(int shift) {
    start(0x40, shift);
    md_send_devctrl(0x31); // notes the connection
    md_thread_pass();
    answer();
    md_thread_pass();
    FEEDS(0x5B, 0x32);
    md_thread_pass();
    CHECK(*md_getp_state() == MD_STATE_CONNECTED);
    fake_clock_set(1000);
    fake_uart_reset();
}
static void th_nearly_full(int shift) { start(0x40, shift); fill(38); md_thread_pass(); answer(); md_thread_pass(); }
static void th_full(int shift) { start(0x40, shift); fill(39); md_thread_pass(); answer(); md_thread_pass(); }
static void th_full_check(int shift) {
    th_queues_check(shift);
    fake_clock_set(999);
    fill(39);
    md_thread_pass();
    answer();
    md_thread_pass();
    fake_clock_set(1000);
}

static const struct {
    const char *name;
    void (*set_up)(int shift);
    bool full;
    int  checks;
} thread_cases[] = {
    {"sends", th_sends, false, 0},
    {"reads an answer", th_reads_answer, false, 0},
    {"pops and sends", th_pops, false, 0},
    {"pops the last one", th_pops_last, false, 0},
    {"gives up a packet", th_gives_up, false, 0},
    {"asks for the version", th_asks_version, false, 0},
    {"queues the identity check", th_queues_check, false, 1},
    {"pops, 38 waiting", th_nearly_full, true, 0},
    {"pops, 39 waiting", th_full, true, 0},
    {"pops and queues the check, 39 waiting", th_full_check, true, 1},
};
#define THREAD_CASES (int)(sizeof thread_cases / sizeof thread_cases[0])

// A choice as the connection part makes it, without the saving in between.
static void choose_devs(uint8_t devs, bool pair) {
    md_devs_change(devs, pair);
    md_devs_chosen(devs);
}

// ---- the main loop's steps ----
static void ml_nothing(void) {}
static void ml_one(void) { queue_numbered(49); }
static void ml_three(void) {
    queue_numbered(3);
    queue_numbered(49);
    queue_numbered(2);
}
static void ml_pairing(void) {
    choose_devs(DEVS_BT1, true);
    EXPECT(0xA6, 0x31);
    EXPECT(0xA6, 0x52);
    EXPECT(0xA9, 0x0F, 'F', 'l', 'o', 'w', '2', '-', '6', '8', '@', 'L', 'o', 'f', 'r', 'e', 'e');
    EXPECT(0xA6, 0x51);
    EXPECT(0xA6, 0x9E);
}
// Seven keys, so A1 and then A2, also if there is no room at first.
static void seven_keys_ready(void) { radio_host_driver.send_nkro(NULL); }
static void ml_keys(void) {
    report_nkro_t r = {.report_id = REPORT_ID_NKRO, .bits = {0xF0, 0x07}};
    radio_host_driver.send_nkro(&r);
    EXPECT(0xA1, 0, 0, 7, 6, 5, 4, 10, 9);
    EXPECT(0xA2, 0, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
}
static void battery_ready(void) { awake = true; }
static void ml_battery(void) { md_main_task(); }

static const struct {
    const char *name;
    void (*get_ready)(void); // before the starting point's clock and queue are made
    void (*step)(void);
    bool fits_only_if_room;
    int  batteries;
} main_cases[] = {
    {"queues a packet", ml_nothing, ml_one, false, 0},
    {"queues three packets", ml_nothing, ml_three, false, 0},
    {"pairs", ml_nothing, ml_pairing, true, 0},
    {"reports seven keys", seven_keys_ready, ml_keys, false, 0},
    {"asks for the battery", ml_nothing, ml_battery, false, 1},
};
#define MAIN_CASES (int)(sizeof main_cases / sizeof main_cases[0])

static int  passes;
static int  questions;
static void thread_runs(void) {
    if (md_get_version() == 0 && !smsg_is_busy()) questions++;
    for (int i = 0; i < passes; i++) md_thread_pass();
}

static const int shifts[] = {0, 1, 37, 38, 39};

// Forgets keys of the case before. What it queues is thrown away by the next start.
static void no_keys(void) {
    start(0x40, 0);
    radio_host_driver.send_nkro(NULL);
}

static long total_points;
static void each_case(bool main_is_stopped) {
    for (int m = 0; m < MAIN_CASES; m++) {
        for (int t = 0; t < THREAD_CASES; t++) {
            if (main_cases[m].fits_only_if_room && thread_cases[t].full) continue;
            for (int s = 0; s < 5; s++) {
                for (passes = 1; passes <= 3; passes++) {
                    bool more = true;
                    long n;
                    for (n = 0; more; n++) {
                        snprintf(where, sizeof where, "main loop %s, thread %s, shift %d, %d passes, point %ld", main_cases[m].name, thread_cases[t].name, shifts[s], passes, n);
                        no_keys();
                        thread_cases[t].set_up(shifts[s]);
                        if (main_cases[m].batteries) {
                            battery_ready();
                            // a second after start-up, with the waits of the thread begun just now
                            if (thread_cases[t].set_up == th_gives_up || thread_cases[t].checks) fake_clock_set(1000);
                        }
                        questions = 0;
                        if (main_is_stopped) {
                            more = run_stopped(main_cases[m].step, thread_runs, n);
                        } else {
                            more = run_stopped(thread_runs, main_cases[m].step, n);
                        }
                        if (!more) { // the other side didn't run: let it run now, one after the other
                            if (main_is_stopped) thread_runs(); else main_cases[m].step();
                        }
                        settle();
                        check_wire();
                        CHECK(naa == thread_cases[t].checks);
                        if (main_is_stopped) CHECK(n70 == questions); else CHECK(n70 <= 1);
                        if (main_cases[m].batteries) {
                            // asked once when the second is over, whatever happened in between
                            fake_clock_set(3000);
                            settle();
                            check_wire();
                            CHECK(n53 >= 1 && n53 <= 2);
                        } else {
                            CHECK(n53 == 0);
                        }
                        if (failures > 20) return;
                    }
                    total_points += n - 1;
                    CHECK(n > 1);
                }
            }
        }
    }
}

// The real thing: the thread interrupts the main loop.
static void t_thread_interrupts_main_loop(void) { each_case(true); }
// The main loop runs while the thread waits for the serial port. Here it also runs at all other points of the thread, which
// the thread's priority rules out, so the lock alone is enough.
static void t_main_loop_runs_during_a_pass(void) { each_case(false); }

// ---- reports waiting to be sent again ----
static void ml_task(void) { md_main_task(); }
static void t_resending_is_interrupted(void) {
    bool more = true;
    passes    = 2;
    for (long n = 0; more; n++) {
        snprintf(where, sizeof where, "point %ld", n);
        no_keys();
        th_full(0);
        smsg_set_state(smsg_state_busy);
        ml_keys(); // no room: both wait
        report_extra_t r = {.report_id = REPORT_ID_CONSUMER, .usage = 0xE9};
        radio_host_driver.send_extra(&r);
        EXPECT(0xA3, 0xE9, 0x00);
        answer();
        md_thread_pass();
        more = run_stopped(ml_task, thread_runs, n);
        settle();
        // A1 always goes before A2. The media report has nothing to do with them: it goes first, or between them, if the
        // thread made room just after the keys found none.
        for (int i = want_n - 1; i > want_n - 3 && !wire_is(i, &want[i]); i--) {
            packet_t media = want[i];
            want[i]        = want[i - 1];
            want[i - 1]    = media;
        }
        check_wire();
    }
}

// ---- VIA data ----
static void feed_via(uint8_t n) {
    uint8_t b[35] = {0xAF, 0x60, 0x20};
    for (int i = 0; i < 32; i++) b[3 + i] = (uint8_t)(n * 32 + i);
    feed_with_sum(b, sizeof b);
}
static bool via_is(int at, uint8_t n) {
    for (int i = 0; i < 32; i++) {
        if (via_log[at][i] != (uint8_t)(n * 32 + i)) return false;
    }
    return true;
}
// `waiting` packets wait for the main loop, and two more arrive.
static void via_case(bool main_is_stopped, int waiting, int shift) {
    bool more = true;
    passes    = 1;
    for (long n = 0; more; n++) {
        snprintf(where, sizeof where, "%s is stopped, %d waiting, shift %d, point %ld", main_is_stopped ? "main loop" : "thread", waiting, shift, n);
        start(0x40, 0);
        for (int i = 0; i < shift; i++) {
            feed_via(7);
            md_thread_pass();
            md_main_task();
        }
        settle();
        fake_uart_reset();
        via_n = 0;
        for (int i = 0; i < waiting; i++) feed_via((uint8_t)i);
        if (waiting) md_thread_pass();
        feed_via((uint8_t)waiting);
        feed_via((uint8_t)(waiting + 1));
        more = main_is_stopped ? run_stopped(ml_task, thread_runs, n) : run_stopped(thread_runs, ml_task, n);
        md_thread_pass();
        settle();

        // In order and whole. Only what found all four places taken may be missing.
        int expected = 0;
        for (int i = 0; i < via_n; i++) {
            while (expected < waiting + 2 && !via_is(i, (uint8_t)expected)) expected++;
            CHECK(expected < waiting + 2);
            uint8_t reply[35] = {0xAF, 0x61, 0x20};
            memcpy(&reply[3], via_log[i], 32);
            expect_sum(reply, sizeof reply);
            expected++;
        }
        CHECK(via_n <= waiting + 2 && via_n >= (waiting + 2 > 4 ? 4 : waiting + 2));
        check_wire(); // and one reply each
        if (failures > 20) return;
    }
}
static void t_via_data_arrives_while_main_loop_takes_some(void) {
    for (int waiting = 0; waiting <= 4; waiting++) {
        for (int shift = 0; shift < 4; shift++) via_case(true, waiting, shift);
    }
}
static void t_main_loop_takes_via_data_during_a_pass(void) {
    for (int waiting = 0; waiting <= 4; waiting++) {
        for (int shift = 0; shift < 4; shift++) via_case(false, waiting, shift);
    }
}

// ---- identity check: a key report while the waiting is over ----
static void ident_asked(void) {
    no_keys();
    th_queues_check(0);
    md_thread_pass(); // queued at 1000
    settle();
    fake_uart_reset();
}
static void ml_key_a(void) {
    key(4);
    EXPECT(0xA1, 0, 0, 4, 0, 0, 0, 0, 0);
}
static bool held(uint32_t t, uint8_t code) {
    fake_clock_set(t);
    key(code);
    EXPECT(0xA1, 0, 0, code, 0, 0, 0, 0, 0);
    return !smsg_is_busy();
}
static void t_reply_comes_during_a_key_report(void) {
    bool more = true;
    passes    = 1;
    for (long n = 0; more; n++) {
        snprintf(where, sizeof where, "point %ld", n);
        ident_asked();
        uint8_t reply[17] = {0xAA, [13] = 5};
        feed_with_sum(reply, sizeof reply);
        fake_clock_set(2001);
        more = run_stopped(ml_key_a, thread_runs, n);
        settle();
        check_wire();
        CHECK(!held(9000, 5)); // nothing waits any more
        settle();
        check_wire();
    }
}
// The clock goes on a ms first, so the check is newer than anything the main loop has read.
static void thread_runs_later(void) {
    fake_clock_set(5001);
    thread_runs();
}
static void t_second_check_during_a_key_report(void) {
    bool more = true;
    passes    = 1;
    for (long n = 0; more; n++) {
        snprintf(where, sizeof where, "point %ld", n);
        ident_asked();
        fake_clock_set(4000);
        FEEDS(0x5B, 0x32);
        md_thread_pass();
        fake_clock_set(5000);
        more = run_stopped(ml_key_a, thread_runs_later, n);
        if (!more) thread_runs_later();
        settle();
        check_wire();
        CHECK(naa == 1);
        CHECK(held(6002, 5)); // the second check is waited for, whatever became of the first
        settle();
        check_wire();
    }
}

// ---- the radio state ----
static void ml_to_bt2(void) {
    cur = CONN_BT2;
    choose_devs(DEVS_BT2, false);
}
// "Connected" of Bluetooth 1 comes while the main loop changes to Bluetooth 2. A packet is on its way, so 32 can't go out first.
static void t_old_state_report_during_a_change(void) {
    bool more = true;
    passes    = 1;
    for (long n = 0; more; n++) {
        snprintf(where, sizeof where, "point %ld", n);
        start(0x40, 0);
        md_send_devctrl(0x31);
        md_thread_pass(); // on its way, not answered
        FEEDS(0x5B, 0x32);
        more = run_stopped(ml_to_bt2, thread_runs, n);
        if (!more) thread_runs();
        CHECK(*md_getp_state() == MD_STATE_DISCONNECTED);
    }
}

#ifdef EVERY_ACCESS
static void t_every_access_is_a_point(void) {
    long before = accesses;
    md_thread_pass();
    CHECK(accesses > before);
}
#endif

int main(void) {
#ifdef EVERY_ACCESS
    uint8_t here = 0;
    stack_start  = &here + 256;
#endif
    RUN(t_thread_interrupts_main_loop);
    RUN(t_main_loop_runs_during_a_pass);
    RUN(t_resending_is_interrupted);
    RUN(t_via_data_arrives_while_main_loop_takes_some);
    RUN(t_main_loop_takes_via_data_during_a_pass);
    RUN(t_reply_comes_during_a_key_report);
    RUN(t_second_check_during_a_key_report);
    RUN(t_old_state_report_during_a_change);
#ifdef EVERY_ACCESS
    RUN(t_every_access_is_a_point);
#endif
    printf("%d tests, %d failures, stopped at %ld points\n", tests, failures, total_points);
    return failures ? 1 : 0;
}
