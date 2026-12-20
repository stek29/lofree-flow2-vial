#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Start the complete firmware in an emulator and check that it works. Never touches the keyboard. What the result means, and what is
made up: README.md.

  tools/emulate.sh                          all scenarios, on the last build
  tools/emulate.sh start key                only these
  tools/emulate.sh --elf fw.elf sleep       another build
"""
import argparse
import concurrent.futures
import hashlib
import os
import pathlib
import random
import re
import struct
import sys
import time
import traceback

HERE = pathlib.Path(__file__).parent
sys.path.insert(0, str(HERE))
if __name__ == "__main__":
    sys.modules.setdefault("run", sys.modules[__name__])      # rig.py and sleep.py import this file as `run`
from unicorn import arm_const                                               # noqa: E402

from board import Board, SpiFlash                                           # noqa: E402
import machine                                                              # noqa: E402
from machine import FLASH, RAM, RAM_SIZE, ROM_ENTRY, ROM_SP                 # noqa: E402

ELF = HERE.parents[1] / "build/flow2_68_vial.elf"
KEPT = HERE.parents[1] / "build/emulator"       # settings flashes, kept for the next run
MAGIC = 0xDEADBEEF
ESC, LSHIFT, FN, KEY_A, ENTER = (0, 0), (3, 0), (4, 10), (2, 1), (2, 13)        # row, column
USAGE_A = 0x04
VIA_EP = 2

# Start-up steps in order. A build with other names is fine: what isn't found is listed, not hidden.
STEPS = ["wb32_clock_init", "main", "halInit", "eeprom_driver_init", "spi_init", "wear_leveling_init",
         "init_usb_driver", "keyboard_init", "via_init", "matrix_init", "keyboard_post_init_kb", "md_init",
         "touch_bar_init"]
LOOP = ["housekeeping_task", "keyboard_task"]
BUSY_WAIT = "spi_flash_wait_while_busy_multiplier"
TRAPS = ["chSysHalt", "_unhandled_exception"]


def elf_symbols(path):
    data = path.read_bytes()
    assert data[:5] == b"\x7fELF\x01", f"{path} is not a 32-bit ELF file"
    start, size, count = *struct.unpack_from("<I", data, 32), *struct.unpack_from("<HH", data, 46)
    sections = [struct.unpack_from("<10I", data, start + i * size) for i in range(count)]
    out = {}
    for s in sections:
        if s[1] == 2:
            strings = sections[s[6]][4]
            for at in range(s[4], s[4] + s[5], 16):
                name, value, _, info = struct.unpack_from("<IIIB", data, at)
                if info & 15 in (0, 1, 2) and name:         # untyped, data, function
                    end = data.index(b"\0", strings + name)
                    out.setdefault(data[strings + name:end].decode(), value if info & 15 == 1 else value & ~1)
    return out


def elf_image(path):
    """Flash contents from the ELF's load segments, by load address."""
    data, image = path.read_bytes(), bytearray()
    start, size, count = *struct.unpack_from("<I", data, 28), *struct.unpack_from("<HH", data, 42)
    for i in range(count):
        kind, offset, _, address, length = struct.unpack_from("<5I", data, start + i * size)
        if kind == 1 and length and address >= FLASH:
            end = address - FLASH + length
            image = image.ljust(end, b"\0")
            image[end - length:end] = data[offset:offset + length]
    return bytes(image)


