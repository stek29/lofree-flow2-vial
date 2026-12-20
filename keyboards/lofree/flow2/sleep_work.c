// SPDX-License-Identifier: GPL-2.0-or-later

// The work before a sleep and after waking up. The steps that call it are in wireless/lowpower.c.
//
// suspend_power_down_kb() and suspend_wakeup_init_kb() are QMK's hooks inside suspend_power_down() and suspend_wakeup_init(). They
// also run when the computer at the cable falls asleep and wakes up, without a sleep of ours.

#include "quantum.h"
#include "mousekey.h"
#include "suspend.h"
#include "battery_light.h"
#include "connection.h"
#include "flow2.h"
#include "lights.h"
#include "long_press.h"
#include "sleep.h"
#include "touch_bar.h"
#include "wireless/lowpower.h"
#include "wireless/module.h"
#include "wireless/radio_driver.h"
#include "wireless/smsg.h"

// How long the radio has for the command that lets it sleep.
#define RADIO_SLEEP_MS 400

static void wait_for_empty_queue(void) {
    while (smsg_is_busy()) {
        wait_ms(1);
    }
}

// ---- Before ----

// Before switching off or sleep on low battery. Media and system keys are left out by the radio driver once that has begun, so this comes first.
void lpwr_release_keys(void) {
    if (md_selected_device() == DEVS_USB || *md_getp_state() != MD_STATE_CONNECTED) {
        return;
    }
    clear_mods();
    clear_weak_mods();
    clear_keys();
    send_keyboard_report();

    // QMK doesn't compare mouse reports with the last one, and with nothing down nothing must go out.
    report_mouse_t mouse = mousekey_get_report();

    mousekey_clear();
    if (mouse.buttons || mouse.x || mouse.y || mouse.v || mouse.h) {
        mousekey_send();
    }
    host_consumer_send(0);
    host_system_send(0);
    wait_for_empty_queue();
}

// The end of step 1. Then QMK switches the backlight and the Caps Lock light off and waits 17 ms.
void suspend_power_down_kb(void) {
    battery_light_enter_sleep(); // the charger's pin too
    lights_off();
    touch_bar_sleep_prepare();
    if (connection_current() == CONN_USB && (sleep_is_switching_off() || !touch_bar_ext_cable_in())) {
        connection_usb_off();
        sleep_request_off(); // as in stock. Waking up drops it
    }
    suspend_power_down_user();
}

// The end of step 2, right before the pins are armed.
// A connected radio isn't told anything, it has its own sleep times.
void lpwr_stop_hook_pre(void) {
    // It can be on again: the step 100 ms after a start with the slider on off, or a backlight key during step 2. Stock leaves the light on
    // here, and then the chip doesn't stop and slider and cable can't restart it.
    lights_dark();
    if (lpwr_get_mode() == LPWR_MODE_LOW_BATTERY || (md_selected_device() != DEVS_USB && *md_getp_state() != MD_STATE_CONNECTED)) {
        md_send_devctrl(MD_SND_CMD_DEVCTRL_USB);
        for (uint16_t i = 0; i < RADIO_SLEEP_MS; i++) {
            wait_for_empty_queue();
            wait_ms(1);
        }
    }
    touch_bar_sleep_final();
}

// ---- After ----

void lpwr_stop_hook_post(void) {
    touch_bar_sleep_over();
}

// QMK has already forgotten all keys and loaded the saved backlight.
void suspend_wakeup_init_kb(void) {
    conn_t conn = connection_current();

    touch_bar_wakeup();
    battery_light_wake();
    lights_on();
    long_press_forget();
    connection_usb_on();
    connection_switch(conn, conn, false);
    battery_light_charger_back();
    suspend_wakeup_init_user();
}

// The matrix forgets its keys at the end of waking up, as in stock. QMK keeps a second copy of them that nobody else can change:
// seeing the keys gone, it would send releases for those still held, and presses again 5 ms later. So for the one pass in which it
// finds them gone, it is told not to handle changes, and only its copy is cleared.
static bool keys_dont_count;

// QMK asks this when the matrix has changed.
bool should_process_keypress(void) {
    return !keys_dont_count;
}

void sleep_work_keys_count(void) {
    keys_dont_count = false;
}

void lpwr_wakeup_hook(void) {
    sleep_end_dark();
    if (get_highest_layer(default_layer_state) <= LAYER_MAC_FN) {
        radio_send_layers(true); // nothing for Windows, as in stock
    }
    matrix_init();
    keys_dont_count = true;
}
