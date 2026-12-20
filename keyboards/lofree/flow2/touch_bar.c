// SPDX-License-Identifier: GPL-2.0-or-later
#include "touch_bar.h"

#include <string.h>

#include "quantum.h"
#include "touch_bar_hw.h"

#define END_A 0x65
#define END_B 0x0A

#define CMD_ON  0x00
#define CMD_OFF 0xFF
#define CMD_MAX 0xF0
#define CMD_SAVING 10

#define REPEAT_MS       50
#define ANSWER_WAIT_MS  1000
#define TOUCH_GAP_MS    50
#define SUSPEND_MIN_MS  3000
#define WAKE_WINDOW_MS  200
#define WAKE_PAUSE_MS   1000

#define TAP_MIN_MS   20
#define TAP_MAX_MS   650
#define TAP_START_MS 500
#define POS_MIN      1
#define POS_MAX      50

// The two choices in Vial's Layout tab, in the order of vial.json
#define HOLD_NEVER 0
static const uint16_t hold_choices[8]  = {100, 50, 75, 150, 200, 300, 500, HOLD_NEVER};
static const uint8_t  range_choices[4] = {7, 3, 5, 10};

// Not in st: QMK sets them before touch_bar_init().
static uint16_t hold_ms   = 100;
static uint8_t  tap_range = 7;

static const uint8_t answer_bytes[3] = {TB_FRAME_ANSWER, 0x0D, 0x0A};

static struct {
    tb_parser_t parser;
    tb_touch_t  touch;
    // newest command, until the bar answers
    bool     pending;
    uint8_t  cmd[3];
    // start of the 50 ms count; not valid until a round has run with nothing pending
    bool     ref_valid;
    uint32_t ref;
    // time noted when a computer wake-up was attempted
    bool     wake_valid;
    uint32_t wake_time;
    // the touch under way, to find out whether it is a tap
    bool     touching;
    bool     no_tap; // whatever else it does. No hold either
    bool     held;   // the tap key is down
    bool     let_go; // and must be released with the next round
    uint8_t  low, high;
    uint32_t first, last;
    // the first 500 ms after power-on are over
    bool started;
} st;

static uint32_t since(uint32_t t) {
    return (uint32_t)(timer_read32() - t);
}

/* ---- Layer 1 --------------------------------------------------------- */

bool tb_parser_feed(tb_parser_t *p, uint8_t byte, tb_frame_t *out) {
    switch (p->len) {
        case 0:
            if (byte == TB_FRAME_ANSWER || byte == TB_FRAME_POSITION || byte == TB_FRAME_COMMAND) {
                p->buf[0] = byte;
                p->len    = 1;
            }
            return false;
        case 1:
            p->buf[1] = byte;
            p->len    = 2;
            return false;
        default:
            // A bad end byte drops all three; it is not looked at as a new start.
            p->len = 0;
            if (byte != END_A && byte != END_B) {
                return false;
            }
            out->type  = p->buf[0];
            out->value = p->buf[1];
            out->end   = byte;
            return true;
    }
}

/* ---- Layer 2 --------------------------------------------------------- */

static void new_touch_check(tb_touch_t *t, uint32_t now) {
    if (!t->has_time || (uint32_t)(now - t->time) >= TOUCH_GAP_MS) {
        t->last  = 0;
        t->dir   = 0;
        t->doubt = 0;
    }
}

bool tb_touch_is_repeat(tb_touch_t *t, uint8_t pos, uint32_t now) {
    new_touch_check(t, now);
    return pos == t->last;
}

tb_step_t tb_touch_position(tb_touch_t *t, uint8_t pos, uint32_t now) {
    new_touch_check(t, now);
    if (pos == t->last) {
        return TB_STEP_NONE;
    }

    bool    rising = pos > t->last;
    uint8_t diff   = rising ? (uint8_t)(pos - t->last) : (uint8_t)(t->last - pos);

    bool in_line = rising ? t->dir <= 0 : t->dir >= 0;
    if (in_line) {
        t->dir   = (int8_t)(uint8_t)((uint8_t)t->dir + (rising ? 0xFF : 0x01));
        t->doubt = 0;
    } else {
        t->doubt = (int8_t)(t->doubt + (rising ? -1 : 1));
        if (t->doubt <= -4 && rising) {
            t->dir = -4;
        } else if (t->doubt >= 4 && !rising) {
            t->dir = 4;
        }
    }

    bool step = diff >= 2 && (rising ? t->dir <= -4 : t->dir >= 4);
    if (diff != 1) {
        t->last = pos;
    }
    return step ? (rising ? TB_STEP_RISING : TB_STEP_FALLING) : TB_STEP_NONE;
}

void tb_touch_done(tb_touch_t *t, uint32_t now) {
    t->has_time = true;
    t->time     = now;
}

