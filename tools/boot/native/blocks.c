// SPDX-License-Identifier: GPL-2.0-or-later
/* Blocks of the chip that the firmware uses all the time: pins, pin interrupts, timers, SPI, and the settings flash behind
   it. The others are in chip.py and usb.py. Behaviour from Westberry's public drivers; SPI is the Synopsys block. */
#include "core.h"

static void clock_check(Core *c, uint32_t block, bool write) {
    static const uint8_t bit[SCS] = {5, 6, 7, 8, 10, 9, 1, 2, 3, 4, 12};
    if (!(F(apb1enr) >> bit[block] & 1)) report(c, write ? R_CLOCK_WRITE : R_CLOCK_READ, block, 0, 0, "");
}

/* ---- pins ------------------------------------------------------------------------------------------------------ */
/* Two bits for each pin to one bit for each pin whose two bits are `value`. */
static uint32_t pins_with(uint32_t reg, uint32_t value) {
    uint32_t v = reg ^ ~(value * 0x55555555u);          /* both bits 1 where it matches */
    v &= v >> 1 & 0x55555555u;
    v = (v | v >> 1) & 0x33333333u;
    v = (v | v >> 2) & 0x0F0F0F0Fu;
    v = (v | v >> 4) & 0x00FF00FFu;
    return (v | v >> 8) & 0xFFFF;
}

static uint32_t spread2(uint32_t v) {
    v = (v | v << 8) & 0x00FF00FFu;
    v = (v | v << 4) & 0x0F0F0F0Fu;
    v = (v | v << 2) & 0x33333333u;
    v = (v | v << 1) & 0x55555555u;
    return v * 3;
}

static uint32_t spread4(uint32_t v) {
    v = (v | v << 12) & 0x000F000Fu;
    v = (v | v << 6) & 0x03030303u;
    v = (v | v << 3) & 0x11111111u;
    return v * 15;
}

/* Pins the chip itself holds low. */
static uint32_t low(const Core *c, uint32_t port) { return c->f.gpio_outputs[port] & ~c->f.gpio_odr[port]; }

static uint32_t function_of(const Core *c, uint32_t where) {
    uint32_t port = where >> 8, pin = where & 15;
    if ((c->f.gpio_moder[port] >> 2 * pin & 3) != 2) return 16;
    return (pin < 8 ? c->f.gpio_afrl[port] : c->f.gpio_afrh[port]) >> 4 * (pin & 7) & 15;
}

static uint32_t levels(const Core *c, uint32_t port) {
    uint32_t out = c->f.gpio_outputs[port];
    uint32_t v = (out & c->f.gpio_odr[port]) | (~out & (c->f.gpio_high[port] | (c->f.gpio_pullup[port] & ~c->f.gpio_held[port])));
    for (uint32_t row = 0; row < c->nrows; row++) {     /* a pressed key connects its row to its column */
        uint32_t keys = c->f.pressed[row], pin = c->rows[row];
        if (!keys || pin >> 8 != port || out >> (pin & 15) & 1) continue;
        for (; keys; keys &= keys - 1) {
            uint32_t col = c->cols[__builtin_ctz(keys)];
            if (low(c, col >> 8) >> (col & 15) & 1) v &= ~(1u << (pin & 15));
        }
    }
    return v & 0xFFFF;
}

static void flash_select(Core *c, bool on);

static void pins_changed(Core *c, uint32_t port) {
    if (port == c->cs >> 8) flash_select(c, low(c, port) >> (c->cs & 15) & 1);
    exti_look(c);
}

void modes_changed(Core *c, uint32_t port) {
    c->f.gpio_outputs[port] = pins_with(c->f.gpio_moder[port], 1);
    c->f.gpio_inputs[port] = pins_with(c->f.gpio_moder[port], 0);
    c->f.gpio_pullup[port] = pins_with(c->f.gpio_pupdr[port], 1);
    pins_changed(c, port);
}

