# Connection tests

`make -C tests/connection` builds with `-Wall -Wextra -Werror` and runs everything on this computer.
`make -C tests/connection sanitize` does the same with address and undefined-behaviour checks.

- `test_connection.c`: all our C files together on the stand-ins of `tests/keys/fake`, as in `tests/keys`. The real radio
  code runs, so the tests see the packets. The backlight driver isn't here, see `tests/lights`.
- `test_main_loop.c`: `flow2.c` alone, with every part replaced by a function that writes down its name (M1 and M7).
- `sleep_fake.c` takes the place of `sleep.c`. The test sets the step of sleep and whether the keyboard is dark, and sees what
  was asked of sleep.

Each test is named `t_<Id>`. The letter groups cases that belong together, the number has no meaning. Tests starting with `X_` cover
general rules.

## Not tested here

- Stopping the chip, going dark, and waking up by a key or a change: `tests/sleep`.
- A real computer. The W tests use a stand-in, so they don't show that one accepts the restart of USB.
