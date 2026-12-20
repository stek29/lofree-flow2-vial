// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "hal.h"
extern USBDriver fake_usb;
#define USB_DRIVER fake_usb
void restart_usb_driver(USBDriver *usbp);