static uint32_t gpio_read(Core *c, uint32_t p, uint32_t offset) {
    switch (offset) {
    case 0x00: return c->f.gpio_moder[p];
    case 0x04: return c->f.gpio_otyper[p];
    case 0x08: return c->f.gpio_ospeedr[p];
    case 0x0C: return c->f.gpio_pupdr[p];
    case 0x10: return levels(c, p);
    case 0x14: return c->f.gpio_odr[p];
    case 0x18: return 0;
    case 0x20: return c->f.gpio_afrl[p];
    case 0x24: return c->f.gpio_afrh[p];
    case 0x2C: return c->f.gpio_current[p];
    case 0x30: return c->f.gpio_cfgmsk[p];
    default: report(c, R_UNKNOWN_READ, p, offset, 0, ""); return 0;
    }
}

static void gpio_write(Core *c, uint32_t p, uint32_t offset, uint32_t v) {
    uint32_t mask = ~c->f.gpio_cfgmsk[p] & 0xFFFF, wide;
#define MASKED(name, bits) (wide = (bits), c->f.name[p] = (c->f.name[p] & ~wide) | (v & wide))
    switch (offset) {
    case 0x00: MASKED(gpio_moder, spread2(mask)); modes_changed(c, p); break;
    case 0x04: MASKED(gpio_otyper, mask); break;
    case 0x08: c->f.gpio_ospeedr[p] = v; break;
    case 0x0C: MASKED(gpio_pupdr, spread2(mask)); modes_changed(c, p); break;
    case 0x14: c->f.gpio_odr[p] = v & 0xFFFF; pins_changed(c, p); break;
    case 0x18: c->f.gpio_odr[p] = (c->f.gpio_odr[p] & ~(v >> 16)) | (v & 0xFFFF); pins_changed(c, p); break;
    case 0x20: MASKED(gpio_afrl, spread4(mask & 0xFF)); break;
    case 0x24: MASKED(gpio_afrh, spread4(mask >> 8)); break;
    case 0x2C: c->f.gpio_current[p] = v; break;
    case 0x30: c->f.gpio_cfgmsk[p] = v & 0xFFFF; break;
    default: report(c, R_UNKNOWN_WRITE, p, offset, v, "");
    }
}

/* ---- pin interrupts ---------------------------------------------------------------------------------------------- */
static void exti_lines(Core *c) {
    uint32_t on = F(exti_pr) & F(exti_imr);
    for (uint32_t n = 0; n < 5; n++) line(c, 6 + n, on >> n & 1);
    line(c, 16, on & 0x03E0);
    line(c, 33, on & 0xFC00);
}

/* A line fires on the edge it is armed for, on the port that AFIO picks. Called whenever a pin or a register changes. */
void exti_look(Core *c) {
    uint32_t armed = (F(exti_rtsr) | F(exti_ftsr)) & 0xFFFF;
    if (!armed && !c->exti_last) return;
    c->exti_last &= armed;
    uint32_t seen = 0, level[4];
    for (uint32_t rest = armed; rest; rest &= rest - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(rest), bit = 1u << n, port = c->f.exticr[n >> 2] >> 4 * (n & 3) & 15;
        if (port > 3) continue;
        if (!(seen >> port & 1)) { level[port] = levels(c, port); seen |= 1u << port; }
        bool now = level[port] >> n & 1, was = c->exti_level >> n & 1;
        if (c->exti_last & bit && c->exti_port[n] == port && was != now && (now ? F(exti_rtsr) : F(exti_ftsr)) & bit)
            F(exti_pr) |= bit;
        c->exti_last |= bit;
        c->exti_port[n] = (uint8_t)port;
        c->exti_level = now ? c->exti_level | bit : c->exti_level & ~bit;
    }
    exti_lines(c);
}

