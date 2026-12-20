// SPDX-License-Identifier: GPL-2.0-or-later
// What the radio, the battery light and the touch bar ask of the sleep part. The rest is in test_keys.c.
#include "battery_light.h"
#include "sleep.h"
#include "slider.h"
#include "touch_bar.h"
#include "wireless/lowpower.h"
#include "wireless/module.h"

void       radio_host_state(bool awake) { (void)awake; }
void       radio_wake_for_data(void) {}
bool       radio_switching_off(void) { return false; }
bl_power_t battery_light_power_state(void) { return BL_POWER_AWAKE; }
void       battery_light_request_sleep(void) {}
bool       sleep_is_slider_dark(void) { return false; }
void       sleep_end_dark(void) {}
void       sleep_start(void) {}
void       sleep_pass(void) {}
void       sleep_slider_pass(void) {}
void       sleep_request_off(void) {}
bool       sleep_is_switching_off(void) { return false; }
lpwr_mode_t lpwr_get_mode(void) { return LPWR_MODE_TIMEOUT; }
void       sleep_request_idle(void) {}
void       sleep_drop_requests(void) {}
void       sleep_wake_again(void) {}
bool       touch_bar_ext_dark(void) { return false; }
void       touch_bar_ext_leave_dark(void) {}
bool       touch_bar_ext_switched_off(void) { return false; }
bool       touch_bar_ext_keys_allowed(void) { return radio_awake() && !sleep_is_dark() && slider_read_pins() != SLIDER_OFF; }
