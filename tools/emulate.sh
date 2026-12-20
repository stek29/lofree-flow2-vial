#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Starts the last build in an emulator and runs the scenarios of tools/boot/README.md. Never touches the keyboard.
# Usage: tools/emulate.sh [scenario ...] [--help for more]
#        tools/emulate.sh --check-cpu    compare the emulator's processor with Unicorn
# Needs a C compiler and uv, or a Python 3.10 or newer that has the module unicorn (pip install -r tools/boot/requirements.txt).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
script=run.py
if [ "${1:-}" = --check-cpu ]; then script=check_cpu.py; shift; fi
if python3 -c 'import sys, unicorn; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
  exec python3 "$here/boot/$script" "$@"
fi
command -v uv >/dev/null || { echo "error: needs uv (https://docs.astral.sh/uv/), or python3 with the module unicorn" >&2; exit 1; }
exec uv run -q --no-project --with-requirements "$here/boot/requirements.txt" "$here/boot/$script" "$@"
