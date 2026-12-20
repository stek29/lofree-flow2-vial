// SPDX-License-Identifier: GPL-2.0-or-later

// The parts of the radio code that need ChibiOS or the chip itself. Tests replace them.

#include <ch.h>
#include "module.h"

// The highest normal priority, so the thread interrupts the main loop. The working area is 4304 bytes in all with
// QMK's ChibiOS settings, the same as in stock.
#define MD_THREAD_PRIORITY HIGHPRIO
#define MD_THREAD_STACK 4096
#define MD_THREAD_PAUSE_US 50

// The 12 bytes on the chip's information page that stock uses as serial number.
#define MD_SERIAL_ADDRESS 0x1FFFF204

static THD_WORKING_AREA(md_thread_area, MD_THREAD_STACK);

static THD_FUNCTION(md_thread, arg) {
    (void)arg;

    while (true) {
        md_thread_pass();
        chThdSleepMicroseconds(MD_THREAD_PAUSE_US);
    }
}

void md_thread_start(void) {
    chThdCreateStatic(md_thread_area, sizeof(md_thread_area), MD_THREAD_PRIORITY, md_thread, NULL);
}

void md_read_serial(uint8_t *out) {
    const volatile uint8_t *serial = (const volatile uint8_t *)MD_SERIAL_ADDRESS;

    for (uint8_t i = 0; i < MD_SERIAL_LEN; i++) {
        out[i] = serial[i];
    }
}

// What newlib's srand(seed) and rand() give, as in stock, without changing the rand() that the rest of QMK uses.
uint32_t md_ident_random(uint32_t seed) {
    return (uint32_t)((seed * 6364136223846793005ULL + 1) >> 32) & 0x7FFFFFFF;
}
