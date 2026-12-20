// SPDX-License-Identifier: GPL-2.0-or-later
#include <string.h>
#include "quantum.h"
#include "uart.h"
#include "atomic_util.h"

#define TX_MAX 1024
#define RX_MAX 1024

static uint32_t now;
static struct {
    uint32_t time;
    uint32_t len;
    uint8_t  data[64];
} tx[TX_MAX];
static uint32_t ntx;
static uint8_t  rx[RX_MAX];
static uint32_t rx_head, rx_tail;

int fake_lock_depth;
int fake_lock_errors;
void (*fake_point)(void);

static void point(void) {
    if (fake_point) fake_point();
}
int fake_lock(void) {
    point();
    return fake_lock_depth++;
}
void fake_unlock(const int *saved) {
    fake_lock_depth = *saved;
    point();
}

uint32_t sync_timer_read32(void) { return now; }
uint32_t sync_timer_elapsed32(uint32_t last) { return now - last; }
void     fake_clock_set(uint32_t ms) { now = ms; }

void uart_init(uint32_t baud) { (void)baud; }

// The real one can wait for room after any byte, and the main loop runs meanwhile.
void uart_transmit(const uint8_t *data, uint16_t length) {
    if (fake_lock_depth) fake_lock_errors++;
    point();
    if (ntx < TX_MAX && length <= sizeof(tx[0].data)) {
        tx[ntx].time = now;
        tx[ntx].len  = length;
        uint32_t i = ntx++;
        for (uint16_t b = 0; b < length; b++) {
            if (b == length / 2) point();
            tx[i].data[b] = data[b];
        }
    }
    point();
}

bool    uart_available(void) { return rx_head != rx_tail; }
uint8_t uart_read(void) {
    uint8_t b = rx[rx_head++];
    if (rx_head == rx_tail) rx_head = rx_tail = 0; // long runs feed more than the buffer holds
    return b;
}

void fake_uart_reset(void) {
    ntx     = 0;
    rx_head = rx_tail = 0;
}

void fake_uart_feed(const uint8_t *data, uint32_t length) {
    for (uint32_t i = 0; i < length && rx_tail < RX_MAX; i++) rx[rx_tail++] = data[i];
}

uint32_t       fake_tx_count(void) { return ntx; }
uint32_t       fake_tx_time(uint32_t i) { return tx[i].time; }
uint32_t       fake_tx_len(uint32_t i) { return tx[i].len; }
const uint8_t *fake_tx_data(uint32_t i) { return tx[i].data; }

// ---- host driver and raw HID, as QMK's host.c and raw_hid.c have them ----
#include "host.h"
#include "raw_hid.h"

static host_driver_t *driver;
void           host_set_driver(host_driver_t *d) { driver = d; }
host_driver_t *host_get_driver(void) { return driver; }

void raw_hid_send(uint8_t *data, uint8_t length) {
#ifdef RAW_ENABLE
    if (driver && driver->send_raw_hid) driver->send_raw_hid(data, length);
#else
    (void)data;
    (void)length;
#endif
}

// ---- ChibiOS: one thread, run by the test ----
#include <setjmp.h>
#include "ch.h"

size_t  fake_thread_area;
int     fake_thread_priority;
void (*fake_thread_function)(void *);
int      fake_sleeps;
uint32_t fake_sleep_us;
static int     rounds;
static jmp_buf leave;

void *chThdCreateStatic(void *area, size_t size, int priority, void (*function)(void *), void *arg) {
    (void)arg;
    fake_thread_area     = size;
    fake_thread_priority = priority;
    fake_thread_function = function;
    return area;
}
void chThdSleepMicroseconds(uint32_t us) {
    fake_sleeps++;
    fake_sleep_us = us;
    if (--rounds <= 0) longjmp(leave, 1);
}
void fake_thread_run(int count) {
    rounds      = count;
    fake_sleeps = 0;
    if (setjmp(leave) == 0) fake_thread_function(NULL);
}
