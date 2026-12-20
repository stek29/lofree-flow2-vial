// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>

// Erasing the settings: the lights flash twice, the Bluetooth pairings and the settings go, and the keyboard restarts.

// Starts it. Does nothing while it runs. It can't be stopped.
void settings_reset_start(void);
// Call on every pass of the main loop.
void settings_reset_pass(void);
bool settings_reset_running(void);
