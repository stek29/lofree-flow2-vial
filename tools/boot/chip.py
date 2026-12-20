# SPDX-License-Identifier: GPL-2.0-or-later
"""Peripherals of the WB32FQ95, as far as keyboard firmware uses them. See README.md.

The ones in use all the time (pins, pin interrupts, timers, SPI) are in native/blocks.c; here they have a thin Python side.
The others are here: each access to them calls Python.

Register names and offsets come from Westberry's public header, behaviour from their public drivers. SPI and UART
are the well-known Synopsys blocks, USB is the Mentor one. Reset values aren't in the header: 0 unless set here.
"""
from collections.abc import Mapping, MutableMapping

from machine import NATIVE
from native import LIB
from registers import INSTANCES, REGS


class Block:
    """One peripheral. Registers in STORED are remembered and have no effect; others need a get_/set_ method."""
    STORED = ()
    RESET = {}
    CLOCK = None                    # (RCC register, bit)

    def __init__(self, m, name, rcc=None):
        self.m, self.name, self.rcc = m, name, rcc
        base, kind = INSTANCES[name]
        self.names = REGS[kind]
        self.getters = {o: getattr(self, "get_" + n.replace("/", "_"), None) for o, n in self.names.items()}
        self.setters = {o: getattr(self, "set_" + n.replace("/", "_"), None) for o, n in self.names.items()}
        self.reset()
        m.attach(base, self)

    def reset(self):
        self.r = dict(self.RESET)

    def read(self, offset, _size):
        self._clock("read")
        getter = self.getters.get(offset)
        if getter:
            return getter()
        name = self.names.get(offset, f"+{offset:03x}")
        if name not in self.STORED and not self.setters.get(offset):
            self.m.unknown[f"read {self.name}.{name}"] += 1
        return self.r.get(name, 0)

    TRACED = ("PWR", "ANCTL", "RCC", "CACHE", "EXTI", "AFIO")

    def write(self, offset, _size, value):
        self._clock("write")
        name = self.names.get(offset, f"+{offset:03x}")
        if self.m.trace is not None and self.name in self.TRACED:
            self.m.trace.append((f"{self.name}.{name}", value))
        setter = self.setters.get(offset)
        if setter:
            return setter(value)
        if name not in self.STORED:
            self.m.unknown[f"write {self.name}.{name} = {value:x}"] += 1
        self.r[name] = value

    def _clock(self, how):
        if self.CLOCK and self.rcc and not self.rcc.r.get(self.CLOCK[0], 0) >> self.CLOCK[1] & 1:
            self.m.warnings[f"{how} {self.name} while its clock is off (allowed here)"] += 1


class Pwr(Block):
    STORED = ("ANAKEY1", "ANAKEY2", "CR0", "CFGR", "CR1", "CR2")


class Cache(Block):
    STORED = ("CR",)


class Sfm(Block):
    STORED = ("USBPCON",)


class Analog(Block):
    """Clock sources. Ready flags come after an assumed delay: crystal 1 ms, PLL 0.1 ms."""
    STORED = ("PORCR", "HSECR1", "PLLCR", "MHSISR", "+004", "RESERVED0")      # +004: the regulator trim
    RESET = {"MHSISR": 1, "+004": 0xB}

    def __init__(self, m, name, pwr):
        self.pwr = pwr
        self.hse_works = self.pll_works = True
        super().__init__(m, name)

    def reset(self):
        super().reset()
        self.hse_at = self.pll_at = None

    def write(self, offset, size, value):
        if (self.pwr.r.get("ANAKEY1"), self.pwr.r.get("ANAKEY2")) != (3, 0xC):
            self.m.warnings[f"write {self.name}.{self.names.get(offset)} while locked, ignored"] += 1
            return
        super().write(offset, size, value)

    def set_HSECR0(self, v):
        self.r["HSECR0"] = v
        self.hse_at = self.m.ns + 1e6 if v & 3 else None

    def get_HSESR(self):
        return int(self.hse_works and self.hse_at is not None and self.m.ns >= self.hse_at)

    def set_PLLENR(self, v):
        self.r["PLLENR"] = v
        self.pll_at = self.m.ns + 1e5 if v & 1 else None

    def get_PLLSR(self):
        return 3 if self.pll_works and self.pll_at is not None and self.m.ns >= self.pll_at else 0


