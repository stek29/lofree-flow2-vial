// SPDX-License-Identifier: GPL-2.0-or-later
/* Memory map, interrupts, exceptions, SysTick, time, and the loop that runs the chip. The rules are the ones of the
   ARMv7-M manual; machine.py is the Python side. */
#include "core.h"

#define API __attribute__((visibility("default")))

void report(Core *c, uint32_t kind, uint32_t a, uint32_t b, uint32_t v, const char *text) {
    c->python.report(kind, a, b, v, text);
}

/* ---- events ------------------------------------------------------------------------------------------------- */
static bool earlier(const Event *a, const Event *b) { return a->ns < b->ns || (a->ns == b->ns && a->seq < b->seq); }

void push_event(Core *c, double ns, uint32_t kind, uint32_t a, uint32_t gen) {
    if (c->nevents == c->room) {
        c->room = c->room ? 2 * c->room : 64;
        c->events = realloc(c->events, c->room * sizeof *c->events);
        if (!c->events) abort();
    }
    Event e = {ns, ++c->seq, kind, a, gen};
    uint32_t i = c->nevents++;
    for (; i && earlier(&e, &c->events[(i - 1) / 2]); i = (i - 1) / 2) c->events[i] = c->events[(i - 1) / 2];
    c->events[i] = e;
    c->recheck = true;
}

static Event pop_event(Core *c) {
    Event top = c->events[0], last = c->events[--c->nevents];
    uint32_t i = 0;
    for (;;) {
        uint32_t child = 2 * i + 1;
        if (child >= c->nevents) break;
        if (child + 1 < c->nevents && earlier(&c->events[child + 1], &c->events[child])) child++;
        if (!earlier(&c->events[child], &last)) break;
        c->events[i] = c->events[child];
        i = child;
    }
    c->events[i] = last;
    return top;
}

/* ---- SysTick and cycle counter --------------------------------------------------------------------------------- */
static void systick_next(Core *c, double last) {
    if (!(F(st_ctrl) & 4)) report(c, R_WARNING, 0, 0, 0, "SysTick clocked from its other source: taken as core clock");
    F(st_start) = last;                                 /* start of the period under way */
    push_event(c, last + (double)(F(st_load) + 1) * 1e9 / F(freq), E_SYSTICK, 0, F(st_gen));
}

static void systick_start(Core *c) {
    F(st_gen)++;
    F(st_start) = F(ns);
    if (F(st_ctrl) & 1 && F(st_load)) {
        report(c, R_TICK_START, 0, 0, 0, "");
        systick_next(c, F(ns));
    }
}

static uint32_t cyccnt(const Core *c) {
    return c->cyccnt_on ? c->cyccnt_value + (uint32_t)(uint64_t)((F(ns) - c->cyccnt_ns) * F(freq) / 1e9) : 0;
}

/* The core clock changes: the cycle counter goes on from where it is. */
API void core_set_freq(Core *c, uint32_t freq) {
    c->cyccnt_value = cyccnt(c);
    c->cyccnt_ns = F(ns);
    F(freq) = freq;
    c->recheck = true;
}

/* ---- system control space ------------------------------------------------------------------------------------------ */
/* remembered, with no effect: DWT_CTRL, SCR (its bit 2 is looked at, at WFI), CCR, SHCSR, fault status and address, DEMCR */
static const uint32_t STORED[9] = {0xE0001000, 0xE000ED10, 0xE000ED14, 0xE000ED24, 0xE000ED28, 0xE000ED2C, 0xE000ED34,
                                   0xE000ED38, 0xE000EDFC};
enum { S_SCR = 1, S_CCR = 2 };

static int stored(uint32_t a) {
    for (int i = 0; i < 9; i++)
        if (STORED[i] == a) return i;
    return -1;
}

Bits ready(const Core *c) { return (c->pending | c->lines) & (c->enabled | 0xFFFF); }

static uint32_t top_active(const Core *c) { return F(nactive) ? c->f.active[F(nactive) - 1] : 0; }

