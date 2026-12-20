// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>

// Breathing becomes a wave from the top band to the bottom one. Call before breathing_enable(). breathing_disable() ends it too.
void backlight_wave(bool on);
bool backlight_is_wave(void);
