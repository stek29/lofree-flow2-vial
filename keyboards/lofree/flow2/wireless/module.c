// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// Two threads run this code. The radio thread (radio_hw.c) calls md_thread_pass(): sending, receiving, the identity
// check and the version question. The main loop calls everything else. README.md lists who uses which variable.

#include "quantum.h"
#include "atomic_util.h"
#include "module.h"
#include "smsg.h"
#include "uart.h"
#include "connection.h"

#ifndef MD_BAUD_RATE
#    define MD_BAUD_RATE 115200
#endif

#ifndef MD_SNED_PKT_TIMEOUT
#    define MD_SNED_PKT_TIMEOUT 10
#endif

#ifndef MD_SEND_REPORT_TIMEOUT
#    define MD_SEND_REPORT_TIMEOUT 5
#endif

// Times a packet goes out in all before it is dropped.
#ifndef MD_SEND_PKT_TRIES
#    define MD_SEND_PKT_TRIES 41
#endif

#ifndef MD_SEND_BAT_TRIES
#    define MD_SEND_BAT_TRIES 2
#endif

#ifndef MD_SEND_PKT_PAYLOAD_MAX
#    define MD_SEND_PKT_PAYLOAD_MAX 50
#endif

#ifndef MD_BAT_INQUIRY_TIME
#    define MD_BAT_INQUIRY_TIME 1000
#endif

// Version questions after the first one, while the version is unknown.
#ifndef MD_VERSION_RETRIES
#    define MD_VERSION_RETRIES 10
#endif

// Sent last after choosing Bluetooth or 2.4 GHz. What the radio does with them is not known.
#define MD_SND_CMD_DEVCTRL_AFTER_BT 0x9E
#define MD_SND_CMD_DEVCTRL_AFTER_2G4 0xFF

#ifndef MD_BT1_NAME
#    define MD_BT1_NAME "Flow2-68@Lofree"
#endif

#ifndef MD_BT2_NAME
#    define MD_BT2_NAME "Flow2-68@Lofree"
#endif

#ifndef MD_BT3_NAME
#    define MD_BT3_NAME "Flow2-68@Lofree"
#endif

#ifndef MD_BT4_NAME
#    define MD_BT4_NAME "Flow2@Lofree BT4"
#endif

#ifndef MD_BT5_NAME
#    define MD_BT5_NAME "Flow2@Lofree BT5"
#endif

#ifndef MD_DONGLE_MANUFACTURER
#    define MD_DONGLE_MANUFACTURER " "
#endif

#ifndef MD_DONGLE_PRODUCT
#    define MD_DONGLE_PRODUCT "Flow2@Lofree"
#endif

#ifndef MD_VENDOR_ID
#    define MD_VENDOR_ID 0x388D
#endif

#ifndef MD_PRODUCT_ID
#    define MD_PRODUCT_ID 0x0001
#endif

#ifndef MD_RAW_SIZE
#    define MD_RAW_SIZE 32
#endif

// A packet from the radio waits for its next byte this long, in ms, when no byte is waiting.
#ifndef MD_RX_TIMEOUT
#    define MD_RX_TIMEOUT 5
#endif

// The longest packet we keep: "AF 60 20", 32 bytes and the sum.
#define MD_RX_BUF_SIZE (MD_RAW_SIZE + 4)
#define MD_IDENT_LEN 18

// VIA packets that can wait for the main loop. One more is dropped whole.
#ifndef MD_VIA_WAITING_MAX
#    define MD_VIA_WAITING_MAX 4
#endif

// Identity check: sent 1 to 20.999 s after connecting.
#define MD_IDENT_DELAY_MIN 1000
#define MD_IDENT_DELAY_RANGE 20000
// Radios from this version on are waited for, this long in ms.
#define MD_IDENT_VERSION_MIN 0x37
#define MD_IDENT_TIMEOUT 1000
// Clocks of replies that are remembered.
#define MD_IDENT_CLOCKS 20

// Longest packet in the queue, checksum included. The same as in smsg.c.
#define SMSG_PAYLOAD_LEN_MAX 50

typedef struct
{
    uint8_t state;
    uint8_t indicator;
    uint8_t version;
    uint8_t bat;
    uint8_t bat2;
} md_info_t;

