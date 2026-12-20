// SPDX-License-Identifier: GPL-2.0-or-later
// A sleep part for tests. It only has what the others ask of it: its step, the dark state and the requests.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { STEP_AWAKE, STEP_GOING_TO_SLEEP, STEP_ASLEEP, STEP_WAKING } sleep_step_t;

extern sleep_step_t sleep_step;
extern bool         dark;
extern int          requests;     // that wait. An idle request is carried out by the next step: going to sleep, and no further
extern int          wake_agains;  // how often the delay of waking up was started again
extern uint32_t     idle_asked;   // when idle sleep was asked for last, 0 if never
