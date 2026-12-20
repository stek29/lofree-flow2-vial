// SPDX-License-Identifier: GPL-2.0-or-later
// Stand-in for QMK's lock. It counts how deep it is taken, and tells the thread tests before and after.
#pragma once

int  fake_lock(void);
void fake_unlock(const int *saved);

#define ATOMIC_BLOCK_RESTORESTATE for (int lock_saved __attribute__((__cleanup__(fake_unlock))) = fake_lock(), lock_once = 1; lock_once; lock_once = 0)

// Test controls
extern int fake_lock_depth;
extern int fake_lock_errors;    // the serial port was used with the lock taken
extern void (*fake_point)(void); // called where another thread could run: around the lock and while sending