static uint8_t md_pkt_payload[MD_SEND_PKT_PAYLOAD_MAX] = {0};

// VIA data on its way from the radio thread to the main loop, oldest first. Used with the lock taken.
static uint8_t via_data[MD_VIA_WAITING_MAX][MD_RAW_SIZE];
static uint8_t via_first; // place of the oldest one
static uint8_t via_count; // how many wait

static uint32_t smsg_timer;
static uint32_t smsg_timeout   = MD_SNED_PKT_TIMEOUT;
static uint8_t  smsg_sends;
static uint8_t  smsg_max_sends = MD_SEND_PKT_TRIES;

static bool md_push_devctrl(uint8_t cmd);

// The connection in use when the last selecting command went out. USB is never noted.
static conn_t   noted_conn;
static uint8_t  version_asks;
static uint32_t bat_timer;

static uint8_t md_selected_devs = DEVS_USB;
// The connection chosen last. Not the same as the selected device: that follows the commands queued.
static uint8_t md_chosen_devs = DEVS_USB;

static md_info_t md_info = {
    .bat       = 100,
    .bat2      = 100,
    .indicator = 0,
    .version   = 0,
    .state     = MD_STATE_NONE,
};

static void md_send_ack(void) {

    uint8_t sdata[0x03] = {0x61, 0x0D, 0x0A};
    uart_transmit(sdata, sizeof(sdata));
}

void md_calc_check_sum(uint8_t *data, uint32_t length) {
    uint8_t sum = 0;

    for (uint32_t i = 0; i < length; i++) {
        sum += data[i];
    }

    data[length] = sum;
}

void md_receive_raw_cb(uint8_t *pdata, uint8_t len) __attribute__((weak));
void md_receive_raw_cb(uint8_t *pdata, uint8_t len) {
    (void)pdata;
    (void)len;
}

// Resends reports that didn't fit in the queue. Replaced by the host driver.
void md_report_task(void) __attribute__((weak));
void md_report_task(void) {}

// Packets from the radio. The sum is the last byte and covers all before it.
// A packet that stops halfway is given up after more than MD_RX_TIMEOUT ms without a byte.
static uint8_t  rx_buf[MD_RX_BUF_SIZE];
static uint16_t rx_count;    // bytes of the packet so far
static uint16_t rx_need;     // bytes the packet has in all, 0 while not known
static uint8_t  rx_sum;      // sum of the bytes so far
static bool     rx_via_ok;   // a VIA packet of the one length we pass on
static uint32_t rx_time;     // when the last byte was read

// Identity check. The radio thread's own:
static bool     ident_due;   // a check is to be queued
static uint32_t ident_since; // when the radio said "connected", the first time since the last check
static uint32_t ident_delay; // how long after that it is queued
static bool     ident_known; // the radio's 12 bytes are known
static uint8_t  ident_radio[MD_SERIAL_LEN];
static uint32_t ident_clocks[MD_IDENT_CLOCKS]; // of the last replies
static uint8_t  ident_clock_next;
// Used by both threads, with the lock taken:
static bool     ident_waiting; // no good reply yet
static uint32_t ident_asked;   // when the check was queued

// The byte that hides a serial number: CRC-8 of the clock bytes (polynomial 19, start 0) plus 19.
static uint8_t md_ident_hide(const uint8_t *clock) {
    uint8_t crc = 0;

    for (uint8_t i = 0; i < 4; i++) {
        crc ^= clock[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (uint8_t)((crc & 0x80) ? (crc << 1) ^ 0x19 : crc << 1);
        }
    }
    return (uint8_t)(crc + 0x19);
}

// The radio connected. While a check is due already, only its delay is drawn again.
static void md_ident_connected(void) {
    uint32_t now = sync_timer_read32();

    if (!ident_due) {
        ident_due   = true;
        ident_since = now;
    }
    ident_delay = MD_IDENT_DELAY_MIN + md_ident_random(now) % MD_IDENT_DELAY_RANGE;
}

