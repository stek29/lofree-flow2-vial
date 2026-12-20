// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "connection.h"

typedef enum {
    LIGHT_MODE_OFF = 0,
    LIGHT_MODE_STEADY,
    LIGHT_MODE_BREATHING,
    LIGHT_MODE_WAVE, // breathing that rolls from the top row to the bottom
} light_mode_t;

// Lofree's own settings: the four bytes that QMK keeps for the keyboard. The rest of the settings is QMK's.
typedef struct {
    light_mode_t light_mode;
    bool         touch_bar_on;
    bool         media_swap;   // Fn + number row gives F1 to F12
    bool         number_row_f; // number row gives F1 to F12
    conn_t       connection;
    conn_t       last_bluetooth;
    conn_t       last_wireless;
} flow2_settings_t;

// In use now. Change a field, then call flow2_settings_save().
extern flow2_settings_t flow2_settings;

// Reads them. Values that don't exist become the factory value, without saving. Four zero bytes are a first start: then
// the factory values are saved and NKRO is switched on.
void flow2_settings_load(void);
// Writes only what changed.
void flow2_settings_save(void);
