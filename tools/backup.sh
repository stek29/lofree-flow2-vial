#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Saves the keyboard's stock firmware in backup/. Only reads. See tools/README.md.
exec python3 "$(dirname "$0")/keyboard/keyboard.py" backup "$@"
