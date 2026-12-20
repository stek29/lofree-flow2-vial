// SPDX-License-Identifier: GPL-2.0-or-later
// The few names of ChibiOS that radio_hw.c uses. 208 is what ChibiOS adds to the stack with QMK's settings.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define HIGHPRIO 255
#define THD_WORKING_AREA(name, stack) uint8_t name[(stack) + 208]
#define THD_FUNCTION(name, arg) void name(void *arg)

void *chThdCreateStatic(void *area, size_t size, int priority, void (*function)(void *), void *arg);
void  chThdSleepMicroseconds(uint32_t us);

// All interrupts off and on again, by PRIMASK. Only the tests that stop the chip have them.
void chSysDisable(void);
void chSysEnable(void);
#define __ISB()

// Test controls
extern size_t fake_thread_area;
extern int    fake_thread_priority;
extern void (*fake_thread_function)(void *);
extern int      fake_sleeps;
extern uint32_t fake_sleep_us;
void            fake_thread_run(int count); // runs the thread until it has slept this often
