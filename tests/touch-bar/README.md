# Touch bar tests

`make -C tests/touch-bar` builds and runs them on this computer, `make -C tests/touch-bar sanitize` does the same with address and undefined-behaviour checks. `touch_bar.c` is compiled as it is; the clock,
the serial port, QMK's keys and layers and the functions the keyboard code supplies are replaced by `fake.c`. QMK's names come from
`../keys/fake/`, the defaults of the knob and the tap key from the real keymap.
Everything the code does to the outside goes into one text log, so order is checked too.

The letter in a test's name groups cases that belong together: `F` frames, `C` commands, `S` steps, `U` sleep and settings. Names without a number cover general rules.
`test_knob_…`, `test_tap_…` and `test_hold_…` cover the knob, tap and hold. How our key code treats the knob and the tap key is tested in `../keys`, and that a hold ends
with the real code for sleep and connections in `../sleep` and `../connection`.

## Not tested

- `touch_bar_hw.c`: pins, serial port, its buffers. It needs ChibiOS.
- Waking the chip by touch, and the messages lost while it wakes. Only the rule whether a touch may wake it is tested.
- Tap dance on the tap key: Vial's own code. While a tap dance waits for its "hold", a step of the knob ends the dance at once as a tap, and the step uses the layer without the hold.