static uint32_t exti_read(Core *c, uint32_t offset) {
    switch (offset) {
    case 0x00: return F(exti_imr);
    case 0x04: return F(exti_emr);
    case 0x08: return F(exti_rtsr);
    case 0x0C: return F(exti_ftsr);
    case 0x14: return F(exti_pr);
    default: report(c, R_UNKNOWN_READ, EXTI, offset, 0, ""); return 0;
    }
}

static void exti_write(Core *c, uint32_t offset, uint32_t v) {
    if (F(tracing)) report(c, R_TRACE, EXTI, offset, v, "");
    switch (offset) {
    case 0x00: F(exti_imr) = v; break;
    case 0x04: F(exti_emr) = v; break;
    case 0x08: F(exti_rtsr) = v; break;
    case 0x0C: F(exti_ftsr) = v; break;
    case 0x14: F(exti_pr) &= ~v; exti_lines(c); break;
    default: report(c, R_UNKNOWN_WRITE, EXTI, offset, v, "");
    }
    exti_look(c);
}

/* ---- timers ---------------------------------------------------------------------------------------------------------- */
/* Counting up, with update and compare interrupts. New PSC, ARR and CCR values apply at once. No pin output. */
static void timer_lines(Core *c, uint32_t t) {
    static const uint8_t update[4] = {18, 21, 22, 23}, compare[4] = {20, 21, 22, 23};
    uint32_t on = c->tim[t].flags & c->tim[t].r[T_DIER];
    if (update[t] == compare[t]) {
        line(c, update[t], on & 0x1F);
    } else {
        line(c, update[t], on & 1);
        line(c, compare[t], on & 0x1E);
    }
}

static double timer_tick(const Core *c, const Timer *t) { return (double)(t->r[T_PSC] + 1) * 1e9 / F(apb1); }

/* Put the next round's events in the queue, only those with their interrupt switched on. */
static void timer_plan(Core *c, uint32_t n) {
    Timer *t = &c->tim[n];
    uint32_t dier = t->r[T_DIER];
    if (!(t->r[T_CR1] & 1) || !(dier & 0x1F || t->r[T_CR1] & 8)) return;
    double tick = timer_tick(c, t), top = (double)t->r[T_ARR] + 1;
    for (uint32_t i = 1; i < 5; i++)
        if (dier >> i & 1 && t->r[T_CCR1 + i - 1] < top)
            push_event(c, t->start + t->r[T_CCR1 + i - 1] * tick, E_TIMER_FLAG, n | i << 8, t->gen);
    push_event(c, t->start + top * tick, E_TIMER_WRAP, n, t->gen);
}

void timer_event(Core *c, const Event *e) {
    uint32_t n = e->a & 0xFF;
    Timer *t = &c->tim[n];
    if (e->gen != t->gen) return;
    if (e->kind == E_TIMER_FLAG) {
        t->flags |= 1u << (e->a >> 8);
    } else {
        t->flags |= 1;
        t->start = e->ns;
        if (t->r[T_CR1] & 8) t->r[T_CR1] &= ~1u;
        timer_plan(c, n);
    }
    timer_lines(c, n);
}

static void timer_restart(Core *c, uint32_t n) {
    c->tim[n].gen++;
    c->tim[n].start = F(ns);
    timer_plan(c, n);
}

static uint32_t timer_read(Core *c, uint32_t n, uint32_t offset) {
    Timer *t = &c->tim[n];
    if (offset >= 4 * T_REGS) { report(c, R_UNKNOWN_READ, TIM1 + n, offset, 0, ""); return 0; }
    if (offset == 4 * T_SR) return t->flags;
    if (offset == 4 * T_CNT && t->r[T_CR1] & 1)
        return (uint32_t)((uint64_t)((F(ns) - t->start) / timer_tick(c, t)) % ((uint64_t)t->r[T_ARR] + 1));
    return t->r[offset >> 2];
}