class Run:
    """One power-on of one board, with the checks made on it."""

    def __init__(self, image, symbols, skip_waits=False, **board):
        self.steps, self.traps, self.loops, self.worst, self.last = [], [], 0, 0.0, None
        self.image, self.symbols = image, symbols
        self.missing = [n for n in STEPS if n not in symbols]
        hooks = {}
        for name in STEPS:
            if name in symbols:
                hooks[symbols[name]] = lambda name=name: self.steps.append((self.m.ms, name))
        for name in TRAPS:
            if name in symbols:
                hooks[symbols[name]] = lambda name=name: self.traps.append((self.m.ms, name))
        loop = next((symbols[n] for n in LOOP if n in symbols), None)
        if loop is None:
            raise SystemExit(f"none of {LOOP} is in the symbols: can't tell when the main loop runs")
        hooks[loop] = self._loop
        self.waits = self.skipped = 0
        if skip_waits:
            name = next((n for n in (BUSY_WAIT, "spi_flash_wait_while_busy") if n in symbols), None)
            if name:
                hooks[symbols[name]] = self._skip_wait
        self.checks = []
        self.board = Board(image, hooks, **board)
        self.m, self.host = self.board.m, self.board.host

    def _loop(self):
        if self.last is not None:
            self.worst = max(self.worst, self.m.ms - self.last)
        self.last = self.m.ms
        self.loops += 1

    def _skip_wait(self):
        """SHORTCUT for a flash that is always busy: let two waits time out for real, then answer "timed out" at once."""
        self.waits += 1
        if self.waits > 2:
            self.skipped += 1
            self.m.mu.reg_write(arm_const.UC_ARM_REG_R0, 0xFFFFFFFE)
            self.m.mu.reg_write(arm_const.UC_ARM_REG_PC, self.m.mu.reg_read(arm_const.UC_ARM_REG_LR))

    def check(self, what, ok, detail=""):
        self.checks.append((bool(ok), what, str(detail)))
        return bool(ok)

    # ---- things every scenario does ---------------------------------------------------------
    def start(self, limit, settle=150):
        """From power-on until the main loop has run steadily for `settle` ms."""
        m = self.m
        m.run(limit, until=lambda: self.loops >= 1)
        if m.tick_first:
            self.ticks_agree("from SysTick on to the main loop", m.tick_first)
        if not self.check("reaches the main loop", self.loops, f"after {m.ms:.0f} ms" if self.loops else self.where()):
            return False
        self.first_loop, self.worst = m.ms, 0.0
        before, mark = self.loops, m.tick_mark()
        m.run(settle)
        rounds = self.loops - before
        self.ticks_agree("in steady running", mark)
        return self.check(f"main loop keeps running for {settle} ms", rounds > 50 and not m.ended,
                          f"{rounds} rounds, longest pause {self.worst:.1f} ms")

    def ticks_agree(self, what, mark):
        """The firmware's clock ticks must agree with chip time within 1 %: a harness that loses ticks makes
        every time in the output wrong."""
        taken, due = self.m.tick_check(mark)
        return self.check(f"clock ticks agree with chip time, {what}", due > 100 and abs(taken / due - 1) < 0.01,
                          f"{taken} ticks for {due:.0f} due ({taken / due * 100 if due else 0:.1f} %)")

    def where(self):
        m = self.m
        return m.ended or f"still at {m.pc:08x} after {m.ms:.0f} ms, last step {self.steps[-1][1] if self.steps else '-'}"

    def usb_up(self, limit=600):
        self.m.run(limit, until=lambda: self.host.configured)
        return self.check("USB: the host sets the keyboard up", self.host.configured, self.host.failed or "")

    def type_a(self):
        """Press and release A, look for it in what the host receives."""
        def seen(down, since):
            return next((r for r in self.host.reports[since:] if r[1] != VIA_EP and (USAGE_A in self.usages(r)) == down),
                        None)
        mark = self.m.tick_mark()
        for down, text in ((True, "pressed"), (False, "released")):
            since, pressed_at = len(self.host.reports), self.m.ms
            (self.board.pressed.add if down else self.board.pressed.discard)(KEY_A)
            self.m.run(60, until=lambda: seen(down, since))
            report = seen(down, since)
            if not self.check(f"key A {text}: the host gets the report", report,
                              f"endpoint {report[1]}: {report[2].hex(' ')}, {report[0] - pressed_at:.1f} ms after"
                              if report else f"{len(self.host.reports) - since} other reports"):
                return False
        return self.ticks_agree("while typing", mark)

    @staticmethod
    def usages(report):
        """Key usages in a boot report (8 bytes) or an NKRO bitmap report (ID 6)."""
        _, ep, data = report
        if ep == VIA_EP or not data:
            return set()
        if len(data) == 8:
            return {u for u in data[2:] if u}
        if data[0] == 6:
            return {i * 8 + b for i, byte in enumerate(data[2:]) for b in range(8) if byte >> b & 1}
        return set()

    def into_rom(self, route, limit=1500):
        """The firmware must set the flag, restart, and jump to the ROM with the chip as a reset leaves it."""
        m, resets = self.m, len(self.m.resets)
        m.run(limit)
        later = m.resets[resets:]
        ok = self.check(f"{route}: restarts with the flag {MAGIC:08X} in the last RAM word",
                        later and later[0][1:] == ("software", MAGIC), later[0][1:] if later else self.where())
        in_rom = (m.ended or "").startswith("in the ROM")
        ok &= self.check(f"{route}: jumps to the address in the ROM's start vector", in_rom and m.pc == ROM_ENTRY,
                         self.where())
        if in_rom:
            sp, control, primask = (m.mu.reg_read(r) for r in (
                arm_const.UC_ARM_REG_SP, arm_const.UC_ARM_REG_CONTROL, arm_const.UC_ARM_REG_PRIMASK))
            ok &= self.check(f"{route}: stack from the ROM's vector, main stack, interrupts on, flag cleared",
                             sp == ROM_SP and not control and not primask
                             and not any(m.mu.mem_read(RAM + RAM_SIZE - 4, 4)),
                             f"sp {sp:08x} control {control} primask {primask}")
            ok &= self.check(f"{route}: no clock, pin or USB register touched between restart and ROM",
                             not [b for b in m.touched if b != "core"], sorted(m.touched))
        return ok

    # ---- VIA and Vial over the emulated USB -----------------------------------------------------
    def via(self, data, limit=300):
        """Send one 32-byte VIA or Vial request and return the answer, or None."""
        since = len(self.host.reports)

        def reply():
            return next((r[2] for r in self.host.reports[since:] if r[1] == VIA_EP), None)
        self.host.send(VIA_EP, bytes(data).ljust(32, b"\0"))
        self.m.run(limit, until=reply)
        return reply()

    def vial_keys(self):
        """The keys Vial wants held to unlock, as the keyboard says it (the way Vial's program asks), or None."""
        answer = self.via([0xFE, 0x05])
        if not answer or answer[0] > 1:     # a keyboard without Vial answers 0xFF: command unknown
            return None
        pairs = [(answer[i], answer[i + 1]) for i in range(2, 32, 2) if answer[i] != 0xFF]
        return answer[0], answer[1], pairs

    def vial_unlock(self, keys=None, poll_ms=120, limit_ms=12000):
        """Unlock as Vial's program does: start, then poll while the keys are held. Needs 50 polls more than 100 ms
        apart with every key down, so about 5 s of chip time. Returns the last poll answer."""
        keys = self.vial_keys()[2] if keys is None else keys
        self.via([0xFE, 0x06])
        self.board.pressed |= set(keys)
        answer, until = None, self.m.ms + limit_ms
        while self.m.ms < until and not self.m.ended:
            answer = self.via([0xFE, 0x07])
            if not answer or answer[0] == 1:
                break
            self.m.run(poll_ms)
        self.board.pressed -= set(keys)
        return answer

    def keep_settings(self):
        """The settings flash must be exactly as it was at power-on."""
        flash = self.board.flash
        return self.check("the settings flash is untouched", bytes(flash.data) == self.flash_before
                          and not flash.erases and not flash.programs,
                          f"{flash.erases} erases, {flash.programs} writes")

    def dfu_by_keys(self):
        """Fn, then Left Shift, then Esc, as a person would."""
        for key in (FN, LSHIFT, ESC):
            self.board.pressed.add(key)
            self.m.run(30, until=lambda: bool(self.m.ended))
        return self.into_rom("Fn+LShift+Esc")


