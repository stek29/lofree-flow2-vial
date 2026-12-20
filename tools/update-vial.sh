#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Moves the submodule vial-qmk to another commit of Vial, then builds, runs all checks and says what changed for us.
# Usage: tools/update-vial.sh [COMMIT]    (all 40 digits; without it the newest of the branch `vial`)
# The new commit is staged, not committed: look at the report first.
set -eu
cd "$(dirname "$0")/.."
tools/build/fetch.sh
old=$(git rev-parse HEAD:vial-qmk)
new=${1:-$(git -C vial-qmk ls-remote origin refs/heads/vial | cut -f1)}
printf %s "$new" | grep -Eqx '[0-9a-f]{40}' || { echo "error: give the commit with all its 40 digits" >&2; exit 2; }
[ "$new" != "$old" ] || [ "$(git rev-parse :vial-qmk)" != "$old" ] || { echo "vial-qmk is at $old already, nothing to do"; exit 0; }

before=
if grep -qsx "Vial commit: $old" build/build.txt; then before=$(($(wc -c < build/flow2_68_vial.bin))); fi
git -C vial-qmk cat-file -e "$new^{commit}" 2>/dev/null || git -C vial-qmk fetch -q --depth 1 origin "$new"
git -C vial-qmk checkout -q --detach "$new"
git add vial-qmk

failed=
tools/build.sh || failed="$failed build"
if [ -f build/flow2_68_vial.elf ]; then elf=build/flow2_68_vial.elf; else elf=build/checks-failed/flow2_68_vial.elf; fi
tools/test.sh || failed="$failed tests"
if [ -f "$elf" ]; then
  if tools/emulate.sh --elf "$elf" > build/emulator.log 2>&1; then tail -n 1 build/emulator.log
  else grep FAIL build/emulator.log || tail -n 20 build/emulator.log; failed="$failed emulator"; fi
fi
echo
python3 tools/vial/report.py "$old" "$new" ${before:+--size-before "$before"} --patches
echo
[ -z "$failed" ] && echo "All checks passed." || echo "FAILED:$failed"
echo "To keep it: git commit vial-qmk (and what you changed for it)."
echo "To undo it: git restore --staged vial-qmk && git submodule update --depth 1 vial-qmk"
[ -z "$failed" ]
