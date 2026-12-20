// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

// device index
enum {
    DEVS_USB = 0,
    DEVS_BT1,
    DEVS_BT2,
    DEVS_BT3,
    DEVS_BT4,
    DEVS_BT5,
    DEVS_2G4,
};

enum {
    MD_STATE_NONE = 0,
    MD_STATE_PAIRING,
    MD_STATE_CONNECTED,
    MD_STATE_DISCONNECTED,
    MD_STATE_UNPAIRED,
    MD_STATE_REJECT,
};

enum {
    MD_SND_CMD_KB_LEN           = 8,
    MD_SND_CMD_NKRO_LEN         = 14,
    MD_SND_CMD_CONSUMER_LEN     = 2,
    MD_SND_CMD_SYSTEM_LEN       = 1,
    MD_SND_CMD_FN_LEN           = 1,
    MD_SND_CMD_MOUSE_LEN        = 5,
    MD_SND_CMD_DEVINFO_LEN      = 18,
    MD_SND_CMD_MANUFACTURER_LEN = 46,
    MD_SND_CMD_PRODUCT_LEN      = 46,
};

enum {
    /* send report */
    MD_SND_CMD_SEND_KB       = 0xA1,
    MD_SND_CMD_SEND_NKRO     = 0xA2,
    MD_SND_CMD_SEND_CONSUMER = 0xA3,
    MD_SND_CMD_SEND_SYSTEM   = 0xA4,
    MD_SND_CMD_SEND_FN       = 0xA5,
    MD_SND_CMD_SEND_LAYERS   = 0xA7, // Mac or Windows layers in use
    MD_SND_CMD_SEND_MOUSE    = 0xA8,
    MD_SND_CMD_SEND_DEVINFO  = 0xA9,
    MD_SND_CMD_IDENT         = 0xAA, // identity check
    /* Dongle */
    MD_SND_CMD_MANUFACTURER = 0xAB,
    MD_SND_CMD_PRODUCT      = 0xAC,
    MD_SND_CMD_VPID         = 0xAD,
    MD_SND_CMD_RAW          = 0xAF,
    MD_SND_CMD_RAW_IN       = 0x61,
    /* device ctrl */
    MD_SND_CMD_DEVCTRL                    = 0xA6,
    MD_SND_CMD_DEVCTRL_USB                = 0x11,
    MD_SND_CMD_DEVCTRL_2G4                = 0x30,
    MD_SND_CMD_DEVCTRL_BT1                = 0x31,
    MD_SND_CMD_DEVCTRL_BT2                = 0x32,
    MD_SND_CMD_DEVCTRL_BT3                = 0x33,
    MD_SND_CMD_DEVCTRL_BT4                = 0x34,
    MD_SND_CMD_DEVCTRL_BT5                = 0x35,
    MD_SND_CMD_DEVCTRL_PAIR               = 0x51,
    MD_SND_CMD_DEVCTRL_CLEAN              = 0x52,
    MD_SND_CMD_DEVCTRL_INQVOL             = 0x53,
    MD_SND_CMD_DEVCTRL_SLEEP_INSTANT      = 0x54, // reserved
    MD_SND_CMD_DEVCTRL_SLEEP_BT_EN        = 0x55, // timeout 30min enable in BT mode
    MD_SND_CMD_DEVCTRL_SLEEP_BT_DIS       = 0x56, // timeout 30min disable in BT mode
    MD_SND_CMD_DEVCTRL_SLEEP_2G4_EN       = 0x57, // timeout 30min enable in 2.4G mode
    MD_SND_CMD_DEVCTRL_SLEEP_2G4_DIS      = 0x58, // timeout 30min enable in 2.4G mode
    MD_SND_CMD_DEVCTRL_RSV_DEBUG          = 0x60, // reserved
    MD_SND_CMD_DEVCTRL_RSV_SLEEP          = 0x61, // reserved
    MD_SND_CMD_DEVCTRL_FORCED_PAIRING_BT  = 0x62, // forced pairing, to be used in a factory environment.
    MD_SND_CMD_DEVCTRL_FORCED_PAIRING_2G4 = 0x63, // forced pairing, to be used in a factory environment.
    MD_SND_CMD_DEVCTRL_CHARGING           = 0x64, // battery power control.
    MD_SND_CMD_DEVCTRL_CHARGING_STOP      = 0x65, // battery power control.
    MD_SND_CMD_DEVCTRL_CHARGING_DONE      = 0x66, // battery power control.
    MD_SND_CMD_DEVCTRL_FW_VERSION         = 0x70, // module fw version.
    MD_SND_CMD_INVALID_DATA               = 0x00, // unused
};

