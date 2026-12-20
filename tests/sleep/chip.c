// SPDX-License-Identifier: GPL-2.0-or-later
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <ch.h>
#include "chip.h"
#include "usb_main.h"

chip_t     chip = {.rcc = {.APB1ENR = 0xD5FA, .APB2ENR = 0x808, .MAINCLKSRC = 1}, .pwr = {.CR0 = 0x109}, .cache = {0x03000012}, .anctl = {1}, .systick = {7}};
chip_t     at_irq_init, at_block1, at_wfi, at_block2, at_clocks, at_unlock;
palevent_t _pal_events[16];
char       chip_log[4096];
bool       stopped, interrupt_waits;
int        stops, straight, pin_interrupts;
void (*before_lock)(void);
void (*before_wfi)(void);

static bool     locked, clocks_lost;
static uint32_t waiting; // pin interrupts, the real content of EXTI->PR

void matrix_init_pins(void);

static void note(const char *what) {
    if (strlen(chip_log) + strlen(what) + 2 > sizeof(chip_log)) return;
    if (chip_log[0]) strcat(chip_log, " ");
    strcat(chip_log, what);
}
void forget_chip(void) { chip_log[0] = 0; }
static void call_once(void (**function)(void)) {
    void (*f)(void) = *function;
    *function       = NULL;
    if (f) f();
}

// ---- Taking turns ----

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  turn  = PTHREAD_COND_INITIALIZER;
static bool            firmwares_turn;
static void (*job)(void);

static void give_turn(bool to_firmware) {
    pthread_mutex_lock(&mutex);
    firmwares_turn = to_firmware;
    pthread_cond_broadcast(&turn);
    while (firmwares_turn == to_firmware) pthread_cond_wait(&turn, &mutex);
    pthread_mutex_unlock(&mutex);
}
static void *firmware(void *arg) {
    (void)arg;
    pthread_mutex_lock(&mutex);
    while (!firmwares_turn) pthread_cond_wait(&turn, &mutex);
    pthread_mutex_unlock(&mutex);
    for (;;) {
        job();
        give_turn(false);
    }
    return NULL;
}
static void one_pass(void) { run(1); }

void power_on(void) {
    static pthread_t thread;
    if (pthread_create(&thread, NULL, firmware, NULL)) abort();
    matrix_init_pins();
    job = start;
    give_turn(true);
    job = one_pass;
}
void go(uint32_t ms) {
    uint32_t zero = now_ms();
    while (!stopped && !restarted && now_ms() - zero < ms) give_turn(true);
}
int until_stop(void) {
    uint32_t zero = now_ms();
    while (!stopped && !restarted && now_ms() - zero < 5000) give_turn(true);
    return stopped ? (int)(now_ms() - zero) : -1;
}

// ---- Pin interrupts ----

static void serve(uint32_t group) {
    uint32_t now = waiting & chip.exti.IMR & group;
    waiting &= ~now;
    for (int i = 0; i < 16; i++) {
        if (!(now >> i & 1)) continue;
        pin_interrupts++;
        chip.exti.PR = 0;
        _pal_events[i].cb(_pal_events[i].arg);
        waiting &= ~chip.exti.PR; // writing ones clears
    }
}
static void serve_all(void) {
    for (int i = 0; i < 5; i++) serve(1 << i);
    serve(0x03E0);
    serve(0xFC00);
}
static void edge(pin_t pin, bool rising) {
    uint32_t pad = pin % 16, line = 1U << pad;
    if ((chip.afio.EXTICR[pad / 4] >> pad % 4 * 4 & 15) != pin / 16) return;
    if (!((rising ? chip.exti.RTSR : chip.exti.FTSR) & line)) return;
    waiting |= line;
    if (stopped) {
        if (waiting & chip.exti.IMR) {
            stopped = false;
            give_turn(true);
        }
    } else if (!locked) {
        serve_all();
    }
}

static const pin_t rows[] = MATRIX_ROW_PINS, cols[] = MATRIX_COL_PINS;

static matrix_row_t closed_keys[MATRIX_ROWS];
static bool row_low(uint8_t row) {
    for (int col = 0; col < MATRIX_COLS; col++) {
        if (closed_keys[row] >> col & 1 && pin_modes[cols[col]] == PIN_OPEN_DRAIN) return true;
    }
    return false;
}
void key(place_t key, bool closed) {
    bool before = row_low(key.row);
    contact(key, closed);
    closed_keys[key.row] = closed ? closed_keys[key.row] | 1 << key.col : closed_keys[key.row] & ~(1 << key.col);
    if (before != row_low(key.row)) edge(rows[key.row], before);
}
void slider(slider_place_t place) {
    bool b9 = gpio_read_pin(B9), c14 = gpio_read_pin(C14);
    set_slider(place);
    bool b9_now = gpio_read_pin(B9), c14_now = gpio_read_pin(C14);
    if (b9 != b9_now) edge(B9, b9_now);
    if (c14 != c14_now) edge(C14, c14_now);
}
void cable(bool in) {
    bool before = gpio_read_pin(C15);
    set_cable(in);
    if (before != in) edge(C15, in);
}
void radio_byte(void) { edge(C11, false); }
void touch_byte(void) { edge(A10, false); }

// ---- What lpwr_wb32.c and lowpower.c call ----

