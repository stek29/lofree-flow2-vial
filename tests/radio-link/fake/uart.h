// SPDX-License-Identifier: GPL-2.0-or-later
// Stand-in for QMK's uart driver, backed by two buffers.
#pragma once

#include <stdbool.h>
#include <stdint.h>

void    uart_init(uint32_t baud);
void    uart_transmit(const uint8_t *data, uint16_t length);
bool    uart_available(void);
uint8_t uart_read(void);

// Test controls
void     fake_clock_set(uint32_t ms);
void     fake_uart_reset(void);
void     fake_uart_feed(const uint8_t *data, uint32_t length);
uint32_t fake_tx_count(void);
uint32_t fake_tx_time(uint32_t i);
uint32_t fake_tx_len(uint32_t i);
const uint8_t *fake_tx_data(uint32_t i);
