# SPDX-License-Identifier: GPL-2.0-or-later
"""A keyboard that has started and settled, to push through sleep and wake-up. See README.md.

`Rig` runs a whole image on the board of board.py and gives the outside world to it: slider, cable, keys, radio bytes, touch
bar. It looks only at what an outsider could see: stopped or running, restarts, pins, registers, packets, USB. The one
shortcut is `warp`: it moves the firmware's own clock forward instead of running a minute of chip time.
"""
import math
import os
import pickle
import select
import struct
import sys
import traceback

import run as boot
from board import SpiFlash
from machine import POLL_US, RAM

KEY_A = boot.KEY_A
A_DOWN, ALL_UP = "a1 00 00 04 00 00 00 00 00 a5", "a1 00 00 00 00 00 00 00 00 a1"
SELECT = ["a6 31 d7", "a6 9e 44"]


class Stamped(list):
    def __init__(self, rig):
        self.rig = rig

    def append(self, item):
        super().append((self.rig.t, item[1]))


class Rig:
    """Times are the firmware's own clock in ms (SysTick ticks); it stands still while the chip is stopped."""

    def __init__(self, image, symbols, settings, position="wireless", cable=False, link=True, battery=80):
        self.symbols, self.image = symbols, image
        self.run_ = boot.Run(image, symbols, flash=SpiFlash(settings), slider=position, cable=cable, radio_link=link)
        self.b, self.m = self.run_.board, self.run_.m
        self.b.radio.battery = battery
        self.ports = self.b.ports
        self.tick_ms = 0.01
        self.warped = 0.0
        self.quiet_at = 0.0
        self.clock = symbols.get("ticks_offset")    # what QMK takes from the system time to make its own
        self.steps, self.seen, self.resets = [], None, 1
        self.watch = None               # a function called while running, for scripts that follow memory
        self.on_stop = None             # a function called each time the chip has stopped
        self.stops_seen = 0
        self.zero = 0.0
        self.warned, self.results, self.checks_clocks = set(), None, False
        for part in (self.b.radio, self.b.touch):
            part.packets = Stamped(self)

    # ---- time --------------------------------------------------------------------------------
    @property
    def t(self):
        return self.m.ticks_total * self.tick_ms

    @property
    def vt(self):
        """Firmware time including what warp skipped."""
        return self.t + self.warped

    def idle(self):
        """How long ago the last activity was (see quiet), in firmware time."""
        return self.vt - self.quiet_at

    def get(self, a, f="<B"):
        if f == "<B":
            return self.m.mu.ram[a - RAM]
        return struct.unpack(f, self.m.mu.mem_read(a, struct.calcsize(f)))[0]

    def put(self, a, v, f="<B"):
        if f == "<I":
            v &= 0xFFFFFFFF
        self.m.mu.mem_write(a, struct.pack(f, v))

    def warp(self, ms):
        """SHORTCUT for waiting: the firmware's clock goes forward by ms, so every timer in it ages by ms at once. Used where
        a scenario would otherwise run a minute of chip time. It needs the symbol `ticks_offset`."""
        if not self.clock:
            raise RuntimeError("this image has no symbol ticks_offset, QMK's clock")
        per_ms = self.m.freq / (self.m.systick["load"] + 1) / 1000      # system ticks in a ms: SysTick is the system timer
        self.put(self.clock, self.get(self.clock, "<I") - round(ms * per_ms), "<I")
        self.warped += ms

    def warp_to(self, idle_ms):
        """Warp so that the last activity was idle_ms ago, if it was less."""
        if self.idle() < idle_ms:
            self.warp(idle_ms - self.idle())

    # ---- the world outside -------------------------------------------------------------------
    def slider(self, position):
        self.b.slider(position)

    def cable(self, on):
        self.b.cable(on)

    def key(self, down, key=KEY_A):
        self.b.key(down, key)

    def edge(self, port, pin):
        self.b.edge(port, pin)

    def uart(self, which):
        return (self.b.radio if which == "radio" else self.b.touch).uart

    def byte(self, which, value=0):
        """The first byte of a packet from the radio or the touch bar: wakes a stopped chip, and is lost if the pin
        isn't the serial input when the byte ends. Returns the serial port: its `lost` and `heard` count the bytes."""
        return self.b.first_byte(which, value)

    def radio(self, *body):
        self.b.radio._say(*body, delay=0)

    def touch(self, *body):
        self.b.touch.uart.send_in(bytes(body))

    # ---- running -----------------------------------------------------------------------------
    @property
    def stopped(self):
        return self.m.stopped and not self.m._ready()

    def go(self, ms, until=None):
        """Run for ms, until the chip stops or restarts, or until `until`. Returns how it ended."""
        def done():
            if self.watch:
                self.watch()
            return (self.m.stopped or len(self.m.resets) > self.resets or self.t >= end
                    or bool(until and until()))
        end = self.t + ms
        if self.m.stopped:
            if not self.m._ready():
                return "stopped"
        self.resets = len(self.m.resets)
        ticks = math.ceil(end / self.tick_ms)       # the first tick at which t >= end, whatever the rounding says
        while ticks * self.tick_ms < end:
            ticks += 1
        while (ticks - 1) * self.tick_ms >= end:
            ticks -= 1
        # The core itself comes back at that tick, at a stop and at a restart. Only other conditions must be asked for often.
        self.m.run(10 * ms + 100, until=done, ticks=ticks, poll_us=POLL_US if until or self.watch else 0)
        if len(self.m.resets) > self.resets:
            return "restart"
        if self.m.stopped:
            if self.on_stop and len(self.m.stops) != self.stops_seen:
                self.stops_seen = len(self.m.stops)
                self.on_stop(self)
            return "stopped"
        return self.m.ended or "awake"

    def run_ms(self, ms):
        """Run exactly ms of firmware time, or until the chip stops or restarts."""
        return self.go(ms)

    def quiet(self):
        """A key tap, so that the last activity is known: about when the key went up."""
        self.key(True)
        self.go(30)
        self.key(False)
        self.go(40)
        self.quiet_at = self.vt - 40

    def settle(self, wait=1500):
        """From power-on until the main loop runs, the connection is made and the connecting light is done."""
        self.go(1500, lambda: self.run_.loops > 1)
        self.go(300)
        self.tick_ms = 1000 * (self.m.systick["load"] + 1) / self.m.freq
        self.go(wait)
        self.quiet()
        self.warned = set(self.m.warnings)      # odd things before the first sleep don't count
        return self

    def mark(self):
        self.steps, self.b.radio.packets[:], self.b.touch.packets[:] = [], [], []
        self.b.host.reports = []
        self.zero = self.t
        return self.t

    def since(self):
        return round(self.t - self.zero, 1)

    # ---- looking -----------------------------------------------------------------------------
    def sent(self, acks=False):
        """Packets to the radio without the battery question, its answers and repeats."""
        out = []
        for _, p in self.b.radio.packets:
            text = p.hex(" ")
            if text.startswith("a1") and text.endswith(" 61 0d 0a"):
                text = text[:-9]
            if text[:2] == "aa" and len(p) in (18, 21):        # the identity check, sent now and then
                continue
            if text[:5] not in ("a6 53", "a6 64", "a6 65", "a6 66") and (acks or text != "61 0d 0a") and out[-1:] != [text]:
                out.append(text)
        return out

    def bar(self):
        return [p.hex(" ") for _, p in self.b.touch.packets if p[0] == 0x80]

    def when(self, text):
        """Time of the first packet that starts with text, to the radio or the touch bar, ms after mark()."""
        return next((round(t - self.zero, 1) for part in (self.b.radio, self.b.touch) for t, p in part.packets
                     if p.hex(" ").startswith(text)), None)

    def reports(self):
        return [p for p in self.sent() if p.startswith("a1")]

    def pins(self, names):
        out = []
        for name in names.split():
            port, pin = self.ports[name[0]], int(name[1:])
            mode, pull = port.moder >> 2 * pin & 3, port.pupdr >> 2 * pin & 3
            kind = ["in", "out", f"af{port.af(pin)}", "analog"][mode]
            if mode == 1:
                kind = ("od" if port.otyper >> pin & 1 else "out") + (" high" if port.odr >> pin & 1 else " low")
            out.append(f"{name} {kind}{['', ' up', ' down'][pull]}")
        return out

    def edges(self):
        """Armed pins: {pin: edge}."""
        r, out = self.m.exti.r, {}
        for n in range(16):
            if r.get("IMR", 0) >> n & 1:
                port = "ABCD"[self.m.exti.line_port(n)]
                rise, fall = r.get("RTSR", 0) >> n & 1, r.get("FTSR", 0) >> n & 1
                out[f"{port}{n}"] = {(1, 1): "both", (1, 0): "rising", (0, 1): "falling", (0, 0): "none"}[rise, fall]
        return out

    def registers(self):
        """Clock and power registers as an outsider can read them."""
        rcc = self.m.blocks[0x40010C00 >> 10].r
        return {"APB1ENR": rcc.get("APB1ENR", 0), "APB2ENR": rcc.get("APB2ENR", 0), "MAINCLKSRC": rcc.get("MAINCLKSRC", 0),
                "SLEEPDEEP": self.m.scs[0xE000ED10] >> 2 & 1, "SysTick": self.m.systick["ctrl"] & 1}


