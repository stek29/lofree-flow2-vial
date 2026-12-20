#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Back up, flash and restore a Lofree Flow2 with 68 keys. Used through tools/backup.sh, tools/flash.sh and tools/restore.sh.

  backup.sh [NAME]                        read the stock firmware twice and save it as backup/NAME.bin (stock)
  flash.sh IMAGE [--write]                check everything; with --write also write the image and read it back
  restore.sh [--write]                    the same with your own backup, back to the stock firmware
  flash.sh and restore.sh take --backup FILE, if it isn't backup/stock.bin, and --unknown-content, see tools/README.md

Nothing is written without --write. IMAGE is build/flow2_68_vial.bin or a downloaded one, with its SHA256SUMS beside it.
"""
import argparse
import hashlib
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile

TOOL = os.environ.get("WB32_TOOL", "wb32-dfu-updater_cli")
BACKUPS = pathlib.Path(os.environ.get("FLOW2_BACKUPS") or pathlib.Path(__file__).resolve().parents[2] / "backup")
FULL = 256 * 1024       # all of the flash
CODE = 128 * 1024       # the part that is written, always all of it
PROBE_SECONDS = 10
STAY = ("THE KEYBOARD IS STILL IN DFU MODE. Don't unplug it, don't move the slider, don't reset it. Run this again, or go back "
        "with tools/restore.sh --write.")


class Stop(Exception):
    pass


# ---- what is in a flash or an image ----------------------------------------------------------------------------------
# The models differ in two places that don't depend on each other: the USB product id, which the computer sees, and the
# Bluetooth name. Both have to say 68 keys.
USB_IDS = {1: 68, 2: 84, 3: 100}
DEVICE_DESCRIPTOR = re.compile(rb"\x12\x01.{6}\x8d\x38(..)(..)", re.DOTALL)         # vendor 388D, product, version
BLUETOOTH_NAME = re.compile(rb"Flow2-(68|84|100)@Lofree")
VIAL = "vial:f64c2b3c".encode("utf-16-le")              # the serial number of every Vial keyboard


def models(data):
    """(from the USB product id, from the Bluetooth name), each a set of numbers of keys."""
    usb = {USB_IDS.get(struct.unpack("<H", m[1])[0], 0) for m in DEVICE_DESCRIPTOR.finditer(data)}
    return usb, {int(m[1]) for m in BLUETOOTH_NAME.finditer(data)}


def is_68(data):
    return models(data) == ({68}, {68})


def other_model(data):
    """Numbers of keys that aren't 68, if the content names any."""
    usb, name = models(data)
    return sorted((usb | name) - {68, 0})


def starts_like_firmware(data):
    """First word: the stack, in RAM. Second: the first code to run, in the flash and odd."""
    stack, start = struct.unpack("<II", data[:8])
    return 0x20000000 < stack <= 0x20007000 and 0x08000000 < start < 0x08000000 + CODE and start & 1


def blank(data):
    return not data.strip(b"\0") or not data.strip(b"\xff")


def check_stock(data, what):
    """Is this all of the flash of a 68-key Flow2 with stock firmware? Raises Stop if not."""
    if len(data) != FULL:
        raise Stop(f"{what} has {len(data)} bytes instead of {FULL}")
    if blank(data[:65536]):
        raise Stop(f"{what} is blank in the first 64 KiB: the chip may be read-protected. Stop here, and do NOT use -t")
    other = other_model(data)
    if other:
        raise Stop(f"{what} is from a Flow2 with {' or '.join(map(str, other))} keys; this firmware is only for the one with 68")
    if VIAL in data:
        raise Stop(f"{what} holds a Vial firmware, not the stock firmware, so it is no way back")
    if not is_68(data) or not starts_like_firmware(data):
        raise Stop(f"{what} doesn't look like the stock firmware of a Flow2 with 68 keys")
    if data[CODE:].strip(b"\0"):
        raise Stop(f"{what} has data above 128 KiB, or the flash is smaller and repeats itself. Only the first 128 KiB can be "
                   "written back safely")


def sums(folder):
    """{file name: checksum} from a SHA256SUMS."""
    path = folder / "SHA256SUMS"
    if not path.exists():
        return {}
    return {m[2]: m[1].lower() for m in re.finditer(r"^([0-9a-fA-F]{64}) [ *](.+?)\r?$", path.read_text(), re.M)}


def read_checked(path, what):
    """A file whose checksum stands in the SHA256SUMS beside it."""
    if not path.is_file():
        raise Stop(f"{what} {path} isn't there")
    data, listed = path.read_bytes(), sums(path.parent).get(path.name)
    if listed is None:
        raise Stop(f"{path.parent / 'SHA256SUMS'} is missing or doesn't list {path.name}")
    if hashlib.sha256(data).hexdigest() != listed:
        raise Stop(f"{what} {path} is damaged: its checksum isn't the one in SHA256SUMS")
    return data


