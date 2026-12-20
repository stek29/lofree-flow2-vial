// SPDX-License-Identifier: GPL-2.0-or-later
/* The native half of the boot harness. What is here and why: ../README.md. */
#ifndef CORE_H
#define CORE_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLASH 0x08000000u
#define FLASH_SIZE 0x20000u             /* also seen at address 0 */
#define RAM 0x20000000u
#define RAM_SIZE 0x7000u
#define ROM 0x1FFFE000u
#define ROM_SIZE 0x2000u                /* the ROM bootloader, then 4 KiB of factory data */
#define ROM_CODE 0x1000u
#define CYCLES_PER_INSTRUCTION 1.5      /* assumption, not measured */
#define EEPROM_SIZE 0x80000u            /* the settings flash on SPI */

typedef unsigned __int128 Bits;         /* one bit for each exception number */
enum { NMI = 2, HARDFAULT = 3, SVC = 11, PENDSV = 14, SYSTICK = 15 };

/* Blocks handled here. The others are in chip.py and usb.py. machine.py has the same list. */
enum { GPIOA, GPIOB, GPIOC, GPIOD, AFIO, EXTI, TIM1, TIM2, TIM3, TIM4, QSPI, SCS, NBLOCKS };

/* Why core_run came back. machine.py has the same list. */
enum { AT_LIMIT, AT_EVENT, AT_HOOK, AT_RESET, AT_STOP, AT_END, AT_POLL, AT_TICKS, AT_ERROR };

/* What `report` tells. machine.py has the same list. */
enum { R_UNKNOWN_READ, R_UNKNOWN_WRITE, R_CLOCK_READ, R_CLOCK_WRITE, R_INFO_READ, R_WARNING, R_UNKNOWN, R_FAULT, R_END,
       R_RESET, R_TRACE, R_TICK_START, R_FLASH };

/* Plain fields that Python reads and writes in place: core_layout() tells it where they are. */
#define FIELDS(X) \
    X(double, ns, 1)                    /* chip time */ \
    X(double, limit, 1)                 /* core_run comes back at this time */ \
    X(double, poll_every, 1)            /* and this often (0: never), so that Python can look at something */ \
    X(double, poll_at, 1) \
    X(uint64_t, instructions, 1) \
    X(uint32_t, pc, 1) \
    X(uint32_t, freq, 1)                /* core clock, from the RCC model */ \
    X(uint32_t, apb1, 1)                /* clock of the timers */ \
    X(uint32_t, apb1enr, 1)             /* clock switches */ \
    X(uint32_t, vtor, 1) \
    X(uint32_t, prigroup, 1) \
    X(uint32_t, ticks, 1)               /* SysTick exceptions taken since the last reset */ \
    X(uint32_t, ticks_total, 1)         /* and since power-on */ \
    X(uint32_t, ticks_goal, 1)          /* core_run comes back when ticks_total gets there (0: never) */ \
    X(uint32_t, event, 1)               /* AT_EVENT: which one */ \
    X(uint32_t, stopped, 1)             /* stop mode: SLEEPDEEP was set at WFI and nothing waits. Time stands still */ \
    X(uint32_t, through, 1)             /* WFIs with SLEEPDEEP that found something waiting */ \
    X(uint32_t, ended, 1) \
    X(uint32_t, reset_wanted, 1) \
    X(uint32_t, error, 1)               /* Python raised something inside a call from here */ \
    X(uint32_t, held_slice, 1)          /* look at a held-back interrupt only every so many instructions. 1 is right; */ \
                                        /* more is a fault for the self-test */ \
    X(uint32_t, touched, 1)             /* blocks used since the last reset, one bit each */ \
    X(uint32_t, python_writes, 1)       /* blocks whose writes go through Python, one bit each */ \
    X(uint32_t, tracing, 1) \
    X(uint32_t, log_entries, 1) \
    X(uint32_t, st_ctrl, 1) X(uint32_t, st_load, 1) X(uint32_t, st_flag, 1) X(uint32_t, st_gen, 1) \
    X(double, st_start, 1) \
    X(uint32_t, scs, 9)                 /* remembered core registers, see STORED in core.c */ \
    X(uint8_t, prio, 256) \
    X(uint32_t, nactive, 1) \
    X(uint32_t, active, 64)             /* exceptions under way, the running one last */ \
    X(uint32_t, gpio_moder, 4) X(uint32_t, gpio_otyper, 4) X(uint32_t, gpio_ospeedr, 4) X(uint32_t, gpio_pupdr, 4) \
    X(uint32_t, gpio_odr, 4) X(uint32_t, gpio_afrl, 4) X(uint32_t, gpio_afrh, 4) X(uint32_t, gpio_cfgmsk, 4) \
    X(uint32_t, gpio_current, 4) \
    X(uint32_t, gpio_outputs, 4) X(uint32_t, gpio_inputs, 4) X(uint32_t, gpio_pullup, 4) \
    X(uint32_t, gpio_high, 4) X(uint32_t, gpio_held, 4)     /* what the board drives high and low */ \
    X(uint32_t, pressed, 8)             /* keys down: one word for each matrix row, one bit for each column */ \
    X(uint32_t, exticr, 4) \
    X(uint32_t, exti_imr, 1) X(uint32_t, exti_emr, 1) X(uint32_t, exti_rtsr, 1) X(uint32_t, exti_ftsr, 1) \
    X(uint32_t, exti_pr, 1) \
    X(uint32_t, ee_selected, 1) X(uint32_t, ee_unlocked, 1) X(uint32_t, ee_mode, 1) \
    X(uint32_t, ee_erases, 1) X(uint32_t, ee_programs, 1) X(uint32_t, ee_tell, 1) \
    X(double, ee_busy_until, 1)

