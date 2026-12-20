// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "bootloader.h"
#include "settings_reset.h"
#include "battery_light_hw.h"
#include "lights.h"
#include "wireless/module.h"

// The low battery light goes on and off with the backlight.
#define RESET_LOW_LIGHT 95

#define RESET_HALF_MS 500
#define RESET_ERASE_AFTER 4 // halves
#define RESET_RESTART_AFTER 5

static bool     running;
static bool     lit;
static bool     write_due; // "lit" isn't written yet
static uint32_t half_since;
static uint8_t  halves; // how many are over

static void flash(bool on) {
    battery_light_hw_set_low_light(on ? RESET_LOW_LIGHT : 0);
    lights_flash(on);
}

static void erase(void) {
    static const char *const names[] = {MD_BT1_NAME, MD_BT2_NAME, MD_BT3_NAME};

    for (uint8_t i = 0; i < ARRAY_SIZE(names); i++) {
        md_send_devctrl(MD_SND_CMD_DEVCTRL_BT1 + i);
        md_send_devctrl(MD_SND_CMD_DEVCTRL_CLEAN);
        md_send_devinfo(names[i]);
        md_send_devctrl(MD_SND_CMD_DEVCTRL_PAIR);
    }
    eeconfig_disable(); // the next start writes the factory values
}

void settings_reset_start(void) {
    if (running) {
        return;
    }
    running    = true;
    lit        = true;
    write_due  = true;
    halves     = 0;
    half_since = timer_read32();
    settings_reset_pass();
}

bool settings_reset_running(void) {
    return running;
}

// As with the connection light, the lights are written first and the time looked at after that. Each half counts from the
// pass that saw the end of the last one, so the delays of a slow loop add up.
void settings_reset_pass(void) {
    if (!running) {
        return;
    }
    if (write_due) {
        write_due = false;
        flash(lit);
    }
    if (timer_elapsed32(half_since) < RESET_HALF_MS) {
        return;
    }
    half_since = timer_read32();
    halves++;
    if (halves == RESET_ERASE_AFTER) {
        erase();
    } else if (halves == RESET_RESTART_AFTER) {
        mcu_reset();
        return;
    }
    lit       = !lit;
    write_due = true;
}