enum {
    MD_REV_CMD_RAW                  = 0xAF,
    MD_REV_CMD_RAW_OUT              = 0x60,
    MD_REV_CMD_INDICATOR            = 0x5A,
    MD_REV_CMD_DEVCTRL              = 0x5B,
    MD_REV_CMD_DEVCTRL_BAT_LOW      = 0x21, // unused
    MD_REV_CMD_DEVCTRL_BAT_PWROFF   = 0x22, // unused
    MD_REV_CMD_DEVCTRL_BAT_NORMAL   = 0x23, // unused
    MD_REV_CMD_DEVCTRL_PAIRING      = 0x31,
    MD_REV_CMD_DEVCTRL_CONNECTED    = 0x32,
    MD_REV_CMD_DEVCTRL_DISCONNECTED = 0x33,
    MD_REV_CMD_DEVCTRL_DONE         = 0x34, // reserved
    MD_REV_CMD_DEVCTRL_RECONNECT    = 0x35, // reserved
    MD_REV_CMD_DEVCTRL_REJECT       = 0x36,
    MD_REV_CMD_DEVCTRL_UNPAIRED     = 0x37, // reserved
    MD_REV_CMD_DEVCTRL_MD_WAKEUP    = 0x42, // unused
    MD_REV_CMD_DEVCTRL_CLS_UART     = 0x43, // unused
    MD_REV_CMD_BATVOL               = 0x5C,
    MD_REV_CMD_MD_FW_VERSION        = 0x5D,
    MD_REV_CMD_BAT2                 = 0x5E, // second battery value, only stored
    MD_REV_CMD_IDENT                = 0xAA, // identity reply
    MD_REV_CMD_HOST_STATE           = 0x60,
    MD_REV_CMD_HOST_STATE_SUSPEND   = 0x00,
    MD_REV_CMD_HOST_STATE_RESUME    = 0x01,
};

// Bytes of a serial number in the identity check.
#define MD_SERIAL_LEN 12

// Provided by the other parts.
//
// THREADS. The radio has its own thread. It can interrupt the main loop at any point, also in the middle of changing a
// variable. Functions marked "radio thread" are called from it: they must be short, must not wait, and must not
// call QMK functions that belong to the main loop. Anything they change that the main loop changes too needs a lock
// (ATOMIC_BLOCK_RESTORESTATE). So does anything of more than one step that the main loop only reads.
// connection_current() in connection.h is also called from both.

// Power: false while the keyboard sleeps, is about to, or is waking up.
// Radio thread and main loop.
bool radio_awake(void);
// Power: the radio says the host is awake (true, "60 01") or asleep ("60" and any other value).
// If awake and the keyboard is going to sleep, asleep or waking up, start waking up and count the delay from now.
// If asleep and the keyboard is awake, ask for sleep (and throw the request away on USB).
// Radio thread.
void radio_host_state(bool awake);
// Power: VIA data came in while radio_awake() is false. Start waking up, without restarting the delay.
// Radio thread.
void radio_wake_for_data(void);
// Power: true once switching off, or sleep on low battery, has begun. Key and mouse reports then go out as zeros,
// media and system reports are left out.
// Main loop.
bool radio_switching_off(void);

// Call once, after ChibiOS has started. Ends with md_thread_start().
void md_init(void);
// Call on every pass of the main loop: VIA data, waiting reports, battery question.
void md_main_task(void);

// In radio_hw.c. Tests replace all three.
//
// Starts the radio thread.
void md_thread_start(void);
// The chip's serial number, MD_SERIAL_LEN bytes. Radio thread.
void md_read_serial(uint8_t *out);
// A random number from 0 to 7FFFFFFF, the same for the same seed. Radio thread.
uint32_t md_ident_random(uint32_t seed);

// Radio thread only. One pass: send, receive, identity check, version question.
void md_thread_pass(void);
// Radio thread only. Straight to the serial port, which can wait until there is room.
void md_send_pkt(uint8_t *data, uint32_t len);

// The rest is for the main loop. It only puts packets in the queue and never waits for the radio.
void md_send_kb(uint8_t *data);
void md_send_nkro(uint8_t *data);
void md_send_consumer(uint8_t *data);
void md_send_system(uint8_t *data);
void md_send_fn(uint8_t *data);
void md_send_mouse(uint8_t *data);
// Sends 32 bytes of VIA data to the radio. Anything else is ignored.
void md_send_raw(uint8_t *data, uint8_t length);
// Gets VIA data from the radio, in the main loop. The default does nothing; md_raw.c hands it to QMK.
void md_receive_raw_cb(uint8_t *data, uint8_t length);
// Called at the end of each pass of md_main_task. Resends reports that didn't fit in the queue.
void md_report_task(void);
void md_send_devctrl(uint8_t cmd);
void md_send_vpid(uint16_t vid, uint16_t pid);
void md_send_devinfo(const char *name);
void md_calc_check_sum(uint8_t *data, uint32_t length);
// Adds the checksum and queues the packet. False if it can't be taken now: the queue is full, or it is a key report (A1)
// and the reply to the identity check is missing, which holds back one report. Send such a report again later.
bool md_queue_packet(const uint8_t *data, uint32_t length);
uint8_t md_selected_device(void);
// A choice: first md_devs_change(), then md_devs_chosen(), which queues the last packet. Saving goes in between.
void md_devs_change(uint8_t devs, bool reset);
void md_devs_chosen(uint8_t devs);
bool md_inquire_bat(void);
uint8_t md_get_version(void);
uint8_t *md_getp_state(void);
uint8_t *md_getp_bat(void);
uint8_t *md_getp_bat2(void);
uint8_t *md_getp_indicator(void);
