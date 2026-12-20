// Copyright 2024 Su (@isuua)
// SPDX-License-Identifier: GPL-2.0-or-later

// Stopping the chip and starting it again: Westberry's public lpwr_wb32.c, qmk_westberry at commit
// a59fa7e7ff4320b875d3c69c5ef14d144ff1256d. THE ORDER AND THE VALUES MATTER: a chip that stops and hears nothing can't be flashed.
// Changed:
//  - Arming starts from a reset of the pin interrupts. The matrix is armed only for idle sleep. The radio's pin has a pull-up and
//    only the falling edge. Cable, slider and touch bar are added.
//  - The pins' interrupt leaves the pin interrupts switched on.
//  - Before the stop the clock goes to the internal 8 MHz, and the pin interrupts are switched on there and not while arming.
//  - Going back to the normal clock calls the clock and port set-up of the board file itself. The __early_init() around it, QMK's, also runs
//    the Esc check of esc_at_start.c: waking the keyboard with Esc would start DFU.
// Left out: matrices the other way round, peripherals that the chip code has no use for here, weak functions.

#include "quantum.h"
#include <hal.h>
#include "util.h"
#include "lowpower.h"
#include "slider.h"
#include "touch_bar.h"
#include "touch_bar_hw.h"
#include "computer.h"

static const pin_t row_pins[MATRIX_ROWS] = MATRIX_ROW_PINS;
static const pin_t col_pins[MATRIX_COLS] = MATRIX_COL_PINS;

#if PAL_USE_CALLBACKS != TRUE
#    error PAL_USE_CALLBACKS must be set to TRUE!
#endif

#if DIODE_DIRECTION != ROW2COL
#    error DIODE_DIRECTION must be ROW2COL!
#endif

#ifndef PRE_LP // the unit tests have their own
// clang-format off
static const uint32_t pre_lp_code[] = {553863175u, 554459777u, 1208378049u, 4026624001u, 688390415u, 554227969u, 3204472833u, 1198571264u, 1073807360u, 1073808388u};
#define PRE_LP() ((void (*)(void))((unsigned int)(pre_lp_code) | 0x01))()

static const uint32_t post_lp_code[] = {553863177u, 554459777u, 1208509121u, 51443856u, 4026550535u, 1745485839u, 3489677954u, 536895496u, 673389632u, 1198578684u, 1073807360u, 536866816u, 1073808388u};
#define POST_LP() ((void (*)(void))((unsigned int)(post_lp_code) | 0x01))()
// clang-format on
#endif

// The board file's __early_init(), as init_hooks.h of QMK renames it.
void __chibios_override___early_init(void);

static void palcallback(void *arg) {
    uint8_t line = (uintptr_t)arg & 0xFF;

    switch (line) {
        case PAL_PAD(UART_RX_PIN): {
            lpwr_set_sleep_wakeupcd(LPWR_WAKEUP_UART);
        } break;
        case PAL_PAD(COMPUTER_PIN_CABLE): {
            lpwr_set_sleep_wakeupcd(LPWR_WAKEUP_CABLE);
        } break;
        case PAL_PAD(SLIDER_PIN_B9):
        case PAL_PAD(SLIDER_PIN_C14): {
            lpwr_set_sleep_wakeupcd(LPWR_WAKEUP_SWITCH);
        } break;
        default: { // the rows and the touch bar
            lpwr_set_sleep_wakeupcd(LPWR_WAKEUP_MATRIX);
        } break;
    }

    // If two pins changed, only the first one served counts.
    EXTI->PR = 0xFFFFFFFF;
}

static void pal_events_init(void) {

    for (uint8_t i = 0; i < 16; i++) {
        _pal_events[i].cb  = palcallback;
        _pal_events[i].arg = (void *)(uintptr_t)i;
    }
}

void lpwr_exti_init(void) {
    bool idle = lpwr_get_mode() == LPWR_MODE_TIMEOUT;

    /* Forget every pin armed before. */
    rccEnableEXTI();
    rccResetEXTI();

    pal_events_init();

    if (idle) {
        for (uint8_t i = 0; i < ARRAY_SIZE(col_pins); i++) {
            gpio_set_pin_output_open_drain(col_pins[i]);
            gpio_write_pin_low(col_pins[i]);
        }

        for (uint8_t i = 0; i < ARRAY_SIZE(row_pins); i++) {
            gpio_set_pin_input_high(row_pins[i]);
            waitInputPinDelay();
            palEnableLineEvent(row_pins[i], PAL_EVENT_MODE_BOTH_EDGES);
        }
    }

    gpio_set_pin_input_high(UART_RX_PIN);
    waitInputPinDelay();
    palEnableLineEvent(UART_RX_PIN, PAL_EVENT_MODE_FALLING_EDGE);

    /* The ways back in: cable and slider, always, whatever the reason. Their pins stay as they are. */
    palEnableLineEvent(COMPUTER_PIN_CABLE, PAL_EVENT_MODE_RISING_EDGE);
    palEnableLineEvent(SLIDER_PIN_B9, PAL_EVENT_MODE_RISING_EDGE);
    palEnableLineEvent(SLIDER_PIN_C14, PAL_EVENT_MODE_RISING_EDGE);

    if (touch_bar_may_wake_by_touch(idle)) {
        palEnableLineEvent(TOUCH_BAR_PIN_RX, PAL_EVENT_MODE_FALLING_EDGE);
    }
}

