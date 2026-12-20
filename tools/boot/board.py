# SPDX-License-Identifier: GPL-2.0-or-later
"""The Flow2 68 around the chip: matrix, slider, cable, SPI flash, radio module, touch bar, USB host.

The pins are those of keyboards/lofree/flow2, the serial protocols are described in docs/.
"""
import ctypes
import random
from collections.abc import MutableSet

import chip
from machine import Machine
from native import LIB
from usb import Host, Usb

COLS = ["C0", "C1", "C2", "C3", "A5", "C4", "C5", "B0", "B1", "B10", "B11", "B12", "B13", "B14", "B15"]
ROWS = ["A1", "A2", "A3", "A4", "C13"]


class SpiFlash:
    """Small SPI flash, 512 KiB. mode: ok, or what the chip reads when the flash doesn't work: ff, 00, noise.
    How it answers is in native/blocks.c. The contents are `data`, shared with it: change them in place only."""
    SIZE = 0x80000
    MODES = {"ok": 0, "ff": 1, "00": 2, "noise": 3}

    def __init__(self, data=None, mode="ok"):
        self.data = bytearray(data or b"\xff" * self.SIZE)
        assert len(self.data) == self.SIZE, "the settings flash holds 512 KiB"
        self.mode, self.random = mode, random.Random(7)
        self.m = self._on_command = None

    def connect(self, m):
        self.m = m
        m.flash, m._ee_mode.value = self, self.MODES[self.mode]
        self._shared = (ctypes.c_uint8 * self.SIZE).from_buffer(self.data)
        LIB.core_settings_flash(m.core, ctypes.addressof(self._shared))

    @property
    def erases(self): return self.m._ee_erases.value

    @property
    def programs(self): return self.m._ee_programs.value

    @property
    def on_command(self):
        """A function called with the bytes of each command when it ends."""
        return self._on_command

    @on_command.setter
    def on_command(self, function):
        self._on_command, self.m._ee_tell.value = function, 1


class Pressed(MutableSet):
    """Keys held down, as (row, column)."""

    def __init__(self, m):
        self.rows = m._pressed

    def __contains__(self, key): return bool(self.rows[key[0]] >> key[1] & 1)
    def __iter__(self): return iter([(r, c) for r in range(len(ROWS)) for c in range(len(COLS)) if self.rows[r] >> c & 1])
    def __len__(self): return sum(row.bit_count() for row in self.rows)
    def add(self, key): self.rows[key[0]] |= 1 << key[1]
    def discard(self, key): self.rows[key[0]] &= ~(1 << key[1])


class SerialChip:
    """Radio module or touch bar chip: collects what it gets, splits it at pauses, answers."""

    def __init__(self, silent=False):
        self.silent, self.buffer, self.packets, self.gen = silent, [], [], 0

    def receive(self, byte, baud):
        if abs(baud / self.BAUD - 1) > 0.03:
            self.m.warnings[f"{self.NAME}: got bytes at {baud:.0f} baud, needs {self.BAUD}"] += 1
            byte ^= 0x5A
        self.buffer.append(byte)
        self.gen += 1
        gen = self.gen

        def pause():
            if gen == self.gen:
                data, self.buffer = bytes(self.buffer), []
                while data:                             # several packets may follow each other without a pause
                    n = 3 if data[0] in self.SHORT else len(data)
                    self.packets.append((self.m.ms, data[:n]))
                    if not self.silent:
                        self.answer(data[:n])
                    data = data[n:]
        self.m.after(25e6 / self.BAUD, pause)


class Radio(SerialChip):
    BAUD, NAME = 115200, "radio"
    SHORT = (0x61, 0xA6, 0xA7)      # packets of 3 bytes
    link = False                    # with True it says "connected" when a wireless device is chosen
    battery = 80                    # percent, as it answers the battery question

    def _say(self, *body, delay):
        self.uart.send_in(bytes([*body, sum(body) & 0xFF]), delay)

    def answer(self, p):
        if p == b"\x61\x0d\x0a":
            return
        if len(p) < 2 or sum(p[:-1]) & 0xFF != p[-1]:
            self.m.warnings[f"radio: packet with a wrong sum: {p.hex(' ')}"] += 1
            return
        self.uart.send_in(b"\x61\x0d\x0a", 100)
        if p[0] == 0xA6 and p[1] == 0x70:
            self._say(0x5D, 0x30, delay=1500)       # a made-up version without the identity check
        elif p[0] == 0xA6 and p[1] == 0x53:
            self._say(0x5C, self.battery, delay=1500)   # battery level, 80 % unless a scenario says otherwise
        elif p[0] == 0xA6 and 0x30 <= p[1] <= 0x36 and self.link:
            self._say(0x5B, 0x32, delay=5000)


