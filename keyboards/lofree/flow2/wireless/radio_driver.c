// SPDX-License-Identifier: GPL-2.0-or-later

// QMK host driver for the radio: key, NKRO, media, system and mouse reports as packets for the queue of module.c.
// Everything here runs in the main loop. The radio thread uses nothing of it.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "host_driver.h"
#include "report.h"
#include "module.h"
#include "connection.h"
#include "radio_driver.h"

#define RADIO_PLACES 6    // keys in an A1 packet
#define RADIO_A2_BYTES 14 // bytes of bits in an A2 packet
#define RADIO_A2_LAST_CODE 0x6F

// What the radio has been given last, or should get as soon as the queue has room: the A1 and A2 payloads.
static uint8_t a1_data[2 + RADIO_PLACES]; // modifiers, 0, six key codes
static uint8_t a2_data[RADIO_A2_BYTES];
// Set while the packet did not fit in the queue, or was held back by the identity check. It goes out first.
static bool a1_due;
static bool a2_due;

// The last media or system packet that did not fit in the queue. A newer one replaces it.
static uint8_t extra_pkt[3];
static uint8_t extra_len; // 0 when nothing waits

// Memory of the NKRO rules between reports: the six places and the last A2. They count a lost packet as sent.
static uint8_t nk_mods;
static uint8_t nk_places[RADIO_PLACES];
static uint8_t nk_a2[RADIO_A2_BYTES];

// Mouse movement and wheels as the signed byte the radio takes.
static uint8_t clamp8(int32_t value) {
    return (uint8_t)(int8_t)(value > 127 ? 127 : (value < -128 ? -128 : value));
}

static bool queue_a1(void) {
    uint8_t pkt[1 + sizeof(a1_data)] = {MD_SND_CMD_SEND_KB};

    memcpy(&pkt[1], a1_data, sizeof(a1_data));
    return md_queue_packet(pkt, sizeof(pkt));
}

static bool queue_a2(void) {
    uint8_t pkt[1 + sizeof(a2_data)] = {MD_SND_CMD_SEND_NKRO};

    memcpy(&pkt[1], a2_data, sizeof(a2_data));
    return md_queue_packet(pkt, sizeof(pkt));
}

// A1 goes before A2. A packet that doesn't fit stays due, and so does everything behind it.
static void push_keys(bool a1, bool a2) {
    a1_due = a1_due || a1;
    a2_due = a2_due || a2;

    // Once switching off has begun, what waited goes out as zeros. The NKRO rules count those keys as released then.
    if (radio_switching_off()) {
        if (a1_due) {
            memset(a1_data, 0, sizeof(a1_data));
            nk_mods = 0;
            memset(nk_places, 0, sizeof(nk_places));
        }
        if (a2_due) {
            memset(a2_data, 0, sizeof(a2_data));
            memset(nk_a2, 0, sizeof(nk_a2));
        }
    }

    if (a1_due) {
        if (!queue_a1()) {
            return;
        }
        a1_due = false;
    }
    if (a2_due) {
        if (!queue_a2()) {
            return;
        }
        a2_due = false;
    }
}

// A release, of a media or a system key, is the media packet with 0.
static bool extra_is_release(void) {
    return extra_pkt[0] == MD_SND_CMD_SEND_CONSUMER && extra_pkt[1] == 0 && extra_pkt[2] == 0;
}

static void push_extra(void) {
    // Once switching off has begun, a press that waited is dropped. A release still goes out.
    if (extra_len && radio_switching_off() && !extra_is_release()) {
        extra_len = 0;
    }
    if (extra_len && md_queue_packet(extra_pkt, extra_len)) {
        extra_len = 0;
    }
}

static void queue_extra(const uint8_t *pkt, uint8_t len) {
    memcpy(extra_pkt, pkt, len);
    extra_len = len;
    push_extra();
}

static void drop_waiting(void) {
    a1_due    = false;
    a2_due    = false;
    extra_len = 0;
}

// Called by md_main_task() on each pass. Once USB is in use, what waits is dropped, not sent.
void md_report_task(void) {
    if (connection_current() == CONN_USB) {
        drop_waiting();
        return;
    }
    push_keys(false, false);
    push_extra();
}

static uint8_t radio_keyboard_leds(void) {
    return *md_getp_state() == MD_STATE_CONNECTED ? *md_getp_indicator() : 0;
}

// Six keys: always one A1.
static void radio_send_keyboard(report_keyboard_t *report) {
    memset(a1_data, 0, sizeof(a1_data));
    if (report != NULL && !radio_switching_off()) {
        a1_data[0] = report->mods;
        memcpy(&a1_data[2], report->keys, RADIO_PLACES);
    }
    push_keys(true, false);
}