class Rcc(Block):
    STORED = ("APB1ENR", "APB2ENR", "AHBENR1", "USBFIFOCLKSRC", "USBFIFOCLKENR", "USBCLKENR", "USBPRE", "IWDGCLKENR")
    HSE = 12_000_000
    RESETS = {"APB1RSTR": {1: "TIM1", 2: "TIM2", 3: "TIM3", 4: "TIM4", 5: "GPIOA", 6: "GPIOB", 7: "GPIOC", 8: "GPIOD",
                           9: "EXTI", 10: "AFIO", 12: "QSPI", 14: "UART1"},
              "APB2RSTR": {3: "UART3"}, "AHBRSTR1": {1: "USB"}}

    def __init__(self, m, name, analog):
        self.analog, self.peers = analog, {}
        super().__init__(m, name)

    def reset(self):
        super().reset()
        self._frequency()

    def _frequency(self):
        """Same sums as SystemCoreClockUpdate() in the public driver."""
        source, pll = self.r.get("MAINCLKSRC", 0), self.analog.r.get("PLLCR", 0)
        if source == 2:
            pre = ((self.r.get("PLLPRE", 0) & 0x1F) + 1 >> 1) + 1
            mul = (3 - (pll >> 6 & 3)) * 4 + 12
            main = (self.HSE if self.r.get("PLLSRC") else 8_000_000) * mul // pre
            if self.r and not self.analog.get_PLLSR():
                self.m.warnings["switched to the PLL before it was ready"] += 1
        else:
            main = {0: 8_000_000, 1: 48_000_000, 3: self.HSE}[source]
        self.m.freq = main // (((self.r.get("AHBPRE", 0) & 0x7F) + 1 >> 1) + 1)
        self._tell()

    def _tell(self):
        """What the native blocks need to know."""
        self.m.apb1, self.m.apb1enr = self.bus("APB1PRE"), self.r.get("APB1ENR", 0)

    def write(self, offset, size, value):
        super().write(offset, size, value)
        self._tell()

    def bus(self, reg):
        return self.m.freq // (((self.r.get(reg, 0) & 0x7F) + 1 >> 1) + 1)

    def set_PLLPRE(self, v): self.r["PLLPRE"] = v
    def set_PLLSRC(self, v): self.r["PLLSRC"] = v
    def set_MAINCLKSRC(self, v): self.r["MAINCLKSRC"] = v
    def set_APB1PRE(self, v): self.r["APB1PRE"] = v
    def set_APB2PRE(self, v): self.r["APB2PRE"] = v
    def get_RSTSTAT(self): return {"power-on": 0x30, "software": 8, "watchdog": 4}[self.m.why_reset]

    def set_MAINCLKUEN(self, v):
        before = self.m.freq
        self._frequency()
        if before != self.m.freq:
            self.m.note(f"core clock {self.m.freq / 1e6:g} MHz")

    def set_AHBPRE(self, v):
        self.r["AHBPRE"] = v
        self._frequency()

    def _reset_bits(self, reg, v):
        rising = v & ~self.r.get(reg, 0)
        self.r[reg] = v
        for bit in range(32):
            if rising >> bit & 1:
                peer = self.peers.get(self.RESETS[reg].get(bit))
                if peer:
                    peer.reset()
                else:
                    self.m.unknown[f"RCC.{reg} bit {bit}: reset of something not modelled"] += 1

    def set_APB1RSTR(self, v): self._reset_bits("APB1RSTR", v)
    def set_APB2RSTR(self, v): self._reset_bits("APB2RSTR", v)
    def set_AHBRSTR1(self, v): self._reset_bits("AHBRSTR1", v)


class Stored(Mapping):
    """The registers of a native block by name, as they are, without the effects of reading them. Like the `r` of a Block."""

    def __init__(self, block):
        self.block, self.offsets = block, {name: offset for offset, name in block.names.items()}

    def __getitem__(self, name):
        return LIB.core_block_peek(self.block.m.core, self.block.number, self.offsets[name])

    def __iter__(self): return iter(self.offsets)
    def __len__(self): return len(self.offsets)

    def get(self, name, default=0):
        return self[name] if name in self.offsets else default