API uint32_t core_scs_read(Core *c, uint32_t a, uint32_t size) {
    if (a == 0xE0001004 && c->cyccnt_on) return cyccnt(c);
    if (a == 0xE000E010) {
        uint32_t v = F(st_ctrl) | F(st_flag) << 16;
        F(st_flag) = 0;
        return v;
    }
    if (a == 0xE000E014) return F(st_load);
    if (a == 0xE000E018) {
        uint64_t period = (uint64_t)F(st_load) + 1, done = (uint64_t)((F(ns) - F(st_start)) * F(freq) / 1e9);
        return F(st_ctrl) & 1 ? (uint32_t)((period - done % period) % period) : 0;
    }
    if (a >= 0xE000E100 && a < 0xE000E300) {
        uint32_t shift = 16 + 8 * (a & 0x7F);
        Bits bits = a < 0xE000E200 ? c->enabled : c->pending;
        return shift < 128 ? (uint32_t)(bits >> shift) : 0;
    }
    if ((a >= 0xE000E400 && a < 0xE000E4F0) || (a >= 0xE000ED18 && a < 0xE000ED24)) {
        uint32_t first = a < 0xE000ED00 ? a - 0xE000E400 + 16 : a - 0xE000ED18 + 4, v = 0;
        for (uint32_t i = 0; i < size && first + i < 256; i++) v |= (uint32_t)c->f.prio[first + i] << 8 * i;
        return v;
    }
    if (a == 0xE000ED00) return 0x412FC231;             /* Cortex-M3 r2p1. The chip's revision isn't known */
    if (a == 0xE000ED04)                                /* bit 11, RETTOBASE: ChibiOS switches threads only then */
        return top_active(c) | (uint32_t)(F(nactive) < 2) << 11 | (uint32_t)(ready(c) != 0) << 22
               | (uint32_t)(c->pending >> SYSTICK & 1) << 26 | (uint32_t)(c->pending >> PENDSV & 1) << 28;
    if (a == 0xE000ED08) return F(vtor);
    if (a == 0xE000ED0C) return 0xFA050000 | F(prigroup) << 8;
    int i = stored(a);
    if (i >= 0) return c->f.scs[i];
    report(c, R_UNKNOWN_READ, SCS, a, 0, "");
    return 0;
}

API void core_scs_write(Core *c, uint32_t a, uint32_t size, uint32_t value) {
    if (F(tracing) && !(a >= 0xE000E400 && a < 0xE000E4F0)) report(c, R_TRACE, SCS, a, value, "");
    if (a == 0xE0001004) {
        c->cyccnt_on = true;
        c->cyccnt_value = value;
        c->cyccnt_ns = F(ns);
        return;
    }
    c->recheck = true;
    if (a == 0xE000E010) {
        bool on = value & 1 && !(F(st_ctrl) & 1);
        F(st_ctrl) = value & 7;
        if (on || !(value & 1)) systick_start(c);
    } else if (a == 0xE000E014) {
        F(st_load) = value & 0xFFFFFF;
    } else if (a == 0xE000E018) {
        systick_start(c);
    } else if (a >= 0xE000E100 && a < 0xE000E300) {
        uint32_t shift = 16 + 8 * (a & 0x7F);
        Bits bits = shift < 128 ? (Bits)value << shift : 0;
        if (a < 0xE000E180) c->enabled |= bits;
        else if (a < 0xE000E200) c->enabled &= ~bits;
        else if (a < 0xE000E280) c->pending |= bits;
        else c->pending &= ~bits;
    } else if ((a >= 0xE000E400 && a < 0xE000E4F0) || (a >= 0xE000ED18 && a < 0xE000ED24)) {
        uint32_t first = a < 0xE000ED00 ? a - 0xE000E400 + 16 : a - 0xE000ED18 + 4;
        for (uint32_t i = 0; i < size && first + i < 256; i++) c->f.prio[first + i] = value >> 8 * i & 0xF0;   /* 4 bits */
    } else if (a == 0xE000ED04) {
        if (value >> 28 & 1) c->pending |= (Bits)1 << PENDSV;
        if (value >> 27 & 1) c->pending &= ~((Bits)1 << PENDSV);
        if (value >> 26 & 1) c->pending |= (Bits)1 << SYSTICK;
        if (value >> 25 & 1) c->pending &= ~((Bits)1 << SYSTICK);
        if (value >> 31 & 1) c->pending |= (Bits)1 << NMI;
    } else if (a == 0xE000ED08) {
        F(vtor) = value & 0x3FFFFF80;
    } else if (a == 0xE000ED0C) {
        if (value >> 16 != 0x5FA) {
            report(c, R_WARNING, 0, 0, 0, "write to AIRCR without its key, ignored");
            return;
        }
        F(prigroup) = value >> 8 & 7;
        if (value & 5) report(c, R_RESET, 0, 0, 0, "software");
    } else {
        int i = stored(a);
        if (i < 0) {
            report(c, R_UNKNOWN_WRITE, SCS, a, value, "");
            return;
        }
        if (!i && value & 1 && !c->cyccnt_on) {
            c->cyccnt_on = true;
            c->cyccnt_value = 0;
            c->cyccnt_ns = F(ns);
        }
        c->f.scs[i] = value;
    }
}

