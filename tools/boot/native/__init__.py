# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds the native core (core.c, cpu.c, blocks.c) when its source has changed, and loads it. Needs only a C compiler.

The library goes to build/ next to this file, with a hash of the source, the options and the compiler in its name, so a stale
one is never used. If it can't be built the harness stops: there is no slower way that would give other results.
"""
import ctypes
import hashlib
import os
import pathlib
import platform
import shutil
import subprocess
from ctypes import c_bool, c_char_p, c_double, c_int, c_uint8, c_uint32, c_uint64, c_void_p

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "build"
SOURCES = ["core.c", "cpu.c", "blocks.c"]
OPTIONS = ["-std=c11", "-O2", "-ffp-contract=off", "-fvisibility=hidden", "-fPIC", "-shared", "-Wall", "-Wextra"]
TYPES = {"double": c_double, "uint64_t": c_uint64, "uint32_t": c_uint32, "uint8_t": c_uint8}

READ = ctypes.CFUNCTYPE(c_uint32, c_uint32, c_uint32)
WRITE = ctypes.CFUNCTYPE(None, c_uint32, c_uint32, c_uint32)
REPORT = ctypes.CFUNCTYPE(None, c_uint32, c_uint32, c_uint32, c_uint32, c_void_p)
NOISE = ctypes.CFUNCTYPE(c_uint32)


class Python(ctypes.Structure):
    _fields_ = [("read", READ), ("write", WRITE), ("report", REPORT), ("noise", NOISE)]


FUNCTIONS = {       # name: (result, arguments after the core itself)
    "core_run": (c_int, []), "core_step": (c_int, [c_uint32]), "core_free": (None, []), "core_reset": (None, []),
    "core_set_freq": (None, [c_uint32]), "core_set_hook": (None, [c_uint32, c_bool]),
    "core_mem_read": (c_bool, [c_uint32, c_char_p, c_uint32]), "core_mem_write": (c_bool, [c_uint32, c_char_p, c_uint32]),
    "core_ram": (c_void_p, []),
    "core_reg_read": (c_uint32, [c_uint32]), "core_reg_write": (None, [c_uint32, c_uint32]),
    "core_at": (None, [c_double, c_uint32]), "core_line": (None, [c_uint32, c_bool]), "core_recheck": (None, []),
    "core_is_ready": (c_bool, []), "core_pins": (None, []), "core_modes_changed": (None, [c_uint32]),
    "core_scs_read": (c_uint32, [c_uint32, c_uint32]), "core_scs_write": (None, [c_uint32, c_uint32, c_uint32]),
    "core_block_read": (c_uint32, [c_uint32, c_uint32, c_uint32]), "core_block_peek": (c_uint32, [c_uint32, c_uint32]),
    "core_block_write": (None, [c_uint32, c_uint32, c_uint32, c_uint32]), "core_block_reset": (None, [c_uint32]),
    "core_bits": (c_uint64, [c_uint32, c_uint32]), "core_set_bits": (None, [c_uint32, c_uint64, c_uint64]),
    "core_entries": (c_uint32, [c_uint32, ctypes.POINTER(c_double), ctypes.POINTER(c_uint32), c_uint32]),
    "core_wire": (None, [ctypes.POINTER(c_uint32), c_uint32, ctypes.POINTER(c_uint32), c_uint32, c_uint32,
                         ctypes.POINTER(c_uint32)]),
    "core_fault_text": (c_char_p, []), "core_settings_flash": (None, [c_void_p]),
}


def compiler():
    for name in filter(None, (os.environ.get("CC"), "clang", "cc", "gcc")):
        if path := shutil.which(name):
            return path
    raise SystemExit("tools/boot needs a C compiler for its native core, and there is none (tried $CC, clang, cc, gcc).\n"
                     "On a Mac: xcode-select --install, or brew install llvm. On Linux: the package clang or gcc.")


def build():
    """Path of the library, built first if there is none for this source."""
    cc = compiler()
    version = subprocess.run([cc, "--version"], capture_output=True, text=True).stdout
    key = hashlib.sha256("\0".join([*OPTIONS, version, platform.machine()]).encode())
    for name in ["core.h", *SOURCES]:
        key.update((HERE / name).read_bytes())
    library = OUT / f"core-{key.hexdigest()[:16]}.so"
    if library.exists():
        return library
    OUT.mkdir(exist_ok=True)
    part = OUT / f"{library.name}.{os.getpid()}"        # two processes may build at the same time
    done = subprocess.run([cc, *OPTIONS, *(str(HERE / s) for s in SOURCES), "-o", str(part)], capture_output=True, text=True)
    if done.returncode:
        raise SystemExit(f"tools/boot: the native core can't be built with {cc}:\n{done.stderr}")
    for old in OUT.glob("core-*.so"):
        old.unlink(missing_ok=True)
    part.replace(library)
    return library


def load():
    lib = ctypes.CDLL(str(build()))
    for name, (result, arguments) in FUNCTIONS.items():
        f = getattr(lib, name)
        f.restype, f.argtypes = result, [c_void_p, *arguments]
    lib.core_new.restype, lib.core_new.argtypes = c_void_p, [ctypes.POINTER(Python)]
    lib.core_layout.restype, lib.core_layout.argtypes = c_char_p, []
    return lib


LIB = load()


def fields(core):
    """The plain fields of core.h, as ctypes values that look straight into the core: {name: value or array}."""
    out = {}
    for text in LIB.core_layout().decode().splitlines():
        name, kind, offset, count = text.split()
        kind = TYPES[kind]
        out[name] = (kind if count == "1" else kind * int(count)).from_address(core + int(offset))
    return out
