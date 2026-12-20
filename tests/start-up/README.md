# Start-up tests

`make -C tests/start-up` builds with `-Wall -Wextra -Werror` and runs everything on this computer. `make -C tests/start-up
sanitize` does the same with address and undefined-behaviour checks.

- `test_start_up.c`: all our C files together, on the stand-ins of `tests/keys/fake`.
  The sleep part runs too, but here the chip only notes when it would stop.
- `test_esc.c`: `esc_at_start.c` alone, with pins that behave like the matrix around Esc.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning. A longer name means that only a
part is tested, and says which. Tests starting with `X_` cover general rules.
QMK's own check at start erases nothing (`t_F1_bootmagic`), and Esc goes to DFU (`test_esc.c`).

## Not tested

Public code: clock, USB descriptors, reading and erasing the settings flash, and how long the start takes.
