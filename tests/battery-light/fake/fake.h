// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "battery_light.h"

enum { CH_CHARGE = 0, CH_LOW = 1 };

typedef struct { uint32_t t; int ch; uint8_t v; } write_t;
typedef struct { uint32_t t; uint8_t b[3]; } msg_log_t;

#define MAX_LOG 4096
extern write_t   writes[MAX_LOG];
extern int       nwrites;
extern msg_log_t msgs[MAX_LOG];
extern int       nmsgs;
extern uint32_t  sleep_requests[64];
extern int       nsleep;
extern int       hw_sleep_calls, hw_wake_calls, hw_init_calls;

extern uint32_t now_ms;
extern bool     pin_cable, pin_charging_high;
extern uint8_t  level;
extern uint32_t last_activity;
extern bl_power_t power_state;
extern bool     factory_reset;

void fake_reset(void);
