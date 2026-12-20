#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Guards the saved settings: the keymap, knob, tap dances and the rest stay in the keyboard over an update, at places that follow
from the number of layers, the lengths of Vial's lists and the code. If a place moves, the new firmware reads old
data wrongly. Only another settings version makes the keyboard start again with the default settings.

  check.py          compare the last build with the saved list, places.txt. tools/build.sh does this each time
  check.py --save   save the last build's list. Refused if something moved and the settings version isn't higher
  check.py version  print the settings version
"""
import json
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
VERSION, SAVED, BUILT = HERE / "version", HERE / "places.txt", ROOT / "build/out/places.txt"
VIAL = ROOT / "keyboards/lofree/flow2/keymaps/vial/vial.json"


class Problem(Exception):
    pass


def version(text):
    text = text.strip()
    # 000000 and FFFFFF are what an empty or invalid settings flash holds
    if not re.fullmatch(r"[0-9A-F]{6}", text) or text in ("000000", "FFFFFF"):
        raise Problem(f"the settings version must be six hex digits, 000001 to FFFFFE, not {text!r} (tools/settings/version)")
    return text


def read(text):
    return dict(line.split(" = ", 1) for line in text.splitlines() if " = " in line)


def built(places, vial):
    """The compiler's list, and what Vial's description of the keyboard adds: the order of the choices in the Layout tab."""
    out = read(places)
    if len(out) < 50 or "keymap, start" not in out:
        raise Problem("the build's list of places is incomplete (build/out/places.txt)")
    bit = 0
    for label in reversed(json.loads(vial)["layouts"]["labels"]):  # the last one is in the lowest bits
        choices = label[1:] if isinstance(label, list) else ["off", "on"]
        out[f"layout option at bit {bit}, choices"] = " | ".join(choices)
        bit += (len(choices) - 1).bit_length()
    if bit > 8 * int(out.get("layout options, bytes", 1)):
        raise Problem("the choices in the Layout tab don't fit in the saved layout options")
    return out


def compare(old, new):
    return [f"  {name}: {old.get(name, '(not there)')} -> {new.get(name, '(not there)')}"
            for name in [*old, *(n for n in new if n not in old)] if old.get(name) != new.get(name)]


def check(now, saved, places):
    """What to print if all is well. Raises Problem otherwise."""
    old = read(saved)
    before = version(old.pop("settings version", ""))
    moved = compare(old, places)
    if now == before and not moved:
        return f"settings: version {now}, all {len(places)} places as saved"
    if now == before:
        raise Problem("\n".join([
            f"saved settings would be read wrongly. Since settings version {now} this has changed:", *moved,
            "If that isn't intended, undo it. If it is:",
            f"  1. put a higher number in tools/settings/version, now {now}: the next would be {int(now, 16) + 1:06X}",
            "  2. run tools/build.sh --save-settings, and commit both files",
            "The new version resets all settings once, also the keymap. Say so in the release notes."]))
    if int(now, 16) < int(before, 16):
        raise Problem(f"the settings version went back from {before} to {now}; an old number must not be used again")
    raise Problem(f"the settings version is new ({before} -> {now}), but the list of places isn't saved yet:\n"
                  "run tools/build.sh --save-settings, and commit tools/settings/places.txt")


def save(now, saved, places):
    """The text of the new list."""
    if saved is not None:
        old = read(saved)
        before = version(old.pop("settings version", ""))
        if int(now, 16) < int(before, 16) or now == before and compare(old, places):
            check(now, saved, places)
    return "".join(f"{name} = {value}\n" for name, value in {"settings version": now, **places}.items())


def main(args):
    if args not in ([], ["--save"], ["version"]):
        sys.exit(__doc__)
    try:
        now = version(VERSION.read_text())
        if args == ["version"]:
            return print(now)
        if not BUILT.exists():
            raise Problem("no build to check, run tools/build.sh")
        places = built(BUILT.read_text(), VIAL.read_text())
        saved = SAVED.read_text() if SAVED.exists() else None
        if args:
            SAVED.write_text(save(now, saved, places))
            return print(f"settings: saved {len(places)} places for version {now}")
        if saved is None:
            raise Problem("tools/settings/places.txt is missing")
        print(check(now, saved, places))
    except Problem as problem:
        sys.exit(f"error: {problem}")


if __name__ == "__main__":
    main(sys.argv[1:])