static void clock_on(uint32_t *enr, uint32_t bits, const char *name) {
    *enr |= bits;
    note(name);
}
void rccEnableEXTI(void) { chip.rcc.APB1ENR |= 0x600; }
void rccEnableUART1(void) { clock_on(&chip.rcc.APB1ENR, 1 << 14, "UART1"); }
void rccEnableUART3(void) { clock_on(&chip.rcc.APB2ENR, 1 << 3, "UART3"); }
void rccEnableQSPI(void) { clock_on(&chip.rcc.APB1ENR, 1 << 12, "QSPI"); }
void rccEnableTIM1(void) { clock_on(&chip.rcc.APB1ENR, 1 << 1, "TIM1"); }
void rccEnableTIM3(void) { clock_on(&chip.rcc.APB1ENR, 1 << 3, "TIM3"); }
void rccEnableTIM4(void) { clock_on(&chip.rcc.APB1ENR, 1 << 4, "TIM4"); }
void rccResetEXTI(void) {
    memset(&chip.exti, 0, sizeof(chip.exti));
    memset(&chip.afio, 0, sizeof(chip.afio));
    waiting = 0;
    note("exti-reset");
}
static const char *pin_name(pin_t pin) {
    static char name[8];
    snprintf(name, sizeof(name), "%c%u", "ABCD"[pin / 16], (unsigned)(pin % 16));
    return name;
}
void palEnableLineEvent(pin_t pin, int mode) {
    uint32_t pad = pin % 16, line = 1U << pad;
    char     text[16];

    CHECK(chip.rcc.APB1ENR & 0x600);
    CHECK(!((chip.exti.RTSR | chip.exti.FTSR) & line));
    chip.afio.EXTICR[pad / 4] = (chip.afio.EXTICR[pad / 4] & ~(15U << pad % 4 * 4)) | (pin / 16) << pad % 4 * 4;
    if (mode & PAL_EVENT_MODE_RISING_EDGE) chip.exti.RTSR |= line;
    if (mode & PAL_EVENT_MODE_FALLING_EDGE) chip.exti.FTSR |= line;
    waiting &= ~line;
    chip.exti.IMR |= line;
    snprintf(text, sizeof(text), "%s%c", pin_name(pin), " +-*"[mode]);
    note(text);
}
void palSetLineMode(pin_t pin, uint32_t mode) {
    CHECK(pin == C11 && mode == 7 << 8);
    pin_modes[pin] = PIN_FUNCTION;
    note("C11-serial");
}
void gpio_set_pin_output_open_drain(pin_t pin) { pin_modes[pin] = PIN_OPEN_DRAIN; }
void matrix_init_pins(void) {
    for (int i = 0; i < MATRIX_ROWS; i++) gpio_set_pin_input_high(rows[i]);
    for (int i = 0; i < MATRIX_COLS; i++) gpio_set_pin_input_high(cols[i]);
    note("matrix-pins");
}

void chSysDisable(void) {
    call_once(&before_lock);
    locked = true;
    note("lock");
}
void irqInit(void) {
    CHECK(locked);
    waiting &= ~chip.exti.PR;
    chip.exti.PR = 0;
    at_irq_init  = chip;
    note("irqInit");
}
void fake_code_block(const char *name) {
    if (name[5] == '1') {
        at_block1 = chip;
    } else {
        at_block2 = chip;
    }
    note(name);
}

// Whatever the reason: these must be right at every stop, or there may be no way back.
static void ways_back_are_there(void) {
    static const pin_t always[] = {C15, B9, C14};

    CHECK(locked);
    CHECK(chip.scb.SCR & 4);
    for (int i = 0; i < 3; i++) {
        uint32_t pad = always[i] % 16, line = 1U << pad;
        CHECK(chip.exti.IMR & line);
        CHECK(chip.exti.RTSR & line);
        CHECK((chip.afio.EXTICR[pad / 4] >> pad % 4 * 4 & 15) == always[i] / 16);
        CHECK(pin_modes[always[i]] == (always[i] == C15 ? PIN_IN : PIN_IN_UP));
    }
    CHECK(pin_level(C7) == 1);
    CHECK(fake_usb.state == USB_STOP);
    CHECK(light_level == 0);
}
void fake_wfi(void) {
    ways_back_are_there();
    call_once(&before_wfi);
    at_wfi = chip;
    note("WFI");
    // With the light on its timer's interrupt waits, and the chip goes straight through.
    if (interrupt_waits || light_level || waiting & chip.exti.IMR) {
        interrupt_waits = false;
        straight++;
    } else {
        stopped = true;
        stops++;
        give_turn(false);
    }
    clocks_lost      = true;
    chip.rcc.APB1ENR = chip.rcc.APB2ENR = 0;
}
void __chibios_override___early_init(void) {
    CHECK(locked);
    at_clocks = chip;
    chip.rcc.MAINCLKSRC = 1;
    chip.cache.CR       = 0x03000012;
    chip.anctl.PLLENR   = 1;
    chip.rcc.APB1ENR    = 0x8100;
    chip.rcc.APB1ENR |= 0x1E0;
    chip.rcc.APB2ENR = 0x800;
    clocks_lost      = false;
    note("clocks");
}
void chSysEnable(void) {
    CHECK(!clocks_lost);
    at_unlock = chip;
    locked    = false;
    note("unlock");
    serve_all();
}
