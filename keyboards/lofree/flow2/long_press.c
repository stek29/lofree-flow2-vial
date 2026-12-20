// SPDX-License-Identifier: GPL-2.0-or-later
#include "long_press.h"
#include "flow2.h"

#define LONG_PRESS_KEYS 8
#define LONG_PRESS_MS 3000
#define LONG_PRESS_TOUCH_BAR_MS 2000

typedef struct {
    bool     used;
    bool     done; // its time was reached
    uint16_t keycode;
    keypos_t key;
    uint32_t since;
} long_press_t;

static long_press_t held[LONG_PRESS_KEYS];

static bool same_key(keypos_t a, keypos_t b) {
    return a.row == b.row && a.col == b.col;
}

static void pressed_key(uint16_t keycode, keypos_t key) {
    long_press_t *place = NULL;

    for (uint8_t i = 0; i < LONG_PRESS_KEYS; i++) {
        long_press_t *h = &held[i];

        if (h->used && same_key(h->key, key) && (h->keycode == keycode || key.row < MATRIX_ROWS)) {
            // It is down already, so its release was missed. This is a new press with its own time.
            h->used = false;
        }
        if (h->used && h->keycode == keycode) {
            return; // the same keycode on another key: the first press counts
        }
        if (!h->used && !place) {
            place = h;
        }
    }
    if (place) {
        *place = (long_press_t){.used = true, .keycode = keycode, .key = key, .since = timer_read32()};
    }
}

void long_press_key(uint16_t keycode, keypos_t key, bool pressed) {
    if (pressed) {
        pressed_key(keycode, key);
        return;
    }
    for (uint8_t i = 0; i < LONG_PRESS_KEYS; i++) {
        // The place in the matrix too, as the keycode there can be changed by VIA while the key is held.
        if (held[i].keycode == keycode || (key.row < MATRIX_ROWS && same_key(held[i].key, key))) {
            held[i].used = false;
        }
    }
}

void long_press_pass(void) {
    for (uint8_t i = 0; i < LONG_PRESS_KEYS; i++) {
        long_press_t *h    = &held[i];
        uint32_t      time = h->keycode == LF_TBAR ? LONG_PRESS_TOUCH_BAR_MS : LONG_PRESS_MS;

        if (h->used && !h->done && timer_elapsed32(h->since) >= time) {
            h->done = true;
            long_press_reached(h->keycode);
        }
    }
}

void long_press_forget(void) {
    memset(held, 0, sizeof(held));
}