/* ---- memory map ------------------------------------------------------------------------------------------------------ */
static int block_at(uint32_t a) {
    switch (a >> 10) {
    case 0x40000000 >> 10: return GPIOA;
    case 0x40000400 >> 10: return GPIOB;
    case 0x40000800 >> 10: return GPIOC;
    case 0x40000C00 >> 10: return GPIOD;
    case 0x40001400 >> 10: return AFIO;
    case 0x40001800 >> 10: return EXTI;
    case 0x40001C00 >> 10: return TIM1;
    case 0x40002000 >> 10: return TIM2;
    case 0x40002400 >> 10: return TIM3;
    case 0x40002800 >> 10: return TIM4;
    case 0x40003000 >> 10: return QSPI;
    default: return a >= 0xE0000000 && a < 0xE0042000 ? SCS : -1;
    }
}

/* Anything that isn't RAM. F(ns) is up to date here. */
bool slow_read(Core *c, uint32_t a, uint32_t size, uint32_t *value) {
    uint32_t o = a & ~FLASH;
    *value = 0;
    if (o <= FLASH_SIZE - size) {
        memcpy(value, c->flash + o, size);
        return true;
    }
    if (a - 0x40000000 < 0x20000 || a - 0xE0000000 < 0x43000) {
        int block = block_at(a);
        if (block < 0) {
            *value = c->python.read(a, size);
            c->recheck = true;                          /* it may have changed anything */
        } else {
            F(touched) |= 1u << block;
            *value = block == SCS ? core_scs_read(c, a, size) : block_read(c, (uint32_t)block, a & 0x3FF, size);
        }
        return true;
    }
    if (a - ROM <= ROM_SIZE - size) {
        report(c, R_INFO_READ, a, 0, 0, "");
        memcpy(value, c->rom + (a - ROM), size);
        return true;
    }
    c->fault_text = "Invalid memory read (UC_ERR_READ_UNMAPPED)";
    return false;
}

bool slow_write(Core *c, uint32_t a, uint32_t size, uint32_t value) {
    if (a - 0x40000000 < 0x20000 || a - 0xE0000000 < 0x43000) {
        int block = block_at(a);
        if (size < 4) value &= (1u << 8 * size) - 1;
        if (block >= 0) F(touched) |= 1u << block;
        if (block < 0 || F(python_writes) >> block & 1) {
            c->python.write(a, size, value);
            c->recheck = true;
        } else if (block == SCS) {
            core_scs_write(c, a, size, value);
        } else {
            block_write(c, (uint32_t)block, a & 0x3FF, size, value);
        }
        return true;
    }
    c->fault_text = (a & ~FLASH) < FLASH_SIZE || a - ROM < ROM_SIZE ? "Write to write-protected memory (UC_ERR_WRITE_PROT)"
                                                                    : "Invalid memory write (UC_ERR_WRITE_UNMAPPED)";
    return false;
}

/* ---- exceptions --------------------------------------------------------------------------------------------------------- */
static int group(const Core *c, uint32_t prio) { return (int)(prio >> (F(prigroup) + 1)); }

static int priority(const Core *c, uint32_t number) {
    return number == NMI ? -2 : number == HARDFAULT ? -1 : group(c, c->f.prio[number]);
}

