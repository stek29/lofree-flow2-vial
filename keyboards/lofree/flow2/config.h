// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Settings flash: an SPI chip on the QSPI block, used as plain SPI.
#define SPI_DRIVER SPIDQ
#define SPI_SCK_PIN B3
#define SPI_SCK_PAL_MODE 5
#define SPI_MISO_PIN B4
#define SPI_MISO_PAL_MODE 5
#define SPI_MOSI_PIN B5
#define SPI_MOSI_PAL_MODE 5
#define EXTERNAL_FLASH_SPI_SLAVE_SELECT_PIN C12

// Backlight: QMK's timer driver with stock's breathing curve, backlight_flow2.c, on timer 3.
#define BACKLIGHT_GPT_DRIVER GPTD3

// Radio: UART3. The touch bar's UART1 is set up in touch_bar_hw.c.
#define UART_DRIVER SD3
#define UART_TX_PIN C10
#define UART_TX_PAL_MODE 7
#define UART_RX_PIN C11
#define UART_RX_PAL_MODE 7

// Sleep, in ms: without use, and from the decision to the work before the stop. The delays before the stop and at waking up are
// 200, as in the public code.
#define LPWR_TIMEOUT 60000
#define LPWR_PRESLEEP_DELAY 50

// The touch bar, as a knob.
#define NUM_ENCODERS 1

// Between press and release of a key that QMK sends itself, and between macro steps, in ms.
#define TAP_CODE_DELAY 1

// VIA's command 0A resets the keymap and the macros, as in stock.
#define VIA_EEPROM_ALLOW_RESET

// Bluetooth names, used for pairing and when the settings are erased.
#define MD_BT1_NAME "Flow2-68@Lofree"
#define MD_BT2_NAME "Flow2-68@Lofree"
#define MD_BT3_NAME "Flow2-68@Lofree"
