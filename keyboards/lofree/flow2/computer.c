// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include <hal.h>
#include "usb_main.h"
#include "usb_device_state.h"
#include "computer.h"
#include "connection.h"
#include "touch_bar.h"

#define COMPUTER_ASLEEP_MS 3000
#define COMPUTER_WAKE_WAIT_MS 1000

// In the USB status: the computer allows us to wake it.
#define COMPUTER_STATUS_MAY_WAKE 2

static bool     suspend_noted;
static uint32_t suspend_time;

// QMK calls this in the main loop after each change of the USB state.
void notify_usb_device_state_change_kb(struct usb_device_state state) {
    if (state.configure_state != USB_DEVICE_STATE_SUSPEND) {
        suspend_noted = false;
    } else if (!suspend_noted) {
        suspend_noted = true;
        suspend_time  = timer_read32();
    }
    notify_usb_device_state_change_user(state);
}

bool computer_cable_in(void) {
    return gpio_read_pin(COMPUTER_PIN_CABLE);
}

// The matrix after debounce, which already has the event being handled.
static bool any_key_down(void) {
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        if (matrix_get_row(row)) {
            return true;
        }
    }
    return false;
}

void computer_wake_for_key(void) {
    if (!any_key_down() || !computer_cable_in() || !touch_bar_ext_usb_selected() || !touch_bar_ext_usb_suspended()) {
        return;
    }
    if (!suspend_noted || timer_elapsed32(suspend_time) < COMPUTER_ASLEEP_MS || !touch_bar_ext_usb_wakeup_allowed()) {
        return;
    }
    touch_bar_ext_usb_send_wakeup();
    wait_ms(COMPUTER_WAKE_WAIT_MS);
}

// ---- For the touch bar ----

bool touch_bar_ext_usb_selected(void) {
    return connection_current() == CONN_USB;
}

bool touch_bar_ext_cable_in(void) {
    return computer_cable_in();
}

bool touch_bar_ext_usb_suspended(void) {
    return USB_DRIVER.state == USB_SUSPENDED;
}

bool touch_bar_ext_usb_suspend_time(uint32_t *since) {
    *since = suspend_time;
    return suspend_noted;
}

bool touch_bar_ext_usb_wakeup_allowed(void) {
    return USB_DRIVER.status & COMPUTER_STATUS_MAY_WAKE;
}

void touch_bar_ext_usb_send_wakeup(void) {
    usbWakeupHost(&USB_DRIVER);
}
