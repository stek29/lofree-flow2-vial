#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare the processor in native/cpu.c with Unicorn, one instruction at a time: the same registers and memory before, the
same after? The instructions are every one that the given images contain, and random ones. Exit 0 only if all agree.

  tools/emulate.sh --check-cpu [--elf fw.elf ...] [--random 200000] [--seed 1]

Left out: instructions whose result the manual leaves open (PC or SP where they aren't allowed, the same register twice),
and those that only make sense in the whole machine (SVC, BKPT, WFI, MSR, MRS, CPS), which the scenarios cover.
"""
import argparse
import ctypes
import pathlib
import random
import struct
import sys
from collections import Counter

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from unicorn import UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, UC_PROT_EXEC, UC_PROT_READ, Uc, UcError  # noqa: E402
from unicorn import arm_const as A                                              # noqa: E402

import run as harness                                                           # noqa: E402
from machine import FLASH, FLASH_SIZE, RAM, RAM_SIZE, Machine                   # noqa: E402
from native import LIB                                                          # noqa: E402

REGISTERS = [*(getattr(A, f"UC_ARM_REG_R{i}") for i in range(13)), A.UC_ARM_REG_SP, A.UC_ARM_REG_LR]
SLOT = 16               # bytes of flash for one test


def left_out(h, w):
    """Nothing to compare here. h: first halfword, w: second."""
    if h < 0xE800:
        return (h >> 8 in (0xBE, 0xDF) or h & 0xFFE8 == 0xB660 or h & 0xFFE0 == 0xB640 or h & 0xFF00 == 0xBF00                  # system, SETEND, hints, IT
                or h & 0xFF00 == 0x4700 and (h & 7 or h >> 3 & 15 == 15)                                # BX with junk, BLX PC
                or h & 0xFC00 == 0x4400 and h & 0xFF00 != 0x4700 and 13 in (h >> 3 & 15, h & 7 | h >> 4 & 8)
                or h & 0xFF00 == 0x4400 and h & 0x87 == 0x87 and h >> 3 & 15 == 15                      # ADD PC, PC
                or h & 0xFF00 == 0x4500 and (15 in (h >> 3 & 15, h & 7 | h >> 4 & 8) or h & 0xC0 == 0)
                or h & 0xF600 == 0xB400 and not h & 0x1FF                                               # empty lists
                or h & 0xF000 == 0xC000 and (not h & 0xFF or not h & 0x800 and h >> (h >> 8 & 7) & 1))
    n, t, d, m = h & 15, w >> 12, w >> 8 & 15, w & 15
    bad = {13, 15}
    if h & 0xEC00 == 0xEC00 or h & 0xFF10 == 0xF910 or h & 0xFFF0 in (0xF990, 0xF9B0) and t == 15:
        return True                                         # coprocessors, hints
    if h & 0xFE40 == 0xE800:                                # LDM, STM
        load, lst = h >> 4 & 1, w
        return (n in bad and n != 13 or bin(lst).count("1") < 2 or lst >> 13 & 1 or not load and lst >> 15 or h & 0x20 and lst >> n & 1
                or lst >> 14 == 3 or h >> 7 & 3 in (0, 3))
    if h & 0xFE40 == 0xE840:
        if h & 0x120:                                       # LDRD, STRD
            return t in bad or d in bad or t == d and h >> 4 & 1 or h & 0x20 and n in (t, d) or n == 15
        return not (h & 0xFFF0 == 0xE8D0 and w & 0xFFE0 == 0xF000 and m not in bad and n != 13)     # TBB, TBH; exclusive: below
    if h & 0xFE00 == 0xEA00 or h & 0xFA00 == 0xF000 and not w & 0x8000:
        op, s, test = h >> 5 & 15, h >> 4 & 1, h >> 5 & 15 in (0, 4, 8, 13)
        shifted = h & 0xFE00 == 0xEA00
        return (d in bad and not (d == 15 and s and test) or n in bad and not (n == 15 and op in (2, 3)) or shifted and m in bad
                or shifted and w & 0x8000 or op in (5, 6, 7, 9, 12, 15) or n == 13)
    if h & 0xFA00 == 0xF200 and not w & 0x8000:
        op = h >> 4 & 31
        if op in (0, 10):
            return d in bad or n == 13
        if op in (4, 12):
            return d in bad
        sat = op in (16, 18, 24, 26)
        return (d in bad or n == 13 or n == 15 and op != 22 or bool(h & 0x400) or bool(w & 0x20) or op & 1 or op in (2, 6, 8, 14, 30)
                or sat and op & 2 and not w & 0x70C0
                or op in (20, 28) and (w >> 10 & 0x1C | w >> 6 & 3) + (w & 31) > 31 or op == 22 and w & 31 < (w >> 10 & 0x1C | w >> 6 & 3))
    if h & 0xF800 == 0xF000:
        return (w & 0x5000 == 0x4000 or not w & 0x5000 and h >> 7 & 7 == 7)         # system instructions
    if h & 0xFE00 == 0xF800:
        load, size, signed = h >> 4 & 1, h >> 5 & 3, h >> 8 & 1
        if size == 3 or signed and (not load or size == 2) or n == 15 and not load or t == 13 or t == 15 and (size != 2 or not load):
            return True
        if n == 15 or h & 0x80:
            return False
        if w & 0x800:
            back = w & 0x100 or not w & 0x400
            return not w & 0x500 or w & 0x700 == 0x600 or bool(back and n in (t, 13)) or w & 0x700 == 0x200
        return bool(w & 0x7C0) or m in bad
    if h & 0xFF00 == 0xFA00:
        a, b = h >> 4 & 15, w >> 4 & 15
        if t != 15 or d in bad or m in bad:
            return True
        if a < 8 and not b:
            return n in bad
        if b >= 8 and b < 12 and a in (0, 1, 4, 5):
            return n != 15
        return not (a == 9 and 8 <= b < 12 and n == m or a == 11 and b == 8 and n == m)
    if h & 0xFF80 == 0xFB00:
        return bool(h >> 4 & 7 or w >> 4 & 15 > 1 or {n, d, m} & bad or t == 13 or t == 15 and w & 0x10)
    if h & 0xFF80 == 0xFB80:
        what = h >> 4 & 7
        if what in (1, 3):
            return bool(w & 0xF0F0 != 0xF0F0 or {n, d, m} & bad)
        return bool(what in (5, 7) or w >> 4 & 15 or {n, m, t, d} & bad or t == d)
    return True


class Both:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.m = Machine(b"")
        self.m.reset()
        self.m._limit.value = 1e18
        self.mu = mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        mu.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_M3)
        for base in (FLASH, 0):
            mu.mem_map(base, FLASH_SIZE, UC_PROT_READ | UC_PROT_EXEC)
        mu.mem_map(RAM, RAM_SIZE)
        self.ram = self.r.randbytes(RAM_SIZE)
        self.bad, self.done, self.kinds = [], 0, Counter()

    def registers(self):
        """Mostly addresses in RAM and small numbers, so that loads and stores find something."""
        def one():
            kind = self.r.randrange(8)
            if kind < 4:
                return RAM + self.r.randrange(0x1100, RAM_SIZE - 0x1200) & (-4 if kind < 3 else -1)
            if kind < 6:
                return self.r.randrange(80)
            return self.r.choice([0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, self.r.getrandbits(32), self.r.getrandbits(32)])
        values = [one() for _ in range(15)]
        values[13] = RAM + self.r.randrange(0x400, RAM_SIZE // 4 - 0x400) * 4
        return values

    def batch(self, tests):
        """tests: (code, instructions to run)"""
        flash = bytearray(self.r.randbytes(FLASH_SIZE))
        for i, (code, _) in enumerate(tests):
            flash[i * SLOT:i * SLOT + SLOT] = (code + b"\xfe\xe7" * SLOT)[:SLOT]       # then an endless loop
        self.m.mu.mem_write(FLASH, flash)
        for base in (FLASH, 0):
            self.mu.mem_write(base, bytes(flash))
            self.mu.ctl_remove_cache(base, base + FLASH_SIZE)
        self.m.mu.mem_write(RAM, self.ram)
        self.mu.mem_write(RAM, self.ram)
        core, mu = self.m.core, self.mu
        ours = (ctypes.c_uint8 * RAM_SIZE)()
        for i, (code, count) in enumerate(tests):
            pc, values, flags = FLASH + i * SLOT, self.registers(), self.r.getrandbits(4) << 28
            for k, value in enumerate(values):
                LIB.core_reg_write(core, k, value)
                mu.reg_write(REGISTERS[k], value)
            LIB.core_reg_write(core, 16, flags | 1 << 24)
            mu.reg_write(A.UC_ARM_REG_XPSR, flags | 1 << 24)
            self.m.pc = pc
            before = self.m.instructions
            why = LIB.core_step(core, 1 if code[1] == 0xBF else count)
            fault = why == 4
            if self.m._touched.value or self.m.unknown or self.m._error.value:  # it met a register of the chip
                self.m._touched.value = self.m._error.value = 0
                self.m.unknown.clear()
                self.m.mu.mem_write(RAM, self.ram)
                mu.mem_write(RAM, self.ram)
                continue
            error = None
            try:
                if code[1] == 0xBF and count == 2:      # Unicorn doesn't count the IT instruction: on to the endless loop
                    mu.emu_start(pc | 1, pc + len(code), count=4)
                else:
                    mu.emu_start(pc | 1, 0xFFFFFFFE, count=count)
            except UcError as e:
                error = str(e)
            self.done += 1
            if fault or error:
                # a jump to nowhere: Unicorn complains at the jump, ours at the next instruction
                nowhere = not fault and ("FETCH" in error or "Unhandled" in error)
                # and it allows what the manual forbids: LDM, STM, LDRD, STRD at addresses that aren't a multiple of 4
                if bool(fault) != bool(error) and not nowhere and not (fault and LIB.core_fault_text(core).startswith(b"unaligned")):
                    self.note(code, f"ours {'faults' if fault else 'runs'}, Unicorn {error or 'runs'}", values)
                # what a faulting instruction has already stored may differ: start again from the same memory
                self.m.mu.mem_write(RAM, self.ram)
                mu.mem_write(RAM, self.ram)
                continue
            a = [LIB.core_reg_read(core, k) for k in range(16)] + [LIB.core_reg_read(core, 16) & 0xFE00FC00]
            b = [mu.reg_read(r) for r in REGISTERS] + [mu.reg_read(A.UC_ARM_REG_PC) & ~1, mu.reg_read(A.UC_ARM_REG_XPSR) & 0xFE00FC00]
            a[16] &= ~(1 << 27)                 # Q isn't modelled
            b[16] &= ~(1 << 27)
            if a != b or self.m.instructions - before != (1 if code[1] == 0xBF else count):     # IT takes no time
                self.note(code, "registers " + ", ".join(f"{n}: {x:08x} not {y:08x}" for n, (x, y) in enumerate(zip(a, b)) if x != y), values)
            LIB.core_mem_read(core, RAM, ctypes.cast(ours, ctypes.c_char_p), RAM_SIZE)
            theirs = mu.mem_read(RAM, RAM_SIZE)
            if bytes(ours) != bytes(theirs):
                self.note(code, "memory differs", values)
                self.m.mu.mem_write(RAM, bytes(theirs))

    def note(self, code, text, values):
        self.bad.append((code.hex(" ", 2), text, [f"{v:x}" for v in values]))

    def run(self, tests):
        size = FLASH_SIZE // SLOT - 1
        for at in range(0, len(tests), size):
            self.batch(tests[at:at + size])


def encodings(image):
    """Every instruction in an image, also the ones that are really data: both emulators must agree on those too."""
    out = set()
    for at in range(0, len(image) - 3, 2):
        h, w = struct.unpack_from("<HH", image, at)
        out.add((h, w if h >= 0xE800 else 0))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--elf", type=pathlib.Path, action="append", default=[])
    p.add_argument("--random", type=int, default=200000)
    p.add_argument("--seed", type=int, default=1)
    args = p.parse_args()
    r = random.Random(args.seed)
    codes = set()
    for elf in args.elf or [harness.ELF]:
        codes |= encodings(harness.elf_image(elf))
    print(f"{len(codes)} different instructions in the images")
    codes = sorted(codes)
    codes += [(r.choice([r.randrange(0xE800), r.randrange(0xE800, 0x10000), r.randrange(0xE800, 0x10000)]), r.getrandbits(16))
              for _ in range(args.random)]
    tests = []
    for h, w in codes:
        if left_out(h, w):
            continue
        code = struct.pack("<HH", h, w) if h >= 0xE800 else struct.pack("<H", h)
        tests.append((code, 1))
        branch = h < 0xE800 and (h >> 12 in (0xD, 0xE) or h >> 8 in (0x47, 0xB1, 0xB3, 0xB9, 0xBB, 0xBD) or h & 0xFF87 in (0x4487, 0x4687)) \
            or h & 0xF800 == 0xF000 and w & 0x8000 or h & 0xFFF0 == 0xE8D0 or h & 0xFE50 == 0xE810 and w >> 15 or h & 0xFF70 == 0xF850 and w >> 12 == 15
        if not branch and r.random() < 0.3:         # in an IT block: it must run or be skipped, and set no flags if it's short
            tests.append((struct.pack("<H", 0xBF08 | r.randrange(14) << 4) + code, 2))
    for _ in range(3000 if args.random else 0):     # exclusive load, then store, at the same or another place
        size, n, other = r.choice([(0xE850, 0xE840, 0x0F00), (0xE8D0, 0xE8C0, 0)]), r.randrange(4), r.randrange(4)
        if size[0] == 0xE850:
            tests.append((struct.pack("<4H", 0xE850 | n, 0x4F00, 0xE840 | other, 0x5600), 2))
        else:
            b = r.choice([0x40, 0x50])
            tests.append((struct.pack("<4H", 0xE8D0 | n, 0x4F0F | b, 0xE8C0 | other, 0x5F06 | b), 2))
    both = Both(args.seed)
    both.run(tests)
    for code, text, values in both.bad[:40]:
        print(f"DIFFERENT {code}: {text}\n    registers before: {' '.join(values)}")
    print(f"{both.done - len(both.bad)} of {both.done} agree")
    sys.exit(1 if both.bad else 0)


if __name__ == "__main__":
    main()