// Queues the check when it is due. If the queue is full it stays due.
static void md_ident_task(void) {
    uint8_t  pkt[MD_IDENT_LEN - 1] = {MD_SND_CMD_IDENT};
    uint8_t *clock                 = &pkt[1 + MD_SERIAL_LEN];
    uint32_t now                   = sync_timer_read32();

    if (!ident_due || now - ident_since < ident_delay) {
        return;
    }

    for (uint8_t i = 0; i < 4; i++) {
        clock[i] = (uint8_t)(now >> (8 * i));
    }
    md_read_serial(&pkt[1]);
    uint8_t hide = md_ident_hide(clock);
    for (uint8_t i = 0; i < MD_SERIAL_LEN; i++) {
        pkt[1 + i] = (uint8_t)(pkt[1 + i] + hide);
    }

    if (!md_queue_packet(pkt, sizeof(pkt))) {
        return;
    }
    ident_due = false;
    if (md_info.version >= MD_IDENT_VERSION_MIN) {
        ATOMIC_BLOCK_RESTORESTATE {
            ident_waiting = true;
            ident_asked   = now;
        }
    }
}

// Judges a reply: 12 hidden bytes and 4 clock bytes.
static void md_ident_reply(const uint8_t *data) {
    const uint8_t *bytes = &data[MD_SERIAL_LEN];
    uint32_t       clock = bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
    uint8_t        hide  = md_ident_hide(bytes);
    uint8_t        serial[MD_SERIAL_LEN];

    // A clock seen before doesn't count, except 0.
    for (uint8_t i = 0; i < MD_IDENT_CLOCKS; i++) {
        if (clock != 0 && clock == ident_clocks[i]) {
            return;
        }
    }
    ident_clocks[ident_clock_next] = clock;
    ident_clock_next               = (ident_clock_next + 1) % MD_IDENT_CLOCKS;

    for (uint8_t i = 0; i < MD_SERIAL_LEN; i++) {
        serial[i] = (uint8_t)(data[i] - hide);
    }
    // The first 12 bytes after start-up are the right ones, whatever they are.
    if (!ident_known) {
        memcpy(ident_radio, serial, sizeof(ident_radio));
        ident_known = true;
    }
    if (memcmp(ident_radio, serial, sizeof(ident_radio)) == 0) {
        ATOMIC_BLOCK_RESTORESTATE {
            ident_waiting = false;
        }
    }
}

// True once when the reply to the check is missing for too long: the key report about to be queued is held back.
static bool md_ident_holds_report(void) {
    bool held = false;

    ATOMIC_BLOCK_RESTORESTATE {
        // The clock is read with the lock taken. Read before, a check queued in between would seem to be from the future.
        if (ident_waiting && sync_timer_read32() - ident_asked > MD_IDENT_TIMEOUT) {
            ident_waiting = false;
            held          = true;
        }
    }
    return held;
}

// Radio thread: keeps 32 bytes of VIA data for the main loop. If all places are taken they are dropped.
static void md_via_put(const uint8_t *data) {
    ATOMIC_BLOCK_RESTORESTATE {
        if (via_count < MD_VIA_WAITING_MAX) {
            memcpy(via_data[(via_first + via_count) % MD_VIA_WAITING_MAX], data, MD_RAW_SIZE);
            via_count++;
        }
    }
}

// Main loop: takes the oldest VIA data. False if there is none.
static bool md_via_take(uint8_t *data) {
    bool taken = false;

    ATOMIC_BLOCK_RESTORESTATE {
        if (via_count) {
            memcpy(data, via_data[via_first], MD_RAW_SIZE);
            via_first = (via_first + 1) % MD_VIA_WAITING_MAX;
            via_count--;
            taken = true;
        }
    }
    return taken;
}

static void md_receive_state(uint8_t value) {
    switch (value) {
        case MD_REV_CMD_DEVCTRL_PAIRING:
            md_info.state = MD_STATE_PAIRING;
            break;
        case MD_REV_CMD_DEVCTRL_CONNECTED:
            md_info.state = MD_STATE_CONNECTED;
            md_ident_connected();
            break;
        case MD_REV_CMD_DEVCTRL_DISCONNECTED:
            md_info.state = MD_STATE_DISCONNECTED;
            break;
        case MD_REV_CMD_DEVCTRL_UNPAIRED:
            md_info.state = MD_STATE_UNPAIRED;
            break;
        case MD_REV_CMD_DEVCTRL_REJECT:
            md_info.state = MD_STATE_REJECT;
            break;
        default:
            break;
    }
}