static int running_priority(const Core *c) {
    int level = 256;
    for (uint32_t i = 0; i < F(nactive); i++) {
        int p = priority(c, c->f.active[i]);
        if (p < level) level = p;
    }
    if (c->basepri && group(c, c->basepri) < level) level = group(c, c->basepri);
    if (c->primask && level > 0) level = 0;
    if (c->faultmask && level > -1) level = -1;
    return level;
}

/* The exception that would be taken now, or 0. */
static uint32_t pick(const Core *c) {
    Bits waiting = ready(c);
    if (!waiting) return 0;
    for (uint32_t i = 0; i < F(nactive); i++) waiting &= ~((Bits)1 << c->f.active[i]);
    uint32_t best = 0;
    int best_key = 1 << 30;
    while (waiting) {
        uint64_t low = (uint64_t)waiting;
        uint32_t n = low ? (uint32_t)__builtin_ctzll(low) : 64 + (uint32_t)__builtin_ctzll((uint64_t)(waiting >> 64));
        waiting &= waiting - 1;
        int key = n == NMI ? -2 : n == HARDFAULT ? -1 : c->f.prio[n];
        if (key < best_key) { best_key = key; best = n; }
    }
    return best && priority(c, best) < running_priority(c) ? best : 0;
}

static void end(Core *c, const char *text) {
    F(ended) = 1;
    report(c, R_END, 0, 0, 0, text);
}

static void enter(Core *c, uint32_t number) {
    uint32_t *r = c->r;
    char text[120];
    if (F(log_entries)) {
        if (c->nentries == c->entries_room) {
            c->entries_room = c->entries_room ? 2 * c->entries_room : 1024;
            c->entries = realloc(c->entries, c->entries_room * sizeof *c->entries);
            if (!c->entries) abort();
        }
        c->entries[c->nentries].ns = F(ns);
        c->entries[c->nentries++].number = number;
    }
    c->pending &= ~((Bits)1 << number);
    if (number == SYSTICK) { F(ticks)++; F(ticks_total)++; }
    uint32_t code = F(nactive) ? 0xFFFFFFF1 : c->control & 2 ? 0xFFFFFFFD : 0xFFFFFFF9;
    uint32_t frame = r[13] - 32, pad = frame >> 2 & 1 && c->f.scs[S_CCR] & 0x200;
    frame -= 4 * pad;
    if (frame - RAM > RAM_SIZE - 32 || F(nactive) == 64) {
        snprintf(text, sizeof text, "lockup: no room to save registers at %08x for exception %u", frame, number);
        end(c, text);
        return;
    }
    uint32_t saved[8] = {r[0], r[1], r[2], r[3], r[12], r[14], F(pc), (xpsr_get(c) & ~0x200u) | pad << 9};
    memcpy(c->ram + (frame - RAM), saved, 32);
    r[13] = frame;
    sp_out(c);
    c->f.active[F(nactive)++] = number;
    sp_in(c);
    r[14] = code;
    c->ipsr = number;
    c->it = 0;
    c->exclusive = 0;
    uint32_t vector = 0, at = F(vtor) + 4 * number;
    if ((at & ~FLASH) <= FLASH_SIZE - 4) memcpy(&vector, c->flash + (at & ~FLASH), 4);
    else if (at - RAM <= RAM_SIZE - 4) memcpy(&vector, c->ram + (at - RAM), 4);
    F(pc) = vector & ~1u;
}

static void fault(Core *c, const char *text, uint32_t pc) {
    report(c, R_FAULT, pc, 0, 0, text);
    for (uint32_t i = 0; i < F(nactive); i++)
        if (c->f.active[i] == NMI || c->f.active[i] == HARDFAULT) {
            end(c, "lockup: a fault inside the fault handler");
            return;
        }
    enter(c, HARDFAULT);
}

