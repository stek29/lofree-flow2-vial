// SPDX-License-Identifier: GPL-2.0-or-later
// What our code uses of ChibiOS's USB and timer drivers.
#pragma once
#include <stdint.h>
enum { USB_STOP = 1, USB_READY, USB_SELECTED, USB_ACTIVE, USB_SUSPENDED };
typedef struct { int state; uint16_t status; } USBDriver;
void usbWakeupHost(USBDriver *usbp);
void usbStop(USBDriver *usbp);
void usbDisconnectBus(USBDriver *usbp);

typedef struct { int number; } GPTDriver;
typedef struct {
    uint32_t frequency;
    void (*callback)(GPTDriver *);
    uint32_t cr2, dier;
} GPTConfig;
extern GPTDriver GPTD3;
void gptStart(GPTDriver *gptp, const GPTConfig *config);
void gptStartContinuous(GPTDriver *gptp, uint32_t interval);
void gptStopTimer(GPTDriver *gptp);