# ---- scenarios ---------------------------------------------------------------------------------
def start(run):
    """Reset to the main loop, with settings from an earlier start."""
    if run.start(1500):
        run.usb_up()


def key(run):
    """A key on the matrix gives a report over USB."""
    if run.start(1500) and run.usb_up():
        run.type_a()


def dfu_keys(run):
    """DFU by Fn + Left Shift + Esc."""
    if run.start(1500):
        run.dfu_by_keys()


def damaged(run):
    """Settings flash empty or not working: it must still start, type, and enter DFU by the keys."""
    if run.start(6000) and run.usb_up():
        run.type_a()
        run.dfu_by_keys()


def silent(run):
    """Radio and touch bar never answer. Also types and enters DFU."""
    if run.start(1500) and run.usb_up():
        run.type_a()
        run.dfu_by_keys()


def wireless(run):
    """The same key with the slider on wireless and no cable: the report goes to the radio."""
    if not run.start(1500):
        return
    board = run.board
    board.pressed.add(KEY_A)
    since = len(board.radio.packets)

    def typed():
        return next((p for _, p in board.radio.packets[since:] if 0xA1 <= p[0] <= 0xA4 and any(p[1:-1])), None)
    run.m.run(100, until=typed)
    run.check("key A pressed: the radio gets a key packet", typed(), (typed() or b"").hex(" "))


