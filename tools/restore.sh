#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Writes your own backup of the stock firmware back, with --write. See tools/README.md.
exec python3 "$(dirname "$0")/keyboard/keyboard.py" restore "$@"
