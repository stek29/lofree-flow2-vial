// SPDX-License-Identifier: GPL-2.0-or-later
// QMK's tmk_core/protocol/host_driver.h.
#pragma once

#include <stdint.h>
#include "report.h"

typedef struct {
    uint8_t (*keyboard_leds)(void);
    void (*send_keyboard)(report_keyboard_t *);
    void (*send_nkro)(report_nkro_t *);
    void (*send_mouse)(report_mouse_t *);
    void (*send_extra)(report_extra_t *);
#ifdef RAW_ENABLE
    void (*send_raw_hid)(uint8_t *, uint8_t);
#endif
} host_driver_t;