def esc_held(run):
    """Esc held from power-on: the image goes to the bootloader, and leaves the saved settings alone."""
    run.into_rom("Esc held at power-on")
    run.keep_settings()


def esc_normal(run):
    """No key, or another key of column 0 or row 0, held from power-on: starts, types, no bootloader."""
    if run.start(1500) and run.usb_up():
        run.type_a()
    run.check("no restart, no jump to the ROM", len(run.m.resets) == 1 and not run.m.ended, run.where())


def vial_dfu(run):
    """Vial's way to DFU: unlock with Esc + Enter held, then command 0B."""
    if not (run.start(1500) and run.usb_up()):
        return
    status = run.vial_keys()
    if not run.check("Vial answers its unlock query, locked at power-on", status and status[0] == 0, status):
        return
    run.check("the unlock keys are Esc and Enter", sorted(status[2]) == sorted([ESC, ENTER]), status[2])
    answer = run.vial_unlock(status[2])
    if not run.check("unlocked after holding the keys", answer and answer[0] == 1, answer and answer[:3].hex(" ")):
        return
    answer = run.via([0x0B])
    run.check("command 0B is answered", answer and answer[0] == 0x0B, answer and answer[:4].hex(" "))
    run.into_rom("Vial 0B after unlock", limit=1000)


def vial_refused(run):
    """Vial's command 0B without the unlock does nothing, also with only Esc held, and with the unlock under way."""
    if not (run.start(1500) and run.usb_up()):
        return
    status = run.vial_keys()
    if not run.check("Vial answers its unlock query, locked at power-on", status and status[0] == 0, status):
        return
    for text, setup in (("locked", lambda: None),
                        ("unlock started, only Esc held", lambda: (run.via([0xFE, 0x06]), run.board.pressed.add(ESC)))):
        setup()
        loops, resets = run.loops, len(run.m.resets)
        answer = run.via([0x0B])
        run.m.run(400 if text == "locked" else 1500)
        run.check(f"0B refused, {text}", len(run.m.resets) == resets and not run.m.ended and run.loops > loops,
                  f"answer {answer[:3].hex(' ') if answer else None}, {len(run.m.resets) - resets} restarts, {run.where()}")
        if text != "locked":
            poll = run.via([0xFE, 0x07])
            run.check("still locked", poll and poll[0] == 0, poll and poll[:3].hex(" "))
    run.board.pressed.discard(ESC)


