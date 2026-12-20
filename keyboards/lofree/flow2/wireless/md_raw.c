// Copyright 2024 QMK
// SPDX-License-Identifier: GPL-2.0-or-later

// VIA data over the radio.
//
// In: the radio thread keeps the data of the radio's "AF 60" packet. The main loop takes it in md_main_task() and calls
// md_receive_raw_cb(), which calls raw_hid_receive(), the function QMK's raw HID calls for data from the USB host.
// So nothing here runs in the radio thread. With plain QMK that is the one in quantum/via.c. Vial uses the same function
// in its copy of that file, and it hands the Vial commands on to vial_handle_cmd(). Both work on the 32 bytes in
// place and end with raw_hid_send() on the same buffer.
//
// Out: raw_hid_send() calls the send_raw_hid member of the active host driver. USB's driver sends to the USB
// endpoint, as before, and nothing here changes that. The driver in radio_driver.c has md_send_raw() in that
// place, so the reply goes to the radio whenever the radio's driver is the active one, and over USB otherwise.
// That is the rule: the reply follows the connection in use, not the place the question came from.
//
// This is the same in plain QMK and in Vial: both route raw_hid_send() through the active host driver
// (quantum/raw_hid.c, host_raw_hid_send() in tmk_core/protocol/host.c). Nothing is renamed, wrapped or redefined.

#include "raw_hid.h"
#include "module.h"

#ifdef RAW_ENABLE

void md_receive_raw_cb(uint8_t *data, uint8_t length) {
    raw_hid_receive(data, length);
}

#endif
