# SPDX-License-Identifier: GPL-2.0-or-later
"""Back up, flash and restore against fake_tool.py. The flash contents are made up: random bytes and the marks of a model."""
import contextlib
import hashlib
import io
import os
import pathlib
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import keyboard as k

k.TOOL = str(HERE / "fake_tool.py")         # never the real one


def firmware(keys=68, size=62000, vial=False, seed=1, usb_keys=None):
    data = bytearray(random.Random(seed).randbytes(size))
    data[:8] = struct.pack("<II", 0x20000400, 0x08000401)
    product = {68: 1, 84: 2, 100: 3}[usb_keys or keys]
    marks = struct.pack("<BBHBBBBHHH", 18, 1, 0x200, 0, 0, 0, 64, 0x388D, product, 0x14) + f"Flow2-{keys}@Lofree".encode() + b"\0"
    if vial:
        marks += k.VIAL
    data[size - 5000:size - 5000 + len(marks)] = marks
    return bytes(data)


def whole(data):
    return data.ljust(k.FULL, b"\0")


STOCK, OURS = whole(firmware()), firmware(size=66748, vial=True, seed=2)


class Base(unittest.TestCase):
    def setUp(self):
        self.dir = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.dir)
        os.environ["FAKE"] = str(self.dir)
        k.BACKUPS, k.PROBE_SECONDS = self.dir / "backup", 5
        self.image = self.put_image(OURS)
        self.set(STOCK)

    def put_image(self, data, name="flow2_68_vial.bin", listed=None):
        folder = self.dir / "download"
        folder.mkdir(exist_ok=True)
        (folder / name).write_bytes(data)
        (folder / "SHA256SUMS").write_text(f"{listed or hashlib.sha256(data).hexdigest()}  {name}\n")
        return folder / name

    def set(self, flash=None, mode="ok"):
        if flash is not None:
            (self.dir / "flash.bin").write_bytes(flash)
        (self.dir / "mode").write_text(mode)
        (self.dir / "log").write_text("")

    @property
    def flash(self):
        return (self.dir / "flash.bin").read_bytes()

    @property
    def log(self):
        return (self.dir / "log").read_text()

    def run_it(self, *args):
        """(error text or None, what it printed)"""
        out, error = io.StringIO(), None
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            try:
                k.main([str(a) for a in args])
            except SystemExit as stop:
                error = str(stop.code)
        self.assertNotIn("-t", self.log.split())
        self.assertNotIn("PROTECTION REMOVED", self.log)
        return error, out.getvalue()

    def good(self, *args):
        error, out = self.run_it(*args)
        self.assertIsNone(error)
        return out

    def refused(self, words, *args, written=False):
        error, out = self.run_it(*args)
        self.assertIsNotNone(error, out)
        self.assertIn(words, error)
        self.assertNotIn("--reset", self.log)
        self.assertEqual("--download" in self.log, written)
        self.assertEqual("STILL IN DFU MODE" in error, written)
        return error