class TouchBar(SerialChip):
    BAUD, NAME = 9600, "touch bar"
    SHORT = (0x61, 0x80)

    def answer(self, p):
        if len(p) == 3 and p[0] == 0x80 and p[2] == 0x65:
            self.uart.send_in(b"\x61\x0d\x0a", 500)


class Board:
    def __init__(self, image, hooks=None, flash=None, radio_silent=False, touch_silent=False, radio_link=False,
                 slider="wired", cable=True, seed=1):
        self.m = m = Machine(image, hooks, seed)
        self.flash = flash or SpiFlash()
        self.radio, self.touch = Radio(radio_silent), TouchBar(touch_silent)
        self.radio.link = radio_link
        self.flash.connect(m)
        self.radio.m = self.touch.m = m
        self._pressed = Pressed(m)
        self.slider_at = slider
        m.why_reset = "power-on"
        m.reset()
        pwr = chip.Pwr(m, "PWR")
        self.analog = analog = chip.Analog(m, "ANCTL", pwr)
        rcc = chip.Rcc(m, "RCC", analog)
        chip.Cache(m, "CACHE")
        sfm = chip.Sfm(m, "SFM")
        self.ports = {p: chip.Gpio(m, "GPIO" + p) for p in "ABCD"}
        a, b, c, d = self.ports.values()
        peers = [a, b, c, d, chip.Exti(m, "EXTI"), chip.Afio(m, "AFIO"),
                 *(chip.Timer(m, f"TIM{n}") for n in range(1, 5)), chip.Spi(m, "QSPI")]
        peers.append(chip.Uart(m, "UART1", rcc, ("APB1ENR", 14), "APB1PRE", 30, ((a, 9), (a, 10)), self.touch))
        peers.append(chip.Uart(m, "UART3", rcc, ("APB2ENR", 3), "APB2PRE", 32, ((c, 10), (c, 11)), self.radio))
        self._wire(m)
        usb = Usb(m, "USB", rcc, sfm, a)
        chip.Watchdog(m, "IWDG")
        rcc.peers = {p.name: p for p in [*peers, usb]}
        self.usb = usb
        self.host = Host(m, usb)
        self.host.plugged = cable
        c.drive = {15: int(cable)}                      # C15: cable in
        d.drive = {2: 1}                                # D2: low while charging
        c.drive[11] = 1                                 # the radio's line rests high
        self.slider(slider)
        m.power_on()

    @staticmethod
    def _wire(m):
        """Tell the native core which pins the matrix and the settings flash are on."""
        def pins(names):
            return (ctypes.c_uint32 * len(names))(*("ABCD".index(n[0]) << 8 | int(n[1:]) for n in names))
        LIB.core_wire(m.core, pins(ROWS), len(ROWS), pins(COLS), len(COLS), *pins(["C12"]), pins(["B3", "B4", "B5"]))

    @property
    def pressed(self):
        return self._pressed

    @pressed.setter
    def pressed(self, keys):
        if keys is not self._pressed:
            keys = set(keys)
            self._pressed.clear()
            self._pressed |= keys

    # ---- the world outside, while the chip runs or is stopped ---------------------------------------
    def slider(self, position):
        """wired: C14 to ground. off: B9 to ground. wireless: both open."""
        self.slider_at = position
        self.ports["C"].drive.pop(14, None)
        self.ports["B"].drive.pop(9, None)
        if position == "wired":
            self.ports["C"].drive[14] = 0
        if position == "off":
            self.ports["B"].drive[9] = 0
        self.m.pins()

    def cable(self, on):
        self.ports["C"].drive[15] = int(on)
        self.host.plugged = on
        self.m.pins()

    def key(self, down, key):
        (self.pressed.add if down else self.pressed.discard)(key)
        self.m.pins()

    def edge(self, port, pin):
        """A short low pulse on a pin that rests high, as the start of a serial byte."""
        before = self.ports[port].drive.get(pin)
        for level in (0, 1):
            self.ports[port].drive[pin] = level
            self.m.pins()
        if before is None:
            del self.ports[port].drive[pin]

    def first_byte(self, which, value=0):
        """A byte starts on the radio's or the touch bar's line: the pulse that wakes a stopped chip, and the byte itself.
        The byte reaches the chip only if its pin is the serial input when it ends. A stopped chip needs longer than a
        byte to start, so the first byte of a packet is lost. Returns the serial block, `lost` counts what it dropped."""
        part, (port, pin) = (self.radio, ("C", 11)) if which == "radio" else (self.touch, ("A", 10))
        self.edge(port, pin)
        part.uart.send_in(bytes([value]))
        return part.uart