// A whole packet with a good sum. It was answered already.
static void md_receive_packet(void) {
    switch (rx_buf[0]) {
        case MD_REV_CMD_INDICATOR:
            md_info.indicator = rx_buf[1];
            break;
        case MD_REV_CMD_DEVCTRL:
            // A report from an earlier connection is ignored.
            if (noted_conn == connection_current()) {
                md_receive_state(rx_buf[1]);
            }
            break;
        case MD_REV_CMD_BATVOL:
            md_info.bat = rx_buf[1];
            break;
        case MD_REV_CMD_MD_FW_VERSION:
            md_info.version = rx_buf[1];
            break;
        case MD_REV_CMD_BAT2:
            md_info.bat2 = rx_buf[1];
            break;
        case MD_REV_CMD_HOST_STATE:
            radio_host_state(rx_buf[1] == MD_REV_CMD_HOST_STATE_RESUME);
            break;
        case MD_REV_CMD_RAW:
            // Other lengths were answered but are not passed on.
            if (rx_via_ok) {
                if (!radio_awake()) {
                    radio_wake_for_data();
                }
                md_via_put(&rx_buf[3]);
            }
            break;
        case MD_REV_CMD_IDENT:
            md_ident_reply(&rx_buf[1]);
            break;
        default: // 61 packets are only answered
            break;
    }
}

// Returns true when the radio's answer to our packet was read, which ends the pass.
static bool md_receive_byte(uint8_t data) {
    // Bytes that are waiting always go on with the packet. Giving up is done in md_receive_msg_task.
    rx_time = sync_timer_read32();

    if (rx_count == 0) {
        switch (data) {
            case MD_REV_CMD_INDICATOR:
            case MD_REV_CMD_DEVCTRL:
            case MD_REV_CMD_BATVOL:
            case MD_REV_CMD_MD_FW_VERSION:
            case MD_REV_CMD_BAT2:
            case MD_REV_CMD_HOST_STATE:
            case MD_SND_CMD_RAW_IN:
                rx_need = 3;
                break;
            case MD_REV_CMD_IDENT:
                rx_need = MD_IDENT_LEN;
                break;
            case MD_REV_CMD_RAW:
                rx_need = 0;
                break;
            default: // can't start a packet
                return false;
        }
        rx_buf[0] = data;
        rx_count  = 1;
        rx_sum    = data;
        return false;
    }

    // VIA data is only "AF 60". Anything else after AF is not a packet, and its byte may start one.
    if (rx_count == 1 && rx_buf[0] == MD_REV_CMD_RAW && data != MD_REV_CMD_RAW_OUT) {
        rx_count = 0;
        return md_receive_byte(data);
    }

    if (rx_count == 2 && rx_buf[0] == MD_REV_CMD_RAW) {
        // The length is limited before anything is stored: all of such a packet is read, but only 32 are kept.
        rx_via_ok = (data == MD_RAW_SIZE);
        rx_need   = (uint16_t)data + 4;
    }

    if (rx_count < sizeof(rx_buf)) {
        rx_buf[rx_count] = data;
    }
    rx_count++;

    if (rx_count < rx_need || rx_need == 0) {
        rx_sum = (uint8_t)(rx_sum + data);
        return false;
    }

    // Complete.
    rx_count = 0;

    if (rx_buf[0] == MD_SND_CMD_RAW_IN && rx_buf[1] == 0x0D && data == 0x0A) {
        if (smsg_get_state() == smsg_state_busy) {
            smsg_set_state(smsg_state_replied);
        }
        return true;
    }

    if (rx_sum == data) {
        md_send_ack();
        md_receive_packet();
    }
    return false;
}

static void md_receive_msg_task(void) {
    // Half a packet is given up when no byte is waiting and the last one was read more than MD_RX_TIMEOUT ms ago.
    if (rx_count && !uart_available() && (sync_timer_read32() - rx_time) > MD_RX_TIMEOUT) {
        rx_count = 0;
    }
    while (uart_available()) {
        if (md_receive_byte(uart_read())) {
            return;
        }
    }
}