SCENARIOS = {
    "start": (start, {}), "key": (key, {}), "dfu-keys": (dfu_keys, {}),
    "flash-empty": (damaged, {"mode": None}), "flash-ff": (damaged, {"mode": "ff", "skip_waits": True}),
    "flash-00": (damaged, {"mode": "00"}), "flash-noise": (damaged, {"mode": "noise"}),
    "key-wireless": (wireless, {"slider": "wireless", "cable": False, "radio_link": True}),
    "silent": (silent, {"radio_silent": True, "touch_silent": True}),
    "dfu-vial": (vial_dfu, {}), "dfu-vial-locked": (vial_refused, {}), "esc-held": (esc_held, {"keys": [ESC]}),
}
SCENARIOS["esc-none"] = (esc_normal, {})
for _r in range(5):
    for _c in range(15):
        if (_r, _c) != ESC and (_r == 0 or _c == 0):
            SCENARIOS[f"esc-key-{_r}-{_c}"] = (esc_normal, {"keys": [(_r, _c)]})
for _step in STEPS:
    for _how in ("hang", "crash"):
        SCENARIOS[f"esc-{_how}-{_step}"] = (esc_held, {"keys": [ESC], "patch": (_step, _how)})
SCENARIOS["esc-flash-ff"] = (esc_held, {"keys": [ESC], "mode": "ff"})
HARM = {"nodfu": "Fn, Left Shift and Esc removed from every layer", "nokeys": "every key of every layer removed",
        "random": "random key codes everywhere"}
for _h in HARM:
    SCENARIOS[f"esc-settings-{_h}"] = (esc_held, {"keys": [ESC], "harm": _h})
SLEEP_NAMES = ["sleep-" + n for n in (
    "idle", "key-wakes", "touch-wakes", "byte", "cable-wakes", "asleep-wired", "dark", "off", "off-cable", "flick",
    "cable-early", "start-off", "waiting", "gives-up", "lit", "plug-in", "plug-in-off", "serial-loss", "usb-idle",
    "usb-off", "usb-off-on", "usb-sleep", "low", "usb-low", "second-sleep", "backlight-on")]
GROUPS = {"sleep": SLEEP_NAMES, "esc": [n for n in SCENARIOS if n.startswith("esc-")],
          "vial": ["dfu-vial", "dfu-vial-locked"], "all": [*SCENARIOS, *SLEEP_NAMES]}
PATCHES = {"hang": b"\xfe\xe7", "crash": b"\x00\xde"}      # b .  and  udf


# Faults the harness must notice. Each is run as "start" and has to FAIL with the given words in the output.
# name: (what to do, words)
FAULTS = {
    "hang in via_init": (("patch", "via_init", b"\xfe\xe7"), "still at"),
    "crash in matrix_init": (("patch", "matrix_init", b"\x00\xde"), "Invalid instruction"),
    "crystal never ready": (("clock", "hse_works"), "still at"),
    "PLL never ready": (("clock", "pll_works"), "still at"),
    "interrupts looked at too rarely": (("slice", 500), "clock ticks"),
}


def run_fault(name, image, symbols, cpu_limit):
    """Put one fault in and see whether the start is reported as failed."""
    (how, what, *code), words = FAULTS[name]
    if how == "patch":
        at = symbols[what] - FLASH
        image = image[:at] + code[0] + image[at + len(code[0]):]
    run = Run(image, symbols, flash=SpiFlash(mode="00"))
    run.m.cpu_limit = time.process_time() + cpu_limit
    if how == "clock":
        setattr(run.board.analog, what, False)
    if how == "slice":      # the harness's own fault: look at held-back interrupts only every 500 steps again
        machine.HELD_SLICE, kept = what, machine.HELD_SLICE
        run.start(1500)
        machine.HELD_SLICE = kept
        ok, text = all(good for good, _, _ in run.checks), "; ".join(f"{w}: {d}" for g, w, d in run.checks if not g)
    else:
        ok = run.start(400)
        text = f"{run.where()}; {len(run.m.resets) - 1} restarts; faults: {[f[1] for f in run.m.faults[:1]]}"
    good = not ok and words in text
    return good, f"== {name}: {'noticed' if good else 'NOT NOTICED'} ==   {text}"


