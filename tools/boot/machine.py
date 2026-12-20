# SPDX-License-Identifier: GPL-2.0-or-later
"""Cortex-M3 core for the boot harness: the Python side. See README.md.

The processor, its interrupts, SysTick, time, pins, timers and SPI are in native/ (C). This file holds what surrounds them:
memory contents, resets, Python's own events and hooks, the parts of the chip that live in Python, and the reports.
"""
import ctypes
import random
import struct
import sys
import time
from collections import Counter
from operator import attrgetter

from unicorn import UC_HOOK_CODE
from unicorn import arm_const as A

import native
from native import LIB

FLASH, FLASH_SIZE = 0x08000000, 0x20000
RAM, RAM_SIZE = 0x20000000, 0x7000
ROM, ROM_SIZE = 0x1FFFE000, 0x1000
INFO = 0x1FFFF000
ROM_SP, ROM_ENTRY = 0x20000800, ROM + 0x100     # made-up contents: we have no dump of the ROM
TRIM = 0x1FFFF310                               # factory trim of the regulator, read when stopping. Made up: 0Bh
SCR = 0xE000ED10                                # system control register: bit 2 is SLEEPDEEP
HELD_SLICE = 1                                  # look at a held-back interrupt every so many instructions. The self-test sets it to 500
POLL_US = 10                                    # how often `until` is asked, besides after everything that ran Python

NMI, HARDFAULT, SVC, PENDSV, SYSTICK = 2, 3, 11, 14, 15

# The same lists as in native/core.h
GPIOA, GPIOB, GPIOC, GPIOD, AFIO, EXTI, TIM1, TIM2, TIM3, TIM4, QSPI, SCS = range(12)
NATIVE = ["GPIOA", "GPIOB", "GPIOC", "GPIOD", "AFIO", "EXTI", "TIM1", "TIM2", "TIM3", "TIM4", "QSPI", "core"]
AT_LIMIT, AT_EVENT, AT_HOOK, AT_RESET, AT_STOP, AT_END, AT_POLL, AT_TICKS, AT_ERROR = range(9)
(R_UNKNOWN_READ, R_UNKNOWN_WRITE, R_CLOCK_READ, R_CLOCK_WRITE, R_INFO_READ, R_WARNING, R_UNKNOWN, R_FAULT, R_END, R_RESET,
 R_TRACE, R_TICK_START, R_FLASH) = range(13)

NUMBERS = {getattr(A, f"UC_ARM_REG_R{i}"): i for i in range(13)} | {
    A.UC_ARM_REG_SP: 13, A.UC_ARM_REG_LR: 14, A.UC_ARM_REG_PC: 15, A.UC_ARM_REG_XPSR: 16, A.UC_ARM_REG_MSP: 17,
    A.UC_ARM_REG_PSP: 18, A.UC_ARM_REG_PRIMASK: 19, A.UC_ARM_REG_BASEPRI: 20, A.UC_ARM_REG_FAULTMASK: 21,
    A.UC_ARM_REG_CONTROL: 22, A.UC_ARM_REG_IPSR: 23}


class Processor:
    """Memory, registers and code hooks, with the calls and constants of Unicorn's `Uc`, which scripts already use."""

    def __init__(self, core):
        self.core, self.hooks = core, {}
        self.ram = (ctypes.c_uint8 * RAM_SIZE).from_address(LIB.core_ram(core))      # for a quick look at a byte

    def mem_read(self, address, size):
        data = ctypes.create_string_buffer(size)
        if not LIB.core_mem_read(self.core, address, data, size):
            raise ValueError(f"no memory at {address:08x}, {size} bytes")
        return bytearray(data.raw)

    def mem_write(self, address, data):
        data = bytes(data)
        if not LIB.core_mem_write(self.core, address, data, len(data)):
            raise ValueError(f"no memory at {address:08x}, {len(data)} bytes")

    def reg_read(self, register):
        return LIB.core_reg_read(self.core, NUMBERS[register])

    def reg_write(self, register, value):
        LIB.core_reg_write(self.core, NUMBERS[register], value & 0xFFFFFFFF)

    def hook_add(self, kind, function, user_data=None, begin=1, end=0):
        """Code hooks only, at fixed addresses in the flash: function(processor, address, size, user_data) runs just before
        the instruction there. It may change registers, the PC too."""
        if kind != UC_HOOK_CODE or not FLASH <= begin <= end < FLASH + FLASH_SIZE or end - begin > 0x1000:
            raise NotImplementedError("this processor only has code hooks at addresses in the flash")
        for address in range(begin, end + 1, 2):
            self.hooks.setdefault(address, []).append(lambda a=address: function(self, a, 2, user_data))
            LIB.core_set_hook(self.core, address, True)


