// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "quantum.h"

// Lofree's own keys. The numbers are in saved keymaps and vial.json shows names for them, so they must not change.
enum lofree_keycodes {
    LF_SWAP = QK_KB_0,  // media keys and F1 to F12 on Fn + number row change places
    LF_BT1  = QK_KB_1,  // Bluetooth 1, held: pair
    LF_BT2  = QK_KB_2,  // Bluetooth 2
    LF_BT3  = QK_KB_3,  // Bluetooth 3
    LF_2G4  = QK_KB_4,  // 2.4 GHz
    LF_MCTL = QK_KB_11, // Mission Control or Task View
    LF_LOCK = QK_KB_12, // lock the computer
    LF_TEST = QK_KB_13, // a test in stock, does nothing here
    LF_BLNX = QK_KB_14, // next backlight mode
    LF_BT2F = QK_KB_15, // radio command 62, held: pair Bluetooth 2
    LF_VOIC = QK_KB_16, // voice key
    LF_TBAR = QK_KB_17, // held: touch bar on or off
    LF_BLPV = QK_KB_18, // previous backlight mode
    LF_NUMF = QK_KB_20, // number row as F1 to F12
};

enum lofree_layers {
    LAYER_MAC = 0,
    LAYER_MAC_FN,
    LAYER_WIN,
    LAYER_WIN_FN,
    LAYER_SHIFT,     // Fn + Left Shift
    LAYER_BACKSPACE, // Fn + Backspace
};
