// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The computer at the USB cable: is it there, does it sleep, waking it. The functions of touch_bar.h that ask for this
// are in computer.c too.

#define COMPUTER_PIN_CABLE C15

// The cable's pin is high with the cable in.
bool computer_cable_in(void);
// If typing goes to USB and the computer has been asleep for 3 s or more: wakes it, if it allows that, and then
// waits 1 s. Nothing else runs in that time, as in stock.
void computer_wake_for_key(void);