def field(name):
    """A plain value of the native core, as an attribute of Machine."""
    def put(self, value):
        getattr(self, "_" + name).value = value
    return property(attrgetter(f"_{name}.value"), put)


def bits(which):
    """One bit for each exception number."""
    def get(self):
        return LIB.core_bits(self.core, which, 0) | LIB.core_bits(self.core, which, 1) << 64

    def put(self, value):
        LIB.core_set_bits(self.core, which, value & (1 << 64) - 1, value >> 64 & (1 << 64) - 1)
    return property(get, put)


class CoreRegisters:
    """The remembered registers of the system control space, by address."""
    AT = {a: i for i, a in enumerate((0xE0001000, SCR, 0xE000ED14, 0xE000ED24, 0xE000ED28, 0xE000ED2C, 0xE000ED34,
                                      0xE000ED38, 0xE000EDFC))}

    def __init__(self, values):
        self.values = values

    def __getitem__(self, address):
        return self.values[self.AT[address]]


class Machine:
    ns, pc, instructions = field("ns"), field("pc"), field("instructions")
    apb1, apb1enr, vtor = field("apb1"), field("apb1enr"), field("vtor")
    ticks, ticks_total = field("ticks"), field("ticks_total")       # SysTick exceptions: since a reset, since power-on
    through = field("through")                                      # WFIs with SLEEPDEEP that found something waiting
    pending, enabled, lines = bits(0), bits(1), bits(2)

    def __init__(self, image, hooks=None, seed=1):
        """hooks: {address: function()} called just before the instruction there runs."""
        assert len(image) <= FLASH_SIZE, "image is larger than the 128 KiB flash"
        self.calls = native.Python(native.READ(self._guard(self._read, 0)), native.WRITE(self._guard(self._write)),
                                   native.REPORT(self._guard(self._report)), native.NOISE(self._guard(self._noise, 0)))
        self.core = LIB.core_new(ctypes.byref(self.calls))
        self.fields = native.fields(self.core)
        for name, value in self.fields.items():
            setattr(self, "_" + name, value)
        self.mu = mu = Processor(self.core)
        self.image = image.ljust(FLASH_SIZE, b"\0")     # empty flash reads as zeros on this chip
        mu.mem_write(FLASH, self.image)
        mu.mem_write(RAM, random.Random(seed).randbytes(RAM_SIZE))  # power-on RAM is not zero
        mu.mem_write(ROM, struct.pack("<II", ROM_SP, ROM_ENTRY | 1))
        mu.mem_write(ROM_ENTRY, b"\xfe\xe7")            # b .
        mu.mem_write(INFO + 0x200, b"????HARNESS-UID!")
        mu.mem_write(TRIM, b"\x0b")
        for address, fn in (hooks or {}).items():
            mu.hook_add(UC_HOOK_CODE, lambda *_a, fn=fn: fn(), begin=address, end=address)
        self.blocks = {}            # 1 KiB block number: peripheral
        self.resettable = []
        self.unknown = Counter()    # accesses to something that isn't modelled
        self.warnings = Counter()   # things the chip might not forgive
        self.fakes = Counter()      # places where the firmware read something made up
        self.faults, self.resets, self.log = [], [], []
        self.cpu_limit = None       # seconds of this computer's time
        self._ended_text = self._error_raised = self._core_write = self._trace = None
        self.resettable.append(self)
        self.stops = []             # chip time of each stop
        self.exti = self.afio = self.flash = None
        self.ports = {}             # port number (0 = A): Gpio
        self.scs = CoreRegisters(self._scs)

    def __del__(self):
        if getattr(self, "core", None):
            LIB.core_free(self.core)
            self.core = None

    # ---- what the native core calls ----------------------------------------------------------
    def _guard(self, function, default=None):
        """An exception can't pass through C: keep it, stop the core, raise it again in run()."""
        def call(*args):
            try:
                return function(*args)
            except BaseException as error:          # KeyboardInterrupt too
                self._error_raised = self._error_raised or error
                self._error.value = 1
                LIB.core_recheck(self.core)
                return default
        return call

    def _read(self, address, size):
        periph = self.blocks.get(address >> 10)
        if periph is None:
            self.unknown[f"read {address:08x}, no such block"] += 1
            return 0
        self._used.add(periph.name)
        return int(periph.read(address & 0x3FF, size)) & 0xFFFFFFFF

    def _write(self, address, size, value):
        if 0xE0000000 <= address < 0xE0042000:
            return self.core_write(address, size, value)
        periph = self.blocks.get(address >> 10)
        if periph is None:
            self.unknown[f"write {address:08x}, no such block"] += 1
        else:
            self._used.add(periph.name)
            periph.write(address & 0x3FF, size, value)

    def _noise(self):
        return self.flash.random.randrange(256)

    def _report(self, kind, a, b, value, text):
        if kind in (R_UNKNOWN_READ, R_UNKNOWN_WRITE):
            how = "write" if kind == R_UNKNOWN_WRITE else "read"
            if a == SCS:
                self.unknown[f"{how} core register {b:08x}"] += 1
            else:
                self.unknown[f"{how} {self._register(a, b)}" + (f" = {value:x}" if kind == R_UNKNOWN_WRITE else "")] += 1
        elif kind in (R_CLOCK_READ, R_CLOCK_WRITE):
            how = "write" if kind == R_CLOCK_WRITE else "read"
            self.warnings[f"{how} {NATIVE[a]} while its clock is off (allowed here)"] += 1
        elif kind == R_INFO_READ:
            self._info_read(a)
        elif kind == R_TICK_START:
            self.tick_first = self.tick_first or self.tick_mark()
        elif kind == R_FLASH:
            self.flash.on_command(ctypes.string_at(text, a))
        else:
            text = ctypes.string_at(text).decode()
            if kind == R_WARNING:
                self.warnings[text] += 1
            elif kind == R_UNKNOWN:
                self.unknown[text] += 1
            elif kind == R_FAULT:
                self.faults.append((self.ms, text, a))
                self.note(f"FAULT {text} at {a:08x}")
            elif kind == R_END:
                self._ended_text = text
            elif kind == R_RESET:
                self.request_reset(text)
            elif kind == R_TRACE and self._trace is not None:
                self._trace.append((text, 0) if text else (f"core {b:08x}" if a == SCS else self._register(a, b), value))

    def _register(self, block, offset):
        return f"{NATIVE[block]}.{self.blocks[native_base(block)].names.get(offset, f'+{offset:03x}')}"

    def _info_read(self, address):
        if address < ROM + 8:
            self.fakes["ROM bootloader's start vector (made up)"] += 1
        elif address == TRIM:
            self.fakes["factory trim of the regulator at 1ffff310 (made up: 0Bh)"] += 1
        elif INFO + 0x200 <= address < INFO + 0x204:
            self.fakes["chip ID at 1ffff200 (made up)"] += 1
        elif INFO + 0x204 <= address < INFO + 0x210:
            self.fakes["chip serial number at 1ffff204 (made up)"] += 1
        else:
            self.unknown[f"read {address:08x}, system memory we have no copy of"] += 1

    # ---- state -------------------------------------------------------------------------------
    @property
    def ms(self):
        return self._ns.value / 1e6

    @property
    def freq(self):
        return self._freq.value

    @freq.setter
    def freq(self, value):
        LIB.core_set_freq(self.core, value)

    @property
    def ended(self):
        return self._ended_text

    @ended.setter
    def ended(self, text):
        self._ended_text, self._ended.value = text, text is not None

    @property
    def stopped(self):
        """Stop mode: SLEEPDEEP was set at WFI and nothing waits. Time stands still."""
        return bool(self._stopped.value)

    @property
    def touched(self):
        """Blocks used since the last reset."""
        return self._used | {name for i, name in enumerate(NATIVE) if self._touched.value >> i & 1}

    @property
    def active(self):
        """Exceptions under way, the running one last."""
        return [(number,) for number in self._active[:self._nactive.value]]

    @property
    def prio(self):
        return self._prio[:]

    @property
    def systick(self):
        return {"ctrl": self._st_ctrl.value, "load": self._st_load.value}

    @property
    def trace(self):
        """None, or a list: every write to the clock, power, pin-interrupt registers and SCR goes in, and each WFI."""
        return self._trace

    @trace.setter
    def trace(self, value):
        self._trace, self._tracing.value = value, value is not None

    @property
    def entries(self):
        """(chip time in ns, exception number) for each exception taken since this was set to []."""
        out, size = [], 4096
        ns, numbers = (ctypes.c_double * size)(), (ctypes.c_uint32 * size)()
        while n := LIB.core_entries(self.core, len(out), ns, numbers, size):
            out += zip(ns[:n], numbers[:n])
        return out

    @entries.setter
    def entries(self, value):
        assert value == [] and not self._log_entries.value, "can only be switched on"
        self._log_entries.value = 1

    @property
    def core_write(self):
        """Write to a core register: core_write(address, size, value). A script may put its own function in front."""
        return self._core_write or (lambda a, size, value: LIB.core_scs_write(self.core, a, size, value))

    @core_write.setter
    def core_write(self, function):
        self._core_write = function
        self.python_writes(SCS)

    def python_writes(self, block):
        """Writes to this native block go through Python from now on."""
        self._python_writes.value |= 1 << block

    def note(self, text):
        self.log.append((self.ms, text))

    def pins(self):
        """The board changed a pin: let the pin interrupts look at the levels."""
        LIB.core_pins(self.core)

    def attach(self, base, periph):
        self.blocks[base >> 10] = periph
        self.resettable.append(periph)

    # ---- events, interrupt lines, resets ------------------------------------------------------
    def reset(self):
        LIB.core_reset(self.core)
        self.tick_first = None      # tick_mark() when SysTick was first switched on
        self._used = set()
        self._events = {}
        self._event_number = getattr(self, "_event_number", 0)
        self.reset_request = None

    def at(self, ns, fn):
        self._event_number = number = self._event_number + 1 & 0xFFFFFFFF
        self._events[number] = fn
        LIB.core_at(self.core, ns, number)

    def after(self, us, fn):
        self.at(self._ns.value + us * 1000, fn)

    def line(self, irq, level):
        """Level of a peripheral's interrupt line."""
        LIB.core_line(self.core, irq, bool(level))

    def request_reset(self, why):
        self.reset_request = why
        self._reset_wanted.value = 1
        LIB.core_recheck(self.core)

    def _do_reset(self, why):
        magic = struct.unpack("<I", self.mu.mem_read(RAM + RAM_SIZE - 4, 4))[0]
        if why != "power-on":
            self.note(f"reset ({why}), last RAM word {magic:08x}")
        self.resets.append((self.ms, why, magic))
        for thing in self.resettable:
            thing.reset()
        sp, pc = struct.unpack("<II", self.mu.mem_read(0, 8))
        self.mu.reg_write(A.UC_ARM_REG_MSP, sp)
        self.mu.reg_write(A.UC_ARM_REG_LR, 0xFFFFFFFF)
        self.pc = pc & ~1
        self.why_reset = why

    def _ready(self):
        """Is an enabled exception waiting, whatever the masks say?"""
        return LIB.core_is_ready(self.core)

    def tick_mark(self):
        """Start of a window for tick_check."""
        return self.ns, self.ticks

    def tick_check(self, mark):
        """(ticks taken, ticks due) since the mark, for the SysTick set-up now in force."""
        ns, ticks = mark
        return self.ticks - ticks, (self.ns - ns) * self.freq / 1e9 / (self._st_load.value + 1)

    def power_on(self):
        self._do_reset("power-on")

    # ---- running ------------------------------------------------------------------------------
    def run(self, ms, until=None, ticks=0, poll_us=POLL_US):
        """Run for at most `ms` of the chip's time, or until the chip stops or ends. True if `until` became true.

        `until` is asked after everything that ran Python (a hook, an event, a block that lives in Python) and every
        `poll_us` of chip time. poll_us=0 is for conditions that only Python code can change. `ticks`: come back when
        `ticks_total` has got there.
        """
        limit, turns = self.ns + ms * 1e6, 0
        if self.stopped:
            if not self._ready():
                return bool(until and until())
            self._stopped.value = 0
        self._limit.value, self._ticks_goal.value, self._held_slice.value = limit, ticks, HELD_SLICE
        self._poll_every.value = poll_us * 1000 if until else 0
        self._poll_at.value = self.ns
        go, core, now, events, hooks = LIB.core_run, self.core, self._ns, self._events, self.mu.hooks
        while now.value < limit and not self._ended_text and not (ticks and self.ticks_total >= ticks):
            if until and until():
                return True
            turns += 1
            if turns & 1023 == 0 and self.cpu_limit and time.process_time() > self.cpu_limit:
                self.ended = f"stopped by the harness's own time limit, at {self.pc:08x}"
                break
            if self.reset_request:
                self._do_reset(self.reset_request)
                events = self._events
            why = go(core)
            if why == AT_EVENT:
                events.pop(self._event.value)()
            elif why == AT_HOOK:
                for hook in hooks[self._pc.value]:
                    hook()
            elif why == AT_STOP:
                self.stops.append(self.ms)
                break
            elif why == AT_ERROR:
                error, self._error_raised, self._error.value = self._error_raised, None, 0
                raise error
        return bool(until and until())


def native_base(block):
    from registers import INSTANCES
    return INSTANCES[NATIVE[block]][0] >> 10


if sys.maxsize < 1 << 32:
    raise SystemExit("tools/boot needs a 64-bit Python")