/* Exception return: the firmware branched to EXC_RETURN. */
static void leave(Core *c, uint32_t code) {
    char text[100];
    uint32_t number = c->f.active[F(nactive) - 1], *r = c->r, saved[8], kind = code & 15;
    sp_out(c);
    F(nactive)--;
    c->next_look = 0;
    if ((kind != 1 && kind != 9 && kind != 13) || (kind == 1) != (F(nactive) != 0)) {
        snprintf(text, sizeof text, "bad exception return %08x from exception %u", code, number);
        fault(c, text, code);
        return;
    }
    if (number != HARDFAULT) c->faultmask = 0;
    uint32_t *sp = kind == 13 ? &c->psp : &c->msp, frame = *sp;
    if (frame - RAM > RAM_SIZE - 32) {
        snprintf(text, sizeof text, "exception return with the stack at %08x", frame);
        fault(c, text, code);
        return;
    }
    memcpy(saved, c->ram + (frame - RAM), 32);
    *sp = frame + 32 + (saved[7] & 0x200 ? 4 : 0);
    if (!F(nactive)) c->control = (c->control & ~2u) | (kind == 13 ? 2 : 0);
    sp_in(c);
    r[0] = saved[0]; r[1] = saved[1]; r[2] = saved[2]; r[3] = saved[3]; r[12] = saved[4]; r[14] = saved[5];
    F(pc) = saved[6] & ~1u;
    xpsr_flags_set(c, saved[7]);
    c->ipsr = saved[7] & 0x1FF;
    c->it = (saved[7] >> 25 & 3) | (saved[7] >> 8 & 0xFC);
    c->exclusive = 0;
}

void line(Core *c, uint32_t irq, bool level) {
    Bits bit = (Bits)1 << (irq + 16);
    if (level) {
        if (!(c->lines & bit)) c->recheck = true;
        c->lines |= bit;
    } else {
        c->lines &= ~bit;
    }
}

/* ---- running -------------------------------------------------------------------------------------------------------------- */
static void wfi(Core *c) {
    if (c->f.scs[S_SCR] & 4) {
        if (F(tracing)) report(c, R_TRACE, SCS, 0, 0, "WFI");
        if (ready(c)) F(through)++;
        else F(stopped) = 1;
    } else if (!ready(c)) {
        if (!c->nevents) end(c, "asleep for ever: nothing can wake the chip");
        else if (c->events[0].ns > F(ns)) F(ns) = c->events[0].ns;      /* asleep: skip to the next event */
    }
}

/* Run until something needs Python. Interrupts are taken right before the instruction at which the chip would. */
API int core_run(Core *c) {
    if (c->hook_resume && F(pc) == c->hook_pc) goto run_one;    /* the instruction belongs to the hook that was called */
    c->hook_resume = false;
    for (;;) {
        int64_t budget;
        while (c->nevents && c->events[0].ns <= F(ns) && !F(reset_wanted) && !F(ended)) {
            Event e = pop_event(c);
            if (e.kind == E_PYTHON) { F(event) = e.a; return AT_EVENT; }
            if (e.kind == E_SYSTICK) {
                if (e.gen != F(st_gen)) continue;
                F(st_flag) = 1;
                if (F(st_ctrl) & 2) c->pending |= (Bits)1 << SYSTICK;
                systick_next(c, e.ns);
            } else {
                timer_event(c, &e);
            }
        }
        if (F(error)) return AT_ERROR;
        if (F(ended)) return AT_END;
        if (F(reset_wanted)) return AT_RESET;
        if (F(stopped)) return AT_STOP;
        if (F(ns) >= F(limit)) return AT_LIMIT;
        if (F(ticks_goal) && F(ticks_total) >= F(ticks_goal)) return AT_TICKS;
        if (F(poll_every) > 0 && F(ns) >= F(poll_at)) { F(poll_at) = F(ns) + F(poll_every); return AT_POLL; }

        bool held = false;
        if (F(held_slice) <= 1 || F(instructions) >= c->next_look) {
            uint32_t number = pick(c);
            if (number) {
                c->next_look = 0;
                enter(c, number);
                if (F(ended)) return AT_END;
            }
            held = F(held_slice) > 1 && ready(c);
            if (held) c->next_look = F(instructions) + F(held_slice);
        } else {
            held = true;
        }
        double until = F(limit);
        if (c->nevents && c->events[0].ns < until) until = c->events[0].ns;
        if (F(poll_every) > 0 && F(poll_at) < until) until = F(poll_at);
        double room = (until - F(ns)) * F(freq) / (CYCLES_PER_INSTRUCTION * 1e9);
        budget = room < 1e9 ? (int64_t)room + 1 : 1000000000;
        if (held && budget > (int64_t)(c->next_look - F(instructions))) budget = (int64_t)(c->next_look - F(instructions));
        if (0) {
        run_one:
            budget = 1;
        }
        switch (cpu_execute(c, budget)) {
        case POST_NONE: break;
        case POST_HOOK: c->hook_resume = true; return AT_HOOK;
        case POST_RETURN: leave(c, c->post_value); break;
        case POST_WFI: wfi(c); break;
        case POST_FAULT: fault(c, c->fault_text, c->fault_at); break;
        case POST_SVC:
            if (priority(c, SVC) < running_priority(c)) enter(c, SVC);
            else fault(c, "SVC while masked", F(pc));
            break;
        case POST_ROM: {
            char text[60];
            snprintf(text, sizeof text, "in the ROM bootloader at %08x", F(pc));
            end(c, text);
            break;
        }
        }
    }
}