def subject(elf):
    if not elf.exists():
        raise SystemExit(f"{elf} isn't there, run tools/build.sh")
    return elf_image(elf), elf_symbols(elf)


def settings_file(image):
    """Where the settings from the first start are kept. Keyed by the image and by this harness's own code."""
    key = hashlib.sha256(image)
    for part in [*sorted(HERE.glob("*.py")), *sorted((HERE / "native").glob("*.[ch]"))]:
        key.update(part.read_bytes())
    return KEPT / f"settings-{key.hexdigest()[:16]}.bin"


def harm_file(image, variant):
    return settings_file(image).with_suffix(f".{variant}.bin")


def make_harm(image, symbols, cpu_limit):
    """Valid settings that do harm, made through VIA like a user would, so that whatever the format is, the image
    itself writes it: a keymap without the DFU keys, without any keys, or with random ones. One start of the image,
    unlocked first if it is a Vial build. Saves the settings flash after each change."""
    run = Run(image, symbols, flash=SpiFlash(settings_file(image).read_bytes()))
    run.m.cpu_limit = time.process_time() + cpu_limit
    if not (run.start(1500) and run.usb_up()):
        raise SystemExit("the image doesn't start with its own settings: " + run.where())
    if run.vial_keys():
        answer = run.vial_unlock()
        if not answer or answer[0] != 1:
            raise SystemExit("could not unlock to change the keymap")
    layers = run.via([0x11])[1]
    size, rows, cols = layers * 5 * 15 * 2, 5, 15

    def read():
        data = bytearray()
        for at in range(0, size, 28):
            data += run.via([0x12, at >> 8, at & 255, min(28, size - at)])[4:4 + min(28, size - at)]
        return bytes(data)

    def write(data):
        for at in range(0, size, 28):
            chunk = data[at:at + 28]
            run.via([0x13, at >> 8, at & 255, len(chunk), *chunk])
        run.m.run(300)
        assert read() == data, "the new keymap is not what was written"
    before = read()
    nodfu = bytearray(before)
    for layer in range(layers):
        for row, col in (ESC, LSHIFT, FN):
            at = ((layer * rows + row) * cols + col) * 2
            nodfu[at:at + 2] = b"\0\0"
    noise = random.Random(5)
    versions = {"nodfu": bytes(nodfu), "random": b"".join(struct.pack(">H", noise.randrange(4, 0xE8))
                                                          for _ in range(size // 2)), "nokeys": bytes(size)}
    for name, data in versions.items():
        write(data)
        harm_file(image, name).write_bytes(run.board.flash.data)
    return f"made {', '.join(versions)} from {layers} layers, {len(run.board.flash.data)} bytes of settings"


def run_one(name, image, symbols, cpu_limit):
    """Runs in its own process. Returns the text and whether all checks passed."""
    cpu = time.process_time()
    function, options = SCENARIOS[name]
    options = dict(options)
    prepared = settings_file(image)
    keys, patch, harm = options.pop("keys", ()), options.pop("patch", None), options.pop("harm", None)
    if "mode" in options:
        mode = options.pop("mode")
        options["flash"] = SpiFlash(mode=mode or "ok")
    elif harm:
        options["flash"] = SpiFlash(harm_file(image, harm).read_bytes())
    else:
        options["flash"] = SpiFlash(prepared.read_bytes())
    if patch:       # a hang or a crash at the start of a start-up step
        step, how = patch
        if step not in symbols:
            return False, f"== {name}: FAIL ==   the image has no symbol {step}, so the fault can't be put in"
        at = symbols[step] - FLASH
        image = image[:at] + PATCHES[how] + image[at + len(PATCHES[how]):]
    run = Run(image, symbols, **options)
    run.board.pressed |= set(keys)
    run.flash_before = bytes(run.board.flash.data)
    run.m.cpu_limit = cpu + cpu_limit
    if name == "flash-empty":       # keep the settings as they are in the main loop, before DFU restarts it
        after_start = run.usb_up

        def usb_up(*a):
            prepared.write_bytes(run.board.flash.data)
            return after_start(*a)
        run.usb_up = usb_up
    try:
        function(run)
    except Exception:       # a fault in the harness is a failed scenario, not a lost one
        run.check("the harness itself works", False, traceback.format_exc().strip().replace("\n", "\n       "))
    m = run.m
    run.check("no fault, halt or unexpected restart", not m.faults and not run.traps and len(m.resets) <= 2
              and (len(m.resets) == 1 or m.resets[1][2] == MAGIC),
              (lambda w: f"{w[:3]} and {len(w) - 3} more" if len(w) > 3 else w or "")([*m.faults, *run.traps]))
    run.check("every register it used is modelled or on the list of harmless ones", not m.unknown,
              ", ".join(m.unknown) if m.unknown else "")
    good = all(ok for ok, _, _ in run.checks)
    out = [f"== {name}: {'PASS' if good else 'FAIL'} ==   {function.__doc__.strip()}"]
    out += [f"  {'ok  ' if ok else 'FAIL'} {what}{': ' + detail if detail else ''}" for ok, what, detail in run.checks]
    steps = {}
    for ms, step in run.steps:
        steps.setdefault(step, ms)
    out.append("  steps (ms): " + ", ".join(f"{step} {ms:.1f}" for step, ms in steps.items()))
    if run.missing:
        out.append("  not in the symbols, so not watched: " + ", ".join(run.missing))
    out += [f"  {ms:9.1f} ms  {text}" for ms, text in m.log]
    out.append(f"  SPI flash: {run.board.flash.erases} erases, {run.board.flash.programs} writes; "
               f"radio got {len(run.board.radio.packets)} packets, touch bar {len(run.board.touch.packets)}")
    if run.skipped:
        out.append(f"  SHORTCUT: {run.skipped} waits for the busy flash cut short. The driver's limit is 1 s each, "
                   f"so the real run would take about {run.skipped / 60:.0f} minutes longer")
    for title, counter in (("made up, and read by the firmware", m.fakes), ("NOT MODELLED", m.unknown),
                           ("odd, the real chip may differ", m.warnings)):
        out += [f"  {title}: {what} ({n}x)" for what, n in counter.items()]
    out.append(f"  {m.ms:.0f} ms of chip time, {m.instructions / 1e6:.1f} M instructions, "
               f"{time.process_time() - cpu:.0f} s of CPU")
    return good, "\n".join(out)


def report_names(symbols, source):
    """Say which start-up steps the image has names for. A step without a name isn't watched and can't get a fault."""
    have = [n for n in STEPS if n in symbols]
    lost = [n for n in STEPS if n not in symbols]
    print(f"names: {len(symbols)} symbols from {source}")
    print(f"start-up steps with a name: {', '.join(have) or 'none'}")
    if lost:
        print(f"FAIL: no name for {', '.join(lost)}. Such a step isn't watched, and no fault is put in at it. The function "
              f"was inlined, removed or renamed: change STEPS in run.py")
    return not lost


def expand(names, symbols, check_after):
    """Groups to scenarios. In `esc`, hang and crash only at the steps after the Esc check that the image has names for."""
    out = []
    for name in names:
        for one in GROUPS.get(name, [name]):
            step = next((s for s in STEPS if one.endswith("-" + s) and one.split("-")[1] in PATCHES), None)
            if name in GROUPS and step and (step not in symbols or STEPS.index(step) <= STEPS.index(check_after)):
                continue
            if one not in out:
                out.append(one)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("scenario", nargs="*", help=", ".join(SCENARIOS) + ", " + ", ".join(SLEEP_NAMES) + ". Groups: " + ", ".join(GROUPS))
    parser.add_argument("--elf", type=pathlib.Path, default=ELF, help="the build to run (build/flow2_68_vial.elf)")
    parser.add_argument("--jobs", type=int, default=os.cpu_count(), help="scenarios at the same time (one for each processor)")
    parser.add_argument("--self-test", action="store_true", help="put faults in and check that they are noticed")
    parser.add_argument("--show-ok", action="store_true", help="in the sleep scenarios, print the checks that pass too")
    parser.add_argument("--limit", type=int, default=240, help="CPU seconds for each scenario (240)")
    parser.add_argument("--check-after", default="main", choices=STEPS,
                        help="the step after which the Esc check is in. Group esc puts hangs and crashes at the steps "
                             "after it (main)")
    args = parser.parse_args()
    bad = [n for n in args.scenario if n not in SCENARIOS and n not in GROUPS and n not in SLEEP_NAMES]
    if bad:
        parser.error(f"unknown scenario {', '.join(bad)}")
    image, symbols = subject(args.elf)
    print(f"image: {len(image)} bytes, sha256 {hashlib.sha256(image).hexdigest()[:16]}")
    print("in every run: code timing is an estimate, the ROM bootloader is an endless loop, SPI takes no time")
    named = report_names(symbols, args.elf)
    KEPT.mkdir(parents=True, exist_ok=True)
    names = expand(args.scenario or ["all"], symbols, args.check_after)
    sleeping = [n for n in names if n in SLEEP_NAMES]
    names = [n for n in names if n not in SLEEP_NAMES]
    results = []

    def show(result):
        results.append(result[0])
        print("\n" + result[1], flush=True)
    if args.self_test:
        with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
            for job in [pool.submit(run_fault, name, image, symbols, args.limit) for name in FAULTS]:
                show(job.result())
        import sleep as sleeper
        if not settings_file(image).exists():
            run_one("flash-empty", image, symbols, args.limit)
        print("\nsleep faults, in a settled keyboard")
        lines, noticed = sleeper.run_faults(image, symbols, settings_file(image).read_bytes(), args.jobs)
        print(*lines, sep="\n")
        print(f"\n{sum(results)} of {len(results)} start-up faults noticed; sleep faults: {'both' if noticed else 'NOT all'} noticed")
        results.append(noticed)
        sys.exit(0 if all(results) else 1)
    needs_settings = any("mode" not in SCENARIOS[n][1] for n in names)
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        if needs_settings and not settings_file(image).exists():
            if "flash-empty" not in names:
                print("first start on an empty flash, to make settings for the others")
            else:
                names.remove("flash-empty")
            show(pool.submit(run_one, "flash-empty", image, symbols, args.limit).result())
            if not settings_file(image).exists():
                raise SystemExit("the first start made no settings, so the other scenarios can't run")
        if any(SCENARIOS[n][1].get("harm") for n in names) and not all(harm_file(image, h).exists() for h in HARM):
            print("making the harmful settings (one start, unlocked first if it is Vial)")
            print(pool.submit(make_harm, image, symbols, args.limit).result())
        jobs = [pool.submit(run_one, n, image, symbols, args.limit) for n in names]
        for job in concurrent.futures.as_completed(jobs):
            show(job.result())
    if sleeping:
        import rig
        import sleep as sleeper
        if not settings_file(image).exists():
            show(run_one("flash-empty", image, symbols, args.limit))
        print("\nsleep scenarios (wake-up checks from outside; each starts from one settled keyboard)", flush=True)
        good, bad = rig.run_groups(sleeper.spec(image, symbols, settings_file(image).read_bytes(), sleeping), args.show_ok, args.jobs)
        print(f"sleep: {good} of {good + bad} checks passed")
        results.append(not bad and bool(good))
    print(f"\n{sum(results)} of {len(results)} scenarios passed" + (" (the sleep scenarios count as one)" if sleeping else ""))
    sys.exit(0 if all(results) and named else 1)


if __name__ == "__main__":
    main()