def read_backup(path):
    if not path.is_file():
        raise Stop(f"there is no backup of the stock firmware ({path}), so there would be no way back. Run tools/backup.sh while "
                   "the stock firmware is on the keyboard")
    data = read_checked(path, "the backup")
    check_stock(data, "the backup")
    return data


def read_image(path):
    data = read_checked(path, "the image")
    if not 16384 < len(data) <= CODE:
        raise Stop(f"{len(data)} bytes is not a plausible size for the image")
    if not is_68(data) or VIAL not in data or not starts_like_firmware(data):
        raise Stop(f"{path} isn't a Vial firmware for a Flow2 with 68 keys")
    return data.ljust(FULL, b"\0")


# ---- the keyboard ----------------------------------------------------------------------------------------------------
class Keyboard:
    """The one keyboard in DFU mode, through wb32-dfu-updater_cli. Never with its option -t, which removes the read protection
    and with it the content."""

    def __init__(self, folder):
        self.folder = folder
        if not shutil.which(TOOL):
            raise Stop(f"{TOOL} isn't installed. On a Mac: brew install wb32-dfu-updater_cli. "
                       "Others: https://github.com/WestberryTech/wb32-dfu-updater")
        self.only_one()
        self.probe()

    def run(self, *args, **options):
        return subprocess.run([TOOL, *map(str, args)], stdin=subprocess.DEVNULL, **options)

    def only_one(self):
        listed = self.run("--list", stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout
        found = sum(b"Found DFU" in line for line in listed.splitlines())
        if found != 1:
            raise Stop(f"expected 1 device in DFU mode, found {found}. Cable straight into the computer, slider on wired; how to "
                       "get into DFU mode is in tools/README.md")

    def probe(self):
        """On a read-protected chip the tool asks, counts down 30 s and then REMOVES the protection on its own, with or
        without -t. So a tiny read goes first, and is killed after 10 s."""
        path = self.folder / "probe.bin"
        try:
            done = self.run("--upload", path, "--upload-size", 256, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=PROBE_SECONDS)
            good, said = done.returncode == 0 and path.exists() and path.stat().st_size == 256, done.stdout
        except subprocess.TimeoutExpired as late:
            good, said = False, late.stdout or b""
        if not good:
            sys.stderr.write(said.decode(errors="replace"))
            raise Stop("the test read failed or took too long (read protection?). Stop here, and do NOT use -t")

    def read(self, name):
        path = self.folder / name
        done = self.run("--upload", path, "--upload-size", FULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        size = path.stat().st_size if path.exists() else 0
        if done.returncode or size != FULL:
            sys.stderr.write(done.stdout.decode(errors="replace"))
            raise Stop(f"could not read the flash ({size} of {FULL} bytes)")
        return path.read_bytes()

    def write(self, code):
        """Always exactly 128 KiB. After a whole number of pages the tool goes on to the next page, so a write of all
        256 KiB would go past the end of the flash."""
        assert len(code) == CODE
        path = self.folder / "code.bin"
        path.write_bytes(code)
        self.only_one()
        if self.run("--dfuse-address", "0x08000000", "--download", path).returncode:
            raise Stop("the write failed")

    def restart(self):
        return self.run("--reset").returncode == 0


def strange_bytes(now, sources):
    """How many bytes are neither erased nor what one of the sources has at that place."""
    return sum(byte not in (0, 255) and all(byte != s[i] for s in sources) for i, byte in enumerate(now[:CODE]))


def check_content(now, sources, allow_unknown):
    """Is the keyboard that is connected one with 68 keys? After an interrupted write its content is a mixture, so it may also
    be made of what was to be written, what was there before, and erased bytes. Other WB32 keyboards look the same to the tool."""
    other = other_model(now)
    if other:
        raise Stop(f"the keyboard that is connected has {' or '.join(map(str, other))} keys; this firmware is only for the Flow2 with 68")
    if now[CODE:].strip(b"\0"):
        raise Stop("the flash has data above 128 KiB, or it is smaller and repeats itself; nothing was written")
    if is_68(now):
        return
    if strange_bytes(now, sources) <= 2048:
        print("the flash holds an interrupted write")
    elif not allow_unknown:
        raise Stop("the content of the flash isn't known, so this may be another keyboard; nothing was written. If you are sure that "
                   "it is a Flow2 with 68 keys, add --unknown-content")


# ---- the three commands ----------------------------------------------------------------------------------------------
def backup(args, folder):
    name = args.name
    if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
        raise Stop("the name may only contain letters, digits, _ and -")
    out = BACKUPS / f"{name}.bin"
    if out.exists():
        raise Stop(f"{out} exists, and is never overwritten. For a second keyboard give a name: tools/backup.sh NAME")
    keyboard = Keyboard(folder)
    reads = []
    for i in (1, 2):
        print(f"read {i} of 2...", flush=True)
        reads.append(keyboard.read(f"{i}.bin"))
    if reads[0] != reads[1]:
        raise Stop("the two reads differ; try another cable or port")
    data = reads[0]
    check_stock(data, "the flash")
    BACKUPS.mkdir(parents=True, exist_ok=True)
    listed = {**sums(BACKUPS), out.name: hashlib.sha256(data).hexdigest()}
    (BACKUPS / "SHA256SUMS").write_text("".join(f"{sha}  {file}\n" for file, sha in listed.items()))
    part = out.with_suffix(".part")
    part.write_bytes(data)
    part.chmod(0o444)
    part.rename(out)
    read_backup(out)
    version = DEVICE_DESCRIPTOR.search(data)[2]
    print(f"saved {out}\nstock firmware for 68 keys, version {version[1]:x}.{version[0]:02x}, sha256 {listed[out.name]}")
    print("Keep a copy somewhere else too. The keyboard is still in DFU mode; to leave it: " + TOOL + " --reset")


def put(want, name, args, folder, saved, ask):
    """Check, write, read back, restart."""
    keyboard = Keyboard(folder)
    now = keyboard.read("before.bin")
    last = BACKUPS / "last-write.bin"       # what the last write was to write, to recognise it if it was interrupted
    sources = [want, saved, *([last.read_bytes()] if last.exists() and last.stat().st_size == CODE else [])]
    check_content(now, sources, args.unknown_content)
    if args.command == "flash" and is_68(now) and VIAL not in now and strange_bytes(now, sources) > 2048:
        raise Stop("the stock firmware on this keyboard isn't the one in the backup; nothing was written. Save it first, with a name "
                   "of its own: tools/backup.sh NAME, then add --backup backup/NAME.bin here")
    print("on the keyboard now: " + ("the same as " + name if now == want else "the stock firmware of the backup" if now == saved else
                                     "a Vial firmware" if VIAL in now else "something else"))
    if not args.write:
        return print(f"all checks passed, nothing written. To write: {ask} --write")
    print(f"writing {name}, {CODE} bytes with the filling. Don't touch the cable or the slider...", flush=True)
    BACKUPS.mkdir(parents=True, exist_ok=True)
    last.write_bytes(want[:CODE])
    try:
        keyboard.write(want[:CODE])
        after = keyboard.read("after.bin")
    except (Stop, KeyboardInterrupt) as stop:
        raise Stop(f"{str(stop) or 'interrupted'}.\n{STAY}")
    if after != want:
        first = next(i for i in range(FULL) if after[i] != want[i])
        raise Stop(f"what was read back isn't what was written, from byte {first:#x} on.\n{STAY}")
    print(f"read back: all {FULL} bytes are right")
    if keyboard.restart():
        print(f"done, the keyboard starts with {name}")
    else:
        print(f"the content is right, but the keyboard didn't restart. Try: {TOOL} --reset")


def flash(args, folder):
    want = read_image(args.image)
    saved = read_backup(args.backup)
    put(want, args.image.name, args, folder, saved, f"tools/flash.sh {args.image}")


def restore(args, folder):
    saved = read_backup(args.backup)
    put(saved, "the stock firmware", args, folder, saved, "tools/restore.sh")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    one = commands.add_parser("backup")
    one.add_argument("name", nargs="?", default="stock")
    for name in ("flash", "restore"):
        one = commands.add_parser(name)
        if name == "flash":
            one.add_argument("image", type=pathlib.Path)
        one.add_argument("--write", action="store_true", help="write; without it everything is only checked")
        one.add_argument("--backup", type=pathlib.Path, default=BACKUPS / "stock.bin", help="the backup to use (backup/stock.bin)")
        one.add_argument("--unknown-content", action="store_true", help="go on if the content of the flash isn't recognised")
    args = parser.parse_args(argv)
    try:
        with tempfile.TemporaryDirectory(prefix="flow2-") as folder:
            {"backup": backup, "flash": flash, "restore": restore}[args.command](args, pathlib.Path(folder))
    except Stop as stop:
        sys.stdout.flush()
        sys.exit(f"error: {stop}")


if __name__ == "__main__":
    main(sys.argv[1:])