void lpwr_clock_enable(void) {

    __chibios_override___early_init();

    rccEnableEXTI();

    /* Every peripheral that this build uses needs its line here, or it stays dead after the first sleep. */
#if WB32_SERIAL_USE_UART1
    rccEnableUART1();
#endif
#if WB32_SERIAL_USE_UART2
    rccEnableUART2();
#endif
#if WB32_SERIAL_USE_UART3
    rccEnableUART3();
#endif
#if WB32_SPI_USE_QSPI
    rccEnableQSPI();
#endif
#if WB32_SPI_USE_SPIM2
    rccEnableSPIM2();
#endif
#if WB32_I2C_USE_I2C1
    rccEnableI2C1();
#endif
#if WB32_I2C_USE_I2C2
    rccEnableI2C2();
#endif
#if WB32_GPT_USE_TIM1 || WB32_ICU_USE_TIM1 || WB32_PWM_USE_TIM1
    rccEnableTIM1();
#endif
#if WB32_ST_USE_TIM2 || WB32_GPT_USE_TIM2 || WB32_ICU_USE_TIM2 || WB32_PWM_USE_TIM2
    rccEnableTIM2();
#endif
#if WB32_ST_USE_TIM3 || WB32_GPT_USE_TIM3 || WB32_ICU_USE_TIM3 || WB32_PWM_USE_TIM3
    rccEnableTIM3();
#endif
#if WB32_ST_USE_TIM4 || WB32_GPT_USE_TIM4 || WB32_ICU_USE_TIM4 || WB32_PWM_USE_TIM4
    rccEnableTIM4();
#endif

    palSetLineMode(UART_RX_PIN, PAL_MODE_ALTERNATE(UART_RX_PAL_MODE) | PAL_OUTPUT_TYPE_PUSHPULL | PAL_OUTPUT_SPEED_HIGHEST);
}

// To the internal 8 MHz. As wb32_set_main_clock_to_mhsi() of ChibiOS-Contrib, but with the first write to CACHE->CR, which stock has:
// more wait states until the slow clock runs, none only after that.
static void wb32_slow_clock(void) {

    /* Unlocks write to ANCTL registers */
    PWR->ANAKEY1 = 0x03;
    PWR->ANAKEY2 = 0x0C;

    CACHE->CR = CACHE_CR_CHEEN | CACHE_CR_PREFEN_ON | CACHE_CR_LATENCY_4WS;

    RCC->MAINCLKSRC = RCC_MAINCLKSRC_MHSI;
    RCC->MAINCLKUEN = RCC_MAINCLKUEN_ENA;

    CACHE->CR = CACHE_CR_CHEEN | CACHE_CR_PREFEN_ON | CACHE_CR_LATENCY_0WS;

    /* PLL Disable */
    ANCTL->PLLENR = 0x00;

    /* Locks write to ANCTL registers */
    PWR->ANAKEY1 = 0x00;
    PWR->ANAKEY2 = 0x00;
}

// With all interrupts disabled, by PRIMASK.
static void wb32_stop_mode(void) {

    SysTick->CTRL &= ~SysTick_CTRL_ENABLE_Msk;

    wb32_slow_clock();

    /* Prevent the chip from being unable to enter stop mode due to pending interrupts */
    EXTI->PR = 0x7FFFF;
    // As in public, this looks only at the first interrupt of each 32. Another one that waits makes the chip go straight through
    // the stop. It then tries again 200 ms later.
    for (uint8_t i = 0; i < 8; i++) {
        for (uint8_t j = 0; j < 32; j++) {
            if (NVIC->ISPR[i] & (0x01UL < j)) {
                NVIC->ICPR[i] = (0x01UL < j);
            }
        }
    }
    SCB->ICSR |= SCB_ICSR_PENDSTCLR_Msk; // Clear Systick IRQ Pending

    /* IRQ subsystem initialization.*/
    irqInit();

    /* Clear all bits except DBP and FCLKSD bit */
    PWR->CR0 &= 0x09U;

    // STOP LP4 MODE S32KON
    PWR->CR0 |= 0x3B004U;
    PWR->CFGR = 0x3B3;

    PRE_LP();

    /* Set SLEEPDEEP bit of Cortex System Control Register */
    SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;

    /* Request Wait For Interrupt */
    __WFI();

    POST_LP();

    /* Clear SLEEPDEEP bit of Cortex System Control Register */
    SCB->SCR &= (~SCB_SCR_SLEEPDEEP_Msk);

    SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk;
}

void mcu_stop_mode(void) {

    wb32_stop_mode();
}