/* ---- Layer 3 --------------------------------------------------------- */

static const keypos_t knob_rising  = {.row = KEYLOC_ENCODER_CCW, .col = 0};
static const keypos_t knob_falling = {.row = KEYLOC_ENCODER_CW, .col = 0};
static const keypos_t tap_key      = {.row = TOUCH_BAR_TAP_ROW, .col = TOUCH_BAR_TAP_COL};

// On the layers active now.
static bool has_action(keypos_t key) {
    uint16_t keycode = keymap_key_to_keycode(layer_switch_get_layer(key), key);
    return keycode != KC_NO && keycode != KC_TRNS; // transparent on all layers
}

// At once, not through QMK's queue for knobs: the key goes out before the answer to the bar.
static void send_key(keypos_t key, keyevent_type_t type) {
    action_exec(MAKE_EVENT(key.row, key.col, true, type));
    wait_ms(1);
    action_exec(MAKE_EVENT(key.row, key.col, false, type));
}

static bool computer_asleep(void) {
    return touch_bar_ext_usb_selected() && touch_bar_ext_usb_suspended();
}

static void follow_touch(uint8_t pos, uint32_t now) {
    if (!st.touching) {
        st.touching = true;
        st.no_tap   = !st.started;
        st.low = st.high = pos;
        st.first         = now;
    }
    if (pos < st.low) st.low = pos;
    if (pos > st.high) st.high = pos;
    if (pos < POS_MIN || pos > POS_MAX) st.no_tap = true;
    st.last = now;
}

static bool moved_too_far(void) {
    return st.high - st.low > tap_range;
}

static void release_tap_key(void) {
    st.held = false;
    action_exec(MAKE_EVENT(tap_key.row, tap_key.col, false, KEY_EVENT));
}

static bool hold_allowed(void) {
    return touch_bar_ext_enabled() && !computer_asleep() && touch_bar_ext_keys_allowed();
}

// Starts a hold when its time has come, and ends one that must not go on.
static void hold_check(uint32_t now) {
    if (st.held) {
        if (st.let_go || !hold_allowed()) {
            release_tap_key();
        }
        return;
    }
    if (!st.touching || st.no_tap || hold_ms == HOLD_NEVER || (uint32_t)(now - st.first) < hold_ms || st.last - st.first < TAP_MIN_MS ||
        moved_too_far()) {
        return;
    }
    st.no_tap = true; // decided once for each touch
    if (hold_allowed() && has_action(tap_key)) {
        st.held   = true;
        st.let_go = false;
        action_exec(MAKE_EVENT(tap_key.row, tap_key.col, true, KEY_EVENT));
        st.touch.time += since(now); // the time a macro takes doesn't end the touch
    }
}

// The end of a touch, by the same 50 ms as in new_touch_check().
static void touch_end_check(uint32_t now) {
    if (!st.touching || (uint32_t)(now - st.touch.time) < TOUCH_GAP_MS) {
        return;
    }
    st.touching = false;
    if (st.held) {
        release_tap_key();
        return;
    }

    uint32_t length = st.last - st.first;
    if (st.no_tap || moved_too_far() || length < TAP_MIN_MS || length > TAP_MAX_MS) {
        return;
    }
    if (touch_bar_ext_enabled() && !computer_asleep() && has_action(tap_key)) {
        send_key(tap_key, KEY_EVENT);
    }
}

// Returns after the step has been dealt with in whatever way applies.
static void do_step(tb_step_t step) {
    if (!touch_bar_ext_enabled()) {
        touch_bar_send_off();
        return;
    }
    if (!moved_too_far() && (st.held || has_action(tap_key))) {
        return; // may still become a tap or a hold, or is one
    }
    keypos_t knob = step == TB_STEP_RISING ? knob_rising : knob_falling;
    if (!has_action(knob)) {
        return;
    }
    st.no_tap = true;
    if (computer_asleep()) {
        uint32_t suspended_at;
        if (!touch_bar_ext_usb_suspend_time(&suspended_at) || since(suspended_at) < SUSPEND_MIN_MS) {
            st.wake_valid = false;
            return;
        }
        if (!(st.wake_valid && since(st.wake_time) < WAKE_WINDOW_MS)) {
            if (touch_bar_ext_usb_wakeup_allowed()) {
                touch_bar_ext_usb_send_wakeup();
                wait_ms(WAKE_PAUSE_MS);
            }
            st.wake_time  = timer_read32();
            st.wake_valid = true;
            return;
        }
    }
    send_key(knob, step == TB_STEP_RISING ? ENCODER_CCW_EVENT : ENCODER_CW_EVENT);
}

/* ---- Commands -------------------------------------------------------- */

static void send_answer(void) {
    touch_bar_hw_write(answer_bytes, 3);
}

