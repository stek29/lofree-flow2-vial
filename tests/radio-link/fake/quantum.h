// SPDX-License-Identifier: GPL-2.0-or-later
// Small stand-in for the QMK calls that module.c uses.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

uint32_t sync_timer_read32(void);
uint32_t sync_timer_elapsed32(uint32_t last);
