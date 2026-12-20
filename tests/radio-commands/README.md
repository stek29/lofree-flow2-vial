# Radio command tests

`make -C tests/radio-commands` builds with `-Wall -Wextra -Werror` and runs everything on this computer.
`fake/` holds stand-ins for the clock (`quantum.h`) and the serial port (`uart.h`); the connection part
and `radio_awake()` are faked inside `test_radio.c`, and so is `radio_hw.c`. `atomic_util.h` stands in for QMK's lock. `make sanitize` runs the same tests
with address and undefined-behaviour checks. A "pass" is one pass of the radio thread, then one of the main loop. 70 tests.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning.
Tests starting with `X_` and `t_N5_name_does_not_depend_on_previous` cover general rules.

Good to know when reading them:

- `t_D21` runs all commands from each of the 7 devices.
- In the W tests the task runs three times at each ms, so a repeat appears at exactly the ms it is due.
- In `t_N11` the first command still waits for its answer when the report comes, so the second can't go out before it.