typedef struct {
    uint32_t (*read)(uint32_t address, uint32_t size);                  /* a block that lives in Python */
    void (*write)(uint32_t address, uint32_t size, uint32_t value);
    void (*report)(uint32_t kind, uint32_t a, uint32_t b, uint32_t c, const char *text);
    uint32_t (*noise)(void);                                            /* next byte from a broken settings flash */
} Python;

typedef struct {
    uint8_t op, rd, rn, rm;             /* op 0: not decoded yet */
    uint8_t x, s, len, shift;
    uint32_t imm;
} Insn;

typedef struct { double ns; uint64_t seq; uint32_t kind, a, gen; } Event;
enum { E_PYTHON, E_SYSTICK, E_TIMER_FLAG, E_TIMER_WRAP };

enum { T_CR1, T_CR2, T_SMCR, T_DIER, T_SR, T_EGR, T_CCMR1, T_CCMR2, T_CCER, T_CNT, T_PSC, T_ARR, T_RCR, T_CCR1, T_CCR2,
       T_CCR3, T_CCR4, T_BDTR, T_REGS };
typedef struct { uint32_t r[T_REGS], flags, gen; double start; } Timer;

#define SPI_DEPTH 8                     /* assumption: the driver finds the depth by trying */
typedef struct {
    uint32_t cr0, spienr, ser, baudr, txftlr, rxftlr, ier;
    uint8_t rx[SPI_DEPTH], waiting[256];
    uint32_t nrx, nwaiting;
} Spi;

typedef struct Core {
#define X(type, name, count) type name[count];
    struct { FIELDS(X) } f;
#undef X
    Python python;
    /* processor */
    uint32_t r[16], msp, psp;           /* r[13] is the stack pointer in use, msp and psp are fresh after sp_out() */
    uint32_t nf, zf, cf, vf;            /* N is bit 31 of nf, Z is zf == 0, C and V are 0 or 1 */
    uint32_t it, ipsr, control, primask, basepri, faultmask;
    uint64_t exclusive;                 /* address << 1 | 1 between LDREX and STREX, else 0 */
    bool recheck;                       /* something happened that core_run must look at before the next instruction */
    uint32_t post, post_value;          /* what an instruction leaves to core_run: see POST_ in cpu.c */
    uint32_t fault_at;
    const char *fault_text;
    uint32_t hook_pc;
    bool hook_resume;
    uint64_t next_look;
    /* interrupts and time */
    Bits enabled, pending, lines;
    bool cyccnt_on;
    double cyccnt_ns;                   /* CYCCNT was cyccnt_value at this time */
    uint32_t cyccnt_value;
    Event *events;
    uint32_t nevents, room;
    uint64_t seq;
    struct { double ns; uint32_t number; } *entries;
    uint32_t nentries, entries_room;
    /* board wiring */
    uint32_t nrows, ncols, rows[8], cols[32];       /* port << 8 | pin */
    uint32_t cs;                                    /* the settings flash's select pin */
    uint32_t spi_pins[3];
    Timer tim[4];
    Spi spi;
    uint32_t exti_last, exti_level;     /* lines with a known level, and that level */
    uint8_t exti_port[16];
    /* settings flash */
    uint8_t *ee_data;
    uint8_t *ee_frame;
    uint32_t ee_n, ee_room;
    /* memory */
    uint8_t flash[FLASH_SIZE + 4], ram[RAM_SIZE], rom[ROM_SIZE];
    uint8_t hooked[FLASH_SIZE / 2];
    Insn insns[FLASH_SIZE / 2];
} Core;

/* One-element fields read as scalars */
#define F(name) (c->f.name[0])

/* cpu.c */
int cpu_execute(Core *c, int64_t budget);
enum { POST_NONE, POST_RETURN, POST_SVC, POST_WFI, POST_FAULT, POST_HOOK, POST_ROM };
void sp_out(Core *c);
void sp_in(Core *c);
uint32_t xpsr_get(const Core *c);
void xpsr_flags_set(Core *c, uint32_t v);
/* core.c */
bool slow_read(Core *c, uint32_t a, uint32_t size, uint32_t *value);
bool slow_write(Core *c, uint32_t a, uint32_t size, uint32_t value);
Bits ready(const Core *c);
void push_event(Core *c, double ns, uint32_t kind, uint32_t a, uint32_t gen);
void line(Core *c, uint32_t irq, bool level);
void report(Core *c, uint32_t kind, uint32_t a, uint32_t b, uint32_t v, const char *text);
/* blocks.c */
uint32_t block_read(Core *c, uint32_t block, uint32_t offset, uint32_t size);
void block_write(Core *c, uint32_t block, uint32_t offset, uint32_t size, uint32_t value);
void block_reset(Core *c, uint32_t block);
void modes_changed(Core *c, uint32_t port);
void timer_event(Core *c, const Event *e);
void exti_look(Core *c);
#endif