/* ---- what Python calls ------------------------------------------------------------------------------------------------------- */
API void core_set_hook(Core *c, uint32_t address, bool on) {
    uint32_t i = (address & ~FLASH) >> 1;
    if (i >= FLASH_SIZE / 2) return;
    c->hooked[i] = on;
    c->insns[i].op = on;                                /* 1: OP_HOOK, 0: decode again */
}

static void forget(Core *c, uint32_t from, uint32_t to) {
    for (uint32_t i = from ? (from - 1) / 2 : 0; i <= to / 2 && i < FLASH_SIZE / 2; i++) c->insns[i].op = c->hooked[i];
}

static uint8_t *memory_at(Core *c, uint32_t a, uint32_t size) {
    if (size <= FLASH_SIZE && (a & ~FLASH) <= FLASH_SIZE - size) return c->flash + (a & ~FLASH);
    if (size <= RAM_SIZE && a - RAM <= RAM_SIZE - size) return c->ram + (a - RAM);
    if (size <= ROM_SIZE && a - ROM <= ROM_SIZE - size) return c->rom + (a - ROM);
    return NULL;
}

API bool core_mem_read(Core *c, uint32_t a, uint8_t *to, uint32_t size) {
    uint8_t *at = memory_at(c, a, size);
    if (at) memcpy(to, at, size);
    return at;
}

API bool core_mem_write(Core *c, uint32_t a, const uint8_t *from, uint32_t size) {
    uint8_t *at = memory_at(c, a, size);
    if (at) memcpy(at, from, size);
    if (at && (a & ~FLASH) < FLASH_SIZE) forget(c, a & ~FLASH, (a & ~FLASH) + size);
    return at;
}

API uint8_t *core_ram(Core *c) { return c->ram; }

/* 0 to 12 registers, 13 stack, 14 LR, 15 PC, 16 xPSR, 17 MSP, 18 PSP, 19 PRIMASK, 20 BASEPRI, 21 FAULTMASK, 22 CONTROL, 23 IPSR */
API uint32_t core_reg_read(Core *c, uint32_t n) {
    sp_out(c);
    switch (n) {
    case 15: return F(pc);
    case 16: return xpsr_get(c);
    case 17: return c->msp;
    case 18: return c->psp;
    case 19: return c->primask;
    case 20: return c->basepri;
    case 21: return c->faultmask;
    case 22: return c->control;
    case 23: return c->ipsr;
    default: return c->r[n & 15];
    }
}

API void core_reg_write(Core *c, uint32_t n, uint32_t v) {
    sp_out(c);
    switch (n) {
    case 15: F(pc) = v & ~1u; break;
    case 16: xpsr_flags_set(c, v); c->it = (v >> 25 & 3) | (v >> 8 & 0xFC); break;
    case 17: c->msp = v; break;
    case 18: c->psp = v; break;
    case 19: c->primask = v & 1; break;
    case 20: c->basepri = v & 0xF0; break;
    case 21: c->faultmask = v & 1; break;
    case 22: c->control = v & 3; break;
    case 23: c->ipsr = v & 0x1FF; break;
    default: c->r[n & 15] = v; if (n == 13) sp_out(c); break;
    }
    sp_in(c);
}

