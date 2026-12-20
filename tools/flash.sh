#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Writes this firmware to the keyboard, with --write. Goes back with tools/restore.sh. See tools/README.md.
exec python3 "$(dirname "$0")/keyboard/keyboard.py" flash "$@"