static void timer_write(Core *c, uint32_t n, uint32_t offset, uint32_t v) {
    Timer *t = &c->tim[n];
    if (offset >= 4 * T_REGS) { report(c, R_UNKNOWN_WRITE, TIM1 + n, offset, v, ""); return; }
    uint32_t i = offset >> 2, was = t->r[i];
    switch (i) {
    case T_CR1:
        t->r[i] = v;
        if ((v ^ was) & 1) timer_restart(c, n);
        break;
    case T_DIER:
        t->r[i] = v;
        if (v != was) {
            double period = ((double)t->r[T_ARR] + 1) * timer_tick(c, t);
            t->gen++;
            t->start += (double)(uint64_t)((F(ns) - t->start) / period) * period;
            timer_plan(c, n);
        }
        timer_lines(c, n);
        break;
    case T_EGR:
        if (v & 1) {
            if (!(t->r[T_CR1] & 4)) t->flags |= 1;      /* URS: no flag for a software update */
            timer_restart(c, n);
            timer_lines(c, n);
        }
        break;
    case T_SR:
        t->flags &= v;
        timer_lines(c, n);
        break;
    default: t->r[i] = v;
    }
}

/* ---- settings flash ------------------------------------------------------------------------------------------------------ */
enum { EE_OK, EE_FF, EE_00, EE_NOISE };                 /* ok, or what the chip reads when the flash doesn't work */

static uint32_t flash_address(const Core *c) {
    uint32_t at = 0;
    for (uint32_t i = 1; i < 4 && i < c->ee_n; i++) at = at << 8 | c->ee_frame[i];
    return at % EEPROM_SIZE;
}

static void flash_finish(Core *c) {
    uint32_t op = c->ee_frame[0], at = flash_address(c);
    if (F(ee_tell)) report(c, R_FLASH, c->ee_n, 0, 0, (const char *)c->ee_frame);
    if (op == 5 || op == 3) return;
    if (F(ns) < F(ee_busy_until)) {
        report(c, R_WARNING, 0, 0, 0, "SPI flash command while it is busy, ignored");
    } else if (op == 4 || op == 6) {
        F(ee_unlocked) = op == 6;
    } else if (F(ee_unlocked)) {
        if (op == 2) {
            for (uint32_t i = 4; i < c->ee_n; i++) c->ee_data[(at & ~0xFFu) | ((at + i - 4) & 0xFF)] &= c->ee_frame[i];
            F(ee_programs)++;
            F(ee_busy_until) = F(ns) + 0.7e6;           /* typical times for such chips */
        } else if (op == 0x20 || op == 0x52 || op == 0xD8) {
            uint32_t size = op == 0x20 ? 0x1000 : op == 0x52 ? 0x8000 : 0x10000;
            memset(c->ee_data + (at & ~(size - 1)), 0xFF, size);
            F(ee_erases)++;
            F(ee_busy_until) = F(ns) + (op == 0x20 ? 45e6 : op == 0x52 ? 120e6 : 150e6);
        }
        F(ee_unlocked) = 0;
    }
}

static void flash_select(Core *c, bool on) {
    if (on == (bool)F(ee_selected)) return;
    if (on) c->ee_n = 0;
    else if (F(ee_mode) == EE_OK && c->ee_n) flash_finish(c);
    F(ee_selected) = on;
}

static uint8_t flash_exchange(Core *c, uint8_t byte) {
    if (F(ee_mode) != EE_OK) return F(ee_mode) == EE_00 ? 0 : F(ee_mode) == EE_NOISE ? (uint8_t)c->python.noise() : 0xFF;
    if (!F(ee_selected)) return 0xFF;
    if (c->ee_n == c->ee_room) {
        c->ee_room = c->ee_room ? 2 * c->ee_room : 8192;
        c->ee_frame = realloc(c->ee_frame, c->ee_room);
        if (!c->ee_frame) abort();
    }
    c->ee_frame[c->ee_n++] = byte;
    uint32_t n = c->ee_n, op = c->ee_frame[0];
    if (op == 5 && n > 1) return (uint8_t)((F(ns) < F(ee_busy_until)) | F(ee_unlocked) << 1);
    if (F(ns) < F(ee_busy_until)) return 0xFF;
    if (op == 3 && n > 4) return c->ee_data[(flash_address(c) + n - 5) % EEPROM_SIZE];
    if (n == 1 && !(op >= 2 && op <= 6) && op != 0x20 && op != 0x52 && op != 0xD8) {
        char text[40];
        snprintf(text, sizeof text, "SPI flash command %02x", op);
        report(c, R_UNKNOWN, 0, 0, 0, text);
    }
    return 0xFF;
}