static bool md_is_report(const uint8_t *pkt) {
    return (pkt[0] >= MD_SND_CMD_SEND_KB && pkt[0] <= MD_SND_CMD_SEND_FN) || pkt[0] == MD_SND_CMD_SEND_MOUSE;
}

static void md_note_connection(const uint8_t *pkt, uint32_t size) {
    if (size < 2 || pkt[0] != MD_SND_CMD_DEVCTRL) {
        return;
    }

    if ((pkt[1] >= MD_SND_CMD_DEVCTRL_2G4 && pkt[1] <= MD_SND_CMD_DEVCTRL_BT5) || pkt[1] == MD_SND_CMD_DEVCTRL_PAIR || pkt[1] == MD_SND_CMD_DEVCTRL_CLEAN) {
        // USB is never noted; the connection noted before stays.
        conn_t conn = connection_current();

        if (conn != CONN_USB) {
            noted_conn = conn;
        }
    }
}

static bool md_is_bat_question(const uint8_t *pkt, uint32_t size) {
    return size >= 2 && pkt[0] == MD_SND_CMD_DEVCTRL && pkt[1] == MD_SND_CMD_DEVCTRL_INQVOL;
}

static void md_send_pkt_task(void) {
    switch (smsg_get_state()) {
        case smsg_state_busy: {
            if (sync_timer_elapsed32(smsg_timer) > smsg_timeout) {
                smsg_set_state(smsg_state_retry);
            }
        } break;
        case smsg_state_retry: {
            // The count belongs to the packet, it only starts again with the next one.
            if (smsg_sends >= smsg_max_sends) {
                smsg_sends = 0;
                smsg_pop();
            }
            smsg_set_state(smsg_state_free);
        } break;
        case smsg_state_replied: {
            smsg_sends = 0;
            smsg_pop();
            smsg_set_state(smsg_state_free);
        }
            /* fall through */
        case smsg_state_free: {
            uint32_t size = smsg_peek(md_pkt_payload);
            if (size) {
                smsg_timeout   = md_is_report(md_pkt_payload) ? MD_SEND_REPORT_TIMEOUT : MD_SNED_PKT_TIMEOUT;
                smsg_max_sends = md_is_bat_question(md_pkt_payload, size) ? MD_SEND_BAT_TRIES : MD_SEND_PKT_TRIES;
                md_note_connection(md_pkt_payload, size);
                md_send_pkt(md_pkt_payload, size);
                smsg_sends++;
                smsg_timer = sync_timer_read32();
                smsg_set_state(smsg_state_busy);
            }
        } break;
        default:
            break;
    }
}

void md_init(void) {

    uart_init(MD_BAUD_RATE);
    smsg_init();
    md_selected_devs = DEVS_USB;
    md_chosen_devs   = DEVS_USB;
    smsg_sends       = 0;
    noted_conn       = CONN_USB;

    memset(md_pkt_payload, 0, sizeof(md_pkt_payload));
    memset(&md_info, 0, sizeof(md_info));
    md_info.bat   = 100;
    md_info.bat2  = 100;
    md_info.state = MD_STATE_NONE;
    rx_count      = 0;
    rx_time       = 0;

    via_first        = 0;
    via_count        = 0;
    ident_due        = false;
    ident_known      = false;
    ident_waiting    = false;
    ident_clock_next = 0;
    memset(ident_clocks, 0, sizeof(ident_clocks));

    // The first version question goes out at start-up.
    md_push_devctrl(MD_SND_CMD_DEVCTRL_FW_VERSION);
    version_asks = 0;
    bat_timer    = 0; // the first question is due at 1000 ms on the clock

    // Last: from here on the thread may run at any moment.
    md_thread_start();
}

// One pass of the radio thread, which calls nothing else.
void md_thread_pass(void) {

    md_send_pkt_task();
    md_receive_msg_task();
    md_ident_task();

    if (md_info.version == 0 && version_asks < MD_VERSION_RETRIES && !smsg_is_busy()) {
        version_asks++;
        md_push_devctrl(MD_SND_CMD_DEVCTRL_FW_VERSION);
    }
}