class NativeBlock:
    """A block whose behaviour is in native/blocks.c, because the firmware uses it all the time. A script may put its own
    function in front of `write`; the block then calls it for every write."""

    def __init__(self, m, name):
        self.m, self.name, self.number = m, name, NATIVE.index(name)
        base, kind = INSTANCES[name]
        self.names = REGS[kind]
        self.r = Stored(self)
        self.reset()
        m.attach(base, self)

    def reset(self):
        LIB.core_block_reset(self.m.core, self.number)

    def read(self, offset, size):
        return LIB.core_block_read(self.m.core, self.number, offset, size)

    def write(self, offset, size, value):
        LIB.core_block_write(self.m.core, self.number, offset, size, value)

    def __setattr__(self, name, value):
        super().__setattr__(name, value)
        if name == "write":
            self.m.python_writes(self.number)


class Drive(MutableMapping):
    """What the board puts on the pins of a port: {pin: 0 or 1}."""

    def __init__(self, port, pins):
        self.port, self.pins = port, dict(pins)
        self._tell()

    def _tell(self):
        m, n = self.port.m, self.port.number
        m._gpio_high[n] = sum(1 << p for p, v in self.pins.items() if v)
        m._gpio_held[n] = sum(1 << p for p, v in self.pins.items() if not v)

    def __getitem__(self, pin): return self.pins[pin]
    def __iter__(self): return iter(self.pins)
    def __len__(self): return len(self.pins)

    def __setitem__(self, pin, level):
        self.pins[pin] = level
        self._tell()

    def __delitem__(self, pin):
        del self.pins[pin]
        self._tell()


def of_port(name):
    def put(self, value):
        getattr(self.m, "_gpio_" + name)[self.number] = value
    return property(lambda self: getattr(self.m, "_gpio_" + name)[self.number], put)


class Gpio(NativeBlock):
    """Pins. `drive` holds what the board puts on them. Pressed keys are in Board.pressed."""
    moder, otyper, pupdr, odr, cfgmsk = map(of_port, ("moder", "otyper", "pupdr", "odr", "cfgmsk"))
    outputs, inputs, pullup = map(of_port, ("outputs", "inputs", "pullup"))

    def __init__(self, m, name):
        super().__init__(m, name)
        self.drive = {}
        m.ports[self.number] = self

    @property
    def drive(self):
        return self._drive

    @drive.setter
    def drive(self, pins):
        self._drive = Drive(self, pins)

    @property
    def afr(self):
        return [self.m._gpio_afrl[self.number], self.m._gpio_afrh[self.number]]

    def _update(self):
        """After a script has changed moder or pupdr itself."""
        LIB.core_modes_changed(self.m.core, self.number)

    def low(self):
        """Pins the chip itself holds low."""
        return self.outputs & ~self.odr

    def af(self, pin):
        """Alternate function of a pin, or None if it isn't in that mode."""
        return self.afr[pin >> 3] >> 4 * (pin & 7) & 15 if self.moder >> 2 * pin & 3 == 2 else None

    def get_IDR(self):
        return self.r["IDR"]


class Exti(NativeBlock):
    """Pin interrupts. A line fires on the edge it is armed for, on the port that AFIO->EXTICR picks. The levels are looked
    at whenever a pin or a register changes. Waiting bits are cleared by writing 1."""

    def __init__(self, m, name):
        super().__init__(m, name)
        m.exti = self

    def line_port(self, n):
        """The port (0 = A) that line n looks at."""
        return self.m._exticr[n >> 2] >> 4 * (n & 3) & 15


class Afio(NativeBlock):
    def __init__(self, m, name):
        super().__init__(m, name)
        m.afio = self


class Timer(NativeBlock):
    """Up-counting timer with update and compare interrupts. New PSC/ARR/CCR values apply at once. No pin output."""


class Spi(NativeBlock):
    """Synopsys SPI master with interrupts, and the settings flash behind it. A byte is exchanged the moment it is written."""


