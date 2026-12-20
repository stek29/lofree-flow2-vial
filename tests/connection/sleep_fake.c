// SPDX-License-Identifier: GPL-2.0-or-later
#include "quantum.h"
#include "battery_light.h"
#include "sleep.h"
#include "slider.h"
#include "sleep_fake.h"
#include "touch_bar.h"
#include "wireless/lowpower.h"
#include "wireless/module.h"

sleep_step_t sleep_step;
bool         dark;
int          requests, wake_agains;
uint32_t     idle_asked;

bool sleep_is_dark(void) { return dark; }
bool sleep_is_slider_dark(void) { return slider_read_pins() == SLIDER_OFF; }
void sleep_end_dark(void) { dark = false; }
void sleep_leave_dark(void) {}
void sleep_start(void) {}
void sleep_slider_pass(void) {}
void sleep_request_off(void) {}
bool sleep_is_switching_off(void) { return false; }
lpwr_mode_t lpwr_get_mode(void) { return LPWR_MODE_TIMEOUT; }
void sleep_pass(void) {
    if (requests && sleep_step == STEP_AWAKE) {
        requests   = 0;
        sleep_step = STEP_GOING_TO_SLEEP;
    }
}
void sleep_request_idle(void) {
    requests++;
    idle_asked = timer_read32();
}
void sleep_drop_requests(void) { requests = 0; }
void sleep_wake_again(void) {
    sleep_step = STEP_WAKING;
    wake_agains++;
}

bool       radio_awake(void) { return sleep_step == STEP_AWAKE; }
void       radio_host_state(bool awake) { (void)awake; }
void       radio_wake_for_data(void) {}
bool       radio_switching_off(void) { return false; }
bl_power_t battery_light_power_state(void) { return BL_POWER_AWAKE; }
void       battery_light_request_sleep(void) {}
bool       touch_bar_ext_dark(void) { return dark; }
void       touch_bar_ext_leave_dark(void) {}
bool       touch_bar_ext_switched_off(void) { return false; }
bool       touch_bar_ext_keys_allowed(void) { return radio_awake() && !sleep_is_dark() && slider_read_pins() != SLIDER_OFF; }