class Results:
    def __init__(self, show):
        self.good, self.bad, self.show, self.lines = 0, 0, show, []

    def __call__(self, what, got, want):
        """want: a value, or (from, to) for a time in ms."""
        if isinstance(want, tuple) and len(want) == 2 and not isinstance(got, (tuple, list)) \
                and not isinstance(want[0], (str, bool)):
            ok = got is not None and want[0] <= got <= want[1]
            want = f"{want[0]} to {want[1]}"
        else:
            ok = got == want
        self.good += ok
        self.bad += not ok
        if self.show or not ok:
            self.lines.append(f"{'ok  ' if ok else 'FAIL'} {what}: {got}" + ("" if ok else f"   expected {want}"))


def scenario(function, k, show, out):
    """In a forked copy of the settled keyboard, so every run starts from the same state."""
    results = Results(show)
    k.results = results
    try:
        function(k, results)
        results(f"{function.__name__}: faults, registers without a model",
                ([*k.m.faults], [*k.m.unknown], [*k.run_.traps]), ([], [], []))
        if getattr(k, "checks_clocks", False):
            results(f"{function.__name__}: a block used while its clock is off",
                    [w for w in k.m.warnings if "clock is off" in w and w not in k.warned], [])
    except Exception:
        results.bad += 1
        results.lines.append(f"FAIL {function.__name__}: the script itself\n{traceback.format_exc()}")
    out.write(pickle.dumps((function.__name__, results.good, results.bad, results.lines)))