/* ---- SPI ------------------------------------------------------------------------------------------------------------------- */
/* Master with interrupts. A byte is exchanged the moment it is written: no bus time. */
static uint32_t spi_status(const Spi *s) { return (uint32_t)(s->nwaiting <= s->txftlr) | (uint32_t)(s->nrx > s->rxftlr) << 4; }
static void spi_line(Core *c) { line(c, 26, c->spi.spienr & 1 && spi_status(&c->spi) & c->spi.ier); }

static void spi_exchange(Core *c) {
    Spi *s = &c->spi;
    if (!(s->spienr & 1) || !s->ser || !s->nwaiting) return;
    bool wired = function_of(c, c->spi_pins[0]) == 5 && function_of(c, c->spi_pins[1]) == 5 && function_of(c, c->spi_pins[2]) == 5;
    for (uint32_t i = 0; i < s->nwaiting; i++) {
        if (!wired) report(c, R_WARNING, 0, 0, 0, "QSPI: byte sent while its pins aren't connected to it");
        if (s->nrx >= SPI_DEPTH) {
            report(c, R_WARNING, 0, 0, 0, "QSPI: receive buffer overrun, byte lost");
            continue;
        }
        s->rx[s->nrx++] = wired ? flash_exchange(c, s->waiting[i]) : 0xFF;
    }
    s->nwaiting = 0;
}

static uint32_t spi_read(Core *c, uint32_t offset) {
    Spi *s = &c->spi;
    switch (offset) {
    case 0x00: return s->cr0;
    case 0x08: return s->spienr;
    case 0x10: return s->ser;
    case 0x14: return s->baudr;
    case 0x18: return s->txftlr;
    case 0x1C: return s->rxftlr;
    case 0x20: return s->nwaiting;
    case 0x24: return s->nrx;
    case 0x28: return 2u | (uint32_t)!s->nwaiting << 2 | (uint32_t)(s->nrx != 0) << 3;
    case 0x2C: return s->ier;
    case 0x30: return spi_status(s) & s->ier;
    case 0x48: return 0;
    case 0x60: {
        uint32_t v = s->nrx ? s->rx[0] : 0;
        if (s->nrx) memmove(s->rx, s->rx + 1, --s->nrx);
        spi_line(c);
        return v;
    }
    default: report(c, R_UNKNOWN_READ, QSPI, offset, 0, ""); return 0;
    }
}

static void spi_write(Core *c, uint32_t offset, uint32_t v) {
    Spi *s = &c->spi;
    switch (offset) {
    case 0x00: s->cr0 = v; return;
    case 0x14: s->baudr = v; return;
    case 0x08:
        s->spienr = v;
        if (!(v & 1)) s->nrx = s->nwaiting = 0;
        spi_exchange(c);
        break;
    case 0x10: s->ser = v; spi_exchange(c); break;
    case 0x18: if (v < SPI_DEPTH) s->txftlr = v; break;
    case 0x1C: if (v < SPI_DEPTH) s->rxftlr = v; break;
    case 0x2C: s->ier = v; break;
    case 0x60:
        if (s->nwaiting == sizeof s->waiting) report(c, R_WARNING, 0, 0, 0, "QSPI: send buffer full, byte lost");
        else s->waiting[s->nwaiting++] = (uint8_t)v;
        spi_exchange(c);
        break;
    default: report(c, R_UNKNOWN_WRITE, QSPI, offset, v, ""); return;
    }
    spi_line(c);
}

