// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// A plain byte, so a value damaged in the settings can still be held and tested.
typedef uint8_t conn_t;

enum {
    CONN_USB = 0,
    CONN_BT1,
    CONN_BT2,
    CONN_BT3,
    CONN_BT4,
    CONN_BT5,
    CONN_24G,
    CONN_COUNT
};

static inline bool conn_is_bluetooth(conn_t c) {
    return c >= CONN_BT1 && c <= CONN_BT5;
}

static inline bool conn_is_wireless(conn_t c) {
    return conn_is_bluetooth(c) || c == CONN_24G;
}

// Provided by the connection part.
//
// connection_current() is called from the main loop and from the radio thread, which can interrupt the main loop at any
// point, also in the middle of connection_switch(). So it must only return a variable of one byte: no waiting, no lock, no
// settings read, no QMK functions. A change must write the new connection to that variable once, without other
// values in between, and before md_devs_change() is called.
conn_t connection_current(void);
// The other two are called from the main loop only, never from the radio thread.
conn_t connection_last_wireless(void);
// The whole change is done when it returns. Going to USB takes 50 ms. A "to" that doesn't exist is ignored.
// "from" only decides whether typing moves between USB and the radio.
void connection_switch(conn_t from, conn_t to, bool pair);

// Takes the saved connection. Call once at start-up, after the settings are loaded and before the radio is started.
void connection_start(void);
// Call on every pass of the main loop, but not before the step 100 ms after the start: chooses a lost connection again.
void connection_pass(void);
// Call on every pass of the main loop, after the lights: prepares for sleep when the computer at the cable has slept for 3 s.
void connection_computer_pass(void);

// For the sleep part. USB off: off the bus and stopped, as in a change to wireless. The connection stays.
void connection_usb_off(void);
// USB on the bus again, if it is the connection and was stopped. The main loop stands still for 50 ms then.
void connection_usb_on(void);
