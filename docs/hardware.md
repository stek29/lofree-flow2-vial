# Hardware

The 68-key Lofree Flow2 (model OE928, USB `388D:0001`). The 84- and 100-key models have other pins.

How each fact is known:

| Mark | Meaning |
|---|---|
| **S** | Seen on a keyboard: it works there with this firmware, or was measured |
| **F** | Read from firmware, not checked on a keyboard by itself |
| **D** | From the chip's documents or photos of the board |
| **?** | Unknown |

## Chip

| | | |
|---|---|---|
| Controller | Westberry WB32FQ95, Cortex-M3, 64 pins (LQFP64). `WB32FQ95RCT6` is readable on photos of the 100-key board | D |
| Flash | 256 KiB, as the bootloader reports it. An image above 64 KiB runs | S |
| RAM | 28 KiB used by QMK's linker file | F |
| Clock | 12 MHz crystal, divided by 2, times 12: 72 MHz. USB gets 48 MHz | S |
| Settings | Separate SPI flash chip. Its type and size are not known | S |
| Radio | Separate module with its own firmware, see [radio.md](radio.md) | S |
| Touch bar | Separate chip with its own firmware, see [touch-bar.md](touch-bar.md) | S |

## Pins

"Low" and "high" under "Active" say which level means on, pressed or present.