/* ---- all of them ---------------------------------------------------------------------------------------------------------------- */
uint32_t block_read(Core *c, uint32_t b, uint32_t offset, uint32_t size) {
    (void)size;
    clock_check(c, b, false);
    if (offset & 3) { report(c, R_UNKNOWN_READ, b, offset, 0, ""); return 0; }
    if (b <= GPIOD) return gpio_read(c, b, offset);
    if (b == EXTI) return exti_read(c, offset);
    if (b == QSPI) return spi_read(c, offset);
    if (b >= TIM1) return timer_read(c, b - TIM1, offset);
    if (offset >= 8 && offset < 24) return c->f.exticr[(offset - 8) >> 2];
    report(c, R_UNKNOWN_READ, b, offset, 0, "");
    return 0;
}

void block_write(Core *c, uint32_t b, uint32_t offset, uint32_t size, uint32_t v) {
    (void)size;
    clock_check(c, b, true);
    if (offset & 3) { report(c, R_UNKNOWN_WRITE, b, offset, v, ""); return; }
    if (b <= GPIOD) { gpio_write(c, b, offset, v); return; }
    if (b == EXTI) { exti_write(c, offset, v); return; }
    if (b == QSPI) { spi_write(c, offset, v); return; }
    if (b >= TIM1) { timer_write(c, b - TIM1, offset, v); return; }
    if (F(tracing)) report(c, R_TRACE, AFIO, offset, v, "");
    if (offset >= 8 && offset < 24) c->f.exticr[(offset - 8) >> 2] = v;
    else report(c, R_UNKNOWN_WRITE, b, offset, v, "");
}

void block_reset(Core *c, uint32_t b) {
    if (b <= GPIOD) {
        c->f.gpio_moder[b] = c->f.gpio_otyper[b] = c->f.gpio_ospeedr[b] = c->f.gpio_pupdr[b] = c->f.gpio_odr[b] = 0;
        c->f.gpio_afrl[b] = c->f.gpio_afrh[b] = c->f.gpio_cfgmsk[b] = c->f.gpio_current[b] = 0;
        modes_changed(c, b);
    } else if (b == EXTI) {
        F(exti_imr) = F(exti_emr) = F(exti_rtsr) = F(exti_ftsr) = F(exti_pr) = 0;
        c->exti_last = 0;
        exti_lines(c);
    } else if (b == AFIO) {
        memset(c->f.exticr, 0, sizeof c->f.exticr);
    } else if (b == QSPI) {
        memset(&c->spi, 0, sizeof c->spi);
        line(c, 26, false);
    } else {
        Timer *t = &c->tim[b - TIM1];
        memset(t->r, 0, sizeof t->r);
        t->gen++;
        t->flags = 0;
        t->start = F(ns);
        timer_lines(c, b - TIM1);
    }
}

/* What a register holds, without the effects of reading it. */
__attribute__((visibility("default"))) uint32_t core_block_peek(Core *c, uint32_t b, uint32_t offset) {
    if (b >= TIM1 && b <= TIM4) return offset < 4 * T_REGS ? c->tim[b - TIM1].r[offset >> 2] : 0;
    if (b <= GPIOD && offset == 0x10) return levels(c, b);
    if (b == QSPI && offset == 0x60) return 0;
    bool known = b <= GPIOD ? offset <= 0x30 && offset != 0x1C && offset != 0x28 : b == EXTI ? offset <= 0x14 && offset != 0x10
                 : b == AFIO ? offset >= 8 && offset < 24 : offset <= 0x30 && offset != 4 && offset != 12;
    if (!known) return 0;
    return b <= GPIOD ? gpio_read(c, b, offset) : b == EXTI ? exti_read(c, offset) : b == AFIO ? c->f.exticr[(offset - 8) >> 2]
                                                                                              : spi_read(c, offset);
}