// Called once per main loop pass.
void md_main_task(void) {
    uint8_t via[MD_RAW_SIZE];

    while (md_via_take(via)) {
        md_receive_raw_cb(via, sizeof(via));
    }

    md_report_task();

    if (conn_is_wireless(connection_current()) && radio_awake() && sync_timer_elapsed32(bat_timer) >= MD_BAT_INQUIRY_TIME) {
        // A refused question is asked again on the next pass.
        if (md_inquire_bat()) {
            bat_timer = sync_timer_read32();
        }
    }
}

uint8_t *md_getp_state(void) {

    return &md_info.state;
}

uint8_t *md_getp_bat(void) {

    return &md_info.bat;
}

uint8_t *md_getp_bat2(void) {

    return &md_info.bat2;
}

uint8_t *md_getp_indicator(void) {

    return &md_info.indicator;
}

uint8_t md_get_version(void) {

    return md_info.version;
}

void md_send_pkt(uint8_t *data, uint32_t len) {

    if (!data || !len) {
        return;
    }

    // send
    uart_transmit(data, len);
}

bool md_queue_packet(const uint8_t *data, uint32_t length) {
    uint8_t sdata[SMSG_PAYLOAD_LEN_MAX];

    // Checksum included, a packet is at most SMSG_PAYLOAD_LEN_MAX bytes. Nothing to send is not a packet.
    if (!data || length == 0 || length >= sizeof(sdata)) {
        return false;
    }

    // Stock throws this report away. Here it is refused once, so the driver sends it on the next pass.
    if (data[0] == MD_SND_CMD_SEND_KB && md_ident_holds_report()) {
        return false;
    }

    memcpy(sdata, data, length);
    md_calc_check_sum(sdata, length);
    return smsg_push(sdata, length + 1);
}

