// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include_next <mcuconf.h>

// Settings flash
#undef WB32_SPI_USE_QSPI
#define WB32_SPI_USE_QSPI TRUE
#undef WB32_SPI_QSPI_IRQ_PRIORITY
#define WB32_SPI_QSPI_IRQ_PRIORITY 9

// Touch bar
#undef WB32_SERIAL_USE_UART1
#define WB32_SERIAL_USE_UART1 TRUE

// Radio
#undef WB32_SERIAL_USE_UART3
#define WB32_SERIAL_USE_UART3 TRUE

// Low battery light
#undef WB32_PWM_USE_TIM1
#define WB32_PWM_USE_TIM1 TRUE

// Backlight
#undef WB32_GPT_USE_TIM3
#define WB32_GPT_USE_TIM3 TRUE

// Charging light
#undef WB32_PWM_USE_TIM4
#define WB32_PWM_USE_TIM4 TRUE

// How long the USB wake signal lasts, in ms
#undef WB32_USB_HOST_WAKEUP_DURATION
#define WB32_USB_HOST_WAKEUP_DURATION 2
