// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#define HAL_USE_GPT TRUE    // backlight
#define HAL_USE_PWM TRUE    // charging and low battery light
#define HAL_USE_SERIAL TRUE // radio and touch bar
#define HAL_USE_SPI TRUE    // settings flash

// Needed to wake from sleep.
#define PAL_USE_CALLBACKS TRUE

#include_next <halconf.h>