/* The processor's part of a reset. Registers and memory that a reset doesn't touch stay. */
API void core_reset(Core *c) {
    sp_out(c);
    F(vtor) = F(prigroup) = F(ticks) = F(nactive) = F(st_ctrl) = F(st_load) = F(st_flag) = F(touched) = F(reset_wanted) = 0;
    F(st_gen)++;
    F(st_start) = 0;
    memset(c->f.prio, 0, sizeof c->f.prio);
    memset(c->f.scs, 0, sizeof c->f.scs);
    c->f.scs[S_CCR] = 0x200;                            /* 8-byte stack alignment */
    c->enabled = c->pending = c->lines = 0;
    c->cyccnt_on = false;
    c->cyccnt_value = 0;
    c->nevents = 0;
    c->it = c->ipsr = c->control = c->primask = c->basepri = c->faultmask = c->exclusive = 0;
    c->next_look = 0;
    c->hook_resume = false;
    sp_in(c);
}

API void core_at(Core *c, double ns, uint32_t id) { push_event(c, ns, E_PYTHON, id, 0); }
API void core_line(Core *c, uint32_t irq, bool level) { line(c, irq, level); }
API void core_recheck(Core *c) { c->recheck = true; }
API bool core_is_ready(const Core *c) { return ready(c) != 0; }
API void core_pins(Core *c) { exti_look(c); }
API void core_modes_changed(Core *c, uint32_t port) { modes_changed(c, port); }
API uint32_t core_block_read(Core *c, uint32_t b, uint32_t offset, uint32_t size) { return block_read(c, b, offset, size); }
API void core_block_write(Core *c, uint32_t b, uint32_t o, uint32_t size, uint32_t v) { block_write(c, b, o, size, v); }
API void core_block_reset(Core *c, uint32_t b) { block_reset(c, b); }

/* which: 0 pending, 1 enabled, 2 lines */
static Bits *bits_of(Core *c, uint32_t which) { return which == 0 ? &c->pending : which == 1 ? &c->enabled : &c->lines; }
API uint64_t core_bits(Core *c, uint32_t which, uint32_t half) { return (uint64_t)(*bits_of(c, which) >> 64 * half); }
API void core_set_bits(Core *c, uint32_t which, uint64_t low, uint64_t high) {
    *bits_of(c, which) = (Bits)high << 64 | low;
    c->recheck = true;
}

API uint32_t core_entries(Core *c, uint32_t from, double *ns, uint32_t *number, uint32_t room) {
    uint32_t n = 0;
    for (; n < room && from + n < c->nentries; n++) {
        ns[n] = c->entries[from + n].ns;
        number[n] = c->entries[from + n].number;
    }
    return n;
}

API void core_wire(Core *c, const uint32_t *rows, uint32_t nrows, const uint32_t *cols, uint32_t ncols, uint32_t cs,
                   const uint32_t *spi_pins) {
    if (nrows > 8 || ncols > 32) abort();
    c->nrows = nrows;
    c->ncols = ncols;
    memcpy(c->rows, rows, nrows * sizeof *rows);
    memcpy(c->cols, cols, ncols * sizeof *cols);
    memcpy(c->spi_pins, spi_pins, sizeof c->spi_pins);
    c->cs = cs;
}

API void core_settings_flash(Core *c, uint8_t *data) { c->ee_data = data; }

/* For check_cpu.py: instructions and nothing else. */
API int core_step(Core *c, uint32_t n) { return cpu_execute(c, n); }
API const char *core_fault_text(const Core *c) { return c->fault_text; }

API Core *core_new(const Python *python) {
    Core *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->python = *python;
    F(freq) = F(apb1) = 8000000;
    F(held_slice) = 1;
    return c;
}

API void core_free(Core *c) {
    free(c->events);
    free(c->entries);
    free(c->ee_frame);
    free(c);
}

/* Where the plain fields are: "name type offset count" lines. */
API const char *core_layout(void) {
    static char text[8192];
    Core *c = NULL;
    size_t n = 0;
#define X(type, name, count) \
    n += (size_t)snprintf(text + n, sizeof text - n, "%s %s %zu %d\n", #name, #type, (size_t)&((Core *)0)->f.name, count);
    (void)c;
    FIELDS(X)
#undef X
    return text;
}