| Pin | Function | Direction | Active | Peripheral | |
|---|---|---|---|---|---|
| A0 | Nothing found | | | | ? |
| A1 A2 A3 A4 | Matrix rows 0 to 3 | In, pull-up | Low | Pin interrupts wake the chip | S |
| A5 | Matrix column 4 | Out | Low | | S |
| A6 | Backlight, number row | Out | High | Switched in software, timer 3 | S |
| A7 | Backlight, Q and A rows | Out | High | The same | S |
| A8 | Low battery light | Out | High | Timer 1 channel 1, function 1 | F |
| A9 | To the touch bar | Out | | UART1, function 7, pull-up | S |
| A10 | From the touch bar | In, pull-up | | UART1, function 7. Falling edge wakes the chip | S, waking F |
| A11 A12 | USB data − and + | Both | | USB, function 3 | S |
| A13 A14 | Debug port, data and clock | | | SWD | D |
| A15 | Nothing found | | | | ? |
| B0 B1 | Matrix columns 7, 8 | Out | Low | | S |
| B2 | `BOOT1` of the chip. Its level on this board is not known | | | | ? |
| B3 | Settings flash, clock | Out | | QSPI block as plain SPI, function 5 | S |
| B4 | Settings flash, data in | In | | The same | S |
| B5 | Settings flash, data out | Out | | The same | S |
| B6 | Charging light | Out | High | Timer 4 channel 1, function 2 | S |
| B7 | Connection light | Out | High | | F |
| B8 | Caps Lock light | Out | High | | S |
| B9 | Slider | In, pull-up | [Below](#slider) | Rising edge wakes the chip | S |
| B10 to B15 | Matrix columns 9 to 14 | Out | Low | | S |
| C0 C1 C2 C3 | Matrix columns 0 to 3 | Out | Low | | S |
| C4 C5 | Matrix columns 5, 6 | Out | Low | | S |
| C6 | Nothing found | | | | ? |
| C7 | Set high once at start and never touched again. Looks like an enable line | Out | High? | | F, purpose ? |
| C8 | Backlight, Shift row and bottom row | Out | High | Switched in software, timer 3 | S |
| C9 | Nothing found | | | | ? |
| C10 | To the radio | Out | | UART3, function 7 | S |
| C11 | From the radio | In | | UART3, function 7. Falling edge wakes the chip | S |
| C12 | Settings flash, select | Out | Low | | S |
| C13 | Matrix row 4 | In, pull-up | Low | Wakes the chip | S |
| C14 | Slider | In, pull-up | [Below](#slider) | Rising edge wakes the chip | S |
| C15 | Cable | In, no pull | High = plugged in | Rising edge wakes the chip | S |
| D0 D1 | Crystal | | | | S |
| D2 | Charging | In, pull-up | Low = charging | | S |

Keep C7 high, also in sleep. Nobody knows what stops when it goes low.

## Key matrix

5 rows, 15 columns, 75 places, 68 keys. One column at a time is driven low and the rows are read, so a pressed key pulls its row low:
QMK's `ROW2COL` (S). 2 µs between driving a column and reading are enough (S).

| Column | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Pin | C0 | C1 | C2 | C3 | A5 | C4 | C5 | B0 | B1 | B10 | B11 | B12 | B13 | B14 | B15 |

The number on each key is its column. Seen from above:

```
             +----+----+----+----+----+----+----+----+----+----+----+----+----+---------+----+
row 0   A1   |  0 |  1 |  2 |  3 |  4 |  5 |  6 |  7 |  8 |  9 | 10 | 11 | 12 |   13    | 14 |
             | Esc|  1 |  2 |  3 |  4 |  5 |  6 |  7 |  8 |  9 |  0 |  - |  = |Backspace| Del|
             +----+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+------+----+
row 1   A2   |   0   |  1 |  2 |  3 |  4 |  5 |  6 |  7 |  8 |  9 | 10 | 11 | 12 |  13  | 14 |
             |  Tab  |  Q |  W |  E |  R |  T |  Y |  U |  I |  O |  P |  [ |  ] |  \   |  ` |
             +-------++---++---++---++---++---++---++---++---++---++---++---++---++------+----+
row 2   A3   |   0    |  1 |  2 |  3 |  4 |  5 |  6 |  7 |  8 |  9 | 10 | 11 |     13    | 14 |
             |  Caps  |  A |  S |  D |  F |  G |  H |  J |  K |  L |  ; |  ' |   Enter   |Home|
             +--------+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+-+--+------+----+----+
row 3   A4   |     0    |  2 |  3 |  4 |  5 |  6 |  7 |  8 |  9 | 10 | 11 |   12    | 13 | 14 |
             |  Shift   |  Z |  X |  C |  V |  B |  N |  M |  , |  . |  / |  Shift  | Up | End|
             +------+---+-+--+---++----+----+----+----+----+---++---++---++---+----+----+----+
row 4   C13  |   0  |  1  |  2   |             6               |  9 | 10 | 11 | 12 | 13 | 14 |
             | Ctrl | Alt | Cmd  |           Space             | Cmd| Fn | Alt|Left|Down| Rt |
             +------+-----+------+-----------------------------+----+----+----+----+----+----+
```

Places without a switch: row 2 column 12; row 3 column 1; row 4 columns 3, 4, 5, 7 and 8. The firmware uses row 4 column 3 for the
touch bar's tap key. The exact places are in [keyboard.json](../keyboards/lofree/flow2/keyboard.json).

## Lights

| Light | Pins | |
|---|---|---|
| Backlight | Three horizontal bands: A6 number row, A7 Q row and A row, C8 Shift row and bottom row | S |
| Caps Lock | B8 | S |
| Connection, one for all connections | B7 | F |
| Charging | B6 | S |
| Low battery | A8 | F |
| Touch bar | Its own chip drives it, if it has any light | ? |

The backlight can't be controlled per key or from left to right. Stock always switches the three bands together, and so does this firmware.
The three pins are ordinary outputs, switched from a timer interrupt: 256 steps of 15 µs, about 260 times per second.

## Slider

Two pins, read with pull-ups (S):

| B9 | C14 | Position |
|---|---|---|
| High | Low | Wired |
| High | High | Wireless |
| Low | High | Off |
| Low | Low | Shouldn't happen |

With the slider on wired, unplugging the cable **cuts the keyboard's power** (S: after 10 s without the cable it started anew).
Whether "off" does the same on this model isn't known. On wireless the battery feeds the keyboard.

## Cable, charging and battery

- C15 is high while the cable gives power. No debounce is needed.
- D2 is low while the battery charges. The charger is a chip of its own: no pin that controls charging was found (F).
- **The main chip doesn't measure the battery.** The radio module does, and answers with a percentage when asked ([radio.md](radio.md#questions)).
  Without an answer the level isn't known.
- Stock drives D2 low in sleep (F). The reason isn't known. This firmware does the same.

## Settings flash

Mode 0, highest bit first, 2.25 MHz, select on C12 (S). QMK's wear levelling uses 8192 bytes at the start of the first 64 KiB block: 4096 bytes of settings
and a log of changes. The usual commands of SPI flash chips work (read, page program, 64 KiB block erase).

A chip that always reads as `FF` looks busy for ever. Then QMK's code waits about 15 minutes before the keyboard starts (F).

## Boot pins and DFU

| | | |
|---|---|---|
| Bootloader | In the chip's ROM, can't be overwritten. Shows up on USB as `342D:DFA0` | S |
| From firmware | A mark in RAM and a restart. QMK's `bootloader_jump()` does it | S |
| By pins | `BOOT0` high and `BOOT1` low at reset. `BOOT0` is package pin 60, `BOOT1` is B2, pin 28 | D |
| Pads | `3.3V` and `BOOT`, under the spacebar switch | D |
| Debug port | Four holes `3.3V DIO CLK GND`, near the spacebar's right stabiliser, under the plate | D |
| Radio's own serial port | Four holes `3.3V TX RX GND`, near the left stabiliser | D |

The pads are visible in the [FCC's photos of this model](https://fccid.io/2AC59-OE928/Internal-Photos/Internal-Photos-8569865). A thin sheet between plate and board seems to
cover them from above. Nobody is known to have used them. If `BOOT1` is high on this board, joining them starts the chip from RAM and not the bootloader.
**So treat them as an untested last resort that needs an open case.**

The ways into DFU that work without opening anything are in [behaviour.md](behaviour.md#ways-into-dfu). They all need firmware that at least starts.

A stopped chip (deep sleep) can't be reached over USB. The slider's or the cable's edge must wake it, so a firmware must arm B9, C14 and C15 before every stop.

## Not known

- What C7 switches, and why stock drives D2 low in sleep.
- What A0, A15, C6 and C9 are connected to, if anything.
- The level of `BOOT1`, and whether the `BOOT` pad leads to `BOOT0`.
- Type and size of the settings flash.
- Whether the slider cuts the power in "off". Which end of the slider is which position is easy to see, but not written down here.
- Colours of the lights. Whether the charging light and the low battery light share a window.
- Current in sleep, and battery life.
