// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// The change between USB, Bluetooth and 2.4 GHz, connecting again, and the rule for a sleeping computer.
//
// The route comes from the public transport.c and the order of the change from the public wireless.c, both in Westberry's
// qmk_westberry, keyboards/westberry/wireless. Changed: more steps in a change, no power switch for the USB pull-up, our own
// radio driver, the protocol is set where the current QMK keeps it, and a sleeping computer counts only with the cable in.

#include "quantum.h"
#include <hal.h>
#include "usb_main.h"
#include "usb_device_state.h"
#include "suspend.h"
#include "computer.h"
#include "connection.h"
#include "flow2_settings.h"
#include "lights.h"
#include "sleep.h"
#include "touch_bar.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"

#define COMPUTER_SLEEPS_MS 3000

_Static_assert((int)CONN_BT1 == DEVS_BT1 && (int)CONN_BT5 == DEVS_BT5 && (int)CONN_24G == DEVS_2G4, "the radio code uses the same numbers");

// In QMK, but in no header of it.
extern host_driver_t chibios_driver;
extern bool          last_suspend_state;
void                 last_matrix_activity_trigger(void);

static volatile conn_t current; // also read by the radio thread

void connection_start(void) {
    current = flow2_settings.connection;
}

conn_t connection_current(void) {
    return current;
}

conn_t connection_last_wireless(void) {
    return flow2_settings.last_wireless;
}

// ---- Route ----
//
// Where reports go is the host driver that QMK uses. QMK starts with USB's.

static bool route_is_usb(void) {
    return host_get_driver() == &chibios_driver;
}

// The main loop stands still for 50 ms here.
static void route_to_usb(void) {
    radio_release_all(); // only if connected
    if (!route_is_usb()) {
        // QMK then does the wake-up work when the computer has set the keyboard up.
        last_suspend_state = true;
        restart_usb_driver(&USB_DRIVER);
        host_set_driver(&chibios_driver);
    }
}

void connection_usb_off(void) {
    if (USB_DRIVER.state == USB_ACTIVE) {
        // As in stock. They never reach the computer, because USB stops at once.
        report_keyboard_t no_keys = {0};
        report_nkro_t     no_nkro = {0};

        host_keyboard_send(&no_keys);
        host_nkro_send(&no_nkro);
    }
    usbStop(&USB_DRIVER);
    usbDisconnectBus(&USB_DRIVER);
}

void connection_usb_on(void) {
    if (current == CONN_USB && USB_DRIVER.state == USB_STOP) {
        restart_usb_driver(&USB_DRIVER);
    }
}

// Also called when the radio is the route already. Then it changes nothing.
static void route_to_radio(void) {
    connection_usb_off();
    if (route_is_usb()) {
        host_set_driver(&radio_host_driver);
        usb_device_state_set_protocol(USB_PROTOCOL_REPORT);
    }
}

// ---- The change ----

static void save(conn_t to) {
    flow2_settings.connection = to;
    if (conn_is_bluetooth(to)) {
        flow2_settings.last_bluetooth = to;
    }
    if (conn_is_wireless(to)) {
        flow2_settings.last_wireless = to;
    }
    flow2_settings_save();
}

void connection_switch(conn_t from, conn_t to, bool pair) {
    if (to >= CONN_COUNT) {
        return;
    }
    if (touch_bar_let_go()) {
        clear_keyboard(); // for the computer used so far
    }
    if (from != CONN_USB && to == CONN_USB) {
        route_to_usb();
    } else if (from == CONN_USB && to != CONN_USB) {
        route_to_radio();
    }

    last_matrix_activity_trigger();
    sleep_drop_requests();
    if (!radio_awake()) {
        sleep_wake_again();
    }

    current = to;             // before the next line, see connection.h
    md_devs_change(to, pair); // radio state and host LEDs, then the packets
    lights_connection_chosen(to, pair);
    save(to);
    md_devs_chosen(to); // the last packet, after saving
}

// ---- Main loop ----

void connection_pass(void) {
    if (current == CONN_USB) {
        lights_end_pattern();
        return;
    }
    if (lights_waiting()) {
        last_matrix_activity_trigger();
        return;
    }
    if (*md_getp_state() != MD_STATE_CONNECTED && radio_awake() && !sleep_is_dark()) {
        connection_switch(CONN_USB, current, false); // "from USB" makes the radio the route in any case
    }
}

void connection_computer_pass(void) {
    static bool     noted;
    static uint32_t since;

    if (!route_is_usb() || USB_DRIVER.state != USB_SUSPENDED || !computer_cable_in()) {
        noted = false;
        return;
    }
    if (!noted) {
        noted = true;
        since = timer_read32();
    }
    if (timer_elapsed32(since) >= COMPUTER_SLEEPS_MS) {
        noted = false; // and again 3 s later
        suspend_power_down();
    }
}