void md_send_kb(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_KB_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_KB;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_nkro(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_NKRO_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_NKRO;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_consumer(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_CONSUMER_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_CONSUMER;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_system(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_SYSTEM_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_SYSTEM;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_fn(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_FN_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_FN;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_mouse(uint8_t *data) {
    uint8_t sdata[MD_SND_CMD_MOUSE_LEN + 2] = {0x00};

    sdata[0] = MD_SND_CMD_SEND_MOUSE;
    memcpy(&sdata[1], data, sizeof(sdata) - 2);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_devinfo(const char *name) {
    uint8_t sdata[MD_SND_CMD_DEVINFO_LEN + 2] = {0x00};
    size_t  infolen                           = strlen(name);

    if (infolen > MD_SND_CMD_DEVINFO_LEN) {
        return;
    }

    sdata[0] = MD_SND_CMD_SEND_DEVINFO;
    sdata[1] = infolen;

    memcpy(&sdata[2], name, infolen);
    // Only the real length goes out, nothing after the checksum.
    md_queue_packet(sdata, infolen + 2);
}

static bool md_push_devctrl(uint8_t cmd) {
    uint8_t sdata[3] = {MD_SND_CMD_DEVCTRL, cmd, 0x00};

    md_calc_check_sum(sdata, 2);

    // The selected device follows the command as it is queued, also when the queue is full.
    switch (cmd) {
        case MD_SND_CMD_DEVCTRL_USB:
            md_selected_devs = DEVS_USB;
            break;
        case MD_SND_CMD_DEVCTRL_BT1:
        case MD_SND_CMD_DEVCTRL_BT2:
        case MD_SND_CMD_DEVCTRL_BT3:
        case MD_SND_CMD_DEVCTRL_BT4:
        case MD_SND_CMD_DEVCTRL_BT5:
            md_selected_devs = DEVS_BT1 + (cmd - MD_SND_CMD_DEVCTRL_BT1);
            break;
        case MD_SND_CMD_DEVCTRL_2G4:
            md_selected_devs = DEVS_2G4;
            break;
        default:
            break;
    }

    return smsg_push(sdata, sizeof(sdata));
}

void md_send_devctrl(uint8_t cmd) {
    md_push_devctrl(cmd);
}

uint8_t md_selected_device(void) {
    return md_selected_devs;
}

void md_send_vpid(uint16_t vid, uint16_t pid) {
    uint8_t sdata[4 + 2] = {0x00};

    // Vendor, then product, low byte first.
    sdata[0] = MD_SND_CMD_VPID;
    sdata[1] = vid & 0xFF;
    sdata[2] = vid >> 8;
    sdata[3] = pid & 0xFF;
    sdata[4] = pid >> 8;
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

void md_send_raw(uint8_t *data, uint8_t length) {
    uint8_t sdata[MD_RAW_SIZE + 4] = {0x00};

    if (length != MD_RAW_SIZE) {
        return;
    }

    sdata[0] = MD_SND_CMD_RAW;
    sdata[1] = MD_SND_CMD_RAW_IN;
    sdata[2] = length;
    memcpy(&sdata[3], data, length);
    md_calc_check_sum(sdata, sizeof(sdata) - 1);
    smsg_push(sdata, sizeof(sdata));
}

// The texts go out 16 bits per character, low byte first, without a zero at the end, whatever the radio version.
static void md_send_text16(uint8_t cmd, const char *text) {
    uint8_t sdata[MD_SND_CMD_PRODUCT_LEN + 2] = {0x00};
    size_t  len                               = strlen(text);

    if (len * 2 > MD_SND_CMD_PRODUCT_LEN) {
        return;
    }

    sdata[0] = cmd;
    sdata[1] = len * 2;
    for (size_t i = 0; i < len; i++) {
        sdata[2 + 2 * i] = (uint8_t)text[i];
    }
    md_queue_packet(sdata, 2 + len * 2);
}

static void md_pair_bluetooth(const char *name, bool reset) {
    if (reset) {
        md_send_devctrl(MD_SND_CMD_DEVCTRL_CLEAN);
        md_send_devinfo(name);
        md_send_devctrl(MD_SND_CMD_DEVCTRL_PAIR);
    }
}

void md_devs_change(uint8_t devs, bool reset) {

    // Another connection, or pairing: not connected and no host LEDs until the radio says so.
    if (devs != md_chosen_devs || reset) {
        md_info.state     = MD_STATE_DISCONNECTED;
        md_info.indicator = 0;
    }
    md_chosen_devs = devs;

    switch (devs) {
        case DEVS_USB: {
            md_send_devctrl(MD_SND_CMD_DEVCTRL_USB);
        } break;
        case DEVS_2G4: {
            md_send_devctrl(MD_SND_CMD_DEVCTRL_2G4);
            if (reset) {
                md_send_text16(MD_SND_CMD_MANUFACTURER, MD_DONGLE_MANUFACTURER);
                md_send_text16(MD_SND_CMD_PRODUCT, MD_DONGLE_PRODUCT);
                md_send_vpid(MD_VENDOR_ID, MD_PRODUCT_ID);
                md_send_devctrl(MD_SND_CMD_DEVCTRL_CLEAN);
                md_send_devctrl(MD_SND_CMD_DEVCTRL_PAIR);
            }
        } break;
        case DEVS_BT1:
        case DEVS_BT2:
        case DEVS_BT3:
        case DEVS_BT4:
        case DEVS_BT5: {
            static const char *const names[] = {MD_BT1_NAME, MD_BT2_NAME, MD_BT3_NAME, MD_BT4_NAME, MD_BT5_NAME};

            md_send_devctrl(MD_SND_CMD_DEVCTRL_BT1 + (devs - DEVS_BT1));
            md_pair_bluetooth(names[devs - DEVS_BT1], reset);
        } break;
        default:
            break;
    }
}

void md_devs_chosen(uint8_t devs) {

    switch (devs) {
        case DEVS_2G4: {
            md_send_devctrl(MD_SND_CMD_DEVCTRL_AFTER_2G4);
        } break;
        case DEVS_BT1:
        case DEVS_BT2:
        case DEVS_BT3:
        case DEVS_BT4:
        case DEVS_BT5: {
            md_send_devctrl(MD_SND_CMD_DEVCTRL_AFTER_BT);
        } break;
        default:
            break;
    }
}

bool md_inquire_bat(void) {

    // Refused while the version is unknown or the queue is full. Other waiting packets don't matter.
    if (md_info.version == 0) {
        return false;
    }

    return md_push_devctrl(MD_SND_CMD_DEVCTRL_INQVOL);
}
