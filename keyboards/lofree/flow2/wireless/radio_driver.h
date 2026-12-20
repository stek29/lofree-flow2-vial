// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "host_driver.h"

// QMK's host driver for the radio. The connection part sets it with host_set_driver() when a wireless
// connection is in use, and puts the USB driver back for USB.
extern host_driver_t radio_host_driver;

// Releases all keys on the radio: A1 with zeros twice, then A2 with zeros if it wasn't zero already.
// Before that it drops every report that waits for room in the queue, also when the radio isn't connected.
// Releases nothing unless the radio is connected, and leaves the six places as they are then.
// The connection part calls it when it leaves wireless for USB.
void radio_release_all(void);

// Queues the packet for the layers in use: A7 80 for Mac, A7 81 for Windows. A change of layers, start-up and
// waking up decide when; that belongs to other parts.
void radio_send_layers(bool mac);
