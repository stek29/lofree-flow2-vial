#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Stands in for wb32-dfu-updater_cli in test_keyboard.py. The folder FAKE holds flash.bin (256 KiB), mode and log."""
import os
import pathlib
import sys
import time

fake, args = pathlib.Path(os.environ["FAKE"]), sys.argv[1:]
mode = (fake / "mode").read_text()
with open(fake / "log", "a") as log:
    log.write(" ".join(a if "/" not in a else "FILE" for a in args) + "\n")
flash = bytearray((fake / "flash.bin").read_bytes())
size = 65536 if mode in ("missing", "wrapped") else len(flash)


def option(name):
    return args[args.index(name) + 1]


if "--list" in args:
    for i in range({"none": 0, "two": 2}.get(mode, 1)):
        print(f"Found DFU: [342d:dfa0] devnum={i}")
elif "--upload" in args:
    count, path = int(option("--upload-size")), pathlib.Path(option("--upload"))
    if mode == "protected":         # asks, counts down, and takes the protection away
        print("read protected, removing the protection in 30 s", flush=True)
        time.sleep(30)
        (fake / "log").write_text("PROTECTION REMOVED\n")
    if mode == "short" and count > 256:
        count //= 2
    data = bytes(flash[i % size] if i < size or mode != "missing" else 0 for i in range(count))
    if mode == "unsteady" and count > 256:
        seen = (fake / "log").read_text().count("--upload")
        data = data[:1000] + bytes([seen & 255]) + data[1001:]
    path.write_bytes(data)
elif "--download" in args:
    assert option("--dfuse-address") == "0x08000000"
    data = pathlib.Path(option("--download")).read_bytes()
    pages = len(data) // 2048 + 1           # like the real tool, one more after a whole number of pages
    data = data.ljust(pages * 2048, b"\0")
    if len(data) > len(flash):
        sys.exit("past the end of the flash")
    for i, byte in enumerate(data):
        if mode == "write fails" and i == 30000:
            break
        if mode == "one bad byte" and i == 70000:
            byte ^= 1
        if i < size or mode == "wrapped":
            flash[i % size] = byte
    (fake / "flash.bin").write_bytes(flash)
    if mode == "write fails":
        sys.exit("failed")
elif "--reset" not in args:
    sys.exit("unknown")
