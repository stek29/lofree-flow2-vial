// SPDX-License-Identifier: GPL-2.0-or-later
// The chip as far as wireless/lpwr_wb32.c uses it: registers in memory, with the names and values of the public header.
#pragma once
#include "../../keys/fake/hal.h"
#include "quantum.h"

typedef struct { uint32_t APB1ENR, APB2ENR, APB1RSTR, MAINCLKSRC, MAINCLKUEN; } rcc_t;
typedef struct { uint32_t PR, IMR, RTSR, FTSR; } exti_t;
typedef struct { uint32_t EXTICR[4]; } afio_t;
typedef struct { uint32_t ANAKEY1, ANAKEY2, CR0, CFGR; } pwr_t;
typedef struct { uint32_t CR; } cache_t;
typedef struct { uint32_t PLLENR; } anctl_t;
typedef struct { uint32_t ICSR, SCR; } scb_t;
typedef struct { uint32_t ISPR[8], ICPR[8]; } nvic_t;
typedef struct { uint32_t CTRL; } systick_t;
typedef struct {
    rcc_t     rcc;
    exti_t    exti;
    afio_t    afio;
    pwr_t     pwr;
    cache_t   cache;
    anctl_t   anctl;
    scb_t     scb;
    nvic_t    nvic;
    systick_t systick;
} chip_t;
extern chip_t chip;

#define RCC (&chip.rcc)
#define EXTI (&chip.exti)
#define AFIO (&chip.afio)
#define PWR (&chip.pwr)
#define CACHE (&chip.cache)
#define ANCTL (&chip.anctl)
#define SCB (&chip.scb)
#define NVIC (&chip.nvic)
#define SysTick (&chip.systick)

#define CACHE_CR_CHEEN 0x03000000U
#define CACHE_CR_PREFEN_ON 0x10U
#define CACHE_CR_LATENCY_0WS 0U
#define CACHE_CR_LATENCY_4WS 4U
#define RCC_MAINCLKSRC_MHSI 0U
#define RCC_MAINCLKUEN_ENA 1U
#define SCB_ICSR_PENDSTCLR_Msk (1U << 25)
#define SCB_SCR_SLEEPDEEP_Msk 4U
#define SysTick_CTRL_ENABLE_Msk 1U

// As ../../keyboards/lofree/flow2/mcuconf.h
#define WB32_SERIAL_USE_UART1 1
#define WB32_SERIAL_USE_UART3 1
#define WB32_SPI_USE_QSPI 1
#define WB32_PWM_USE_TIM1 1
#define WB32_GPT_USE_TIM3 1
#define WB32_PWM_USE_TIM4 1
void rccEnableEXTI(void);
void rccResetEXTI(void);
void rccEnableUART1(void);
void rccEnableUART3(void);
void rccEnableQSPI(void);
void rccEnableTIM1(void);
void rccEnableTIM3(void);
void rccEnableTIM4(void);

// Pins
#define PAL_USE_CALLBACKS TRUE
#define TRUE 1
#define ROW2COL 1
#define DIODE_DIRECTION ROW2COL
#define MATRIX_ROW_PINS {A1, A2, A3, A4, C13}
#define MATRIX_COL_PINS {C0, C1, C2, C3, A5, C4, C5, B0, B1, B10, B11, B12, B13, B14, B15}
#define PAL_PAD(line) ((line) % 16)
#define PAL_MODE_ALTERNATE(n) ((n) << 8)
#define PAL_OUTPUT_TYPE_PUSHPULL 0
#define PAL_OUTPUT_SPEED_HIGHEST 0
enum { PAL_EVENT_MODE_RISING_EDGE = 1, PAL_EVENT_MODE_FALLING_EDGE, PAL_EVENT_MODE_BOTH_EDGES };
typedef struct {
    void (*cb)(void *);
    void *arg;
} palevent_t;
extern palevent_t _pal_events[16];
void palEnableLineEvent(pin_t line, int mode);
void palSetLineMode(pin_t line, uint32_t mode);
void gpio_set_pin_output_open_drain(pin_t pin);
#define waitInputPinDelay()

// The stop
void irqInit(void);
void fake_wfi(void);
void fake_code_block(const char *name);
#define __WFI() fake_wfi()
#define PRE_LP() fake_code_block("block1")
#define POST_LP() fake_code_block("block2")
