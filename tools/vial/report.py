#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""What another Vial commit means for this firmware, as Markdown: the two commits, the originals of adapted files (adapted.txt) that have
changed, the size of the image and the settings check. Looks at the last build in build/ and changes nothing.

Usage: tools/vial/report.py OLD NEW [--size-before BYTES] [--patches]
"""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
LIST = ROOT / "tools/vial/adapted.txt"
URL = "https://github.com/vial-kb/vial-qmk"
ROOM = 128 * 1024


def git(repository, *args, check=True):
    return subprocess.run(["git", "-C", str(repository), *args], check=check, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True).stdout.strip()


def entries(text):
    """[(our file, original, commit)] of what comes from vial-qmk."""
    rows = [[part.strip() for part in line.split("|")] for line in text.splitlines() if line.strip() and not line.startswith("#")]
    return [(ours, original, commit) for ours, source, original, commit in rows if source == "vial-qmk"]


def need(repository, commit):
    """The checkout is shallow: fetch a commit that isn't there."""
    if subprocess.run(["git", "-C", str(repository), "cat-file", "-e", commit + "^{commit}"], stderr=subprocess.DEVNULL).returncode:
        subprocess.run(["git", "-C", str(repository), "fetch", "-q", "--depth", "1", "origin", commit], check=True)


def changed(repository, rows, new):
    """The rows whose original isn't the same in the commit `new`, each with "changed" or "gone"."""
    out = []
    for ours, original, commit in rows:
        need(repository, commit)
        before, after = (git(repository, "rev-parse", "-q", "--verify", f"{c}:{original}", check=False) for c in (commit, new))
        if not before:
            raise SystemExit(f"adapted.txt: {original} isn't in {commit}")
        if before != after:
            out.append((ours, original, commit, "changed" if after else "gone"))
    return out


def report(repository, old, new, size_before=None, patches=False):
    need(repository, old)
    need(repository, new)
    lines = ["## Vial update", "", "| | |", "|---|---|", f"| Old commit | [`{old[:12]}`]({URL}/commit/{old}) |",
             f"| New commit | [`{new[:12]}`]({URL}/commit/{new}), {git(repository, 'log', '-1', '--format=%cs', new)} |",
             f"| All changes | [compare]({URL}/compare/{old}...{new}) |"]
    image = next((p for p in (ROOT / "build/flow2_68_vial.bin", ROOT / "build/checks-failed/flow2_68_vial.bin") if p.exists()), None)
    if image:
        size = image.stat().st_size
        before = f", before {size_before}" if size_before else ""
        lines.append(f"| Image | {size} bytes{before}, {ROOM - size} left |")
        check = subprocess.run([sys.executable, str(ROOT / "tools/settings/check.py")], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        lines.append("| Saved settings | " + ("stay readable, no new settings version needed |" if not check.returncode else
                                              "**need a new settings version**, see below |"))
    else:
        check = None
        lines.append("| Image | **the build failed** |")
    rows = changed(repository, entries(LIST.read_text()), new)
    lines += ["", "### Originals of our adapted files", ""]
    if rows:
        lines += ["Look whether the change matters for our file, then put the new commit into `tools/vial/adapted.txt`.", "",
                  "| Our file | Original | Since |", "|---|---|---|"]
        lines += [f"| `{ours}` | `{original}` {what} | `{commit[:12]}` |" for ours, original, commit, what in rows]
        if patches:
            for original, commit in dict.fromkeys((r[1], r[2]) for r in rows):
                lines += ["", "```diff", git(repository, "diff", commit, new, "--", original), "```"]
    else:
        lines.append("None has changed.")
    if check and check.returncode:
        lines += ["", "### Saved settings", "", "```", check.stderr.strip(), "```"]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("old")
    parser.add_argument("new")
    parser.add_argument("--size-before", type=int)
    parser.add_argument("--patches", action="store_true", help="also show how the originals changed")
    args = parser.parse_args()
    print(report(ROOT / "vial-qmk", args.old, args.new, args.size_before, args.patches))


if __name__ == "__main__":
    main()