class Backup(Base):
    def test_good(self):
        out = self.good("backup")
        self.assertIn("version 0.14", out)
        self.assertEqual((k.BACKUPS / "stock.bin").read_bytes(), STOCK)
        self.assertIn(hashlib.sha256(STOCK).hexdigest() + "  stock.bin", (k.BACKUPS / "SHA256SUMS").read_text())
        self.assertEqual(self.log.count(f"--upload-size {k.FULL}"), 2)
        self.refused("exists", "backup")
        self.good("backup", "second")
        self.assertEqual(set(k.sums(k.BACKUPS)), {"stock.bin", "second.bin"})
        self.assertEqual(k.read_backup(k.BACKUPS / "stock.bin"), STOCK)

    def nothing_saved(self, words, flash=None, mode="ok"):
        self.set(flash, mode)
        self.refused(words, "backup")
        self.assertFalse((k.BACKUPS / "stock.bin").exists())

    def test_devices(self):
        self.nothing_saved("found 0", mode="none")
        self.nothing_saved("found 2", mode="two")

    def test_read_protection(self):
        k.PROBE_SECONDS = 1
        self.nothing_saved("do NOT use -t", mode="protected")

    def test_bad_reads(self):
        self.nothing_saved("two reads differ", mode="unsteady")
        self.nothing_saved("could not read", mode="short")

    def test_wrong_content(self):
        self.nothing_saved("84 keys", whole(firmware(84)))
        self.nothing_saved("100 keys", whole(firmware(100)))
        self.nothing_saved("84 keys", whole(firmware(68, usb_keys=84)))         # the two marks disagree
        self.nothing_saved("blank", bytes(k.FULL))
        self.nothing_saved("blank", b"\xff" * k.FULL)
        self.nothing_saved("Vial firmware", whole(OURS))
        self.nothing_saved("doesn't look like", whole(random.Random(3).randbytes(60000)))
        self.nothing_saved("above 128 KiB", STOCK[:200000] + b"x" + STOCK[200001:])

    def test_small_flash_that_repeats(self):
        self.nothing_saved("repeats itself", mode="wrapped")

    def test_name(self):
        self.refused("letters", "backup", "../x")

    def test_tool_missing(self):
        kept, k.TOOL = k.TOOL, "no-such-tool"
        try:
            self.refused("isn't installed", "backup")
        finally:
            k.TOOL = kept


