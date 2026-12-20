#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs all unit tests on this computer: the keyboard code (tests/) once plain and once with address and undefined-behaviour
# checks, and the tests of the tools. Usage: tools/test.sh [part of tests/ ...]. CC picks the compiler.
# Needs make, Python 3 and a C compiler. With clang, tests/radio-link tries more places for its two threads than with gcc.
set -eu
cd "$(dirname "$0")/.."
parts=${*:-$(cd tests && for d in */Makefile; do dirname "$d"; done)}
CC=${CC:-$(command -v clang || command -v cc)}
export CC
# gcc takes a buffer that a test never reads for a mistake.
if "$CC" --version | grep -q "Free Software Foundation"; then export CFLAGS="${CFLAGS:-} -Wno-error=maybe-uninitialized"; fi
tools/build/fetch.sh
jobs=$(getconf _NPROCESSORS_ONLN)

# In copies, so that the two kinds don't get in each other's way and the sources stay clean.
out=$(pwd)/build/tests
rm -rf "$out"
for kind in plain sanitize; do
  mkdir -p "$out/$kind"
  cp -R tests keyboards "$out/$kind/"
  ln -s "$(pwd)/vial-qmk" "$out/$kind/vial-qmk" # tests/lights uses QMK's backlight driver
  make -s -C "$out/$kind/tests/keys" keymap_layout.h
done

cat > "$out/one.sh" <<'EOF'
kind=${1%%/*} part=${1#*/} out=$2
cd "$out/$kind/tests/$part"
# This test stops at every access to memory that isn't on the stack. On Linux the address checks put local variables elsewhere, to find
# uses after a return; then it would stop 20 times as often, for minutes.
[ "$part" != radio-link ] || export ASAN_OPTIONS=detect_stack_use_after_return=0
run() {
  if [ "$kind" = plain ]; then make
  elif grep -q '^sanitize:' Makefile; then make sanitize
  else CFLAGS="${CFLAGS:-} -fsanitize=address,undefined -fno-sanitize-recover=undefined" make
  fi
}
if run > "$out/$kind-$part.log" 2>&1; then echo "ok    $kind $part: $(tail -n 1 "$out/$kind-$part.log")"
else echo "FAIL  $kind $part"; tail -n 40 "$out/$kind-$part.log"; exit 1
fi
EOF
bad=0
for part in $parts; do echo "plain/$part"; echo "sanitize/$part"; done | xargs -P "$jobs" -I '{}' sh "$out/one.sh" '{}' "$out" || bad=1

if [ $# = 0 ]; then
  for test in tools/settings/test_check.py tools/keyboard/test_keyboard.py tools/vial/test_report.py; do
    if python3 "$test" > "$out/tools.log" 2>&1; then echo "ok    $test: $(tail -n 3 "$out/tools.log" | head -n 1)"
    else echo "FAIL  $test"; cat "$out/tools.log"; bad=1
    fi
  done
fi
[ $bad = 0 ] || { echo "some tests FAILED" >&2; exit 1; }
echo "all passed"