static bool is_down(const report_nkro_t *report, uint8_t code) {
    return (report->bits[code >> 3] >> (code & 7)) & 1;
}

static int place_of(uint8_t code) {
    for (int i = 0; i < RADIO_PLACES; i++) {
        if (nk_places[i] == code) {
            return i;
        }
    }
    return -1;
}

// Stock's rules. A key keeps its place. A new key takes the first empty one, else goes into A2 up to code 6F.
// The places of released keys are emptied only after that.
static void nkro_fill(const report_nkro_t *report, uint8_t *a2) {
    for (uint8_t group = 0; group < NKRO_REPORT_BITS; group++) {
        for (int bit = 7; bit >= 0; bit--) { // in each group from high to low
            uint8_t code = (uint8_t)(group * 8 + bit);

            if (code == 0 || !is_down(report, code) || place_of(code) >= 0) {
                continue;
            }
            int empty = place_of(0);
            if (empty >= 0) {
                nk_places[empty] = code;
            } else if (code <= RADIO_A2_LAST_CODE) {
                a2[code >> 3] |= (uint8_t)(1 << (code & 7));
            }
        }
    }
    for (int i = 0; i < RADIO_PLACES; i++) {
        if (nk_places[i] && !is_down(report, nk_places[i])) {
            nk_places[i] = 0;
        }
    }
}

static void radio_send_nkro(report_nkro_t *report) {
    uint8_t a2[RADIO_A2_BYTES] = {0};
    bool    a1_changed;

    if (report == NULL || radio_switching_off()) {
        // No keys. A1 goes out in any case, A2 only if it differs.
        nk_mods = 0;
        memset(nk_places, 0, sizeof(nk_places));
        a1_changed = true;
    } else {
        uint8_t old_mods = nk_mods;
        uint8_t old_places[RADIO_PLACES];

        memcpy(old_places, nk_places, sizeof(old_places));
        nk_mods = report->mods;
        nkro_fill(report, a2);
        a1_changed = nk_mods != old_mods || memcmp(old_places, nk_places, sizeof(old_places)) != 0;
    }

    bool a2_changed = memcmp(a2, nk_a2, sizeof(a2)) != 0;

    memcpy(nk_a2, a2, sizeof(a2));
    if (a1_changed) {
        a1_data[0] = nk_mods;
        a1_data[1] = 0;
        memcpy(&a1_data[2], nk_places, RADIO_PLACES);
    }
    if (a2_changed) {
        memcpy(a2_data, a2, sizeof(a2));
    }
    push_keys(a1_changed, a2_changed);
}

static void radio_send_mouse(report_mouse_t *report) {
    uint8_t pkt[1 + 5] = {MD_SND_CMD_SEND_MOUSE};

    if (report != NULL && !radio_switching_off()) {
        pkt[1] = report->buttons;
        pkt[2] = clamp8((int32_t)report->x);
        pkt[3] = clamp8((int32_t)report->y);
        pkt[4] = clamp8((int32_t)report->h); // sideways wheel first, then the vertical one
        pkt[5] = clamp8((int32_t)report->v);
    }
    md_queue_packet(pkt, sizeof(pkt));
}

static void radio_send_extra(report_extra_t *report) {
    if (report == NULL || radio_switching_off()) {
        return;
    }

    // Only a system report with a system usage is an A4. Releasing a system key is the media packet with 0.
    if (report->report_id == REPORT_ID_SYSTEM && report->usage >= 0x81 && report->usage <= 0x83) {
        uint8_t pkt[2] = {MD_SND_CMD_SEND_SYSTEM, (uint8_t)(1 << (report->usage - 0x81))};

        queue_extra(pkt, sizeof(pkt));
    } else {
        uint8_t pkt[3] = {MD_SND_CMD_SEND_CONSUMER, (uint8_t)(report->usage & 0xFF), (uint8_t)(report->usage >> 8)};

        queue_extra(pkt, sizeof(pkt));
    }
}

host_driver_t radio_host_driver = {
    .keyboard_leds = radio_keyboard_leds,
    .send_keyboard = radio_send_keyboard,
    .send_nkro     = radio_send_nkro,
    .send_mouse    = radio_send_mouse,
    .send_extra    = radio_send_extra,
#ifdef RAW_ENABLE
    .send_raw_hid = md_send_raw,
#endif
};

void radio_release_all(void) {
    // Also when not connected, so that nothing old goes out after changing back, even within one pass.
    drop_waiting();
    if (*md_getp_state() != MD_STATE_CONNECTED) {
        return;
    }
    radio_send_keyboard(NULL);
    radio_send_nkro(NULL);
}

void radio_send_layers(bool mac) {
    uint8_t pkt[2] = {MD_SND_CMD_SEND_LAYERS, mac ? 0x80 : 0x81};

    md_queue_packet(pkt, sizeof(pkt));
}
