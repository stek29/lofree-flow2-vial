// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
typedef enum { USB_DEVICE_STATE_INIT = 1, USB_DEVICE_STATE_CONFIGURED, USB_DEVICE_STATE_SUSPEND } usb_configure_state_t;
typedef enum { USB_PROTOCOL_BOOT = 0, USB_PROTOCOL_REPORT } usb_hid_protocol_t;
struct usb_device_state { usb_configure_state_t configure_state; };
void notify_usb_device_state_change_kb(struct usb_device_state state);
void notify_usb_device_state_change_user(struct usb_device_state state);
void usb_device_state_set_protocol(usb_hid_protocol_t protocol);
