// SPDX-License-Identifier: GPL-2.0-or-later
#include "touch_bar_hw.h"

#include "hal.h"
#include "gpio.h"

#define TB_TX A9
#define TB_RX TOUCH_BAR_PIN_RX

#define TB_PINMODE_SERIAL (PAL_MODE_ALTERNATE(7) | PAL_WB32_OTYPE_PUSHPULL | PAL_WB32_PUPDR_PULLUP | PAL_WB32_OSPEED_HIGH)

static bool started;

static void pins_serial(void) {
    palSetLineMode(TB_TX, TB_PINMODE_SERIAL);
    palSetLineMode(TB_RX, TB_PINMODE_SERIAL);
}

void touch_bar_hw_init(void) {
    if (started) {
        return;
    }
    started = true;
    pins_serial();
    // The driver has no defaults for single fields: a word length left out would be 5 data bits.
    static const SerialConfig cfg = {
        .speed                = 9600,
        .UART_WordLength      = UART_WordLength_8b,
        .UART_StopBits        = UART_StopBits_One,
        .UART_Parity          = UART_Parity_None,
        .UART_AutoFlowControl = UART_AutoFlowControl_None,
    };
    sdStart(&SD1, &cfg);
}

bool touch_bar_hw_read(uint8_t *byte) {
    msg_t m = sdGetTimeout(&SD1, TIME_IMMEDIATE);
    if (m < 0) {
        return false;
    }
    *byte = (uint8_t)m;
    return true;
}

void touch_bar_hw_write(const uint8_t *data, uint8_t len) {
    sdWrite(&SD1, data, len);
}

void touch_bar_hw_pins_rx_sleep(void) {
    palSetLineMode(TB_RX, PAL_MODE_INPUT_PULLUP);
}

void touch_bar_hw_pins_tx_sleep(void) {
    palSetLineMode(TB_TX, PAL_MODE_INPUT_PULLUP);
}

void touch_bar_hw_pin_tx_serial(void) {
    palSetLineMode(TB_TX, TB_PINMODE_SERIAL);
}

void touch_bar_hw_pins_serial(void) {
    pins_serial();
}