static void send_command(uint8_t n) {
    st.cmd[0]  = TB_FRAME_COMMAND;
    st.cmd[1]  = n;
    st.cmd[2]  = END_A;
    st.pending = true;
    touch_bar_hw_write(st.cmd, 3);
}

void touch_bar_send_on(void) {
    send_command(CMD_ON);
}

void touch_bar_send_off(void) {
    send_command(CMD_OFF);
}

void touch_bar_send_value(uint8_t n) {
    send_command(n > CMD_MAX ? CMD_MAX : n);
}

static void send_setting(void) {
    if (touch_bar_ext_enabled()) {
        touch_bar_send_on();
    } else {
        touch_bar_send_off();
    }
}

static void wait_for_answer(void) {
    if (!st.pending) {
        return;
    }
    uint32_t start = timer_read32();
    while (st.pending && (uint32_t)(timer_read32() - start) <= ANSWER_WAIT_MS) {
        touch_bar_task();
        if (!st.pending) {
            break;
        }
        wait_ms(1);
    }
}

/* ---- Main loop ------------------------------------------------------- */

static void handle_position(uint8_t pos) {
    uint32_t now = timer_read32();
    bool     run = true; // points 3 and 4 below

    touch_end_check(now);

    // Order is fixed: new-touch check, dark/off check, step, activity and time, answer.
    bool same = tb_touch_is_repeat(&st.touch, pos, now);
    if (!same) {
        if (touch_bar_ext_dark()) {
            touch_bar_ext_leave_dark(); // clears dark and off together
        } else if (touch_bar_ext_switched_off()) {
            run = false;
        }
    }
    if (run) {
        follow_touch(pos, now);
        tb_step_t step = tb_touch_position(&st.touch, pos, now);
        if (step != TB_STEP_NONE) {
            do_step(step);
        }
        touch_bar_ext_note_activity();
        tb_touch_done(&st.touch, timer_read32());
    }
    send_answer();
}

static void handle_frame(const tb_frame_t *f) {
    switch (f->type) {
        case TB_FRAME_POSITION:
            handle_position(f->value);
            break;
        case TB_FRAME_COMMAND:
            send_answer();
            break;
        case TB_FRAME_ANSWER:
            if (f->value == 0x0D && f->end == 0x0A) {
                st.pending = false;
            }
            break;
        default:
            break;
    }
}

void touch_bar_task(void) {
    uint8_t    b;
    tb_frame_t f;

    if (timer_read32() >= TAP_START_MS) {
        st.started = true;
    }
    touch_end_check(timer_read32());
    hold_check(timer_read32());

    // one well-formed frame per round; dropped bytes don't count
    while (touch_bar_hw_read(&b)) {
        if (tb_parser_feed(&st.parser, b, &f)) {
            handle_frame(&f);
            break;
        }
    }

    if (!st.pending) {
        st.ref       = timer_read32();
        st.ref_valid = true;
    } else if (!st.ref_valid || since(st.ref) >= REPEAT_MS) {
        touch_bar_hw_write(st.cmd, 3);
        st.ref       = timer_read32();
        st.ref_valid = true;
    }
}

// QMK asks for these two. The steps come from touch_bar_task().
void encoder_driver_init(void) {}
void encoder_driver_task(void) {}

// QMK calls this at start-up and at each change in Vial, with the saved byte.
void via_set_layout_options_kb(uint32_t value) {
    hold_ms   = hold_choices[value >> 2 & 7];
    tap_range = range_choices[value & 3];
}

/* ---- For the keyboard code ------------------------------------------- */

bool touch_bar_let_go(void) {
    st.let_go = true;
    return st.held;
}

void touch_bar_init(void) {
    memset(&st, 0, sizeof st);
    touch_bar_hw_init();
    send_setting();
}

void touch_bar_toggle(void) {
    touch_bar_ext_set_enabled(!touch_bar_ext_enabled());
    send_setting();
    wait_for_answer();
    send_setting();
}

void touch_bar_sleep_prepare(void) {
    if (st.held) {
        release_tap_key();
    }
    if (touch_bar_ext_enabled()) {
        touch_bar_send_value(CMD_SAVING);
        wait_for_answer();
    }
    if (!touch_bar_ext_usb_selected() || !touch_bar_ext_cable_in()) {
        touch_bar_hw_pins_rx_sleep();
    }
}

void touch_bar_sleep_final(void) {
    touch_bar_hw_pins_tx_sleep();
}

void touch_bar_sleep_over(void) {
    touch_bar_hw_pin_tx_serial();
}

void touch_bar_wakeup(void) {
    touch_bar_hw_pins_serial();
    if (touch_bar_ext_enabled()) {
        touch_bar_send_on();
    }
}

bool touch_bar_may_wake_by_touch(bool idle_sleep) {
    return idle_sleep && touch_bar_ext_enabled();
}
