// SPDX-License-Identifier: GPL-2.0-or-later
// A chip that stops. The firmware runs in a thread of its own, and the test and the firmware take turns. Inside the stop the
// firmware waits, time stands still, and the test goes on. Only an edge on a pin that was armed gets the firmware out of it.
#pragma once
#include "board.h"
#include <hal.h>

void power_on(void);     // start(), and the first pass
void go(uint32_t ms);    // passes of the main loop, one each ms. Ends early when the chip stops or restarts
int  until_stop(void);   // the same until the chip stops: how many ms that took. -1 if it doesn't within 5 s, or restarts

extern bool stopped;
extern int  stops;         // how often the chip was stopped so far
extern int  straight;      // how often it went straight through
extern int  pin_interrupts;
extern bool interrupt_waits;        // some other interrupt waits at the next stop
extern void (*before_lock)(void);   // called once, between arming and the lock
extern void (*before_wfi)(void);    // called once, between clearing the waiting interrupts and the stop

// What happens outside. Each changes the pins and makes their edges.
void key(place_t key, bool closed);
void slider(slider_place_t place);
void cable(bool in);
void radio_byte(void);   // the first byte of a packet. While stopped it is lost
void touch_byte(void);   // the same from the touch bar

// What was done to the chip since the last forget_chip(), as words:
//   exti-reset, C15+ armed for rising, C11- falling, A1* both, lock, irqInit, block1, WFI, block2, clocks, UART1.., C11-serial, matrix-pins, unlock
extern char chip_log[];
void forget_chip(void);
extern chip_t at_irq_init, at_block1, at_wfi, at_block2, at_clocks, at_unlock; // the registers then