class Flash(Base):
    def setUp(self):
        super().setUp()
        self.good("backup")
        self.set()

    def test_there_and_back(self):
        out = self.good("flash", self.image)
        self.assertIn("nothing written", out)
        self.assertNotIn("--download", self.log)
        self.assertEqual(self.flash, STOCK)
        out = self.good("flash", self.image, "--write")
        self.assertIn("the stock firmware of the backup", out)
        self.assertEqual(self.flash, whole(OURS))
        self.assertTrue(self.log.endswith("--reset\n"))
        self.assertIn("the same as", self.good("flash", self.image, "--write"))
        self.set()
        self.assertIn("a Vial firmware", self.good("restore"))
        self.assertNotIn("--download", self.log)
        self.good("restore", "--write")
        self.assertEqual(self.flash, STOCK)
        self.assertTrue(self.log.endswith("--reset\n"))

    def test_backup_larger_than_64_kib(self):
        stock = whole(firmware(size=130000, seed=4))
        self.set(stock)
        self.good("backup", "large")
        self.good("flash", self.image, "--write", "--backup", k.BACKUPS / "large.bin")
        self.good("restore", "--write", "--backup", k.BACKUPS / "large.bin")
        self.assertEqual(self.flash, stock)

    def test_needs_a_good_backup(self):
        path = k.BACKUPS / "stock.bin"
        path.chmod(0o644)
        for command in (("flash", self.image, "--write"), ("restore", "--write")):
            path.write_bytes(STOCK[:5000] + b"??" + STOCK[5002:])
            self.refused("damaged", *command)
            path.write_bytes(STOCK[:65536])
            self.refused("damaged", *command)
            kept = (k.BACKUPS / "SHA256SUMS").read_text()
            path.write_bytes(STOCK)
            (k.BACKUPS / "SHA256SUMS").unlink()
            self.refused("SHA256SUMS is missing", *command)
            for data, words in ((whole(firmware(84)), "84 keys"), (whole(OURS), "Vial firmware"), (STOCK[:65536], "65536 bytes")):
                path.write_bytes(data)
                (k.BACKUPS / "SHA256SUMS").write_text(f"{hashlib.sha256(data).hexdigest()}  stock.bin\n")
                self.refused(words, *command)
            path.unlink()
            self.refused("no way back", *command)
            path.write_bytes(STOCK)
            (k.BACKUPS / "SHA256SUMS").write_text(kept)

    def test_image(self):
        self.refused("isn't there", "flash", self.dir / "none.bin", "--write")
        self.refused("damaged", "flash", self.put_image(OURS, listed="0" * 64), "--write")
        for data, words in ((firmware(84, vial=True), "isn't a Vial firmware for"), (firmware(), "isn't a Vial firmware for"),
                            (OURS[:9000], "plausible"), (OURS.ljust(k.CODE + 1, b"x"), "plausible"),
                            (b"\xff" * 8 + OURS[8:], "isn't a Vial firmware for")):
            self.refused(words, "flash", self.put_image(data), "--write")
        (self.image.parent / "SHA256SUMS").unlink()
        self.refused("SHA256SUMS is missing", "flash", self.image, "--write")

    def test_devices(self):
        for mode, words in (("none", "found 0"), ("two", "found 2")):
            self.set(mode=mode)
            self.refused(words, "flash", self.image, "--write")
            self.refused(words, "restore", "--write")

    def test_read_protection(self):
        k.PROBE_SECONDS = 1
        self.set(mode="protected")
        self.refused("do NOT use -t", "flash", self.image, "--write")
        self.assertEqual(self.flash, STOCK)

    def test_other_keyboard_connected(self):
        for content, words in ((firmware(84, seed=5), "84 keys"), (firmware(100, seed=5), "100 keys"),
                               (random.Random(6).randbytes(50000), "isn't known")):
            self.set(whole(content))
            self.refused(words, "flash", self.image, "--write")
            self.refused(words, "restore", "--write")
        self.good("restore", "--write", "--unknown-content")
        self.assertEqual(self.flash, STOCK)
        self.set(whole(firmware(84, seed=5)))
        self.refused("84 keys", "restore", "--write", "--unknown-content")

    def test_other_stock_firmware_than_in_the_backup(self):
        other = whole(firmware(seed=7))
        self.set(other)
        self.refused("isn't the one in the backup", "flash", self.image, "--write")
        self.good("backup", "other")
        self.good("flash", self.image, "--write", "--backup", k.BACKUPS / "other.bin")

    def test_failed_write_and_again(self):
        for again, result in ((("flash", self.image), whole(OURS)), (("restore",), STOCK)):
            self.set(STOCK, "write fails")
            self.refused("the write failed", "flash", self.image, "--write", written=True)
            self.assertNotIn(self.flash, (STOCK, whole(OURS)))
            self.set()
            self.good(*again, "--write")
            self.assertEqual(self.flash, result)

    def test_failed_write_then_a_newer_image(self):
        self.set(whole(OURS), "write fails")
        self.refused("the write failed", "flash", self.put_image(firmware(size=70000, vial=True, seed=8)), "--write", written=True)
        self.set()
        self.good("flash", self.put_image(firmware(size=68000, vial=True, seed=9)), "--write")

    def test_read_back_differs(self):
        self.set(mode="one bad byte")
        error = self.refused("from byte 0x11170 on", "flash", self.put_image(firmware(size=80000, vial=True)), "--write", written=True)
        self.assertIn("restore.sh", error)

    def test_upper_flash(self):
        self.set(mode="missing")            # writes above 64 KiB go nowhere: only reading back shows it
        self.refused("isn't what was written", "flash", self.image, "--write", written=True)
        self.set(mode="missing")
        self.good("restore", "--write")     # stock fits into the first 64 KiB
        self.set(STOCK, "wrapped")
        self.refused("repeats itself", "flash", self.image, "--write")

    def test_the_scripts(self):
        env = {**os.environ, "WB32_TOOL": k.TOOL, "FLOW2_BACKUPS": str(k.BACKUPS)}
        for command, words in ((["flash.sh", self.image, "--write"], b"done"), (["backup.sh"], b"exists"), (["restore.sh"], b"nothing written"),
                               (["restore.sh", "--write"], b"done")):
            done = subprocess.run([HERE.parent / command[0], *command[1:]], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertIn(words, done.stdout)
        self.assertEqual(self.flash, STOCK)


if __name__ == "__main__":
    unittest.main()
