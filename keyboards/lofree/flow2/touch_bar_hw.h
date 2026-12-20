// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Serial port to the touch bar: UART1, A9 sends, A10 receives, 9600 8N1.
// Needs HAL_USE_SERIAL, the UART1 driver and 128-byte buffers in the board config.

#define TOUCH_BAR_PIN_RX A10

// Sets up the pins and starts the port. A second call does nothing.
void touch_bar_hw_init(void);

// Takes one byte from the receive buffer without waiting.
bool touch_bar_hw_read(uint8_t *byte);

void touch_bar_hw_write(const uint8_t *data, uint8_t len);

// Sleep: A10 / A9 become inputs with pull-up.
void touch_bar_hw_pins_rx_sleep(void);
void touch_bar_hw_pins_tx_sleep(void);

// A9 alone back to the serial port.
void touch_bar_hw_pin_tx_serial(void);
// Both pins back to the serial port.
void touch_bar_hw_pins_serial(void);