def forked(work):
    """work(pipe) in its own process. Returns (pid, pipe to read)."""
    sys.stdout.flush()
    read, write = os.pipe()
    pid = os.fork()
    if not pid:
        code = 1
        try:
            os.close(read)
            with os.fdopen(write, "wb") as out:
                work(out)
            code = 0
        finally:
            os._exit(code)
    os.close(write)
    return pid, os.fdopen(read, "rb")


def group(make, wanted, show, slots, out):
    """One keyboard is started (make()), then copied for each run. `slots` is a pipe with one byte for each process that
    may work: at most that many run at the same time."""
    take, give = slots
    os.read(take, 1)
    k = make().settle()
    os.write(give, b"x")
    waiting, running = list(wanted), {}
    while waiting or running:
        if waiting and (not running or select.select([take], [], [], 0)[0]):
            os.read(take, 1)
            function = waiting.pop(0)
            pid, pipe = forked(lambda o: scenario(function, k, show, o))
            running[pid] = function, pipe
            continue
        pid, _ = os.wait()
        os.write(give, b"x")
        function, pipe = running.pop(pid)
        text = pipe.read()
        pickle.dump(pickle.loads(text) if text else (function.__name__, 0, 1, [f"FAIL {function.__name__}: died"]), out)
        out.flush()


def run_groups(spec, show=False, workers=2):
    """spec: {name: (make, [functions])}. Runs every group, at most `workers` processes at work. Prints each scenario's
    result. Returns (good, bad)."""
    jobs, slots = [], os.pipe()
    os.write(slots[1], b"x" * workers)
    for name, (make, functions) in spec.items():
        if functions:
            jobs.append((len(functions), *forked(lambda o, m=make, f=functions: group(m, f, show, slots, o))))
    good = bad = 0
    for count, pid, pipe in jobs:
        for _ in range(count):
            try:
                name, g, b, lines = pickle.load(pipe)
            except EOFError:
                print("FAIL: a keyboard didn't start, or a run died")
                bad += 1
                break
            good, bad = good + g, bad + b
            print(f"== {name}: {g} of {g + b}", *lines, sep="\n", flush=True)
        os.waitpid(pid, 0)
    return good, bad