class Uart(Block):
    """Synopsys UART. Bytes take their time at the programmed speed. `peer` is the chip at the other end."""
    STORED = ("MCR", "SRT", "SCR")
    DEPTH = 16                      # assumption

    def __init__(self, m, name, rcc, clock, bus, irq, pins, peer):
        self.CLOCK, self.bus, self.irq, self.pins, self.peer = clock, bus, irq, pins, peer
        self.gen = 0
        super().__init__(m, name, rcc)
        peer.uart = self

    def reset(self):
        super().reset()
        self.gen += 1
        self.tx, self.rx, self.busy, self.errors = [], [], False, 0
        self.lost = getattr(self, "lost", 0)        # bytes that came while the pins weren't the serial lines
        self.heard = getattr(self, "heard", 0)      # bytes that did arrive
        self.m.line(self.irq, 0)

    @property
    def divisor(self):
        return (self.r.get("DLH", 0) << 8 | self.r.get("DLL", 0)) * 16 + self.r.get("DLF", 0)

    @property
    def baud(self):
        return self.rcc.bus(self.bus) / self.divisor if self.divisor else 0

    def wired(self):
        return all(port.af(pin) == 7 for port, pin in self.pins)

    def _lines(self):
        ier = self.r.get("IER", 0)
        self.m.line(self.irq, ier & 1 and self.rx or ier & 2 and not self.tx or ier & 4 and self.errors)

    def _dlab(self): return self.r.get("LCR", 0) & 0x80

    def set_LCR(self, v):
        if self.busy:
            self.m.warnings[f"{self.name}.LCR written while sending: the real block ignores that"] += 1
        self.r["LCR"] = v

    def set_DLF(self, v): self.r["DLF"] = v
    def set_SFE(self, v): self.r["SFE"] = v

    def set_RBR_THR_DLL(self, v):
        if self._dlab():
            self.r["DLL"] = v & 0xFF
            return
        if len(self.tx) >= (self.DEPTH if self.r.get("SFE") else 1):
            self.m.warnings[f"{self.name}: byte written to a full transmit buffer, lost"] += 1
            return
        self.tx.append(v & 0xFF)
        if not self.busy:
            self._shift()
        self._lines()

    def _shift(self):
        if not self.tx:
            self.busy = False
            return
        if not self.baud:
            self.m.warnings[f"{self.name}: byte sent with no speed set"] += 1
            return
        self.busy = True
        byte, gen = self.tx.pop(0), self.gen

        def done():
            if gen != self.gen:
                return
            if not self.wired():
                self.m.warnings[f"{self.name}: byte sent while its pins aren't connected to it"] += 1
            else:
                self.peer.receive(byte, self.baud)
            self._shift()
            self._lines()
        self.m.after(10e6 / self.baud, done)

    def send_in(self, data, delay_us=0):
        """The other chip sends bytes to ours."""
        gen = self.gen
        for i, byte in enumerate(data):
            def arrive(byte=byte):
                if gen != self.gen:
                    return
                if not self.wired():
                    self.lost += 1
                    return
                self.heard += 1
                if len(self.rx) >= self.DEPTH:
                    self.errors |= 2
                else:
                    self.rx.append(byte)
                self._lines()
            self.m.after(delay_us + (i + 1) * 10e6 / self.peer.BAUD, arrive)

    def get_RBR_THR_DLL(self):
        if self._dlab():
            return self.r.get("DLL", 0)
        value = self.rx.pop(0) if self.rx else 0
        self._lines()
        return value

    def get_DLH_IER(self):
        return self.r.get("DLH" if self._dlab() else "IER", 0)

    def set_DLH_IER(self, v):
        self.r["DLH" if self._dlab() else "IER"] = v & 0xFF
        self._lines()

    def get_LSR(self):
        value = bool(self.rx) | self.errors | (not self.tx) << 5 | (not self.tx and not self.busy) << 6
        self.errors = 0
        return value


class Watchdog(Block):
    """Independent watchdog: PR and RLR as on the STM32 block with the same names, 40 kHz assumed."""
    STORED = ("PR", "RLR", "SR")
    RESET = {"RLR": 0xFFF}

    def reset(self):
        super().reset()
        self.gen = getattr(self, "gen", 0) + 1
        self.running = False

    def set_KR(self, v):
        if v == 0xCCCC:
            self.running = True
        if v in (0xCCCC, 0xAAAA) and self.running:
            self.gen += 1
            gen = self.gen

            def bite():
                if gen == self.gen:
                    self.m.request_reset("watchdog")
            self.m.after((self.r["RLR"] + 1) * (4 << self.r.get("PR", 0)) * 25, bite)
