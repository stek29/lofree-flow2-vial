// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* ---- Layer 1: bytes to frames ---------------------------------------- */

#define TB_FRAME_POSITION 0x66
#define TB_FRAME_COMMAND  0x80
#define TB_FRAME_ANSWER   0x61

typedef struct {
    uint8_t type;
    uint8_t value;
    uint8_t end;
} tb_frame_t;

typedef struct {
    uint8_t buf[2];
    uint8_t len;
} tb_parser_t;

// Feeds one byte. Returns true when a well-formed frame is complete in *out.
bool tb_parser_feed(tb_parser_t *p, uint8_t byte, tb_frame_t *out);

/* ---- Layer 2: positions to steps ------------------------------------- */

typedef enum { TB_STEP_NONE = 0, TB_STEP_RISING, TB_STEP_FALLING } tb_step_t;

typedef struct {
    uint8_t  last;
    int8_t   dir;   // rising is negative
    int8_t   doubt;
    bool     has_time;
    uint32_t time;
} tb_touch_t;

// Applies the 50 ms rule, then tells whether pos equals the last position.
bool tb_touch_is_repeat(tb_touch_t *t, uint8_t pos, uint32_t now);
// Handles one position. 'now' is the time when handling starts.
tb_step_t tb_touch_position(tb_touch_t *t, uint8_t pos, uint32_t now);
// Call at the end of handling a position (after any waiting).
void tb_touch_done(tb_touch_t *t, uint32_t now);

/* ---- Layer 3: steps, taps and holds to keys -------------------------- */

// The place of the tap key in the matrix. It has no switch. vial.json shows it beside the knob.
#define TOUCH_BAR_TAP_ROW 4
#define TOUCH_BAR_TAP_COL 3

/* ---- Commands -------------------------------------------------------- */

void touch_bar_send_on(void);
void touch_bar_send_off(void);
void touch_bar_send_value(uint8_t n); // limited to 0xF0

/* ---- For the keyboard code ------------------------------------------- */

void touch_bar_init(void);   // after settings, pins, lights, slider and radio are set up
void touch_bar_task(void);   // every round of the main loop
void touch_bar_toggle(void); // Fn+Space held for 2 s
void touch_bar_set_options(uint32_t value); // the saved layout options of Vial, bits 0 to 4

// The connection changes: the tap key is released in the next touch_bar_task(), not at once, as this can be called in the middle of
// QMK's handling of a key. Returns true if it is down.
bool touch_bar_let_go(void);

void touch_bar_sleep_prepare(void); // when going to sleep, before anything else
void touch_bar_sleep_final(void);   // just before the chip stops
void touch_bar_sleep_over(void);    // the chip runs again and will wake up: undoes the one before
void touch_bar_wakeup(void);        // on every wake-up
bool touch_bar_may_wake_by_touch(bool idle_sleep);

/* ---- To be supplied by the keyboard code ------------------------------ */

bool touch_bar_ext_enabled(void);              // the saved on/off setting
void touch_bar_ext_set_enabled(bool enabled);  // sets and saves at once
bool touch_bar_ext_usb_selected(void);         // connection is USB (not wireless)
bool touch_bar_ext_cable_in(void);
bool touch_bar_ext_usb_suspended(void);
bool touch_bar_ext_usb_suspend_time(uint32_t *since); // false if not noted yet
bool touch_bar_ext_usb_wakeup_allowed(void);
void touch_bar_ext_usb_send_wakeup(void);      // USB resume signal
void touch_bar_ext_note_activity(void);
bool touch_bar_ext_dark(void);                 // light off, wireless, cable in, idle
// Starts the normal wake-up. Must clear the dark and the off state together: when both
// are set, this is all one position needs, and it then goes on as usual.
void touch_bar_ext_leave_dark(void);
bool touch_bar_ext_keys_allowed(void);         // false with the slider on off, when dark, and from the decision to sleep until awake again
bool touch_bar_ext_switched_off(void);         // slider "off" state has been reached
